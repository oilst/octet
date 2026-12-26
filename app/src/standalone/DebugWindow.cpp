#include "standalone/DebugWindow.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr const char* kWindowKey = "debugWindow";
constexpr int kNoLimit = 10000;

} // namespace

DebugWindow::DebugWindow(std::shared_ptr<RequestLog> log, juce::PropertiesFile& settings)
    : DocumentWindow("GrooveLM - Debug panel", theme::background, allButtons), settings_(settings) {
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    setWantsKeyboardFocus(false); // the panel gets the focus, because it uses the keys
    setContentOwned(new DebugPanel(std::move(log)), true);
    limitSize();
    centreWithSize(getWidth(), getHeight());
    restoreWindowStateFromString(settings_.getValue(kWindowKey));
}

/// The limits of JUCE include the title bar of the system.
void DebugWindow::limitSize() {
    const auto border = getContentComponentBorder();
    const auto frame = getPeer()->getFrameSize();
    setResizeLimits(DebugPanel::kMinimumWidth + border.getLeftAndRight() + frame.getLeftAndRight(),
                    DebugPanel::kMinimumHeight + border.getTopAndBottom() + frame.getTopAndBottom(),
                    kNoLimit, kNoLimit);
}

DebugWindow::~DebugWindow() {
    settings_.setValue(kWindowKey, getWindowStateAsString());
}

void DebugWindow::closeButtonPressed() {
    const auto close = onClose; // a copy, because the function can delete this object
    if (close)
        close();
}

} // namespace octet
