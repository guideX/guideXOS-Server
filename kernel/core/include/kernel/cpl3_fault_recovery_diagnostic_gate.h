#ifndef KERNEL_CPL3_FAULT_RECOVERY_DIAGNOSTIC_GATE_H
#define KERNEL_CPL3_FAULT_RECOVERY_DIAGNOSTIC_GATE_H

#include <stdint.h>

namespace kernel {
namespace cpl3_fault_recovery_diagnostic {

static const uint32_t kTriggerModifiers = (1u << 1) | (1u << 2); // Ctrl + Alt

enum class FaultStage : uint8_t {
    PageFault = 0,
    InvalidOpcode,
    GeneralProtection,
    RepeatedPageFault,
    Complete,
};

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
// interrupt-facing entry points or reset. Each stage needs a distinct operator
// key after the preceding stage has passed and returned to the desktop loop.
class Gate {
public:
    Gate() : state_(GateState::AwaitingReadiness), stage_(FaultStage::PageFault) {}

    GateState state() const { return state_; }
    FaultStage stage() const { return stage_; }

    bool establish_readiness(bool ready) {
        if (state_ != GateState::AwaitingReadiness) return false;
        state_ = ready ? GateState::Armed : GateState::Blocked;
        return ready;
    }

    static bool is_trigger_key(uint32_t key, uint32_t modifiers) {
        return modifiers == kTriggerModifiers &&
               (key == 'd' || key == 'u' || key == 'g' || key == 'p');
    }

    bool request(uint32_t key, uint32_t modifiers) {
        if (state_ != GateState::Armed || !is_trigger_key(key, modifiers)) return false;
        static const char stageKeys[] = {'d', 'u', 'g', 'p'};
        static_assert(sizeof(stageKeys) == static_cast<uint8_t>(FaultStage::Complete),
                      "every fault stage needs an operator key");
        if (key != static_cast<uint32_t>(stageKeys[static_cast<uint8_t>(stage_)]))
            return false;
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
        if (!diagnostic_passed) {
            state_ = GateState::Failed;
            return true;
        }
        stage_ = static_cast<FaultStage>(static_cast<uint8_t>(stage_) + 1u);
        state_ = stage_ == FaultStage::Complete ? GateState::Completed : GateState::Armed;
        return true;
    }

private:
    GateState state_;
    FaultStage stage_;
};

} // namespace cpl3_fault_recovery_diagnostic
} // namespace kernel

#endif // KERNEL_CPL3_FAULT_RECOVERY_DIAGNOSTIC_GATE_H
