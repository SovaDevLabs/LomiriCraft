#include "bridge.h"
#include <QElapsedTimer>

GLuint surface;
int frameRate;
static GLint pointerLocation;
static GLuint composer, scene, overlay;

static void attach(GLenum type, const char *src) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);
    glAttachShader(composer, shader);
    glDeleteShader(shader);
}

static GLuint texture() {
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, rw, rh);
    return id;
}
void initFrame() {
    GLuint depth;
    glGenFramebuffers(1, &surface);
    glBindFramebuffer(GL_FRAMEBUFFER, surface);
    overlay = texture();
    scene = texture();
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, scene, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, rw, rh);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        qFatal("Incomplete framebuffer");
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glViewport(0, 0, rw, rh);
    composer = glCreateProgram();
    attach(GL_VERTEX_SHADER, R"(#version 300 es
    out highp vec2 uv;
    void main(){
        uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
        gl_Position=vec4(uv*2.-1.,0.,1.);
    })");
    attach(GL_FRAGMENT_SHADER, R"(#version 300 es
    precision highp float;
    uniform sampler2D game, controls;
    uniform vec4 pointer;
    in vec2 uv;
    out vec4 pixel;
    void main(){
        vec4 top=texture(controls,vec2(uv.x,1.-uv.y));
        pixel=vec4(top.rgb+texture(game,uv).rgb*(1.-top.a),1.);
        if(pointer.w>0.){
            vec2 p=(vec2(uv.x,1.-uv.y)-pointer.xy)*pointer.zw;
            // Small, high-contrast arrow with a one-pixel border at the hotspot.
            float edge=min(min(p.x,p.y-.96*p.x),min(24.-p.y-.65*p.x,16.-p.x));
            if(edge>=-1.2)pixel=vec4(vec3(smoothstep(-.4,.85,edge)),1.);
        }
    })");
    glLinkProgram(composer);
    GLint ok;
    glGetProgramiv(composer, GL_LINK_STATUS, &ok);
    if (!ok)
        qFatal("Could not link the Mir compositor shader");
    glUseProgram(composer);
    pointerLocation = glGetUniformLocation(composer, "pointer");
    glUniform1i(glGetUniformLocation(composer, "game"), 0);
    glUniform1i(glGetUniformLocation(composer, "controls"), 1);
    glUseProgram(0);
}

// One draw scales the game and composites the cached premultiplied touch layer.
// The game can keep its own pipeline state across frames.
void present() {
    static QElapsedTimer timer;
    static int frames;
    static bool stats = qEnvironmentVariableIntValue("LC_STATS") != 0;
    if (!timer.isValid())
        timer.start();
    if (timer.elapsed() >= 1500) {
        frameRate = qRound(1000. * frames / timer.restart());
        frames = 0;
        if (stats)
            hudDirty = true;
    }
    frames++;
    GLint target, program, active, viewport[4], tex[2], sampler[2];
    GLboolean mask[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    constexpr GLenum caps[] = {GL_SCISSOR_TEST, GL_DEPTH_TEST, GL_CULL_FACE, GL_BLEND,
                               GL_STENCIL_TEST};
    GLboolean was[5];
    for (int i = 0; i < 5; i++) {
        was[i] = glIsEnabled(caps[i]);
        if (was[i])
            glDisable(caps[i]);
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glColorMask(1, 1, 1, 1);
    const int displayWidth = qMax(1, qRound(window->width() * window->devicePixelRatio()));
    const int displayHeight = qMax(1, qRound(window->height() * window->devicePixelRatio()));
    glViewport(0, 0, displayWidth, displayHeight);
    glUseProgram(composer);
    for (int i = 0; i < 2; i++) {
        glActiveTexture(GL_TEXTURE0 + i);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex[i]);
        glGetIntegerv(GL_SAMPLER_BINDING, &sampler[i]);
        glBindSampler(i, 0);
        glBindTexture(GL_TEXTURE_2D, i ? overlay : scene);
    }
    if (hudDirty) {
        QImage pixels = hud();
        GLint unpack, align, row, skipX, skipY;
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipX);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipY);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE,
                        pixels.constBits());
        glPixelStorei(GL_UNPACK_ALIGNMENT, align);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, row);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, skipX);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, skipY);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
        hudDirty = false;
    }
    if (cursorVisible()) {
        double x, y;
        glfwGetCursorPos(nullptr, &x, &y);
        // The hotspot belongs to the game. Size the arrow in display pixels:
        // Mir can change aspect ratio after rotation or hiding the shell panel.
        const float unit = 540.f / qMin(displayWidth, displayHeight);
        glUniform4f(pointerLocation, x / rw, y / rh, displayWidth * unit, displayHeight * unit);
    } else
        glUniform4f(pointerLocation, 0, 0, 0, 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    for (int i = 0; i < 2; i++) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glBindSampler(i, sampler[i]);
    }
    glActiveTexture(active);
    glUseProgram(program);
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    for (int i = 0; i < 5; i++)
        if (was[i])
            glEnable(caps[i]);
#ifdef LC_TEST
    extern void testFrame();
    testFrame();
#endif
}
