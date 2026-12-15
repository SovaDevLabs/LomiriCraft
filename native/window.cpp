// LWJGL's single-window GLFW ABI, backed by an actual Qt/Mir surface.
#include "bridge.h"
#include <QDBusInterface>
#include <QDBusReply>
static void inhibit(bool on) {
    static int cookie = -1;
    if (on == (cookie >= 0))
        return;
    QDBusInterface screen("com.canonical.Unity.Screen", "/com/canonical/Unity/Screen",
                          "com.canonical.Unity.Screen", QDBusConnection::systemBus());
    screen.setTimeout(800);
    if (on) {
        QDBusReply<int> reply = screen.call("keepDisplayOn");
        if (reply.isValid())
            cookie = reply.value();
    } else {
        screen.call(QDBus::NoBlock, "removeDisplayOnRequest", cookie);
        cookie = -1;
    }
}
#include <EGL/egl.h>
#include <QAbstractEventDispatcher>
#include <QClipboard>
#include <QElapsedTimer>
#include <QScreen>
#include <QThread>
#include <QTimer>
#include <clocale>
#include <utility>

QWindow *window;
QOpenGLContext *context;
int rw = 960, rh = 540;
bool captured;
static GLFWvidmode video = {960, 540, 8, 8, 8, 60};
static QGuiApplication *app;
static GLFWwindow *gameHandle;
static GLFWmonitor *monitor = reinterpret_cast<GLFWmonitor *>(&video);
static void *winUser, *monUser;
static int cursor = GLFW_CURSOR_NORMAL;
static bool closing, fullscreen;
static GLFWwindowsizefun notifiedSize;
static GLFWframebuffersizefun notifiedFrame;
static double cx, cy;
static int keys[GLFW_KEY_LAST + 1], buttons[8];
static QElapsedTimer clockBase;
static double offset;

#define CB(name, type)                                                                             \
    static GLFW##type##fun on##name;                                                               \
    GLFW##type##fun glfwSet##name##Callback(GLFWwindow *, GLFW##type##fun f) {                     \
        return std::exchange(on##name, f);                                                         \
    }
CB(WindowPos, windowpos)
CB(WindowSize, windowsize)
CB(WindowClose, windowclose)
CB(WindowRefresh, windowrefresh)
CB(WindowFocus, windowfocus)
CB(WindowIconify, windowiconify)
CB(WindowMaximize, windowmaximize)
CB(FramebufferSize, framebuffersize)
CB(WindowContentScale, windowcontentscale)
CB(MouseButton, mousebutton)
CB(CursorPos, cursorpos)
CB(CursorEnter, cursorenter)
CB(Scroll, scroll)
CB(Key, key)
CB(Char, char)
CB(CharMods, charmods)
CB(Drop, drop)
#define GLOBAL(name, type)                                                                         \
    static GLFW##type##fun on##name;                                                               \
    GLFW##type##fun glfwSet##name##Callback(GLFW##type##fun f) {                                   \
        return std::exchange(on##name, f);                                                         \
    }
GLOBAL(Error, error)
GLOBAL(Monitor, monitor)
GLOBAL(Joystick, joystick)

void keyEvent(int key, int action, int mods, int scan) {
    if (key >= 0 && key <= GLFW_KEY_LAST)
        keys[key] = action != GLFW_RELEASE;
    if (onKey)
        onKey(gameHandle, key, scan, action, mods);
}
void charEvent(uint code, int mods) {
    if (onChar)
        onChar(gameHandle, code);
    if (onCharMods)
        onCharMods(gameHandle, code, mods);
}
void moveEvent(double x, double y) {
    cx = x;
    cy = y;
    if (onCursorPos)
        onCursorPos(gameHandle, x, y);
}
void mouseEvent(int b, int state, int mods) {
    if (b >= 0 && b < 8)
        buttons[b] = state;
    if (onMouseButton)
        onMouseButton(gameHandle, b, state, mods);
}
void scrollEvent(double x, double y) {
    if (onScroll)
        onScroll(gameHandle, x, y);
}
class GameWindow final : public QWindow {
    bool event(QEvent *e) override {
        if (gameHandle) {
            switch (e->type()) {
            case QEvent::Close:
                closing = true;
                if (onWindowClose)
                    onWindowClose(gameHandle);
                e->ignore();
                return true;
            case QEvent::FocusOut:
                inhibit(false);
                releaseInput();
                for (int i = 0; i <= GLFW_KEY_LAST; ++i)
                    if (keys[i])
                        keyEvent(i, 0);
                for (int i = 0; i < 8; ++i)
                    if (buttons[i])
                        mouseEvent(i, 0);
                if (onWindowFocus)
                    onWindowFocus(gameHandle, 0);
                break;
            case QEvent::FocusIn:
                inhibit(true);
                if (onWindowFocus)
                    onWindowFocus(gameHandle, 1);
                break;
            case QEvent::Enter:
            case QEvent::Leave:
                if (onCursorEnter)
                    onCursorEnter(gameHandle, e->type() == QEvent::Enter);
                break;
            default:
                if (handleInput(e)) {
                    e->accept();
                    return true;
                }
            }
        }
        return QWindow::event(e);
    }
};
int glfwInit() {
    if (app)
        return 1;
    clockBase.start();
    static int argc = 1;
    static char name[] = "lomiricraft";
    static char *argv[] = {name, nullptr};
    QCoreApplication::setAttribute(Qt::AA_SynthesizeMouseForUnhandledTouchEvents, false);
    app = new QGuiApplication(argc, argv);
    app->setQuitOnLastWindowClosed(false);
    setlocale(LC_NUMERIC, "C");
    auto size = app->primaryScreen()->size();
    rh = qBound(360, qEnvironmentVariableIntValue("LC_RENDER_HEIGHT"), 1080);
    rw = (int(rh * double(qMax(size.width(), size.height())) / qMin(size.width(), size.height())) +
          1) &
         ~1;
    video.width = rw;
    video.height = rh;
    cx = rw / 2;
    cy = rh / 2;
    return 1;
}
GLFWwindow *glfwCreateWindow(int, int, const char *title, GLFWmonitor *m, GLFWwindow *share) {
    if (window || share) {
        if (onError)
            onError(GLFW_PLATFORM_ERROR, "Only one Mir surface is supported");
        return nullptr;
    }
    QSurfaceFormat f;
    f.setRenderableType(QSurfaceFormat::OpenGLES);
    f.setVersion(3, 0);
    f.setDepthBufferSize(24);
    f.setAlphaBufferSize(0);
    window = new GameWindow;
    window->setSurfaceType(QWindow::OpenGLSurface);
    window->setFormat(f);
    window->setTitle(QString::fromUtf8(title));
    window->setCursor(Qt::BlankCursor);
    fullscreen = bool(m);
    closing = false;
    notifiedSize = nullptr;
    notifiedFrame = nullptr;
    window->showFullScreen();
    context = new QOpenGLContext;
    context->setFormat(f);
    if (!context->create() || !context->makeCurrent(window)) {
        if (onError)
            onError(GLFW_VERSION_UNAVAILABLE, "Cannot open Mir / GLES 3");
        return nullptr;
    }
    app->processEvents();
    if (window->width() > window->height()) {
        rw = (int(rh * double(window->width()) / window->height()) + 1) & ~1;
        video.width = rw;
        cx = rw / 2;
    }
    fprintf(stderr, "LomiriCraft: %s | %s | Mir %dx%d | render %dx%d\n", glGetString(GL_RENDERER),
            glGetString(GL_VERSION), window->width(), window->height(), rw, rh);
    inhibit(true);
    initFrame();
    gameHandle = reinterpret_cast<GLFWwindow *>(window);
    return gameHandle;
}
void glfwDestroyWindow(GLFWwindow *) {
    inhibit(false);
    gameHandle = nullptr;
    if (context)
        context->doneCurrent();
    delete context;
    context = nullptr;
    delete window;
    window = nullptr;
}
void glfwTerminate() {
    if (window)
        glfwDestroyWindow(gameHandle);
}
void glfwPollEvents() {
    // The launcher requests a portable startup size. Actual Mir geometry
    // determines both coordinates and the framebuffer, including on rotation.
    if (gameHandle && (notifiedSize != onWindowSize || notifiedFrame != onFramebufferSize)) {
        notifiedSize = onWindowSize;
        notifiedFrame = onFramebufferSize;
        if (notifiedSize)
            notifiedSize(gameHandle, rw, rh);
        if (notifiedFrame)
            notifiedFrame(gameHandle, rw, rh);
        if (!captured)
            moveEvent(cx, cy);
    }
    app->processEvents();
}
void glfwWaitEvents() {
    app->processEvents(QEventLoop::WaitForMoreEvents);
}
void glfwWaitEventsTimeout(double t) {
    QTimer::singleShot(int(t * 1000), app, [] {});
    glfwWaitEvents();
}
void glfwPostEmptyEvent() {
    app->eventDispatcher()->wakeUp();
}
void glfwSwapBuffers(GLFWwindow *) {
    present();
    context->swapBuffers(window);
}
void glfwSwapInterval(int i) {
    eglSwapInterval(eglGetCurrentDisplay(), i);
}
void glfwMakeContextCurrent(GLFWwindow *w) {
    if (w)
        context->makeCurrent(window);
    else if (context)
        context->doneCurrent();
}
GLFWwindow *glfwGetCurrentContext() {
    return QOpenGLContext::currentContext() == context ? gameHandle : nullptr;
}
GLFWglproc glfwGetProcAddress(const char *p) {
    return glXGetProcAddress(p);
}
int glfwExtensionSupported(const char *s) {
    return context && context->hasExtension(s);
}
uint64_t glfwGetTimerValue() {
    return clockBase.nsecsElapsed();
}
uint64_t glfwGetTimerFrequency() {
    return 1000000000;
}
double glfwGetTime() {
    return offset + glfwGetTimerValue() * 1e-9;
}
void glfwSetTime(double t) {
    offset = t - glfwGetTimerValue() * 1e-9;
}
void glfwGetVersion(int *a, int *b, int *c) {
    if (a)
        *a = 3;
    if (b)
        *b = 3;
    if (c)
        *c = 10;
}
const char *glfwGetVersionString() {
    return "3.3.10 LomiriCraft Qt/Mir GLES";
}
int glfwGetError(const char **desc) {
    if (desc)
        *desc = nullptr;
    return GLFW_NO_ERROR;
}
void glfwGetWindowSize(GLFWwindow *, int *x, int *y) {
    if (x)
        *x = rw;
    if (y)
        *y = rh;
}
void glfwGetFramebufferSize(GLFWwindow *w, int *x, int *y) {
    glfwGetWindowSize(w, x, y);
}
void glfwGetWindowPos(GLFWwindow *, int *x, int *y) {
    if (x)
        *x = 0;
    if (y)
        *y = 0;
}
void glfwGetWindowFrameSize(GLFWwindow *w, int *a, int *b, int *c, int *d) {
    glfwGetWindowPos(w, a, b);
    glfwGetWindowPos(w, c, d);
}
void glfwGetWindowContentScale(GLFWwindow *, float *x, float *y) {
    if (x)
        *x = 1;
    if (y)
        *y = 1;
}
int glfwWindowShouldClose(GLFWwindow *) {
    return closing;
}
void glfwSetWindowShouldClose(GLFWwindow *, int c) {
    closing = c;
}
void glfwSetWindowTitle(GLFWwindow *, const char *s) {
    window->setTitle(QString::fromUtf8(s));
}
void glfwSetWindowUserPointer(GLFWwindow *, void *p) {
    winUser = p;
}
void *glfwGetWindowUserPointer(GLFWwindow *) {
    return winUser;
}
GLFWmonitor *glfwGetWindowMonitor(GLFWwindow *) {
    return fullscreen ? monitor : nullptr;
}
void glfwSetWindowMonitor(GLFWwindow *, GLFWmonitor *m, int, int, int, int, int) {
    fullscreen = bool(m);
}
void glfwShowWindow(GLFWwindow *) {
    window->showFullScreen();
}
void glfwHideWindow(GLFWwindow *) {
    window->hide();
}
void glfwFocusWindow(GLFWwindow *) {
    window->requestActivate();
}
void glfwRequestWindowAttention(GLFWwindow *) {
    window->alert(500);
}
void glfwRestoreWindow(GLFWwindow *) {
    window->showFullScreen();
}
void glfwMaximizeWindow(GLFWwindow *) {
    window->showFullScreen();
}
void glfwIconifyWindow(GLFWwindow *) {
    window->showMinimized();
}
void glfwSetWindowOpacity(GLFWwindow *, float o) {
    window->setOpacity(o);
}
float glfwGetWindowOpacity(GLFWwindow *) {
    return window->opacity();
}
int glfwGetWindowAttrib(GLFWwindow *, int a) {
    switch (a) {
    case GLFW_VISIBLE:
        return window->isVisible();
    case GLFW_FOCUSED:
        return window->isActive();
    case GLFW_CLIENT_API:
        return GLFW_OPENGL_API;
    case GLFW_CONTEXT_VERSION_MAJOR:
        return 3;
    case GLFW_CONTEXT_VERSION_MINOR:
        return 2;
    case GLFW_OPENGL_PROFILE:
        return GLFW_OPENGL_CORE_PROFILE;
    case GLFW_MAXIMIZED:
    case GLFW_HOVERED:
        return 1;
    default:
        return 0;
    }
}
GLFWmonitor **glfwGetMonitors(int *n) {
    if (n)
        *n = 1;
    return &monitor;
}
GLFWmonitor *glfwGetPrimaryMonitor() {
    return monitor;
}
const GLFWvidmode *glfwGetVideoModes(GLFWmonitor *, int *n) {
    if (n)
        *n = 1;
    return &video;
}
const GLFWvidmode *glfwGetVideoMode(GLFWmonitor *) {
    return &video;
}
void glfwGetMonitorPos(GLFWmonitor *, int *x, int *y) {
    glfwGetWindowPos(gameHandle, x, y);
}
void glfwGetMonitorWorkarea(GLFWmonitor *, int *x, int *y, int *w, int *h) {
    glfwGetWindowPos(gameHandle, x, y);
    glfwGetWindowSize(gameHandle, w, h);
}
void glfwGetMonitorContentScale(GLFWmonitor *, float *x, float *y) {
    glfwGetWindowContentScale(gameHandle, x, y);
}
void glfwGetMonitorPhysicalSize(GLFWmonitor *, int *x, int *y) {
    auto s = app->primaryScreen()->physicalSize();
    if (x)
        *x = s.width();
    if (y)
        *y = s.height();
}
const char *glfwGetMonitorName(GLFWmonitor *) {
    return "Lomiri";
}
void glfwSetMonitorUserPointer(GLFWmonitor *, void *p) {
    monUser = p;
}
void *glfwGetMonitorUserPointer(GLFWmonitor *) {
    return monUser;
}
int glfwGetInputMode(GLFWwindow *, int m) {
    return m == GLFW_CURSOR ? cursor : 0;
}
void glfwSetInputMode(GLFWwindow *, int m, int v) {
    if (m == GLFW_CURSOR && v != cursor) {
        releaseInput();
        cursor = v;
        captured = v == GLFW_CURSOR_DISABLED;
        hudDirty = true;
    }
}
void glfwGetCursorPos(GLFWwindow *, double *x, double *y) {
    if (x)
        *x = cx;
    if (y)
        *y = cy;
}
void glfwSetCursorPos(GLFWwindow *, double x, double y) {
    cx = x;
    cy = y;
}
int glfwGetMouseButton(GLFWwindow *, int i) {
    return i >= 0 && i < 8 ? buttons[i] : 0;
}
int glfwGetKey(GLFWwindow *, int i) {
    return i >= 0 && i <= GLFW_KEY_LAST ? keys[i] : 0;
}
int glfwGetKeyScancode(int k) {
    return k;
}
const char *glfwGetKeyName(int k, int) {
    static char n[2] = {};
    if (k <= 32 || k > 126)
        return nullptr;
    n[0] = k;
    return n;
}
void glfwSetClipboardString(GLFWwindow *, const char *s) {
    app->clipboard()->setText(QString::fromUtf8(s));
}
const char *glfwGetClipboardString(GLFWwindow *) {
    static QByteArray txt;
    txt = app->clipboard()->text().toUtf8();
    return txt.constData();
}

// Fixed-size mobile display. No window manager decorations, gamma control or joystick backend.
void glfwInitHint(int, int) {}
void glfwWindowHint(int, int) {}
void glfwWindowHintString(int, const char *) {}
void glfwDefaultWindowHints() {}
void glfwSetWindowAttrib(GLFWwindow *, int, int) {}
void glfwSetWindowIcon(GLFWwindow *, int, const GLFWimage *) {}
void glfwSetWindowSize(GLFWwindow *, int, int) {}
void glfwSetWindowPos(GLFWwindow *, int, int) {}
void glfwSetWindowSizeLimits(GLFWwindow *, int, int, int, int) {}
void glfwSetWindowAspectRatio(GLFWwindow *, int, int) {}
void glfwSetGamma(GLFWmonitor *, float) {}
const GLFWgammaramp *glfwGetGammaRamp(GLFWmonitor *) {
    return nullptr;
}
void glfwSetGammaRamp(GLFWmonitor *, const GLFWgammaramp *) {}
GLFWcursor *glfwCreateCursor(const GLFWimage *, int, int) {
    return nullptr;
}
GLFWcursor *glfwCreateStandardCursor(int) {
    return nullptr;
}
void glfwDestroyCursor(GLFWcursor *) {}
void glfwSetCursor(GLFWwindow *, GLFWcursor *) {}
int glfwRawMouseMotionSupported() {
    return 0;
}
int glfwJoystickPresent(int) {
    return 0;
}
const float *glfwGetJoystickAxes(int, int *n) {
    if (n)
        *n = 0;
    return nullptr;
}
const unsigned char *glfwGetJoystickButtons(int, int *n) {
    if (n)
        *n = 0;
    return nullptr;
}
const unsigned char *glfwGetJoystickHats(int, int *n) {
    if (n)
        *n = 0;
    return nullptr;
}
const char *glfwGetJoystickName(int) {
    return nullptr;
}
const char *glfwGetJoystickGUID(int) {
    return nullptr;
}
void glfwSetJoystickUserPointer(int, void *) {}
void *glfwGetJoystickUserPointer(int) {
    return nullptr;
}
int glfwJoystickIsGamepad(int) {
    return 0;
}
int glfwUpdateGamepadMappings(const char *) {
    return 0;
}
const char *glfwGetGamepadName(int) {
    return nullptr;
}
int glfwGetGamepadState(int, GLFWgamepadstate *) {
    return 0;
}
int glfwVulkanSupported() {
    return 0;
}
const char **glfwGetRequiredInstanceExtensions(uint32_t *n) {
    if (n)
        *n = 0;
    return nullptr;
}
extern "C" {
void glfwInitAllocator(void *) {}
int glfwGetPlatform() {
    return 0x60005;
}
int glfwPlatformSupported(int platform) {
    return platform == glfwGetPlatform();
}
}
