#ifndef __GL_GLES3_H
#define __GL_GLES3_H

// GLES3 / WebGL2 core for the GL renderer.
//
// The renderer was written for desktop GL 2.x with the fixed-function
// pipeline: glBegin/glEnd, the matrix stack, glTexEnv, fixed fog, alpha test
// and user clip planes. None of that exists in OpenGL ES 3.0 / WebGL2.
// This module supplies what the renderer needs on top of plain GLES3:
//
//  - a matrix stack (modelview, projection, texture units 0 and 7) whose
//    matrices are uploaded as uniforms to whichever program draws next;
//  - an immediate-mode batcher (gles_Begin/gles_Vertex/gles_End) that
//    streams vertices into a VBO and draws them with the current program;
//  - a default program that replaces the fixed-function path (texture
//    modes, alpha test, fog, sphere mapping);
//  - one user clip plane, done in the shaders;
//  - translation of the engine's and mods' GLSL 1.20 shaders to
//    GLSL ES 3.00 at load time.
//
// Every draw goes through a shader. The attribute locations below are bound
// in every program before linking.

#include <GLES3/gl3.h>
#include "zstring.h"

// Vertex attribute locations shared by all programs. 12-15 are the engine's
// own per-draw attributes (see gl_shader.h).
enum
{
	GLES_ATTR_POSITION = 0,
	GLES_ATTR_TEXCOORD = 1,
	GLES_ATTR_COLOR = 2,
	GLES_ATTR_NORMAL = 3,
	GLES_ATTR_TEXCOORD1 = 4,
	// The engine's own per-vertex attributes (VATTR_* in gl_shader.h).
	GLES_ATTR_CUSTOMARG = 12,
	GLES_ATTR_LIGHTLEVEL = 13,
	GLES_ATTR_FOGPARAMS = 14,
	GLES_ATTR_GLOWDIST = 15,
};

// Values for gles_MatrixMode and gles_Begin that GLES3 doesn't define.
enum
{
	GLES_MODELVIEW = 0x1700,
	GLES_PROJECTION = 0x1701,
	GLES_TEXTURE = 0x1702,
	GLES_QUADS = 0x0007,
};

void gles_Init();
void gles_Shutdown();

// Matrix stack. Angles are in degrees, as in desktop GL.
void gles_MatrixMode(int mode);
void gles_LoadIdentity();
void gles_PushMatrix();
void gles_PopMatrix();
void gles_LoadMatrixf(const float *m);
void gles_MultMatrixf(const float *m);
void gles_Translatef(float x, float y, float z);
void gles_Rotatef(float angle, float x, float y, float z);
void gles_Scalef(float x, float y, float z);
void gles_Ortho(double left, double right, double bottom, double top, double znear, double zfar);
void gles_Frustum(double left, double right, double bottom, double top, double znear, double zfar);
void gles_Perspective(double fovy, double aspect, double znear, double zfar);
// Reads back the current matrix of a mode (column-major).
void gles_GetMatrix(int mode, float *out);

// Texture unit selection. The texture matrix used by gles_MatrixMode(GLES_TEXTURE)
// follows the active unit (units 0 and 7 are tracked; the shaders use both).
void gles_ActiveTexture(GLenum unit);

// Immediate-mode replacement.
// Draws any merged immediate-mode batch that is still pending.
void gles_Flush();

void gles_Begin(GLenum mode);
void gles_End();
void gles_Vertex3f(float x, float y, float z);
inline void gles_Vertex3fv(const float *v) { gles_Vertex3f(v[0], v[1], v[2]); }
inline void gles_Vertex2f(float x, float y) { gles_Vertex3f(x, y, 0.f); }
inline void gles_Vertex2i(int x, int y) { gles_Vertex3f((float)x, (float)y, 0.f); }
inline void gles_Vertex2d(double x, double y) { gles_Vertex3f((float)x, (float)y, 0.f); }
void gles_TexCoord2f(float u, float v);
inline void gles_TexCoord2fv(const float *v) { gles_TexCoord2f(v[0], v[1]); }
// Texture coordinates for unit 0 or 1 (unit 1 is only used by the burn wipe).
void gles_MultiTexCoord2f(GLenum unit, float u, float v);
void gles_Color4f(float r, float g, float b, float a);
inline void gles_Color3f(float r, float g, float b) { gles_Color4f(r, g, b, 1.f); }
inline void gles_Color4fv(const float *c) { gles_Color4f(c[0], c[1], c[2], c[3]); }
inline void gles_Color4ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a) { gles_Color4f(r/255.f, g/255.f, b/255.f, a/255.f); }
inline void gles_Color3ub(unsigned char r, unsigned char g, unsigned char b) { gles_Color4f(r/255.f, g/255.f, b/255.f, 1.f); }
void gles_Normal3f(float x, float y, float z);
inline void gles_Normal3fv(const float *n) { gles_Normal3f(n[0], n[1], n[2]); }

// Draws from a vertex buffer the caller owns (the flat VBO). Position and
// texture coordinates come from the buffer; colour and normal are the current
// immediate-mode values.
void gles_SetVertexSource(GLuint vbo, int stride, int posoffset, int uvoffset);
void gles_DrawArrays(GLenum mode, int first, int count);

// Indexed draw from a buffer pair the caller owns (models). Doesn't change
// the vertex source set with gles_SetVertexSource.
void gles_DrawElementsFrom(GLenum mode, GLuint vbo, int stride, intptr_t posoffset, intptr_t uvoffset,
	GLuint ibo, int count, GLenum indextype);

// Program tracking. Use these instead of glUseProgram so the matrices and
// clip plane get uploaded to the right program. Program 0 means "no engine
// shader": the default fixed-function replacement program is used.
void gles_UseProgram(GLuint program);
GLuint gles_CurrentProgram();
// Binds the shared attribute names to their locations. Call before linking.
void gles_BindAttribLocations(GLuint program);

// Fixed-function state, used by the default program.
void gles_SetTextureEnabled(bool on);
void gles_SetTextureMode(int mode);			// TM_* from gl_interface.h
void gles_SetAlphaTest(bool on, float threshold);
void gles_SetFog(bool on, float r, float g, float b, float density);
void gles_SetSphereMap(bool on);
// Burn wipe: colour from the texture on unit 1, alpha from unit 0 times the vertex alpha.
void gles_SetBurnMode(bool on);

// User clip planes, given in the current object space like glClipPlane.
// The renderer only ever has one enabled at a time (an inner portal
// disables its parent's plane), so the shaders apply the highest enabled one.
static const int GLES_MAX_CLIP_PLANES = 8;
void gles_ClipPlane(int index, const double *plane);
void gles_EnableClipPlane(int index, bool on);
bool gles_IsClipPlaneEnabled(int index);

// Offscreen backbuffer. When the real drawable (window or canvas) isn't the
// size the engine renders at (desktop scaling, browser canvas CSS size),
// the engine draws into an FBO of its own size which gles_Present scales
// onto the drawable, letterboxed. With matching sizes no FBO is used.
void gles_SetupBackbuffer(int width, int height, int drawablewidth, int drawableheight);
// Binds the engine's default render target (the backbuffer FBO or 0).
void gles_BindDefaultFramebuffer();
// Call right before swapping buffers.
void gles_Present();

// glReadPixels into a tightly packed RGB buffer. GLES3 only guarantees
// RGBA/UNSIGNED_BYTE reads, so this reads RGBA and drops the alpha.
void gles_ReadPixelsRGB(int x, int y, int w, int h, unsigned char *rgb);

// GLES3 lists extensions one at a time (glGetStringi).
bool gles_HasExtension(const char *name);

// EXT_texture_filter_anisotropic (common in WebGL2 and on desktop GLES).
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif

// Translates a GLSL 1.20 vertex or fragment shader (engine or mod) to GLSL ES 3.00.
FString gles_TranslateShader(const FString &source, bool fragment);

#endif
