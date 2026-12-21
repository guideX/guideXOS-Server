#pragma once
#include <stdint.h>

namespace kernel { namespace dma_authority {
// Kernel-owned controller operations. A successful fence must establish that
// previously issued DMA has settled. Clearing BME or observing HCHalted alone
// cannot supply that proof. No implementation is registered for physical xHCI.
struct StopOps {
    void* context;
    bool (*close_submissions)(void*);
    bool (*inhibit_interrupts)(void*);
    bool (*request_halt)(void*);
    bool (*halted)(void*);
    bool (*settle_transfers)(void*);
    bool (*disable_bus_master)(void*);
    bool (*dma_fence)(void*);
};
enum class StopResult : uint8_t {
    Complete, MissingOperation, CloseFailed, InterruptFailed, HaltRequestFailed,
    HaltTimeout, TransferUnsettled, BusMasterFailed, FenceFailed
};
// The caller serializes this with submission and PCI ownership. All failures
// require quarantine. In particular no caller may free backing on timeout.
inline StopResult stop_controller(const StopOps& ops, unsigned pollBudget) {
    if (!ops.close_submissions || !ops.inhibit_interrupts || !ops.request_halt ||
        !ops.halted || !ops.settle_transfers || !ops.disable_bus_master ||
        !ops.dma_fence || !pollBudget) return StopResult::MissingOperation;
    if (!ops.close_submissions(ops.context)) return StopResult::CloseFailed;
    // On failure, attempt BME inhibition as containment. Its result never
    // turns a failed stop into a successful drain.
    const auto contain = [&](StopResult result) {
        ops.disable_bus_master(ops.context);
        return result;
    };
    if (!ops.inhibit_interrupts(ops.context)) return contain(StopResult::InterruptFailed);
    if (!ops.request_halt(ops.context)) return contain(StopResult::HaltRequestFailed);
    bool halted = false;
    for (unsigned i=0; i<pollBudget; ++i)
        if (ops.halted(ops.context)) { halted=true; break; }
    if (!halted) return contain(StopResult::HaltTimeout);
    if (!ops.settle_transfers(ops.context)) return contain(StopResult::TransferUnsettled);
    if (!ops.disable_bus_master(ops.context)) return StopResult::BusMasterFailed;
    if (!ops.dma_fence(ops.context)) return StopResult::FenceFailed;
    return StopResult::Complete;
}
// Adapter for the existing authority drain callback. The platform owns the
// operations and must bind them to the same freshly validated requester.
struct StopBinding {
    void* context;
    bool (*bind)(void*, const struct Identity&, StopOps&);
    unsigned pollBudget;
};
bool drain_controller(void*, const struct Identity&);
} }
