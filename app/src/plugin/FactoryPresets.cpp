#include "plugin/FactoryPresets.h"
#include "FactoryPresetData.h"
#include <map>
#include <string_view>

namespace octet {
namespace {

std::vector<FactoryGroup> readFactoryPresets() {
    std::map<juce::String, std::string_view> texts; // by the name of the file
    juce::StringArray files;
    for (int i = 0; i < FactoryPresetData::namedResourceListSize; ++i) {
        int size = 0;
        const char* const text =
            FactoryPresetData::getNamedResource(FactoryPresetData::namedResourceList[i], size);
        const auto file = juce::String::fromUTF8(FactoryPresetData::originalFilenames[i]);
        files.add(file);
        texts[file] = {text, static_cast<std::size_t>(size)};
    }
    files.sortNatural();
    std::vector<FactoryGroup> groups;
    for (const auto& file : files) {
        const auto name = file.upToLastOccurrenceOf(PresetStore::kExtension, false, false);
        const auto group = name.upToFirstOccurrenceOf(" - ", false, false);
        PresetStore::Entry entry{name.fromFirstOccurrenceOf(" - ", false, false), nullptr, {}};
        auto result = parsePreset(texts[file]);
        if (result.preset)
            entry.preset = std::make_shared<const Preset>(std::move(*result.preset));
        else
            entry.problem = juce::String::fromUTF8(result.error.c_str());
        if (groups.empty() || groups.back().name != group)
            groups.push_back({group, {}});
        groups.back().entries.push_back(std::move(entry));
    }
    return groups;
}

} // namespace

const std::vector<FactoryGroup>& factoryPresets() {
    static const std::vector<FactoryGroup> groups = readFactoryPresets();
    return groups;
}

} // namespace octet
