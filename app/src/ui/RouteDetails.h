// The details of one way to a model: its state, the key and the model (requirements M4 to M6, M8, Q8).
#pragma once
#include "ui/Chip.h"
#include "ui/ModelState.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/TextBlock.h"
#include <functional>

namespace octet {

class RouteDetails final : public juce::Component {
public:
    explicit RouteDetails(ModelConnection&);

    /// `waiting` is the number of tracks that wait for the model.
    void setView(ModelConnection::Route, const ModelConnection::View&, int waiting, bool isChecking);
    /// Sets the bounds of all parts and the height that they need.
    void layout(int width);

    /// The text in the field goes to the keychain, and the field is then empty.
    void saveKey();
    bool hasNewKey() const { return keyField_.isVisible() && !keyField_.isEmpty(); }
    /// Undo cannot bring the text back. setText() would keep the undo steps of a field that is already empty.
    void clearKeyField() { keyField_.clear(); }
    void focusModel();

    std::function<void()> onEscape; // the key field uses this key and does not give it to its parents
    std::function<void()> onSelectModel;

    /// In a small window the details scroll. The control with the keyboard focus must be visible.
    void focusOfChildComponentChanged(FocusChangeType) override;

private:
    using Route = ModelConnection::Route;

    void connectControls();
    void showTexts();
    void showState(int waiting, bool isChecking);
    void showKey();
    void showModel();
    void placeKey(juce::Rectangle<int>& column);
    void placeModel(juce::Rectangle<int>& column);

    ModelConnection& connection_;
    ModelConnection::View view_;
    Route route_ = Route::none;
    int finishedKeyTasks_ = 0;

    TextBlock title_{theme::typeTitle};
    Chip state_;
    TextBlock stateText_;
    TextBlock text_{theme::typeBody};
    TextBlock privacy_;
    TextBlock toolText_{theme::typeBody};
    TextBlock keyLabel_;
    juce::TextEditor keyField_;
    juce::TextButton saveKey_{"Save key"};
    juce::TextButton removeKey_{"Remove key"};
    TextBlock keyNote_;
    TextBlock modelLabel_;
    MenuButton model_;
    TextBlock modelNote_;
};

} // namespace octet
