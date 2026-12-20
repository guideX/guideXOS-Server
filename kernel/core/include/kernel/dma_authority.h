#pragma once
#include <stdint.h>

namespace kernel { namespace dma_authority {
struct Handle { unsigned slot; uint64_t generation; };
// Read-only kernel gate. Claimant identity must come from kernel dispatch.
// No production mapping backend is installed in this revision.
bool activation_allowed(Handle requester, uint64_t claimant);
} }
