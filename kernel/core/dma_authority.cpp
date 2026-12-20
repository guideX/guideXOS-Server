#include "dma_authority_internal.h"

namespace kernel { namespace dma_authority {
namespace {
// No hardware backend exists yet. Discovery and admission therefore fail closed.
Registry authority;
}
bool activation_allowed(Handle requester, uint64_t claimant) {
    return authority.may_enable(requester,claimant);
}
} }
