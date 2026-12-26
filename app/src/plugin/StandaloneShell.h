// What the interface needs from the standalone app. In a plugin there is no shell.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

/// What the user sees of a recording (A4).
struct RecordingView {
    enum class State {
        ready,     // no recording
        waiting,   // for the file or for the first bar line
        recording, // full bars go to the file
        ending,    // it ends at the next bar line
        saving     // the writer completes the file
    };
    State state = State::ready;
    int bar = 1; // that GrooveLM records now. Only for `recording`
    bool operator==(const RecordingView&) const = default;
};

class StandaloneShell {
public:
    virtual ~StandaloneShell() = default;
    /// New, Open, Save, Save as, recent sessions, recording and audio settings (requirements A2 to A4), and
    /// the debug panel (F13).
    virtual juce::PopupMenu createSessionMenu() = 0;
    virtual RecordingView recording() const = 0;
    /// The function of the record button (A4).
    virtual void toggleRecording() = 0;
};

} // namespace octet
