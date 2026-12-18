// Plugin test (murmur --check FILE; the Plugins window's Test button runs it): Murmur starts
// offline and hidden, with a throwaway state folder, loads only FILE, waits 2 s, quits, and prints
// what went wrong. Its LoadPlugin calls for other plugins are refused and listed. The plugin really
// runs: files it writes itself are real.
#pragma once
#include <QString>
#include <QStringList>

class World;

namespace PluginCheck {
// errors: every error the test run showed (all from this plugin: no other one is loaded). *failed: the plugin did not load, or showed errors.
QString report(World *world, const QString &file, const QStringList &errors, bool *failed);
}
