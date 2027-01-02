// The miniwindow API (Window*) and the other world functions themed windows need
// (GetOption, TextRectangle, SetCursor, AnsiNote, ...). MUSHclient's methods_miniwindows.cpp
// is the reference; drawing itself is in MiniWindow.cpp.
#include "LuaApi.h"
#include "LuaUtil.h"
#include "WinCompat.h"
#include "MiniWindow.h"
#include "Plugin.h"
#include "SoundService.h"
#include "World.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFontDatabase>
#include <QFontDialog>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QVBoxLayout>
#include <QClipboard>
#include <QColorDialog>
#include <QDir>
#include <QScreen>
#include <QAudioDevice>
#include <QMediaDevices>
#include <QProcess>
#include <QSoundEffect>
#include <QTime>
#include <QDesktopServices>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSet>
#include <QUrl>
#include <chrono>
#include <cmath>

using namespace LuaUtil;

namespace {

QString pluginId(lua_State *L) { Plugin *p = self(L); return p->isWorldScript ? QString() : p->id; }

// Most functions start by finding the window; this pushes eNoSuchWindow when there is none.
MiniWindow *findWindow(lua_State *L)
{
    return world(L)->window(toStr(L, 1));
}
int noWindow(lua_State *L) { return pushCode(L, ec("eNoSuchWindow")); }
int result(lua_State *L, const char *code, bool redraw = true)
{
    if (redraw) world(L)->windowsChanged();
    return pushCode(L, ec(code));
}
QString textArg(lua_State *L, int i, bool unicode)   // Unicode false = the bytes as Latin-1, as on Windows
{
    const QByteArray b = toBytes(L, i);
    return unicode ? QString::fromUtf8(b) : QString::fromLatin1(b);
}
bool boolArg(lua_State *L, int i) { return optBool(L, i); }
int pushVariant(lua_State *L, const QVariant &v)
{
    switch (v.typeId()) {
    case QMetaType::UnknownType: lua_pushnil(L); break;
    case QMetaType::Bool: lua_pushboolean(L, v.toBool()); break;
    case QMetaType::QString: pushStr(L, v.toString()); break;
    default: lua_pushnumber(L, v.toDouble());
    }
    return 1;
}
template <typename Map>
int pushKeys(lua_State *L, const Map &map)   // MUSHclient returns nil for an empty list
{
    if (map.empty()) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    int i = 0;
    for (const auto &kv : map) { pushStr(L, kv.first); lua_rawseti(L, -2, ++i); }
    return 1;
}
void warnOnce(lua_State *L, const char *what)
{
    static QSet<QString> told;
    if (told.contains(what)) return;
    told.insert(what);
    world(L)->warn(QString("%1 is not implemented yet in Murmur").arg(what));
}

// ------------------------------------------------------------- create / place

int L_WindowCreate(lua_State *L)
{
    const QString name = toStr(L, 1);
    if (name.isEmpty()) return pushCode(L, ec("eNoNameSpecified"));
    const int w = int(optLong(L, 4)), h = int(optLong(L, 5));
    if (w < 0 || h < 0) return pushCode(L, ec("eBadParameter"));
    auto &slot = world(L)->miniWindows[name];
    if (!slot) slot = std::make_unique<MiniWindow>();
    slot->create(int(optLong(L, 2)), int(optLong(L, 3)), w, h, int(optLong(L, 6)), optLong(L, 7), optLong(L, 8));
    slot->creatingPlugin = pluginId(L);
    return result(L, "eOK");
}

int L_WindowShow(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    w->show = lua_isnoneornil(L, 2) || boolArg(L, 2);
    return result(L, "eOK");
}

int L_WindowPosition(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    w->left = int(optLong(L, 2));
    w->top = int(optLong(L, 3));
    w->position = int(optLong(L, 4));
    w->flags = optLong(L, 5);
    return result(L, "eOK");
}

int L_WindowResize(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    const int width = int(optLong(L, 2)), height = int(optLong(L, 3));
    if (width < 0 || height < 0) return pushCode(L, ec("eBadParameter"));
    w->resize(width, height, optLong(L, 4));
    return result(L, "eOK");
}

int L_WindowSetZOrder(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    w->zOrder = int(optLong(L, 2));
    return result(L, "eOK");
}

int L_WindowDelete(lua_State *L)
{
    World *wd = world(L);
    if (!wd->miniWindows.erase(toStr(L, 1))) return noWindow(L);
    return result(L, "eOK");
}

int L_WindowList(lua_State *L) { return pushKeys(L, world(L)->miniWindows); }

int L_WindowInfo(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) { lua_pushnil(L); return 1; }
    switch (int(optLong(L, 2))) {
    case 1: lua_pushnumber(L, w->left); break;
    case 2: lua_pushnumber(L, w->top); break;
    case 3: lua_pushnumber(L, w->width); break;
    case 4: lua_pushnumber(L, w->height); break;
    case 5: lua_pushboolean(L, w->show); break;
    case 6: lua_pushboolean(L, w->temporarilyHidden); break;
    case 7: lua_pushnumber(L, w->position); break;
    case 8: lua_pushnumber(L, w->flags); break;
    case 9: lua_pushnumber(L, w->background); break;
    case 10: lua_pushnumber(L, w->rect.left()); break;
    case 11: lua_pushnumber(L, w->rect.top()); break;
    case 12: lua_pushnumber(L, w->rect.left() + w->rect.width()); break;
    case 13: lua_pushnumber(L, w->rect.top() + w->rect.height()); break;
    case 14: lua_pushnumber(L, w->lastMouse.x()); break;
    case 15: lua_pushnumber(L, w->lastMouse.y()); break;
    case 16: lua_pushnumber(L, w->mouseUpdates); break;
    case 17: lua_pushnumber(L, w->clientMouse.x()); break;
    case 18: lua_pushnumber(L, w->clientMouse.y()); break;
    case 19: pushStr(L, w->mouseOverHotspot); break;
    case 20: pushStr(L, w->mouseDownHotspot); break;
    case 21: lua_pushnumber(L, w->installed.toSecsSinceEpoch()); break;
    case 22: lua_pushnumber(L, w->zOrder); break;
    case 23: pushStr(L, w->creatingPlugin); break;
    default: lua_pushnil(L);
    }
    return 1;
}

// ------------------------------------------------------------- drawing

int L_WindowRectOp(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->rectOp(int(optLong(L, 2)), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                               int(optLong(L, 6)), optLong(L, 7), optLong(L, 8)));
}

int L_WindowCircleOp(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->circleOp(int(optLong(L, 2)), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                                 int(optLong(L, 6)), optLong(L, 7), optLong(L, 8), int(optLong(L, 9)), optLong(L, 10),
                                 optLong(L, 11), int(optLong(L, 12)), int(optLong(L, 13)), int(optLong(L, 14)),
                                 int(optLong(L, 15))));
}

int L_WindowLine(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->line(int(optLong(L, 2)), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                             optLong(L, 6), optLong(L, 7), int(optLong(L, 8))));
}

int L_WindowArc(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->arc(int(optLong(L, 2)), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                            int(optLong(L, 6)), int(optLong(L, 7)), int(optLong(L, 8)), int(optLong(L, 9)),
                            optLong(L, 10), optLong(L, 11), int(optLong(L, 12))));
}

int L_WindowPolygon(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->polygon(toStr(L, 2), optLong(L, 3), optLong(L, 4), int(optLong(L, 5)), optLong(L, 6),
                                optLong(L, 7), boolArg(L, 8), boolArg(L, 9)));
}

int L_WindowBezier(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->bezier(toStr(L, 2), optLong(L, 3), optLong(L, 4), int(optLong(L, 5))));
}

int L_WindowGradient(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->gradient(int(optLong(L, 2)), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                                 optLong(L, 6), optLong(L, 7), int(optLong(L, 8))));
}

int L_WindowSetPixel(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    w->setPixel(int(optLong(L, 2)), int(optLong(L, 3)), optLong(L, 4));
    return result(L, "eOK");
}

int L_WindowGetPixel(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    lua_pushnumber(L, w ? w->getPixel(int(optLong(L, 2)), int(optLong(L, 3))) : -1);
    return 1;
}

// ------------------------------------------------------------- fonts and text

int L_WindowFont(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->font(toStr(L, 2), optStr(L, 3), luaL_optnumber(L, 4, 0), boolArg(L, 5), boolArg(L, 6),
                             boolArg(L, 7), boolArg(L, 8), int(optLong(L, 10))), false);
}

int L_WindowFontInfo(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) { lua_pushnil(L); return 1; }
    return pushVariant(L, w->fontInfo(toStr(L, 2), int(optLong(L, 3))));
}

int L_WindowFontList(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) { lua_pushnil(L); return 1; }
    return pushKeys(L, w->fonts);
}

int L_WindowText(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) { lua_pushnumber(L, -1); return 1; }
    const long width = w->text(toStr(L, 2), textArg(L, 3, boolArg(L, 9)), int(optLong(L, 4)), int(optLong(L, 5)),
                               int(optLong(L, 6)), int(optLong(L, 7)), optLong(L, 8));
    world(L)->windowsChanged();
    lua_pushnumber(L, width);
    return 1;
}

int L_WindowTextWidth(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    lua_pushnumber(L, w ? w->textWidth(toStr(L, 2), textArg(L, 3, boolArg(L, 4))) : -1);
    return 1;
}

// ------------------------------------------------------------- images

int L_WindowLoadImage(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->loadImage(toStr(L, 2), optStr(L, 3)), false);
}

int L_WindowDrawImage(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->drawImage(toStr(L, 2), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                                  int(optLong(L, 6)), int(optLong(L, 7)), int(optLong(L, 8)), int(optLong(L, 9)),
                                  int(optLong(L, 10)), int(optLong(L, 11))));
}

int L_WindowDrawImageAlpha(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->drawImageAlpha(toStr(L, 2), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                                       int(optLong(L, 6)), luaL_optnumber(L, 7, 1), int(optLong(L, 8)), int(optLong(L, 9))));
}

int L_WindowImageFromWindow(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    MiniWindow *src = world(L)->window(toStr(L, 3));
    if (!w || !src) return noWindow(L);
    w->images[toStr(L, 2)] = src->image.convertToFormat(QImage::Format_ARGB32);
    return pushCode(L, ec("eOK"));
}

int L_WindowImageInfo(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) { lua_pushnil(L); return 1; }
    const auto it = w->images.find(toStr(L, 2));
    if (it == w->images.end()) { lua_pushnil(L); return 1; }
    const QImage &img = it->second;
    switch (int(optLong(L, 3))) {
    case 1: lua_pushnumber(L, 0); break;
    case 2: lua_pushnumber(L, img.width()); break;
    case 3: lua_pushnumber(L, img.height()); break;
    case 4: lua_pushnumber(L, img.bytesPerLine()); break;
    case 5: lua_pushnumber(L, 1); break;
    case 6: lua_pushnumber(L, img.depth()); break;
    default: lua_pushnil(L);
    }
    return 1;
}

int L_WindowImageList(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) { lua_pushnil(L); return 1; }
    return pushKeys(L, w->images);
}

int L_WindowWrite(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return pushCode(L, ec(w->image.save(toStr(L, 2).replace('\\', '/')) ? "eOK" : "eCouldNotOpenFile"));
}

// rarely used image functions: accepted, nothing drawn yet
int notYet(lua_State *L, const char *name) { warnOnce(L, name); return pushCode(L, ec("eOK")); }
int L_WindowFilter(lua_State *L) { return notYet(L, "WindowFilter"); }
int L_WindowBlendImage(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->blendImage(toStr(L, 2), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                                   int(optLong(L, 6)), int(optLong(L, 7)), luaL_optnumber(L, 8, 1), int(optLong(L, 9)),
                                   int(optLong(L, 10)), int(optLong(L, 11)), int(optLong(L, 12))));
}
int L_WindowMergeImageAlpha(lua_State *L) { return notYet(L, "WindowMergeImageAlpha"); }
int L_WindowGetImageAlpha(lua_State *L) { return notYet(L, "WindowGetImageAlpha"); }
int L_WindowTransformImage(lua_State *L) { return notYet(L, "WindowTransformImage"); }
int L_WindowCreateImage(lua_State *L) { return notYet(L, "WindowCreateImage"); }
// WindowImageOp(win, action, l, t, r, b, pen colour, pen style, pen width, brush colour (unused: colour images), image id, ew, eh)
int L_WindowImageOp(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    return result(L, w->imageOp(int(optLong(L, 2)), int(optLong(L, 3)), int(optLong(L, 4)), int(optLong(L, 5)),
                                int(optLong(L, 6)), optLong(L, 7), optLong(L, 8), int(optLong(L, 9)), toStr(L, 11),
                                int(optLong(L, 12)), int(optLong(L, 13))));
}

// ------------------------------------------------------------- hotspots

int L_WindowAddHotspot(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    const QString owner = pluginId(L);
    if (!w->hotspots.empty() && w->callbackPlugin != owner) return pushCode(L, ec("eHotspotPluginChanged"));
    w->callbackPlugin = owner;
    const QString id = toStr(L, 2);
    Hotspot &h = w->hotspots[id];
    h = Hotspot();
    const int l = int(optLong(L, 3)), t = int(optLong(L, 4));
    h.rect = QRect(QPoint(l, t), QPoint(w->fixRight(int(optLong(L, 5))) - 1, w->fixBottom(int(optLong(L, 6))) - 1));
    h.mouseOver = optStr(L, 7);
    h.cancelMouseOver = optStr(L, 8);
    h.mouseDown = optStr(L, 9);
    h.cancelMouseDown = optStr(L, 10);
    h.mouseUp = optStr(L, 11);
    h.tooltip = optStr(L, 12);
    h.cursor = int(optLong(L, 13));
    h.flags = optLong(L, 14);
    if (w->mouseOverHotspot == id) w->mouseOverHotspot.clear();
    if (w->mouseDownHotspot == id) w->mouseDownHotspot.clear();
    return pushCode(L, ec("eOK"));
}

Hotspot *findHotspot(lua_State *L, MiniWindow *w)
{
    const auto it = w->hotspots.find(toStr(L, 2));
    return it == w->hotspots.end() ? nullptr : &it->second;
}

int L_WindowDeleteHotspot(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    const QString id = toStr(L, 2);
    if (!w->hotspots.erase(id)) return pushCode(L, ec("eHotspotNotInstalled"));
    if (w->mouseOverHotspot == id) w->mouseOverHotspot.clear();
    if (w->mouseDownHotspot == id) w->mouseDownHotspot.clear();
    return pushCode(L, ec("eOK"));
}

int L_WindowDeleteAllHotspots(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    w->hotspots.clear();
    w->mouseOverHotspot.clear();
    w->mouseDownHotspot.clear();
    return pushCode(L, ec("eOK"));
}

int L_WindowMoveHotspot(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    Hotspot *h = findHotspot(L, w);
    if (!h) return pushCode(L, ec("eHotspotNotInstalled"));
    const int l = int(optLong(L, 3)), t = int(optLong(L, 4));
    h->rect = QRect(QPoint(l, t), QPoint(w->fixRight(int(optLong(L, 5))) - 1, w->fixBottom(int(optLong(L, 6))) - 1));
    return pushCode(L, ec("eOK"));
}

int L_WindowHotspotTooltip(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    Hotspot *h = findHotspot(L, w);
    if (!h) return pushCode(L, ec("eHotspotNotInstalled"));
    h->tooltip = optStr(L, 3);
    return pushCode(L, ec("eOK"));
}

int L_WindowDragHandler(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    if (w->callbackPlugin != pluginId(L)) return pushCode(L, ec("eHotspotPluginChanged"));
    Hotspot *h = findHotspot(L, w);
    if (!h) return pushCode(L, ec("eHotspotNotInstalled"));
    h->dragMove = optStr(L, 3);
    h->dragRelease = optStr(L, 4);
    return pushCode(L, ec("eOK"));
}

int L_WindowScrollwheelHandler(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    if (w->callbackPlugin != pluginId(L)) return pushCode(L, ec("eHotspotPluginChanged"));
    Hotspot *h = findHotspot(L, w);
    if (!h) return pushCode(L, ec("eHotspotNotInstalled"));
    h->scrollWheel = optStr(L, 3);
    return pushCode(L, ec("eOK"));
}

int L_WindowHotspotList(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) { lua_pushnil(L); return 1; }
    return pushKeys(L, w->hotspots);
}

int L_WindowHotspotInfo(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    Hotspot *h = w ? findHotspot(L, w) : nullptr;
    if (!h) { lua_pushnil(L); return 1; }
    switch (int(optLong(L, 3))) {
    case 1: lua_pushnumber(L, h->rect.left()); break;
    case 2: lua_pushnumber(L, h->rect.top()); break;
    case 3: lua_pushnumber(L, h->rect.left() + h->rect.width()); break;
    case 4: lua_pushnumber(L, h->rect.top() + h->rect.height()); break;
    case 5: pushStr(L, h->mouseOver); break;
    case 6: pushStr(L, h->cancelMouseOver); break;
    case 7: pushStr(L, h->mouseDown); break;
    case 8: pushStr(L, h->cancelMouseDown); break;
    case 9: pushStr(L, h->mouseUp); break;
    case 10: pushStr(L, h->tooltip); break;
    case 11: lua_pushnumber(L, h->cursor); break;
    case 12: lua_pushnumber(L, h->flags); break;
    case 13: pushStr(L, h->dragMove); break;
    case 14: pushStr(L, h->dragRelease); break;
    case 15: lua_pushnumber(L, 0); break;
    default: lua_pushnil(L);
    }
    return 1;
}

int L_WindowMenu(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    World *wd = world(L);
    if (!w || !wd->showMenu) { lua_pushstring(L, ""); return 1; }
    pushStr(L, wd->showMenu(w, int(optLong(L, 2)), int(optLong(L, 3)), toStr(L, 4)));
    return 1;
}

// ------------------------------------------------------------- output window and options

// TextRectangle(left, top, right, bottom, borderOffset, borderColour, borderWidth, outsideColour, outsideStyle)
int L_TextRectangle(lua_State *L)
{
    World *w = world(L);
    World::TextRect &t = w->textRect;
    t.left = int(optLong(L, 1)); t.top = int(optLong(L, 2));
    t.right = int(optLong(L, 3)); t.bottom = int(optLong(L, 4));
    t.borderOffset = int(optLong(L, 5)); t.borderColour = optLong(L, 6); t.borderWidth = int(optLong(L, 7));
    t.outsideColour = optLong(L, 8); t.outsideStyle = int(optLong(L, 9));
    w->textRectChanged();
    return pushCode(L, ec("eOK"));
}

// World options come from the world file's <world> attributes: "y"/"n" read as 1/0.
int L_GetOption(lua_State *L)
{
    const QMap<QString, QString> &o = world(L)->options;
    const QString name = toStr(L, 1).toLower();
    if (!o.contains(name)) {
        static const QMap<QString, double> dflt{{"enable_timers", 1}, {"enable_triggers", 1}, {"enable_aliases", 1},
                                               {"utf_8", 1}, {"show_bold", 0}, {"underline_hyperlinks", 1},
                                               {"output_font_height", 12}, {"max_output_lines", 5000},
                                               {"log_output", 1}, {"log_input", 0}, {"log_notes", 0},
                                               {"write_world_name_to_log", 1}};
        lua_pushnumber(L, dflt.value(name, -1));
        return 1;
    }
    const QString v = o.value(name);
    lua_pushnumber(L, v == "y" ? 1 : v == "n" ? 0 : v.toDouble());
    return 1;
}

int L_SetOption(lua_State *L)
{
    World *w = world(L);
    const QString name = toStr(L, 1).toLower();
    const double value = luaL_checknumber(L, 2);
    const bool lines = name == "max_output_lines";
    if (lines && !World::outputLinesValid(long(value))) return pushCode(L, ec("eOptionOutOfRange"));
    w->options[name] = QString::number(value);
    if (lines) w->applyOutputLines();
    return pushCode(L, ec("eOK"));
}

int L_GetAlphaOption(lua_State *L)
{
    const QMap<QString, QString> &o = world(L)->options;
    const QString name = toStr(L, 1).toLower();
    if (o.contains(name)) pushStr(L, o.value(name));
    else if (name == "script_prefix") lua_pushstring(L, "\\\\\\");
    else lua_pushnil(L);
    return 1;
}

int L_SetAlphaOption(lua_State *L)
{
    world(L)->options[toStr(L, 1).toLower()] = optStr(L, 2);
    return pushCode(L, ec("eOK"));
}

int L_Repaint(lua_State *L) { world(L)->windowsChanged(); return 0; }
// Fiendish's fork: BufferedRepaint = a coalesced repaint (Qt coalesces already);
// SetBufferedRepaintPaused(false) repaints what was held back
int L_SetBufferedRepaintPaused(lua_State *L) { if (!optBool(L, 1)) world(L)->windowsChanged(); return 0; }
int L_SetCursor(lua_State *L) { (void) L; return pushCode(L, ec("eOK")); }   // output text cursor: not shown on macOS
int L_SetTitle(lua_State *L) { emit world(L)->titleRequested(toStr(L, 1)); return 0; }
int L_Help(lua_State *L) { (void) L; return 0; }
int L_OpenBrowser(lua_State *L) { QDesktopServices::openUrl(QUrl(toStr(L, 1))); return pushCode(L, ec("eOK")); }
int L_SetClipboard(lua_State *L) { QGuiApplication::clipboard()->setText(toStr(L, 1)); return 0; }
int L_GetClipboard(lua_State *L) { pushStr(L, QGuiApplication::clipboard()->text()); return 1; }
int L_GetUniqueNumber(lua_State *L) { static long n = 0; lua_pushnumber(L, ++n); return 1; }
int L_MakeRegularExpression(lua_State *L) { pushStr(L, Plugin::wildcardToRegex(toStr(L, 1))); return 1; }

int L_LoadPlugin(lua_State *L)
{
    QString path = toStr(L, 1).replace('\\', '/');
    if (QFileInfo(path).isRelative()) path = world(L)->pluginsDir + path;
    path = onDisk(path);
    if (!QFileInfo::exists(path)) return pushCode(L, ec("ePluginFileNotFound"));
    if (QStringList *refused = world(L)->refusedPlugins) {   // a plugin test runs one plugin alone
        if (!refused->contains(QFileInfo(path).fileName())) *refused << QFileInfo(path).fileName();
        return pushCode(L, ec("ePluginFileNotFound"));
    }
    world(L)->loadPlugin(path);
    return pushCode(L, ec("eOK"));
}

// AnsiNote(text): a note in ANSI colour codes.
int L_AnsiNote(lua_State *L)
{
    World *w = world(L);
    AnsiParser parser;
    parser.feed(concatArgs(L), [w](const QString &t, const Style &s) { w->noteRun(t, s.fg, s.bg); });
    w->noteEnd();
    return 0;
}

// ANSI(1, 32) -> "\27[1;32m"
int L_ANSI(lua_State *L) { pushStr(L, "\x1b[" + concatArgs(L, ";") + "m"); return 1; }
// GetNormalColour(1..8) / GetBoldColour(1..8): the ANSI palette as BGR
int L_GetNormalColour(lua_State *L) { lua_pushnumber(L, toBgr(AnsiParser::paletteColour(qBound(1, int(optLong(L, 1)), 8) - 1))); return 1; }
int L_GetBoldColour(lua_State *L) { lua_pushnumber(L, toBgr(AnsiParser::paletteColour(qBound(1, int(optLong(L, 1)), 8) + 7))); return 1; }

int L_WorldName(lua_State *L) { pushStr(L, world(L)->worldName); return 1; }
int L_GetWorldID(lua_State *L) { pushStr(L, world(L)->worldId); return 1; }   // the Aardwolf package r2382's mapper needs it
int L_Trim(lua_State *L) { pushBytes(L, toBytes(L, 1).trimmed()); return 1; }
// Plugin state and the world's own items (into the world file); the plugin list stays in plugins.ini
int L_Save(lua_State *L) { world(L)->saveAllState(); return pushCode(L, ec("eOK")); }
int L_ReloadPlugin(lua_State *L)
{
    Plugin *p = world(L)->plugin(toStr(L, 1));
    if (!p || p->isWorldScript) return pushCode(L, ec("eNoSuchPlugin"));
    world(L)->reloadPlugin(p->id);
    return pushCode(L, ec("eOK"));
}
int L_SetCommand(lua_State *L) { emit world(L)->commandText(toStr(L, 1)); return pushCode(L, ec("eOK")); }
int L_PickColour(lua_State *L)
{
    const long start = optLong(L, 1, -1);
    const QColor c = QColorDialog::getColor(start >= 0 ? fromBgr(start) : Qt::white);
    lua_pushnumber(L, c.isValid() ? toBgr(c) : -1);
    return 1;
}
int L_GetSystemMetrics(lua_State *L)   // 0 / 1: screen width / height (SM_CXSCREEN, SM_CYSCREEN)
{
    const QSize screen = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->size() : QSize(1920, 1080);
    const int what = int(optLong(L, 1));
    lua_pushnumber(L, what == 0 ? screen.width() : what == 1 ? screen.height() : 0);
    return 1;
}
int L_NoteStyle(lua_State *L) { world(L)->noteStyle = int(optLong(L, 1)) & 0x2F; return 0; }   // kept (GetNoteStyle); bold/underline notes not drawn yet
int L_WindowLoadImageMemory(lua_State *L)
{
    MiniWindow *w = findWindow(L);
    if (!w) return noWindow(L);
    const QImage img = QImage::fromData(toBytes(L, 3));
    if (img.isNull()) return pushCode(L, ec("eUnableToLoadImage"));
    w->images[toStr(L, 2)] = img.convertToFormat(QImage::Format_ARGB32);
    return pushCode(L, ec("eOK"));
}

// --- output lines and logging

int L_GetLinesInBufferCount(lua_State *L)
{
    World *w = world(L);
    lua_pushnumber(L, double(w->lines.size()) + (w->partialLine().isEmpty() ? 0 : 1));
    return 1;
}
int L_GetLineCount(lua_State *L) { lua_pushnumber(L, world(L)->linesReceived); return 1; }

// GetLineInfo(n, type): n counts from 1 (oldest kept); the unfinished line is the last one.
int L_GetLineInfo(lua_State *L)
{
    World *w = world(L);
    const long n = optLong(L, 1);
    const long count = long(w->lines.size());
    World::Line line;
    bool newline = true;
    if (!w->lineAt(n, &line, &newline)) { lua_pushnil(L); return 1; }
    switch (int(optLong(L, 2))) {
    case 1: pushStr(L, line.text); break;
    case 2: lua_pushnumber(L, line.text.toUtf8().size()); break;
    case 3: lua_pushboolean(L, newline); break;
    case 4: lua_pushboolean(L, line.note); break;
    case 5: lua_pushboolean(L, line.input); break;
    case 6: lua_pushboolean(L, bool(w->log)); break;
    case 7: case 8: lua_pushboolean(L, false); break;
    case 9: lua_pushnumber(L, line.time.toSecsSinceEpoch()); break;
    case 10: lua_pushnumber(L, w->linesReceived - count + n); break;
    case 11: lua_pushnumber(L, line.styles.size()); break;
    default: lua_pushnil(L);
    }
    return 1;
}

int L_OpenLog(lua_State *L) { return pushCode(L, ec(world(L)->openLog(optStr(L, 1), optBool(L, 2)))); }
int L_CloseLog(lua_State *L)
{
    World *w = world(L);
    if (!w->log) return pushCode(L, ec("eLogFileNotOpen"));
    w->log.reset();
    return pushCode(L, ec("eOK"));
}
int L_IsLogOpen(lua_State *L) { lua_pushboolean(L, bool(world(L)->log)); return 1; }
int L_WriteLog(lua_State *L)
{
    World *w = world(L);
    if (!w->log) return pushCode(L, ec("eLogFileNotOpen"));
    QByteArray text = toBytes(L, 1);
    if (!text.endsWith('\n')) text += '\n';
    w->log->write(text);
    return pushCode(L, ec("eOK"));
}
int L_FlushLog(lua_State *L) { if (world(L)->log) world(L)->log->flush(); return pushCode(L, ec("eOK")); }

// --- sounds: 10 buffers as in MUSHclient; .wav files, relative names are in the sounds folder

QSoundEffect *soundBuffers[10] = {};
QProcess *soundPlayers[10] = {};   // with [sound] player=paplay or afplay: each buffer's sound is that program, not Qt

} // namespace

// murmur.ini [sound] cue_file: every sound played or stopped, one JSON line each, so another program
// can play it elsewhere (the phone page in a browser). Emptied at the first cue after Murmur starts.
// Not file-private: the main window writes where the input bar is (MainWindow::inputRectCue).
void soundCue(World *w, const QJsonObject &cue)
{
    static QFile *file = nullptr;
    if (w->soundCueFile.isEmpty()) return;
    if (!file) {
        file = new QFile(w->soundCueFile);
        if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    }
    if (!file->isOpen()) return;
    file->write(QJsonDocument(cue).toJson(QJsonDocument::Compact) + '\n');
    file->flush();
}

namespace {
// when a sound cue happened (local time to the millisecond), to match a sound heard against the log
QString cueTime() { return QTime::currentTime().toString("HH:mm:ss.zzz"); }
void dropSoundBuffers() { for (QSoundEffect *&fx : soundBuffers) { delete fx; fx = nullptr; } }

// View > Sound Output's last choice, for Linux PCs where Qt plays and nothing is heard (28 Dec, Arch: every output
// silent, no error, while paplay and Wine played): each sound is a run of paplay (PulseAudio's player, PipeWire
// too), to the system's default output. Its --volume is PulseAudio's scale: 65536 = full, cubic in loudness.
// afplay (macOS's own player, 2 Jan: level-ups that start 4-5 sounds at once stutter with Qt, one audio stream per
// sound) takes -v on a plain scale: 1 = as the file is.
QProcess *runPlayer(World *w, const QString &file, bool loop, double db)
{
    auto *p = new QProcess(w);
    p->setProgram(w->soundPlayer);
    const double gain = std::pow(10.0, db / 20.0);
    if (QFileInfo(w->soundPlayer).fileName() == "afplay") p->setArguments({"-v", QString::number(gain, 'f', 3), file});
    else p->setArguments({"--volume=" + QString::number(qRound(std::cbrt(gain) * 65536)), file});
    p->setProperty("loop", loop);
    QObject::connect(p, &QProcess::finished, p, [p] { if (p->property("loop").toBool()) p->start(); });
    p->start();
    return p;
}
void stopPlayer(int i)   // the buffer stays, stopped (GetSoundStatus 0, as a stopped Qt sound)
{
    if (QProcess *p = soundPlayers[i]; p && p->state() != QProcess::NotRunning) {
        p->setProperty("loop", false);
        p->kill();
        p->waitForFinished(200);
    }
}
bool playerBusy(int i) { return soundPlayers[i] && soundPlayers[i]->state() != QProcess::NotRunning; }
}

// The sound output (View > Sound Output): the device whose id the world keeps, else the system's default
// (none picked, or the picked one is not plugged in now). Linux's default can be a screen's HDMI nobody hears.
QAudioDevice soundOutput(const World *w)
{
    for (const QAudioDevice &d : QMediaDevices::audioOutputs())
        if (d.id() == w->soundOutput) return d;
    return QMediaDevices::defaultAudioOutput();
}

// A new output (player: paplay, or empty for Qt on the output id): every buffer goes, so the next sound starts on it.
void setSoundOutput(World *w, const QByteArray &id, const QString &player)
{
    w->soundOutput = id;
    w->soundPlayer = player;
    dropSoundBuffers();
}

// View > Sound Output's click, where sounds play now; failed(why) when it cannot play
void playTestClick(World *w, QObject *owner, const std::function<void(const QString &)> &failed)
{
    static QObject *click = nullptr;
    delete click;
    if (!w->soundPlayer.isEmpty()) {
        const QString file = QDir::tempPath() + "/murmur-test-click.wav";   // a program cannot read Murmur's built-in files
        if (!QFileInfo::exists(file)) QFile::copy(":/sounds/test-click.wav", file);
        QProcess *p = runPlayer(w, file, false, 0);
        p->setParent(owner);
        QObject::connect(p, &QProcess::errorOccurred, owner, [failed, name = w->soundPlayer](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) failed(name + " is not installed");
        });
        QObject::connect(p, &QProcess::finished, owner, [failed, p, name = w->soundPlayer](int code, QProcess::ExitStatus status) {
            if (status == QProcess::NormalExit && code != 0)
                failed(name + " said: " + QString::fromLocal8Bit(p->readAllStandardError()).trimmed());
        });
        click = p;
        return;
    }
    auto *fx = new QSoundEffect(soundOutput(w), owner);
    QObject::connect(fx, &QSoundEffect::statusChanged, owner, [fx, failed] {
        if (fx->status() == QSoundEffect::Error) failed("");
    });
    fx->setSource(QUrl("qrc:/sounds/test-click.wav"));
    fx->setMuted(qEnvironmentVariableIsSet("MURMUR_MUTE"));   // tests
    fx->play();
    click = fx;
}

namespace {

// A buffer is in use from play() until its sound ends. isPlaying() alone is false while the file
// still loads, so two sounds started together (a campaign kill: Soundpack + other plugins) took
// the same buffer and the second cut off the first.
bool soundBusy(const QSoundEffect *fx) { return fx && (fx->isPlaying() || fx->property("busy").toBool()); }

// PlaySound(buffer 0-10, file, loop, volume -100..0 dB, pan): buffer 0 = the first free one
int L_PlaySound(lua_State *L)
{
    World *w = world(L);
    int buffer = int(optLong(L, 1));
    if (buffer < 0 || buffer > 10) return pushCode(L, ec("eBadParameter"));
    if (buffer == 0) {
        buffer = 1;
        for (int i = 0; i < 10; ++i)
            if (!soundBusy(soundBuffers[i]) && !playerBusy(i)) { buffer = i + 1; break; }
    }
    QString file = optStr(L, 2).replace('\\', '/');
    if (!file.isEmpty()) {
        if (QFileInfo(file).isRelative()) file = w->appDir + "sounds/" + file;
        file = onDisk(file);
        if (!QFileInfo::exists(file)) return pushCode(L, ec("eFileNotFound"));
    }
    const bool loop = optBool(L, 3);
    const double db = qBound(-100.0, luaL_optnumber(L, 4, 0), 0.0);
    if (!w->soundPlayer.isEmpty()) {   // paplay: a file to play (no file = a volume change, which a running paplay cannot take)
        if (!file.isEmpty()) {
            stopPlayer(buffer - 1);
            delete soundPlayers[buffer - 1];
            soundPlayers[buffer - 1] = runPlayer(w, file, loop, db);
        }
    } else {
        // When macOS restarts its sound service (after a sound problem, or sudo killall coreaudiod), Qt's
        // players stay on the old one and every sound is silent. Qt shares one audio engine per output among
        // all players and keeps it while any player lives, so all of them go: the next sound starts a new one.
        watchSoundService(dropSoundBuffers);
        QSoundEffect *&fx = soundBuffers[buffer - 1];
        if (!fx) {
            fx = new QSoundEffect(soundOutput(w), w);
            QSoundEffect *effect = fx;
            QObject::connect(fx, &QSoundEffect::playingChanged, fx, [effect] { if (!effect->isPlaying()) effect->setProperty("busy", false); });
            QObject::connect(fx, &QSoundEffect::statusChanged, fx, [effect] { if (effect->status() == QSoundEffect::Error) effect->setProperty("busy", false); });
        }
        if (!file.isEmpty()) {
            fx->stop();
            fx->setSource(QUrl::fromLocalFile(file));
        }
        fx->setLoopCount(loop ? QSoundEffect::Infinite : 1);
        fx->setVolume(float(std::pow(10.0, db / 20.0)));
        fx->setMuted(qEnvironmentVariableIsSet("MURMUR_MUTE"));   // tests: plays (status, buffers) but silent
        if (!file.isEmpty()) {
            fx->setProperty("busy", true);
            fx->play();
        }
    }
    if (!file.isEmpty()) {
        // the file relative to the client folder when it is inside it
        const QString name = file.startsWith(w->appDir) ? file.mid(w->appDir.size()) : file;
        soundCue(w, {{"play", name}, {"buffer", buffer}, {"loop", loop}, {"time", cueTime()},
                     {"volume", db}, {"pan", qBound(-100.0, luaL_optnumber(L, 5, 0), 100.0)}});
    }
    return pushCode(L, ec("eOK"));
}
int L_Sound(lua_State *L)   // Sound(file): plays it once, at full volume
{
    lua_settop(L, 1);
    lua_pushnumber(L, 0);
    lua_insert(L, 1);
    return L_PlaySound(L);
}
int L_StopSound(lua_State *L)
{
    const int buffer = int(optLong(L, 1));
    for (int i = 0; i < 10; ++i)
        if (buffer == 0 || buffer == i + 1) {
            if (soundBuffers[i]) { soundBuffers[i]->stop(); soundBuffers[i]->setProperty("busy", false); }
            stopPlayer(i);
        }
    soundCue(world(L), {{"stop", buffer}, {"time", cueTime()}});   // 0 = all
    return pushCode(L, ec("eOK"));
}
int L_GetSoundStatus(lua_State *L)   // -1 bad buffer, -2 free, 0 stopped, 1 playing (2 looping)
{
    const int buffer = int(optLong(L, 1));
    if (buffer < 1 || buffer > 10) { lua_pushnumber(L, -1); return 1; }
    if (playerBusy(buffer - 1)) { lua_pushnumber(L, soundPlayers[buffer - 1]->property("loop").toBool() ? 2 : 1); return 1; }
    QSoundEffect *fx = soundBuffers[buffer - 1];
    lua_pushnumber(L, !fx ? (soundPlayers[buffer - 1] ? 0 : -2) : !soundBusy(fx) ? 0 : fx->loopCount() == QSoundEffect::Infinite ? 2 : 1);
    return 1;
}

// --- another plugin's triggers / aliases

Plugin *otherPlugin(lua_State *L) { Plugin *p = world(L)->plugin(toStr(L, 1)); return p && !p->isWorldScript ? p : nullptr; }
template <typename T>
int pushNames(lua_State *L, const QVector<T> &list)
{
    if (list.isEmpty()) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    for (int i = 0; i < list.size(); ++i) { pushStr(L, list[i].name); lua_rawseti(L, -2, i + 1); }
    return 1;
}
int L_GetPluginTriggerList(lua_State *L) { Plugin *p = otherPlugin(L); if (!p) { lua_pushnil(L); return 1; } return pushNames(L, p->triggers); }
int L_GetPluginAliasList(lua_State *L) { Plugin *p = otherPlugin(L); if (!p) { lua_pushnil(L); return 1; } return pushNames(L, p->aliases); }
int L_GetPluginTimerList(lua_State *L) { Plugin *p = otherPlugin(L); if (!p) { lua_pushnil(L); return 1; } return pushNames(L, p->timers); }

// GetAliasInfo(name, type) and GetPluginAliasInfo(plugin, name, type): MUSHclient's selectors;
// nil for what Murmur does not keep (counts, times, the last match)
int aliasInfo(lua_State *L, Plugin *p, const QString &name, int type)
{
    const int i = p ? p->findAlias(name) : -1;
    if (i < 0) { lua_pushnil(L); return 1; }
    const Matcher &m = p->aliases[i];
    switch (type) {
    case 1: pushStr(L, m.match); break;
    case 2: pushStr(L, m.send); break;
    case 3: pushStr(L, m.script); break;
    case 4: lua_pushboolean(L, false); break;
    case 5: lua_pushboolean(L, m.omitFromOutput); break;
    case 6: lua_pushboolean(L, m.enabled); break;
    case 7: lua_pushboolean(L, m.regexp); break;
    case 8: lua_pushboolean(L, m.ignoreCase); break;
    case 9: lua_pushboolean(L, m.expandVariables); break;
    case 12: lua_pushboolean(L, m.menu); break;
    case 14: lua_pushboolean(L, m.temporary); break;
    case 16: pushStr(L, m.group); break;
    case 17: pushStr(L, m.variable); break;
    case 18: lua_pushnumber(L, m.sendTo); break;
    case 19: lua_pushboolean(L, m.keepEvaluating); break;
    case 20: lua_pushnumber(L, m.sequence); break;
    case 29: lua_pushboolean(L, m.oneShot); break;
    default: lua_pushnil(L);
    }
    return 1;
}
int L_GetAliasInfo(lua_State *L) { return aliasInfo(L, self(L), toStr(L, 1), int(optLong(L, 2))); }
int L_GetPluginAliasInfo(lua_State *L) { return aliasInfo(L, otherPlugin(L), toStr(L, 2), int(optLong(L, 3))); }

int L_utils_timer(lua_State *L)
{
    using namespace std::chrono;
    lua_pushnumber(L, duration<double>(steady_clock::now().time_since_epoch()).count());
    return 1;
}

// utils.utf8valid(s): the number of characters, or nil and the first bad byte's position.
int L_utils_utf8valid(lua_State *L)
{
    const QByteArray b = toBytes(L, 1);
    QStringDecoder dec(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString s = dec.decode(b);
    if (dec.hasError()) {
        int bad = 0;   // find the first byte that does not decode
        while (bad < b.size()) {
            QStringDecoder d(QStringDecoder::Utf8);
            (void) d.decode(b.left(bad + 1));
            if (d.hasError()) break;
            ++bad;
        }
        lua_pushnil(L);
        lua_pushnumber(L, bad + 1);
        return 2;
    }
    lua_pushnumber(L, s.toUcs4().size());
    return 1;
}

// utils.base64encode(text, linebreaks) and world.Base64Encode(text, multiline): \r\n after every 76 characters
int L_utils_base64encode(lua_State *L)
{
    const QByteArray encoded = toBytes(L, 1).toBase64();
    QByteArray out;
    for (qsizetype i = 0; i < encoded.size(); i += 76)
        out += encoded.mid(i, 76) + (optBool(L, 2) && i + 76 < encoded.size() ? "\r\n" : "");
    pushBytes(L, out);
    return 1;
}
int L_utils_base64decode(lua_State *L) { pushBytes(L, QByteArray::fromBase64(toBytes(L, 1))); return 1; }

const luaL_Reg kWindowLib[] = {
    {"Base64Encode", L_utils_base64encode}, {"Base64Decode", L_utils_base64decode},
    {"WindowCreate", L_WindowCreate}, {"WindowShow", L_WindowShow}, {"WindowPosition", L_WindowPosition},
    {"WindowResize", L_WindowResize}, {"WindowSetZOrder", L_WindowSetZOrder}, {"WindowDelete", L_WindowDelete},
    {"WindowList", L_WindowList}, {"WindowInfo", L_WindowInfo},
    {"WindowRectOp", L_WindowRectOp}, {"WindowCircleOp", L_WindowCircleOp}, {"WindowLine", L_WindowLine},
    {"WindowArc", L_WindowArc}, {"WindowPolygon", L_WindowPolygon}, {"WindowBezier", L_WindowBezier},
    {"WindowGradient", L_WindowGradient}, {"WindowSetPixel", L_WindowSetPixel}, {"WindowGetPixel", L_WindowGetPixel},
    {"WindowFont", L_WindowFont}, {"WindowFontInfo", L_WindowFontInfo}, {"WindowFontList", L_WindowFontList},
    {"WindowText", L_WindowText}, {"WindowTextWidth", L_WindowTextWidth},
    {"WindowLoadImage", L_WindowLoadImage}, {"WindowDrawImage", L_WindowDrawImage},
    {"WindowDrawImageAlpha", L_WindowDrawImageAlpha}, {"WindowImageFromWindow", L_WindowImageFromWindow},
    {"WindowImageInfo", L_WindowImageInfo}, {"WindowImageList", L_WindowImageList}, {"WindowWrite", L_WindowWrite},
    {"WindowFilter", L_WindowFilter}, {"WindowBlendImage", L_WindowBlendImage},
    {"WindowMergeImageAlpha", L_WindowMergeImageAlpha}, {"WindowGetImageAlpha", L_WindowGetImageAlpha},
    {"WindowTransformImage", L_WindowTransformImage}, {"WindowCreateImage", L_WindowCreateImage},
    {"WindowImageOp", L_WindowImageOp},
    {"WindowAddHotspot", L_WindowAddHotspot}, {"WindowDeleteHotspot", L_WindowDeleteHotspot},
    {"WindowDeleteAllHotspots", L_WindowDeleteAllHotspots}, {"WindowMoveHotspot", L_WindowMoveHotspot},
    {"WindowHotspotTooltip", L_WindowHotspotTooltip}, {"WindowDragHandler", L_WindowDragHandler},
    {"WindowScrollwheelHandler", L_WindowScrollwheelHandler}, {"WindowHotspotList", L_WindowHotspotList},
    {"WindowHotspotInfo", L_WindowHotspotInfo}, {"WindowMenu", L_WindowMenu},
    {"TextRectangle", L_TextRectangle}, {"GetOption", L_GetOption}, {"SetOption", L_SetOption},
    {"GetAlphaOption", L_GetAlphaOption}, {"SetAlphaOption", L_SetAlphaOption},
    {"Repaint", L_Repaint}, {"Redraw", L_Repaint}, {"BufferedRepaint", L_Repaint},
    {"SetBufferedRepaintPaused", L_SetBufferedRepaintPaused}, {"SetCursor", L_SetCursor}, {"SetTitle", L_SetTitle},
    {"Help", L_Help}, {"OpenBrowser", L_OpenBrowser}, {"SetClipboard", L_SetClipboard},
    {"GetClipboard", L_GetClipboard}, {"GetUniqueNumber", L_GetUniqueNumber},
    {"MakeRegularExpression", L_MakeRegularExpression}, {"LoadPlugin", L_LoadPlugin}, {"AnsiNote", L_AnsiNote},
    {"ANSI", L_ANSI}, {"GetNormalColour", L_GetNormalColour}, {"GetBoldColour", L_GetBoldColour},
    {"WorldName", L_WorldName}, {"GetWorldID", L_GetWorldID}, {"Trim", L_Trim}, {"Save", L_Save}, {"ReloadPlugin", L_ReloadPlugin},
    {"SetCommand", L_SetCommand}, {"PickColour", L_PickColour}, {"GetSystemMetrics", L_GetSystemMetrics},
    {"NoteStyle", L_NoteStyle}, {"WindowLoadImageMemory", L_WindowLoadImageMemory},
    {"GetLinesInBufferCount", L_GetLinesInBufferCount}, {"GetLineCount", L_GetLineCount}, {"GetLineInfo", L_GetLineInfo},
    {"OpenLog", L_OpenLog}, {"CloseLog", L_CloseLog}, {"IsLogOpen", L_IsLogOpen}, {"WriteLog", L_WriteLog},
    {"FlushLog", L_FlushLog},
    {"PlaySound", L_PlaySound}, {"Sound", L_Sound}, {"StopSound", L_StopSound}, {"GetSoundStatus", L_GetSoundStatus},
    {"GetPluginTriggerList", L_GetPluginTriggerList}, {"GetPluginAliasList", L_GetPluginAliasList},
    {"GetPluginTimerList", L_GetPluginTimerList}, {"GetPluginAliasInfo", L_GetPluginAliasInfo},
    {"GetAliasInfo", L_GetAliasInfo},
    {nullptr, nullptr}};

// ------------------------------------------------------------- utils dialogs and helpers
// (MUSHclient's lua_utils.cpp / lua_compress.c: same arguments and results)

// utils.msgbox(text, title, type, icon, default): "ok", "yes", "no", "cancel", "retry", "ignore", "abort"
int L_utils_msgbox(lua_State *L)
{
    const QString type = optStr(L, 3).isEmpty() ? "ok" : optStr(L, 3);
    QMessageBox::StandardButtons buttons = QMessageBox::Ok;
    if (type == "abortretryignore") buttons = QMessageBox::Abort | QMessageBox::Retry | QMessageBox::Ignore;
    else if (type == "okcancel") buttons = QMessageBox::Ok | QMessageBox::Cancel;
    else if (type == "retrycancel") buttons = QMessageBox::Retry | QMessageBox::Cancel;
    else if (type == "yesno") buttons = QMessageBox::Yes | QMessageBox::No;
    else if (type == "yesnocancel") buttons = QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel;
    QMessageBox box;
    box.setWindowTitle(optStr(L, 2).isEmpty() ? "MUSHclient" : optStr(L, 2));
    box.setText(toStr(L, 1));
    box.setStandardButtons(buttons);
    const QString icon = optStr(L, 4);
    box.setIcon(icon == "?" ? QMessageBox::Question : icon == "i" ? QMessageBox::Information
              : icon == "." ? QMessageBox::Critical : QMessageBox::Warning);
    switch (box.exec()) {
    case QMessageBox::Yes: lua_pushstring(L, "yes"); break;
    case QMessageBox::No: lua_pushstring(L, "no"); break;
    case QMessageBox::Cancel: lua_pushstring(L, "cancel"); break;
    case QMessageBox::Retry: lua_pushstring(L, "retry"); break;
    case QMessageBox::Ignore: lua_pushstring(L, "ignore"); break;
    case QMessageBox::Abort: lua_pushstring(L, "abort"); break;
    default: lua_pushstring(L, "ok");
    }
    return 1;
}

// utils.inputbox(msg, title, default) / utils.editbox (several lines): the text, or nil if cancelled
int textDialog(lua_State *L, bool multiline)
{
    bool ok = false;
    const QString title = optStr(L, 2), msg = toStr(L, 1), dflt = optStr(L, 3);
    const QString text = multiline ? QInputDialog::getMultiLineText(nullptr, title, msg, dflt, &ok)
                                   : QInputDialog::getText(nullptr, title, msg, QLineEdit::Normal, dflt, &ok);
    if (ok) pushStr(L, text); else lua_pushnil(L);
    return 1;
}
int L_utils_inputbox(lua_State *L) { return textDialog(L, false); }
int L_utils_editbox(lua_State *L) { return textDialog(L, true); }

// Lua table {key = text} -> (keys, texts), in text order as MUSHclient sorts them
QList<QPair<QString, QString>> choiceTable(lua_State *L, int index)
{
    QList<QPair<QString, QString>> items;
    luaL_checktype(L, index, LUA_TTABLE);
    for (lua_pushnil(L); lua_next(L, index); lua_pop(L, 1)) {
        lua_pushvalue(L, -2);
        const QString key = QString::fromUtf8(lua_tostring(L, -1));
        lua_pop(L, 1);
        items << qMakePair(key, QString::fromUtf8(lua_tostring(L, -1)));
    }
    std::sort(items.begin(), items.end(), [](const auto &a, const auto &b) { return a.second < b.second; });
    return items;
}
void pushKey(lua_State *L, int tableIndex, const QString &key)   // the key as it was (number or string)
{
    for (lua_pushnil(L); lua_next(L, tableIndex); lua_pop(L, 1)) {
        lua_pushvalue(L, -2);
        const bool same = QString::fromUtf8(lua_tostring(L, -1)) == key;
        lua_pop(L, 1);
        if (same) { lua_pop(L, 1); return; }   // leaves the key on the stack
    }
    lua_pushnil(L);
}

// utils.listbox / utils.choose(msg, title, {key = text}, default key): the chosen key, or nil;
// utils.multilistbox(msg, title, {key = text}, {key = true}): {key = true, ...} or nil
int listDialog(lua_State *L, bool multi)
{
    const auto items = choiceTable(L, 3);
    QDialog dlg;
    dlg.setWindowTitle(optStr(L, 2));
    auto *layout = new QVBoxLayout(&dlg);
    layout->addWidget(new QLabel(toStr(L, 1)));
    auto *list = new QListWidget;
    list->setSelectionMode(multi ? QAbstractItemView::MultiSelection : QAbstractItemView::SingleSelection);
    for (const auto &[key, text] : items) {
        auto *it = new QListWidgetItem(text, list);
        it->setData(Qt::UserRole, key);
        bool selected = false;
        if (multi && lua_istable(L, 4)) {
            pushKey(L, 4, key);
            lua_gettable(L, 4);
            selected = lua_toboolean(L, -1);
            lua_pop(L, 1);
        } else if (!multi && !lua_isnoneornil(L, 4)) {
            selected = QString::fromUtf8(lua_tostring(L, 4)) == key;
        }
        it->setSelected(selected);
        if (selected) list->setCurrentItem(it);
    }
    layout->addWidget(list);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(list, &QListWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    layout->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted || list->selectedItems().isEmpty()) { lua_pushnil(L); return 1; }
    if (!multi) { pushKey(L, 3, list->selectedItems().first()->data(Qt::UserRole).toString()); return 1; }
    lua_newtable(L);
    const int result = lua_gettop(L);
    for (QListWidgetItem *it : list->selectedItems()) {
        pushKey(L, 3, it->data(Qt::UserRole).toString());
        lua_pushboolean(L, 1);
        lua_settable(L, result);
    }
    return 1;
}
int L_utils_listbox(lua_State *L) { return listDialog(L, false); }
int L_utils_choose(lua_State *L) { return listDialog(L, false); }
int L_utils_multilistbox(lua_State *L) { return listDialog(L, true); }

// utils.fontpicker(name, size, colour): {name, style, size, colour, bold, italic, underline, strikeout}
int L_utils_fontpicker(lua_State *L)
{
    bool ok = false;
    const long colour = optLong(L, 3, 0);   // read before the result table is pushed (it lands at index 3)
    QFont start(optStr(L, 1));
    if (lua_isnumber(L, 2)) start.setPointSizeF(lua_tonumber(L, 2));
    const QFont f = QFontDialog::getFont(&ok, start);
    if (!ok) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    pushStr(L, f.family()); lua_setfield(L, -2, "name");
    pushStr(L, f.styleName()); lua_setfield(L, -2, "style");
    lua_pushnumber(L, f.pointSize()); lua_setfield(L, -2, "size");
    lua_pushnumber(L, colour); lua_setfield(L, -2, "colour");
    lua_pushboolean(L, f.bold()); lua_setfield(L, -2, "bold");
    lua_pushboolean(L, f.italic()); lua_setfield(L, -2, "italic");
    lua_pushboolean(L, f.underline()); lua_setfield(L, -2, "underline");
    lua_pushboolean(L, f.strikeOut()); lua_setfield(L, -2, "strikeout");
    lua_pushnumber(L, 0); lua_setfield(L, -2, "charset");
    return 1;
}

int L_utils_getfontfamilies(lua_State *L)   // {family = true, ...}
{
    lua_newtable(L);
    for (const QString &family : QFontDatabase::families()) { lua_pushboolean(L, 1); lua_setfield(L, -2, family.toUtf8().constData()); }
    return 1;
}

int L_utils_filepicker(lua_State *L)   // utils.filepicker(title, name, extension, filter, save)
{
    const QString file = optBool(L, 5) ? QFileDialog::getSaveFileName(nullptr, optStr(L, 1), optStr(L, 2))
                                             : QFileDialog::getOpenFileName(nullptr, optStr(L, 1), optStr(L, 2));
    if (file.isEmpty()) lua_pushnil(L); else pushStr(L, file);
    return 1;
}
int L_utils_directorypicker(lua_State *L)
{
    const QString dir = QFileDialog::getExistingDirectory(nullptr, optStr(L, 1), optStr(L, 2));
    if (dir.isEmpty()) lua_pushnil(L); else pushStr(L, dir + "/");
    return 1;
}

int L_utils_shellexecute(lua_State *L)   // opens a file or web address with its usual application
{
    const QString what = toStr(L, 1);
    if (what.toLower() == "cmd" || what.toLower() == "cmd.exe") {   // Windows shell commands (DINV)
        QString params = optStr(L, 2).trimmed(), error;
        if (params.startsWith("/C", Qt::CaseInsensitive)) params = params.mid(2).trimmed();
        QString dir = optStr(L, 3);
        const QString saved = QDir::currentPath();
        if (!dir.isEmpty()) QDir::setCurrent(macPath(dir));   // relative paths, as cmd would see them
        const bool ok = runCmd(params, &error);
        QDir::setCurrent(saved);
        if (!ok) world(L)->warn(error);
        lua_pushboolean(L, ok);
        if (ok) return 1;
        pushStr(L, error);
        return 2;
    }
    const bool ok = QDesktopServices::openUrl(what.contains("://") ? QUrl(what) : QUrl::fromLocalFile(QString(what).replace('\\', '/')));
    lua_pushboolean(L, ok);
    return 1;
}

int hashOf(lua_State *L, QCryptographicHash::Algorithm a, bool hex)
{
    const QByteArray h = QCryptographicHash::hash(toBytes(L, 1), a);
    pushBytes(L, hex ? h.toHex() : h);
    return 1;
}
int L_utils_md5(lua_State *L) { return hashOf(L, QCryptographicHash::Md5, false); }       // 16 bytes
int L_utils_sha256(lua_State *L) { return hashOf(L, QCryptographicHash::Sha256, false); } // 32 bytes
// utils.hash: MUSHclient's "SHS" (scripting/shs.c, 1992) is SHA-0 (SHA-1 without the 1-bit
// rotate in the message schedule), 40 lowercase hex. DINV checks its saved files with it.
QByteArray sha0Hex(const QByteArray &data)
{
    quint32 h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    QByteArray m = data;
    const quint64 bits = quint64(data.size()) * 8;
    m.append(char(0x80));
    while (m.size() % 64 != 56) m.append(char(0));
    for (int i = 7; i >= 0; --i) m.append(char((bits >> (i * 8)) & 0xFF));
    auto rol = [](quint32 x, int n) { return (x << n) | (x >> (32 - n)); };
    for (int block = 0; block < m.size(); block += 64) {
        quint32 w[80];
        for (int i = 0; i < 16; ++i) {
            const auto *b = reinterpret_cast<const uchar *>(m.constData() + block + i * 4);
            w[i] = quint32(b[0]) << 24 | quint32(b[1]) << 16 | quint32(b[2]) << 8 | b[3];
        }
        for (int i = 16; i < 80; ++i) w[i] = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16];   // no rotate: SHA-0
        quint32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            quint32 f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            const quint32 t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    QByteArray out;
    for (quint32 v : h) out += QByteArray::number(v, 16).rightJustified(8, '0');
    return out;
}
int L_utils_hash(lua_State *L) { pushBytes(L, sha0Hex(toBytes(L, 1))); return 1; }
int L_utils_tohex(lua_State *L) { pushBytes(L, toBytes(L, 1).toHex().toUpper()); return 1; }
int L_utils_fromhex(lua_State *L) { pushBytes(L, QByteArray::fromHex(toBytes(L, 1))); return 1; }

const luaL_Reg kWindowUtils[] = {
    {"timer", L_utils_timer}, {"utf8valid", L_utils_utf8valid},
    {"msgbox", L_utils_msgbox}, {"umsgbox", L_utils_msgbox}, {"inputbox", L_utils_inputbox},
    {"editbox", L_utils_editbox}, {"listbox", L_utils_listbox}, {"choose", L_utils_choose},
    {"multilistbox", L_utils_multilistbox}, {"fontpicker", L_utils_fontpicker},
    {"getfontfamilies", L_utils_getfontfamilies}, {"filepicker", L_utils_filepicker},
    {"directorypicker", L_utils_directorypicker}, {"shellexecute", L_utils_shellexecute},
    {"md5", L_utils_md5}, {"sha256", L_utils_sha256}, {"hash", L_utils_hash},
    {"tohex", L_utils_tohex}, {"fromhex", L_utils_fromhex},
    {"base64encode", L_utils_base64encode}, {"base64decode", L_utils_base64decode},
    {nullptr, nullptr}};

} // namespace

// Adds these to the world and utils tables LuaApi::install made.
void LuaApi::installWindows(lua_State *L)
{
    luaL_register(L, "world", kWindowLib);
    luaL_register(L, "utils", kWindowUtils);
    lua_pop(L, 2);
}
