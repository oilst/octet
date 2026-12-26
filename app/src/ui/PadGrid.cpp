#include "ui/PadGrid.h"
#include "ui/Theme.h"
#include <algorithm>

namespace octet {
namespace {

constexpr int kGap = 6;
constexpr int kMinimumPadHeight = 192;
constexpr int kMaximumPadHeight = 400;

} // namespace

PadGrid::AddPad::AddPad(TrackActions& actions) {
    addAndMakeVisible(add_);
    addChildComponent(undo_);
    add_.onClick = [&actions] { actions.addTrack(); };
    undo_.onClick = [&actions] { actions.undoRemove(); };
    undo_.setTooltip("Puts the removed track back, with all its versions.");
}

void PadGrid::AddPad::setState(int numTracks, bool canUndo) {
    const bool full = numTracks >= kMaxTracks;
    add_.setEnabled(!full);
    add_.setButtonText(full ? "16 of 16 tracks" : "Add track");
    add_.setTooltip(full ? "A session has at most 16 tracks." : "Adds an empty track.");
    undo_.setVisible(canUndo);
    resized();
}

bool PadGrid::AddPad::losesFocus(int numTracks, bool canUndo) const {
    return (add_.hasKeyboardFocus(false) && numTracks >= kMaxTracks) ||
           (undo_.hasKeyboardFocus(false) && !canUndo);
}

void PadGrid::AddPad::paint(juce::Graphics& g) {
    juce::Path outline;
    outline.addRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), theme::radiusL);
    const float dashes[] = {5.0f, 4.0f};
    juce::Path dashed;
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(theme::line.brighter(0.2f));
    g.fillPath(dashed);
}

void PadGrid::AddPad::resized() {
    const int rows = undo_.isVisible() ? 2 : 1;
    auto area =
        getLocalBounds().withSizeKeepingCentre(juce::jmin(150, getWidth() - 2 * theme::spaceM),
                                               rows * theme::controlHeight + (rows - 1) * theme::spaceM);
    add_.setBounds(area.removeFromTop(theme::controlHeight));
    area.removeFromTop(theme::spaceM);
    undo_.setBounds(area.removeFromTop(theme::controlHeight));
}

PadGrid::PadGrid(TrackActions& actions) : actions_(actions), addPad_(actions) {
    setTitle("Tracks");
    viewport_.setViewedComponent(&content_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(theme::scrollBarWidth);
    viewport_.setWantsKeyboardFocus(false); // it has no name and shows no focus
    content_.paintMark = [this](juce::Graphics& g) { paintInsertion(g); };
    content_.addAndMakeVisible(addPad_);
    addAndMakeVisible(viewport_);
}

void PadGrid::setView(const SessionView& view) {
    std::vector<std::unique_ptr<TrackPad>> old = std::move(pads_);
    pads_.clear();
    bool sameOrder = old.size() == view.tracks.size();
    for (std::size_t i = 0; i < view.tracks.size(); ++i) {
        const auto& track = view.tracks[i];
        auto found = std::find_if(old.begin(), old.end(), [&](const auto& pad) {
            return pad != nullptr && pad->trackId() == track.id;
        });
        if (found != old.end()) {
            sameOrder = sameOrder && static_cast<std::size_t>(found - old.begin()) == i;
            pads_.push_back(std::move(*found));
        } else {
            sameOrder = false;
            pads_.push_back(std::make_unique<TrackPad>(actions_, track));
            content_.addAndMakeVisible(*pads_.back());
        }
        pads_.back()->setView(track, track.id == actions_.selected());
    }
    // If the control with the focus goes away, JUCE gives the focus to the first pad or to no component. A
    // second Delete would then remove a track that is not the selected one.
    const int numTracks = static_cast<int>(view.tracks.size());
    const auto hasFocus = [](const auto& pad) { return pad != nullptr && pad->hasKeyboardFocus(true); };
    if (std::any_of(old.begin(), old.end(), hasFocus) || addPad_.losesFocus(numTracks, view.canUndoRemove))
        focusSelected();
    addPad_.setState(numTracks, view.canUndoRemove);
    if (sameOrder)
        return;
    // The Tab key follows the order of the pads, also after a move.
    for (std::size_t i = 0; i < pads_.size(); ++i)
        pads_[i]->setExplicitFocusOrder(static_cast<int>(i) + 1);
    addPad_.setExplicitFocusOrder(static_cast<int>(pads_.size()) + 1);
    resized();
}

void PadGrid::focusSelected() {
    const auto selected = std::find_if(pads_.begin(), pads_.end(), [&](const auto& pad) {
        return pad->trackId() == actions_.selected();
    });
    if (selected != pads_.end())
        (*selected)->grabKeyboardFocus();
    else
        addPad_.grabKeyboardFocus();
}

float PadGrid::showPlayback(Engine& engine, double beat) {
    float selectedPeak = 0.0f;
    for (auto& pad : pads_) {
        const float peak = engine.takePeak(pad->slot());
        pad->setPlayBeat(beat);
        pad->addPeak(peak);
        if (pad->trackId() == actions_.selected())
            selectedPeak = peak;
    }
    return selectedPeak;
}

void PadGrid::showKnobPage(std::uint64_t trackId) {
    for (auto& pad : pads_)
        if (pad->trackId() == trackId)
            pad->showKnobPage();
}

void PadGrid::scrollToSelected() {
    for (const auto& pad : pads_) {
        if (pad->trackId() != actions_.selected())
            continue;
        const auto visible = viewport_.getViewArea();
        if (pad->getY() < visible.getY())
            viewport_.setViewPosition(0, pad->getY());
        else if (pad->getBottom() > visible.getBottom())
            viewport_.setViewPosition(0, pad->getBottom() - visible.getHeight());
    }
}

juce::Rectangle<int> PadGrid::cellBounds(int index) const {
    return {(index % kColumns) * (padWidth_ + kGap), (index / kColumns) * (padHeight_ + kGap), padWidth_,
            padHeight_};
}

void PadGrid::layoutPads() {
    for (std::size_t i = 0; i < pads_.size(); ++i)
        pads_[i]->setBounds(cellBounds(static_cast<int>(i)));
    // "Add track" takes the rest of its row, and in its own row also the free space below.
    const int last = static_cast<int>(pads_.size());
    auto rest = cellBounds(last).getUnion(cellBounds(last - last % kColumns + kColumns - 1));
    if (last % kColumns == 0)
        rest.setBottom(juce::jmax(rest.getBottom(), getHeight()));
    addPad_.setBounds(rest);
}

void PadGrid::resized() {
    viewport_.setBounds(getLocalBounds());
    const int cells = static_cast<int>(pads_.size()) + 1;
    const int rows = (cells + kColumns - 1) / kColumns;
    padHeight_ = juce::jlimit(kMinimumPadHeight, kMaximumPadHeight, (getHeight() - kGap) / 2);
    const int height = rows * (padHeight_ + kGap) - kGap;
    const int width = getWidth() - (height > getHeight() ? theme::scrollBarWidth + theme::spaceXs : 0);
    padWidth_ = (width - (kColumns - 1) * kGap) / kColumns;
    content_.setSize(width, juce::jmax(height, getHeight()));
    layoutPads();
}

bool PadGrid::isInterestedInDragSource(const SourceDetails& details) {
    return dynamic_cast<TrackPad*>(details.sourceComponent.get()) != nullptr;
}

int PadGrid::insertionIndexAt(juce::Point<int> gridPosition) const {
    const auto point = gridPosition + viewport_.getViewPosition();
    const int row = juce::jmax(0, point.y / (padHeight_ + kGap));
    const int column = juce::jlimit(0, kColumns, (point.x + (padWidth_ + kGap) / 2) / (padWidth_ + kGap));
    return juce::jlimit(0, static_cast<int>(pads_.size()), row * kColumns + column);
}

void PadGrid::setInsertion(int index) {
    if (std::exchange(insertion_, index) != index)
        content_.repaint();
}

void PadGrid::paintInsertion(juce::Graphics& g) const {
    if (insertion_ < 0)
        return;
    const bool afterRow = insertion_ > 0 && insertion_ % kColumns == 0;
    const auto cell = cellBounds(afterRow ? insertion_ - 1 : insertion_);
    const int x = afterRow ? cell.getRight() - 1 : juce::jmax(0, cell.getX() - kGap / 2 - 1);
    g.setColour(theme::accent);
    g.fillRoundedRectangle(juce::Rectangle<int>(x, cell.getY(), 3, cell.getHeight()).toFloat(), 1.5f);
}

void PadGrid::itemDragMove(const SourceDetails& details) {
    const auto position = details.localPosition.toInt();
    viewport_.autoScroll(position.x, position.y, 30, 8);
    setInsertion(insertionIndexAt(position));
}

void PadGrid::itemDragExit(const SourceDetails&) {
    setInsertion(-1);
}

void PadGrid::itemDropped(const SourceDetails& details) {
    const int target = insertionIndexAt(details.localPosition.toInt());
    setInsertion(-1);
    const auto* source = dynamic_cast<TrackPad*>(details.sourceComponent.get());
    const auto found =
        std::find_if(pads_.begin(), pads_.end(), [&](const auto& pad) { return pad.get() == source; });
    if (found == pads_.end())
        return;
    const int from = static_cast<int>(found - pads_.begin());
    const int to = target > from ? target - 1 : target;
    if (to != from)
        actions_.moveTo(source->trackId(), to);
}

} // namespace octet
