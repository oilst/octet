#include "octet/core/AudioReference.h"

namespace octet {

std::string_view name(Confidence confidence) {
    switch (confidence) {
    case Confidence::none:
        return "none";
    case Confidence::low:
        return "low";
    case Confidence::medium:
        return "medium";
    case Confidence::high:
        return "high";
    }
    return "none";
}

} // namespace octet
