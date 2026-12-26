#include "Modules.h"
#include "ModuleRunner.h"
#include <pthread.h>

namespace octet::csound {
namespace {

/// A thread key and not thread_local: on macOS, the first use of a thread_local variable on a thread takes
/// memory from the system (H7).
pthread_key_t randomKey() {
    static const pthread_key_t key = [] {
        pthread_key_t made{};
        pthread_key_create(&made, nullptr);
        return made;
    }();
    return key;
}

std::array<std::span<const ModuleEntry>, 8> moduleLists() {
    return {synthModules(), drumModules(),       objectModules(), cloudModules(),
            beadModules(),  airwindowsModules(), warpsModules(),  plateModules()};
}

} // namespace

RandomScope::RandomScope(std::uint32_t& state) {
    pthread_setspecific(randomKey(), &state);
}

RandomScope::~RandomScope() {
    pthread_setspecific(randomKey(), nullptr);
}

std::shared_ptr<const ModuleRates> makeModuleRates(double sampleRate) {
    return std::make_shared<const ModuleRates>(sampleRate);
}

bool registerModuleOpcodes(CSOUND_* csound) {
    randomKey(); // before the audio thread uses it
    return std::ranges::all_of(moduleLists(), [csound](std::span<const ModuleEntry> list) {
        return std::ranges::all_of(list, [csound](const ModuleEntry& e) { return e.append(csound, e); });
    });
}

std::vector<float> measureSource(std::string_view opcode, std::span<const double> arguments, int samples,
                                 int noteSamples, std::uint32_t seed) {
    randomKey();
    for (const std::span<const ModuleEntry> list : moduleLists())
        for (const ModuleEntry& entry : list)
            if (opcode == entry.name && entry.measure != nullptr)
                return entry.measure(arguments, samples, noteSamples, seed);
    return {};
}

} // namespace octet::csound

/// The random state for the patched stmlib. See cmake/PatchModules.cmake.
extern "C" std::uint32_t* octet_random_state() {
    return static_cast<std::uint32_t*>(pthread_getspecific(octet::csound::randomKey()));
}
