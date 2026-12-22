#pragma once
#include <stdint.h>

// Hosted simulation only. Inputs represent independently supplied evidence.
// This model has no production publication or hardware access interface.
namespace ahci_model {
enum class Step { Identity, Capability, Request, Acknowledge, CloseSubmissions,
    CompleteCommands, StopCommand, StopFis, Drain, Complete, Failed };
enum class Event { ValidIdentity, Supported, Unsupported, RequestAllowed,
    BiosReleased, BiosBusy, SubmissionsClosed, CommandsComplete, CommandStopped,
    FisStopped, DrainVerified, Timeout, IdentityChanged, Reset, InvalidRead,
    Expired, BackingLost };
struct Model {
    Step step=Step::Identity;
    bool ownership=false, submissionsClosed=false, commandStopped=false;
    bool fisStopped=false, drained=false, backingRetained=true;
    bool eligible=false;
    bool busyObserved=false;
    unsigned events=0;
    // A failed attempt retains backing. Retrying requires a fresh identity and
    // a new owner-led recovery assessment, supplied through a new model.
    bool advance(Event e, uint32_t elapsedSinceRequestMs=0) {
        if (e == Event::BackingLost) backingRetained=false;
        if (++events > 64 || e == Event::Timeout || e == Event::IdentityChanged || e == Event::Reset ||
            e == Event::InvalidRead || e == Event::Expired || e == Event::BackingLost) {
            step=Step::Failed; eligible=false; ownership=false; drained=false;
            return false;
        }
        switch (step) {
        case Step::Identity: if (e == Event::ValidIdentity) { step=Step::Capability; return true; } break;
        case Step::Capability:
            if (e == Event::Unsupported) { step=Step::Failed; return false; }
            if (e == Event::Supported) { step=Step::Request; return true; } break;
        case Step::Request: if (e == Event::RequestAllowed) { step=Step::Acknowledge; return true; } break;
        case Step::Acknowledge:
            if (elapsedSinceRequestMs > 5000) break; // hosted deadline
            if (e == Event::BiosBusy) {
                if (elapsedSinceRequestMs <= 25) busyObserved=true;
                return true;
            }
            if (e == Event::BiosReleased &&
                elapsedSinceRequestMs >= (busyObserved ? 2000u : 25u)) {
                ownership=true; step=Step::CloseSubmissions; return true;
            } break;
        case Step::CloseSubmissions:
            if (e == Event::SubmissionsClosed) { submissionsClosed=true; step=Step::CompleteCommands; return true; } break;
        case Step::CompleteCommands:
            if (e == Event::CommandsComplete) { step=Step::StopCommand; return true; } break;
        case Step::StopCommand:
            if (e == Event::CommandStopped) { commandStopped=true; step=Step::StopFis; return true; } break;
        case Step::StopFis:
            if (e == Event::FisStopped) { fisStopped=true; step=Step::Drain; return true; } break;
        case Step::Drain:
            if (e == Event::DrainVerified && backingRetained) {
                drained=true; step=Step::Complete; eligible=true; return true;
            } break;
        default: break;
        }
        step=Step::Failed; eligible=false; ownership=false; drained=false;
        return false;
    }
    bool memory_safe() const {
        return eligible && ownership && submissionsClosed && commandStopped && fisStopped &&
            drained && backingRetained && step == Step::Complete;
    }
};
}
