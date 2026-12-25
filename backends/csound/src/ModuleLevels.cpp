#include "ModuleLevels.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace octet::csound {
namespace {

// 12 dB above the level that the original has on its hardware.
constexpr double kMostGain = 4.0;
constexpr LevelAxis kPitch{24, 96, 4, true};
constexpr LevelAxis kFixed{0, 1, 1};
constexpr LevelAxis kPosition{0, 0.6, 1}; // the text recommends 0.3
constexpr LevelAxis kFinePitch{24, 96, 7, true};
constexpr LevelAxis kNoisePitch{24, 132, 7, true}; // the cutoff of a riser
constexpr LevelAxis kRatio{0.5, 3.5, 1};
constexpr LevelAxis kChord{0, 10, 1};

constexpr LevelAxis unitAxis(int points) {
    return {0, 1, points};
}
constexpr LevelAxis kTwoModels{0, 1, 2};

constexpr std::array kAnalog = {kPitch, LevelAxis{-24, 24, 3}, unitAxis(9), unitAxis(5), kTwoModels};
constexpr std::array kVcf = {kPitch, LevelAxis{-2, 8, 6}, unitAxis(5), unitAxis(5), LevelAxis{0, 2, 3}};
constexpr std::array kPhase = {kPitch, kRatio, unitAxis(4), unitAxis(3), kTwoModels};
constexpr std::array kFold = {kPitch, unitAxis(6), unitAxis(5), unitAxis(3), kTwoModels};
constexpr std::array kFm = {kPitch, kRatio, unitAxis(4), LevelAxis{-1, 1, 3}, kTwoModels};
constexpr std::array kSixFm = {kPitch, LevelAxis{0, 31, 32}, unitAxis(3), unitAxis(3)};
constexpr std::array kFormant = {kPitch, LevelAxis{24, 108, 6, true}, LevelAxis{-24, 24, 3}, unitAxis(4),
                                 kTwoModels};
constexpr std::array kAdditive = {kPitch, unitAxis(6), unitAxis(3), unitAxis(5), kTwoModels};
constexpr std::array kWave = {kPitch, unitAxis(3), unitAxis(8), unitAxis(8), kFixed};
constexpr std::array kTerrain = {kPitch, LevelAxis{0, 7, 8}, unitAxis(4), unitAxis(5), kTwoModels};
constexpr std::array kStrings = {kPitch, kChord, unitAxis(6), unitAxis(6)};
constexpr std::array kChip = {kPitch, kChord, LevelAxis{0, 1, 2}, unitAxis(5)};
constexpr std::array kVowel = {kPitch, unitAxis(9), unitAxis(5), unitAxis(3)};
constexpr std::array kSwarm = {kPitch, unitAxis(5), unitAxis(3), unitAxis(5), kTwoModels};
constexpr std::array kNoise = {kNoisePitch, unitAxis(5), unitAxis(3), unitAxis(5), kTwoModels};
constexpr std::array kDust = {kPitch, unitAxis(5), unitAxis(3), unitAxis(7), kTwoModels};
constexpr std::array kThreeByThree = {kPitch, unitAxis(5), unitAxis(5), unitAxis(3)};
constexpr std::array kDrum = {kPitch, unitAxis(4), unitAxis(4), unitAxis(4), kTwoModels};
constexpr std::array kStruck = {kFinePitch,  LevelAxis{0, 1, 9}, unitAxis(3),
                                unitAxis(9), unitAxis(3),        unitAxis(5), kPosition};
constexpr std::array kBlown = {kFinePitch,  unitAxis(3), unitAxis(3), unitAxis(4),
                               unitAxis(5), unitAxis(3), unitAxis(5), kPosition};
constexpr std::array kBowed = {kFinePitch, unitAxis(3), unitAxis(9), unitAxis(4), unitAxis(5), kPosition};

struct Entry {
    std::string_view name;
    std::span<const LevelAxis> axes;
    double highestGain = kMostGain;
};

constexpr std::array kEntries = {
    Entry{"syn_analog", kAnalog},
    Entry{"syn_vcf", kVcf},
    Entry{"syn_phase", kPhase},
    Entry{"syn_fold", kFold},
    Entry{"syn_fm", kFm},
    Entry{"syn_sixfm", kSixFm},
    Entry{"syn_formant", kFormant},
    Entry{"syn_additive", kAdditive},
    Entry{"syn_wave", kWave},
    Entry{"syn_terrain", kTerrain},
    Entry{"syn_strings", kStrings},
    Entry{"syn_chip", kChip},
    Entry{"syn_vowel", kVowel},
    Entry{"syn_swarm", kSwarm},
    Entry{"syn_noise", kNoise, 12.0},
    Entry{"syn_dust", kDust, 12.0},
    Entry{"syn_pluck", kThreeByThree, 8.0},
    Entry{"syn_bar", kThreeByThree, 8.0},
    Entry{"syn_kick", kDrum},
    Entry{"syn_snare", kDrum},
    Entry{"syn_hat", kDrum},
    Entry{"syn_struck", kStruck, 8.0},
    Entry{"syn_blown", kBlown, 8.0},
    Entry{"syn_bowed", kBowed, 8.0},
};

std::size_t pointsOf(std::span<const LevelAxis> axes) {
    std::size_t count = 1;
    for (const LevelAxis& axis : axes)
        count *= static_cast<std::size_t>(axis.points);
    return count;
}

} // namespace

// The characters go from # to z. A backslash would need two characters in the source code, so it is not used.
constexpr char kFirstCode = '#';
constexpr double kLowestLevel = -60.0;

char levelCode(double decibels) {
    const double steps = std::round(std::clamp(decibels, kLowestLevel, 25.0) - kLowestLevel);
    const char code = static_cast<char>(kFirstCode + static_cast<int>(steps));
    return code >= '\\' ? static_cast<char>(code + 1) : code;
}

double levelOf(char code) {
    return kLowestLevel + (code > '\\' ? code - 1 : code) - kFirstCode;
}

std::span<const LevelMap> levelMaps() {
    static const std::array<LevelMap, kEntries.size()> maps = [] {
        std::array<LevelMap, kEntries.size()> made;
        for (std::size_t i = 0; i < made.size(); ++i) {
            const Entry& entry = kEntries[i];
            std::string_view levels = levelData(entry.name);
            if (levels.size() != pointsOf(entry.axes))
                levels = {}; // the axes changed after the measurement: a test finds this
            made[i] = {entry.name, entry.axes, levels, entry.highestGain};
        }
        return made;
    }();
    return maps;
}

const LevelMap& levelMapOf(std::string_view opcode) {
    const auto maps = levelMaps();
    return *std::ranges::find(maps, opcode, &LevelMap::name);
}

double levelGain(const LevelMap& map, std::span<const double> arguments) {
    if (map.levels.empty())
        return 1.0;
    // The points around the arguments, with their weights. Each axis can double their number.
    constexpr std::size_t kMostPoints = 256;
    std::array<std::size_t, kMostPoints> indices{};
    std::array<double, kMostPoints> weights{};
    weights[0] = 1.0;
    std::size_t count = 1;
    for (std::size_t a = 0; a < map.axes.size() && a < arguments.size(); ++a) {
        const LevelAxis& axis = map.axes[a];
        double value = arguments[a];
        if (axis.isPitch)
            value = 69.0 + 12.0 * std::log2(std::max(value, 1.0) / 440.0);
        const double position =
            std::clamp((value - axis.low) / (axis.high - axis.low), 0.0, 1.0) * (axis.points - 1);
        const int low = std::clamp(static_cast<int>(position), 0, std::max(axis.points - 2, 0));
        const double fraction = position - low;
        const std::size_t before = count;
        for (std::size_t i = 0; i < before; ++i) {
            indices[i] = indices[i] * static_cast<std::size_t>(axis.points) + static_cast<std::size_t>(low);
            if (fraction <= 0.0 || count == kMostPoints)
                continue;
            indices[count] = indices[i] + 1;
            weights[count++] = weights[i] * fraction;
            weights[i] *= 1.0 - fraction;
        }
    }
    double decibels = 0.0;
    for (std::size_t i = 0; i < count; ++i)
        decibels += weights[i] * levelOf(map.levels[indices[i]]);
    return std::min(std::pow(10.0, -decibels / 20.0), map.highestGain);
}

} // namespace octet::csound
