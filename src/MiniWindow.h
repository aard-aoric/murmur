// A MUSHclient miniwindow: an off-screen image plugins draw into, shown over the output.
// Port of MUSHclient's CMiniWindow (miniwindow.cpp); colours are BGR integers as there.
#pragma once
#include <QDateTime>
#include <QBrush>
#include <QFont>
#include <QPen>
#include <QImage>
#include <QRect>
#include <QString>
#include <map>

struct Hotspot {
    QRect rect;   // inside the window
    QString mouseOver, cancelMouseOver, mouseDown, cancelMouseDown, mouseUp, tooltip;
    QString dragMove, dragRelease, scrollWheel;
    int cursor = 0;
    long flags = 0;   // 1 = report every mouse-over, not just the first
};

class MiniWindow {
public:
    // flags of WindowCreate
    enum { DrawUnderneath = 1, Absolute = 2, Transparent = 4, IgnoreMouse = 8, KeepHotspots = 16 };

    void create(int left, int top, int width, int height, int position, long flags, long background);
    void resize(int width, int height, long background);

    // drawing (results are MUSHclient error codes by name: "eOK", ...)
    const char *rectOp(int action, int left, int top, int right, int bottom, long colour1, long colour2);
    const char *circleOp(int action, int left, int top, int right, int bottom, long penColour, long penStyle,
                         int penWidth, long brushColour, long brushStyle, int e1, int e2, int e3, int e4);
    const char *imageOp(int action, int left, int top, int right, int bottom, long penColour, long penStyle, int penWidth,
                        const QString &imageId, int ellipseWidth, int ellipseHeight);
    const char *shape(int action, int left, int top, int right, int bottom, const QPen &pen, const QBrush &brush,
                      const QColor &background, int e1, int e2, int e3, int e4);   // circleOp and imageOp draw with it
    const char *line(int x1, int y1, int x2, int y2, long penColour, long penStyle, int penWidth);
    const char *arc(int left, int top, int right, int bottom, int x1, int y1, int x2, int y2,
                    long penColour, long penStyle, int penWidth);
    const char *polygon(const QString &points, long penColour, long penStyle, int penWidth,
                        long brushColour, long brushStyle, bool close, bool winding);
    const char *bezier(const QString &points, long penColour, long penStyle, int penWidth);
    const char *gradient(int left, int top, int right, int bottom, long start, long end, int mode);
    const char *font(const QString &id, const QString &name, double size, bool bold, bool italic,
                     bool underline, bool strikeout, int pitchAndFamily);
    long text(const QString &fontId, const QString &text, int left, int top, int right, int bottom, long colour);
    long textWidth(const QString &fontId, const QString &text) const;
    QVariant fontInfo(const QString &fontId, int type) const;
    const char *loadImage(const QString &id, const QString &file);
    const char *drawImage(const QString &id, int left, int top, int right, int bottom, int mode,
                          int srcLeft, int srcTop, int srcRight, int srcBottom);
    const char *drawImageAlpha(const QString &id, int left, int top, int right, int bottom, double opacity,
                               int srcLeft, int srcTop);
    const char *blendImage(const QString &id, int left, int top, int right, int bottom, int mode, double opacity,
                           int srcLeft, int srcTop, int srcRight, int srcBottom);
    void setPixel(int x, int y, long colour);
    long getPixel(int x, int y) const;

    int fixRight(int right) const { return right <= 0 ? width + right : right; }
    int fixBottom(int bottom) const { return bottom <= 0 ? height + bottom : bottom; }

    // what the output window shows: the image, with the background colour see-through if Transparent
    QImage displayImage() const;

    QImage image;
    int left = 0, top = 0, width = 0, height = 0;
    int position = 0;
    long flags = 0;
    long background = 0;
    bool show = false;
    bool temporarilyHidden = false;   // no room for it in its layout position
    int zOrder = 0;
    QString creatingPlugin;           // WindowInfo 23
    QString callbackPlugin;           // the plugin whose hotspot callbacks run
    QDateTime installed = QDateTime::currentDateTime();
    QRect rect;                       // where it is in the output area right now

    std::map<QString, QFont> fonts;   // std::map: listed in name order like MUSHclient
    std::map<QString, QImage> images;
    std::map<QString, Hotspot> hotspots;

    // mouse state (WindowInfo 14-20)
    QPoint lastMouse, clientMouse;
    long mouseUpdates = 0;
    QString mouseOverHotspot, mouseDownHotspot;
    long flagsOnMouseDown = 0;
};
