// The factory library: presets that are part of the program (F3). The files are in app/factory.
#pragma once
#include "plugin/PresetStore.h"

namespace octet {

struct FactoryGroup {
    juce::String name; // for example "Chords"
    std::vector<PresetStore::Entry> entries;
};
/// The groups and their presets in alphabetical order. A file has the name "<group> - <name>.groovelmpreset".
/// The first call reads the files. Only on the message thread.
const std::vector<FactoryGroup>& factoryPresets();

} // namespace octet
