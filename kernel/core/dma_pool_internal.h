#pragma once
#include "dma_owned_pages.h"

namespace kernel { namespace dma_authority {
// Kernel-only pool. Initialization uses the UEFI loaded kernel image base.
// No mapping or controller permission is created by allocation.
bool initialize_dma_pool(uint64_t kernelPhysicalBase);
bool release_dma_pages(OwnedPages::Token);
bool allocate_dma_pages(uint64_t owner, uint64_t endpoint, uint64_t bytes,
                        Direction direction, OwnedPages::Token& token,
                        uint64_t& physical, void*& cpu);
} }
