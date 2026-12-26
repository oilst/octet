// All pads in rows of four, with "Add track" in the rest of the last row (requirements U3, T1, T2).
#pragma once
#include "ui/TrackPad.h"
#include <memory>
#include <vector>

namespace octet {

class PadGrid final : public juce::Component, private juce::DragAndDropTarget {
public:
    explicit PadGrid(TrackActions&);

    void setView(const SessionView&);
    /// Moves the step marks and the meters. Takes the peaks from the engine, and returns the selected track's
    /// peak. `beat` is the position of the song, below 0 if the transport is stopped.
    float showPlayback(Engine&, double beat);
    void scrollToSelected();
    /// The knob page of this track changed (F7).
    void showKnobPage(std::uint64_t trackId);

    void resized() override;

private:
    static constexpr int kColumns = 4;

    /// "Add track" and, after a removal, "Undo remove".
    class AddPad final : public juce::Component {
    public:
        explicit AddPad(TrackActions&);
        void setState(int numTracks, bool canUndo);
        /// Would setState() take the keyboard focus away from one of the buttons?
        bool losesFocus(int numTracks, bool canUndo) const;
        void paint(juce::Graphics&) override;
        void resized() override;

    private:
        juce::TextButton add_;
        juce::TextButton undo_{"Undo remove"};
    };

    /// The content of the viewport.
    class Content final : public juce::Component {
    public:
        std::function<void(juce::Graphics&)> paintMark;
        void paintOverChildren(juce::Graphics& g) override { paintMark(g); }
    };

    bool isInterestedInDragSource(const SourceDetails&) override;
    void itemDragMove(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails&) override;

    juce::Rectangle<int> cellBounds(int index) const;
    int insertionIndexAt(juce::Point<int> gridPosition) const;
    void setInsertion(int index);
    void paintInsertion(juce::Graphics&) const;
    void layoutPads();
    void focusSelected();

    TrackActions& actions_;
    juce::Viewport viewport_;
    Content content_;
    std::vector<std::unique_ptr<TrackPad>> pads_;
    AddPad addPad_;
    int insertion_ = -1;
    int padWidth_ = 0;
    int padHeight_ = 0;
};

} // namespace octet
