// "llthreads2" for the Aardwolf package's async.lua (background HTTP requests).
// On Windows, async.lua runs LuaSocket/LuaSec in a thread; here the request is made with Qt's
// network classes on the main thread (non-blocking) and the "thread" only reports when it is
// done. async.lua itself is unchanged: llthreads2.new(code, args) -> t:start(), t:alive(),
// t:join() -> true, page, status, headers, full_status (what LuaSocket's http.request returns).
#include "LuaApi.h"
#include "LuaUtil.h"

#include <QCoreApplication>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

using namespace LuaUtil;

namespace {

const char *kThreadHandle = "murmur.httpthread";

QNetworkAccessManager *network()
{
    static QNetworkAccessManager *manager = new QNetworkAccessManager(QCoreApplication::instance());
    return manager;
}

struct HttpRequest {
    // what to do
    QString url, method = "GET", sinkFile;
    QByteArray source;
    QList<QPair<QByteArray, QByteArray>> headers;
    bool tableForm = false;   // http.request{...} (returns 1 + a sink) vs http.request(url, body)
    int timeoutSeconds = 30;
    // what happened
    QNetworkReply *reply = nullptr;
    QMetaObject::Connection finished;
    bool started = false, done = false;
    QByteArray body;
    int status = 0;
    QString error, statusLine;
    QList<QPair<QByteArray, QByteArray>> replyHeaders;
};

HttpRequest *&checkThread(lua_State *L) { return *static_cast<HttpRequest **>(luaL_checkudata(L, 1, kThreadHandle)); }

QByteArray fieldString(lua_State *L, int table, const char *name)
{
    lua_getfield(L, table, name);
    QByteArray v = lua_isstring(L, -1) ? QByteArray(lua_tostring(L, -1)) : QByteArray();
    lua_pop(L, 1);
    return v;
}

// llthreads2.new(code, {url=, protocol=, body=, timeout=}): code is not run (see above)
int thread_new(lua_State *L)
{
    luaL_checktype(L, 2, LUA_TTABLE);
    auto *r = new HttpRequest;
    r->url = QString::fromUtf8(fieldString(L, 2, "url"));
    lua_getfield(L, 2, "timeout");
    if (lua_isnumber(L, -1)) r->timeoutSeconds = qMax(1, int(lua_tonumber(L, -1)));
    lua_pop(L, 1);
    lua_getfield(L, 2, "body");
    const int body = lua_gettop(L);
    if (lua_isstring(L, body)) {   // http.request(url, "a=b") is a form POST
        r->method = "POST";
        r->source = lua_tostring(L, body);
        r->headers << qMakePair(QByteArray("content-type"), QByteArray("application/x-www-form-urlencoded"));
    } else if (lua_istable(L, body)) {
        r->tableForm = true;
        const QByteArray method = fieldString(L, body, "method");
        if (!method.isEmpty()) r->method = QString::fromUtf8(method).toUpper();
        r->sinkFile = QString::fromUtf8(fieldString(L, body, "sink")).replace('\\', '/');
        r->source = fieldString(L, body, "source");
        if (!r->source.isEmpty()) r->method = "POST";
        lua_getfield(L, body, "headers");
        if (lua_istable(L, -1))
            for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1))
                if (lua_isstring(L, -2) && lua_isstring(L, -1))
                    r->headers << qMakePair(QByteArray(lua_tostring(L, -2)), QByteArray(lua_tostring(L, -1)));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    *static_cast<HttpRequest **>(lua_newuserdata(L, sizeof(HttpRequest *))) = r;
    luaL_getmetatable(L, kThreadHandle);
    lua_setmetatable(L, -2);
    return 1;
}

int thread_start(lua_State *L)
{
    HttpRequest *r = checkThread(L);
    if (!r || r->started) return 0;
    r->started = true;
    QNetworkRequest req{QUrl(r->url)};
    req.setTransferTimeout(r->timeoutSeconds * 1000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "MUSHclient-Aard");
    for (const auto &[name, value] : r->headers) req.setRawHeader(name, value);
    r->reply = network()->sendCustomRequest(req, r->method.toUtf8(), r->source);
    r->finished = QObject::connect(r->reply, &QNetworkReply::finished, [r] {
        QNetworkReply *reply = r->reply;
        r->status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        r->statusLine = QString("HTTP/1.1 %1 %2").arg(r->status).arg(reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString());
        r->body = reply->readAll();
        r->replyHeaders = reply->rawHeaderPairs();
        if (reply->error() == QNetworkReply::OperationCanceledError || reply->error() == QNetworkReply::TimeoutError) r->error = "timeout";
        else if (r->status == 0 && reply->error() != QNetworkReply::NoError) r->error = reply->errorString();
        r->done = true;
        reply->deleteLater();
        r->reply = nullptr;
    });
    return 0;
}

int thread_alive(lua_State *L)
{
    HttpRequest *r = checkThread(L);
    lua_pushboolean(L, r && r->started && !r->done);
    return 1;
}

// join: true, page, status, headers, full_status - or true, nil, "error" on failure
int thread_join(lua_State *L)
{
    HttpRequest *r = checkThread(L);
    if (!r || !r->done) { lua_pushboolean(L, false); lua_pushstring(L, "not finished"); return 2; }
    lua_pushboolean(L, true);
    if (!r->error.isEmpty()) {   // LuaSocket: nil, "timeout" / "connection refused" / ...
        lua_pushnil(L);
        pushStr(L, r->error);
        return 3;
    }
    if (!r->sinkFile.isEmpty()) {   // body to a file, page is 1
        QFile f(r->sinkFile);
        if (f.open(QIODevice::WriteOnly)) f.write(r->body);
        lua_pushnumber(L, 1);
    } else if (r->tableForm && r->body.isEmpty()) {
        lua_pushnumber(L, 1);
    } else {
        pushBytes(L, r->body);
    }
    lua_pushnumber(L, r->status);
    lua_newtable(L);
    for (const auto &[name, value] : r->replyHeaders) {
        pushBytes(L, name.toLower());
        pushBytes(L, value);
        lua_settable(L, -3);
    }
    pushStr(L, r->statusLine);
    return 5;
}

int thread_gc(lua_State *L)
{
    HttpRequest *&r = checkThread(L);
    if (!r) return 0;
    QObject::disconnect(r->finished);
    if (r->reply) { r->reply->abort(); r->reply->deleteLater(); }
    delete r;
    r = nullptr;
    return 0;
}

const luaL_Reg kThreadMeta[] = {{"start", thread_start}, {"alive", thread_alive}, {"join", thread_join},
                                {"__gc", thread_gc}, {nullptr, nullptr}};

int open_llthreads2(lua_State *L)
{
    luaL_newmetatable(L, kThreadHandle);
    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");
    luaL_register(L, nullptr, kThreadMeta);
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushcfunction(L, thread_new);
    lua_setfield(L, -2, "new");
    return 1;
}

// async.lua requires "ssl.https" only to check that it loads; HTTPS goes through Qt above.
int ssl_https_request(lua_State *L) { lua_pushnil(L); lua_pushstring(L, "ssl.https: use async (Murmur)"); return 2; }
int open_ssl_https(lua_State *L)
{
    lua_newtable(L);
    lua_pushcfunction(L, ssl_https_request);
    lua_setfield(L, -2, "request");
    return 1;
}

} // namespace

void LuaApi::installAsync(lua_State *L)
{
    lua_getglobal(L, "package");
    lua_getfield(L, -1, "preload");
    lua_pushcfunction(L, open_llthreads2);
    lua_setfield(L, -2, "llthreads2");
    lua_pushcfunction(L, open_ssl_https);
    lua_setfield(L, -2, "ssl.https");
    lua_pop(L, 2);
}
