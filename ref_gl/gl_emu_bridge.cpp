#include "gl_emu.h"
#include "gl_emu_bridge.h"

#include <GLES3/gl3.h>
#include <cstring>
#include <string>
#include <vector>

#ifndef GL_TEXTURE_WIDTH
#define GL_TEXTURE_WIDTH 0x1000
#endif
#ifndef GL_TEXTURE_HEIGHT
#define GL_TEXTURE_HEIGHT 0x1001
#endif

namespace
{
    uint32_t clientUnit = GL_TEXTURE0;
    uint32_t blendSource = GL_ONE;
    uint32_t blendDestination = GL_ZERO;
}

extern "C" {
void kpglEmuInit(void) { emu::init(); }
void kpglEmuFlush(void) { emu::flush(); }
void kpglEmuInvalidate(void) { emu::invalidate(); }
void kpglBegin(uint32_t mode) { emu::glBegin(mode); }
void kpglEnd(void) { emu::glEnd(); }
void kpglVertex2f(float x, float y) { emu::glVertex2f(x, y); }
void kpglVertex3f(float x, float y, float z) { emu::glVertex3f(x, y, z); }
void kpglVertex3fv(const float* v) { emu::glVertex3fv(v); }
void kpglColor3f(float r, float g, float b) { emu::glColor3f(r, g, b); }
void kpglColor3fv(const float* v) { emu::glColor3fv(v); }
void kpglColor4f(float r, float g, float b, float a) { emu::glColor4f(r, g, b, a); }
void kpglColor4fv(const float* v) { emu::glColor4fv(v); }
void kpglColor4ubv(const uint8_t* v) { emu::glColor4ubv(v); }
void kpglTexCoord2f(float s, float t) { emu::glTexCoord2f(s, t); }
void kpglMultiTexCoord2f(uint32_t unit, float s, float t) { emu::glMultiTexCoord2f(unit, s, t); }
void kpglMatrixMode(uint32_t mode) { emu::glMatrixMode(mode); }
void kpglLoadIdentity(void) { emu::glLoadIdentity(); }
void kpglLoadMatrixf(const float* m) { emu::glLoadMatrixf(m); }
void kpglPushMatrix(void) { emu::glPushMatrix(); }
void kpglPopMatrix(void) { emu::glPopMatrix(); }
void kpglRotatef(float a, float x, float y, float z) { emu::glRotatef(a, x, y, z); }
void kpglTranslatef(float x, float y, float z) { emu::glTranslatef(x, y, z); }
void kpglScalef(float x, float y, float z) { emu::glScalef(x, y, z); }
void kpglOrtho(double l, double r, double b, double t, double n, double f) { emu::glOrtho(l, r, b, t, n, f); }
void kpglEnable(uint32_t cap) { emu::glEnable(cap); }
void kpglDisable(uint32_t cap) { emu::glDisable(cap); }
uint8_t kpglIsEnabled(uint32_t cap) { return emu::glIsEnabled(cap); }
void kpglActiveTexture(uint32_t unit) { emu::glActiveTexture(unit); }
void kpglClientActiveTexture(uint32_t unit) { clientUnit = unit; emu::glClientActiveTexture(unit); }
void kpglBindTexture(uint32_t t, uint32_t tex) { emu::glBindTexture(t, tex); }
void kpglTexEnvf(uint32_t t, uint32_t p, float v) { emu::glTexEnvf(t, p, v); }
void kpglTexEnvi(uint32_t t, uint32_t p, int32_t v) { emu::glTexEnvi(t, p, v); }
void kpglAlphaFunc(uint32_t f, float r) { emu::glAlphaFunc(f, r); }
void kpglFogf(uint32_t p, float v) { kpGLES3SetFogf(p, v); emu::glFogf(p, v); }
void kpglFogi(uint32_t p, int32_t v) { emu::glFogi(p, v); }
void kpglShadeModel(uint32_t mode) { emu::glShadeModel(mode); }
void kpglFogfv(uint32_t p, const float* v) { if (p == 0x0B66) kpGLES3SetFogColor(v); emu::glFogfv(p, v); }
void kpglBlendFunc(uint32_t s, uint32_t d) { blendSource = s; blendDestination = d; emu::glBlendFunc(s, d); }
void kpglDepthFunc(uint32_t f) { emu::glDepthFunc(f); }
void kpglDepthMask(uint8_t m) { emu::glDepthMask(m); }
void kpglDepthRange(double n, double f) { emu::glDepthRange(n, f); }
void kpglCullFace(uint32_t m) { emu::glCullFace(m); }
void kpglFrontFace(uint32_t m) { emu::glFrontFace(m); }
void kpglColorMask(uint8_t r, uint8_t g, uint8_t b, uint8_t a) { emu::glColorMask(r, g, b, a); }
void kpglPolygonMode(uint32_t f, uint32_t m) { emu::glPolygonMode(f, m); }
void kpglPolygonOffset(float f, float u) { emu::glPolygonOffset(f, u); }
void kpglScissor(int32_t x, int32_t y, int32_t w, int32_t h) { emu::glScissor(x, y, w, h); }
void kpglViewport(int32_t x, int32_t y, int32_t w, int32_t h) { emu::glViewport(x, y, w, h); }
void kpglStencilFunc(uint32_t f, int32_t r, uint32_t m) { emu::glStencilFunc(f, r, m); }
void kpglStencilOp(uint32_t a, uint32_t b, uint32_t c) { emu::glStencilOp(a, b, c); }
void kpglStencilMask(uint32_t m) { emu::glStencilMask(m); }
void kpglHint(uint32_t t, uint32_t m) { emu::glHint(t, m); }
void kpglLineWidth(float w) { emu::glLineWidth(w); }
void kpglPointSize(float s) { emu::glPointSize(s); }
void kpglDrawBuffer(uint32_t m) { emu::glDrawBuffer(m); }
void kpglReadBuffer(uint32_t m) { emu::glReadBuffer(m); }
void kpglClear(uint32_t m) { emu::glClear(m); }
void kpglClearColor(float r, float g, float b, float a) { emu::glClearColor(r, g, b, a); }
void kpglClearDepth(double d) { emu::glClearDepth(d); }
void kpglClearStencil(int32_t s) { emu::glClearStencil(s); }
void kpglFinish(void) { emu::glFinish(); }
void kpglFlush(void) { emu::glFlush(); }
uint32_t kpglGetError(void) { return emu::glGetError(); }
const uint8_t *kpglGetString(uint32_t name)
{
    if (name != GL_EXTENSIONS) return ::glGetString(name);
    static std::string extensions;
    if (extensions.empty())
    {
        GLint count = 0;
        ::glGetIntegerv(GL_NUM_EXTENSIONS, &count);
        for (GLint i = 0; i < count; ++i)
        {
            const GLubyte* item = ::glGetStringi(GL_EXTENSIONS, (GLuint)i);
            if (item && *item)
            {
                if (!extensions.empty()) extensions.push_back(' ');
                extensions += reinterpret_cast<const char*>(item);
            }
        }
    }
    return reinterpret_cast<const uint8_t*>(extensions.c_str());
}
void kpglGetFloatv(uint32_t p, float* v)
{
    if (!v) return;
    if (p == 0x0BC2) *v = emu::alphaReference(); // GL_ALPHA_TEST_REF
    else emu::glGetFloatv(p, v);
}
void kpglGetIntegerv(uint32_t p, int32_t* v)
{
    if (!v) return;
    switch (p)
    {
    case 0x84E2: *v = 2; return; // GL_MAX_TEXTURE_UNITS: emulated units
    case 0x8B4B: { GLint n = 0; ::glGetIntegerv(GL_MAX_VARYING_VECTORS, &n); *v = n * 4; return; }
    case 0x0BE1: case 0x80C9: *v = (GLint)blendSource; return; // GL_BLEND_SRC / GL_BLEND_SRC_RGB
    case 0x0BE0: case 0x80C8: *v = (GLint)blendDestination; return; // GL_BLEND_DST / GL_BLEND_DST_RGB
    case 0x0BC1: *v = (GLint)emu::alphaFunction(); return; // GL_ALPHA_TEST_FUNC
    case 0x0B54: *v = 0x1D01; return; // GL_SHADE_MODEL / GL_SMOOTH
    default: emu::glGetIntegerv(p, v); return;
    }
}
void kpglReadPixels(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t f, uint32_t t, void* p) { emu::glReadPixels(x, y, w, h, f, t, p); }
void kpglPixelStorei(uint32_t p, int32_t v) { emu::glPixelStorei(p, v); }
void kpglGenTextures(int32_t n, uint32_t* t) { emu::glGenTextures(n, t); }
void kpglDeleteTextures(int32_t n, const uint32_t* t) { emu::glDeleteTextures(n, t); }
void kpglTexImage2D(uint32_t t, int32_t l, int32_t i, int32_t w, int32_t h, int32_t b, uint32_t f, uint32_t ty, const void* p) { emu::glTexImage2D(t, l, i, w, h, b, f, ty, p); }
void kpglTexSubImage2D(uint32_t t, int32_t l, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t f, uint32_t ty, const void* p) { emu::glTexSubImage2D(t, l, x, y, w, h, f, ty, p); }
void kpglTexParameterf(uint32_t t, uint32_t p, float v) { emu::glTexParameterf(t, p, v); }
void kpglTexParameteri(uint32_t t, uint32_t p, int32_t v) { emu::glTexParameteri(t, p, v); }
void kpglGetTexParameteriv(uint32_t t, uint32_t p, int32_t* v) { emu::glGetTexParameteriv(t, p, v); }
void kpglGetTexEnviv(uint32_t, uint32_t pname, int32_t* value)
{
    if (value) *value = emu::textureEnv(pname);
}
void kpglGetTexLevelParameteriv(uint32_t, int32_t level, uint32_t pname, int32_t* value)
{
    if (!value) return;
    GLint texture = 0;
    ::glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    if (pname == GL_TEXTURE_WIDTH) *value = emu::textureWidth((uint32_t)texture, level);
    else if (pname == GL_TEXTURE_HEIGHT) *value = emu::textureHeight((uint32_t)texture, level);
    else *value = 0;
}
void kpglGetTexImage(uint32_t, int32_t level, uint32_t format, uint32_t type, void* pixels)
{
    if (!pixels || (format != GL_RGBA && format != GL_RGB) || type != GL_UNSIGNED_BYTE) return;
    GLint texture = 0;
    ::glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    const int32_t w = emu::textureWidth((uint32_t)texture, level);
    const int32_t h = emu::textureHeight((uint32_t)texture, level);
    if (w <= 0 || h <= 0) return;
    std::vector<uint8_t> rgba((size_t)w * h * 4);
    emu::readTexture((uint32_t)texture, w, h, rgba.data());
    if (format == GL_RGBA) std::memcpy(pixels, rgba.data(), rgba.size());
    else
    {
        uint8_t* out = static_cast<uint8_t*>(pixels);
        for (size_t i = 0; i < (size_t)w * h; ++i)
        {
            out[i * 3 + 0] = rgba[i * 4 + 0];
            out[i * 3 + 1] = rgba[i * 4 + 1];
            out[i * 3 + 2] = rgba[i * 4 + 2];
        }
    }
}
void kpglVertexPointer(int32_t size, uint32_t type, int32_t stride, const void* pointer)
{
    ::glVertexAttribPointer(0, size, type, GL_FALSE, stride, pointer);
    ::glEnableVertexAttribArray(0);
}
void kpglColorPointer(int32_t size, uint32_t type, int32_t stride, const void* pointer)
{
    ::glVertexAttribPointer(6, size, type, GL_TRUE, stride, pointer);
    ::glEnableVertexAttribArray(6);
}
void kpglTexCoordPointer(int32_t size, uint32_t type, int32_t stride, const void* pointer)
{
    const GLuint attrib = clientUnit == GL_TEXTURE1 ? 5u : 4u;
    ::glVertexAttribPointer(attrib, size, type, GL_FALSE, stride, pointer);
    ::glEnableVertexAttribArray(attrib);
}
void kpglEnableClientState(uint32_t array)
{
    if (array == 0x8074) ::glEnableVertexAttribArray(0);       // GL_VERTEX_ARRAY
    else if (array == 0x8076) ::glEnableVertexAttribArray(6);  // GL_COLOR_ARRAY
    else if (array == 0x8078) ::glEnableVertexAttribArray(clientUnit == GL_TEXTURE1 ? 5u : 4u); // GL_TEXTURE_COORD_ARRAY
}
void kpglDisableClientState(uint32_t array)
{
    if (array == 0x8074) ::glDisableVertexAttribArray(0);
    else if (array == 0x8076) ::glDisableVertexAttribArray(6);
    else if (array == 0x8078) ::glDisableVertexAttribArray(clientUnit == GL_TEXTURE1 ? 5u : 4u);
}
void kpglPushAttrib(uint32_t) {}
void kpglPopAttrib(void) {}
void kpglPushClientAttrib(uint32_t) {}
void kpglPopClientAttrib(void) {}
void kpglGetBufferSubData(uint32_t target, intptr_t offset, intptr_t size, void* data)
{
    kpglEmuFlush();
    GLint old = 0;
    const GLenum binding = target == GL_ARRAY_BUFFER ? GL_ARRAY_BUFFER_BINDING : GL_ELEMENT_ARRAY_BUFFER_BINDING;
    ::glGetIntegerv(binding, &old);
    void* mapped = ::glMapBufferRange(target, (GLintptr)offset, (GLsizeiptr)size, GL_MAP_READ_BIT);
    if (mapped && data) std::memcpy(data, mapped, (size_t)size);
    if (mapped) ::glUnmapBuffer(target);
    ::glBindBuffer(target, (GLuint)old);
}
void kpglBindBuffer(uint32_t target, uint32_t buffer)
{
    kpglEmuFlush();
    ::glBindBuffer(target, buffer);
    kpglEmuInvalidate();
}
void kpglBufferData(uint32_t target, intptr_t size, const void* data, uint32_t usage)
{
    kpglEmuFlush();
    ::glBufferData(target, (GLsizeiptr)size, data, usage);
    kpglEmuInvalidate();
}
void kpglBufferSubData(uint32_t target, intptr_t offset, intptr_t size, const void* data)
{
    kpglEmuFlush();
    ::glBufferSubData(target, (GLintptr)offset, (GLsizeiptr)size, data);
    kpglEmuInvalidate();
}
void *kpglMapBufferRange(uint32_t target, intptr_t offset, intptr_t length, uint32_t access)
{
    kpglEmuFlush();
    return ::glMapBufferRange(target, (GLintptr)offset, (GLsizeiptr)length, access);
}
uint8_t kpglUnmapBuffer(uint32_t target)
{
    const GLboolean ok = ::glUnmapBuffer(target);
    kpglEmuInvalidate();
    return ok ? 1 : 0;
}
void kpglEnableVertexAttribArray(uint32_t index) { kpglEmuFlush(); ::glEnableVertexAttribArray(index); kpglEmuInvalidate(); }
void kpglDisableVertexAttribArray(uint32_t index) { kpglEmuFlush(); ::glDisableVertexAttribArray(index); kpglEmuInvalidate(); }
void kpglVertexAttribPointer(uint32_t index, int32_t size, uint32_t type, uint8_t normalized, int32_t stride, const void* pointer)
{
    kpglEmuFlush();
    ::glVertexAttribPointer(index, size, type, normalized ? GL_TRUE : GL_FALSE, stride, pointer);
    kpglEmuInvalidate();
}
void kpglDrawArrays(uint32_t mode, int32_t first, int32_t count)
{
    kpglEmuFlush();
    kpGLES3UpdateBuiltins();
    ::glDrawArrays(mode, first, count);
    kpglEmuInvalidate();
}
void kpglDrawElements(uint32_t mode, int32_t count, uint32_t type, const void* indices)
{
    kpglEmuFlush();
    kpGLES3UpdateBuiltins();
    ::glDrawElements(mode, count, type, indices);
    kpglEmuInvalidate();
}
void kpglBindFramebuffer(uint32_t target, uint32_t framebuffer)
{
    kpglEmuFlush();
    ::glBindFramebuffer(target, framebuffer);
    kpglEmuInvalidate();
}
void kpglBlitFramebuffer(int32_t sx0, int32_t sy0, int32_t sx1, int32_t sy1, int32_t dx0, int32_t dy0, int32_t dx1, int32_t dy1, uint32_t mask, uint32_t filter)
{
    kpglEmuFlush();
    ::glBlitFramebuffer(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
    kpglEmuInvalidate();
}
}
