// The debug panel (F13): the last requests to the model, with their complete texts and answers. Only the
// standalone app has it, in its own window.
#pragma once
#include "ui/DebugText.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/ReadOnlyText.h"
#include "ui/TextBlock.h"
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace octet {

/// JUCE draws no frame around a list with the keyboard focus (U6).
class RequestList final : public juce::ListBox {
public:
    void paintOverChildren(juce::Graphics&) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
};

class DebugPanel final : public juce::Component, private juce::ListBoxModel, private juce::Timer {
public:
    static constexpr int kDefaultWidth = 900;
    static constexpr int kDefaultHeight = 640;
    static constexpr int kMinimumWidth = 560;
    static constexpr int kMinimumHeight = 360;

    explicit DebugPanel(std::shared_ptr<RequestLog>);
    ~DebugPanel() override;

    /// Copies a text. The tests replace it, because they must not change the clipboard of the user.
    std::function<void(const juce::String&)> onCopy = juce::SystemClipboard::copyTextToClipboard;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    void connectDetails();
    void placeRegisters(juce::Rectangle<int> area);
    void refresh();
    const LoggedRequest* selected() const;
    void showParts();
    void showRequest(bool isNew);
    void openRegister(DebugRegister);
    void showText(bool isNew);
    void find();
    void moveMatch(int step);
    void showMatch();
    void showMatchCount();
    void copyAll();
    /// The newest request is in the first row.
    const LoggedRequest& requestAt(int row) const {
        return *entries_[entries_.size() - 1 - static_cast<std::size_t>(row)];
    }

    int getNumRows() override { return static_cast<int>(entries_.size()); }
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool isRowSelected) override;
    juce::String getNameForRow(int row) override;
    juce::String getTooltipForRow(int row) override;
    void selectedRowsChanged(int row) override;
    void timerCallback() override;

    const std::shared_ptr<RequestLog> log_;
    RequestLog::Entries entries_;
    std::uint64_t seenRevision_ = ~std::uint64_t{0};
    std::uint64_t selected_ = 0; // LoggedRequest::number
    DebugRegister register_ = DebugRegister::prompt;
    std::vector<int> matches_;
    std::size_t match_ = 0;

    OctetLookAndFeel lookAndFeel_; // before all components that use it
    TextBlock empty_{theme::typeBody};
    juce::Component details_; // all other parts
    RequestList list_;
    juce::TextButton clear_{"Clear"};
    TextBlock summary_;
    std::array<juce::TextButton, std::size(kDebugRegisters)> registers_;
    ReadOnlyText text_;
    juce::TextEditor find_;
    juce::Label matchCount_;
    juce::TextButton copy_{"Copy"};
    juce::TextButton copyAll_{"Copy all"};
    juce::TooltipWindow tooltips_{this};
};

} // namespace octet
