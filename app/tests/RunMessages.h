// Runs the message thread of JUCE in a program that has no app loop of its own.
#pragma once
#include <CoreFoundation/CoreFoundation.h>

namespace octet::test {

/// Runs the timers and the messages of the plugin.
inline void runMessages(double seconds) {
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false);
}

} // namespace octet::test
