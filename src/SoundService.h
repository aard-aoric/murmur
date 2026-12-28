#pragma once
// Calls onRestart on the main thread each time macOS restarts its sound service (coreaudiod).
// Only the first call counts. Does nothing on other systems.
// Its own file: CoreAudio's MacTypes.h clashes with Murmur's Style.
void watchSoundService(void (*onRestart)());
