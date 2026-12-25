#include "ui/VersionList.h"
#include "ui/OctetLookAndFeel.h"
#include "ui/Theme.h"

namespace octet {
namespace {

constexpr int kRowHeight = 26;

} // namespace

class VersionList::Row final : public juce::Button {
public:
    Row(VersionView view, juce::Colour accent) : Button("version"), view_(std::move(view)), accent_(accent) {
        const auto status = !view_.playable ? ", not playable" : view_.current ? ", plays now" : "";
        setTitle("Version " + juce::String(view_.number) + ", " + view_.origin + status);
        setTooltip(view_.details);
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

        auto text = getLocalBounds().reduced(theme::spaceM, 0);
        g.setColour(isEnabled() ? theme::text : theme::dim);
        g.setFont(theme::mono(theme::typeSmall, true));
        g.drawText("v" + juce::String(view_.number), text.removeFromLeft(30),
                   juce::Justification::centredLeft, false);
        if (view_.current && view_.playable)
            g.drawText("plays", text.removeFromRight(42), juce::Justification::centredRight, false);
        g.setFont(theme::font(theme::typeSmall));
        g.drawText(view_.origin, text.removeFromLeft(62), juce::Justification::centredLeft, true);
        g.setColour(theme::dim);
        g.drawText(view_.details, text, juce::Justification::centredLeft, true);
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
            focused = versions_[i].index;
    versions_ = versions;
    accent_ = accent;
    rows_.clear();
    for (const auto& version : versions_) {
        rows_.push_back(std::make_unique<Row>(version, accent));
        rows_.back()->onClick = [this, index = version.index] {
            if (onSelect)
                onSelect(index);
        };
        addAndMakeVisible(*rows_.back());
    }
    resized();
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (versions_[i].index == focused && isShowing())
            rows_[i]->grabKeyboardFocus();
}

int VersionList::preferredHeight() const {
    return static_cast<int>(rows_.size()) * (kRowHeight + theme::spaceXs);
}

void VersionList::resized() {
    auto area = getLocalBounds();
    for (auto& row : rows_) {
        row->setBounds(area.removeFromTop(kRowHeight));
        area.removeFromTop(theme::spaceXs);
    }
}

} // namespace octet
