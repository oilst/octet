#include "octet/core/Backend.h"
#include <algorithm>

namespace octet {

/// Ignores a null pointer and a second backend with an id that is already installed: sessions refer to a
/// backend only by its id, so the id must stay unique.
void BackendRegistry::add(std::unique_ptr<Backend> backend) {
    if (backend && find(backend->info().id) == nullptr)
        backends_.push_back(std::move(backend));
}

Backend* BackendRegistry::find(std::string_view id) const {
    const auto found =
        std::find_if(backends_.begin(), backends_.end(), [&](const auto& b) { return b->info().id == id; });
    return found == backends_.end() ? nullptr : found->get();
}

std::vector<Backend*> BackendRegistry::all() const {
    std::vector<Backend*> result;
    result.reserve(backends_.size());
    for (const auto& backend : backends_)
        result.push_back(backend.get());
    return result;
}

} // namespace octet
