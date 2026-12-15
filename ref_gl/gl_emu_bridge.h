/* Android GLES3-to-QGL bridge. Only fixed-function entry points live here; programmable GLES3 calls stay native. */
#ifndef KP_GL_EMU_BRIDGE_H
#define KP_GL_EMU_BRIDGE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void kpglBegin(uint32_t mode);
void kpglEnd(void);
void kpglVertex2f(float x, float y);
void kpglVertex3f(float x, float y, float z);
void kpglVertex3fv(const float *v);
void kpglColor3f(float r, float g, float b);
void kpglColor3fv(const float *v);
void kpglColor4f(float r, float g, float b, float a);
void kpglColor4fv(const float *v);
void kpglColor4ubv(const uint8_t *v);
void kpglTexCoord2f(float s, float t);
void kpglMultiTexCoord2f(uint32_t unit, float s, float t);
void kpglMatrixMode(uint32_t mode);
void kpglLoadIdentity(void);
void kpglLoadMatrixf(const float *m);
void kpglPushMatrix(void);
void kpglPopMatrix(void);
void kpglRotatef(float angle, float x, float y, float z);
void kpglTranslatef(float x, float y, float z);
void kpglScalef(float x, float y, float z);
void kpglOrtho(double l, double r, double b, double t, double n, double f);
void kpglEnable(uint32_t cap);
void kpglDisable(uint32_t cap);
uint8_t kpglIsEnabled(uint32_t cap);
void kpglActiveTexture(uint32_t unit);
void kpglClientActiveTexture(uint32_t unit);
void kpglBindTexture(uint32_t target, uint32_t texture);
void kpglTexEnvf(uint32_t target, uint32_t pname, float value);
void kpglTexEnvi(uint32_t target, uint32_t pname, int32_t value);
void kpglAlphaFunc(uint32_t func, float ref);
void kpglFogf(uint32_t pname, float value);
void kpglFogi(uint32_t pname, int32_t value);
void kpglShadeModel(uint32_t mode);
void kpglFogfv(uint32_t pname, const float *value);
void kpglBlendFunc(uint32_t src, uint32_t dst);
void kpglDepthFunc(uint32_t func);
void kpglDepthMask(uint8_t mask);
void kpglDepthRange(double near_value, double far_value);
void kpglCullFace(uint32_t mode);
void kpglFrontFace(uint32_t mode);
void kpglColorMask(uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void kpglPolygonMode(uint32_t face, uint32_t mode);
void kpglPolygonOffset(float factor, float units);
void kpglScissor(int32_t x, int32_t y, int32_t w, int32_t h);
void kpglViewport(int32_t x, int32_t y, int32_t w, int32_t h);
void kpglStencilFunc(uint32_t func, int32_t ref, uint32_t mask);
void kpglStencilOp(uint32_t fail, uint32_t zfail, uint32_t zpass);
void kpglStencilMask(uint32_t mask);
void kpglHint(uint32_t target, uint32_t mode);
void kpglLineWidth(float width);
void kpglPointSize(float size);
void kpglDrawBuffer(uint32_t mode);
void kpglReadBuffer(uint32_t mode);
void kpglClear(uint32_t mask);
void kpglClearColor(float r, float g, float b, float a);
void kpglClearDepth(double depth);
void kpglClearStencil(int32_t stencil);
void kpglFinish(void);
void kpglFlush(void);
uint32_t kpglGetError(void);
const uint8_t *kpglGetString(uint32_t name);
void kpglGetFloatv(uint32_t pname, float *v);
void kpglGetIntegerv(uint32_t pname, int32_t *v);
void kpglReadPixels(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t format, uint32_t type, void *pixels);
void kpglPixelStorei(uint32_t pname, int32_t value);
void kpglGenTextures(int32_t n, uint32_t *textures);
void kpglDeleteTextures(int32_t n, const uint32_t *textures);
void kpglTexImage2D(uint32_t target, int32_t level, int32_t internal_format, int32_t w, int32_t h, int32_t border, uint32_t format, uint32_t type, const void *pixels);
void kpglTexSubImage2D(uint32_t target, int32_t level, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t format, uint32_t type, const void *pixels);
void kpglTexParameterf(uint32_t target, uint32_t pname, float value);
void kpglTexParameteri(uint32_t target, uint32_t pname, int32_t value);
void kpglGetTexParameteriv(uint32_t target, uint32_t pname, int32_t *value);
void kpglGetTexEnviv(uint32_t target, uint32_t pname, int32_t *value);
void kpglGetTexLevelParameteriv(uint32_t target, int32_t level, uint32_t pname, int32_t *value);
void kpglGetTexImage(uint32_t target, int32_t level, uint32_t format, uint32_t type, void *pixels);
void kpglVertexPointer(int32_t size, uint32_t type, int32_t stride, const void *pointer);
void kpglColorPointer(int32_t size, uint32_t type, int32_t stride, const void *pointer);
void kpglTexCoordPointer(int32_t size, uint32_t type, int32_t stride, const void *pointer);
void kpglEnableClientState(uint32_t array);
void kpglDisableClientState(uint32_t array);
void kpglPushAttrib(uint32_t mask);
void kpglPopAttrib(void);
void kpglPushClientAttrib(uint32_t mask);
void kpglPopClientAttrib(void);
void kpglGetBufferSubData(uint32_t target, intptr_t offset, intptr_t size, void *data);
void kpglBindBuffer(uint32_t target, uint32_t buffer);
void kpglBufferData(uint32_t target, intptr_t size, const void *data, uint32_t usage);
void kpglBufferSubData(uint32_t target, intptr_t offset, intptr_t size, const void *data);
void *kpglMapBufferRange(uint32_t target, intptr_t offset, intptr_t length, uint32_t access);
uint8_t kpglUnmapBuffer(uint32_t target);
void kpglEnableVertexAttribArray(uint32_t index);
void kpglDisableVertexAttribArray(uint32_t index);
void kpglVertexAttribPointer(uint32_t index, int32_t size, uint32_t type, uint8_t normalized, int32_t stride, const void *pointer);
void kpglDrawArrays(uint32_t mode, int32_t first, int32_t count);
void kpglDrawElements(uint32_t mode, int32_t count, uint32_t type, const void *indices);
void kpglBindFramebuffer(uint32_t target, uint32_t framebuffer);
void kpglBlitFramebuffer(int32_t sx0, int32_t sy0, int32_t sx1, int32_t sy1, int32_t dx0, int32_t dy0, int32_t dx1, int32_t dy1, uint32_t mask, uint32_t filter);
void kpGLES3SetFogf(uint32_t pname, float value);
void kpGLES3SetFogColor(const float *value);
void kpGLES3ShaderSource(uint32_t shader, int32_t count, const char *const *strings, const int32_t *lengths);
void kpGLES3UseProgram(uint32_t program);
void kpGLES3UpdateBuiltins(void);

/* Actual renderer lifecycle / capability selection. */
void kpglEmuInit(void);
void kpglEmuFlush(void);
void kpglEmuInvalidate(void);
int QGL_UsingGLES3(void);
#ifdef __cplusplus
}
#endif
#endif
