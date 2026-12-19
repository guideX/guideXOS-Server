#ifndef KERNEL_SHUTDOWN_BARRIER_H
#define KERNEL_SHUTDOWN_BARRIER_H

namespace kernel { namespace shutdown {

// The desktop runs on one cooperative execution stack. Enter at the outer
// kernel loop only, after callbacks and synchronous filesystem calls unwind.
class MutationGate {
public:
    bool enter() { if (frozen) return false; ++active; return true; }
    void leave() { --active; }
    bool freeze() { frozen = true; return active == 0; }
    bool isFrozen() const { return frozen; }
private:
    unsigned active = 0;
    bool frozen = false;
};

class MutationScope {
public:
    explicit MutationScope(MutationGate& gate, bool needed = true)
        : gate(gate), entered(needed && gate.enter()), allowed(!needed || entered) {}
    ~MutationScope() { if (entered) gate.leave(); }
    bool ok() const { return allowed; }
    MutationScope(const MutationScope&) = delete;
    MutationScope& operator=(const MutationScope&) = delete;
private:
    MutationGate& gate;
    bool entered;
    bool allowed;
};

enum class Stage { Requested, Quiesced, FilesystemsStarted, FilesystemsComplete,
                   DevicesStarted, DevicesComplete, Accepted, Failed };

// Ops returns a block status for each phase. Failure is terminal and is
// retained across repeated requests. No phase is retried automatically.
class Barrier {
public:
    bool request() { if (requested) return false; requested = true; return true; }
    bool pending() const { return requested && !finished; }
    template<class Ops> bool run(Ops& ops) {
        if (!pending()) return accepted;
        finished = true;
        unsigned status = ops.quiesce();
        if (status) return fail(ops, status);
        ops.mark(Stage::Quiesced, 0);
        ops.mark(Stage::FilesystemsStarted, 0);
        status = ops.syncFilesystems();
        if (status) return fail(ops, status);
        ops.mark(Stage::FilesystemsComplete, 0);
        ops.mark(Stage::DevicesStarted, 0);
        status = ops.flushDevices();
        if (status) return fail(ops, status);
        ops.mark(Stage::DevicesComplete, 0);
        accepted = true;
        ops.mark(Stage::Accepted, 0);
        return true;
    }
private:
    template<class Ops> bool fail(Ops& ops, unsigned status) {
        ops.mark(Stage::Failed, status); return false;
    }
    bool requested = false;
    bool finished = false;
    bool accepted = false;
};

} }
#endif
