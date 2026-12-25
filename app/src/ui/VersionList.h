// The version history of the selected track (requirement G9). A click on a version plays it.
#pragma once
#include "ui/TrackView.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace octet {

class VersionList final : public juce::Component {
public:
    VersionList();
    ~VersionList() override;

    std::function<void(int versionNumber)> onSelect;

    void setVersions(const std::vector<VersionView>&, juce::Colour accent);
    int preferredHeight() const;

    void resized() override;

private:
    class Row;

    std::vector<VersionView> versions_;
    juce::Colour accent_;
    std::vector<std::unique_ptr<Row>> rows_;
};

} // namespace octet
