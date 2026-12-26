// The window of the debug panel (F13), next to the main window.
#pragma once
#include "ui/DebugPanel.h"
#include <functional>
#include <juce_gui_extra/juce_gui_extra.h>

namespace octet {

class DebugWindow final : public juce::DocumentWindow {
public:
    /// The window has the size and the place of the last time. It is not visible yet.
    DebugWindow(std::shared_ptr<RequestLog>, juce::PropertiesFile& settings);
    ~DebugWindow() override;

    /// The user closed the window. The function can delete it.
    std::function<void()> onClose;
    void closeButtonPressed() override;

private:
    void limitSize();

    juce::PropertiesFile& settings_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DebugWindow)
};

} // namespace octet
