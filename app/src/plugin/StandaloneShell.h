// What the interface needs from the standalone app. In a plugin there is no shell.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

class StandaloneShell {
public:
    virtual ~StandaloneShell() = default;
    /// New, Open, Save, Save as, recent sessions and audio settings (requirements A2, A3).
    virtual juce::PopupMenu createSessionMenu() = 0;
};

} // namespace octet
