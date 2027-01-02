// The output area: the text view (inside the text rectangle) plus the miniwindows, drawn
// under it (flag 1) or over it, with their hotspots. Ported from MUSHclient's mushview.cpp
// (Calculate_MiniWindow_Rectangles, Mouse_*_MiniWindow).
#pragma once
#include <QPlainTextEdit>
#include <QTimer>
#include <QWidget>

class World;
class MiniWindow;
struct Hotspot;

class OutputArea : public QWidget {
    Q_OBJECT
public:
    OutputArea(World *world, QWidget *parent = nullptr);
    QPlainTextEdit *text() const { return m_text; }
    QString showMenu(MiniWindow *w, int x, int y, const QString &items);
    const char *setBackgroundImage(const QString &file, int mode);   // "" removes it
    bool hasRules = false;   // a NoteHr line is in the text: paintEvent draws the rules (none: no cost)

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    friend class WindowLayer;
    void relayout();                             // positions, text rectangle, overlay mask
    void layoutWindows(bool underneath);
    void paintWindows(QPainter &p, bool underneath);
    void paintRules(QPainter &p);   // NoteHr lines, under the (see-through) text
    // mouse, from the overlay (positions are output-area coordinates)
    void mouseMoved(QPoint pos, Qt::KeyboardModifiers mods);
    void mousePressed(QPoint pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool doubleClick);
    void mouseReleased(QPoint pos);
    void pressNow(QPoint pos, Qt::MouseButton button, Qt::KeyboardModifiers mods, bool doubleClick);
    void releaseNow(QPoint pos);
    bool wheel(QPoint pos, int delta, Qt::KeyboardModifiers mods);   // true over a window; delta 0 = only that, nothing sent
    QString wheelSpot(const MiniWindow *w, QPoint pos) const;   // the hotspot under pos with a wheel handler
    void left();                                  // the mouse left all miniwindows
    MiniWindow *hit(QPoint pos, QString *windowName, QString *hotspotId) const;
    QString nearSpot(const MiniWindow *w, QPoint rel, const QString &hs) const;   // touch_scroll: a near miss hits
    void call(MiniWindow *w, const QString &function, long flags, const QString &hotspotId);
    void setHotspotCursor(const Hotspot *h);

    World *m_world;
    QPlainTextEdit *m_text;
    QWidget *m_overlay;
    QString m_previousWindow;   // the window the mouse was last over (or pressed in)
    QString m_downWindow;       // the window a button went down in
    // touch_scroll: a left press on a spot that takes the wheel waits; moved kTapSlop px it scrolls (the press is
    // never sent), released before that it is sent as a click; held kTouchHold ms on a spot that also drags (the
    // splitscreen's bar, a text window's selection, the mapper's pan) it is pressed, so the finger drags it
    static constexpr int kTapSlop = 20;   // a finger rolls a few px in a tap (noVNC sends a move of 10 px or more as a drag)
    static constexpr int kTouchHold = 500;
    static constexpr int kTapReach = 12;  // a tap this close to a hotspot (in a gap between buttons) still hits it
    struct TouchPress { bool active = false, scrolling = false, doubleClick = false; QPoint start, last; int carry = 0;
                        Qt::KeyboardModifiers mods; } m_touch;
    QTimer m_touchHold;
    QImage m_background;        // SetBackgroundImage, drawn under everything
    int m_backgroundMode = 0;
};
