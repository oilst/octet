// The Csound backend (requirements C1 to C9), the reference implementation of the backend contract.
#pragma once
#include "octet/core/Backend.h"
#include <memory>

namespace octet {

struct CsoundOptions {
    /// False: the reference text does not have the sound modules (F9). The backend still plays them.
    bool modules = true;
};

/// Uses one Csound instance for each loaded track version. See docs/adr/0001.
std::unique_ptr<Backend> makeCsoundBackend(const CsoundOptions& = {});

} // namespace octet
