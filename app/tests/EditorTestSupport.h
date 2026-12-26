// Helpers for the tests of the editor.
#pragma once
#include "ShellTestSupport.h"
#include "ui/PluginEditor.h"
#include <algorithm>

namespace octet::test {

/// Sends the key to the component and then to its parents until one uses it, as JUCE does.
inline bool pressKey(juce::Component& focused, const juce::KeyPress& key) {
    for (auto* component = &focused; component != nullptr; component = component->getParentComponent())
        if (component->keyPressed(key))
            return true;
    return false;
}

inline TrackPad& padOf(juce::Component& editor, std::uint64_t trackId) {
    const auto pads = findAll<TrackPad>(editor);
    const auto found =
        std::find_if(pads.begin(), pads.end(), [&](const auto* pad) { return pad->trackId() == trackId; });
    REQUIRE(found != pads.end());
    return **found;
}

/// Is the component visible if `root` is?
inline bool isVisibleIn(juce::Component& root, juce::Component& component) {
    for (juce::Component* part = &component; part != &root; part = part->getParentComponent())
        if (!part->isVisible())
            return false;
    return true;
}

/// The visible button with this text or accessible name, or null.
inline juce::Button* findButton(juce::Component& root, const juce::String& name) {
    for (auto* button : findAll<juce::Button>(root))
        if (isVisibleIn(root, *button) && (button->getButtonText() == name || button->getTitle() == name))
            return button;
    return nullptr;
}

/// Clicks the button as the keyboard does.
inline void click(juce::Component& root, const juce::String& name) {
    CAPTURE(name);
    auto* button = findButton(root, name);
    REQUIRE(button != nullptr);
    REQUIRE(button->isEnabled());
    CHECK(pressKey(*button, juce::KeyPress(juce::KeyPress::returnKey)));
    runMessages(0.1);
}

/// The tooltip while the pointer is at this place of the component. A test cannot move the pointer of the
/// user, so it moves the editor below the pointer.
inline juce::String tooltipAt(juce::Component& editor, juce::Component& part, juce::Point<int> place) {
    juce::String tooltip;
    const bool isRead = runUntil([&] {
        const auto pointer = juce::Desktop::getMousePosition();
        const auto start = editor.getPosition();
        editor.setTopLeftPosition(start + pointer - part.localPointToGlobal(place));
        tooltip = dynamic_cast<juce::TooltipClient&>(part).getTooltip();
        editor.setTopLeftPosition(start);
        return pointer == juce::Desktop::getMousePosition(); // the user did not move it
    });
    REQUIRE(isRead);
    return tooltip;
}

struct OpenEditor : Host {
    explicit OpenEditor(std::shared_ptr<ModelConnection> connection = nullptr, const juce::File& presets = {})
        : Host(juce::AudioProcessor::wrapperType_VST3, std::move(connection), presets), editor(openEditor()) {
        update();
    }
    void update() { runMessages(0.1); }
    SidePanel& sidePanel() { return *findAll<SidePanel>(editor).front(); }
    HeaderBar& header() { return *findAll<HeaderBar>(editor).front(); }
    ModelSetup& setup() { return *findAll<ModelSetup>(editor).front(); }

    juce::AudioProcessorEditor& editor;
};

} // namespace octet::test
