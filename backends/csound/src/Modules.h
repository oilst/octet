// The opcodes that use the open source sound modules (F8).
#pragma once
#include <memory>
#include <span>
#include <string_view>
#include <vector>

struct CSOUND_;

namespace octet::csound {

struct ModuleRates;

/// Not on the audio thread.
std::shared_ptr<const ModuleRates> makeModuleRates(double sampleRate);

bool registerModuleOpcodes(CSOUND_* csound);

/// For octet_modules_map: the first channel of a source at the rate of the module, without the level map. The
/// arguments are those of the opcode without the amplitude. The result is empty if there is no such source.
std::vector<float> measureSource(std::string_view opcode, std::span<const double> arguments, int samples,
                                 int noteSamples, std::uint32_t seed = 1);

/// The numbers of `ichord` are 0 to kChordCount - 1.
inline constexpr int kChordCount = 11;

} // namespace octet::csound
