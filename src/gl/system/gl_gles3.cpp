// GLES3 / WebGL2 core for the GL renderer. See gl_gles3.h for what this
// provides and why.

#include <math.h>
#include <string.h>
#include <regex>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <ctype.h>

#include "doomtype.h"
#include "tarray.h"
#include "zstring.h"
#include "v_text.h"
#include "i_system.h"
#include "c_console.h"
#include "gl/system/gl_gles3.h"
#include "gl/system/gl_interface.h"

// Per-frame statistics (GLES_STATS=1 prints them every two seconds).
static struct { unsigned batches, batchverts, arraydraws, useprogram, uniforms; } Stats;


//==========================================================================
//
// 4x4 matrices, column-major like desktop GL
//
//==========================================================================

struct GLESMatrix
{
	float m[16];

	void Identity()
	{
		memset(m, 0, sizeof(m));
		m[0] = m[5] = m[10] = m[15] = 1.f;
	}

	// this = this * o
	void Multiply(const float *o)
	{
		float r[16];
		for (int c = 0; c < 4; c++)
		{
			for (int row = 0; row < 4; row++)
			{
				r[c*4 + row] =
					m[0*4 + row] * o[c*4 + 0] +
					m[1*4 + row] * o[c*4 + 1] +
					m[2*4 + row] * o[c*4 + 2] +
					m[3*4 + row] * o[c*4 + 3];
			}
		}
		memcpy(m, r, sizeof(m));
	}
};

// General 4x4 inverse. Returns false if the matrix is singular.
static bool InvertMatrix(const float *m, float *out)
{
	float inv[16];

	inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
	inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
	inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
	inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
	inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
	inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
	inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
	inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
	inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
	inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
	inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
	inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
	inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
	inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
	inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
	inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];

	float det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
	if (det == 0.f) return false;
	det = 1.f / det;
	for (int i = 0; i < 16; i++) out[i] = inv[i] * det;
	return true;
}

//==========================================================================
//
// Matrix stacks
//
//==========================================================================

enum
{
	MAT_MODELVIEW,
	MAT_PROJECTION,
	MAT_TEXTURE0,	// "TextureMatrix" in shaders: texture coordinate transform
	MAT_TEXTURE7,	// "WorldMatrix" in shaders: model-to-world transform for models
	NUM_MATRICES
};

static const int STACK_DEPTH = 32;

struct MatrixStack
{
	GLESMatrix stack[STACK_DEPTH];
	int depth;
	unsigned serial;	// bumped on every change, used to skip redundant uploads
};

static MatrixStack Matrices[NUM_MATRICES];
static unsigned SerialCounter;
static int CurrentMatrix = MAT_MODELVIEW;
static int ActiveTextureUnit = 0;
static int MatrixModeSetting = GLES_MODELVIEW;

static GLESMatrix &Top() { MatrixStack &s = Matrices[CurrentMatrix]; return s.stack[s.depth]; }
static void Changed() { Matrices[CurrentMatrix].serial = ++SerialCounter; }

static void SelectMatrix()
{
	switch (MatrixModeSetting)
	{
	case GLES_PROJECTION:	CurrentMatrix = MAT_PROJECTION; break;
	case GLES_TEXTURE:		CurrentMatrix = ActiveTextureUnit == 7 ? MAT_TEXTURE7 : MAT_TEXTURE0; break;
	default:				CurrentMatrix = MAT_MODELVIEW; break;
	}
}

void gles_MatrixMode(int mode)
{
	MatrixModeSetting = mode;
	SelectMatrix();
}

void gles_ActiveTexture(GLenum unit)
{
	ActiveTextureUnit = unit - GL_TEXTURE0;
	glActiveTexture(unit);
	SelectMatrix();
}

void gles_LoadIdentity() { Top().Identity(); Changed(); }

void gles_PushMatrix()
{
	MatrixStack &s = Matrices[CurrentMatrix];
	if (s.depth + 1 >= STACK_DEPTH) I_Error("gles_PushMatrix: stack overflow");
	s.stack[s.depth + 1] = s.stack[s.depth];
	s.depth++;
}

void gles_PopMatrix()
{
	MatrixStack &s = Matrices[CurrentMatrix];
	if (s.depth == 0) I_Error("gles_PopMatrix: stack underflow");
	s.depth--;
	Changed();
}

void gles_LoadMatrixf(const float *m) { memcpy(Top().m, m, sizeof(float) * 16); Changed(); }
void gles_MultMatrixf(const float *m) { Top().Multiply(m); Changed(); }

void gles_GetMatrix(int mode, float *out)
{
	int idx;
	switch (mode)
	{
	case GLES_PROJECTION:	idx = MAT_PROJECTION; break;
	case GLES_TEXTURE:		idx = ActiveTextureUnit == 7 ? MAT_TEXTURE7 : MAT_TEXTURE0; break;
	default:				idx = MAT_MODELVIEW; break;
	}
	MatrixStack &s = Matrices[idx];
	memcpy(out, s.stack[s.depth].m, sizeof(float) * 16);
}

void gles_Translatef(float x, float y, float z)
{
	float t[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, x,y,z,1 };
	gles_MultMatrixf(t);
}

void gles_Scalef(float x, float y, float z)
{
	float t[16] = { x,0,0,0, 0,y,0,0, 0,0,z,0, 0,0,0,1 };
	gles_MultMatrixf(t);
}

void gles_Rotatef(float angle, float x, float y, float z)
{
	float len = sqrtf(x*x + y*y + z*z);
	if (len == 0.f) return;
	x /= len; y /= len; z /= len;
	float a = angle * (float)(M_PI / 180.0);
	float c = cosf(a), s = sinf(a), ic = 1.f - c;
	float r[16] =
	{
		x*x*ic + c,		y*x*ic + z*s,	x*z*ic - y*s,	0,
		x*y*ic - z*s,	y*y*ic + c,		y*z*ic + x*s,	0,
		x*z*ic + y*s,	y*z*ic - x*s,	z*z*ic + c,		0,
		0,				0,				0,				1
	};
	gles_MultMatrixf(r);
}

void gles_Ortho(double l, double r, double b, double t, double n, double f)
{
	float o[16] =
	{
		(float)(2/(r-l)), 0, 0, 0,
		0, (float)(2/(t-b)), 0, 0,
		0, 0, (float)(-2/(f-n)), 0,
		(float)(-(r+l)/(r-l)), (float)(-(t+b)/(t-b)), (float)(-(f+n)/(f-n)), 1
	};
	gles_MultMatrixf(o);
}

void gles_Frustum(double l, double r, double b, double t, double n, double f)
{
	float o[16] =
	{
		(float)(2*n/(r-l)), 0, 0, 0,
		0, (float)(2*n/(t-b)), 0, 0,
		(float)((r+l)/(r-l)), (float)((t+b)/(t-b)), (float)(-(f+n)/(f-n)), -1,
		0, 0, (float)(-2*f*n/(f-n)), 0
	};
	gles_MultMatrixf(o);
}

void gles_Perspective(double fovy, double aspect, double znear, double zfar)
{
	double top = znear * tan(fovy * M_PI / 360.0);
	gles_Frustum(-top * aspect, top * aspect, -top, top, znear, zfar);
}

//==========================================================================
//
// Clip plane
//
//==========================================================================

static float ClipPlanes[GLES_MAX_CLIP_PLANES][4];
static bool ClipEnabled[GLES_MAX_CLIP_PLANES];
static unsigned ClipSerial = 1;

void gles_ClipPlane(int index, const double *p)
{
	if (index < 0 || index >= GLES_MAX_CLIP_PLANES) return;
	// Like glClipPlane: the plane is given in object space and transformed
	// into eye space by the inverse of the current modelview matrix.
	MatrixStack &s = Matrices[MAT_MODELVIEW];
	float inv[16];
	if (!InvertMatrix(s.stack[s.depth].m, inv)) return;
	for (int j = 0; j < 4; j++)
	{
		ClipPlanes[index][j] = (float)(p[0]*inv[j*4+0] + p[1]*inv[j*4+1] + p[2]*inv[j*4+2] + p[3]*inv[j*4+3]);
	}
	ClipSerial++;
}

void gles_EnableClipPlane(int index, bool on)
{
	if (index < 0 || index >= GLES_MAX_CLIP_PLANES) return;
	if (on != ClipEnabled[index]) { ClipEnabled[index] = on; ClipSerial++; }
}

bool gles_IsClipPlaneEnabled(int index)
{
	return index >= 0 && index < GLES_MAX_CLIP_PLANES && ClipEnabled[index];
}

static const float *ActiveClipPlane()
{
	static const float noclip[4] = { 0, 0, 0, 1 };
	for (int i = GLES_MAX_CLIP_PLANES - 1; i >= 0; i--)
	{
		if (ClipEnabled[i]) return ClipPlanes[i];
	}
	return noclip;
}

//==========================================================================
//
// Programs
//
//==========================================================================

struct ProgramInfo
{
	GLuint id;
	GLint uMatrix[NUM_MATRICES];
	GLint uNormalMatrix;
	GLint uClipPlane;
	unsigned matrixSerial[NUM_MATRICES];
	unsigned clipSerial;
};

static TArray<ProgramInfo> Programs;
static ProgramInfo *CurrentInfo;
static GLuint CurrentEngineProgram;	// 0 when the default program stands in
static GLuint DefaultProgram;

static const char *MatrixUniformNames[NUM_MATRICES] =
{
	"ModelViewMatrix", "ProjectionMatrix", "TextureMatrix", "WorldMatrix"
};

void gles_BindAttribLocations(GLuint program)
{
	glBindAttribLocation(program, GLES_ATTR_POSITION, "aPosition");
	glBindAttribLocation(program, GLES_ATTR_TEXCOORD, "aTexCoord");
	glBindAttribLocation(program, GLES_ATTR_COLOR, "aColor");
	glBindAttribLocation(program, GLES_ATTR_NORMAL, "aNormal");
	glBindAttribLocation(program, GLES_ATTR_TEXCOORD1, "aTexCoord1");
}

static ProgramInfo *GetProgramInfo(GLuint id)
{
	for (unsigned i = 0; i < Programs.Size(); i++)
	{
		if (Programs[i].id == id) return &Programs[i];
	}
	ProgramInfo info;
	info.id = id;
	for (int i = 0; i < NUM_MATRICES; i++)
	{
		info.uMatrix[i] = glGetUniformLocation(id, MatrixUniformNames[i]);
		info.matrixSerial[i] = 0;
	}
	info.uNormalMatrix = glGetUniformLocation(id, "NormalMatrix");
	info.uClipPlane = glGetUniformLocation(id, "ClipPlane");
	info.clipSerial = 0;
	Programs.Push(info);
	// Pointers into the array may move when it grows; callers refetch.
	CurrentInfo = NULL;
	return &Programs[Programs.Size() - 1];
}

void gles_UseProgram(GLuint program)
{
	CurrentEngineProgram = program;
	GLuint actual = program ? program : DefaultProgram;
	if (CurrentInfo == NULL || CurrentInfo->id != actual)
	{
		glUseProgram(actual);
		Stats.useprogram++;
		CurrentInfo = GetProgramInfo(actual);
	}
}

GLuint gles_CurrentProgram()
{
	return CurrentEngineProgram;
}

// Fixed-function replacement state for the default program.
static struct
{
	GLint uTextureEnabled, uTextureMode, uAlphaTest, uAlphaThreshold;
	GLint uFogEnabled, uFogColor, uFogDensity, uSphereMap, uBurnMode;
	bool textureEnabled;
	int textureMode;
	bool alphaTest;
	float alphaThreshold;
	bool fogEnabled;
	float fogColor[3];
	float fogDensity;
	bool sphereMap;
	bool burnMode;
	bool dirty;
} Fixed;

void gles_SetTextureEnabled(bool on) { if (Fixed.textureEnabled != on) { Fixed.textureEnabled = on; Fixed.dirty = true; } }
void gles_SetTextureMode(int mode) { if (Fixed.textureMode != mode) { Fixed.textureMode = mode; Fixed.dirty = true; } }
void gles_SetSphereMap(bool on) { if (Fixed.sphereMap != on) { Fixed.sphereMap = on; Fixed.dirty = true; } }
void gles_SetBurnMode(bool on) { if (Fixed.burnMode != on) { Fixed.burnMode = on; Fixed.dirty = true; } }

void gles_SetAlphaTest(bool on, float threshold)
{
	Fixed.alphaTest = on;
	Fixed.alphaThreshold = threshold;
	Fixed.dirty = true;
}

void gles_SetFog(bool on, float r, float g, float b, float density)
{
	Fixed.fogEnabled = on;
	Fixed.fogColor[0] = r; Fixed.fogColor[1] = g; Fixed.fogColor[2] = b;
	Fixed.fogDensity = density;
	Fixed.dirty = true;
}

// Uploads whatever the current program is missing before a draw.
static void PrepareDraw()
{
	if (CurrentInfo == NULL)
	{
		gles_UseProgram(CurrentEngineProgram);
	}
	ProgramInfo *info = CurrentInfo;

	for (int i = 0; i < NUM_MATRICES; i++)
	{
		MatrixStack &s = Matrices[i];
		if (info->uMatrix[i] >= 0 && info->matrixSerial[i] != s.serial)
		{
			glUniformMatrix4fv(info->uMatrix[i], 1, GL_FALSE, s.stack[s.depth].m);
			info->matrixSerial[i] = s.serial;
			if (i == MAT_MODELVIEW && info->uNormalMatrix >= 0)
			{
				// Normal matrix: inverse transpose of the modelview's upper 3x3.
				float inv[16], n[9];
				if (!InvertMatrix(s.stack[s.depth].m, inv))
				{
					GLESMatrix id; id.Identity(); memcpy(inv, id.m, sizeof(inv));
				}
				for (int c = 0; c < 3; c++)
					for (int r = 0; r < 3; r++)
						n[c*3 + r] = inv[r*4 + c];
				glUniformMatrix3fv(info->uNormalMatrix, 1, GL_FALSE, n);
			}
		}
	}
	if (info->uClipPlane >= 0 && info->clipSerial != ClipSerial)
	{
		glUniform4fv(info->uClipPlane, 1, ActiveClipPlane());
		info->clipSerial = ClipSerial;
	}
	if (info->id == DefaultProgram && Fixed.dirty)
	{
		glUniform1i(Fixed.uTextureEnabled, Fixed.textureEnabled);
		glUniform1i(Fixed.uTextureMode, Fixed.textureMode);
		glUniform1i(Fixed.uAlphaTest, Fixed.alphaTest);
		glUniform1f(Fixed.uAlphaThreshold, Fixed.alphaThreshold);
		glUniform1i(Fixed.uFogEnabled, Fixed.fogEnabled);
		glUniform3fv(Fixed.uFogColor, 1, Fixed.fogColor);
		glUniform1f(Fixed.uFogDensity, Fixed.fogDensity);
		glUniform1i(Fixed.uSphereMap, Fixed.sphereMap);
		glUniform1i(Fixed.uBurnMode, Fixed.burnMode);
		Fixed.dirty = false;
	}
}

//==========================================================================
//
// Shader translation: GLSL 1.20 (engine and mods) -> GLSL ES 3.00
//
//==========================================================================

static const char *VertexPrelude =
	"#version 300 es\n"
	"precision highp float;\n"
	"precision highp int;\n"
	"in vec4 aPosition;\n"
	"in vec2 aTexCoord;\n"
	"in vec4 aColor;\n"
	"in vec3 aNormal;\n"
	"in vec2 aTexCoord1;\n"
	"uniform mat4 ModelViewMatrix;\n"
	"uniform mat4 ProjectionMatrix;\n"
	"uniform mat4 TextureMatrix;\n"
	"uniform mat4 WorldMatrix;\n"
	"uniform mat3 NormalMatrix;\n"
	"uniform vec4 ClipPlane;\n"
	"out vec4 vTexCoord;\n"
	"out vec4 vTexCoord1;\n"
	"out vec4 vColor;\n"
	"out float vClipDist;\n";

static const char *VertexEpilogue =
	"\nvoid main()\n"
	"{\n"
	"	gles_main();\n"
	"	vClipDist = dot(ModelViewMatrix * (WorldMatrix * aPosition), ClipPlane);\n"
	"	gl_PointSize = 1.0;\n"
	"}\n";

static const char *FragmentPrelude =
	"#version 300 es\n"
	"precision highp float;\n"
	"precision highp int;\n"
	"in vec4 vTexCoord;\n"
	"in vec4 vTexCoord1;\n"
	"in vec4 vColor;\n"
	"in float vClipDist;\n"
	"out vec4 FragColor;\n";

static const char *FragmentEpilogue =
	"\nvoid main()\n"
	"{\n"
	"	if (vClipDist < 0.0) discard;\n"
	"	gles_main();\n"
	"}\n";

//==========================================================================
//
// Implicit int -> float conversion fixer
//
// Desktop GLSL 1.20 converts int to float implicitly (pow(x, 2), v * 2,
// f != 0); GLSL ES 3.00 rejects that. This pass finds integer literals and
// integer #defines that sit in a float context and turns them into floats.
// It is a heuristic: it promotes only when the partner operand, the
// enclosing call or the return type is known to be float, and otherwise
// leaves the literal alone (array indices, loop counters and int uniform
// comparisons must stay int).
//
//==========================================================================

namespace
{
	enum TokKind { TK_SPACE, TK_IDENT, TK_INT, TK_FLOAT, TK_OP, TK_PREPROC };
	enum TypeCat { CAT_UNKNOWN, CAT_FLOAT, CAT_INT };

	struct Tok
	{
		TokKind kind;
		std::string text;
		std::string replacement;	// non-empty if this token gets rewritten
	};

	std::vector<Tok> Tokenize(const std::string &s)
	{
		std::vector<Tok> out;
		size_t i = 0, n = s.size();
		bool lineStart = true;
		while (i < n)
		{
			char c = s[i];
			size_t start = i;
			if (c == '\n') { i++; out.push_back({ TK_SPACE, s.substr(start, 1), "" }); lineStart = true; continue; }
			if (isspace((unsigned char)c)) { while (i < n && isspace((unsigned char)s[i]) && s[i] != '\n') i++; out.push_back({ TK_SPACE, s.substr(start, i - start), "" }); continue; }
			if (c == '/' && i + 1 < n && s[i+1] == '/') { while (i < n && s[i] != '\n') i++; out.push_back({ TK_SPACE, s.substr(start, i - start), "" }); continue; }
			if (c == '/' && i + 1 < n && s[i+1] == '*') { size_t e = s.find("*/", i + 2); i = e == std::string::npos ? n : e + 2; out.push_back({ TK_SPACE, s.substr(start, i - start), "" }); continue; }
			if (c == '#' && lineStart)
			{
				// Whole preprocessor line (with continuations) as one token.
				while (i < n && s[i] != '\n') { if (s[i] == '\\' && i + 1 < n && s[i+1] == '\n') i++; i++; }
				out.push_back({ TK_PREPROC, s.substr(start, i - start), "" });
				continue;
			}
			lineStart = false;
			if (isalpha((unsigned char)c) || c == '_')
			{
				while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '_')) i++;
				out.push_back({ TK_IDENT, s.substr(start, i - start), "" });
				continue;
			}
			if (isdigit((unsigned char)c) || (c == '.' && i + 1 < n && isdigit((unsigned char)s[i+1])))
			{
				bool isfloat = false;
				if (c == '0' && i + 1 < n && (s[i+1] == 'x' || s[i+1] == 'X'))
				{
					i += 2; while (i < n && isxdigit((unsigned char)s[i])) i++;
				}
				else
				{
					while (i < n && isdigit((unsigned char)s[i])) i++;
					if (i < n && s[i] == '.') { isfloat = true; i++; while (i < n && isdigit((unsigned char)s[i])) i++; }
					if (i < n && (s[i] == 'e' || s[i] == 'E')) { isfloat = true; i++; if (i < n && (s[i] == '+' || s[i] == '-')) i++; while (i < n && isdigit((unsigned char)s[i])) i++; }
				}
				if (i < n && (s[i] == 'f' || s[i] == 'F')) { isfloat = true; i++; }
				bool unsignedsuffix = i < n && (s[i] == 'u' || s[i] == 'U');
				if (unsignedsuffix) i++;
				out.push_back({ isfloat ? TK_FLOAT : (unsignedsuffix ? TK_OP : TK_INT), s.substr(start, i - start), "" });
				continue;
			}
			static const char *ops2[] = { "<=", ">=", "==", "!=", "+=", "-=", "*=", "/=", "&&", "||", "++", "--", "<<", ">>" };
			bool matched = false;
			for (const char *op : ops2)
			{
				if (s.compare(i, 2, op) == 0) { out.push_back({ TK_OP, op, "" }); i += 2; matched = true; break; }
			}
			if (matched) continue;
			out.push_back({ TK_OP, std::string(1, c), "" });
			i++;
		}
		return out;
	}

	TypeCat CategoryOfType(const std::string &t)
	{
		if (t == "float" || t == "vec2" || t == "vec3" || t == "vec4" || t == "mat2" || t == "mat3" || t == "mat4") return CAT_FLOAT;
		if (t == "int" || t == "ivec2" || t == "ivec3" || t == "ivec4" || t == "uint" || t == "uvec2" || t == "uvec3" || t == "uvec4") return CAT_INT;
		return CAT_UNKNOWN;
	}
	bool IsTypeName(const std::string &t)
	{
		return CategoryOfType(t) != CAT_UNKNOWN || t == "bool" || t == "bvec2" || t == "bvec3" || t == "bvec4" || t == "void" || t == "sampler2D";
	}

	// Built-ins that only take floating-point arguments.
	bool IsFloatOnlyBuiltin(const std::string &f)
	{
		static const char *names[] = { "pow", "exp", "exp2", "log", "log2", "sqrt", "inversesqrt", "sin", "cos", "tan",
			"asin", "acos", "atan", "radians", "degrees", "mix", "smoothstep", "step", "fract", "floor", "ceil", "mod",
			"length", "distance", "dot", "normalize", "reflect", "refract", "cross", "texture", "textureLod", "trunc", "round" };
		for (const char *n : names) if (f == n) return true;
		return false;
	}
	// Built-ins with both int and float overloads: promote if another argument is float.
	bool IsMixedBuiltin(const std::string &f)
	{
		return f == "max" || f == "min" || f == "clamp" || f == "abs" || f == "sign";
	}
	// Built-ins that return float.
	bool ReturnsFloat(const std::string &f)
	{
		return IsFloatOnlyBuiltin(f) && f != "texture" ? true : (f == "texture" || f == "textureLod");
	}

	struct IntFixer
	{
		std::vector<Tok> &t;
		std::map<std::string, TypeCat> vars;
		std::map<std::string, TypeCat> funcs;
		std::map<std::string, std::vector<TypeCat>> funcParams;
		std::set<std::string> intDefines;

		IntFixer(std::vector<Tok> &toks) : t(toks) {}

		int Next(int i) const { do i++; while (i < (int)t.size() && t[i].kind == TK_SPACE); return i; }
		int Prev(int i) const { do i--; while (i >= 0 && t[i].kind == TK_SPACE); return i; }
		bool Is(int i, const char *s) const { return i >= 0 && i < (int)t.size() && t[i].text == s; }

		void Declare(std::map<std::string, TypeCat> &m, const std::string &name, TypeCat c)
		{
			auto it = m.find(name);
			if (it == m.end()) m[name] = c;
			else if (it->second != c) it->second = CAT_UNKNOWN;	// conflicting declarations: don't guess
		}

		void CollectDeclarations()
		{
			for (size_t i = 0; i < t.size(); i++)
			{
				if (t[i].kind == TK_PREPROC)
				{
					// "#define NAME <int literal>"
					std::regex re(R"(^\s*#\s*define\s+(\w+)\s+(-?\d+)\s*$)");
					std::smatch m;
					if (std::regex_match(t[i].text, m, re)) intDefines.insert(m[1]);
					continue;
				}
				if (t[i].kind != TK_IDENT || !IsTypeName(t[i].text)) continue;
				TypeCat cat = CategoryOfType(t[i].text);
				int j = Next(i);
				if (j >= (int)t.size() || t[j].kind != TK_IDENT) continue;
				int k = Next(j);
				if (Is(k, "("))
				{
					// Function declaration: record return type and parameter types.
					Declare(funcs, t[j].text, cat);
					std::vector<TypeCat> params;
					int depth = 0;
					for (int m = k; m < (int)t.size(); m++)
					{
						if (t[m].text == "(") depth++;
						else if (t[m].text == ")") { if (--depth == 0) break; }
						else if (depth == 1 && t[m].kind == TK_IDENT && IsTypeName(t[m].text) && t[m].text != "void")
						{
							int pn = Next(m);
							if (pn < (int)t.size() && t[pn].kind == TK_IDENT)
							{
								params.push_back(CategoryOfType(t[m].text));
								Declare(vars, t[pn].text, CategoryOfType(t[m].text));
							}
						}
					}
					funcParams[t[j].text] = params;
					continue;
				}
				// Variable declaration list: "type a = ..., b, c[4];"
				Declare(vars, t[j].text, cat);
				int depth = 0;
				for (int m = k; m < (int)t.size(); m++)
				{
					const std::string &x = t[m].text;
					if (x == "(" || x == "[" || x == "{") depth++;
					else if (x == ")" || x == "]" || x == "}") { if (--depth < 0) break; }
					else if (x == ";") break;
					else if (depth == 0 && x == ",")
					{
						int nm = Next(m);
						if (nm < (int)t.size() && t[nm].kind == TK_IDENT) Declare(vars, t[nm].text, cat);
					}
				}
			}
		}

		int MatchBackward(int i, const char *open, const char *close) const
		{
			int depth = 0;
			for (; i >= 0; i--)
			{
				if (t[i].text == close) depth++;
				else if (t[i].text == open) { if (--depth == 0) return i; }
			}
			return -1;
		}
		int MatchForward(int i, const char *open, const char *close) const
		{
			int depth = 0;
			for (; i < (int)t.size(); i++)
			{
				if (t[i].text == open) depth++;
				else if (t[i].text == close) { if (--depth == 0) return i; }
			}
			return -1;
		}

		TypeCat CallCategory(const std::string &f) const
		{
			TypeCat c = CategoryOfType(f);			// constructor
			if (c != CAT_UNKNOWN) return c;
			if (ReturnsFloat(f)) return CAT_FLOAT;
			auto it = funcs.find(f);
			return it != funcs.end() ? it->second : CAT_UNKNOWN;
		}

		TypeCat IdentCategory(const std::string &name) const
		{
			if (intDefines.count(name)) return CAT_INT;
			auto it = vars.find(name);
			return it != vars.end() ? it->second : CAT_UNKNOWN;
		}

		// Type of the token range [a, b]: float if anything in it is float.
		TypeCat RangeCategory(int a, int b) const
		{
			TypeCat result = CAT_UNKNOWN;
			for (int i = a; i <= b; i++)
			{
				if (t[i].kind == TK_FLOAT) return CAT_FLOAT;
				if (t[i].kind == TK_IDENT)
				{
					int n = Next(i);
					TypeCat c = Is(n, "(") ? CallCategory(t[i].text) : IdentCategory(t[i].text);
					if (c == CAT_FLOAT) return CAT_FLOAT;
					if (c == CAT_INT) result = CAT_INT;
				}
			}
			return result;
		}

		// Category of the operand that ends at token i (left of an operator).
		TypeCat LeftOperand(int i) const
		{
			if (i < 0) return CAT_UNKNOWN;
			if (t[i].kind == TK_FLOAT) return CAT_FLOAT;
			if (t[i].kind == TK_INT) return CAT_INT;
			if (t[i].text == "]")
			{
				int o = MatchBackward(i, "[", "]");
				return o > 0 ? LeftOperand(Prev(o)) : CAT_UNKNOWN;
			}
			if (t[i].text == ")")
			{
				int o = MatchBackward(i, "(", ")");
				if (o < 0) return CAT_UNKNOWN;
				int f = Prev(o);
				if (f >= 0 && t[f].kind == TK_IDENT) return CallCategory(t[f].text);
				return RangeCategory(o + 1, i - 1);
			}
			if (t[i].kind == TK_IDENT)
			{
				// Walk back over a swizzle / member chain to the base name.
				int base = i;
				while (Is(Prev(base), ".")) { int p = Prev(Prev(base)); if (p < 0) break; if (t[p].text == ")" || t[p].text == "]") return LeftOperand(p); base = p; }
				return IdentCategory(t[base].text);
			}
			return CAT_UNKNOWN;
		}

		// Category of the operand that starts at token i (right of an operator).
		TypeCat RightOperand(int i) const
		{
			if (i >= (int)t.size()) return CAT_UNKNOWN;
			if (t[i].text == "-" || t[i].text == "+") return RightOperand(Next(i));
			if (t[i].kind == TK_FLOAT) return CAT_FLOAT;
			if (t[i].kind == TK_INT) return CAT_INT;
			if (t[i].text == "(")
			{
				int c = MatchForward(i, "(", ")");
				return c > 0 ? RangeCategory(i + 1, c - 1) : CAT_UNKNOWN;
			}
			if (t[i].kind == TK_IDENT)
			{
				int n = Next(i);
				if (Is(n, "(")) return CallCategory(t[i].text);
				return IdentCategory(t[i].text);
			}
			return CAT_UNKNOWN;
		}

		static bool IsBinaryOp(const std::string &o)
		{
			static const char *ops[] = { "+", "-", "*", "/", "<", ">", "<=", ">=", "==", "!=", "=", "+=", "-=", "*=", "/=" };
			for (const char *x : ops) if (o == x) return true;
			return false;
		}

		bool FloatContext(int i, TypeCat returnCat) const
		{
			int p = Prev(i), n = Next(i);
			if (Is(p, "[") && Is(n, "]")) return false;

			// Binary operator to the left. A '-' or '+' that itself follows an
			// operator is unary: look past it.
			if (p >= 0 && t[p].kind == TK_OP && IsBinaryOp(t[p].text))
			{
				int pp = Prev(p);
				bool unary = (t[p].text == "-" || t[p].text == "+") && (pp < 0 || (t[pp].kind == TK_OP && t[pp].text != ")" && t[pp].text != "]"));
				if (unary) { p = pp; }
				if (p >= 0 && t[p].kind == TK_OP && IsBinaryOp(t[p].text) && LeftOperand(Prev(p)) == CAT_FLOAT) return true;
			}
			// Binary operator to the right.
			if (n < (int)t.size() && t[n].kind == TK_OP && IsBinaryOp(t[n].text) && t[n].text != "=" &&
				RightOperand(Next(n)) == CAT_FLOAT) return true;

			// "return <int>" in a function returning float.
			if (Is(p, "return") && Is(n, ";") && returnCat == CAT_FLOAT) return true;

			// Argument of a call.
			int depth = 0, argindex = 0;
			for (int k = p; k >= 0; k--)
			{
				const std::string &x = t[k].text;
				if (x == ")" || x == "]") depth++;
				else if (x == "[") { if (depth == 0) return false; depth--; }
				else if (x == "(")
				{
					if (depth > 0) { depth--; continue; }
					int f = Prev(k);
					if (f < 0 || t[f].kind != TK_IDENT) return false;
					const std::string &fn = t[f].text;
					if (IsFloatOnlyBuiltin(fn)) return true;
					if (IsMixedBuiltin(fn))
					{
						int c = MatchForward(k, "(", ")");
						return c > 0 && RangeCategory(k + 1, c - 1) == CAT_FLOAT;
					}
					auto it = funcParams.find(fn);
					if (it != funcParams.end() && argindex < (int)it->second.size()) return it->second[argindex] == CAT_FLOAT;
					return false;
				}
				else if (depth == 0 && x == ",") argindex++;
				else if (depth == 0 && (x == ";" || x == "{" || x == "}")) return false;
			}
			return false;
		}

		void Run()
		{
			CollectDeclarations();
			TypeCat returnCat = CAT_UNKNOWN;
			int braceDepth = 0;
			for (int i = 0; i < (int)t.size(); i++)
			{
				const std::string &x = t[i].text;
				if (t[i].kind == TK_IDENT && braceDepth == 0 && IsTypeName(x))
				{
					int j = Next(i);
					if (j < (int)t.size() && t[j].kind == TK_IDENT && Is(Next(j), "(")) returnCat = CategoryOfType(x);
				}
				if (x == "{") braceDepth++;
				else if (x == "}") braceDepth--;

				bool intlike = t[i].kind == TK_INT || (t[i].kind == TK_IDENT && intDefines.count(x));
				if (!intlike || braceDepth == 0) continue;	// leave global declarations alone (array sizes)
				if (!FloatContext(i, returnCat)) continue;
				t[i].replacement = t[i].kind == TK_INT ? x + ".0" : "float(" + x + ")";
			}
		}
	};
}

static std::string FixImplicitIntConversions(const std::string &src)
{
	std::vector<Tok> toks = Tokenize(src);
	IntFixer fixer(toks);
	fixer.Run();
	std::string out;
	out.reserve(src.size() + 256);
	for (const Tok &tk : toks) out += tk.replacement.empty() ? tk.text : tk.replacement;
	return out;
}

FString gles_TranslateShader(const FString &source, bool fragment)
{
	std::string s = source.GetChars();

	struct Rule { const char *pattern; const char *replacement; };

	// Order matters: compound expressions first, then the plain builtins.
	static const Rule common[] =
	{
		{ R"(\btexture2D\s*\()", "texture(" },
		{ R"(\btexture2DLod\s*\()", "textureLod(" },
		{ R"(\bgl_TexCoord\s*\[\s*0\s*\])", "vTexCoord" },
		{ R"(\bgl_TexCoord\s*\[\s*1\s*\])", "vTexCoord1" },
		{ R"(\bvoid\s+main\s*\()", "void gles_main(" },
	};
	static const Rule vertex[] =
	{
		{ R"(\bftransform\s*\(\s*\))", "(ProjectionMatrix * (ModelViewMatrix * aPosition))" },
		{ R"(\bgl_ModelViewProjectionMatrix\b)", "(ProjectionMatrix * ModelViewMatrix)" },
		{ R"(\bgl_ModelViewMatrix\b)", "ModelViewMatrix" },
		{ R"(\bgl_ProjectionMatrix\b)", "ProjectionMatrix" },
		{ R"(\bgl_TextureMatrix\s*\[\s*7\s*\])", "WorldMatrix" },
		{ R"(\bgl_TextureMatrix\s*\[\s*0\s*\])", "TextureMatrix" },
		{ R"(\bgl_TextureMatrix\s*\[\s*1\s*\])", "TextureMatrix" },
		{ R"(\bgl_NormalMatrix\b)", "NormalMatrix" },
		{ R"(\bgl_MultiTexCoord0\b)", "vec4(aTexCoord, 0.0, 1.0)" },
		{ R"(\bgl_Vertex\b)", "aPosition" },
		{ R"(\bgl_Normal\b)", "aNormal" },
		{ R"(\bgl_FrontColor\b)", "vColor" },
		{ R"(\bgl_Color\b)", "aColor" },
		// The clip plane is handled by the epilogue.
		{ R"(\bgl_ClipVertex\s*=[^;]*;)", "" },
		{ R"(\battribute\b)", "in" },
		{ R"(\bvarying\b)", "out" },
	};
	static const Rule frag[] =
	{
		{ R"(\bgl_FragColor\b)", "FragColor" },
		{ R"(\bgl_Color\b)", "vColor" },
		{ R"(\bvarying\b)", "in" },
	};

	auto apply = [&s](const Rule *rules, size_t count)
	{
		for (size_t i = 0; i < count; i++)
		{
			std::regex re(rules[i].pattern);
			s = std::regex_replace(s, re, rules[i].replacement);
		}
	};

	// Line-based cleanup (std::regex has no multiline mode in C++14):
	// drop #version/#extension directives, which the prelude replaces.
	{
		std::string out;
		size_t pos = 0;
		std::regex directive(R"(^[ \t]*#[ \t]*(version|extension)\b.*$)");
		while (pos <= s.size())
		{
			size_t nl = s.find('\n', pos);
			std::string line = s.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
			if (!std::regex_match(line, directive)) out += line;
			if (nl == std::string::npos) break;
			out += '\n';
			pos = nl + 1;
		}
		s = out;
	}

	apply(common, countof(common));
	if (fragment) apply(frag, countof(frag));
	else apply(vertex, countof(vertex));

	// The prelude declares the shared varyings; drop the shader's own
	// declarations of the ones we provide so they aren't declared twice.
	static const char *provided[] = { "vTexCoord", "vTexCoord1", "vColor" };
	for (const char *name : provided)
	{
		std::regex decl(std::string(R"(\b(in|out)\s+vec4\s+)") + name + R"(\s*;)");
		s = std::regex_replace(s, decl, "");
	}

	s = FixImplicitIntConversions(s);

	FString result = fragment ? FragmentPrelude : VertexPrelude;
	result << s.c_str() << (fragment ? FragmentEpilogue : VertexEpilogue);
	return result;
}

//==========================================================================
//
// Default program: stands in for the fixed-function pipeline
//
//==========================================================================

static const char *DefaultVertexBody =
	"uniform int SphereMap;\n"
	"out float vFogDist;\n"
	"void gles_main()\n"
	"{\n"
	"	vec4 eye = ModelViewMatrix * (WorldMatrix * aPosition);\n"
	"	vColor = aColor;\n"
	"	if (SphereMap != 0)\n"
	"	{\n"
	"		vec3 u = normalize(eye.xyz);\n"
	"		vec3 n = normalize(NormalMatrix * aNormal);\n"
	"		vec3 r = reflect(u, n);\n"
	"		float m = 2.0 * sqrt(r.x*r.x + r.y*r.y + (r.z+1.0)*(r.z+1.0));\n"
	"		vTexCoord = vec4(r.x/m + 0.5, r.y/m + 0.5, 0.0, 1.0);\n"
	"	}\n"
	"	else\n"
	"	{\n"
	"		vTexCoord = TextureMatrix * vec4(aTexCoord, 0.0, 1.0);\n"
	"	}\n"
	"	vTexCoord1 = vec4(aTexCoord1, 0.0, 1.0);\n"
	"	vFogDist = abs(eye.z / eye.w);\n"
	"	gl_Position = ProjectionMatrix * eye;\n"
	"}\n";

static const char *DefaultFragmentBody =
	"uniform sampler2D tex;\n"
	"uniform sampler2D tex1;\n"
	"uniform int BurnMode;\n"
	"uniform int TextureEnabled;\n"
	"uniform int TextureMode;\n"
	"uniform int AlphaTest;\n"
	"uniform float AlphaThreshold;\n"
	"uniform int FogEnabled;\n"
	"uniform vec3 FogColor;\n"
	"uniform float FogDensity;\n"
	"in float vFogDist;\n"
	"void gles_main()\n"
	"{\n"
	"	vec4 c = vColor;\n"
	"	if (BurnMode != 0)\n"
	"	{\n"
	"		c = vec4(texture(tex1, vTexCoord1.st).rgb, texture(tex, vTexCoord.st).a * vColor.a);\n"
	"	}\n"
	"	else if (TextureEnabled != 0)\n"
	"	{\n"
	"		vec4 t = texture(tex, vTexCoord.st);\n"
	// TM_MASK = 1, TM_OPAQUE = 2, TM_INVERT = 4, TM_INVERTOPAQUE = 6
	"		if (TextureMode == 1) c = vec4(c.rgb, c.a * t.a);\n"
	"		else if (TextureMode == 2) c = vec4(c.rgb * t.rgb, c.a);\n"
	"		else if (TextureMode == 4) c = vec4(c.rgb * (1.0 - t.rgb), c.a * t.a);\n"
	"		else if (TextureMode == 6) c = vec4(c.rgb * (1.0 - t.rgb), c.a);\n"
	"		else c *= t;\n"
	"	}\n"
	"	if (AlphaTest != 0 && !(c.a > AlphaThreshold)) discard;\n"
	"	if (FogEnabled != 0)\n"
	"	{\n"
	// GL_EXP fog, as the fixed-function path used
	"		float f = clamp(exp(-FogDensity * vFogDist), 0.0, 1.0);\n"
	"		c.rgb = mix(FogColor, c.rgb, f);\n"
	"	}\n"
	"	FragColor = c;\n"
	"}\n";

static GLuint CompileStage(GLenum type, const char *src, const char *what)
{
	GLuint sh = glCreateShader(type);
	glShaderSource(sh, 1, &src, NULL);
	glCompileShader(sh);
	GLint ok = 0;
	glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
	if (!ok)
	{
		char log[4096];
		glGetShaderInfoLog(sh, sizeof(log), NULL, log);
		I_FatalError("GLES3 %s shader failed to compile:\n%s", what, log);
	}
	return sh;
}

static GLuint BuildDefaultProgram()
{
	FString vs = VertexPrelude, fs = FragmentPrelude;
	vs << DefaultVertexBody << VertexEpilogue;
	fs << DefaultFragmentBody << FragmentEpilogue;

	GLuint v = CompileStage(GL_VERTEX_SHADER, vs.GetChars(), "default vertex");
	GLuint f = CompileStage(GL_FRAGMENT_SHADER, fs.GetChars(), "default fragment");
	GLuint p = glCreateProgram();
	glAttachShader(p, v);
	glAttachShader(p, f);
	gles_BindAttribLocations(p);
	glLinkProgram(p);
	GLint ok = 0;
	glGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (!ok)
	{
		char log[4096];
		glGetProgramInfoLog(p, sizeof(log), NULL, log);
		I_FatalError("GLES3 default program failed to link:\n%s", log);
	}
	glDeleteShader(v);
	glDeleteShader(f);

	glUseProgram(p);
	glUniform1i(glGetUniformLocation(p, "tex"), 0);
	glUniform1i(glGetUniformLocation(p, "tex1"), 1);
	Fixed.uBurnMode = glGetUniformLocation(p, "BurnMode");
	Fixed.uTextureEnabled = glGetUniformLocation(p, "TextureEnabled");
	Fixed.uTextureMode = glGetUniformLocation(p, "TextureMode");
	Fixed.uAlphaTest = glGetUniformLocation(p, "AlphaTest");
	Fixed.uAlphaThreshold = glGetUniformLocation(p, "AlphaThreshold");
	Fixed.uFogEnabled = glGetUniformLocation(p, "FogEnabled");
	Fixed.uFogColor = glGetUniformLocation(p, "FogColor");
	Fixed.uFogDensity = glGetUniformLocation(p, "FogDensity");
	Fixed.uSphereMap = glGetUniformLocation(p, "SphereMap");
	return p;
}

//==========================================================================
//
// Immediate mode
//
//==========================================================================

struct GLESVertex
{
	float x, y, z;
	float u, v;
	unsigned char c[4];
	float nx, ny, nz;
	float u1, v1;
};

static TArray<GLESVertex> Batch;
static TArray<GLESVertex> QuadScratch;
static GLenum BatchMode;
static bool InBatch;
static GLESVertex Current = { 0,0,0, 0,0, {255,255,255,255}, 0,0,1, 0,0 };
static GLuint StreamVBO;
static const unsigned STREAM_CAPACITY = 1 << 17;	// vertices (~6 MB)
static unsigned StreamPos = STREAM_CAPACITY;		// forces allocation on first use

// Which vertex layout the position/texcoord attributes currently point at.
enum { SOURCE_NONE, SOURCE_STREAM, SOURCE_EXTERNAL };
static int BoundSource = SOURCE_NONE;
static struct { GLuint vbo; int stride, posoffset, uvoffset; } External;

void gles_Begin(GLenum mode)
{
	BatchMode = mode;
	InBatch = true;
	Batch.Clear();
}

void gles_TexCoord2f(float u, float v) { Current.u = u; Current.v = v; }
void gles_Normal3f(float x, float y, float z) { Current.nx = x; Current.ny = y; Current.nz = z; }

void gles_MultiTexCoord2f(GLenum unit, float u, float v)
{
	if (unit == GL_TEXTURE1) { Current.u1 = u; Current.v1 = v; }
	else { Current.u = u; Current.v = v; }
}

void gles_Color4f(float r, float g, float b, float a)
{
	auto conv = [](float f) -> unsigned char
	{
		if (f <= 0.f) return 0;
		if (f >= 1.f) return 255;
		return (unsigned char)(f * 255.f + 0.5f);
	};
	Current.c[0] = conv(r); Current.c[1] = conv(g); Current.c[2] = conv(b); Current.c[3] = conv(a);
	if (!InBatch)
	{
		// Applies to arrays drawn without a colour array too.
		glVertexAttrib4f(GLES_ATTR_COLOR, r, g, b, a);
	}
}

void gles_Vertex3f(float x, float y, float z)
{
	Current.x = x; Current.y = y; Current.z = z;
	Batch.Push(Current);
}

void gles_End()
{
	InBatch = false;
	if (Batch.Size() == 0) return;

	GLESVertex *data = &Batch[0];
	unsigned count = Batch.Size();
	GLenum mode = BatchMode;

	if (mode == GLES_QUADS)
	{
		// Split each quad into two triangles.
		QuadScratch.Clear();
		for (unsigned i = 0; i + 3 < count; i += 4)
		{
			QuadScratch.Push(data[i]); QuadScratch.Push(data[i+1]); QuadScratch.Push(data[i+2]);
			QuadScratch.Push(data[i]); QuadScratch.Push(data[i+2]); QuadScratch.Push(data[i+3]);
		}
		if (QuadScratch.Size() == 0) return;
		data = &QuadScratch[0];
		count = QuadScratch.Size();
		mode = GL_TRIANGLES;
	}

	PrepareDraw();

	// Batches are appended to one large stream buffer and drawn with a
	// vertex offset, so the attribute layout is set once rather than per
	// batch. When the buffer is full its storage is orphaned (the driver
	// keeps the old one alive for in-flight draws) and writing restarts at 0.
	glBindBuffer(GL_ARRAY_BUFFER, StreamVBO);
	// Stream mode. "ring" appends to one big buffer; "orphan" gives every
	// batch fresh storage. Native drivers are fastest with the ring (about
	// 2x), but WebGL stalls when a buffer that earlier draws in the frame
	// still use is written again, so the browser build orphans (12 -> 55 fps
	// measured). GLES_STREAM=ring|orphan overrides the default.
	static int orphanEveryBatch = -1;
	if (orphanEveryBatch < 0)
	{
		const char *m = getenv("GLES_STREAM");
#ifdef __EMSCRIPTEN__
		orphanEveryBatch = !(m && !strcmp(m, "ring"));
#else
		orphanEveryBatch = m && !strcmp(m, "orphan");
#endif
	}
	if (orphanEveryBatch || StreamPos + count > STREAM_CAPACITY)
	{
		unsigned size = orphanEveryBatch ? count : (count > STREAM_CAPACITY ? count : STREAM_CAPACITY);
		glBufferData(GL_ARRAY_BUFFER, size * sizeof(GLESVertex), NULL, GL_STREAM_DRAW);
		StreamPos = 0;
	}
	glBufferSubData(GL_ARRAY_BUFFER, StreamPos * sizeof(GLESVertex), count * sizeof(GLESVertex), data);

	if (BoundSource != SOURCE_STREAM)
	{
		glVertexAttribPointer(GLES_ATTR_POSITION, 3, GL_FLOAT, GL_FALSE, sizeof(GLESVertex), (void*)offsetof(GLESVertex, x));
		glVertexAttribPointer(GLES_ATTR_TEXCOORD, 2, GL_FLOAT, GL_FALSE, sizeof(GLESVertex), (void*)offsetof(GLESVertex, u));
		glVertexAttribPointer(GLES_ATTR_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(GLESVertex), (void*)offsetof(GLESVertex, c));
		glVertexAttribPointer(GLES_ATTR_NORMAL, 3, GL_FLOAT, GL_FALSE, sizeof(GLESVertex), (void*)offsetof(GLESVertex, nx));
		glVertexAttribPointer(GLES_ATTR_TEXCOORD1, 2, GL_FLOAT, GL_FALSE, sizeof(GLESVertex), (void*)offsetof(GLESVertex, u1));
		glEnableVertexAttribArray(GLES_ATTR_TEXCOORD1);
		glEnableVertexAttribArray(GLES_ATTR_POSITION);
		glEnableVertexAttribArray(GLES_ATTR_TEXCOORD);
		glEnableVertexAttribArray(GLES_ATTR_COLOR);
		glEnableVertexAttribArray(GLES_ATTR_NORMAL);
		BoundSource = SOURCE_STREAM;
	}

	glDrawArrays(mode, StreamPos, count);
	StreamPos += count;
	Stats.batches++;
	Stats.batchverts += count;
	if (getenv("GLES_STATS") && count >= 2000)
	{
		static unsigned lastreport;
		unsigned now = I_MSTime();
		if (now - lastreport > 2000) { lastreport = now; Printf("GLES big batch: mode %u, %u verts\n", mode, count); }
	}
}

void gles_SetVertexSource(GLuint vbo, int stride, int posoffset, int uvoffset)
{
	External.vbo = vbo;
	External.stride = stride;
	External.posoffset = posoffset;
	External.uvoffset = uvoffset;
	BoundSource = SOURCE_NONE;
}

void gles_DrawArrays(GLenum mode, int first, int count)
{
	PrepareDraw();
	if (BoundSource != SOURCE_EXTERNAL)
	{
		glBindBuffer(GL_ARRAY_BUFFER, External.vbo);
		glVertexAttribPointer(GLES_ATTR_POSITION, 3, GL_FLOAT, GL_FALSE, External.stride, (void*)(intptr_t)External.posoffset);
		glVertexAttribPointer(GLES_ATTR_TEXCOORD, 2, GL_FLOAT, GL_FALSE, External.stride, (void*)(intptr_t)External.uvoffset);
		glEnableVertexAttribArray(GLES_ATTR_POSITION);
		glEnableVertexAttribArray(GLES_ATTR_TEXCOORD);
		glDisableVertexAttribArray(GLES_ATTR_COLOR);
		glDisableVertexAttribArray(GLES_ATTR_NORMAL);
		glDisableVertexAttribArray(GLES_ATTR_TEXCOORD1);
		glBindBuffer(GL_ARRAY_BUFFER, 0);
		BoundSource = SOURCE_EXTERNAL;
	}
	// With the colour array off, the current colour is a constant attribute.
	glVertexAttrib4f(GLES_ATTR_COLOR, Current.c[0]/255.f, Current.c[1]/255.f, Current.c[2]/255.f, Current.c[3]/255.f);
	glVertexAttrib3f(GLES_ATTR_NORMAL, Current.nx, Current.ny, Current.nz);
	glDrawArrays(mode, first, count);
	Stats.arraydraws++;
}

void gles_DrawElementsFrom(GLenum mode, GLuint vbo, int stride, intptr_t posoffset, intptr_t uvoffset,
	GLuint ibo, int count, GLenum indextype)
{
	PrepareDraw();
	glBindBuffer(GL_ARRAY_BUFFER, vbo);
	glVertexAttribPointer(GLES_ATTR_POSITION, 3, GL_FLOAT, GL_FALSE, stride, (void*)posoffset);
	glVertexAttribPointer(GLES_ATTR_TEXCOORD, 2, GL_FLOAT, GL_FALSE, stride, (void*)uvoffset);
	glEnableVertexAttribArray(GLES_ATTR_POSITION);
	glEnableVertexAttribArray(GLES_ATTR_TEXCOORD);
	glDisableVertexAttribArray(GLES_ATTR_COLOR);
	glDisableVertexAttribArray(GLES_ATTR_NORMAL);
	glDisableVertexAttribArray(GLES_ATTR_TEXCOORD1);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
	BoundSource = SOURCE_NONE;	// the next stream or external draw rebinds its own layout

	glVertexAttrib4f(GLES_ATTR_COLOR, Current.c[0]/255.f, Current.c[1]/255.f, Current.c[2]/255.f, Current.c[3]/255.f);
	glVertexAttrib3f(GLES_ATTR_NORMAL, Current.nx, Current.ny, Current.nz);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
	glDrawElements(mode, count, indextype, NULL);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
	Stats.arraydraws++;
}

//==========================================================================
//
// Setup
//
//==========================================================================

static struct
{
	GLuint fbo, color, depth;
	int width, height;
	int dwidth, dheight;
} Backbuffer;

static void FreeBackbuffer()
{
	if (Backbuffer.fbo) glDeleteFramebuffers(1, &Backbuffer.fbo);
	if (Backbuffer.color) glDeleteRenderbuffers(1, &Backbuffer.color);
	if (Backbuffer.depth) glDeleteRenderbuffers(1, &Backbuffer.depth);
	Backbuffer.fbo = Backbuffer.color = Backbuffer.depth = 0;
}

void gles_SetupBackbuffer(int width, int height, int dwidth, int dheight)
{
	FreeBackbuffer();
	Backbuffer.width = width;
	Backbuffer.height = height;
	Backbuffer.dwidth = dwidth;
	Backbuffer.dheight = dheight;

	if (width != dwidth || height != dheight)
	{
		glGenRenderbuffers(1, &Backbuffer.color);
		glBindRenderbuffer(GL_RENDERBUFFER, Backbuffer.color);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
		glGenRenderbuffers(1, &Backbuffer.depth);
		glBindRenderbuffer(GL_RENDERBUFFER, Backbuffer.depth);
		glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
		glBindRenderbuffer(GL_RENDERBUFFER, 0);

		glGenFramebuffers(1, &Backbuffer.fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, Backbuffer.fbo);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, Backbuffer.color);
		glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, Backbuffer.depth);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		{
			Printf(TEXTCOLOR_RED "GLES3: backbuffer FBO incomplete, drawing directly\n");
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
			FreeBackbuffer();
			return;
		}
		Printf("GLES3: rendering %dx%d, scaled to %dx%d drawable\n", width, height, dwidth, dheight);
	}
	gles_BindDefaultFramebuffer();
}

void gles_BindDefaultFramebuffer()
{
	glBindFramebuffer(GL_FRAMEBUFFER, Backbuffer.fbo);
}

void gles_FrameStats()
{
	static int enabled = -1;
	static unsigned frames, lastms;
	static double sums[5];
	if (enabled < 0) enabled = getenv("GLES_STATS") != NULL;
	if (!enabled) return;
	frames++;
	sums[0] += Stats.batches; sums[1] += Stats.batchverts; sums[2] += Stats.arraydraws; sums[3] += Stats.useprogram;
	memset(&Stats, 0, sizeof(Stats));
	unsigned now = I_MSTime();
	if (now - lastms >= 2000)
	{
		Printf("GLES stats: %.1f fps, per frame: %.0f batches (%.0f verts), %.0f VBO draws, %.0f program switches\n",
			frames * 1000.0 / (now - lastms), sums[0]/frames, sums[1]/frames, sums[2]/frames, sums[3]/frames);
		frames = 0; lastms = now; memset(sums, 0, sizeof(sums));
	}
}

void gles_Present()
{
	gles_FrameStats();
	if (!Backbuffer.fbo) return;

	// Fit the backbuffer into the drawable, keeping its aspect ratio.
	int dw = Backbuffer.dwidth, dh = Backbuffer.dheight;
	int w = dw, h = (int)((long long)dw * Backbuffer.height / Backbuffer.width);
	if (h > dh) { h = dh; w = (int)((long long)dh * Backbuffer.width / Backbuffer.height); }
	int x = (dw - w) / 2, y = (dh - h) / 2;

	GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
	glDisable(GL_SCISSOR_TEST);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
	glClearColor(0, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, Backbuffer.fbo);
	glBlitFramebuffer(0, 0, Backbuffer.width, Backbuffer.height, x, y, x + w, y + h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
	gles_BindDefaultFramebuffer();
	if (scissor) glEnable(GL_SCISSOR_TEST);
}

void gles_ReadPixelsRGB(int x, int y, int w, int h, unsigned char *rgb)
{
	TArray<unsigned char> rgba;
	rgba.Resize(w * h * 4);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, &rgba[0]);
	for (int i = 0; i < w * h; i++)
	{
		rgb[i*3 + 0] = rgba[i*4 + 0];
		rgb[i*3 + 1] = rgba[i*4 + 1];
		rgb[i*3 + 2] = rgba[i*4 + 2];
	}
}

bool gles_HasExtension(const char *name)
{
	GLint count = 0;
	glGetIntegerv(GL_NUM_EXTENSIONS, &count);
	for (GLint i = 0; i < count; i++)
	{
		const char *ext = (const char *)glGetStringi(GL_EXTENSIONS, i);
		if (ext != NULL && strcmp(ext, name) == 0) return true;
	}
	return false;
}

void gles_Init()
{
	for (int i = 0; i < NUM_MATRICES; i++)
	{
		Matrices[i].depth = 0;
		Matrices[i].stack[0].Identity();
		Matrices[i].serial = ++SerialCounter;
	}
	CurrentMatrix = MAT_MODELVIEW;
	MatrixModeSetting = GLES_MODELVIEW;
	ActiveTextureUnit = 0;

	Programs.Clear();
	CurrentInfo = NULL;
	CurrentEngineProgram = 0;
	BoundSource = SOURCE_NONE;
	memset(ClipEnabled, 0, sizeof(ClipEnabled));
	ClipSerial++;

	Fixed.textureEnabled = true;
	Fixed.textureMode = 0;
	Fixed.alphaTest = false;
	Fixed.alphaThreshold = 0.5f;
	Fixed.fogEnabled = false;
	Fixed.fogDensity = 0;
	Fixed.sphereMap = false;
	Fixed.burnMode = false;
	Fixed.dirty = true;

	glGenBuffers(1, &StreamVBO);
	StreamPos = STREAM_CAPACITY;
	DefaultProgram = BuildDefaultProgram();
	gles_UseProgram(0);
}

void gles_Shutdown()
{
	FreeBackbuffer();
	if (StreamVBO) glDeleteBuffers(1, &StreamVBO);
	if (DefaultProgram) glDeleteProgram(DefaultProgram);
	StreamVBO = 0;
	DefaultProgram = 0;
	Programs.Clear();
	CurrentInfo = NULL;
}
