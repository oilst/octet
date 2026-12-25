// The model screen: first run, provider, key and model (requirements U9, M4 to M6, M8, Q8, G12).
//
// It covers the whole editor. Nothing becomes active before the user clicks the main button.
#pragma once
#include "ui/ModelPicker.h"
#include "ui/RouteDetails.h"
#include "ui/TextBlock.h"
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace octet {

class ModelSetup final : public juce::Component {
public:
    explicit ModelSetup(ModelConnection&);
    ~ModelSetup() override;

    /// Shows the screen with the route that is active, or on the first run with the recommended one (M4).
    /// `takesFocus` is for a screen that the user opened. If a DAW opens the editor, the keyboard must stay
    /// with the DAW until the user clicks on the screen, because the user can play notes with it.
    void open(bool takesFocus);
    /// On the first run this means "not now": the screen comes again with the next editor.
    void close();
    std::function<void()> onClose;

    /// Call it from a timer. `waiting` is the number of tracks that wait for the model.
    void setView(const ModelConnection::View&, int waiting);
    /// Call it from a timer. At the start, the window of the editor cannot take the keyboard focus yet.
    void takeFocusIfNeeded();
    bool isWaitingForFocus() const noexcept { return needsFocus_; }

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    using Route = ModelConnection::Route;
    class RouteCard;

    void connectControls();
    void setFocusOrder();
    void showView();
    void select(Route);
    void openModels();
    void useSelectedRoute();
    void check();
    void layoutCards(juce::Rectangle<int>);
    void layoutDetails(juce::Rectangle<int>);
    void layoutButtons(juce::Rectangle<int>);

    ModelConnection& connection_;
    ModelConnection::View view_;
    int waiting_ = 0;
    Route selected_ = Route::none;
    bool isChecking_ = false;
    std::optional<juce::uint32> checkStart_; // after a click on "Check again", for a moment
    bool needsFocus_ = false;
    juce::Component::SafePointer<juce::Component> focusBefore_;

    juce::Rectangle<int> panelArea_;
    juce::Rectangle<int> detailArea_;
    TextBlock title_{theme::typeHeading};
    TextBlock intro_{theme::typeBody};
    TextBlock privacy_{theme::typeSmall, TextBlock::Box::info};
    std::vector<std::unique_ptr<RouteCard>> cards_;

    RouteDetails details_;
    juce::Viewport detailView_; // after details_, which it shows
    ModelPicker models_;        // in the place of the details

    juce::TextButton check_{"Check again"};
    juce::TextButton close_;
    juce::TextButton main_;
};

} // namespace octet
