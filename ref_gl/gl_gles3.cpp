#include "gl_emu.h"
#include "gl_emu_bridge.h"

#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

extern "C" const float *GLS_Matrix(uint32_t which);

namespace
{
    float fogDensity = 1.0f;
    float fogColor[4] = { 0, 0, 0, 0 };

    bool ident(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    }

    void replaceToken(std::string& s, const char* from, const char* to)
    {
        const size_t n = std::strlen(from);
        size_t at = 0;
        while ((at = s.find(from, at)) != std::string::npos)
        {
            const bool left = at == 0 || !ident(s[at - 1]);
            const bool right = at + n == s.size() || !ident(s[at + n]);
            if (left && right)
            {
                s.replace(at, n, to);
                at += std::strlen(to);
            }
            else at += n;
        }
    }

    bool hasDeclaration(const std::string& s, const char* name)
    {
        const size_t at = s.find(name);
        if (at == std::string::npos) return false;
        const size_t line = s.rfind('\n', at);
        const size_t start = line == std::string::npos ? 0 : line + 1;
        return s.find("in ", start) < at || s.find("attribute ", start) < at || s.find("layout(", start) < at;
    }

    void multiply4(const float* a, const float* b, float* out)
    {
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
            {
                float v = 0;
                for (int k = 0; k < 4; ++k) v += a[k * 4 + r] * b[c * 4 + k];
                out[c * 4 + r] = v;
            }
    }

    void uploadBuiltins(GLuint program)
    {
        const float* mv = GLS_Matrix(0x0BA6); // GL_MODELVIEW_MATRIX
        const float* pr = GLS_Matrix(0x0BA7); // GL_PROJECTION_MATRIX
        if (!mv || !pr) return;
        float mvp[16];
        multiply4(pr, mv, mvp);
        GLint loc = ::glGetUniformLocation(program, "u_kp_mv");
        if (loc >= 0) ::glUniformMatrix4fv(loc, 1, GL_FALSE, mv);
        loc = ::glGetUniformLocation(program, "u_kp_projection");
        if (loc >= 0) ::glUniformMatrix4fv(loc, 1, GL_FALSE, pr);
        loc = ::glGetUniformLocation(program, "u_kp_mvp");
        if (loc >= 0) ::glUniformMatrix4fv(loc, 1, GL_FALSE, mvp);

        loc = ::glGetUniformLocation(program, "u_kp_normal");
        if (loc >= 0)
        {
            // Inverse-transpose of the upper-left 3x3 model-view block.
            const float a = mv[0], b = mv[4], c = mv[8];
            const float d = mv[1], e = mv[5], f = mv[9];
            const float g = mv[2], h = mv[6], i = mv[10];
            const float A = e * i - f * h, B = f * g - d * i, C = d * h - e * g;
            const float det = a * A + b * B + c * C;
            if (std::abs(det) > 1.0e-20f)
            {
                const float inv = 1.0f / det;
                const float nrm[9] = { A * inv, (c * h - b * i) * inv, (b * f - c * e) * inv,
                                       B * inv, (a * i - c * g) * inv, (c * d - a * f) * inv,
                                       C * inv, (b * g - a * h) * inv, (a * e - b * d) * inv };
                ::glUniformMatrix3fv(loc, 1, GL_FALSE, nrm);
            }
        }
        loc = ::glGetUniformLocation(program, "u_kp_fog_density");
        if (loc >= 0) ::glUniform1f(loc, fogDensity);
        loc = ::glGetUniformLocation(program, "u_kp_fog_color");
        if (loc >= 0) ::glUniform4fv(loc, 1, fogColor);
    }

    std::string translate(const std::string& input, GLenum shaderType)
    {
        const bool vertex = shaderType == GL_VERTEX_SHADER;
        std::string s = input;
        const size_t version = s.find("#version 120");
        if (version != std::string::npos) s.replace(version, 12, "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp samplerCube;");
        else s.insert(0, "#version 300 es\nprecision highp float;\nprecision highp int;\n");

        // Derivatives are core in ES 3.0; GL_OES_standard_derivatives is not needed and may not be advertised.
        size_t ext = 0;
        while ((ext = s.find("#extension GL_OES_standard_derivatives", ext)) != std::string::npos)
        {
            const size_t end = s.find('\n', ext);
            s.erase(ext, end == std::string::npos ? s.size() - ext : end + 1 - ext);
        }

        replaceToken(s, "attribute", vertex ? "in" : "in");
        replaceToken(s, "varying", vertex ? "out" : "in");
        replaceToken(s, "texture2D", "texture");
        replaceToken(s, "textureCube", "texture");

        const bool usesPosition = s.find("gl_Vertex") != std::string::npos;
        const bool usesTc0 = s.find("gl_MultiTexCoord0") != std::string::npos;
        const bool usesTc1 = s.find("gl_MultiTexCoord1") != std::string::npos;
        const bool usesColor = s.find("gl_Color") != std::string::npos;
        const bool usesNormal = s.find("gl_Normal") != std::string::npos;
        const bool usesMvp = s.find("gl_ModelViewProjectionMatrix") != std::string::npos;
        const bool usesMv = s.find("gl_ModelViewMatrix") != std::string::npos;
        const bool usesNormalMatrix = s.find("gl_NormalMatrix") != std::string::npos;
        const bool usesFogDensity = s.find("gl_Fog.density") != std::string::npos;
        const bool usesFogColor = s.find("gl_Fog.color") != std::string::npos;
        const bool usesFragColor = !vertex && s.find("gl_FragColor") != std::string::npos;

        replaceToken(s, "gl_Vertex", "a_position");
        replaceToken(s, "gl_MultiTexCoord0", "a_texcoord0");
        replaceToken(s, "gl_MultiTexCoord1", "a_texcoord1");
        replaceToken(s, "gl_Color", "a_color");
        replaceToken(s, "gl_Normal", "a_normal");
        replaceToken(s, "gl_ModelViewProjectionMatrix", "u_kp_mvp");
        replaceToken(s, "gl_ModelViewMatrix", "u_kp_mv");
        replaceToken(s, "gl_ProjectionMatrix", "u_kp_projection");
        replaceToken(s, "gl_NormalMatrix", "u_kp_normal");
        replaceToken(s, "gl_Fog.density", "u_kp_fog_density");
        replaceToken(s, "gl_Fog.color", "u_kp_fog_color");
        replaceToken(s, "gl_FragColor", "kp_FragColor");

        std::string declarations;
        if (vertex)
        {
            if (usesPosition && !hasDeclaration(s, "a_position")) declarations += "layout(location=0) in vec4 a_position;\n";
            if (usesNormal && !hasDeclaration(s, "a_normal")) declarations += "layout(location=2) in vec3 a_normal;\n";
            if (usesTc0 && !hasDeclaration(s, "a_texcoord0")) declarations += "layout(location=4) in vec4 a_texcoord0;\n";
            if (usesTc1 && !hasDeclaration(s, "a_texcoord1")) declarations += "layout(location=5) in vec4 a_texcoord1;\n";
            if (usesColor && !hasDeclaration(s, "a_color")) declarations += "layout(location=6) in vec4 a_color;\n";
            if (usesMvp) declarations += "uniform mat4 u_kp_mvp;\n";
            if (usesMv) declarations += "uniform mat4 u_kp_mv;\n";
            if (s.find("u_kp_projection") != std::string::npos) declarations += "uniform mat4 u_kp_projection;\n";
            if (usesNormalMatrix) declarations += "uniform mat3 u_kp_normal;\n";
        }
        else
        {
            if (usesFragColor) declarations += "out vec4 kp_FragColor;\n";
            if (usesFogDensity) declarations += "uniform float u_kp_fog_density;\n";
            if (usesFogColor) declarations += "uniform vec4 u_kp_fog_color;\n";
        }
        size_t insertAt = s.find('\n') + 1;
        while (s.compare(insertAt, 10, "precision ") == 0)
        {
            const size_t end = s.find('\n', insertAt);
            if (end == std::string::npos) break;
            insertAt = end + 1;
        }
        s.insert(insertAt, declarations);
        return s;
    }
}

extern "C" void kpGLES3SetFogf(uint32_t pname, float value)
{
    if (pname == 0x0B62) fogDensity = value; // GL_FOG_DENSITY
}
extern "C" void kpGLES3SetFogColor(const float* value)
{
    if (value) std::memcpy(fogColor, value, sizeof(fogColor));
}
extern "C" void kpGLES3ShaderSource(GLuint shader, GLsizei count, const GLchar* const* strings, const GLint* lengths)
{
    GLint type = 0;
    ::glGetShaderiv(shader, GL_SHADER_TYPE, &type);
    std::string source;
    for (GLsizei i = 0; i < count; ++i)
    {
        if (!strings[i]) continue;
        const size_t n = lengths && lengths[i] >= 0 ? (size_t)lengths[i] : std::strlen(strings[i]);
        source.append(strings[i], n);
    }
    const std::string output = translate(source, (GLenum)type);
    const GLchar* ptr = output.c_str();
    ::glShaderSource(shader, 1, &ptr, nullptr);
}
extern "C" void kpGLES3UseProgram(GLuint program)
{
    kpglEmuFlush();
    ::glUseProgram(program);
    if (program) uploadBuiltins(program);
    kpglEmuInvalidate();
}
extern "C" void kpGLES3UpdateBuiltins(void)
{
    GLint program = 0;
    ::glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (program) uploadBuiltins((GLuint)program);
}
