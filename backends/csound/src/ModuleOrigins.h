// The originals of the sound modules, for the user and for the model that explains a sound (F12). The
// reference text for the model that writes a sound does not have these names (F9).
#pragma once
#include "octet/core/Backend.h"
#include <span>
#include <string_view>
#include <vector>

namespace octet::csound {

struct ModuleOrigin {
    std::string_view opcode;
    std::string_view original;
    std::string_view author;
    std::string_view role; // in some words, for a musician
};

/// One entry for each opcode of the families `module`, `resonator` and `moduleEffect`.
std::span<const ModuleOrigin> moduleOrigins();

/// Adds each module of the code that `modules` does not have yet, in the order of the code. Throws
/// RejectedCode.
void findModules(std::string_view code, std::vector<SoundModule>& modules);

} // namespace octet::csound
