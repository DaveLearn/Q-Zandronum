#ifndef __GL_GLES3_STATE_H
#define __GL_GLES3_STATE_H

// Routes the renderer's GL state calls through the GLES3 core's state layer
// (gl_gles3.cpp). Redundant calls are dropped; real changes first draw the
// pending merged batch. Included by gl_system.h only, so the core itself
// keeps calling the real functions.

#include "gl/system/gl_gles3.h"

void gles_glEnable(GLenum cap);
void gles_glDisable(GLenum cap);
GLboolean gles_glIsEnabled(GLenum cap);
void gles_glBlendFunc(GLenum s, GLenum d);
void gles_glBlendEquation(GLenum e);
void gles_glDepthFunc(GLenum f);
void gles_glDepthMask(GLboolean m);
void gles_glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a);
void gles_glStencilFunc(GLenum f, GLint ref, GLuint mask);
void gles_glStencilOp(GLenum a, GLenum b, GLenum c);
void gles_glStencilMask(GLuint m);
void gles_glPolygonOffset(GLfloat f, GLfloat u);
void gles_glScissor(GLint x, GLint y, GLsizei w, GLsizei h);
void gles_glViewport(GLint x, GLint y, GLsizei w, GLsizei h);
void gles_glCullFace(GLenum m);
void gles_glFrontFace(GLenum m);
void gles_glLineWidth(GLfloat w);
void gles_glDepthRangef(GLfloat n, GLfloat f);
void gles_glBindTexture(GLenum target, GLuint tex);
void gles_glDeleteTextures(GLsizei n, const GLuint *tex);
void gles_glUniform1i(GLint loc, GLint a);
void gles_glUniform1f(GLint loc, GLfloat a);
void gles_glUniform4f(GLint loc, GLfloat a, GLfloat b, GLfloat c, GLfloat d);
void gles_glUniform3fv(GLint loc, GLsizei n, const GLfloat *v);
void gles_glUniform4fv(GLint loc, GLsizei n, const GLfloat *v);
void gles_glUniform3iv(GLint loc, GLsizei n, const GLint *v);
void gles_glVertexAttrib1f(GLuint i, GLfloat a);
void gles_glVertexAttrib2f(GLuint i, GLfloat a, GLfloat b);
void gles_glVertexAttrib3f(GLuint i, GLfloat a, GLfloat b, GLfloat c);
void gles_glVertexAttrib4f(GLuint i, GLfloat a, GLfloat b, GLfloat c, GLfloat d);
void gles_FlushBeforeGL();

#define glEnable gles_glEnable
#define glDisable gles_glDisable
#define glIsEnabled gles_glIsEnabled
#define glBlendFunc gles_glBlendFunc
#define glBlendEquation gles_glBlendEquation
#define glDepthFunc gles_glDepthFunc
#define glDepthMask gles_glDepthMask
#define glColorMask gles_glColorMask
#define glStencilFunc gles_glStencilFunc
#define glStencilOp gles_glStencilOp
#define glStencilMask gles_glStencilMask
#define glPolygonOffset gles_glPolygonOffset
#define glScissor gles_glScissor
#define glViewport gles_glViewport
#define glCullFace gles_glCullFace
#define glFrontFace gles_glFrontFace
#define glLineWidth gles_glLineWidth
#define glDepthRangef gles_glDepthRangef
#define glBindTexture gles_glBindTexture
#define glDeleteTextures gles_glDeleteTextures
#define glUniform1i gles_glUniform1i
#define glUniform1f gles_glUniform1f
#define glUniform4f gles_glUniform4f
#define glUniform3fv gles_glUniform3fv
#define glUniform4fv gles_glUniform4fv
#define glUniform3iv gles_glUniform3iv
#define glVertexAttrib1f gles_glVertexAttrib1f
#define glVertexAttrib2f gles_glVertexAttrib2f
#define glVertexAttrib3f gles_glVertexAttrib3f
#define glVertexAttrib4f gles_glVertexAttrib4f

// Calls that read or modify what pending draws use: draw the batch first.
#define GLES_FLUSHING(call) (gles_FlushBeforeGL(), call)
#define glClear(...) GLES_FLUSHING(glClear(__VA_ARGS__))
#define glClearColor(...) GLES_FLUSHING(glClearColor(__VA_ARGS__))
#define glTexImage2D(...) GLES_FLUSHING(glTexImage2D(__VA_ARGS__))
#define glTexSubImage2D(...) GLES_FLUSHING(glTexSubImage2D(__VA_ARGS__))
#define glCopyTexSubImage2D(...) GLES_FLUSHING(glCopyTexSubImage2D(__VA_ARGS__))
#define glTexParameteri(...) GLES_FLUSHING(glTexParameteri(__VA_ARGS__))
#define glTexParameterf(...) GLES_FLUSHING(glTexParameterf(__VA_ARGS__))
#define glGenerateMipmap(...) GLES_FLUSHING(glGenerateMipmap(__VA_ARGS__))
#define glPixelStorei(...) GLES_FLUSHING(glPixelStorei(__VA_ARGS__))
#define glReadPixels(...) GLES_FLUSHING(glReadPixels(__VA_ARGS__))
#define glBindFramebuffer(...) GLES_FLUSHING(glBindFramebuffer(__VA_ARGS__))
#define glBeginQuery(...) GLES_FLUSHING(glBeginQuery(__VA_ARGS__))
#define glEndQuery(...) GLES_FLUSHING(glEndQuery(__VA_ARGS__))
#define glBufferData(...) GLES_FLUSHING(glBufferData(__VA_ARGS__))
#define glBufferSubData(...) GLES_FLUSHING(glBufferSubData(__VA_ARGS__))
#define glDeleteBuffers(...) GLES_FLUSHING(glDeleteBuffers(__VA_ARGS__))
#define glDrawArrays(...) GLES_FLUSHING(glDrawArrays(__VA_ARGS__))
#define glDrawElements(...) GLES_FLUSHING(glDrawElements(__VA_ARGS__))
#define glFlush(...) GLES_FLUSHING(glFlush(__VA_ARGS__))
#define glFinish(...) GLES_FLUSHING(glFinish(__VA_ARGS__))
#define glUniformMatrix4fv(...) GLES_FLUSHING(glUniformMatrix4fv(__VA_ARGS__))
#define glUniform2f(...) GLES_FLUSHING(glUniform2f(__VA_ARGS__))
#define glUniform3f(...) GLES_FLUSHING(glUniform3f(__VA_ARGS__))

#endif
