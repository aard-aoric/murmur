#include "PluginCheck.h"
#include "LuaApi.h"
#include "Plugin.h"
#include "World.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

namespace {

// The Lua in a plugin file: its <script> and <send> blocks, without comments and strings, so
// words in the description, a comment or a message are not taken for calls.
QString luaCode(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    const QString text = QString::fromLatin1(f.readAll());
    static const QRegularExpression block(R"(<(script|send)>(.*?)</\1>)", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression longOne(R"(--\[(=*)\[.*?\]\1\]|\[(=*)\[.*?\]\2\])", QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression shortOne(R"("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|--[^\n]*)");
    QString code;
    for (auto it = block.globalMatch(text); it.hasNext();) code += it.next().captured(2) + "\n";
    return code.replace(longOne, " ").replace(shortOne, " ");
}

// Names called as Name(...): not after "." or ":" (methods), capitalised (as MUSHclient's
// functions and most plugin functions are), not declared local.
QStringList calledNames(const QString &code)
{
    static const QRegularExpression call(R"((?<![\w.:])([A-Z]\w*)\s*\()");
    QStringList names;
    QSet<QString> seen;
    for (auto it = call.globalMatch(code); it.hasNext();) {
        const QString name = it.next().captured(1);
        if (seen.contains(name)) continue;
        seen << name;
        const QRegularExpression local(QString(R"(\blocal\s+(function\s+%1\b|[\w,\s]*\b%1\b))").arg(name));
        if (!local.match(code).hasMatch()) names << name;
    }
    return names;
}

}

QString PluginCheck::report(World *world, const QString &file, const QStringList &errors, bool *failed)
{
    const QFileInfo info(file);
    Plugin *p = nullptr;
    for (const auto &each : world->plugins())
        if (QFileInfo(each->file).canonicalFilePath() == info.canonicalFilePath()) p = each.get();

    QStringList out;
    out << QString("Test: %1 (%2)").arg(p ? p->name : info.completeBaseName(), info.fileName());
    out << (p ? "  OK   loads" : "  FAIL does not load");
    if (errors.isEmpty()) {
        out << "  OK   no errors while loading, starting and closing";
    } else {
        out << QString("  FAIL %1 error(s):").arg(errors.size());
        for (const QString &e : errors) out << "       " + QString(e).replace("\n", "\n       ");
    }

    const QStringList called = calledNames(luaCode(file));
    QStringList faked, missing;
    for (const QString &name : called) {
        if (LuaApi::fakedFunctions().contains(name)) faked << name;
        else if (p && p->L && !p->hasFunction(name)) missing << name;
    }
    if (!missing.isEmpty())
        out << "  WARN calls functions defined nowhere (a typo, or a MUSHclient function Murmur lacks): "
               + missing.join(", ");
    if (world->refusedPlugins && !world->refusedPlugins->isEmpty())
        out << "  INFO wanted other plugins, not loaded in a test (it runs alone): " + world->refusedPlugins->join(", ");
    if (!faked.isEmpty())
        out << "  WARN calls functions Murmur accepts but ignores (they work in MUSHclient only): " + faked.join(", ");

    *failed = !p || !errors.isEmpty();
    out << (*failed ? "Result: FAIL" : missing.isEmpty() && faked.isEmpty() ? "Result: PASS" : "Result: PASS, with warnings");
    return out.join("\n") + "\n";
}
