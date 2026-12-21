#pragma once
#include "kernel/intel_dmar.h"

namespace kernel { namespace dma_authority {
bool initialize_vtd_dmar(uint64_t copy,uint32_t length,uint64_t memoryMap,
                         uint64_t count,uint64_t stride);
const intel_dmar::Table* vtd_dmar();
} }
