// A list of choices that the view can change at each update (F6).
#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace octet {

/// JUCE tells a choice of the user later, with a message. An update of the view that comes before this
/// message must not replace the choice.
class ChoiceBox final : public juce::ComboBox {
public:
    ChoiceBox() {
        onChange = [this] {
            if (!hasNewChoice())
                return;
            shownId_ = getSelectedId();
            if (onChoice)
                onChoice(shownId_);
        };
    }

    /// Gets the choice of the user. Use it in the place of onChange.
    std::function<void(int id)> onChoice;

    /// True until onChoice gets the choice of the user. The view must then not call showId().
    bool hasNewChoice() const { return getSelectedId() != shownId_; }
    void showId(int id) {
        shownId_ = id;
        setSelectedId(id, juce::dontSendNotification);
    }
    /// Closes the menu, and drops a choice that onChoice did not get.
    void cancelChoice() {
        hidePopup();
        showId(shownId_);
    }

private:
    int shownId_ = 0;
};

} // namespace octet
