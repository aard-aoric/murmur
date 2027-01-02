#include "OutputArea.h"
#include "WinCompat.h"
#include "LuaUtil.h"
#include "MiniWindow.h"
#include "World.h"

#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QTextBlock>
#include <QToolTip>
#include <algorithm>
#include <list>

using LuaUtil::fromBgr;

// mouse flags passed to hotspot callbacks (MUSHclient's miniwin.hotspot_got_* values)
enum { kShift = 0x01, kCtrl = 0x02, kAlt = 0x04, kLeft = 0x10, kRight = 0x20, kDouble = 0x40,
       kNotFirst = 0x80, kMiddle = 0x200, kScrollBack = 0x100 };

static long keyFlags(Qt::KeyboardModifiers m)
{
    return (m & Qt::ShiftModifier ? kShift : 0) | (m & Qt::ControlModifier ? kCtrl : 0) | (m & Qt::AltModifier ? kAlt : 0);
}

// The layer above the text that shows the normal miniwindows. Its mask is the windows'
// area, so clicks anywhere else go to the text underneath.
class WindowLayer : public QWidget {
public:
    explicit WindowLayer(OutputArea *area) : QWidget(area), m_area(area) { setMouseTracking(true); }
protected:
    void paintEvent(QPaintEvent *) override { QPainter p(this); m_area->paintWindows(p, false); }
    void mouseMoveEvent(QMouseEvent *e) override { m_area->mouseMoved(e->position().toPoint(), e->modifiers()); }
    void mousePressEvent(QMouseEvent *e) override { m_area->mousePressed(e->position().toPoint(), e->button(), e->modifiers(), false); }
    void mouseDoubleClickEvent(QMouseEvent *e) override { m_area->mousePressed(e->position().toPoint(), e->button(), e->modifiers(), true); }
    void mouseReleaseEvent(QMouseEvent *e) override { m_area->mouseReleased(e->position().toPoint()); }
    // A miniwindow's wheel handler gets one call per wheel notch (120), as in MUSHclient. A trackpad sends a stream of
    // small steps, sideways ones (y = 0) and momentum after the fingers lift (3 Jan: two fingers zoomed the mapper's
    // continent out, then the rest of the swipe zoomed it straight back in): added up to notches, sideways steps and
    // momentum left out, the sum starting again when the direction turns.
    void wheelEvent(QWheelEvent *e) override
    {
        const QPoint pos = e->position().toPoint();
        const int y = e->angleDelta().y();
        if (e->phase() == Qt::ScrollBegin || (y > 0) != (m_carry > 0)) m_carry = 0;
        if (y != 0 && e->phase() != Qt::ScrollMomentum) m_carry += y;
        const int notches = m_carry / 120;
        m_carry -= notches * 120;
        bool overWindow = m_area->wheel(pos, 0, e->modifiers());   // 0: nothing to send, only whether a window is there
        for (int i = 0; i < qAbs(notches); ++i) overWindow = m_area->wheel(pos, notches > 0 ? 120 : -120, e->modifiers());
        if (!overWindow) e->ignore();   // the output's text scrolls
    }
    void leaveEvent(QEvent *) override { m_area->left(); }
private:
    OutputArea *m_area;
    int m_carry = 0;   // wheel steps not yet a whole notch
};

OutputArea::OutputArea(World *world, QWidget *parent) : QWidget(parent), m_world(world)
{
    m_text = new QPlainTextEdit(this);
    m_text->setFrameShape(QFrame::NoFrame);
    // see-through, so windows drawn underneath the text show
    m_text->setStyleSheet("QPlainTextEdit { background: transparent; color: #c0c0c0; border: none; }");
    m_text->viewport()->setAutoFillBackground(false);
    m_overlay = new WindowLayer(this);
    m_overlay->raise();
    connect(world, &World::miniWindowsChanged, this, &OutputArea::relayout);
    world->showMenu = [this](MiniWindow *w, int x, int y, const QString &items) { return showMenu(w, x, y, items); };
    m_touchHold.setSingleShot(true);
    m_touchHold.setInterval(kTouchHold);
    connect(&m_touchHold, &QTimer::timeout, this, [this] {   // the finger stayed: press now, its moves drag
        if (!m_touch.active || m_touch.scrolling) return;
        const TouchPress t = m_touch;
        m_touch = {};
        pressNow(t.start, Qt::LeftButton, t.mods, t.doubleClick);
    });
}

void OutputArea::resizeEvent(QResizeEvent *)
{
    m_world->outputSize = size();
    relayout();
}

// ---------------------------------------------------------------- layout

// MUSHclient's Calculate_MiniWindow_Rectangles: absolute windows go where they say; the
// others share the edges and corners, and ones that do not fit are hidden for now.
void OutputArea::layoutWindows(bool underneath)
{
    const QRect client = rect();
    QPoint topLeft(0, 0), topRight(client.width(), 0), bottomLeft(0, client.height()),
           bottomRight(client.width(), client.height());
    long topWidths = 0, rightWidths = 0, bottomWidths = 0, leftWidths = 0;
    std::list<MiniWindow *> topOnes, rightOnes, bottomOnes, leftOnes;
    for (const auto &[name, w] : m_world->windowsInZOrder()) {
        w->temporarilyHidden = false;
        if (!w->show || bool(w->flags & MiniWindow::DrawUnderneath) != underneath) continue;
        const int W = w->width, H = w->height;
        if (w->flags & MiniWindow::Absolute) { w->rect = QRect(w->left, w->top, W, H); continue; }
        switch (w->position) {
        case 0: w->rect = client; break;
        case 1: w->rect = QRect(0, 0, int(client.height() * double(W) / qMax(1, H)), client.height()); break;
        case 2: w->rect = client; break;
        case 3: w->rect = QRect(0, 0, int(client.height() * double(W) / qMax(1, H)), client.height()); break;
        case 4: w->rect = QRect(0, 0, W, H);
                topLeft = QPoint(qMax(topLeft.x(), W), qMax(topLeft.y(), H)); break;
        case 5: topWidths += W; topOnes.push_back(w); break;
        case 6: w->rect = QRect(client.width() - W, 0, W, H);
                topRight = QPoint(qMin(topRight.x(), w->rect.left()), qMax(topRight.y(), H)); break;
        case 7: rightWidths += H; rightOnes.push_back(w); break;
        case 8: w->rect = QRect(client.width() - W, client.height() - H, W, H);
                bottomRight = QPoint(qMin(bottomRight.x(), w->rect.left()), qMin(bottomRight.y(), w->rect.top())); break;
        case 9: bottomWidths += W; bottomOnes.push_back(w); break;
        case 10: w->rect = QRect(0, client.height() - H, W, H);
                 bottomLeft = QPoint(qMax(bottomLeft.x(), W), qMin(bottomLeft.y(), w->rect.top())); break;
        case 11: leftWidths += H; leftOnes.push_back(w); break;
        case 12: w->rect = QRect((client.width() - W) / 2, (client.height() - H) / 2, W, H); break;
        default: w->rect = QRect(0, 0, W, H); break;   // 13 tile: drawn tiled over the area
        }
    }
    // shared edges: hide what does not fit, then space the rest evenly
    auto share = [](std::list<MiniWindow *> &ones, long &total, long room, bool horizontal, auto place) {
        while (!ones.empty() && total > room) {
            ones.back()->temporarilyHidden = true;
            total -= horizontal ? ones.back()->width : ones.back()->height;
            ones.pop_back();
        }
        const long gap = (room - total) / long(ones.size() + 1);
        long start = gap;
        for (MiniWindow *w : ones) {
            place(w, start);
            start += (horizontal ? w->width : w->height) + gap;
        }
    };
    share(topOnes, topWidths, topRight.x() - topLeft.x(), true,
          [&](MiniWindow *w, long s) { w->rect = QRect(topLeft.x() + int(s), 0, w->width, w->height); });
    share(rightOnes, rightWidths, bottomRight.y() - topRight.y(), false,
          [&](MiniWindow *w, long s) { w->rect = QRect(client.width() - w->width, topRight.y() + int(s), w->width, w->height); });
    share(bottomOnes, bottomWidths, bottomRight.x() - bottomLeft.x(), true,
          [&](MiniWindow *w, long s) { w->rect = QRect(bottomLeft.x() + int(s), client.height() - w->height, w->width, w->height); });
    share(leftOnes, leftWidths, bottomLeft.y() - topLeft.y(), false,
          [&](MiniWindow *w, long s) { w->rect = QRect(0, topLeft.y() + int(s), w->width, w->height); });
}

void OutputArea::relayout()
{
    // text rectangle: right/bottom <= 0 count from the far edge; all zero = the whole area
    const World::TextRect &t = m_world->textRect;
    QRect textRect = rect();
    if (t.left || t.top || t.right || t.bottom)
        textRect = QRect(QPoint(t.left, t.top),
                         QPoint((t.right <= 0 ? width() + t.right : t.right) - 1, (t.bottom <= 0 ? height() + t.bottom : t.bottom) - 1));
    if (m_text->geometry() != textRect) m_text->setGeometry(textRect);
    m_world->actualTextRect = textRect;

    layoutWindows(true);
    layoutWindows(false);
    QRegion mask;
    for (const auto &[name, w] : m_world->windowsInZOrder())
        if (w->show && !w->temporarilyHidden && !(w->flags & MiniWindow::DrawUnderneath))
            mask += w->position == 13 && !(w->flags & MiniWindow::Absolute) ? rect() : w->rect;
    m_overlay->setGeometry(rect());
    if (mask.isEmpty()) m_overlay->hide();
    else { m_overlay->setMask(mask); m_overlay->show(); m_overlay->raise(); }
    m_overlay->update();
    update();
}

void OutputArea::paintWindows(QPainter &p, bool underneath)
{
    for (const auto &[name, w] : m_world->windowsInZOrder()) {
        if (!w->show || w->temporarilyHidden || bool(w->flags & MiniWindow::DrawUnderneath) != underneath) continue;
        const QImage img = w->displayImage();
        if (w->position == 13 && !(w->flags & MiniWindow::Absolute)) p.drawTiledPixmap(rect(), QPixmap::fromImage(img));
        else if (w->rect.size() != img.size()) p.drawImage(w->rect, img);   // stretched positions
        else p.drawImage(w->rect.topLeft(), img);
    }
}

// Blocks MainWindow::rule marked (QPlainTextEdit does not draw Qt's own horizontal ruler): a grey line
// across the text's middle, as MUSHclient's NoteHr. Only the blocks in view are looked at.
void OutputArea::paintRules(QPainter &p)
{
    QWidget *vp = m_text->viewport();
    p.setPen(QColor(128, 128, 128));
    for (QTextBlock b = m_text->cursorForPosition(QPoint(0, 0)).block(); b.isValid(); b = b.next()) {
        const QRect r = m_text->cursorRect(QTextCursor(b));
        if (r.top() > vp->height()) break;
        if (!b.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) continue;
        const QPoint left = vp->mapTo(this, QPoint(0, r.center().y()));
        p.drawLine(left.x() + 2, left.y(), left.x() + vp->width() - 3, left.y());
    }
}

// Background, the windows under the text, and the text rectangle's border / outside fill.
void OutputArea::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    if (!m_background.isNull()) {   // modes as miniwindow positions: 0-3 stretch, 12 centre, 13 tile, else top-left
        if (m_backgroundMode == 13) p.drawTiledPixmap(rect(), QPixmap::fromImage(m_background));
        else if (m_backgroundMode <= 3) p.drawImage(rect(), m_background);
        else if (m_backgroundMode == 12) p.drawImage((width() - m_background.width()) / 2, (height() - m_background.height()) / 2, m_background);
        else p.drawImage(0, 0, m_background);
    }
    const World::TextRect &t = m_world->textRect;
    const QRect tr = m_world->actualTextRect;
    if (tr != rect() && t.outsideStyle == 0) {   // solid fill outside the text rectangle
        const QRegion outside = QRegion(rect()) - QRegion(tr);
        for (const QRect &r : outside) p.fillRect(r, fromBgr(t.outsideColour));
    }
    paintWindows(p, true);
    if (hasRules) paintRules(p);
    if (t.borderWidth > 0) {
        p.setPen(QPen(fromBgr(t.borderColour), t.borderWidth));
        p.setBrush(Qt::NoBrush);
        const int o = t.borderOffset + t.borderWidth / 2;
        p.drawRect(tr.adjusted(-o, -o, o, o));
    }
}

// ---------------------------------------------------------------- mouse

MiniWindow *OutputArea::hit(QPoint pos, QString *windowName, QString *hotspotId) const
{
    hotspotId->clear();
    const auto order = m_world->windowsInZOrder();
    for (auto it = order.rbegin(); it != order.rend(); ++it) {   // topmost first
        MiniWindow *w = it->second;
        if (!w->show || w->temporarilyHidden) continue;
        if (w->flags & (MiniWindow::DrawUnderneath | MiniWindow::IgnoreMouse)) continue;
        if (!w->rect.contains(pos)) continue;
        *windowName = it->first;
        const QPoint rel = pos - w->rect.topLeft();
        for (const auto &[id, h] : w->hotspots)   // first hotspot in name order, as MUSHclient
            if (h.rect.contains(rel)) { *hotspotId = id; break; }
        if (m_world->touchScroll) *hotspotId = nearSpot(w, rel, *hotspotId);
        return w;
    }
    windowName->clear();
    return nullptr;
}

// touch_scroll: a fingertip is wider than a pointer. A tap on no hotspot, or on one that holds smaller ones (a text
// window's whole-area spot under its links), goes to the nearest clickable hotspot within kTapReach px; inside a
// holder only its own spots count, so a tap on the text never reaches the title bar's close button. A spot of the
// same size is no smaller one (S&D adds a pressed copy of a button over it: that copy must not take the tap).
QString OutputArea::nearSpot(const MiniWindow *w, QPoint rel, const QString &hs) const
{
    const auto under = w->hotspots.find(hs);
    const QRect *holder = under == w->hotspots.end() ? nullptr : &under->second.rect;
    if (holder && std::none_of(w->hotspots.begin(), w->hotspots.end(),
                               [&](const auto &kv) { return kv.first != hs && kv.second.rect != *holder && holder->contains(kv.second.rect); }))
        return hs;   // a plain spot: it was hit
    QString best = hs;
    int bestDistance = kTapReach * kTapReach + 1;
    for (const auto &[id, h] : w->hotspots) {
        if (id == hs || (h.mouseDown.isEmpty() && h.mouseUp.isEmpty())) continue;
        if (holder && !holder->contains(h.rect)) continue;
        const int dx = std::max({h.rect.left() - rel.x(), 0, rel.x() - h.rect.right()});
        const int dy = std::max({h.rect.top() - rel.y(), 0, rel.y() - h.rect.bottom()});
        if (dx * dx + dy * dy < bestDistance) { bestDistance = dx * dx + dy * dy; best = id; }
    }
    return best;
}

void OutputArea::call(MiniWindow *w, const QString &function, long flags, const QString &hotspotId)
{
    m_world->callHotspot(w->callbackPlugin, function, flags, hotspotId);
}

void OutputArea::setHotspotCursor(const Hotspot *h)
{
    static const Qt::CursorShape shapes[] = {Qt::ArrowCursor, Qt::PointingHandCursor, Qt::IBeamCursor,
        Qt::CrossCursor, Qt::WaitCursor, Qt::UpArrowCursor, Qt::SizeFDiagCursor, Qt::SizeBDiagCursor,
        Qt::SizeHorCursor, Qt::SizeVerCursor, Qt::SizeAllCursor, Qt::ForbiddenCursor, Qt::WhatsThisCursor};
    const int c = h ? h->cursor : 0;
    if (c < 0) m_overlay->setCursor(Qt::BlankCursor);
    else m_overlay->setCursor(shapes[qBound(0, c, 12)]);
}

// The rules of MUSHclient's Mouse_Move_MiniWindow: while a button is down only the drag
// callback runs; otherwise leaving a hotspot cancels its mouse-over and entering one starts it.
void OutputArea::mouseMoved(QPoint pos, Qt::KeyboardModifiers mods)
{
    if (m_touch.active) {   // touch_scroll: a finger on a scrollable spot
        if (!m_touch.scrolling && (pos - m_touch.start).manhattanLength() < kTapSlop) return;
        m_touch.scrolling = true;
        m_touchHold.stop();
        m_touch.carry += pos.y() - m_touch.last.y();
        m_touch.last = pos;
        // a wheel step per 12 px; size 36 = 12 px for TextRect (it scrolls ceil(size / 3 / line height) lines),
        // positive (finger down) = back to older lines, as a wheel turned up
        for (; qAbs(m_touch.carry) >= 12; m_touch.carry -= m_touch.carry > 0 ? 12 : -12)
            wheel(m_touch.start, m_touch.carry > 0 ? 36 : -36, m_touch.mods);
        return;
    }
    if (MiniWindow *down = m_world->window(m_downWindow)) {
        down->clientMouse = pos;
        const auto h = down->hotspots.find(down->mouseDownHotspot);
        if (h != down->hotspots.end() && !h->second.dragMove.isEmpty())
            call(down, h->second.dragMove, down->flagsOnMouseDown | keyFlags(mods), down->mouseDownHotspot);
        return;
    }
    QString name, hs;
    MiniWindow *w = hit(pos, &name, &hs);
    if (name != m_previousWindow) {   // left the previous window: cancel its mouse-over
        if (MiniWindow *old = m_world->window(m_previousWindow)) {
            const QString oldHs = old->mouseOverHotspot;
            old->mouseOverHotspot.clear();
            const auto h = old->hotspots.find(oldHs);
            if (!oldHs.isEmpty() && h != old->hotspots.end()) {
                QToolTip::hideText();
                call(old, h->second.cancelMouseOver, 0, oldHs);
            }
        }
    }
    m_previousWindow = name;
    if (!w) { setHotspotCursor(nullptr); return; }
    w->lastMouse = pos - w->rect.topLeft();
    w->clientMouse = pos;
    ++w->mouseUpdates;
    const QString oldHs = w->mouseOverHotspot;
    w->mouseOverHotspot = hs;
    if (!oldHs.isEmpty() && oldHs != hs) {
        const auto h = w->hotspots.find(oldHs);
        if (h != w->hotspots.end()) { QToolTip::hideText(); call(w, h->second.cancelMouseOver, 0, oldHs); }
    }
    w = m_world->window(name);   // a callback may have deleted it
    if (!w) return;
    const auto h = w->hotspots.find(hs);
    if (hs.isEmpty() || h == w->hotspots.end()) { setHotspotCursor(nullptr); return; }
    setHotspotCursor(&h->second);
    if (hs != oldHs) {
        const QString tip = h->second.tooltip;
        call(w, h->second.mouseOver, 0, hs);
        if (!tip.isEmpty() && m_world->tooltips) QToolTip::showText(m_overlay->mapToGlobal(pos), QString(tip).replace('\t', '\n'), m_overlay);
    } else if (h->second.flags & 1) {
        call(w, h->second.mouseOver, kNotFirst, hs);
    }
}

void OutputArea::mousePressed(QPoint pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool doubleClick)
{
    if (m_world->touchScroll && button == Qt::LeftButton) {
        QString name, hs;
        if (const MiniWindow *w = hit(pos, &name, &hs); w && !wheelSpot(w, pos).isEmpty()) {
            m_touch = {true, false, doubleClick, pos, pos, 0, mods};   // a tap or a scroll: the move or the release decides
            const auto h = w->hotspots.find(hs);
            if (h != w->hotspots.end() && !h->second.dragMove.isEmpty()) m_touchHold.start();   // or a hold: a drag
            return;
        }
    }
    pressNow(pos, button, mods, doubleClick);
}

void OutputArea::pressNow(QPoint pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool doubleClick)
{
    const long buttonFlag = button == Qt::RightButton ? kRight : button == Qt::MiddleButton ? kMiddle : kLeft;
    const long flags = buttonFlag | keyFlags(mods) | (doubleClick ? kDouble : 0);
    QString name, hs;
    MiniWindow *w = hit(pos, &name, &hs);
    if (!w) return;
    w->lastMouse = pos - w->rect.topLeft();
    w->clientMouse = pos;
    ++w->mouseUpdates;
    if (!w->mouseOverHotspot.isEmpty()) {   // pressing ends the mouse-over
        const QString oldHs = w->mouseOverHotspot;
        w->mouseOverHotspot.clear();
        const auto h = w->hotspots.find(oldHs);
        QToolTip::hideText();
        if (h != w->hotspots.end()) call(w, h->second.cancelMouseOver, 0, oldHs);
        if (!(w = m_world->window(name))) return;
    }
    w->mouseDownHotspot = hs;
    m_downWindow = name;
    m_previousWindow = name;
    const auto h = w->hotspots.find(hs);
    if (!hs.isEmpty() && h != w->hotspots.end()) {
        w->flagsOnMouseDown = flags & (kLeft | kRight | kDouble | kMiddle);
        call(w, h->second.mouseDown, flags, hs);
    }
}

// MUSHclient's Mouse_Up_MiniWindow: mouse-up if released on the hotspot it went down on,
// otherwise cancel-mouse-down; a drag handler gets its release callback either way.
void OutputArea::mouseReleased(QPoint pos)
{
    if (m_touch.active) {
        m_touchHold.stop();
        const TouchPress t = m_touch;
        m_touch = {};
        if (!t.scrolling) {   // a tap: the click it was
            pressNow(t.start, Qt::LeftButton, t.mods, t.doubleClick);
            releaseNow(t.start);
        }
        return;
    }
    releaseNow(pos);
}

void OutputArea::releaseNow(QPoint pos)
{
    MiniWindow *down = m_world->window(m_downWindow);
    const QString downName = m_downWindow;
    m_downWindow.clear();
    if (!down) return;
    const QString oldDown = down->mouseDownHotspot;
    down->mouseDownHotspot.clear();
    down->clientMouse = pos;
    const long flags = down->flagsOnMouseDown;
    QString name, hs;
    hit(pos, &name, &hs);
    if (!oldDown.isEmpty()) {
        const auto h = down->hotspots.find(oldDown);
        if (h != down->hotspots.end()) {
            const Hotspot spot = h->second;   // callbacks may delete it
            if (!spot.dragRelease.isEmpty()) call(down, spot.dragRelease, flags, oldDown);
            if (MiniWindow *again = m_world->window(downName)) {
                if (name == downName && hs == oldDown) call(again, spot.mouseUp, flags, oldDown);
                else call(again, spot.cancelMouseDown, flags, oldDown);
            }
        }
    }
    m_previousWindow.clear();
    if (MiniWindow *again = m_world->window(downName)) again->mouseOverHotspot.clear();
    mouseMoved(pos, Qt::NoModifier);   // maybe over a hotspot again
}

bool OutputArea::wheel(QPoint pos, int delta, Qt::KeyboardModifiers mods)
{
    QString name, hs;
    MiniWindow *w = hit(pos, &name, &hs);
    if (!w) return false;
    const QString id = wheelSpot(w, pos);
    if (!id.isEmpty() && delta != 0)
        call(w, w->hotspots.at(id).scrollWheel, (delta < 0 ? kScrollBack : 0) | keyFlags(mods) | (long(qAbs(delta)) << 16), id);
    return true;   // over a window: the text underneath does not scroll
}

QString OutputArea::wheelSpot(const MiniWindow *w, QPoint pos) const
{
    for (const auto &[id, h] : w->hotspots)
        if (!h.scrollWheel.isEmpty() && h.rect.contains(pos - w->rect.topLeft())) return id;
    return {};
}

void OutputArea::left()
{
    if (!m_downWindow.isEmpty()) return;   // dragging: the move callbacks go on
    mouseMoved(QPoint(-100000, -100000), Qt::NoModifier);
}

// ---------------------------------------------------------------- WindowMenu

// Items "a | - | ^disabled | +checked | >sub | x | < | b"; "!" first = return the number;
// "~XY" = alignment (ignored: the menu opens at the point).
QString OutputArea::showMenu(MiniWindow *w, int x, int y, const QString &items)
{
    if (!w->show || w->temporarilyHidden || x < 0 || x > w->width || y < 0 || y > w->height) return {};
    if (qEnvironmentVariableIsSet("MURMUR_MENU_LOG")) {   // tests: print the menu, pick nothing
        m_world->noteRun("MENU " + items, QColor()); m_world->noteEnd();
        return {};
    }
    QString spec = items;
    bool returnNumber = false;
    if (spec.startsWith('!')) { returnNumber = true; spec.remove(0, 1); }
    if (spec.startsWith('~') && spec.size() > 3) spec.remove(0, 3);
    const QStringList parts = spec.split('|');
    if (parts.isEmpty()) return {};
    QMenu top;
    QList<QMenu *> stack{&top};
    int number = 0;
    for (QString item : parts) {
        item = item.trimmed();
        if (item.isEmpty() || item == "-") { stack.last()->addSeparator(); continue; }
        if (item.startsWith('>')) { stack << stack.last()->addMenu(item.mid(1).trimmed()); continue; }
        if (item.startsWith('<')) { if (stack.size() > 1) stack.removeLast(); continue; }
        bool disabled = false, checked = false;
        while (item.startsWith('^') || item.startsWith('+')) {
            (item[0] == '^' ? disabled : checked) = true;
            item.remove(0, 1);
        }
        QAction *a = stack.last()->addAction(item.trimmed());
        a->setEnabled(!disabled);
        a->setCheckable(checked);
        a->setChecked(checked);
        if (!disabled) a->setData(++number);
    }
    QAction *chosen = top.exec(mapToGlobal(w->rect.topLeft() + QPoint(x, y)));
    if (!chosen) return {};
    return returnNumber ? QString::number(chosen->data().toInt()) : chosen->text();
}

const char *OutputArea::setBackgroundImage(const QString &file, int mode)
{
    if (file.isEmpty()) { m_background = QImage(); update(); return "eOK"; }
    QImage img(onDisk(QString(file).replace('\\', '/')));
    if (img.isNull()) return "eFileNotFound";
    m_background = img;
    m_backgroundMode = mode;
    update();
    return "eOK";
}
