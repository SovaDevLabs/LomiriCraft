#include "bridge.h"
GLuint surface;
void initFrame() {
    GLuint color, depth;
    glGenFramebuffers(1, &surface);
    glBindFramebuffer(GL_FRAMEBUFFER, surface);
    glGenRenderbuffers(1, &color);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, rw, rh);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    glGenRenderbuffers(1, &depth);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, rw, rh);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        qFatal("Incomplete framebuffer");
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glViewport(0, 0, rw, rh);
}
void present() {
    GLint r, d;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &r);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &d);
    bool scissor = glIsEnabled(GL_SCISSOR_TEST);
    if (scissor)
        glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, surface);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, rw, rh, 0, 0, window->width(), window->height(), GL_COLOR_BUFFER_BIT,
                      GL_LINEAR);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, r);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, d);
    if (scissor)
        glEnable(GL_SCISSOR_TEST);
}
