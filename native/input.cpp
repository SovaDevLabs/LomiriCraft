#include "bridge.h"
#include <QTouchEvent>
bool hudDirty = true;
bool handleInput(QEvent *e) {
    if (e->type() == QEvent::TouchBegin || e->type() == QEvent::TouchUpdate ||
        e->type() == QEvent::TouchEnd) {
        for (const auto &p : static_cast<QTouchEvent *>(e)->touchPoints()) {
            moveEvent(p.pos().x() * rw / window->width(), p.pos().y() * rh / window->height());
            if (p.state() == Qt::TouchPointPressed)
                mouseEvent(0, 1);
            if (p.state() == Qt::TouchPointReleased)
                mouseEvent(0, 0);
        }
        return true;
    }
    return false;
}
void releaseInput() {}
