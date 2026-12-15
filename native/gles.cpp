#include "bridge.h"
#include <QRegularExpression>
#include <cstring>
#include <dlfcn.h>

// Only LWJGL looks these names up here. Qt keeps its normal GLES dispatch.
namespace {
const GLubyte *info(GLenum p) {
    if (p == GL_VERSION)
        return (const GLubyte *)"3.2 LomiriCraft (GLES bridge)";
    if (p == GL_SHADING_LANGUAGE_VERSION)
        return (const GLubyte *)"1.50 LomiriCraft (ESSL 300)";
    if (p == GL_EXTENSIONS)
        return (const GLubyte *)"";
    return glGetString(p);
}
void integer(GLenum p, GLint *v) {
    switch (p) {
    case GL_MAJOR_VERSION:
        *v = 3;
        return;
    case GL_MINOR_VERSION:
        *v = 2;
        return;
    case 0x9126:
        *v = 1;
        return; // GL_CONTEXT_CORE_PROFILE_BIT
    case GL_CONTEXT_FLAGS:
    case GL_NUM_EXTENSIONS:
        *v = 0;
        return;
    case 0x0D33:
        glGetIntegerv(p, v);
        *v = qMin(*v, 8192);
        return;
    default:
        glGetIntegerv(p, v);
    }
    if ((p == GL_FRAMEBUFFER_BINDING || p == GL_READ_FRAMEBUFFER_BINDING) && GLuint(*v) == surface)
        *v = 0;
}
void bind(GLenum target, GLuint id) {
    glBindFramebuffer(target, id ? id : surface);
}
void source(GLuint shader, GLsizei count, const char *const *parts, const GLint *lengths) {
    QByteArray src;
    for (int i = 0; i < count; i++)
        src.append(parts[i], lengths && lengths[i] >= 0 ? lengths[i] : int(strlen(parts[i])));
    QString s = QString::fromUtf8(src);
    s.remove(QRegularExpression(R"(#\s*version\s+\d+([ \t]+(core|compatibility|es))?)"));
    s.replace(QRegularExpression(R"(\btexture2D\s*\()"), "texture(");
    s.replace(QRegularExpression(R"(\btextureProj2D\s*\()"), "textureProj(");
    // Mali tokenizes quoted #error strings even inside inactive blocks.
    s.replace(QRegularExpression(R"lc((#\s*error\s+)"([^"\n]*)")lc"), "\\1\\2");
    // Desktop GLSL allows a sampler uniform called texture to shadow the builtin.
    s.replace(QRegularExpression(R"(\btexture\b(?!\s*\())"), "_lcTexture");
    s.replace(QRegularExpression(R"(\bsample\b)"), "_lcSample");
    s.replace(QRegularExpression(R"(\bfilter\b)"), "_lcFilter");
    // ESSL does not implicitly convert integer vectors for division by a float.
    auto vectors = QRegularExpression(R"(\bivec([234])\s+(\w+))").globalMatch(s);
    while (vectors.hasNext()) {
        auto m = vectors.next();
        auto pattern = QString(R"(\b%1\b(?=\s*/\s*\d+\.))").arg(m.captured(2));
        s.replace(QRegularExpression(pattern), "vec" + m.captured(1) + "(" + m.captured(2) + ")");
    }
    s.replace(QRegularExpression(R"((\btexCoord\d+\s*=\s*)(UV\d+)\s*;)"), "\\1vec2(\\2);");
    // ESSL requires explicit conversion of packed integer chunk coordinates.
    s.replace(QRegularExpression(
                  R"((\b(?:_deinterleave_u20x3|_get_relative_chunk_coord)\s*\([^()]*\))(?=\s*\*))"),
              "vec3(\\1)");
    s.prepend("#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp "
              "sampler2D;\nprecision highp sampler2DShadow;\nprecision highp sampler2DArray;\n");
    src = s.toUtf8();
    const char *ptr = src.constData();
    glShaderSource(shader, 1, &ptr, nullptr);
}
void compile(GLuint shader) {
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char msg[2048] = {};
        glGetShaderInfoLog(shader, sizeof(msg), nullptr, msg);
        fprintf(stderr, "LomiriCraft GLSL %s\n", msg);
    }
}
void image(GLenum t, GLint l, GLint f, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type,
           const void *data) {
    if (t == 0x8064)
        return; // PROXY_TEXTURE_2D, handled in level()
    if (f == GL_DEPTH_COMPONENT) {
        f = GL_DEPTH_COMPONENT24;
        type = GL_UNSIGNED_INT;
    }
    if (f == GL_RGBA && fmt == GL_RGBA && type == GL_UNSIGNED_BYTE)
        f = GL_RGBA8;
    glTexImage2D(t, l, f, w, h, border, fmt, type, data);
}
void level(GLenum t, GLint l, GLenum name, GLint *v) {
    if (t == 0x8064) {
        integer(GL_MAX_TEXTURE_SIZE, v);
        return;
    }
    glGetTexLevelParameteriv(t, l, name, v);
}
void getImage(GLenum t, GLint l, GLenum fmt, GLenum type, void *data) {
    GLint w, h, tex, old;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &old);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    glGetTexLevelParameteriv(t, l, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(t, l, GL_TEXTURE_HEIGHT, &h);
    GLuint f;
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, t, tex, l);
    glReadPixels(0, 0, w, h, fmt, type, data);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, old);
    glDeleteFramebuffers(1, &f);
}
void param(GLenum t, GLenum p, GLint value) {
    if (p == 0x8072 && t == GL_TEXTURE_2D)
        return;
    if (value == 0x2900 || value == 0x812D)
        value = GL_CLAMP_TO_EDGE;
    glTexParameteri(t, p, value);
}
void depth(double z) {
    glClearDepthf(z);
}
void range(double a, double b) {
    glDepthRangef(a, b);
}
void draw(GLenum b) {
    if (b == GL_BACK)
        b = GL_COLOR_ATTACHMENT0;
    glDrawBuffers(1, &b);
}
void readBuffer(GLenum b) {
    glReadBuffer(b == GL_BACK ? GL_COLOR_ATTACHMENT0 : b);
}
void *mapBuffer(GLenum target, GLenum access) {
    GLint n;
    glGetBufferParameteriv(target, GL_BUFFER_SIZE, &n);
    return glMapBufferRange(target, 0, n, access == 0x88B8 ? 1 : access == 0x88B9 ? 2 : 3);
}
void pixel(GLenum key, GLint value) {
    if (key == 0x0CF0 || key == 0x0CF1 || key == 0x0D00 || key == 0x0D01)
        return;
    glPixelStorei(key, value);
}
void enable(GLenum c) {
    if (c != 0x809D && c != 0x0B20 && c != 0x8642 && c != 0x8DB9)
        glEnable(c);
}
void disable(GLenum c) {
    if (c != 0x809D && c != 0x0B20 && c != 0x8642 && c != 0x8DB9)
        glDisable(c);
}
void multiDraw(GLenum mode, const GLsizei *counts, GLenum type, const void *const *indices,
               GLsizei count, const GLint *bases) {
    // LWJGL batches one draw per visible region. Keep the loop on the native side.
    for (GLsizei i = 0; i < count; ++i) {
        if (counts[i])
            glDrawElementsBaseVertex(mode, counts[i], type, indices[i], bases[i]);
    }
}
void fragmentOutput(GLuint, GLuint index, const GLchar *) {
    // A single fragment output is assigned to location zero by GLES.
    if (index)
        fprintf(stderr, "LomiriCraft: multiple named fragment outputs unsupported\n");
}
void polygon(GLenum, GLenum mode) {
    // Fill is GLES's only rasterization mode.
    if (mode != 0x1B02)
        fprintf(stderr, "LomiriCraft: wireframe unavailable\n");
}
} // namespace
extern "C" GLFWglproc glXGetProcAddress(const char *p) {
#define ROUTE(name, fn)                                                                            \
    if (!strcmp(p, "gl" #name))                                                                    \
        return reinterpret_cast<GLFWglproc>(fn);
    ROUTE(MultiDrawElementsBaseVertex, multiDraw)
    ROUTE(BindFragDataLocation, fragmentOutput)
    ROUTE(GetString, info)
    ROUTE(GetIntegerv, integer)
    ROUTE(BindFramebuffer, bind)
    ROUTE(ShaderSource, source)
    ROUTE(CompileShader, compile)
    ROUTE(TexImage2D, image)
    ROUTE(GetTexImage, getImage)
    ROUTE(GetTexLevelParameteriv, level)
    ROUTE(TexParameteri, param)
    ROUTE(ClearDepth, depth)
    ROUTE(DepthRange, range)
    ROUTE(DrawBuffer, draw)
    ROUTE(ReadBuffer, readBuffer)
    ROUTE(MapBuffer, mapBuffer)
    ROUTE(PixelStorei, pixel)
    ROUTE(PolygonMode, polygon)
    ROUTE(Enable, enable)
    ROUTE(Disable, disable)
    static void *gles = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
    return reinterpret_cast<GLFWglproc>(dlsym(gles, p));
}
