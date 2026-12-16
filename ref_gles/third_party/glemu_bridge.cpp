// Adapter from the renderer's QGL fixed-function calls to the GLES 3 fixed-function emulator.
// Based on kingpin-recomp/runtime/gfx/glemu.*; see LICENSE.kingpin-recomp.
#include "glemu.h"

#include <cstring>
#include <cstdint>
#include <cstddef>
#include <vector>
#include <string>
#include <unordered_map>
#ifndef GL_BGRA
#define GL_BGRA 0x80E1
#endif
#ifndef GL_UNSIGNED_INT_8_8_8_8_REV
#define GL_UNSIGNED_INT_8_8_8_8_REV 0x8367
#endif
#ifndef GL_QUADS
#define GL_QUADS 0x0007
#define GL_QUAD_STRIP 0x0008
#define GL_POLYGON 0x0009
#endif
#ifndef GL_TEXTURE_WIDTH
#define GL_TEXTURE_WIDTH 0x1000
#define GL_TEXTURE_HEIGHT 0x1001
#endif
#ifndef GL_LUMINANCE
#define GL_LUMINANCE 0x1909
#define GL_LUMINANCE_ALPHA 0x190A
#define GL_ALPHA 0x1906
#endif

#if defined(__ANDROID__)
#define GLES_API __attribute__((visibility("default")))
#else
#define GLES_API
#endif
#ifndef APIENTRY
#define APIENTRY
#endif
extern "C" void GLV_Invalidate(void);

namespace {
unsigned client_unit = 0;
unsigned tex_unit(unsigned unit) { return unit >= 0x84c0u ? unit - 0x84c0u : unit; }
unsigned renderer_vao = 0;
unsigned immediate_vbo = 0;
unsigned current_program = 0;
bool custom_begin = false;
unsigned custom_mode = 0, active_unit = 0;
float current_color[4] = {1,1,1,1}, current_tc[2][2] = {};
struct ImmediateVertex { float pos[4], normal[3], color[4], st0[2], st1[2]; };
struct TextureInfo { int w,h; unsigned internal; };
std::vector<ImmediateVertex> immediate_vertices;
std::string extensions;
std::unordered_map<unsigned, TextureInfo> texture_size;
}

extern "C" {
void GLES_API GLES_EmuInit() {
    if (renderer_vao) return;
    emu::init();
    ::glGenVertexArrays(1, &renderer_vao);
    ::glBindVertexArray(renderer_vao);
    ::glGenBuffers(1, &immediate_vbo);
    ::glBindBuffer(GL_ARRAY_BUFFER, immediate_vbo);
    GLV_Invalidate();
}
void GLES_API GLES_EmuShutdown() {
    if (renderer_vao) {
        emu::shutdown();
        if (immediate_vbo) ::glDeleteBuffers(1, &immediate_vbo);
        ::glDeleteVertexArrays(1, &renderer_vao);
    }
    renderer_vao=immediate_vbo=0; current_program=0; custom_begin=false;
    immediate_vertices.clear(); texture_size.clear(); extensions.clear();
    current_color[0]=current_color[1]=current_color[2]=current_color[3]=1.0f;
    std::memset(current_tc,0,sizeof(current_tc)); client_unit=active_unit=0;
    emu::invalidate(); GLV_Invalidate();
}
void GLES_API GLES_EmuFlush() { emu::flush(); ::glBindVertexArray(renderer_vao); }
void GLES_API GLES_EmuInvalidate() { emu::invalidate(); GLV_Invalidate(); }
static void set_mat4(GLuint p,const char *name,const float *v) { GLint l=::glGetUniformLocation(p,name); if(l>=0)::glUniformMatrix4fv(l,1,GL_FALSE,v); }
static void update_legacy_uniforms(GLuint p) {
    if (!p) return;
    float mv[16],pr[16],mvp[16],fog_density,fog_color[4];
    emu::getMatrix(glenum::MODELVIEW,mv); emu::getMatrix(glenum::PROJECTION,pr);
    for(int c=0;c<4;++c) for(int row=0;row<4;++row) { float v=0; for(int k=0;k<4;++k) v+=pr[k*4+row]*mv[c*4+k]; mvp[c*4+row]=v; }
    set_mat4(p,"kp_modelview",mv); set_mat4(p,"kp_mvp",mvp);
    GLint l=::glGetUniformLocation(p,"kp_normalmatrix");
    if(l>=0) {
        const float a=mv[0],b=mv[4],c=mv[8],d=mv[1],e=mv[5],f=mv[9],g=mv[2],h=mv[6],i=mv[10];
        const float det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
        float n[9]={1,0,0,0,1,0,0,0,1};
        if (det!=0) { const float q=1.0f/det;
            n[0]=(e*i-f*h)*q; n[3]=(f*g-d*i)*q; n[6]=(d*h-e*g)*q;
            n[1]=(c*h-b*i)*q; n[4]=(a*i-c*g)*q; n[7]=(b*g-a*h)*q;
            n[2]=(b*f-c*e)*q; n[5]=(c*d-a*f)*q; n[8]=(a*e-b*d)*q;
        }
        ::glUniformMatrix3fv(l,1,GL_FALSE,n);
    }
    emu::getFog(&fog_density,fog_color);
    l=::glGetUniformLocation(p,"kp_fog_density"); if(l>=0)::glUniform1f(l,fog_density);
    l=::glGetUniformLocation(p,"kp_fog_color"); if(l>=0)::glUniform4fv(l,1,fog_color);
}
void APIENTRY GLES_UseProgram(unsigned p) {
    emu::flush(); ::glBindVertexArray(renderer_vao); ::glUseProgram(p); current_program=p;
    update_legacy_uniforms(p);
}

static void append_immediate(float x,float y,float z,float w) {
    ImmediateVertex v{}; v.pos[0]=x;v.pos[1]=y;v.pos[2]=z;v.pos[3]=w;
    v.color[0]=current_color[0];v.color[1]=current_color[1];v.color[2]=current_color[2];v.color[3]=current_color[3];
    v.st0[0]=current_tc[0][0];v.st0[1]=current_tc[0][1];v.st1[0]=current_tc[1][0];v.st1[1]=current_tc[1][1];
    v.normal[2]=1.0f; immediate_vertices.push_back(v);
}
static void draw_custom_immediate() {
    if (immediate_vertices.empty()) return;
    emu::flush(); ::glBindVertexArray(renderer_vao); ::glBindBuffer(GL_ARRAY_BUFFER,immediate_vbo);
    std::vector<ImmediateVertex> triangles;
    const ImmediateVertex *data=immediate_vertices.data(); size_t count=immediate_vertices.size(); GLenum mode=custom_mode;
    auto tri=[&](size_t a,size_t b,size_t c){triangles.push_back(immediate_vertices[a]);triangles.push_back(immediate_vertices[b]);triangles.push_back(immediate_vertices[c]);};
    if (custom_mode==GL_QUADS) {
        mode=GL_TRIANGLES; for(size_t i=0;i+3<count;i+=4){tri(i,i+1,i+2);tri(i,i+2,i+3);}
    } else if (custom_mode==GL_QUAD_STRIP) {
        mode=GL_TRIANGLES; for(size_t i=0;i+3<count;i+=2){tri(i,i+1,i+3);tri(i,i+3,i+2);}
    } else if (custom_mode==GL_POLYGON) {
        mode=GL_TRIANGLES; for(size_t i=1;i+1<count;++i)tri(0,i,i+1);
    }
    if (!triangles.empty()) { data=triangles.data();count=triangles.size(); }
    if (!count) return;
    update_legacy_uniforms(current_program);
    ::glBufferData(GL_ARRAY_BUFFER,(GLsizeiptr)(count*sizeof(ImmediateVertex)),data,GL_STREAM_DRAW);
    ::glEnableVertexAttribArray(0); ::glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,sizeof(ImmediateVertex),(const void*)offsetof(ImmediateVertex,pos));
    ::glEnableVertexAttribArray(2); ::glVertexAttribPointer(2,3,GL_FLOAT,GL_FALSE,sizeof(ImmediateVertex),(const void*)offsetof(ImmediateVertex,normal));
    ::glEnableVertexAttribArray(4); ::glVertexAttribPointer(4,2,GL_FLOAT,GL_FALSE,sizeof(ImmediateVertex),(const void*)offsetof(ImmediateVertex,st0));
    ::glEnableVertexAttribArray(5); ::glVertexAttribPointer(5,2,GL_FLOAT,GL_FALSE,sizeof(ImmediateVertex),(const void*)offsetof(ImmediateVertex,st1));
    ::glEnableVertexAttribArray(6); ::glVertexAttribPointer(6,4,GL_FLOAT,GL_FALSE,sizeof(ImmediateVertex),(const void*)offsetof(ImmediateVertex,color));
    ::glDrawArrays(mode,0,(GLsizei)count); GLV_Invalidate();
}
void APIENTRY GLES_Begin(unsigned m) {
    if (current_program) { emu::flush(); custom_begin=true; custom_mode=m; immediate_vertices.clear(); }
    else emu::glBegin(m);
}
void APIENTRY GLES_End() {
    if (custom_begin) { custom_begin=false; draw_custom_immediate(); }
    else emu::glEnd();
}
void APIENTRY GLES_Vertex2f(float x,float y) { if(custom_begin)append_immediate(x,y,0,1);else emu::glVertex2f(x,y); }
void APIENTRY GLES_Vertex3f(float x,float y,float z) { if(custom_begin)append_immediate(x,y,z,1);else emu::glVertex3f(x,y,z); }
void APIENTRY GLES_Vertex3fv(const float*v) { if(custom_begin)append_immediate(v[0],v[1],v[2],1);else emu::glVertex3fv(v); }
void APIENTRY GLES_Vertex2fv(const float*v) { if(custom_begin)append_immediate(v[0],v[1],0,1);else emu::glVertex2fv(v); }
void APIENTRY GLES_Vertex2i(int x,int y) { if(custom_begin)append_immediate((float)x,(float)y,0,1);else emu::glVertex2i(x,y); }
void APIENTRY GLES_TexCoord2f(float s,float t) { current_tc[active_unit&1][0]=s;current_tc[active_unit&1][1]=t;emu::glTexCoord2f(s,t); }
void APIENTRY GLES_TexCoord2fv(const float*v) { GLES_TexCoord2f(v[0],v[1]); }
void APIENTRY GLES_MTexCoord2f(unsigned u,float s,float t) { unsigned unit=tex_unit(u)&1;current_tc[unit][0]=s;current_tc[unit][1]=t;emu::glMultiTexCoord2f(unit,s,t); }
void APIENTRY GLES_MTexCoord2fv(unsigned u,const float*v) { GLES_MTexCoord2f(u,v[0],v[1]); }
void APIENTRY GLES_Color3f(float r,float g,float b) { current_color[0]=r;current_color[1]=g;current_color[2]=b;current_color[3]=1;emu::glColor3f(r,g,b); }
void APIENTRY GLES_Color4f(float r,float g,float b,float a) { current_color[0]=r;current_color[1]=g;current_color[2]=b;current_color[3]=a;emu::glColor4f(r,g,b,a); }
void APIENTRY GLES_Color3fv(const float*v) { GLES_Color3f(v[0],v[1],v[2]); }
void APIENTRY GLES_Color4fv(const float*v) { GLES_Color4f(v[0],v[1],v[2],v[3]); }
void APIENTRY GLES_Color3ub(unsigned char r,unsigned char g,unsigned char b) { GLES_Color3f(r/255.0f,g/255.0f,b/255.0f); }
void APIENTRY GLES_Color4ub(unsigned char r,unsigned char g,unsigned char b,unsigned char a) { GLES_Color4f(r/255.0f,g/255.0f,b/255.0f,a/255.0f); }
void APIENTRY GLES_Color3ubv(const unsigned char*v) { GLES_Color3ub(v[0],v[1],v[2]); }
void APIENTRY GLES_Color4ubv(const unsigned char*v) { GLES_Color4ub(v[0],v[1],v[2],v[3]); }

void APIENTRY GLES_MatrixMode(unsigned m) { emu::glMatrixMode(m); }
void APIENTRY GLES_LoadIdentity() { emu::glLoadIdentity(); update_legacy_uniforms(current_program); }
void APIENTRY GLES_LoadMatrixf(const float*m) { emu::glLoadMatrixf(m); update_legacy_uniforms(current_program); }
void APIENTRY GLES_MultMatrixf(const float*m) { emu::glMultMatrixf(m); update_legacy_uniforms(current_program); }
void APIENTRY GLES_PushMatrix() { emu::glPushMatrix(); update_legacy_uniforms(current_program); }
void APIENTRY GLES_PopMatrix() { emu::glPopMatrix(); update_legacy_uniforms(current_program); }
void APIENTRY GLES_Rotatef(float a,float x,float y,float z) { emu::glRotatef(a,x,y,z); update_legacy_uniforms(current_program); }
void APIENTRY GLES_Translatef(float x,float y,float z) { emu::glTranslatef(x,y,z); update_legacy_uniforms(current_program); }
void APIENTRY GLES_Scalef(float x,float y,float z) { emu::glScalef(x,y,z); update_legacy_uniforms(current_program); }
void APIENTRY GLES_Ortho(double l,double r,double b,double t,double n,double f) { emu::glOrtho(l,r,b,t,n,f); update_legacy_uniforms(current_program); }
void APIENTRY GLES_Frustum(double l,double r,double b,double t,double n,double f) { emu::glFrustum(l,r,b,t,n,f); update_legacy_uniforms(current_program); }
void APIENTRY GLES_Enable(unsigned c) { emu::glEnable(c); }
void APIENTRY GLES_Disable(unsigned c) { emu::glDisable(c); }
unsigned char APIENTRY GLES_IsEnabled(unsigned c) { return emu::glIsEnabled(c); }
const unsigned char *APIENTRY GLES_GetString(unsigned name) {
    if (name != GL_EXTENSIONS) return ::glGetString(name);
    GLint count=0; ::glGetIntegerv(GL_NUM_EXTENSIONS,&count); extensions.clear();
    for (GLint i=0;i<count;++i) { const GLubyte *e=::glGetStringi(GL_EXTENSIONS,(GLuint)i); if (e) { if (!extensions.empty()) extensions.push_back(' '); extensions += reinterpret_cast<const char *>(e); } }
    if (extensions.find("GL_ARB_multitexture")==std::string::npos) extensions += " GL_ARB_multitexture";
    if (extensions.find("GL_EXT_point_parameters")==std::string::npos) extensions += " GL_EXT_point_parameters";
    return reinterpret_cast<const unsigned char *>(extensions.c_str());
}
void APIENTRY GLES_ActiveTexture(unsigned u) { active_unit=tex_unit(u)&1; emu::glActiveTexture(u); }
void APIENTRY GLES_ClientActiveTexture(unsigned u) { client_unit=tex_unit(u); emu::glClientActiveTexture(u); }
void APIENTRY GLES_BindTexture(unsigned t,unsigned n) { emu::glBindTexture(t,n); ::glBindVertexArray(renderer_vao); }
void APIENTRY GLES_TexEnvf(unsigned t,unsigned p,float v) { emu::glTexEnvf(t,p,v); }
void APIENTRY GLES_TexEnvi(unsigned t,unsigned p,int v) { emu::glTexEnvi(t,p,v); }
void APIENTRY GLES_AlphaFunc(unsigned f,float r) { emu::glAlphaFunc(f,r); }
void APIENTRY GLES_Fogf(unsigned p,float v) { emu::glFogf(p,v); update_legacy_uniforms(current_program); }
void APIENTRY GLES_Fogi(unsigned p,int v) { emu::glFogi(p,v); update_legacy_uniforms(current_program); }
void APIENTRY GLES_Fogfv(unsigned p,const float*v) { emu::glFogfv(p,v); update_legacy_uniforms(current_program); }
void APIENTRY GLES_ShadeModel(unsigned m) { emu::glShadeModel(m); }
void APIENTRY GLES_BlendFunc(unsigned s,unsigned d) { emu::glBlendFunc(s,d); }
void APIENTRY GLES_DepthFunc(unsigned f) { emu::glDepthFunc(f); }
void APIENTRY GLES_DepthMask(unsigned char m) { emu::glDepthMask(m); }
void APIENTRY GLES_DepthRange(double n,double f) { emu::glDepthRange(n,f); }
void APIENTRY GLES_CullFace(unsigned m) { emu::glCullFace(m); }
void APIENTRY GLES_FrontFace(unsigned m) { emu::glFrontFace(m); }
void APIENTRY GLES_ColorMask(unsigned char r,unsigned char g,unsigned char b,unsigned char a) { emu::glColorMask(r,g,b,a); }
void APIENTRY GLES_PolygonMode(unsigned f,unsigned m) { emu::glPolygonMode(f,m); }
void APIENTRY GLES_PolygonOffset(float f,float u) { emu::glPolygonOffset(f,u); }
void APIENTRY GLES_Scissor(int x,int y,int w,int h) { emu::glScissor(x,y,w,h); }
void APIENTRY GLES_Viewport(int x,int y,int w,int h) { emu::glViewport(x,y,w,h); }
void APIENTRY GLES_StencilFunc(unsigned f,int r,unsigned m) { emu::glStencilFunc(f,r,m); }
void APIENTRY GLES_StencilOp(unsigned a,unsigned b,unsigned c) { emu::glStencilOp(a,b,c); }
void APIENTRY GLES_StencilMask(unsigned m) { emu::glStencilMask(m); }
void APIENTRY GLES_Hint(unsigned t,unsigned m) { emu::glHint(t,m); }
void APIENTRY GLES_LineWidth(float w) { emu::glLineWidth(w); }
void APIENTRY GLES_PointSize(float s) { emu::glPointSize(s); }
void APIENTRY GLES_Clear(unsigned m) { emu::glClear(m); }
void APIENTRY GLES_ClearColor(float r,float g,float b,float a) { emu::glClearColor(r,g,b,a); }
void APIENTRY GLES_ClearDepth(double d) { emu::glClearDepth(d); }
void APIENTRY GLES_ClearStencil(int s) { emu::glClearStencil(s); }
void APIENTRY GLES_Finish() { emu::glFinish(); }
void APIENTRY GLES_Flush() { emu::glFlush(); }
unsigned APIENTRY GLES_GetError() { emu::flush(); return ::glGetError(); }
void APIENTRY GLES_GetFloatv(unsigned p,float*v) { emu::glGetFloatv(p,v); }
void APIENTRY GLES_GetIntegerv(unsigned p,int*v) { emu::glGetIntegerv(p,v); }
void APIENTRY GLES_ReadPixels(int x,int y,int w,int h,unsigned f,unsigned t,void*p) { emu::glReadPixels(x,y,w,h,f,t,p); }
void APIENTRY GLES_PixelStorei(unsigned p,int v) { emu::glPixelStorei(p,v); }
void APIENTRY GLES_TexImage2D(unsigned t,int l,int i,int w,int h,int b,unsigned f,unsigned ty,const void*p) {
    emu::flush();
    std::vector<unsigned char> converted;
    const int legacy_internal = i;
    if (f == GL_BGRA && ty == GL_UNSIGNED_INT_8_8_8_8_REV) {
        f = GL_RGBA; ty = GL_UNSIGNED_BYTE;
    } else if (f == GL_BGRA && ty == GL_UNSIGNED_BYTE && p) {
        converted.resize((size_t)w * (size_t)h * 4);
        const auto *src = static_cast<const unsigned char *>(p);
        for (size_t n=0; n<(size_t)w*(size_t)h; ++n) {
            converted[n*4+0]=src[n*4+2]; converted[n*4+1]=src[n*4+1];
            converted[n*4+2]=src[n*4+0]; converted[n*4+3]=src[n*4+3];
        }
        p=converted.data(); f=GL_RGBA; ty=GL_UNSIGNED_BYTE;
    }
    bool luminance=false, alpha_only=false, luminance_alpha=false;
    if (f==GL_LUMINANCE && ty==GL_UNSIGNED_BYTE) { f=GL_RED; i=GL_R8; luminance=true; }
    else if (f==GL_ALPHA && ty==GL_UNSIGNED_BYTE) { f=GL_RED; i=GL_R8; alpha_only=true; }
    else if (f==GL_LUMINANCE_ALPHA && ty==GL_UNSIGNED_BYTE) { f=GL_RG; i=GL_RG8; luminance_alpha=true; }
    else if ((legacy_internal==0x8040 || legacy_internal==0x8049) && f==GL_RGBA && ty==GL_UNSIGNED_BYTE) {
        if (p) {
            std::vector<unsigned char> red((size_t)w*(size_t)h);
            const auto *src=static_cast<const unsigned char*>(p);
            for(size_t n=0;n<red.size();++n) red[n]=src[n*4];
            converted.swap(red); p=converted.data();
        }
        f=GL_RED; i=GL_R8; luminance=true;
    }
    if (i==GL_R8 && (luminance || alpha_only)) { /* one-channel ES 3 storage */ }
    else if (legacy_internal == 3 || legacy_internal == GL_RGB || legacy_internal == 0x1907) {
        if (f == GL_RGBA && ty == GL_UNSIGNED_BYTE && p) {
            std::vector<unsigned char> rgb((size_t)w * (size_t)h * 3);
            const auto *src = static_cast<const unsigned char *>(p);
            for (size_t n=0; n<(size_t)w*(size_t)h; ++n) std::memcpy(rgb.data()+n*3,src+n*4,3);
            converted.swap(rgb); p=converted.data(); f=GL_RGB; ty=GL_UNSIGNED_BYTE;
        }
        i=GL_RGB8;
    } else if (legacy_internal == 4 || legacy_internal == GL_RGBA || legacy_internal == 0x1908) {
        i=GL_RGBA8;
    } else if (legacy_internal == 1 || legacy_internal == GL_RED || legacy_internal == 0x1903) {
        i=GL_R8; f=GL_RED;
    }
    ::glTexImage2D(t,l,i,w,h,b,f,ty,p);
    if(l==0 && luminance) { ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_G,GL_RED); ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_B,GL_RED); ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_A,GL_ONE); }
    if(l==0 && alpha_only) { ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_R,GL_ONE); ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_G,GL_ONE); ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_B,GL_ONE); ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_A,GL_RED); }
    if(l==0 && luminance_alpha) { ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_G,GL_RED); ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_B,GL_RED); ::glTexParameteri(t,GL_TEXTURE_SWIZZLE_A,GL_GREEN); }
    if (l==0) { GLint bound=0; ::glGetIntegerv(GL_TEXTURE_BINDING_2D,&bound); if (bound) texture_size[(unsigned)bound]={w,h,(unsigned)i}; }
    ::glBindVertexArray(renderer_vao);
}
void APIENTRY GLES_DeleteTextures(int n,const unsigned *names) { emu::flush(); for(int i=0;i<n;++i) texture_size.erase(names[i]); ::glDeleteTextures(n,names); ::glBindVertexArray(renderer_vao); }
void APIENTRY GLES_GetTexLevelParameteriv(unsigned target,int level,unsigned pname,int *value) {
    GLint bound=0; ::glGetIntegerv(target==GL_TEXTURE_2D?GL_TEXTURE_BINDING_2D:GL_TEXTURE_BINDING_CUBE_MAP,&bound);
    auto it=texture_size.find((unsigned)bound); *value=0;
    if(level==0 && it!=texture_size.end()) { if(pname==GL_TEXTURE_WIDTH)*value=it->second.w; else if(pname==GL_TEXTURE_HEIGHT)*value=it->second.h; }
}
void APIENTRY GLES_GetTexImage(unsigned target,int level,unsigned format,unsigned type,void *pixels) {
    GLint bound=0; ::glGetIntegerv(target==GL_TEXTURE_2D?GL_TEXTURE_BINDING_2D:GL_TEXTURE_BINDING_CUBE_MAP,&bound);
    auto it=texture_size.find((unsigned)bound); if(level==0 && it!=texture_size.end() && format==GL_RGBA && type==GL_UNSIGNED_BYTE) {
        GLint pack=4; ::glGetIntegerv(GL_PACK_ALIGNMENT,&pack);
        emu::readTexture((unsigned)bound,it->second.w,it->second.h,pixels);
        ::glPixelStorei(GL_PACK_ALIGNMENT,pack);
    }
}
void APIENTRY GLES_TexSubImage2D(unsigned t,int l,int x,int y,int w,int h,unsigned f,unsigned ty,const void*p) {
    emu::flush();
    std::vector<unsigned char> converted;
    if (f == GL_BGRA && ty == GL_UNSIGNED_INT_8_8_8_8_REV) { f=GL_RGBA; ty=GL_UNSIGNED_BYTE; }
    else if (f == GL_BGRA && ty == GL_UNSIGNED_BYTE && p) {
        converted.resize((size_t)w * (size_t)h * 4);
        const auto *src = static_cast<const unsigned char *>(p);
        for (size_t n=0; n<(size_t)w*(size_t)h; ++n) {
            converted[n*4+0]=src[n*4+2]; converted[n*4+1]=src[n*4+1];
            converted[n*4+2]=src[n*4+0]; converted[n*4+3]=src[n*4+3];
        }
        p=converted.data(); f=GL_RGBA; ty=GL_UNSIGNED_BYTE;
    }
    GLint bound=0; ::glGetIntegerv(GL_TEXTURE_BINDING_2D,&bound);
    auto info=texture_size.find((unsigned)bound);
    if (info!=texture_size.end() && info->second.internal==GL_RGB8 && f==GL_RGBA && ty==GL_UNSIGNED_BYTE && p) {
        std::vector<unsigned char> rgb((size_t)w*(size_t)h*3); const auto *src=static_cast<const unsigned char*>(p);
        for(size_t n=0;n<(size_t)w*(size_t)h;++n) std::memcpy(rgb.data()+n*3,src+n*4,3);
        converted.swap(rgb); p=converted.data(); f=GL_RGB;
    }
    ::glTexSubImage2D(t,l,x,y,w,h,f,ty,p);
    ::glBindVertexArray(renderer_vao);
}
void APIENTRY GLES_TexParameterf(unsigned t,unsigned p,float v) { emu::glTexParameterf(t,p,v); }
void APIENTRY GLES_TexParameteri(unsigned t,unsigned p,int v) { emu::glTexParameteri(t,p,v); }
void APIENTRY GLES_GetTexParameteriv(unsigned t,unsigned p,int*v) { emu::glGetTexParameteriv(t,p,v); }
void APIENTRY GLES_GetTexEnviv(unsigned,unsigned pname,int *v) { *v = pname==0x2200 ? 0x2100 : 0; }
void APIENTRY GLES_PointParameterf(unsigned,float) {}
void APIENTRY GLES_PointParameterfv(unsigned,const float*) {}

// ES 3 has generic attributes instead of the fixed client-array API. The renderer's buffer-backed
// layouts use the renderer's fixed generic attribute slots: position=0, normal=2, texcoords=4/5, color=6.
static void prepare_renderer_arrays() {
    emu::flush();
    ::glBindVertexArray(renderer_vao);
}
void APIENTRY GLES_EnableClientState(unsigned a) {
    unsigned i = a==0x8074 ? 0u : a==0x8078 ? 6u : a==0x8075 ? 2u : 4u+client_unit;
    prepare_renderer_arrays(); ::glEnableVertexAttribArray(i); GLV_Invalidate();
}
void APIENTRY GLES_DisableClientState(unsigned a) {
    unsigned i = a==0x8074 ? 0u : a==0x8078 ? 6u : a==0x8075 ? 2u : 4u+client_unit;
    prepare_renderer_arrays(); ::glDisableVertexAttribArray(i); GLV_Invalidate();
}
void APIENTRY GLES_VertexPointer(int s,unsigned t,int stride,const void*p) { prepare_renderer_arrays(); ::glVertexAttribPointer(0,s,t,0,stride,p); GLV_Invalidate(); }
void APIENTRY GLES_TexCoordPointer(int s,unsigned t,int stride,const void*p) { prepare_renderer_arrays(); ::glVertexAttribPointer(4u+client_unit,s,t,0,stride,p); GLV_Invalidate(); }
void APIENTRY GLES_ColorPointer(int s,unsigned t,int stride,const void*p) { prepare_renderer_arrays(); ::glVertexAttribPointer(6,s,t,1,stride,p); GLV_Invalidate(); }
void APIENTRY GLES_NormalPointer(unsigned t,int stride,const void*p) { prepare_renderer_arrays(); ::glVertexAttribPointer(2,3,t,1,stride,p); GLV_Invalidate(); }
void APIENTRY GLES_DrawBuffer(unsigned mode) {
    GLenum b=(mode==0x0402 || mode==0x0403 || mode==0x0404)?GL_BACK:(GLenum)mode;
    ::glDrawBuffers(1,&b);
}
void APIENTRY GLES_ReadBuffer(unsigned mode) {
    GLenum b=(mode==0x0402 || mode==0x0403 || mode==0x0404)?GL_BACK:(GLenum)mode;
    ::glReadBuffer(b);
}
void APIENTRY GLES_PushAttrib(unsigned) {}
void APIENTRY GLES_PopAttrib() {}
void APIENTRY GLES_PushClientAttrib(unsigned) {}
void APIENTRY GLES_PopClientAttrib() {}
void APIENTRY GLES_BindFramebuffer(unsigned target,unsigned fbo) { emu::flush(); ::glBindFramebuffer(target,fbo); ::glBindVertexArray(renderer_vao); }
void APIENTRY GLES_BlitFramebuffer(int sx0,int sy0,int sx1,int sy1,int dx0,int dy0,int dx1,int dy1,unsigned mask,unsigned filter) {
    emu::flush(); ::glBindVertexArray(renderer_vao); ::glBlitFramebuffer(sx0,sy0,sx1,sy1,dx0,dy0,dx1,dy1,mask,filter);
}

GLES_API void *GLES_GetEmuProc(const char *n) {
#define MAP(gl, fn) if (!std::strcmp(n,"gl" #gl)) return reinterpret_cast<void*>(fn)
    MAP(Begin,GLES_Begin); MAP(End,GLES_End); MAP(Vertex2f,GLES_Vertex2f); MAP(Vertex3f,GLES_Vertex3f);
    MAP(Vertex3fv,GLES_Vertex3fv); MAP(Vertex2fv,GLES_Vertex2fv); MAP(Vertex2i,GLES_Vertex2i);
    MAP(TexCoord2f,GLES_TexCoord2f); MAP(TexCoord2fv,GLES_TexCoord2fv); MAP(MultiTexCoord2f,GLES_MTexCoord2f);
    MAP(MultiTexCoord2fv,GLES_MTexCoord2fv); MAP(Color3f,GLES_Color3f); MAP(Color4f,GLES_Color4f);
    MAP(Color3fv,GLES_Color3fv); MAP(Color4fv,GLES_Color4fv); MAP(Color3ub,GLES_Color3ub); MAP(Color4ub,GLES_Color4ub);
    MAP(Color3ubv,GLES_Color3ubv); MAP(Color4ubv,GLES_Color4ubv); MAP(MatrixMode,GLES_MatrixMode); MAP(LoadIdentity,GLES_LoadIdentity);
    MAP(LoadMatrixf,GLES_LoadMatrixf); MAP(MultMatrixf,GLES_MultMatrixf); MAP(PushMatrix,GLES_PushMatrix); MAP(PopMatrix,GLES_PopMatrix);
    MAP(Rotatef,GLES_Rotatef); MAP(Translatef,GLES_Translatef); MAP(Scalef,GLES_Scalef); MAP(Ortho,GLES_Ortho); MAP(Frustum,GLES_Frustum);
    if (!std::strcmp(n,"glActiveTextureARB") || !std::strcmp(n,"glSelectTextureSGIS")) return reinterpret_cast<void*>(GLES_ActiveTexture);
    if (!std::strcmp(n,"glClientActiveTextureARB")) return reinterpret_cast<void*>(GLES_ClientActiveTexture);
    if (!std::strcmp(n,"glMultiTexCoord2fARB") || !std::strcmp(n,"glMTexCoord2fSGIS")) return reinterpret_cast<void*>(GLES_MTexCoord2f);
    if (!std::strcmp(n,"glPointParameterfEXT")) return reinterpret_cast<void*>(GLES_PointParameterf);
    if (!std::strcmp(n,"glPointParameterfvEXT")) return reinterpret_cast<void*>(GLES_PointParameterfv);
    if (!std::strcmp(n,"glBindFramebuffer")) return reinterpret_cast<void*>(GLES_BindFramebuffer);
    if (!std::strcmp(n,"glBlitFramebuffer")) return reinterpret_cast<void*>(GLES_BlitFramebuffer);
    MAP(Enable,GLES_Enable); MAP(Disable,GLES_Disable); MAP(IsEnabled,GLES_IsEnabled); MAP(ActiveTexture,GLES_ActiveTexture); MAP(UseProgram,GLES_UseProgram); MAP(GetString,GLES_GetString);
    MAP(ClientActiveTexture,GLES_ClientActiveTexture); MAP(BindTexture,GLES_BindTexture); MAP(TexEnvf,GLES_TexEnvf); MAP(TexEnvi,GLES_TexEnvi);
    MAP(AlphaFunc,GLES_AlphaFunc); MAP(Fogf,GLES_Fogf); MAP(Fogi,GLES_Fogi); MAP(Fogfv,GLES_Fogfv); MAP(ShadeModel,GLES_ShadeModel);
    MAP(BlendFunc,GLES_BlendFunc); MAP(DepthFunc,GLES_DepthFunc); MAP(DepthMask,GLES_DepthMask); MAP(DepthRange,GLES_DepthRange);
    MAP(CullFace,GLES_CullFace); MAP(FrontFace,GLES_FrontFace); MAP(ColorMask,GLES_ColorMask); MAP(PolygonMode,GLES_PolygonMode);
    MAP(PolygonOffset,GLES_PolygonOffset); MAP(Scissor,GLES_Scissor); MAP(Viewport,GLES_Viewport); MAP(StencilFunc,GLES_StencilFunc);
    MAP(StencilOp,GLES_StencilOp); MAP(StencilMask,GLES_StencilMask); MAP(Hint,GLES_Hint); MAP(LineWidth,GLES_LineWidth); MAP(PointSize,GLES_PointSize);
    MAP(Clear,GLES_Clear); MAP(ClearColor,GLES_ClearColor); MAP(ClearDepth,GLES_ClearDepth); MAP(ClearStencil,GLES_ClearStencil);
    MAP(Finish,GLES_Finish); MAP(Flush,GLES_Flush); MAP(GetError,GLES_GetError); MAP(GetFloatv,GLES_GetFloatv); MAP(GetIntegerv,GLES_GetIntegerv);
    MAP(ReadPixels,GLES_ReadPixels); MAP(PixelStorei,GLES_PixelStorei);
    MAP(DeleteTextures,GLES_DeleteTextures); MAP(GetTexImage,GLES_GetTexImage); MAP(GetTexLevelParameteriv,GLES_GetTexLevelParameteriv); MAP(GetTexEnviv,GLES_GetTexEnviv);
    MAP(TexImage2D,GLES_TexImage2D); MAP(TexSubImage2D,GLES_TexSubImage2D); MAP(TexParameterf,GLES_TexParameterf); MAP(TexParameteri,GLES_TexParameteri);
    MAP(GetTexParameteriv,GLES_GetTexParameteriv); MAP(EnableClientState,GLES_EnableClientState); MAP(DisableClientState,GLES_DisableClientState);
    MAP(VertexPointer,GLES_VertexPointer); MAP(TexCoordPointer,GLES_TexCoordPointer); MAP(ColorPointer,GLES_ColorPointer); MAP(NormalPointer,GLES_NormalPointer);
    MAP(DrawBuffer,GLES_DrawBuffer); MAP(ReadBuffer,GLES_ReadBuffer); MAP(PushAttrib,GLES_PushAttrib); MAP(PopAttrib,GLES_PopAttrib);
    MAP(PushClientAttrib,GLES_PushClientAttrib); MAP(PopClientAttrib,GLES_PopClientAttrib);
#undef MAP
    return nullptr;
}
}
