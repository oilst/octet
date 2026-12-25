// The Csound backend (requirements C1 to C9), the reference implementation of the backend contract.
#pragma once
#include "octet/core/Backend.h"
#include <memory>

namespace octet {

/// Uses one Csound instance for each loaded track version. See docs/adr/0001.
std::unique_ptr<Backend> makeCsoundBackend();

} // namespace octet
