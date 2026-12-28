#include "SoundService.h"

#include <QCoreApplication>
#ifdef Q_OS_MACOS
#include <CoreAudio/CoreAudio.h>
#endif

void watchSoundService(void (*onRestart)())
{
#ifdef Q_OS_MACOS
    static void (*callback)() = nullptr;
    if (callback) return;
    callback = onRestart;
    const AudioObjectPropertyAddress restarted = {kAudioHardwarePropertyServiceRestarted,
                                                  kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioObjectAddPropertyListener(kAudioObjectSystemObject, &restarted,
        [](AudioObjectID, UInt32, const AudioObjectPropertyAddress *, void *) -> OSStatus {
            QMetaObject::invokeMethod(qApp, callback, Qt::QueuedConnection);   // CoreAudio calls from its own thread
            return noErr;
        }, nullptr);
#else
    (void)onRestart;
#endif
}
