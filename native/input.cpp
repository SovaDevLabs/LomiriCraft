#include "bridge.h"
#include <QPainter>
#include <QTouchEvent>
#include <cmath>

bool hudDirty = true;
namespace {
enum Action {
    Stick = -1,
    Camera = -2,
    Left = -3,
    Right = -4,
    Tap = -5,
    Keyboard = -6,
    Language = -7,
    Shift = -8,
    ScrollUp = -9,
    ScrollDown = -10,
    Hide = -11,
    Pad = -12,
    PointerMode = -15,
    Quick = -16,
    QuickTap = -17,
    Transfer = -18,
    Text = -13,
    More = -14
};
struct Button {
    QRectF area;
    int code;
    QString label;
};
struct Finger {
    int code;
    QPointF last;
    double travel = 0;
};
QHash<int, Finger> fingers;
QVector<Button> layout;
bool keyboard, russian, shifted, hidden, more;
int direction;
bool pad = qEnvironmentVariableIntValue("LC_PAD") != 0, quick;
int mods();
void shiftClick() {
    bool held = mods() & GLFW_MOD_SHIFT;
    if (!held)
        keyEvent(GLFW_KEY_LEFT_SHIFT, 1, GLFW_MOD_SHIFT);
    mouseEvent(0, 1, mods());
    mouseEvent(0, 0, mods());
    if (!held)
        keyEvent(GLFW_KEY_LEFT_SHIFT, 0);
}
void point(double x, double y) {
    // Minecraft uses the first cursor callback after a grab to rebase its deltas.
    moveEvent(qBound(0., x, rw - 1.), qBound(0., y, rh - 1.));
}

double width() {
    return rw * 540. / rh;
}
double scale() {
    static double v = qBound(70, qEnvironmentVariableIntValue("LC_BUTTONS"), 135) / 100.;
    return v;
}
QPointF center() {
    return {32 + 104 * scale(), 515 - 108 * scale()};
}
int mods() {
    return (glfwGetKey(nullptr, GLFW_KEY_LEFT_SHIFT) ? GLFW_MOD_SHIFT : 0) |
           (glfwGetKey(nullptr, GLFW_KEY_LEFT_CONTROL) ? GLFW_MOD_CONTROL : 0);
}
void movement(int next) {
    int keys[] = {GLFW_KEY_W, GLFW_KEY_A, GLFW_KEY_S, GLFW_KEY_D, GLFW_KEY_LEFT_CONTROL};
    for (int i = 0; i < 5; i++)
        if ((direction ^ next) & (1 << i))
            keyEvent(keys[i], !!(next & (1 << i)), mods());
    if (direction != next)
        hudDirty = true;
    direction = next;
}
void stick(QPointF p) {
    auto d = (p - center()) / scale();
    movement((d.y() < -20 ? 1 : 0) | (d.x() < -20 ? 2 : 0) | (d.y() > 20 ? 4 : 0) |
             (d.x() > 20 ? 8 : 0) | (d.y() < -70 ? 16 : 0));
}
void release(int code) {
    if (code == Stick)
        movement(0);
    if (code == Left || code == Tap)
        mouseEvent(0, 0, mods());
    if (code == Right)
        mouseEvent(1, 0, mods());
    if (code >= 0)
        keyEvent(code, 0, mods());
}
void press(const Button &b) {
    int code = b.code;
    if (code >= 0)
        keyEvent(code, 1, mods());
    switch (code) {
    case PointerMode:
        pad = !pad;
        quick = false;
        if (pad)
            point(rw * .5, rh * .5);
        break;
    case Transfer:
        shiftClick();
        break;
    case Quick:
        quick = !quick;
        break;
    case Left:
    case Right:
        mouseEvent(code == Right, 1, mods());
        break;
    case Keyboard:
        keyboard = !keyboard;
        break;
    case Language:
        russian = !russian;
        break;
    case Shift:
        shifted = !shifted;
        break;
    case More:
        more = !more;
        break;
    case Text:
        charEvent(b.label.at(0).unicode(), 0);
        break;
    case ScrollUp:
    case ScrollDown:
        scrollEvent(0, code == ScrollUp ? 1 : -1);
        break;
    case Hide:
        hidden = !hidden;
        keyboard = false;
        break;
    case GLFW_KEY_ENTER:
        keyboard = false;
        break;
    }
    hudDirty = true;
}
void arrange() {
    double w = width(), s = scale();
    layout.clear();
    auto add = [](double x, double y, double wid, double h, int code, QString text) {
        layout.append(Button{QRectF(x - wid / 2, y - h / 2, wid, h), code, text});
    };
    add(w - 48, 36, 55, 43, Hide, hidden ? "+" : "−");
    if (hidden)
        return;
    add(59, 36, 74, 43, GLFW_KEY_ESCAPE, "ESC");
    if (captured) {
        add(137, 36, 68, 43, GLFW_KEY_T, "ЧАТ");
        add(212, 36, 64, 43, GLFW_KEY_F5, "F5");
        add(w - 120, 36, 69, 43, More, "•••");
        if (more) {
            add(w - 120, 91, 69, 43, GLFW_KEY_F3, "F3");
            add(w - 120, 143, 69, 43, GLFW_KEY_F2, "F2");
            add(w - 120, 195, 69, 43, GLFW_KEY_Q, "Q");
            add(w - 120, 247, 69, 43, GLFW_KEY_F, "F");
        }
        auto game = [&](double x, double y, int code, QString label, double size = 75) {
            add(w - 19 - x * s, 521 - y * s, size * s, size * s, code, label);
        };
        game(61, 74, GLFW_KEY_SPACE, "↑", 90);
        game(160, 63, GLFW_KEY_LEFT_SHIFT, "⇣");
        game(61, 175, Right, "ПКМ", 84);
        game(166, 165, Left, "ЛКМ", 94);
        game(256, 64, GLFW_KEY_E, "E", 65);
        add(center().x(), center().y(), 203 * s, 203 * s, Stick, "");
    } else {
        add(149, 36, 82, 43, Keyboard, keyboard ? "×" : "ABC");
        add(263, 36, 128, 43, PointerMode, pad ? "Мышь  ✓" : "Мышь");
        add(w - 131, 36, 91, 43, Right, "ПКМ");
        add(w - 229, 36, 88, 43, Left, "ЛКМ");
        if (!keyboard) {
            if (pad) {
                add(76, 410, 106, 65, Left, "ЛКМ");
                add(76, 486, 106, 65, Right, "ПКМ");
                add(w - 99, 463, 152, 69, Transfer, "Забрать");
            } else {
                add(107, 99, 170, 54, Quick, quick ? "Перенос  ✓" : "Перенос");
            }
        }
        add(w - 327, 36, 87, 43, GLFW_KEY_LEFT_SHIFT, "Shift");
        add(w - 49, 225, 53, 56, ScrollUp, "↑");
        add(w - 49, 294, 53, 56, ScrollDown, "↓");
    }
    if (keyboard && !captured) {
        QStringList lines = {"1234567890-=", russian ? "йцукенгшщзхъ" : "qwertyuiop[]",
                             russian ? "фывапролджэ" : "asdfghjkl;'",
                             russian ? "ячсмитьбю./" : "zxcvbnm,./:"};
        double size = qMin(79., (w - 50) / 12.);
        for (int i = 0; i < lines.size(); i++) {
            auto row = shifted ? lines[i].toUpper() : lines[i];
            for (int j = 0; j < row.size(); j++)
                add(w / 2 + (j - .5 * (row.size() - 1)) * size, 273 + i * 57, size - 5, 52, Text,
                    QString(row[j]));
        }
        add(w / 2 - 5 * size, 502, size * 1.83, 52, Language, russian ? "EN" : "РУ");
        add(w / 2 - 3.4 * size, 502, size * 1.24, 52, Shift, "⇧");
        add(w / 2 - .6 * size, 502, size * 4.2, 52, Text, " ");
        add(w / 2 + 2.55 * size, 502, size * 1.9, 52, GLFW_KEY_BACKSPACE, "⌫");
        add(w / 2 + 4.8 * size, 502, size * 2.35, 52, GLFW_KEY_ENTER, "Ввод");
    }
}
void touch(int id, QPointF p, Qt::TouchPointState state) {
    if (state == Qt::TouchPointStationary)
        return;
    if (state == Qt::TouchPointReleased) {
        if (!fingers.contains(id))
            return;
        auto f = fingers.take(id);
        if (f.code == Pad && f.travel < 7 && !glfwGetMouseButton(nullptr, 0) &&
            !glfwGetMouseButton(nullptr, 1)) {
            mouseEvent(0, 1, mods());
            mouseEvent(0, 0, mods());
        }
        release(f.code);
        if (f.code != Camera && f.code != Tap)
            hudDirty = true;
        return;
    }
    if (state == Qt::TouchPointPressed) {
        arrange();
        for (auto it = layout.crbegin(); it != layout.crend(); ++it)
            if (it->area.contains(p)) {
                const Button b = *it;
                fingers.insert(id, {b.code, p});
                if (b.code == Stick)
                    stick(p);
                else
                    press(b);
                return;
            }
        int slot = (rh >= 480 ? 40 : 20);
        if (captured && p.y() > 540 - 1.1 * slot * 540 / rh &&
            std::abs(p.x() - width() / 2) < 4.5 * slot * 540. / rh) {
            int digit = qBound(0, int(((p.x() - width() / 2) * rh / 540. + 4.5 * slot) / slot), 8);
            int k = GLFW_KEY_1 + digit;
            fingers.insert(id, {k, p});
            keyEvent(k, 1);
            return;
        }
        if (captured) {
            fingers.insert(id, {Camera, p});
            return;
        }
        if (pad && !hidden) {
            fingers.insert(id, {Pad, p});
            return;
        }
        point(p.x() * rh / 540, p.y() * rh / 540);
        if (quick && !hidden) {
            fingers.insert(id, {QuickTap, p});
            shiftClick();
            return;
        }
        fingers.insert(id, {Tap, p});
        mouseEvent(0, 1, mods());
        return;
    }
    if (!fingers.contains(id))
        return;
    auto f = fingers.value(id);
    fingers[id].last = p;
    if (f.code == Pad) {
        double x, y;
        glfwGetCursorPos(nullptr, &x, &y);
        auto delta = p - f.last;
        fingers[id].travel += delta.manhattanLength();
        const double gain = delta.manhattanLength() < 5 ? .65 : 1.24;
        point(x + delta.x() * gain * rh / 540., y + delta.y() * gain * rh / 540.);
    }
    if (f.code == Stick)
        stick(p);
    if (f.code == Tap)
        moveEvent(p.x() * rh / 540, p.y() * rh / 540);
    if (f.code == Camera) {
        double x, y;
        glfwGetCursorPos(nullptr, &x, &y);
        static double speed =
            qBound(20, qEnvironmentVariableIntValue("LC_SENSITIVITY"), 300) / 100.;
        auto delta = (p - f.last) * speed;
        moveEvent(x + delta.x(), y + delta.y());
    }
}
int translate(int k) {
    if (k >= 32 && k <= 96)
        return k;
    if (k >= Qt::Key_F1 && k <= Qt::Key_F12)
        return GLFW_KEY_F1 + k - Qt::Key_F1;
    switch (k) {
    case Qt::Key_Up:
        return GLFW_KEY_UP;
    case Qt::Key_Left:
        return GLFW_KEY_LEFT;
    case Qt::Key_Down:
        return GLFW_KEY_DOWN;
    case Qt::Key_Right:
        return GLFW_KEY_RIGHT;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        return GLFW_KEY_ENTER;
    case Qt::Key_Escape:
    case Qt::Key_Back:
        return GLFW_KEY_ESCAPE;
    case Qt::Key_Backspace:
        return GLFW_KEY_BACKSPACE;
    case Qt::Key_Delete:
        return GLFW_KEY_DELETE;
    case Qt::Key_Tab:
        return GLFW_KEY_TAB;
    case Qt::Key_Control:
        return GLFW_KEY_LEFT_CONTROL;
    case Qt::Key_Shift:
        return GLFW_KEY_LEFT_SHIFT;
    case Qt::Key_Alt:
        return GLFW_KEY_LEFT_ALT;
    default:
        return GLFW_KEY_UNKNOWN;
    }
}
} // namespace
void releaseInput() {
    auto old = fingers;
    fingers.clear();
    for (auto f : old)
        release(f.code);
    movement(0);
    keyboard = false;
    quick = false;
    hudDirty = true;
}
bool handleInput(QEvent *e) {
    switch (e->type()) {
    case QEvent::TouchCancel:
        releaseInput();
        return true;
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
        for (const auto &pt : static_cast<QTouchEvent *>(e)->touchPoints()) {
            QPointF p(pt.pos().x() * width() / window->width(),
                      pt.pos().y() * 540 / window->height());
            touch(pt.id(), p, pt.state());
        }
        return true;
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease: {
        auto m = static_cast<QMouseEvent *>(e);
        if (m->source() != Qt::MouseEventNotSynthesized)
            return true;
        moveEvent(m->localPos().x() * rw / window->width(),
                  m->localPos().y() * rh / window->height());
        if (e->type() != QEvent::MouseMove)
            mouseEvent(m->button() == Qt::LeftButton    ? 0
                       : m->button() == Qt::RightButton ? 1
                                                        : 2,
                       e->type() == QEvent::MouseButtonPress, mods());
        return true;
    }
    case QEvent::Wheel: {
        auto a = static_cast<QWheelEvent *>(e)->angleDelta();
        scrollEvent(a.x() / 120., a.y() / 120.);
        return true;
    }
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        auto k = static_cast<QKeyEvent *>(e);
        bool down = e->type() == QEvent::KeyPress;
        int m = (k->modifiers() & Qt::ShiftModifier ? 1 : 0) |
                (k->modifiers() & Qt::ControlModifier ? 2 : 0) |
                (k->modifiers() & Qt::AltModifier ? 4 : 0);
        if (down || !k->isAutoRepeat())
            keyEvent(translate(k->key()), down ? (k->isAutoRepeat() ? 2 : 1) : 0, m,
                     k->nativeScanCode());
        if (down && !(m & 2))
            for (auto ch : k->text().toUcs4())
                if (ch >= 32)
                    charEvent(ch, m);
        return true;
    }
    default:
        return false;
    }
}
QImage hud() {
    QImage img(rw, rh, QImage::Format_RGBA8888_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(rh / 540., rh / 540.);
    arrange();
    static double opacity = qBound(25, qEnvironmentVariableIntValue("LC_OPACITY"), 100) / 100.;
    p.setOpacity(keyboard ? 1 : opacity);
    QFont font("Ubuntu");
    font.setBold(true);
    for (const auto &b : layout) {
        bool active = (b.code == PointerMode && pad) || (b.code == Quick && quick);
        for (auto f : fingers)
            if (b.code == f.code && b.code != Text)
                active = true;
        p.setPen(QPen(active ? QColor("#7af4c5") : QColor(235, 247, 255, 140), 1.5));
        p.setBrush(active ? QColor(13, 114, 92, 190) : QColor(10, 22, 32, keyboard ? 237 : 155));
        if (b.code == Stick) {
            p.drawEllipse(b.area);
            p.setBrush(QColor(220, 246, 247, 148));
            auto c = center() + QPointF((bool(direction & 8) - bool(direction & 2)) * 50,
                                        (bool(direction & 4) - bool(direction & 1)) * 50) *
                                    scale();
            p.drawEllipse(c, 39 * scale(), 39 * scale());
            if (direction & 16)
                p.drawText(b.area, Qt::AlignTop | Qt::AlignHCenter, "▲");
            continue;
        }
        double r = b.area.height() * .28;
        p.drawRoundedRect(b.area, r, r);
        p.setPen(Qt::white);
        font.setPixelSize(b.label.size() > 1 ? 18 : (b.area.height() > 62 ? 32 : 22));
        p.setFont(font);
        p.drawText(b.area, Qt::AlignCenter, b.label);
    }
    if (qEnvironmentVariableIntValue("LC_STATS") && !hidden) {
        font.setPixelSize(16);
        p.setFont(font);
        p.setPen(Qt::white);
        p.setBrush(QColor(10, 22, 32, 185));
        QRectF box(width() / 2 - 47, 15, 94, 34);
        p.drawRoundedRect(box, 10, 10);
        p.drawText(box, Qt::AlignCenter, QString("%1 FPS").arg(frameRate));
    }
    return img;
}

bool cursorVisible() {
    return !captured && !hidden && !keyboard;
}
