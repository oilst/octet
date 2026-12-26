#include "ui/ModelSetup.h"
#include "ui/RouteText.h"
#include <algorithm>

namespace octet {
namespace {

using Route = ModelConnection::Route;

constexpr int kMaximumWidth = 860;
constexpr int kMaximumHeight = 560;
constexpr int kMargin = 16;
constexpr int kGap = 10;
constexpr int kCardWidth = 252;
constexpr int kMaximumCardHeight = 90;
constexpr int kCardGap = 6;
constexpr int kMainButtonWidth = 180;
constexpr int kButtonWidth = 104;
constexpr int kRadioButtons = 1;
/// A check can take some milliseconds only. The user must see that it happened.
constexpr juce::uint32 kMinimumCheckTime = 600;

/// Sets the bounds of a text in a column, and removes its area. A text that is empty takes no place.
void placeText(TextBlock& block, juce::Rectangle<int>& column, int gapAfter) {
    const int height = juce::jmin(block.heightFor(column.getWidth()), column.getHeight());
    block.setBounds(column.removeFromTop(height));
    if (height > 0)
        column.removeFromTop(gapAfter);
}

} // namespace

/// One choice, as a radio button with an explanation.
class ModelSetup::RouteCard final : public juce::Button {
public:
    explicit RouteCard(const RouteText& text)
        : Button(text.title), route(text.route), title_(text.title), label_(text.label) {
        setActive(false);
        summary_.setText(text.summary);
        summary_.setColour(theme::dim);
        summary_.setAccessible(false); // the description of the button has the same text
        setDescription(text.summary);
        addAndMakeVisible(summary_);
        setToggleable(true); // for a screen reader; select() sets the state
    }

    /// Call it after the toggle state changed.
    void setActive(bool active) {
        active_ = active;
        summary_.setColour(getToggleState() ? theme::code : theme::dim);
        setTitle(title_ + (label_.isEmpty() ? juce::String() : ", " + label_) + (active ? ", active" : ""));
        repaint();
    }

    bool keyPressed(const juce::KeyPress& key) override {
        if (!key.isKeyCode(juce::KeyPress::spaceKey))
            return Button::keyPressed(key);
        triggerClick();
        return true;
    }

    void resized() override {
        auto area = getLocalBounds().reduced(theme::spaceL, theme::spaceS + 1);
        titleArea_ = area.removeFromTop(theme::smallControlHeight);
        area.removeFromTop(theme::spaceXs);
        summary_.setBounds(area);
    }

    void paintButton(juce::Graphics& g, bool isOver, bool) override {
        const bool selected = getToggleState();
        const auto area = getLocalBounds().toFloat();
        const auto fill = selected ? theme::pad.interpolatedWith(theme::accent, 0.12f) : theme::button;
        g.setColour(isOver ? fill.brighter(0.1f) : fill);
        g.fillRoundedRectangle(area.reduced(0.5f), theme::radiusM);
        g.setColour(selected ? theme::accent : theme::line);
        g.drawRoundedRectangle(area.reduced(0.5f), theme::radiusM, 1.0f);
        if (hasKeyboardFocus(false)) {
            g.setColour(theme::accent);
            g.drawRoundedRectangle(area.reduced(1.0f), theme::radiusM, theme::strokeFocus);
        }

        auto row = titleArea_;
        const auto circle = row.removeFromLeft(20).toFloat().withSizeKeepingCentre(14.0f, 14.0f);
        const auto ring = circle.withX(static_cast<float>(titleArea_.getX()) + 0.5f);
        g.setColour(selected ? theme::accent : theme::dim);
        g.drawEllipse(ring, 1.4f);
        if (selected)
            g.fillEllipse(ring.reduced(4.0f));
        if (active_) {
            g.setColour(theme::good);
            g.setFont(theme::font(theme::typeSmall, true));
            g.drawText("active", row.removeFromRight(36), juce::Justification::centredRight, false);
        }
        const auto font = theme::font(theme::typeBody, true);
        g.setColour(theme::text);
        g.setFont(font);
        g.drawText(title_, row, juce::Justification::centredLeft, true);
        row.removeFromLeft(juce::GlyphArrangement::getStringWidthInt(font, title_) + theme::spaceM);
        paintLabel(g, row);
    }

    const Route route;

private:
    void paintLabel(juce::Graphics& g, juce::Rectangle<int> row) const {
        if (label_.isEmpty())
            return;
        const auto font = theme::font(theme::typeTiny, true);
        const int width = juce::GlyphArrangement::getStringWidthInt(font, label_) + 2 * (theme::spaceS + 2);
        const auto area = row.withWidth(width).withSizeKeepingCentre(width, theme::labelHeight + 1).toFloat();
        const bool isRecommended = route == kRouteTexts.front().route;
        const auto colour = isRecommended ? theme::accent : theme::warning;
        g.setColour(colour.withAlpha(0.7f));
        g.drawRoundedRectangle(area.reduced(0.5f), area.getHeight() * 0.5f, 1.0f);
        g.setColour(colour);
        g.setFont(font);
        g.drawText(label_, area, juce::Justification::centred, false);
    }

    const juce::String title_;
    const juce::String label_;
    bool active_ = false;
    juce::Rectangle<int> titleArea_;
    TextBlock summary_;
};

ModelSetup::ModelSetup(ModelConnection& connection) : connection_(connection), details_(connection) {
    setTitle("Model settings");
    // The Tab key stays on this screen.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    for (const auto& text : kRouteTexts) {
        cards_.push_back(std::make_unique<RouteCard>(text));
        addAndMakeVisible(*cards_.back());
        cards_.back()->setRadioGroupId(kRadioButtons, juce::dontSendNotification);
    }
    juce::Component* const visible[] = {&title_, &intro_, &privacy_, &detailView_, &check_, &main_};
    for (auto* component : visible)
        addAndMakeVisible(component);
    addChildComponent(models_);
    addChildComponent(close_);
    detailView_.setViewedComponent(&details_, false);
    detailView_.setScrollBarsShown(true, false);
    detailView_.setScrollBarThickness(theme::scrollBarWidth);
    detailView_.setWantsKeyboardFocus(false);

    intro_.setText(
        "Describe a sound and what it plays, and GrooveLM asks an AI model to write the instrument "
        "and its notes.");
    privacy_.setText(kPrivacyText, "Privacy. ");
    connectControls();
    setFocusOrder();
    showView();
}

ModelSetup::~ModelSetup() = default;

void ModelSetup::connectControls() {
    for (auto& card : cards_)
        card->onClick = [this, route = card->route] { select(route); };
    details_.onEscape = [this] { close(); };
    details_.onSelectModel = [this] { openModels(); };
    models_.onChoose = [this](const std::string& id) {
        connection_.chooseModel(id);
        setView(connection_.view(), waiting_);
    };
    models_.onClose = [this](bool hadFocus) {
        detailView_.setVisible(true);
        if (hadFocus) // if not, the user clicked on a different control
            details_.focusModel();
    };
    check_.setTooltip("Looks for the agent tool and asks the provider for its state.");
    check_.onClick = [this] { check(); };
    close_.onClick = [this] { close(); };
    main_.setColour(juce::TextButton::buttonColourId, theme::accent);
    main_.setColour(juce::TextButton::textColourOffId, theme::onLight);
    main_.onClick = [this] { useSelectedRoute(); };
}

/// The cards are on the left of the details, so the order from top to bottom is not correct.
void ModelSetup::setFocusOrder() {
    int order = 0;
    for (auto& card : cards_)
        card->setExplicitFocusOrder(++order);
    juce::Component* const others[] = {&detailView_, &models_, &check_, &close_, &main_};
    for (auto* component : others)
        component->setExplicitFocusOrder(++order);
}

// --- actions ---

void ModelSetup::open(bool takesFocus) {
    if (!isVisible()) {
        focusBefore_ = juce::Component::getCurrentlyFocusedComponent();
        needsFocus_ = takesFocus;
        setVisible(true);
    }
    view_ = connection_.view();
    select(view_.isSetUp ? view_.route : kRouteTexts.front().route);
    takeFocusIfNeeded();
}

void ModelSetup::close() {
    if (!isVisible())
        return;
    details_.clearKeyField();
    models_.close();
    needsFocus_ = false;
    setVisible(false);
    if (onClose)
        onClose();
    if (focusBefore_ != nullptr && focusBefore_->isShowing())
        focusBefore_->grabKeyboardFocus();
}

void ModelSetup::takeFocusIfNeeded() {
    if (!needsFocus_ || !isShowing())
        return;
    needsFocus_ = false;
    for (auto& card : cards_)
        if (card->route == selected_)
            card->grabKeyboardFocus();
}

void ModelSetup::select(Route route) {
    selected_ = route;
    models_.close();
    detailView_.setViewPosition(0, 0);
    showView();
}

void ModelSetup::openModels() {
    detailView_.setVisible(false);
    models_.open();
}

void ModelSetup::useSelectedRoute() {
    const bool hasNewKey = details_.hasNewKey(); // a key that the user typed must not get lost
    if (hasNewKey)
        details_.saveKey();
    if (isActive(view_, selected_)) {
        if (!hasNewKey) // if there is one, the user must see the result
            close();
        return;
    }
    connection_.chooseRoute(selected_);
    if (selected_ == Route::none)
        close();
    else
        setView(connection_.view(), waiting_);
}

void ModelSetup::check() {
    checkStart_ = juce::Time::getMillisecondCounter();
    connection_.checkNow();
    setView(connection_.view(), waiting_);
}

bool ModelSetup::keyPressed(const juce::KeyPress& key) {
    if (!key.isKeyCode(juce::KeyPress::escapeKey))
        return false;
    close();
    return true;
}

// --- view ---

void ModelSetup::setView(const ModelConnection::View& view, int waiting) {
    if (checkStart_ && juce::Time::getMillisecondCounter() - *checkStart_ >= kMinimumCheckTime)
        checkStart_.reset();
    const bool isChecking = view.isChecking || checkStart_;
    if (view == view_ && waiting == waiting_ && isChecking == isChecking_)
        return;
    // The route can change in a different window of GrooveLM also.
    const bool isNewRoute = view.isSetUp && (!view_.isSetUp || view.route != view_.route);
    view_ = view;
    waiting_ = waiting;
    isChecking_ = isChecking;
    if (isNewRoute)
        select(view.route);
    else
        showView();
}

void ModelSetup::showView() {
    title_.setText({},
                   view_.isSetUp ? "Model settings" : "Welcome to GrooveLM. Select how you want to work.");
    intro_.setVisible(!view_.isSetUp);
    for (auto& card : cards_) {
        card->setToggleState(card->route == selected_, juce::dontSendNotification);
        card->setActive(isActive(view_, card->route));
    }
    details_.setView(selected_, view_, waiting_, isChecking_);
    models_.setModels(view_.models, view_.model);
    const bool isDone = isActive(view_, selected_);
    main_.setButtonText(isDone ? "Done" : textOf(selected_).mainButton);
    close_.setButtonText(view_.isSetUp ? "Close" : "Not now");
    close_.setVisible(!isDone);
    check_.setButtonText(isChecking_ ? "Checking..." : "Check again");
    resized();
    repaint();
}

// --- layout ---

void ModelSetup::resized() {
    panelArea_ = getLocalBounds().withSizeKeepingCentre(juce::jmin(kMaximumWidth, getWidth() - 2 * kGap),
                                                        juce::jmin(kMaximumHeight, getHeight() - 2 * kGap));
    auto area = panelArea_.reduced(kMargin, kMargin - 2);
    placeText(title_, area, theme::spaceS);
    if (intro_.isVisible())
        placeText(intro_, area, theme::spaceS);
    area.removeFromTop(theme::spaceS);
    placeText(privacy_, area, kGap);
    layoutButtons(area.removeFromBottom(theme::controlHeight));
    area.removeFromBottom(kGap);
    layoutCards(area.removeFromLeft(kCardWidth));
    area.removeFromLeft(kGap);
    detailArea_ = area;
    layoutDetails(area.reduced(kMargin, kMargin - 4));
    models_.setBounds(area.reduced(kMargin, kMargin - 4));
}

void ModelSetup::layoutCards(juce::Rectangle<int> area) {
    const int count = static_cast<int>(cards_.size());
    const int height = juce::jmin(kMaximumCardHeight, (area.getHeight() - (count - 1) * kCardGap) / count);
    for (auto& card : cards_) {
        card->setBounds(area.removeFromTop(height));
        area.removeFromTop(kCardGap);
    }
}

/// The scroll bar is in the margin, so the width of the texts does not change with it.
void ModelSetup::layoutDetails(juce::Rectangle<int> area) {
    details_.layout(area.getWidth());
    detailView_.setBounds(area.withTrimmedRight(-(theme::scrollBarWidth + theme::spaceXs)));
}

void ModelSetup::layoutButtons(juce::Rectangle<int> area) {
    check_.setBounds(area.removeFromLeft(kButtonWidth));
    main_.setBounds(area.removeFromRight(kMainButtonWidth));
    area.removeFromRight(theme::spaceM);
    close_.setBounds(area.removeFromRight(kButtonWidth));
}

void ModelSetup::paint(juce::Graphics& g) {
    g.fillAll(theme::background.withAlpha(0.88f));
    const auto panel = panelArea_.toFloat().reduced(0.5f);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(panel, theme::radiusL);
    g.setColour(theme::line.brighter(0.2f));
    g.drawRoundedRectangle(panel, theme::radiusL, 1.0f);
    const auto details = detailArea_.toFloat().reduced(0.5f);
    g.setColour(theme::pad);
    g.fillRoundedRectangle(details, theme::radiusM);
    g.setColour(theme::line);
    g.drawRoundedRectangle(details, theme::radiusM, 1.0f);
}

} // namespace octet
