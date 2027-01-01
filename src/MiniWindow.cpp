#include "MiniWindow.h"
#include "WinCompat.h"
#include "LuaUtil.h"

#include <QFontInfo>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QMap>
#include <QVariant>
#include <cmath>

using LuaUtil::fromBgr;

namespace {

// GDI draws shapes without antialiasing and excludes the right/bottom edge.
struct Painter : QPainter {
    explicit Painter(QImage *img) : QPainter(img) { setRenderHint(QPainter::Antialiasing, false); }
};

// Pen styles as GDI: 0 solid, 1 dash, 2 dot, 3 dash-dot, 4 dash-dot-dot, 5 none, 6 inside frame;
// 0x100 / 0x200 square / flat ends, 0x1000 / 0x2000 bevel / miter joins. Width 0 = 1 pixel.
// A patterned pen wider than 1 needs an end or join flag (Fiendish's ValidatePenStyle: a geometric pen).
bool makePen(long colour, long style, int width, QPen *pen)
{
    const int kind = int(style & 0x0f);
    if (kind > 6 || (kind >= 1 && kind <= 4 && width > 1 && (style & 0xff00) == 0)) return false;
    if ((style & 0x0f00) > 0x200 || (style & 0xf000) > 0x2000) return false;
    static const Qt::PenStyle kinds[] = {Qt::SolidLine, Qt::DashLine, Qt::DotLine, Qt::DashDotLine,
                                         Qt::DashDotDotLine, Qt::NoPen, Qt::SolidLine};
    *pen = QPen(fromBgr(colour), qMax(1, width), kinds[kind]);
    pen->setCapStyle((style & 0x0f00) == 0x100 ? Qt::SquareCap : (style & 0x0f00) == 0x200 ? Qt::FlatCap : Qt::RoundCap);
    pen->setJoinStyle((style & 0xf000) == 0x1000 ? Qt::BevelJoin : (style & 0xf000) == 0x2000 ? Qt::MiterJoin : Qt::RoundJoin);
    return true;
}

// Brush styles: 0 solid, 1 none, 2-7 hatches, 8-12 patterns (MUSHclient's ValidateBrushStyle).
bool makeBrush(long colour, long penColour, long style, QBrush *brush)
{
    static const Qt::BrushStyle hatches[] = {Qt::HorPattern, Qt::VerPattern, Qt::FDiagPattern,
                                             Qt::BDiagPattern, Qt::CrossPattern, Qt::DiagCrossPattern};
    static const Qt::BrushStyle patterns[] = {Qt::Dense4Pattern, Qt::Dense3Pattern, Qt::Dense2Pattern,
                                              Qt::HorPattern, Qt::VerPattern};
    if (style == 0) *brush = QBrush(fromBgr(colour));
    else if (style == 1) *brush = Qt::NoBrush;
    else if (style <= 7) *brush = QBrush(fromBgr(penColour), hatches[style - 2]);
    else if (style <= 12) *brush = QBrush(fromBgr(colour), patterns[style - 8]);
    else return false;
    return true;
}

// GDI rectangle (l,t,r,b) with r/b exclusive, as the QRect Qt draws a 1-pixel outline on.
QRect outline(int l, int t, int r, int b) { return QRect(l, t, r - l - 1, b - t - 1); }

QList<QPointF> parsePoints(const QString &s)
{
    QList<QPointF> pts;
    const QStringList v = s.split(',', Qt::SkipEmptyParts);
    for (int i = 0; i + 1 < v.size(); i += 2) pts << QPointF(v[i].trimmed().toDouble(), v[i + 1].trimmed().toDouble());
    return pts;
}

} // namespace

void MiniWindow::create(int l, int t, int w, int h, int pos, long f, long bg)
{
    left = l; top = t; width = w; height = h;
    position = pos; flags = f; background = bg;
    image = QImage(qMax(w, 1), qMax(h, 1), QImage::Format_RGB32);
    image.fill(fromBgr(bg));
    show = false;
    if (!(flags & KeepHotspots)) {
        hotspots.clear();
        mouseOverHotspot.clear();
        mouseDownHotspot.clear();
    }
}

void MiniWindow::resize(int w, int h, long bg)
{
    QImage old = image;
    width = w; height = h;
    image = QImage(qMax(w, 1), qMax(h, 1), QImage::Format_RGB32);
    image.fill(fromBgr(bg));
    QPainter(&image).drawImage(0, 0, old);   // keeps what was drawn (MUSHclient copies it across)
}

const char *MiniWindow::rectOp(int action, int l, int t, int r, int b, long c1, long c2)
{
    r = fixRight(r);
    b = fixBottom(b);
    Painter p(&image);
    switch (action) {
    case 1: p.setPen(fromBgr(c1)); p.drawRect(outline(l, t, r, b)); break;     // frame
    case 2: p.fillRect(QRect(l, t, r - l, b - t), fromBgr(c1)); break;         // fill
    case 3: p.setCompositionMode(QPainter::RasterOp_SourceXorDestination);     // invert
            p.fillRect(QRect(l, t, r - l, b - t), Qt::white); break;
    case 4: {                                                                   // 3D rect
        p.setPen(fromBgr(c1));
        p.drawLine(l, t, r - 2, t); p.drawLine(l, t, l, b - 2);
        p.setPen(fromBgr(c2));
        p.drawLine(r - 1, t, r - 1, b - 1); p.drawLine(l, b - 1, r - 1, b - 1);
        break;
    }
    case 5: {   // DrawEdge: raised 5, etched 6, bump 9, sunken 10; c2 = which sides (+0x800 fill)
        if (c1 != 5 && c1 != 6 && c1 != 9 && c1 != 10) return "eBadParameter";
        if ((c2 & 0xff) > 0x1f) return "eBadParameter";
        const QColor light(255, 255, 255), shadow(160, 160, 160), dark(105, 105, 105), face(240, 240, 240);
        const bool sunken = c1 == 10 || c1 == 6;
        if (c2 & 0x800) p.fillRect(QRect(l, t, r - l, b - t), face);
        auto edge = [&](int inset, const QColor &tl, const QColor &br) {
            const int L = l + inset, T = t + inset, R = r - 1 - inset, B = b - 1 - inset;
            p.setPen(tl);
            if (c2 & 0x1) p.drawLine(L, T, L, B);   // left
            if (c2 & 0x2) p.drawLine(L, T, R, T);   // top
            p.setPen(br);
            if (c2 & 0x4) p.drawLine(R, T, R, B);   // right
            if (c2 & 0x8) p.drawLine(L, B, R, B);   // bottom
        };
        edge(0, sunken ? shadow : light, sunken ? light : dark);
        edge(1, sunken ? dark : face, sunken ? face : shadow);
        break;
    }
    case 6: case 7: {   // flood fill (6: up to border colour c1, 7: while on surface colour c1)
        if (!image.rect().contains(l, t)) break;
        const QRgb target = fromBgr(c1).rgb(), fill = fromBgr(c2).rgb();
        const bool surface = action == 7;
        QList<QPoint> stack{QPoint(l, t)};
        QImage seen(image.size(), QImage::Format_Mono);
        seen.fill(0);
        p.end();
        while (!stack.isEmpty()) {
            const QPoint q = stack.takeLast();
            if (!image.rect().contains(q) || seen.pixelIndex(q)) continue;
            const QRgb here = image.pixel(q) | 0xff000000;
            if (surface ? here != (target | 0xff000000) : here == (target | 0xff000000)) continue;
            seen.setPixel(q, 1);
            image.setPixel(q, fill);
            stack << QPoint(q.x() + 1, q.y()) << QPoint(q.x() - 1, q.y()) << QPoint(q.x(), q.y() + 1) << QPoint(q.x(), q.y() - 1);
        }
        break;
    }
    default: return "eUnknownOption";
    }
    return "eOK";
}

const char *MiniWindow::circleOp(int action, int l, int t, int r, int b, long penColour, long penStyle, int penWidth,
                                 long brushColour, long brushStyle, int e1, int e2, int e3, int e4)
{
    QPen pen;
    QBrush brush;
    if (!makePen(penColour, penStyle, penWidth, &pen)) return "ePenStyleNotValid";
    if (!makeBrush(brushColour, penColour, brushStyle, &brush)) return "eBrushStyleNotValid";
    QColor background;   // hatches/patterns: background behind the lines
    if (brushStyle >= 2 && brushColour != -1) background = fromBgr(brushStyle <= 7 ? brushColour : penColour);
    return shape(action, l, t, r, b, pen, brush, background, e1, e2, e3, e4);
}

// WindowImageOp: an ellipse, rectangle or rounded rectangle filled with an installed image, tiled (a GDI pattern brush)
const char *MiniWindow::imageOp(int action, int l, int t, int r, int b, long penColour, long penStyle, int penWidth,
                                const QString &imageId, int e1, int e2)
{
    const auto it = images.find(imageId);
    if (it == images.end()) return "eImageNotInstalled";
    QPen pen;
    if (!makePen(penColour, penStyle, penWidth, &pen)) return "ePenStyleNotValid";
    if (action < 1 || action > 3) return "eUnknownOption";
    return shape(action, l, t, r, b, pen, QBrush(it->second), QColor(), e1, e2, 0, 0);
}

// circleOp's shapes (1 ellipse, 2 rectangle, 3 round rectangle, 4 chord, 5 pie) with a ready pen and brush
const char *MiniWindow::shape(int action, int l, int t, int r, int b, const QPen &pen, const QBrush &brush,
                              const QColor &background, int e1, int e2, int e3, int e4)
{
    r = fixRight(r);
    b = fixBottom(b);
    Painter p(&image);
    if (background.isValid()) p.setBackgroundMode(Qt::OpaqueMode), p.setBackground(background);
    p.setPen(pen);
    p.setBrush(brush);
    const QRect box = outline(l, t, r, b);
    auto angle = [&](int x, int y) {   // GDI gives arc ends as points; Qt wants 1/16 degrees
        const QPointF c = QRectF(box).center();
        return int(std::atan2(c.y() - y, x - c.x()) * 180 / M_PI * 16);
    };
    switch (action) {
    case 1: p.drawEllipse(box); break;
    case 2: p.drawRect(box); break;
    case 3: p.drawRoundedRect(box, e1 / 2.0, e2 / 2.0); break;
    case 4: case 5: {   // chord / pie, counter-clockwise from (e1,e2) to (e3,e4)
        const int a1 = angle(e1, e2);
        int span = angle(e3, e4) - a1;
        if (span <= 0) span += 360 * 16;
        if (action == 4) p.drawChord(box, a1, span); else p.drawPie(box, a1, span);
        break;
    }
    default: return "eUnknownOption";
    }
    return "eOK";
}

const char *MiniWindow::line(int x1, int y1, int x2, int y2, long penColour, long penStyle, int penWidth)
{
    QPen pen;
    if (!makePen(penColour, penStyle, penWidth, &pen)) return "ePenStyleNotValid";
    Painter p(&image);
    p.setPen(pen);
    p.drawLine(x1, y1, x2, y2);   // GDI LineTo leaves out the last pixel; one pixel of difference
    return "eOK";
}

const char *MiniWindow::arc(int l, int t, int r, int b, int x1, int y1, int x2, int y2,
                            long penColour, long penStyle, int penWidth)
{
    QPen pen;
    if (!makePen(penColour, penStyle, penWidth, &pen)) return "ePenStyleNotValid";
    const QRect box = outline(l, t, fixRight(r), fixBottom(b));
    const QPointF c = QRectF(box).center();
    const int a1 = int(std::atan2(c.y() - y1, x1 - c.x()) * 180 / M_PI * 16);
    int span = int(std::atan2(c.y() - fixBottom(y2), fixRight(x2) - c.x()) * 180 / M_PI * 16) - a1;
    if (span <= 0) span += 360 * 16;
    Painter p(&image);
    p.setPen(pen);
    p.drawArc(box, a1, span);
    return "eOK";
}

const char *MiniWindow::polygon(const QString &points, long penColour, long penStyle, int penWidth,
                                long brushColour, long brushStyle, bool close, bool winding)
{
    QPen pen;
    QBrush brush;
    if (!makePen(penColour, penStyle, penWidth, &pen)) return "ePenStyleNotValid";
    if (!makeBrush(brushColour, penColour, brushStyle, &brush)) return "eBrushStyleNotValid";
    const QList<QPointF> pts = parsePoints(points);
    if (pts.size() < 2) return "eInvalidNumberOfPoints";
    Painter p(&image);
    p.setPen(pen);
    p.setBrush(brush);
    if (close) p.drawPolygon(pts.constData(), int(pts.size()), winding ? Qt::WindingFill : Qt::OddEvenFill);
    else p.drawPolyline(pts.constData(), int(pts.size()));
    return "eOK";
}

const char *MiniWindow::bezier(const QString &points, long penColour, long penStyle, int penWidth)
{
    QPen pen;
    if (!makePen(penColour, penStyle, penWidth, &pen)) return "ePenStyleNotValid";
    const QList<QPointF> pts = parsePoints(points);
    if (pts.size() < 4 || (pts.size() - 1) % 3) return "eInvalidNumberOfPoints";
    QPainterPath path(pts[0]);
    for (int i = 1; i + 2 < pts.size(); i += 3) path.cubicTo(pts[i], pts[i + 1], pts[i + 2]);
    Painter p(&image);
    p.setPen(pen);
    p.drawPath(path);
    return "eOK";
}

const char *MiniWindow::gradient(int l, int t, int r, int b, long start, long end, int mode)
{
    r = fixRight(r);
    b = fixBottom(b);
    if (mode != 1 && mode != 2) return "eUnknownOption";   // 1 left-right, 2 top-bottom (3 texture: not yet)
    QLinearGradient g(l, t, mode == 1 ? r : l, mode == 2 ? b : t);
    g.setColorAt(0, fromBgr(start));
    g.setColorAt(1, fromBgr(end));
    Painter(&image).fillRect(QRect(l, t, r - l, b - t), g);
    return "eOK";
}

// Point sizes become pixels at 96 dpi, as on Windows, so layouts computed from font
// metrics match what the plugin author saw.
const char *MiniWindow::font(const QString &id, const QString &name, double size, bool bold, bool italic,
                             bool underline, bool strikeout, int pitchAndFamily)
{
    fonts.erase(id);
    if (name.isEmpty() && size == 0) return "eOK";
    QFont f(name);
    f.setPixelSize(qMax(1, int(std::lround((size ? size : 10.0) * 96.0 / 72.0))));
    f.setBold(bold);
    f.setItalic(italic);
    f.setUnderline(underline);
    f.setStrikeOut(strikeout);
    if ((pitchAndFamily & 3) == 1 || (pitchAndFamily & 0xf0) == 0x30) f.setStyleHint(QFont::TypeWriter);
    else if ((pitchAndFamily & 0xf0) == 0x20) f.setStyleHint(QFont::SansSerif);
    // Windows draws every character a whole number of pixels wide; macOS does not (Courier New
    // at 12 px is 7.2). Plugins place each style run at the rounded width of the runs before it,
    // so a row cut into many runs drifted left (amx's right walls out of line). For a fixed-width
    // font, spacing makes each character exactly its rounded width, as on Windows.
    if (QFontInfo(f).fixedPitch()) {
        const qreal advance = QFontMetricsF(f).horizontalAdvance(QLatin1Char('0'));
        const qreal delta = std::round(advance) - advance;
        if (delta != 0) f.setLetterSpacing(QFont::AbsoluteSpacing, delta);
    }
    fonts[id] = f;
    return "eOK";
}

long MiniWindow::text(const QString &fontId, const QString &str, int l, int t, int r, int b, long colour)
{
    const auto it = fonts.find(fontId);
    if (it == fonts.end()) return -2;
    if (str.isEmpty()) return 0;
    r = fixRight(r);
    b = fixBottom(b);
    const QFontMetrics fm(it->second);
    QPainter p(&image);
    p.setClipRect(QRect(l, t, r - l, b - t));
    p.setFont(it->second);
    p.setPen(fromBgr(colour));
    p.drawText(l, t + fm.ascent(), str);
    return qMin(long(fm.horizontalAdvance(str)), long(r - l));   // clipped: the rectangle's width
}

long MiniWindow::textWidth(const QString &fontId, const QString &str) const
{
    const auto it = fonts.find(fontId);
    if (it == fonts.end()) return -2;
    return QFontMetrics(it->second).horizontalAdvance(str);
}

QVariant MiniWindow::fontInfo(const QString &fontId, int type) const
{
    const auto it = fonts.find(fontId);
    if (it == fonts.end()) return {};
    const QFont &f = it->second;
    const QFontMetrics fm(f);
    switch (type) {
    case 1: return fm.ascent() + fm.descent();                             // height
    case 2: return fm.ascent();
    case 3: return fm.descent();
    case 4: return qMax(0, fm.ascent() + fm.descent() - f.pixelSize());   // internal leading
    case 5: return fm.leading();                                           // external leading
    case 6: return fm.averageCharWidth();
    case 7: return fm.maxWidth();
    case 8: return f.bold() ? 700 : 400;
    case 9: case 10: case 11: return 0;
    case 12: return 32;
    case 13: return 255;
    case 14: return 63;
    case 15: return 32;
    case 16: return int(f.italic());
    case 17: return int(f.underline());
    case 18: return int(f.strikeOut());
    case 19: return f.styleHint() == QFont::TypeWriter ? 0x31 : 0x22;
    case 20: return 0;
    case 21: return QFontInfo(f).family();
    default: return {};
    }
}

const char *MiniWindow::loadImage(const QString &id, const QString &file)
{
    images.erase(id);
    if (file.isEmpty()) return "eOK";
    QImage img(onDisk(QString(file).replace('\\', '/')));
    if (img.isNull()) return "eFileNotFound";
    images[id] = img.convertToFormat(QImage::Format_ARGB32);
    return "eOK";
}

const char *MiniWindow::drawImage(const QString &id, int l, int t, int r, int b, int mode,
                                  int sl, int st, int sr, int sb)
{
    const auto it = images.find(id);
    if (it == images.end()) return "eImageNotInstalled";
    const QImage &img = it->second;
    const QRect src(sl, st, (sr <= 0 ? img.width() + sr : sr) - sl, (sb <= 0 ? img.height() + sb : sb) - st);
    QPainter p(&image);
    switch (mode) {
    case 1: p.drawImage(QPoint(l, t), img, src); break;
    case 2: p.drawImage(QRect(l, t, fixRight(r) - l, fixBottom(b) - t), img, src); break;
    case 3: {   // the top-left pixel's colour is see-through
        QImage part = img.copy(src).convertToFormat(QImage::Format_ARGB32);
        const QRgb key = part.pixel(0, 0);
        for (int y = 0; y < part.height(); ++y)
            for (int x = 0; x < part.width(); ++x)
                if (part.pixel(x, y) == key) part.setPixel(x, y, 0);
        p.drawImage(QPoint(l, t), part);
        break;
    }
    default: return "eBadParameter";
    }
    return "eOK";
}

const char *MiniWindow::drawImageAlpha(const QString &id, int l, int t, int r, int b, double opacity, int sl, int st)
{
    const auto it = images.find(id);
    if (it == images.end()) return "eImageNotInstalled";
    QPainter p(&image);
    p.setOpacity(qBound(0.0, opacity, 1.0));
    p.drawImage(QPoint(l, t), it->second, QRect(sl, st, fixRight(r) - l, fixBottom(b) - t));
    return "eOK";
}

// WindowBlendImage: the image over the window with one of MUSHclient's blend modes. The ones
// Qt has are exact (normal, darken, multiply, burn, lighten, screen, dodge, add, overlay, soft/hard
// light, difference, exclusion); the rest draw as normal.
const char *MiniWindow::blendImage(const QString &id, int l, int t, int r, int b, int mode, double opacity,
                                   int sl, int st, int sr, int sb)
{
    const auto it = images.find(id);
    if (it == images.end()) return "eImageNotInstalled";
    const QImage &img = it->second;
    static const QMap<int, QPainter::CompositionMode> modes{
        {1, QPainter::CompositionMode_SourceOver}, {5, QPainter::CompositionMode_Darken},
        {6, QPainter::CompositionMode_Multiply}, {7, QPainter::CompositionMode_ColorBurn},
        {11, QPainter::CompositionMode_Lighten}, {12, QPainter::CompositionMode_Screen},
        {13, QPainter::CompositionMode_ColorDodge}, {16, QPainter::CompositionMode_Plus},
        {17, QPainter::CompositionMode_Overlay}, {18, QPainter::CompositionMode_SoftLight},
        {19, QPainter::CompositionMode_HardLight}, {24, QPainter::CompositionMode_Difference},
        {25, QPainter::CompositionMode_Exclusion}};
    if (mode < 1 || mode > 64) return "eUnknownOption";
    const QRect src(sl, st, (sr <= 0 ? img.width() + sr : sr) - sl, (sb <= 0 ? img.height() + sb : sb) - st);
    const QRect dst(l, t, fixRight(r) - l, fixBottom(b) - t);
    QPainter p(&image);
    p.setOpacity(qBound(0.0, opacity, 1.0));
    p.setCompositionMode(modes.value(mode, QPainter::CompositionMode_SourceOver));
    p.drawImage(dst, img, src);
    return "eOK";
}

void MiniWindow::setPixel(int x, int y, long colour)
{
    if (image.rect().contains(x, y)) image.setPixel(x, y, fromBgr(colour).rgb());
}

long MiniWindow::getPixel(int x, int y) const
{
    if (!image.rect().contains(x, y)) return -2;
    return LuaUtil::toBgr(QColor(image.pixel(x, y)));
}

QImage MiniWindow::displayImage() const
{
    if (!(flags & Transparent)) return image;
    QImage out = image.convertToFormat(QImage::Format_ARGB32);
    const QRgb key = fromBgr(background).rgb();
    for (int y = 0; y < out.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x)
            if ((row[x] | 0xff000000) == key) row[x] = 0;
    }
    return out;
}
