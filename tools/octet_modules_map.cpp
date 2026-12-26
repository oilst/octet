// octet_modules_map: measures the sound modules (F8). It writes the level maps of the backend and the facts
// for the text that teaches the modules to a model (F9).
#include "ModuleLevels.h"
#include "Modules.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdio>
#include <iostream>
#include <numbers>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace octet::csound;

namespace {

constexpr const char* kHelp = R"(octet_modules_map --levels > backends/csound/src/ModuleLevelData.cpp
    Measures the level of each module for each point of its level map.
octet_modules_map --facts
    Prints for each argument of each module how the sound changes with it.
)";

bool isElements(std::string_view name) {
    return name == "syn_struck" || name == "syn_blown" || name == "syn_bowed";
}

int rateOf(std::string_view name) {
    return isElements(name) ? 32000 : 48000;
}

/// Calls work(i) for each number below `count`, on all processors.
template <typename Work>
void inParallel(std::size_t count, const Work& work) {
    std::atomic<std::size_t> next{0};
    std::vector<std::jthread> threads;
    const int processors = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 4);
    for (int i = 0; i < processors; ++i)
        threads.emplace_back([&] {
            for (std::size_t item = next++; item < count; item = next++)
                work(item);
        });
}

double valueAt(const LevelAxis& axis, double position) { // 0 to 1
    const double value = axis.low + (axis.high - axis.low) * position;
    return axis.isPitch ? 440.0 * std::exp2((value - 69.0) / 12.0) : value;
}

double peakOf(const std::vector<float>& audio) {
    float peak = 0.0F;
    for (const float sample : audio)
        peak = std::max(peak, std::abs(sample));
    return peak;
}

double decibels(double level) {
    return 20.0 * std::log10(std::max(level, 1.0e-6));
}

std::string measureLevels(const LevelMap& map) {
    std::size_t count = 1;
    for (const LevelAxis& axis : map.axes)
        count *= static_cast<std::size_t>(axis.points);
    std::string levels(count, ' ');
    inParallel(count, [&](std::size_t index) {
        std::vector<double> arguments(map.axes.size());
        std::size_t rest = index;
        for (std::size_t a = map.axes.size(); a-- > 0;) {
            const LevelAxis& axis = map.axes[a];
            const auto points = static_cast<std::size_t>(axis.points);
            const double position =
                points == 1 ? 0.5 : static_cast<double>(rest % points) / static_cast<double>(points - 1);
            arguments[a] = valueAt(axis, position);
            rest /= points;
        }
        // The random sources have rare loud events, so they need a long measurement with some seeds.
        const bool isRandom = map.name == "syn_swarm" || map.name == "syn_noise" || map.name == "syn_dust";
        const bool isSlow = map.name == "syn_blown" || map.name == "syn_bowed";
        const int samples = isRandom ? 192000 : isSlow ? 64000 : 28800;
        double peak = 0.0;
        for (std::uint32_t seed = 1; seed <= (isRandom ? 3U : 1U); ++seed)
            peak = std::max(peak, peakOf(measureSource(map.name, arguments, samples, samples, seed)));
        levels[index] = levelCode(decibels(peak));
    });
    return levels;
}

void writeLevels() {
    std::cout << "// Written by `octet_modules_map --levels`. Do not change it by hand.\n"
                 "#include \"ModuleLevels.h\"\n\nnamespace octet::csound {\n\n"
                 "std::string_view levelData(std::string_view opcode) {\n";
    constexpr std::size_t kLine = 96;
    for (const LevelMap& map : levelMaps()) {
        const std::string levels = measureLevels(map);
        std::cout << "    if (opcode == \"" << map.name << "\")\n        return ";
        for (std::size_t i = 0; i < levels.size(); i += kLine)
            std::cout << (i == 0 ? "" : "\n               ") << "R\"~(" << levels.substr(i, kLine) << ")~\"";
        std::cout << ";\n";
    }
    std::cout << "    return {};\n}\n\n} // namespace octet::csound\n";
}

// --- facts ---

void transform(std::vector<std::complex<double>>& values) {
    const std::size_t size = values.size();
    for (std::size_t i = 1, j = 0; i < size; ++i) {
        std::size_t bit = size >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(values[i], values[j]);
    }
    for (std::size_t length = 2; length <= size; length <<= 1) {
        const auto step = std::polar(1.0, -2.0 * std::numbers::pi / static_cast<double>(length));
        for (std::size_t i = 0; i < size; i += length) {
            std::complex<double> factor = 1.0;
            for (std::size_t j = 0; j < length / 2; ++j, factor *= step) {
                const auto even = values[i + j];
                const auto odd = values[i + j + length / 2] * factor;
                values[i + j] = even + odd;
                values[i + j + length / 2] = even - odd;
            }
        }
    }
}

struct Facts {
    double centre = 0.0;     // Hz
    double harmonicity = 0;  // the part of the energy at whole multiples of the note
    double level = 0.0;      // dB, the peak without the level map
    double fall20 = 0.0;     // seconds. 0 if the level does not fall by 20 dB
    double fall60 = 0.0;
};

Facts factsOf(std::string_view name, const std::vector<double>& arguments) {
    const int rate = rateOf(name);
    const std::vector<float> audio = measureSource(name, arguments, rate * 4, rate * 4);
    Facts facts;
    facts.level = decibels(peakOf(audio));
    constexpr std::size_t kSize = 16384;
    std::vector<std::complex<double>> values(kSize);
    const std::size_t start = static_cast<std::size_t>(rate) / 50;
    for (std::size_t i = 0; i < kSize; ++i) {
        const double phase = 2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(kSize);
        values[i] = audio[start + i] * (0.5 - 0.5 * std::cos(phase));
    }
    transform(values);
    double total = 0.0;
    double harmonic = 0.0;
    double weighted = 0.0;
    const double binWidth = static_cast<double>(rate) / static_cast<double>(kSize);
    for (std::size_t bin = 4; bin < kSize / 2; ++bin) {
        const double energy = std::norm(values[bin]);
        const double frequency = static_cast<double>(bin) * binWidth;
        total += energy;
        weighted += energy * std::log2(frequency);
        const double partial = std::max(std::round(frequency / arguments[0]), 1.0);
        if (std::abs(frequency - partial * arguments[0]) < std::max(0.012 * frequency, 3.0 * binWidth))
            harmonic += energy;
    }
    if (total > 0.0) {
        facts.centre = std::exp2(weighted / total);
        facts.harmonicity = harmonic / total;
    }
    const auto window = static_cast<std::size_t>(rate / 50);
    double highest = 0.0;
    std::vector<double> levels;
    for (std::size_t i = 0; i + window <= audio.size(); i += window) {
        double sum = 0.0;
        for (std::size_t j = 0; j < window; ++j)
            sum += static_cast<double>(audio[i + j]) * audio[i + j];
        levels.push_back(std::sqrt(sum / static_cast<double>(window)));
        highest = std::max(highest, levels.back());
    }
    const auto lastAbove = [&](double factor) {
        for (std::size_t i = levels.size(); i-- > 0;)
            if (levels[i] > highest * factor)
                return i + 1 == levels.size() ? 0.0 : static_cast<double>(i + 1) * 0.02;
        return 0.0;
    };
    facts.fall20 = lastAbove(0.1);
    facts.fall60 = lastAbove(0.001);
    return facts;
}

/// kfreq, krate, ksize, kwave, kspread, ibank. This source has no level map, because its level is constant.
constexpr std::array kGrainAxes = {LevelAxis{24, 96, 4, true}, LevelAxis{1, 40}, LevelAxis{0.05, 1.5},
                                   LevelAxis{0, 1},            LevelAxis{0, 1},  LevelAxis{0, 9}};

std::vector<LevelMap> mapsForFacts() {
    std::vector<LevelMap> maps(levelMaps().begin(), levelMaps().end());
    maps.push_back({"syn_grains", kGrainAxes, {}, 1.0});
    return maps;
}

void writeFacts() {
    constexpr int kValues = 9;
    for (const LevelMap& map : mapsForFacts()) {
        std::printf("\n## %s\n", std::string(map.name).c_str());
        for (std::size_t a = 0; a < map.axes.size(); ++a) {
            const LevelAxis& axis = map.axes[a];
            const bool isModel = axis.points == 2 && axis.high == 1.0 && a + 1 == map.axes.size();
            const int values = map.name == "syn_sixfm" && a == 1    ? 32
                               : map.name == "syn_grains" && a == 5 ? 10
                               : isModel                            ? 2
                               : axis.isPitch                       ? 5
                                                                    : kValues;
            std::vector<Facts> facts(static_cast<std::size_t>(values));
            std::vector<double> settings(facts.size());
            inParallel(facts.size(), [&](std::size_t i) {
                std::vector<double> arguments;
                for (const LevelAxis& other : map.axes)
                    arguments.push_back(valueAt(other, other.isPitch ? 0.4583 : 0.5)); // the note 57
                if (map.name != "syn_strings" && map.axes.size() > 4 && map.axes.back().high <= 2.0 &&
                    !isElements(map.name) && map.name != "syn_vowel")
                    arguments.back() = 0.0; // the first model
                settings[i] = valueAt(axis, static_cast<double>(i) / (values - 1));
                arguments[a] = settings[i];
                facts[i] = factsOf(map.name, arguments);
            });
            std::printf("argument %zu\n    value    centre  harmonic   level   -20 dB   -60 dB\n", a);
            for (std::size_t i = 0; i < facts.size(); ++i)
                std::printf("%9.2f %7.0f Hz %7.0f %% %4.0f dB %6.2f s %6.2f s\n", settings[i],
                            facts[i].centre, 100.0 * facts[i].harmonicity, facts[i].level, facts[i].fall20,
                            facts[i].fall60);
        }
    }
}

} // namespace

int main(int count, char** values) {
    const std::string_view mode = count == 2 ? values[1] : "";
    if (mode == "--levels")
        writeLevels();
    else if (mode == "--facts")
        writeFacts();
    else {
        std::cout << kHelp;
        return mode == "--help" ? 0 : 2;
    }
    return 0;
}
