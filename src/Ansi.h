// ANSI SGR colour parser (16 colours, xterm 256, 24-bit), MUSHclient default palette.
#pragma once
#include <QColor>
#include <QString>
#include <functional>

struct Style {
    QColor fg;
    QColor bg;          // invalid = window background
    bool underline = false;
    QString link;       // Hyperlink: command to run (or URL) when clicked
    QString hint;       // its tooltip
    bool url = false;   // link is a web address
};

class AnsiParser {
public:
    using Sink = std::function<void(const QString &text, const Style &style)>;
    void feed(const QString &text, const Sink &out);
    void reset();
    Style current() const;

    static QColor paletteColour(int index);  // 0-255
    static void setPaletteColour(int index, const QColor &c);   // 0-15 (normal 0-7, bold 8-15); new text only
    static QColor defaultPaletteColour(int index);             // 0-15: MUSHclient's own
    static QColor defaultForeground() { return paletteColour(7); }

private:
    void applySgr(const QString &params);

    QString m_escape;       // partial escape sequence carried over between chunks
    bool m_inEscape = false;
    int m_fg = 7, m_bg = -1;            // palette index, -1 = default background
    QColor m_fgRgb, m_bgRgb;            // set for 24-bit colours
    bool m_bold = false, m_underline = false, m_inverse = false;
};
