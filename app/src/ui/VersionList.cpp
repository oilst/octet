#include "ui/VersionList.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr int kRowHeight = 26;
constexpr int kWriterHeight = 14;
constexpr int kNumberWidth = 30;

int rowHeight(const VersionView& view) {
    return kRowHeight + (view.writer.isEmpty() ? 0 : kWriterHeight);
}

} // namespace

class VersionList::Row final : public juce::Button {
public:
    Row(VersionView view, juce::Colour accent) : Button("version"), view_(std::move(view)), accent_(accent) {
        const auto status = !view_.playable ? ", not playable" : view_.current ? ", plays now" : "";
        setTitle("Version " + juce::String(view_.number) + ", " + view_.origin + status);
        const auto text = (view_.writer.isEmpty() ? juce::String() : view_.writer + ". ") + view_.details;
        setTooltip(text);
        setDescription(text);
        setEnabled(view_.playable);
        setToggleState(view_.current, juce::dontSendNotification);
    }

    void paintButton(juce::Graphics& g, bool isOver, bool) override {
        const auto area = getLocalBounds().toFloat().reduced(0.5f);
        const auto fill = view_.current ? theme::button.interpolatedWith(accent_, 0.3f) : theme::button;
        g.setColour(isOver && isEnabled() ? fill.brighter(0.12f) : fill);
        g.fillRoundedRectangle(area, theme::radiusM);
        g.setColour(view_.current ? accent_ : theme::line);
        g.drawRoundedRectangle(area, theme::radiusM, 1.0f);
        drawFocus(g, *this, theme::radiusM);

        auto bounds = getLocalBounds().reduced(theme::spaceM, 0);
        auto text = bounds.removeFromTop(kRowHeight);
        g.setColour(isEnabled() ? theme::text : theme::dim);
        g.setFont(theme::mono(theme::typeSmall, true));
        g.drawText("v" + juce::String(view_.number), text.removeFromLeft(kNumberWidth),
                   juce::Justification::centredLeft, false);
        if (view_.current && view_.playable)
            g.drawText("plays", text.removeFromRight(42), juce::Justification::centredRight, false);
        g.setFont(theme::font(theme::typeSmall));
        g.drawText(view_.origin, text.removeFromLeft(62), juce::Justification::centredLeft, true);
        g.setColour(view_.current ? theme::code : theme::dim); // the row of the current version is brighter
        g.drawText(view_.details, text, juce::Justification::centredLeft, true);
        // In its own line, because the list is narrow and the user must see both names (M6).
        g.drawText(view_.writer, bounds.withTrimmedLeft(kNumberWidth).translated(0, -theme::spaceS),
                   juce::Justification::centredLeft, true);
    }

private:
    const VersionView view_;
    const juce::Colour accent_;
};

VersionList::VersionList() = default;
VersionList::~VersionList() = default;

void VersionList::setVersions(const std::vector<VersionView>& versions, juce::Colour accent) {
    if (versions == versions_ && accent == accent_)
        return;
    int focused = -1;
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i]->hasKeyboardFocus(false))
            focused = versions_[i].number;
    versions_ = versions;
    accent_ = accent;
    rows_.clear();
    for (const auto& version : versions_) {
        rows_.push_back(std::make_unique<Row>(version, accent));
        rows_.back()->onClick = [this, number = version.number] {
            if (onSelect)
                onSelect(number);
        };
        addAndMakeVisible(*rows_.back());
    }
    resized();
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (versions_[i].number == focused && isShowing())
            rows_[i]->grabKeyboardFocus();
}

int VersionList::preferredHeight() const {
    int height = 0;
    for (const auto& version : versions_)
        height += rowHeight(version) + theme::spaceXs;
    return height;
}

void VersionList::resized() {
    auto area = getLocalBounds();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        rows_[i]->setBounds(area.removeFromTop(rowHeight(versions_[i])));
        area.removeFromTop(theme::spaceXs);
    }
}

} // namespace octet
