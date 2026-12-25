// The level of each sound module for its arguments (F8). The level of the originals changes by up to 50 dB
// with their arguments, so a model could not predict it.
//
// ModuleLevelData.cpp has the measured levels. `octet_modules_map --levels` writes this file.
#pragma once
#include <span>
#include <string_view>

namespace octet::csound {

/// The points of a measurement along one argument, with equal distances.
struct LevelAxis {
    double low = 0.0;
    double high = 1.0;
    int points = 1;       // 1: the argument does not change the level
    bool isPitch = false; // the argument is in Hz, and the axis is in MIDI notes
};

struct LevelMap {
    std::string_view name; // of the opcode
    /// One for each argument after the amplitude.
    std::span<const LevelAxis> axes;
    std::string_view levels; // one character for each point. The last argument changes first
    double highestGain;      // a sound that must be quiet, for example behind a closed filter, stays quiet
};

/// All modules that have a level map.
std::span<const LevelMap> levelMaps();
const LevelMap& levelMapOf(std::string_view opcode);

/// The factor that gives a peak of about 1. The arguments are those of the opcode without the amplitude.
double levelGain(const LevelMap&, std::span<const double> arguments);

/// One character for the peak level in dB.
char levelCode(double decibels);
double levelOf(char code);

/// Written by octet_modules_map. Empty if the module has no measurement.
std::string_view levelData(std::string_view opcode);

} // namespace octet::csound
