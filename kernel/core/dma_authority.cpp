#include "dma_authority_internal.h"
#include "dma_quiescence.h"
#include "dma_pool_internal.h"
#if defined(GXOS_BARE_METAL) && defined(__x86_64__)
#define GXOS_DMA_IMAGE_POOL 1
extern "C" char __bss_start[], __bss_end[];
#endif

namespace kernel { namespace dma_authority {
bool drain_controller(void* context, const Identity& id) {
    const auto* binding=static_cast<const StopBinding*>(context);
    StopOps ops{};
    return binding && binding->bind &&
        binding->bind(binding->context,id,ops) &&
        stop_controller(ops,binding->pollBudget)==StopResult::Complete;
}
namespace {
// No hardware backend exists yet. Discovery and admission therefore fail closed.
Registry authority;
OwnedPages pages;
#if defined(GXOS_DMA_IMAGE_POOL)
alignas(4096) uint8_t poolStorage[16 * 4096];
uint64_t poolPhysical=0;
#endif
}
OwnedPages& dma_pool() { return pages; }
bool initialize_dma_pool(uint64_t kernelPhysicalBase) {
#if defined(GXOS_DMA_IMAGE_POOL)
    // The UEFI loader places PT_LOAD segments at offsets from the minimum
    // linked address. Require the dedicated BSS span to lie in that image.
    const uintptr_t start=0x100000;
    const uintptr_t lo=reinterpret_cast<uintptr_t>(__bss_start);
    const uintptr_t hi=reinterpret_cast<uintptr_t>(__bss_end);
    const uintptr_t address=reinterpret_cast<uintptr_t>(poolStorage);
    if (!kernelPhysicalBase || (kernelPhysicalBase & 4095) ||
        lo<start || address<lo || address>hi || sizeof(poolStorage)>hi-address ||
        (address & 4095) || address-start>UINT64_MAX-kernelPhysicalBase) return false;
    const uint64_t physical=kernelPhysicalBase+(address-start);
    if (!pages.initialize(physical)) return false;
    poolPhysical=physical;
    return true;
#else
    (void)kernelPhysicalBase;
    return false;
#endif
}
bool allocate_dma_pages(uint64_t owner,uint64_t endpoint,uint64_t bytes,Direction direction,
                        OwnedPages::Token& token,uint64_t& physical,void*& cpu) {
    cpu=nullptr;
#if defined(GXOS_DMA_IMAGE_POOL)
    if (!poolPhysical || !pages.allocate(owner,endpoint,bytes,direction,token,physical)) return false;
    auto* p=poolStorage+(physical-poolPhysical);
    for (uint64_t i=0;i<bytes;++i) p[i]=0;
    cpu=p; return true;
#else
    (void)owner; (void)endpoint; (void)bytes; (void)direction; (void)token; (void)physical;
    return false;
#endif
}
bool activation_allowed(Handle requester, uint64_t claimant) {
    return authority.may_enable(requester,claimant);
}
} }
