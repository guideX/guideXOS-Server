#ifndef KERNEL_CPL3_FAULT_RECOVERY_DIAGNOSTIC_GATE_H
#define KERNEL_CPL3_FAULT_RECOVERY_DIAGNOSTIC_GATE_H

#include <stdint.h>

namespace kernel {
namespace cpl3_fault_recovery_diagnostic {

static const uint32_t kTriggerModifiers = (1u << 1) | (1u << 2); // Ctrl + Alt

enum class GateState : uint8_t {
    AwaitingReadiness = 0,
    Blocked,
    Armed,
    Requested,
    Running,
    Completed,
    Failed,
};

// This gate is driven only by the kernel's serialized desktop loop. It has no
// interrupt-facing entry points and deliberately has no reset operation, so
// a diagnostic sequence can be requested and entered at most once per boot.
class Gate {
public:
    Gate() : state_(GateState::AwaitingReadiness) {}

    GateState state() const { return state_; }

    bool establish_readiness(bool ready) {
        if (state_ != GateState::AwaitingReadiness) return false;
        state_ = ready ? GateState::Armed : GateState::Blocked;
        return ready;
    }

    static bool is_trigger_key(uint32_t key, uint32_t modifiers) {
        return key == static_cast<uint32_t>('d') && modifiers == kTriggerModifiers;
    }

    bool request(uint32_t key, uint32_t modifiers) {
        if (state_ != GateState::Armed || !is_trigger_key(key, modifiers)) return false;
        state_ = GateState::Requested;
        return true;
    }

    bool begin(bool readiness_still_valid) {
        if (state_ != GateState::Requested) return false;
        state_ = readiness_still_valid ? GateState::Running : GateState::Blocked;
        return readiness_still_valid;
    }

    bool finish(bool diagnostic_passed) {
        if (state_ != GateState::Running) return false;
        state_ = diagnostic_passed ? GateState::Completed : GateState::Failed;
        return true;
    }

private:
    GateState state_;
};

} // namespace cpl3_fault_recovery_diagnostic
} // namespace kernel

#endif // KERNEL_CPL3_FAULT_RECOVERY_DIAGNOSTIC_GATE_H
