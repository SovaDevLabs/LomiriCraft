// Device-side input and frame pacing test. No game files or account required.
#include "bridge.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {
bool pressed[GLFW_KEY_LAST + 1];
bool tapped;
float yaw, pitch = -.18f;
double mx, my;
int palette;
bool pointerTest;
int selected = -1;
int reportedWidth = 960, reportedHeight = 540;
void size(GLFWwindow *, int x, int y) {
    reportedWidth = x;
    reportedHeight = y;
}
int cell() {
    // Use the window dimensions reported to a client, not the compositor's
    // dimensions. Incorrect or missing size callbacks then show up as drift.
    double x = (mx / reportedWidth - .2) * 15.;
    double y = (my / reportedHeight - .22) * 9.;
    if (x < 0 || y < 0 || x >= 9 || y >= 5)
        return -1;
    return int(x) + 9 * int(y);
}
void key(GLFWwindow *w, int k, int, int action, int) {
    if (k == GLFW_KEY_ESCAPE && action)
        glfwSetWindowShouldClose(w, 1);
    if (k >= 0 && k <= GLFW_KEY_LAST)
        pressed[k] = action;
    if ((k == GLFW_KEY_F5 || k == GLFW_KEY_E) && action)
        palette ^= 1;
}
void mouse(GLFWwindow *, double x, double y) {
    if (!pointerTest) {
        yaw += (x - mx) * .003f;
        pitch = std::clamp(pitch - (float)(y - my) * .003f, -1.25f, 1.25f);
    }
    mx = x;
    my = y;
}
void click(GLFWwindow *, int button, int action, int) {
    tapped = action;
    if (pointerTest && action)
        selected = button == GLFW_MOUSE_BUTTON_LEFT ? cell() : -1;
}

void grid() {
    glClearColor(.055, .095, .125, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    for (int i = 0; i < 45; i++) {
        int x = qRound((.2 + i % 9 / 15.) * rw);
        int y = qRound((.22 + (i / 9) / 9.) * rh);
        int w = qRound(rw / 15.), h = qRound(rh / 9.);
        glScissor(x + 2, rh - y - h + 2, w - 4, h - 4);
        if (selected == i)
            glClearColor(.35, .89, .71, 1);
        else if (cell() == i)
            glClearColor(1, .73, .37, 1);
        else
            glClearColor(.14, .23, .28, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    // Mark the point the application actually received, under the arrow tip.
    int x = qRound(mx / reportedWidth * rw), y = rh - qRound(my / reportedHeight * rh);
    glScissor(x - 9, y - 1, 19, 3);
    glClearColor(.94, .98, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(x - 1, y - 9, 3, 19);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}
struct Vertex {
    float x, y, z, shade;
};
float terrain(float x, float z) {
    float slope = 1.1f * std::sin(x * .11f + z * .044f) + std::cos(z * .32f);
    return slope + std::sin(x * .81f + z * .35f) * .18f + .13f * std::abs(x) * std::sin(z * .15f);
}
void attach(GLuint p, GLenum type, const char *src) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);
    glAttachShader(p, shader);
    glDeleteShader(shader);
}
} // namespace

int main(int argc, char **argv) {
    pointerTest = argc == 2 && QByteArray(argv[1]) == "--pointer";
    if (!glfwInit())
        return 2;
    auto w = glfwCreateWindow(960, 540, "LomiriCraft • Тест GPU", nullptr, nullptr);
    if (!w)
        return 3;
    glfwSetKeyCallback(w, key);
    glfwSetWindowSizeCallback(w, size);
    glfwSetCursorPosCallback(w, mouse);
    glfwSetMouseButtonCallback(w, click);
    glfwGetCursorPos(w, &mx, &my);
    if (!pointerTest)
        glfwSetInputMode(w, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    auto gpu = QString::fromUtf8((const char *)glGetString(GL_RENDERER));
    auto driver = QString::fromUtf8((const char *)glGetString(GL_VERSION));
    GLuint program = glCreateProgram();
    attach(program, GL_VERTEX_SHADER, R"(#version 300 es
    layout(location=0) in vec4 pos;
    uniform mat4 matrix;
    out vec3 ground;
    out float light;
    void main(){ground=pos.xyz;light=pos.w;gl_Position=matrix*vec4(pos.xyz,1.);}
    )");
    attach(program, GL_FRAGMENT_SHADER, R"(#version 300 es
    precision highp float;
    in vec3 ground;
    in float light;
    uniform int palette;
    uniform vec3 eye;
    out vec4 pixel;
    void main(){
        float fade=smoothstep(14.,55.,distance(eye,ground));
        vec3 base=palette==0?vec3(.09,.64,.49):vec3(.87,.4,.18);
        vec3 color=mix(base,vec3(.05,.13,.24),smoothstep(-2.,3.,-ground.y));
        color*=light*clamp(abs(dot(normalize(cross(dFdx(ground),dFdy(ground))),normalize(vec3(.4,.8,.2)))),.36,1.);
        vec3 sky=vec3(.99,.78,.51);
        pixel=vec4(mix(color,sky,fade),1.);
    })");
    glLinkProgram(program);
    GLint ok;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok)
        return 4;
    glUseProgram(program);
    std::vector<Vertex> vertices;
    for (int x = -80; x < 80; x++)
        for (int z = -80; z < 80; z++) {
            float f = .88f + .1f * std::sin(float(x * 13 + z * 79));
            auto add = [&](int a, int b) {
                vertices.push_back({float(a), terrain(a, b), float(b), f});
            };
            add(x, z);
            add(x, z + 1);
            add(x + 1, z);
            add(x + 1, z + 1);
            add(x + 1, z);
            add(x, z + 1);
        }
    GLuint vao, buf;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &buf);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    GLint matrix = glGetUniformLocation(program, "matrix"),
          eye = glGetUniformLocation(program, "eye");
    GLint theme = glGetUniformLocation(program, "palette");
    glClearColor(.99, .78, .51, 1);
    glEnable(GL_DEPTH_TEST);
    QMatrix4x4 projection;
    projection.perspective(67, float(rw) / rh, .1, 80);
    float x = 0, z = 6, y = 3;
    double start = glfwGetTime(), last = start;
    int frames = 0;
    while (!glfwWindowShouldClose(w) && last - start < 45) {
        glfwPollEvents();
        double now = glfwGetTime();
        float dt = std::min(.06, now - last);
        last = now;
        if (pointerTest) {
            grid();
            glfwSwapBuffers(w);
            continue;
        }
        int forward = pressed[GLFW_KEY_W] - pressed[GLFW_KEY_S],
            side = pressed[GLFW_KEY_D] - pressed[GLFW_KEY_A];
        float step = dt * (pressed[GLFW_KEY_LEFT_CONTROL] ? 12 : 6);
        x = std::clamp(x + step * (std::sin(yaw) * forward + std::cos(yaw) * side), -24.f, 24.f);
        z = std::clamp(z + step * (std::sin(yaw) * side - std::cos(yaw) * forward), -24.f, 24.f);
        y = std::clamp(y + step * (pressed[GLFW_KEY_SPACE] - pressed[GLFW_KEY_LEFT_SHIFT]), 2.8f,
                       16.f);
        QVector3D pos(x, y, z),
            dir(std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch));
        QMatrix4x4 view;
        view.lookAt(pos, pos + dir, QVector3D(0, 1, 0));
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glUniformMatrix4fv(matrix, 1, GL_FALSE, (projection * view).constData());
        glUniform3f(eye, x, y, z);
        glUniform1i(theme, palette ^ int(tapped));
        glDrawArrays(GL_TRIANGLES, 0, vertices.size());
        glfwSwapBuffers(w);
        frames++;
    }
    QJsonObject data{{"renderer", gpu},
                     {"driver", driver},
                     {"fps", int(frames / std::max(.01, last - start))},
                     {"resolution", QString("%1 × %2").arg(rw).arg(rh)}};
    QFile out("graphics.json");
    if (!pointerTest && out.open(QIODevice::WriteOnly))
        out.write(QJsonDocument(data).toJson());
    out.close();
    glfwDestroyWindow(w);
    glfwTerminate();
    return 0;
}
