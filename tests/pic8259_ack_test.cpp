// CPU7C3 hosted test: legacy 8259A PIC classification and acknowledgment.
//
// Drives the production templates in kernel/core/include/kernel/pic8259.h
// (program, read_isr, classify, acknowledge, dispatch) against a cascaded
// 8259A model with real IRR/ISR/IMR state, OCW2 EOI semantics and OCW3 read
// selection. Every port access, handler call and ownership transition is
// recorded in one ordered log, and an independent oracle checks the log.
//
// Built by scripts/test-amd64-pic-ack.ps1, which also builds mutated copies
// of the header and requires each of them to fail.

#include "kernel/core/include/kernel/pic8259.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace kernel::pic8259;

namespace {

int g_checks = 0;
int g_failures = 0;
std::string g_group;

void check(bool ok, const std::string& what)
{
    ++g_checks;
    if (!ok) {
        ++g_failures;
        if (g_failures <= 60) std::printf("FAIL [%s] %s\n", g_group.c_str(), what.c_str());
    }
}

// ------------------------------------------------------------------
// 8259A model (one chip). Fixed priority, fully nested, edge triggered.
// ------------------------------------------------------------------
struct Chip {
    uint8_t irr = 0, isr = 0, imr = 0xFF;
    uint8_t base = 0, icw3 = 0, icw4 = 0;
    int init_step = 0;          // 0 idle, 2..4 waiting for ICW2..ICW4
    bool icw4_needed = false;
    bool read_isr_selected = false;
    bool initialized = false;
    int eoi_writes = 0;
    int ocw3_writes = 0;
    int unknown_command = 0;

    int highest(uint8_t bits) const
    {
        for (int i = 0; i < 8; ++i) if (bits & (1u << i)) return i;
        return 8;
    }

    void command(uint8_t v)
    {
        if (v & 0x10u) {                      // ICW1
            init_step = 2; icw4_needed = (v & 1u) != 0; imr = 0; isr = 0; irr = 0;
            read_isr_selected = false; initialized = false;
            return;
        }
        if ((v & 0x18u) == 0x08u) {           // OCW3
            ++ocw3_writes;
            if (v & 0x02u) read_isr_selected = (v & 0x01u) != 0;
            return;
        }
        // OCW2
        const uint8_t op = v & 0xE0u;
        if (op == 0x20u) {                    // non-specific EOI
            ++eoi_writes;
            const int h = highest(isr);
            if (h < 8) isr &= static_cast<uint8_t>(~(1u << h));
        } else if (op == 0x60u) {             // specific EOI
            ++eoi_writes;
            isr &= static_cast<uint8_t>(~(1u << (v & 7u)));
        } else {
            ++unknown_command;
        }
    }

    void data(uint8_t v)
    {
        switch (init_step) {
        case 2: base = v; init_step = 3; return;
        case 3: icw3 = v; init_step = icw4_needed ? 4 : 0; if (!icw4_needed) initialized = true; return;
        case 4: icw4 = v; init_step = 0; initialized = true; return;
        default: imr = v; return;
        }
    }

    uint8_t read_command() const { return read_isr_selected ? isr : irr; }
};

// A fail-stop path: the kernel halts and never returns into dispatch().
struct FailStop { uint32_t irq; };

struct Event {
    enum Kind { Out, In, Handler, Enter, Leave, Fatal, Exception } kind;
    uint16_t port;
    uint8_t value;
    uint32_t irq;
    int depth;
};

// The 8259 pair, the port bus and the CPU7C2-style ownership guard.
struct Machine {
    Chip master, slave;
    std::vector<Event> log;
    int depth = 0;
    int enters = 0, leaves = 0;
    bool nesting_fault = false;
    bool leave_before_enter = false;
    std::vector<uint16_t> device_ports_read;

    // Io
    void out8(uint16_t port, uint8_t v)
    {
        log.push_back({Event::Out, port, v, 0, depth});
        switch (port) {
        case kMasterCommand: master.command(v); break;
        case kMasterData:    master.data(v); break;
        case kSlaveCommand:  slave.command(v); break;
        case kSlaveData:     slave.data(v); break;
        default: break;
        }
    }
    uint8_t in8(uint16_t port)
    {
        uint8_t v = 0xFF;
        switch (port) {
        case kMasterCommand: v = master.read_command(); break;
        case kMasterData:    v = master.imr; break;
        case kSlaveCommand:  v = slave.read_command(); break;
        case kSlaveData:     v = slave.imr; break;
        default: device_ports_read.push_back(port); v = 0x01; break;
        }
        log.push_back({Event::In, port, v, 0, depth});
        return v;
    }
    // CPU7C4 integration: when set, a nested enter() behaves like the kernel's
    // gxos_amd64_irq_nesting_fatal (never returns), and on_enter runs inside
    // the owned region like the CPU7C2 IRQ probe (an exception taken and
    // resumed during dispatch).
    bool fatal_on_nesting = false;
    void (*on_enter)(Machine&) = nullptr;
    // Platform
    void enter(uint32_t irq)
    {
        if (depth != 0) {
            nesting_fault = true;
            if (fatal_on_nesting) {
                log.push_back({Event::Fatal, 0, 0, irq, depth});
                throw FailStop{irq};
            }
        }
        depth = 1; ++enters;
        log.push_back({Event::Enter, 0, 0, irq, depth});
        if (on_enter) on_enter(*this);
    }
    void leave(uint32_t irq, IrqClass)
    {
        if (depth != 1) leave_before_enter = true;
        log.push_back({Event::Leave, 0, 0, irq, depth});
        depth = 0; ++leaves;
    }

    void program_standard()
    {
        // Same words as pic8259::program, applied directly to the model.
        master.command(kIcw1); master.data(kIcw2Master); master.data(kIcw3Master); master.data(kIcw4);
        slave.command(kIcw1);  slave.data(kIcw2Slave);   slave.data(kIcw3Slave);   slave.data(kIcw4);
        master.imr = 0; slave.imr = 0;
        master.eoi_writes = slave.eoi_writes = 0;
        master.ocw3_writes = slave.ocw3_writes = 0;
    }

    // A device raises a line (edge): latch into IRR.
    void raise(uint32_t irq)
    {
        if (irq < 8) master.irr |= static_cast<uint8_t>(1u << irq);
        else { slave.irr |= static_cast<uint8_t>(1u << (irq - 8)); master.irr |= 1u << kCascadeLine; }
    }

    // CPU INTA cycle. Returns the vector, -1 if nothing is deliverable.
    int inta()
    {
        const uint8_t mreq = master.irr & static_cast<uint8_t>(~master.imr);
        const int m = master.highest(mreq);
        if (m >= 8) return -1;
        if (master.highest(master.isr) <= m) return -1;        // fully nested: blocked
        master.irr &= static_cast<uint8_t>(~(1u << m));
        master.isr |= static_cast<uint8_t>(1u << m);
        if (m == kCascadeLine) {
            const uint8_t sreq = slave.irr & static_cast<uint8_t>(~slave.imr);
            const int s = slave.highest(sreq);
            if (s >= 8) return slave.base + 7;                  // slave request vanished: spurious IRQ15
            slave.irr &= static_cast<uint8_t>(~(1u << s));
            slave.isr |= static_cast<uint8_t>(1u << s);
            if (slave.irr & static_cast<uint8_t>(~slave.imr)) master.irr |= 1u << kCascadeLine;
            return slave.base + s;
        }
        return master.base + m;
    }

    // The request vanished before INTA (8259A datasheet: IR7 default).
    int spurious_master_inta() { return master.base + 7; }
    int spurious_slave_inta()
    {
        master.isr |= 1u << kCascadeLine;                       // master accepted IR2
        return slave.base + 7;
    }

    void clear_log() { log.clear(); device_ports_read.clear(); }
};

Machine* g_machine = nullptr;
std::vector<std::string> g_handler_log;
int g_handler_calls[16] = {};

template <int N>
void handler()
{
    ++g_handler_calls[N];
    g_machine->log.push_back({Event::Handler, 0, 0, static_cast<uint32_t>(N), g_machine->depth});
}

// Device handlers: device-level acknowledgment through their own ports.
void com2_handler()          // like system_service_bridge serialIrqHandler (post-CPU7C3)
{
    ++g_handler_calls[3];
    g_machine->log.push_back({Event::Handler, 0, 0, 3, g_machine->depth});
    (void)g_machine->in8(0x2FD);
    (void)g_machine->in8(0x2F8);
}
void keyboard_handler()
{
    ++g_handler_calls[1];
    g_machine->log.push_back({Event::Handler, 0, 0, 1, g_machine->depth});
    (void)g_machine->in8(0x64);
    (void)g_machine->in8(0x60);
}
void mouse_handler()
{
    ++g_handler_calls[12];
    g_machine->log.push_back({Event::Handler, 0, 0, 12, g_machine->depth});
    (void)g_machine->in8(0x64);
    (void)g_machine->in8(0x60);
}
// The pre-CPU7C3 COM2 / NIC pattern: a handler that also EOIs the PIC.
void legacy_com2_handler_with_eoi()
{
    ++g_handler_calls[3];
    g_machine->log.push_back({Event::Handler, 0, 0, 3, g_machine->depth});
    (void)g_machine->in8(0x2FD);
    g_machine->out8(kMasterCommand, 0x20);
}

Handler g_handlers[16] = {};

void reset_handlers()
{
    for (int i = 0; i < 16; ++i) { g_handlers[i] = nullptr; g_handler_calls[i] = 0; }
}

void install_test_handlers()
{
    g_handlers[0] = handler<0>;   g_handlers[1] = handler<1>;   g_handlers[2] = handler<2>;
    g_handlers[3] = handler<3>;   g_handlers[4] = handler<4>;   g_handlers[5] = handler<5>;
    g_handlers[6] = handler<6>;   g_handlers[7] = handler<7>;   g_handlers[8] = handler<8>;
    g_handlers[9] = handler<9>;   g_handlers[10] = handler<10>; g_handlers[11] = handler<11>;
    g_handlers[12] = handler<12>; g_handlers[13] = handler<13>; g_handlers[14] = handler<14>;
    g_handlers[15] = handler<15>;
}

// ------------------------------------------------------------------
// Independent oracle: what one dispatch must have done on the bus.
// ------------------------------------------------------------------
struct Expect {
    bool handler;              // handler must run (if registered)
    std::vector<std::pair<uint16_t, uint8_t>> eois;   // exact ordered EOI writes
    int isr_reads_port;        // -1: no OCW3 traffic, else the command port
};

Expect oracle(uint32_t irq, bool isr_bit_set)
{
    Expect e{false, {}, -1};
    if (irq >= 16) return e;
    if (irq == 7) {
        e.isr_reads_port = kMasterCommand;
        if (!isr_bit_set) return e;                      // spurious 7: nothing
    }
    if (irq == 15) {
        e.isr_reads_port = kSlaveCommand;
        if (!isr_bit_set) { e.eois.push_back({kMasterCommand, 0x62}); return e; }
    }
    e.handler = true;
    if (irq >= 8) {
        e.eois.push_back({kSlaveCommand, static_cast<uint8_t>(0x60 | (irq - 8))});
        e.eois.push_back({kMasterCommand, 0x62});
    } else {
        e.eois.push_back({kMasterCommand, static_cast<uint8_t>(0x60 | irq)});
    }
    return e;
}

bool is_pic_command(uint16_t port) { return port == kMasterCommand || port == kSlaveCommand; }
bool is_eoi_value(uint8_t v) { return (v & 0x18u) == 0u && (v & 0x20u) != 0u; }   // OCW2 with EOI bit

// Checks the whole ordered log of one dispatch against the oracle.
void verify_dispatch(const Machine& m, uint32_t irq, bool isr_bit_set, bool handler_registered,
                     const std::string& tag)
{
    const Expect e = oracle(irq, isr_bit_set);
    const std::vector<Event>& log = m.log;
    check(!log.empty() && log.front().kind == Event::Enter, tag + ": enter is the first event");
    check(!log.empty() && log.back().kind == Event::Leave, tag + ": leave is the last event");
    int enters = 0, leaves = 0, handlers = 0;
    size_t handler_at = log.size(), first_eoi_at = log.size(), last_ocw3_at = 0;
    std::vector<std::pair<uint16_t, uint8_t>> eois;
    std::vector<Event> ocw3;
    bool depth_ok = true;
    for (size_t i = 0; i < log.size(); ++i) {
        const Event& ev = log[i];
        if (ev.kind == Event::Enter) ++enters;
        if (ev.kind == Event::Leave) ++leaves;
        if (ev.kind == Event::Handler) { ++handlers; handler_at = i; if (ev.depth != 1) depth_ok = false; }
        if ((ev.kind == Event::Out || ev.kind == Event::In) && is_pic_command(ev.port)) {
            if (ev.depth != 1) depth_ok = false;
            if (ev.kind == Event::Out && is_eoi_value(ev.value)) {
                eois.push_back({ev.port, ev.value});
                if (first_eoi_at == log.size()) first_eoi_at = i;
            } else {
                ocw3.push_back(ev);
                last_ocw3_at = i;
            }
        }
    }
    check(enters == 1 && leaves == 1, tag + ": exactly one enter and one leave");
    check(depth_ok, tag + ": all PIC command I/O and the handler run while dispatch is owned (depth 1)");
    check(handlers == ((e.handler && handler_registered) ? 1 : 0), tag + ": handler invocation count");
    check(eois == e.eois, tag + ": exact ordered EOI writes");
    if (e.isr_reads_port < 0) {
        check(ocw3.empty(), tag + ": no OCW3/ISR traffic for this IRQ");
    } else {
        const uint16_t p = static_cast<uint16_t>(e.isr_reads_port);
        const bool shape = ocw3.size() == 3 &&
            ocw3[0].kind == Event::Out && ocw3[0].port == p && ocw3[0].value == kOcw3ReadIsr &&
            ocw3[1].kind == Event::In && ocw3[1].port == p &&
            ocw3[2].kind == Event::Out && ocw3[2].port == p && ocw3[2].value == kOcw3ReadIrr;
        check(shape, tag + ": OCW3 read-ISR, ISR read, OCW3 read-IRR on the right PIC only");
        check(handler_at == log.size() || last_ocw3_at < handler_at,
              tag + ": classification completes before the handler");
    }
    if (handler_at != log.size() && first_eoi_at != log.size())
        check(handler_at < first_eoi_at, tag + ": handler runs before the EOI");
    check(m.master.unknown_command == 0 && m.slave.unknown_command == 0, tag + ": no unknown OCW2 commands");
}

AckCounters fresh() { AckCounters c; std::memset(&c, 0, sizeof c); return c; }

uint32_t irq_of(const Machine& m, int vector)
{
    if (vector >= m.master.base && vector < m.master.base + 8) return static_cast<uint32_t>(vector - m.master.base);
    if (vector >= m.slave.base && vector < m.slave.base + 8) return static_cast<uint32_t>(8 + vector - m.slave.base);
    return 0xFFFFFFFFu;
}

// One genuine delivery end to end: raise, INTA, dispatch, verify.
void genuine(Machine& m, AckCounters& c, uint32_t irq, const std::string& tag)
{
    m.raise(irq);
    const int vector = m.inta();
    check(vector >= 0, tag + ": INTA delivered");
    const uint32_t got = irq_of(m, vector);
    check(got == irq, tag + ": vector maps to the raised IRQ");
    if (vector < 0 || got != irq) {
        // Typically a previous dispatch left an ISR bit set, so the PIC is blocked.
        check(false, tag + ": PIC delivered nothing (blocked by a stale in-service bit)");
        m.master.isr = 0; m.slave.isr = 0; m.master.irr = 0; m.slave.irr = 0;
        return;
    }
    m.clear_log();
    const IrqClass cls = dispatch(m, got, g_handlers, c);
    check(cls == IrqClass::Genuine, tag + ": classified genuine");
    verify_dispatch(m, got, true, g_handlers[got] != nullptr, tag);
    check(m.master.isr == 0 && m.slave.isr == 0, tag + ": both ISRs empty after dispatch");
    check(!m.master.read_isr_selected && !m.slave.read_isr_selected, tag + ": IRR read selection restored");
}

// ------------------------------------------------------------------
// Groups
// ------------------------------------------------------------------
void group_program()
{
    g_group = "program";
    Machine m;
    program(m);
    const uint8_t expected[][2] = {
        {0x20, 0x11}, {0x80, 0}, {0xA0, 0x11}, {0x80, 0}, {0x21, 0x20}, {0x80, 0}, {0xA1, 0x28}, {0x80, 0},
        {0x21, 0x04}, {0x80, 0}, {0xA1, 0x02}, {0x80, 0}, {0x21, 0x01}, {0x80, 0}, {0xA1, 0x01}, {0x80, 0},
        {0x21, 0xFF}, {0xA1, 0xFF},
    };
    // Ports above 0xFF do not fit uint8_t; the table holds the low byte, so compare both.
    const uint16_t ports[] = {0x20, 0x80, 0xA0, 0x80, 0x21, 0x80, 0xA1, 0x80, 0x21, 0x80, 0xA1, 0x80,
                              0x21, 0x80, 0xA1, 0x80, 0x21, 0xA1};
    bool same = m.log.size() == 18;
    for (size_t i = 0; same && i < 18; ++i)
        same = m.log[i].kind == Event::Out && m.log[i].port == ports[i] && m.log[i].value == expected[i][1];
    check(same, "ICW sequence is byte-for-byte the pre-CPU7C3 pic_remap sequence");
    check(m.master.initialized && m.slave.initialized, "both PICs initialized");
    check(m.master.base == 0x20 && m.slave.base == 0x28, "vector bases 0x20/0x28 (irq = vector - 32)");
    check(m.master.icw3 == 0x04 && m.slave.icw3 == 0x02, "slave cascaded on master IR2");
    check((m.master.icw4 & 0x02) == 0 && (m.slave.icw4 & 0x02) == 0, "AEOI off: the dispatcher must EOI");
    check((m.master.icw4 & 0x10) == 0, "special fully nested mode off");
    check(m.master.imr == 0xFF && m.slave.imr == 0xFF, "all lines masked after programming");
    check(!m.master.read_isr_selected && !m.slave.read_isr_selected, "ICW1 leaves IRR selected");
    check(specific_eoi(0) == 0x60 && specific_eoi(7) == 0x67 && specific_eoi(kCascadeLine) == 0x62,
          "specific EOI encoding");
    check(kOcw3ReadIsr == 0x0B && kOcw3ReadIrr == 0x0A, "OCW3 read-register encodings");
}

void group_master_slave()
{
    g_group = "real master/slave";
    reset_handlers(); install_test_handlers();
    for (uint32_t irq = 0; irq < 16; ++irq) {
        if (irq == kCascadeLine) continue;   // IR2 is the cascade input, never a device IRQ
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        genuine(m, c, irq, "irq" + std::to_string(irq));
        check(g_handler_calls[irq] == 1, "irq" + std::to_string(irq) + ": handler ran once");
        check(c.genuine[irq] == 1 && c.master_eoi == 1 && c.slave_eoi == (irq >= 8 ? 1u : 0u),
              "irq" + std::to_string(irq) + ": counters");
        check(counters_consistent(c), "irq" + std::to_string(irq) + ": counters consistent");
        check(m.master.eoi_writes == 1 && m.slave.eoi_writes == (irq >= 8 ? 1 : 0),
              "irq" + std::to_string(irq) + ": model saw one master EOI (and one slave EOI for slave IRQs)");
    }
}

void group_irq7()
{
    g_group = "irq7";
    reset_handlers(); install_test_handlers();
    {   // real
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        genuine(m, c, 7, "real irq7");
        check(c.last_master_isr == 0x80, "real irq7: classification saw ISR bit 7");
        check(c.isr_reads == 1 && c.spurious_master == 0 && g_handler_calls[7] == 1, "real irq7: counters");
    }
    {   // spurious
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        const int vector = m.spurious_master_inta();
        check(irq_of(m, vector) == 7, "spurious irq7 arrives on vector 0x27");
        m.clear_log();
        const IrqClass cls = dispatch(m, 7, g_handlers, c);
        check(cls == IrqClass::SpuriousMaster, "spurious irq7 classified spurious");
        verify_dispatch(m, 7, false, true, "spurious irq7");
        check(g_handler_calls[7] == 1, "spurious irq7: handler not invoked");
        check(c.spurious_master == 1 && c.genuine[7] == 0 && c.master_eoi == 0 && c.slave_eoi == 0,
              "spurious irq7: counters");
        check(m.master.eoi_writes == 0 && m.slave.eoi_writes == 0, "spurious irq7: no EOI reached either PIC");
        check(counters_consistent(c), "spurious irq7: counters consistent");
    }
    {   // spurious irq7 while a lower-priority master IRQ is in service must not retire it
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        m.master.isr = 0x08;   // IRQ3 in service (e.g. an interrupted lower-priority handler)
        m.clear_log();
        (void)dispatch(m, 7, g_handlers, c);
        check(m.master.isr == 0x08, "spurious irq7 leaves the in-service IRQ3 bit alone");
    }
    {   // real irq7 with a higher-priority bit in service: specific EOI retires bit 7 only
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        m.master.isr = 0x88;   // IRQ3 and IRQ7
        m.clear_log();
        (void)dispatch(m, 7, g_handlers, c);
        check(m.master.isr == 0x08, "real irq7 EOI retires IRQ7, not the other in-service IRQ3");
    }
}

void group_irq15()
{
    g_group = "irq15";
    reset_handlers(); install_test_handlers();
    {   // real
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        genuine(m, c, 15, "real irq15");
        check(c.last_slave_isr == 0x80, "real irq15: classification saw slave ISR bit 7");
        check(c.slave_eoi == 1 && c.master_eoi == 1 && g_handler_calls[15] == 1, "real irq15: counters");
    }
    {   // spurious (slave request vanished after the master accepted IR2)
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        const int vector = m.spurious_slave_inta();
        check(irq_of(m, vector) == 15 && m.master.isr == 0x04, "spurious irq15: vector 0x2F, master IR2 in service");
        m.clear_log();
        const IrqClass cls = dispatch(m, 15, g_handlers, c);
        check(cls == IrqClass::SpuriousSlave, "spurious irq15 classified spurious");
        verify_dispatch(m, 15, false, true, "spurious irq15");
        check(g_handler_calls[15] == 1, "spurious irq15: handler not invoked (only the real irq15 above ran it)");
        check(m.master.isr == 0 && m.slave.isr == 0, "spurious irq15: master cascade retired, slave untouched");
        check(m.slave.eoi_writes == 0 && m.master.eoi_writes == 1, "spurious irq15: master EOI once, slave none");
        check(c.spurious_slave == 1 && c.master_eoi == 1 && c.slave_eoi == 0 && c.genuine[15] == 0,
              "spurious irq15: counters");
        check(counters_consistent(c), "spurious irq15: counters consistent");
    }
    {   // the real-model INTA path for a vanished slave request
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        m.master.irr |= 1u << kCascadeLine;   // cascade asserted, slave has nothing
        const int vector = m.inta();
        check(irq_of(m, vector) == 15, "model INTA with an empty slave reports IRQ15");
        m.clear_log();
        (void)dispatch(m, 15, g_handlers, c);
        check(m.master.isr == 0 && c.spurious_slave == 1, "spurious irq15 via model INTA fully retired");
    }
}

void group_unhandled_invalid()
{
    g_group = "unhandled/invalid";
    reset_handlers();
    for (uint32_t irq : {0u, 5u, 7u, 10u, 15u}) {
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        genuine(m, c, irq, "unhandled irq" + std::to_string(irq));
        check(c.unhandled == 1 && c.genuine[irq] == 1, "unhandled irq" + std::to_string(irq) + ": counted");
        check(counters_consistent(c), "unhandled irq" + std::to_string(irq) + ": consistent");
    }
    install_test_handlers();
    for (uint32_t irq : {16u, 17u, 31u, 255u, 0x80000000u, 0xFFFFFFFFu}) {
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        m.master.isr = 0x01; m.slave.isr = 0x01;   // something unrelated in service
        m.clear_log();
        const IrqClass cls = dispatch(m, irq, g_handlers, c);
        const std::string t = "invalid irq " + std::to_string(irq);
        check(cls == IrqClass::Invalid, t + ": classified invalid");
        verify_dispatch(m, irq, true, true, t);
        check(m.log.size() == 2, t + ": only enter and leave, no port I/O, no handler");
        check(m.master.isr == 0x01 && m.slave.isr == 0x01, t + ": unrelated in-service IRQs untouched");
        check(c.invalid == 1 && c.master_eoi == 0 && c.slave_eoi == 0, t + ": counters");
        int calls = 0; for (int i = 0; i < 16; ++i) calls += g_handler_calls[i];
        check(calls == 0, t + ": no handler called");
    }
}

void group_device_ack()
{
    g_group = "device ack vs PIC EOI";
    reset_handlers();
    g_handlers[1] = keyboard_handler; g_handlers[3] = com2_handler; g_handlers[12] = mouse_handler;
    for (uint32_t irq : {1u, 3u, 12u}) {
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        genuine(m, c, irq, "device irq" + std::to_string(irq));
        bool device_io = !m.device_ports_read.empty();
        for (uint16_t p : m.device_ports_read) device_io = device_io && !is_pic_command(p);
        check(device_io, "device irq" + std::to_string(irq) + ": handler acknowledged its device through device ports");
    }
    // The pre-CPU7C3 COM2/NIC pattern must be caught by the oracle as a duplicate.
    reset_handlers(); g_handlers[3] = legacy_com2_handler_with_eoi;
    {
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        m.raise(3); (void)m.inta(); m.clear_log();
        (void)dispatch(m, 3, g_handlers, c);
        int master_eois = 0;
        for (const Event& ev : m.log)
            if (ev.kind == Event::Out && ev.port == kMasterCommand && is_eoi_value(ev.value)) ++master_eois;
        check(master_eois == 2, "legacy handler EOI is observed as a second master EOI");
        const Expect e = oracle(3, true);
        std::vector<std::pair<uint16_t, uint8_t>> eois;
        for (const Event& ev : m.log)
            if (ev.kind == Event::Out && is_pic_command(ev.port) && is_eoi_value(ev.value)) eois.push_back({ev.port, ev.value});
        check(eois != e.eois, "oracle rejects the legacy duplicate-EOI handler");
        check(m.master.eoi_writes == 2 && c.master_eoi == 1,
              "counters attribute only the dispatcher EOI; the duplicate is visible on the bus");
    }
}

void group_ownership()
{
    g_group = "ownership";
    reset_handlers(); install_test_handlers();
    Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
    for (uint32_t irq : {0u, 7u, 12u, 15u}) genuine(m, c, irq, "own irq" + std::to_string(irq));
    check(!m.nesting_fault && !m.leave_before_enter, "enter/leave strictly paired, never nested");
    check(m.depth == 0 && m.enters == 4 && m.leaves == 4, "ownership released after every dispatch");
    // A spurious dispatch also claims and releases ownership exactly once.
    m.clear_log(); (void)dispatch(m, 7, g_handlers, c);
    check(m.log.front().kind == Event::Enter && m.log.back().kind == Event::Leave && m.depth == 0,
          "spurious dispatch is owned and released");
}

// ------------------------------------------------------------------
// CPU7C4 integration: CPU7C2 ownership x CPU7C3 acknowledgment on the
// paths the other groups do not reach: an exception taken and resumed
// inside the owned region, a handler that fail-stops, and a nested
// dispatch attempt. The kernel's fatal paths never return, so they are
// modelled by throwing FailStop out of dispatch().
// ------------------------------------------------------------------
int g_exception_depth = 0;          // gxos_amd64_exception_depth while the probe runs
int g_resumed_exceptions = 0;
bool g_exception_saw_owned = true;

void resumed_exception(Machine& m)  // claim, dispatch, release, IRETQ
{
    if (m.depth != 1 || g_exception_depth != 0) g_exception_saw_owned = false;
    g_exception_depth = 1;
    m.log.push_back({Event::Exception, 0, 0, 0, m.depth});
    g_exception_depth = 0;
    ++g_resumed_exceptions;
}

void handler_with_resumed_exception()
{
    ++g_handler_calls[1];
    g_machine->log.push_back({Event::Handler, 0, 0, 1, g_machine->depth});
    resumed_exception(*g_machine);
    (void)g_machine->in8(0x60);
}

uint32_t g_fail_irq = 0;
void fail_stop_handler()            // an exception in the handler that is not recoverable
{
    g_machine->log.push_back({Event::Handler, 0, 0, g_fail_irq, g_machine->depth});
    throw FailStop{g_fail_irq};
}

uint32_t g_nested_irq = 0;
void nesting_handler()              // a handler that (wrongly) re-enters dispatch
{
    g_machine->log.push_back({Event::Handler, 0, 0, 1, g_machine->depth});
    AckCounters inner = fresh();
    (void)dispatch(*g_machine, g_nested_irq, g_handlers, inner);
}

std::vector<std::pair<uint16_t, uint8_t>> eois_of(const Machine& m)
{
    std::vector<std::pair<uint16_t, uint8_t>> eois;
    for (const Event& ev : m.log)
        if (ev.kind == Event::Out && is_pic_command(ev.port) && is_eoi_value(ev.value)) eois.push_back({ev.port, ev.value});
    return eois;
}

void group_integration()
{
    g_group = "integration";

    // 1. An exception taken and resumed at the CPU7C2 probe point (after
    //    enter, before classification) leaves classification, the handler
    //    and the exact EOIs unchanged, and ownership is released after them.
    for (uint32_t irq : {0u, 1u, 3u, 7u, 12u, 15u}) {
        for (bool real : {true, false}) {
            if (!real && irq != 7u && irq != 15u) continue;
            reset_handlers(); install_test_handlers();
            Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
            m.on_enter = resumed_exception;
            g_resumed_exceptions = 0; g_exception_saw_owned = true;
            int vector = real ? (m.raise(irq), m.inta())
                              : (irq == 7u ? m.spurious_master_inta() : m.spurious_slave_inta());
            const std::string tag = "exception-at-enter irq" + std::to_string(irq) + (real ? " real" : " spurious");
            check(irq_of(m, vector) == irq, tag + ": delivered");
            m.clear_log();
            const IrqClass cls = dispatch(m, irq, g_handlers, c);
            check((cls == IrqClass::Genuine) == real, tag + ": classification unchanged by the exception");
            check(g_resumed_exceptions == 1 && g_exception_saw_owned && g_exception_depth == 0,
                  tag + ": exception ran once inside the owned dispatch and released its own depth");
            size_t exc_at = m.log.size(), first_pic = m.log.size();
            for (size_t i = 0; i < m.log.size(); ++i) {
                if (m.log[i].kind == Event::Exception && exc_at == m.log.size()) exc_at = i;
                if ((m.log[i].kind == Event::Out || m.log[i].kind == Event::In) && is_pic_command(m.log[i].port) &&
                    first_pic == m.log.size()) first_pic = i;
            }
            check(exc_at == 1u && (first_pic == m.log.size() || first_pic > exc_at),
                  tag + ": exception precedes every PIC command access");
            check(eois_of(m) == oracle(irq, real).eois, tag + ": exact EOIs after the resumed exception");
            check(m.master.isr == 0 && m.slave.isr == 0 && m.depth == 0 && m.log.back().kind == Event::Leave,
                  tag + ": both ISRs retired (spurious: nothing to retire) and ownership released last");
            check(counters_consistent(c), tag + ": counters consistent");
        }
    }

    // 2. An exception inside a handler that resumes: one EOI after the
    //    handler returns, never before.
    {
        reset_handlers(); g_handlers[1] = handler_with_resumed_exception;
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        g_resumed_exceptions = 0; g_exception_saw_owned = true;
        m.raise(1); (void)m.inta(); m.clear_log();
        (void)dispatch(m, 1, g_handlers, c);
        size_t exc_at = m.log.size(), eoi_at = m.log.size();
        for (size_t i = 0; i < m.log.size(); ++i) {
            if (m.log[i].kind == Event::Exception) exc_at = i;
            if (m.log[i].kind == Event::Out && is_eoi_value(m.log[i].value) && eoi_at == m.log.size()) eoi_at = i;
        }
        check(g_resumed_exceptions == 1 && g_exception_saw_owned, "handler exception: taken once while owned");
        check(exc_at < eoi_at && eois_of(m) == oracle(1, true).eois, "handler exception: exactly one EOI, after the resumed handler");
        check(m.master.isr == 0 && m.depth == 0 && counters_consistent(c), "handler exception: ISR retired, ownership released");
    }

    // 3. A handler that fail-stops: no EOI at all (no partial slave-only
    //    EOI), no release, ownership stays claimed, and the in-service bits
    //    stay set for the halted system.
    for (uint32_t irq : {0u, 3u, 7u, 12u, 15u}) {
        reset_handlers(); g_fail_irq = irq; g_handlers[irq] = fail_stop_handler;
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        m.raise(irq); (void)m.inta(); m.clear_log();
        const std::string tag = "fail-stop in handler irq" + std::to_string(irq);
        bool stopped = false;
        try { (void)dispatch(m, irq, g_handlers, c); } catch (const FailStop& f) { stopped = f.irq == irq; }
        check(stopped, tag + ": dispatch does not return");
        check(eois_of(m).empty() && c.master_eoi == 0 && c.slave_eoi == 0, tag + ": no EOI written");
        check(m.depth == 1 && m.leaves == 0, tag + ": ownership never released");
        const bool isr_held = irq < 8 ? (m.master.isr == (1u << irq))
                                      : (m.slave.isr == (1u << (irq - 8)) && m.master.isr == (1u << kCascadeLine));
        check(isr_held, tag + ": the dispatched IRQ stays in service (master IR2 too for a slave IRQ)");
    }

    // 4. A nested dispatch attempt from inside a handler is stopped by
    //    enter() before any PIC access for the nested IRQ, and the outer
    //    IRQ is not acknowledged either.
    for (uint32_t nested : {0u, 7u, 12u, 15u}) {
        reset_handlers(); install_test_handlers(); g_handlers[1] = nesting_handler; g_nested_irq = nested;
        Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
        m.fatal_on_nesting = true;
        m.raise(1); (void)m.inta(); m.clear_log();
        const std::string tag = "nested dispatch irq1->irq" + std::to_string(nested);
        bool stopped = false;
        try { (void)dispatch(m, 1, g_handlers, c); } catch (const FailStop& f) { stopped = f.irq == nested; }
        size_t fatal_at = m.log.size(); int pic_after = 0, handlers_after = 0;
        for (size_t i = 0; i < m.log.size(); ++i) {
            if (m.log[i].kind == Event::Fatal) fatal_at = i;
            else if (fatal_at < i && (m.log[i].kind == Event::Out || m.log[i].kind == Event::In)) ++pic_after;
            else if (fatal_at < i && m.log[i].kind == Event::Handler) ++handlers_after;
        }
        int pic_command_io = 0;
        for (const Event& ev : m.log)
            if ((ev.kind == Event::Out || ev.kind == Event::In) && is_pic_command(ev.port)) ++pic_command_io;
        check(stopped && m.nesting_fault && fatal_at == m.log.size() - 1, tag + ": fail-stop at the nested enter");
        check(pic_command_io == 0 && pic_after == 0 && handlers_after == 0 && g_handler_calls[nested] == 0,
              tag + ": no PIC command I/O (no ISR read, no EOI) and no nested handler");
        check(m.depth == 1 && m.enters == 1 && m.leaves == 0 && m.master.isr == (1u << 1),
              tag + ": outer IRQ1 stays owned and in service");
    }
}

uint32_t rng_state = 0xC0FFEE01u;
uint32_t next_rand() { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5; return rng_state; }

void group_stress()
{
    g_group = "repeated activity";
    reset_handlers();
    g_handlers[0] = handler<0>; g_handlers[1] = keyboard_handler; g_handlers[3] = com2_handler;
    g_handlers[12] = mouse_handler; g_handlers[7] = handler<7>; g_handlers[15] = handler<15>;
    Machine m; m.program_standard(); g_machine = &m; AckCounters c = fresh();
    m.master.imr = 0; m.slave.imr = 0;
    const uint32_t sources[] = {0, 0, 0, 0, 1, 12, 12, 3, 7, 15};
    uint32_t expect_genuine[16] = {}, expect_sm = 0, expect_ss = 0;
    int bad = 0;
    for (int i = 0; i < 200000; ++i) {
        const uint32_t r = next_rand();
        uint32_t irq; bool spurious = false; int vector;
        if ((r % 97u) == 0u) { spurious = true; irq = 7; vector = m.spurious_master_inta(); }
        else if ((r % 89u) == 0u) { spurious = true; irq = 15; vector = m.spurious_slave_inta(); }
        else { irq = sources[(r >> 8) % 10u]; m.raise(irq); vector = m.inta(); }
        if (irq_of(m, vector) != irq) { ++bad; continue; }
        m.clear_log();
        const IrqClass cls = dispatch(m, irq, g_handlers, c);
        if ((cls == IrqClass::Genuine) == spurious) ++bad;
        const Expect e = oracle(irq, !spurious);
        std::vector<std::pair<uint16_t, uint8_t>> eois;
        for (const Event& ev : m.log)
            if (ev.kind == Event::Out && is_pic_command(ev.port) && is_eoi_value(ev.value)) eois.push_back({ev.port, ev.value});
        if (eois != e.eois) ++bad;
        if (m.master.isr != 0 || m.slave.isr != 0) ++bad;
        if (spurious) (irq == 7 ? expect_sm : expect_ss)++; else ++expect_genuine[irq];
    }
    check(bad == 0, "200000 mixed timer/keyboard/pointer/serial/IRQ7/IRQ15 dispatches all exact (bad=" + std::to_string(bad) + ")");
    bool counts = c.spurious_master == expect_sm && c.spurious_slave == expect_ss;
    for (int i = 0; i < 16; ++i) counts = counts && c.genuine[i] == expect_genuine[i];
    check(counts, "per-IRQ and spurious counters match the delivered sequence");
    check(counters_consistent(c), "counters consistent after the stress run");
    check(static_cast<uint32_t>(m.master.eoi_writes) == c.master_eoi &&
          static_cast<uint32_t>(m.slave.eoi_writes) == c.slave_eoi,
          "model EOI tallies equal the dispatcher counters");
    check(expect_sm > 0 && expect_ss > 0 && expect_genuine[0] > 0 && expect_genuine[12] > 0 &&
          expect_genuine[3] > 0 && expect_genuine[1] > 0, "every source was exercised");
    check(g_handler_calls[7] == static_cast<int>(expect_genuine[7]) && g_handler_calls[15] == static_cast<int>(expect_genuine[15]),
          "IRQ7/IRQ15 handlers ran only for genuine deliveries");
}

void group_counters()
{
    g_group = "counters";
    AckCounters c = fresh();
    check(counters_consistent(c), "zero counters consistent");
    c.master_eoi = 1;
    check(!counters_consistent(c), "an EOI without a dispatch is inconsistent");
    c = fresh(); c.genuine[12] = 1; c.master_eoi = 1;
    check(!counters_consistent(c), "a slave IRQ without a slave EOI is inconsistent");
    c.slave_eoi = 1;
    check(counters_consistent(c), "a slave IRQ with both EOIs is consistent");
    c.spurious_slave = 1;
    check(!counters_consistent(c), "spurious IRQ15 without its master EOI is inconsistent");
    c.master_eoi = 2;
    check(counters_consistent(c), "spurious IRQ15 with its master EOI is consistent");
    c.spurious_master = 5;
    check(counters_consistent(c), "spurious IRQ7 needs no EOI");
}

} // namespace

int main()
{
    group_program();
    group_master_slave();
    group_irq7();
    group_irq15();
    group_unhandled_invalid();
    group_device_ack();
    group_ownership();
    group_integration();
    group_counters();
    group_stress();
    std::printf("pic8259 ack test: checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
