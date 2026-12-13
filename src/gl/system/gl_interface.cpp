/*
** r_opengl.cpp
**
** OpenGL system interface
**
**---------------------------------------------------------------------------
** Copyright 2005 Tim Stump
** Copyright 2005-2013 Christoph Oelckers
** All rights reserved.
**
** Redistribution and use in source and binary forms, with or without
** modification, are permitted provided that the following conditions
** are met:
**
** 1. Redistributions of source code must retain the above copyright
**    notice, this list of conditions and the following disclaimer.
** 2. Redistributions in binary form must reproduce the above copyright
**    notice, this list of conditions and the following disclaimer in the
**    documentation and/or other materials provided with the distribution.
** 3. The name of the author may not be used to endorse or promote products
**    derived from this software without specific prior written permission.
** 4. Full disclosure of the entire project's source code, except for third
**    party libraries is mandatory. (NOTE: This clause is non-negotiable!)
**
** THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
** IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
** OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
** IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
** INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
** NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
** DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
** THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
** (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
** THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
**---------------------------------------------------------------------------
**
*/
#include "gl/system/gl_system.h"
#include "tarray.h"
#include "doomtype.h"
#include "m_argv.h"
#include "zstring.h"
#include "version.h"
#include "i_system.h"
#include "v_text.h"
#include "gl/system/gl_interface.h"
#include "gl/system/gl_cvars.h"

RenderContext gl;

int occlusion_type=0;

//==========================================================================
//
// GLES3 / WebGL2 capabilities
//
// The renderer only runs on OpenGL ES 3.0 (WebGL2 in the browser). Shaders,
// VBOs, buffer mapping, framebuffers, NPOT textures and occlusion queries
// are all core there, so there is nothing to probe and no function
// pointers to load: <GLES3/gl3.h> declares everything.
//
//==========================================================================

void gl_LoadExtensions()
{
	// No RFL_MAP_BUFFER_RANGE: WebGL2 has no buffer mapping.
	gl.flags = RFL_NPOT_TEXTURE | RFL_VBO |
		RFL_FRAMEBUFFER | RFL_GL_20 | RFL_GL_21 | RFL_GL_30;
#ifndef __EMSCRIPTEN__
	// WebGL2 never makes a query result available in the frame that issued
	// it; reading it right away (as the portal code does) returns 0, so
	// visible portals (skyboxes, stacked sectors, mirrors) would be skipped.
	gl.flags |= RFL_OCCLUSION_QUERY;
#endif
	gl.shadermodel = 4;
	gl.vendorstring = (char*)glGetString(GL_VENDOR);
	if (gl.vendorstring == NULL) gl.vendorstring = (char*)"";
	if (strstr(gl.vendorstring, "NVIDIA")) gl.flags |= RFL_NVIDIA;
	else if (strstr(gl.vendorstring, "ATI Technologies")) gl.flags |= RFL_ATI;

	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &gl.max_texturesize);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

	GLint v;
	glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_VECTORS, &v);
	gl.maxuniforms = v * 4;

	gles_Init();
}

//==========================================================================
//
// 
//
//==========================================================================

void gl_PrintStartupLog()
{
	Printf ("GL_VENDOR: %s\n", glGetString(GL_VENDOR));
	Printf ("GL_RENDERER: %s\n", glGetString(GL_RENDERER));
	Printf ("GL_VERSION: %s\n", glGetString(GL_VERSION));
	Printf ("GL_SHADING_LANGUAGE_VERSION: %s\n", glGetString(GL_SHADING_LANGUAGE_VERSION));
	int v;

	glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &v);
	Printf ("Max. texture units: %d\n", v);
	glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_VECTORS, &v);
	Printf ("Max. fragment uniform vectors: %d\n", v);
	glGetIntegerv(GL_MAX_VERTEX_UNIFORM_VECTORS, &v);
	Printf ("Max. vertex uniform vectors: %d\n", v);
	glGetIntegerv(GL_MAX_VARYING_VECTORS, &v);
	Printf ("Max. varying vectors: %d\n", v);
}

//==========================================================================
//
// Texture combine modes are done by the default program's shader.
//
//==========================================================================

void gl_SetTextureMode(int type)
{
	gles_SetTextureMode(type);
}
