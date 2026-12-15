#pragma once
#define GLFW_INCLUDE_NONE
#include <GLES3/gl32.h>
#include <GLFW/glfw3.h>
#include <QGuiApplication>
#include <QImage>
#include <QOpenGLContext>
#include <QWindow>

extern "C" GLFWglproc glXGetProcAddress(const char *);
extern int rw, rh;
extern QWindow *window;
extern bool captured;
extern GLuint surface;
extern QOpenGLContext *context;
void initFrame();
void present();
void keyEvent(int key, int action, int mods = 0, int scan = 0);
void mouseEvent(int button, int state, int mods = 0);
void moveEvent(double x, double y);
void scrollEvent(double dx, double dy);
void releaseInput();
bool handleInput(QEvent *event);
QImage hud();
extern bool hudDirty;
void charEvent(uint code, int mods);
extern int frameRate;
bool cursorVisible();
