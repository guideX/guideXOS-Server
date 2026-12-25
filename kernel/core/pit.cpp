//
// PIT (Programmable Interval Timer) Driver - Implementation
//
// Configures the 8253/8254 PIT channel 0 for periodic IRQ0.
// Only compiled on x86/amd64 where port-I/O PIT is available.
//
// Copyright (c) 2026 guideXOS Server
//

#include "include/kernel/pit.h"
#include "include/kernel/arch.h"
#include "include/kernel/serial_debug.h"
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
#include "include/kernel/protected_task.h"
#endif

namespace kernel {
namespace pit {

#if defined(GXOS_PHYSICAL1_DIAGNOSTICS)
extern "C" volatile uint32_t gxos_physical1_stage;
extern "C" volatile uint32_t gxos_physical1_stage_phase;
extern "C" volatile uint64_t gxos_physical1_loop_iterations;
#endif

#if ARCH_HAS_PORT_IO

// PIT I/O ports
static const uint16_t kChannel0Data = 0x40;
static const uint16_t kCommandReg   = 0x43;

// PIT oscillator frequency (~1.193182 MHz)
static const uint32_t kBaseFrequency = 1193182;

static volatile uint64_t s_ticks = 0;
static volatile bool s_heartbeatSeen = false;

void init(uint32_t hz)
{
    if (hz == 0) hz = 100;

    uint32_t divisor = kBaseFrequency / hz;
    if (divisor > 0xFFFF) divisor = 0xFFFF;
    if (divisor < 1) divisor = 1;

    // Channel 0, lo/hi byte, rate generator (mode 2)
    arch::outb(kCommandReg, 0x34);
    arch::outb(kChannel0Data, static_cast<uint8_t>(divisor & 0xFF));
    arch::outb(kChannel0Data, static_cast<uint8_t>((divisor >> 8) & 0xFF));

    s_ticks = 0;
    s_heartbeatSeen = false;

    serial::puts("[PIT] Timer configured at ~");
    serial::put_hex32(hz);
    serial::puts(" Hz (divisor=0x");
    serial::put_hex32(divisor);
    serial::puts(")\n");
}

void irq_handler()
{
    ++s_ticks;
    s_heartbeatSeen = true;
    if ((s_ticks % 100u) == 0u
#if defined(GXOS_ENABLE_S22R30_TIMER_PREEMPTION_DIAGNOSTIC)
        && !protected_task::s22r30_preemption_active()
#endif
        ) {
        serial::puts("[KERNEL-HEARTBEAT] ticks=");
        serial::put_hex64(s_ticks);
        serial::puts(" source=PIT_IRQ0\n");
#if defined(GXOS_PHYSICAL1_DIAGNOSTICS)
        serial::puts("[PHYSICAL1] irq0=");
        serial::put_hex64(s_ticks);
        serial::puts(" stage=");
        serial::put_hex32(gxos_physical1_stage);
        serial::puts(" phase=");
        serial::put_hex32(gxos_physical1_stage_phase);
        serial::puts(" desktop_loop=");
        serial::put_hex64(gxos_physical1_loop_iterations);
        serial::putc('\n');
#endif
    }
}

uint64_t ticks()
{
    return s_ticks;
}

bool heartbeat_seen()
{
    return s_heartbeatSeen;
}

#else // !ARCH_HAS_PORT_IO

void     init(uint32_t) { }
void     irq_handler()  { }
uint64_t ticks()        { return 0; }
bool     heartbeat_seen() { return false; }

#endif // ARCH_HAS_PORT_IO

} // namespace pit
} // namespace kernel
