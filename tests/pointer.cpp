// Run as a foreground Mir client against the release .so. No Minecraft data.
#include "bridge.h"
#include <QTouchEvent>
#include <cmath>
#include <cstdlib>

namespace {
int clientW = 960, clientH = 540, frameW, frameH;
double lastX, lastY;
int clicks, releases, lastButton, lastMods;
void require(bool ok, const char *why) {
    if (!ok) {
        fprintf(stderr, "FAIL %s (%d x %d)\n", why, rw, rh);
        exit(1);
    }
}
void touch(Qt::TouchPointState state, double x, double y) {
    QTouchEvent::TouchPoint pt(1);
    pt.setState(state);
    pt.setPos({x * window->width(), y * window->height()});
    QTouchEvent event(QEvent::TouchUpdate, nullptr, Qt::NoModifier, state, {pt});
    require(handleInput(&event), "touch was not handled");
}
void tap(double x, double y) {
    touch(Qt::TouchPointPressed, x, y);
    touch(Qt::TouchPointReleased, x, y);
}
void checkPointer(double x, double y) {
    double actualX = lastX / clientW, actualY = lastY / clientH;
    require(std::abs(x - actualX) < 1e-5 && std::abs(y - actualY) < 1e-5, "callback position");
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    present();
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    int w = qRound(window->width() * window->devicePixelRatio());
    int h = qRound(window->height() * window->devicePixelRatio());
    auto sample = [&](int dx, int dy) {
        GLubyte rgba[4] = {};
        glReadPixels(qRound(x * w + dx * qMin(w, h) / 540.),
                     h - 1 - qRound(y * h + dy * qMin(w, h) / 540.), 1, 1, GL_RGBA,
                     GL_UNSIGNED_BYTE, rgba);
        return int(rgba[0]);
    };
    bool ok = sample(4, 9) > 200 && sample(-3, 9) < 30;
    if (!ok) {
        GLint fb = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb);
        fprintf(stderr, "Test (%.3f %.3f) %dx%d (frame %dx%d) color=%d side=%d error=0x%x fbo=%d\n",
                x, y, w, h, rw, rh, sample(4, 9), sample(-3, 9), glGetError(), fb);
    }
    require(ok, "arrow hotspot");
    glBindFramebuffer(GL_READ_FRAMEBUFFER, surface);
}
} // namespace

int main() {
    require(glfwInit(), "init");
    auto w = glfwCreateWindow(960, 540, "LomiriCraft input test", nullptr, nullptr);
    require(w != nullptr, "Mir surface");
    glfwSetWindowSizeCallback(w, [](GLFWwindow *, int x, int y) {
        clientW = x;
        clientH = y;
    });
    glfwSetFramebufferSizeCallback(w, [](GLFWwindow *, int x, int y) {
        frameW = x;
        frameH = y;
    });
    glfwSetCursorPosCallback(w, [](GLFWwindow *, double x, double y) {
        lastX = x;
        lastY = y;
    });
    glfwSetMouseButtonCallback(w, [](GLFWwindow *, int b, int state, int mods) {
        if (state) {
            clicks++;
            lastButton = b;
            lastMods = mods;
        } else
            releases++;
    });
    glfwPollEvents();
    require(clientW == rw && clientH == rh && frameW == rw && frameH == rh, "initial dimensions");
    require(rh == qEnvironmentVariableIntValue("LC_RENDER_HEIGHT"), "render setting");
    for (double x : {.205, .50, .79}) {
        for (double y : {.23, .50, .76}) {
            tap(x, y);
            checkPointer(x, y);
        }
    }
    require(clicks == 9 && clicks == releases && lastButton == 0, "direct click pairing");
    // Select the trackpad, move diagonally, then press the quick transfer button.
    double virtualWidth = rw * 540. / rh;
    tap(263. / virtualWidth, 36. / 540.);
    checkPointer(.5, .5);
    touch(Qt::TouchPointPressed, .6, .5);
    touch(Qt::TouchPointMoved, .45, .4);
    touch(Qt::TouchPointReleased, .45, .4);
    require(clicks == 9, "trackpad movement generated an unwanted click");
    checkPointer(.5 - .15 * 1.24, .5 - .1 * 1.24);
    tap(1 - 99. / virtualWidth, 463. / 540.);
    require(clicks == 10 && releases == 10 && (lastMods & GLFW_MOD_SHIFT), "quick transfer");
    require(!glfwGetKey(w, GLFW_KEY_LEFT_SHIFT), "shift stuck");
    tap(76. / virtualWidth, 486. / 540.);
    require(lastButton == 1 && clicks == 11 && releases == 11, "right button");
    glfwSetInputMode(w, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    require(!cursorVisible(), "cursor hidden while looking around");
    glfwSetInputMode(w, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    require(cursorVisible(), "cursor restored in menus");
    fprintf(stderr, "PASS pointer %d x %d\n", rw, rh);
    glfwDestroyWindow(w);
    glfwTerminate();
}
