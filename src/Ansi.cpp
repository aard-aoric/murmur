#include "Ansi.h"
#include <QStringList>
#include <array>

// MUSHclient default ANSI colours: normal, then bold (the world file's <ansi>, SetNormalColour / SetBoldColour
// and Configure > ANSI Colours change the copy in use)
static const std::array<QRgb, 16> s_default = {
    qRgb(0, 0, 0),     qRgb(128, 0, 0),   qRgb(0, 128, 0),   qRgb(128, 128, 0),
    qRgb(0, 0, 128),   qRgb(128, 0, 128), qRgb(0, 128, 128), qRgb(192, 192, 192),
    qRgb(128, 128, 128), qRgb(255, 0, 0), qRgb(0, 255, 0),   qRgb(255, 255, 0),
    qRgb(0, 0, 255),   qRgb(255, 0, 255), qRgb(0, 255, 255), qRgb(255, 255, 255),
};
static std::array<QRgb, 16> s_base = s_default;

QColor AnsiParser::defaultPaletteColour(int i) { return QColor(s_default[qBound(0, i, 15)]); }

void AnsiParser::setPaletteColour(int i, const QColor &c) { if (i >= 0 && i < 16) s_base[i] = c.rgb(); }

QColor AnsiParser::paletteColour(int i)
{
    if (i < 16) return QColor(s_base[qMax(0, i)]);
    if (i < 232) {
        static const int level[6] = {0, 95, 135, 175, 215, 255};
        i -= 16;
        return QColor(level[i / 36], level[(i / 6) % 6], level[i % 6]);
    }
    const int grey = 8 + (qMin(i, 255) - 232) * 10;
    return QColor(grey, grey, grey);
}

void AnsiParser::reset()
{
    m_escape.clear();
    m_inEscape = false;
    m_fg = 7; m_bg = -1;
    m_fgRgb = m_bgRgb = QColor();
    m_bold = m_underline = m_inverse = false;
}

Style AnsiParser::current() const
{
    Style s;
    if (m_fgRgb.isValid()) s.fg = m_fgRgb;
    else s.fg = paletteColour(m_bold && m_fg < 8 ? m_fg + 8 : m_fg);
    if (m_bgRgb.isValid()) s.bg = m_bgRgb;
    else if (m_bg >= 0) s.bg = paletteColour(m_bg);
    if (m_inverse) {
        const QColor bg = s.bg.isValid() ? s.bg : paletteColour(0);
        s.bg = s.fg;
        s.fg = bg;
    }
    s.underline = m_underline;
    return s;
}

void AnsiParser::feed(const QString &text, const Sink &out)
{
    QString run;
    for (const QChar c : text) {
        if (m_inEscape) {
            m_escape.append(c);
            if (m_escape.size() == 1 && c != '[') {   // not CSI: drop ESC x
                m_inEscape = false;
                m_escape.clear();
            } else if (m_escape.size() > 1 && c.unicode() >= 0x40 && c.unicode() <= 0x7e) {
                if (c == 'm') applySgr(m_escape.mid(1, m_escape.size() - 2));
                m_inEscape = false;
                m_escape.clear();
            }
            continue;
        }
        if (c == QChar(0x1b)) {
            if (!run.isEmpty()) { out(run, current()); run.clear(); }
            m_inEscape = true;
            continue;
        }
        run.append(c);
    }
    if (!run.isEmpty()) out(run, current());
}

void AnsiParser::applySgr(const QString &params)
{
    const QStringList parts = params.isEmpty() ? QStringList{"0"} : params.split(';');
    for (int i = 0; i < parts.size(); ++i) {
        const int code = parts[i].toInt();
        if (code == 0) { m_fg = 7; m_bg = -1; m_fgRgb = m_bgRgb = QColor(); m_bold = m_underline = m_inverse = false; }
        else if (code == 1) m_bold = true;
        else if (code == 22) m_bold = false;
        else if (code == 4) m_underline = true;
        else if (code == 24) m_underline = false;
        else if (code == 7) m_inverse = true;
        else if (code == 27) m_inverse = false;
        else if (code >= 30 && code <= 37) { m_fg = code - 30; m_fgRgb = QColor(); }
        else if (code == 39) { m_fg = 7; m_fgRgb = QColor(); }
        else if (code >= 40 && code <= 47) { m_bg = code - 40; m_bgRgb = QColor(); }
        else if (code == 49) { m_bg = -1; m_bgRgb = QColor(); }
        else if (code >= 90 && code <= 97) { m_fg = code - 90 + 8; m_fgRgb = QColor(); }
        else if (code >= 100 && code <= 107) { m_bg = code - 100 + 8; m_bgRgb = QColor(); }
        else if ((code == 38 || code == 48) && i + 1 < parts.size()) {
            const bool fg = code == 38;
            const int mode = parts[i + 1].toInt();
            if (mode == 5 && i + 2 < parts.size()) {
                const int idx = parts[i + 2].toInt();
                if (fg) { m_fg = idx; m_fgRgb = QColor(); } else { m_bg = idx; m_bgRgb = QColor(); }
                i += 2;
            } else if (mode == 2 && i + 4 < parts.size()) {
                const QColor rgb(parts[i + 2].toInt(), parts[i + 3].toInt(), parts[i + 4].toInt());
                (fg ? m_fgRgb : m_bgRgb) = rgb;
                i += 4;
            }
        }
    }
}
