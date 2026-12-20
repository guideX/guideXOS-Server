// Included inside kernel::interrupts after the IDT and IST definitions.
// This code is absent from production builds.
extern "C" {
volatile uint32_t gxos_recovery9_mode = 0u;
volatile uint16_t gxos_recovery9_expected_ss = 0u;
extern volatile uint64_t gxos_recovery8_expected_interrupted_rsp;
extern volatile uint64_t gxos_recovery9_expected_guard;
extern uint8_t gxos_recovery9_guard_site[];
extern uint8_t gxos_recovery9_ud_site[];
extern uint8_t gxos_recovery9_nested_ud_site[];
}

extern "C" void gxos_recovery9_break_pf_gate()
{
    // A non-present #PF gate produces #NP during delivery of the guard #PF.
    // The resulting #DF is terminal. This guest must be discarded.
    arch::disable_interrupts();
    s_idt[14].type_attr = 0x0Eu;
    asm volatile ("" ::: "memory");
}

__attribute__((noinline, noclone)) static void recovery9_invalid_opcode()
{
    asm volatile (".global gxos_recovery9_ud_site\n"
                  "gxos_recovery9_ud_site: ud2" ::: "memory");
    for (;;) arch::halt();
}

__attribute__((noinline, noclone)) static void recovery9_nested_opcode()
{
    asm volatile (".global gxos_recovery9_nested_ud_site\n"
                  "gxos_recovery9_nested_ud_site: ud2" ::: "memory");
    for (;;) arch::halt();
}

static bool recovery9_landing_in(uintptr_t address, const uint8_t* base)
{
    const uintptr_t low = reinterpret_cast<uintptr_t>(base);
    return address >= low + 16384u - 256u &&
           address <= low + 16384u - sizeof(amd64_exception::NormalizedFrame);
}

void observe_recovery9_exception(const amd64_exception::NormalizedFrame* frame,
                                 uintptr_t landing)
{
    const uint32_t mode = gxos_recovery9_mode;
    if (!mode) return;
    const uint64_t cr2 = frame->vector == 14u ? arch::read_cr2() : 0u;
    bool onIst = false;
    const char* name = nullptr;
    bool expected = false;
    if (frame->vector == 14u && mode == 1u) {
        name = "pf";
        onIst = recovery9_landing_in(landing, gxos_rexx_page_fault_emergency_stack);
        expected = cr2 == gxos_recovery9_expected_guard &&
            frame->rip == reinterpret_cast<uintptr_t>(gxos_recovery9_guard_site) &&
            frame->userRsp == gxos_recovery8_expected_interrupted_rsp &&
            frame->errorCode == 0u;
    } else if (frame->vector == 8u && mode == 2u) {
        name = "df";
        onIst = recovery9_landing_in(landing, gxos_rexx_double_fault_emergency_stack);
        // The saved RIP for #DF is architecturally undefined.
        expected = frame->errorCode == 0u;
    } else if (frame->vector == 6u && (mode == 3u || mode == 4u)) {
        if (mode == 4u &&
            frame->rip == reinterpret_cast<uintptr_t>(gxos_recovery9_ud_site) &&
            frame->errorCode == 0u && frame->cs == 0x08u &&
            frame->userSs == gxos_recovery9_expected_ss &&
            recovery9_landing_in(landing, gxos_rexx_general_exception_entry_stack)) {
            serial::puts("[RECOVERY9-NESTED-FIRST] vector=6 entering same IST3\n");
            recovery9_nested_opcode();
        }
        name = "ud";
        onIst = recovery9_landing_in(landing, gxos_rexx_general_exception_entry_stack);
        expected = mode == 3u &&
            frame->rip == reinterpret_cast<uintptr_t>(gxos_recovery9_ud_site) &&
            frame->errorCode == 0u;
    } else if (frame->vector == 2u && mode == 5u) {
        name = "nmi";
        onIst = recovery9_landing_in(landing, gxos_rexx_nmi_emergency_stack);
        expected = frame->errorCode == 0u;
    } else if (frame->vector == 18u && mode == 6u) {
        name = "mc";
        onIst = recovery9_landing_in(landing, gxos_rexx_machine_check_emergency_stack);
        expected = frame->errorCode == 0u;
    }
    if (!name) return;
    const bool selectors = frame->cs == 0x08u &&
        (gxos_recovery9_expected_ss == 0u || gxos_recovery9_expected_ss == 0x10u) &&
        frame->userSs == gxos_recovery9_expected_ss;
    const bool pass = onIst && expected && selectors;
    serial::puts("[RECOVERY9-RESULT] scenario="); serial::puts(name);
    serial::puts(" pass="); serial::putc(pass ? '1' : '0');
    serial::puts(" vector=0x"); serial::put_hex64(frame->vector);
    serial::puts(" landing=0x"); serial::put_hex64(landing);
    serial::puts(" ist_match="); serial::putc(onIst ? '1' : '0');
    serial::puts(" cr2=0x"); serial::put_hex64(cr2);
    serial::puts(" error=0x"); serial::put_hex64(frame->errorCode);
    serial::puts(" rip=0x"); serial::put_hex64(frame->rip);
    serial::puts(" rsp=0x"); serial::put_hex64(frame->userRsp);
    serial::puts(" cs=0x"); serial::put_hex64(frame->cs);
    serial::puts(" ss=0x"); serial::put_hex64(frame->userSs);
    serial::puts(" expected_ss=0x"); serial::put_hex64(gxos_recovery9_expected_ss);
    serial::puts(" expected="); serial::putc(expected ? '1' : '0');
    serial::puts(" selectors="); serial::putc(selectors ? '1' : '0');
    serial::puts(" terminal=1 cleanup=none\n");
    if (frame->vector == 14u || frame->vector == 8u) return;
    arch::disable_interrupts();
    for (;;) arch::halt();
}

void run_recovery9_diagnostic(Recovery9Scenario scenario)
{
    static bool started = false;
    if (started || gxos_recovery9_mode) {
        serial::puts("[RECOVERY9] rejected=already-started\n");
        return;
    }
    started = true;
    // Keep IRQ delivery from changing the interrupted selector during this
    // terminal diagnostic. Restore flags if arming or injection times out.
    struct RestoreFlags {
        uint64_t flags;
        RestoreFlags() { asm volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory"); }
        ~RestoreFlags() { asm volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc"); }
    } restoreFlags;
    uint16_t ss;
    asm volatile("movw %%ss, %0" : "=r"(ss));
    gxos_recovery9_expected_ss = ss;
    gxos_recovery9_mode = static_cast<uint32_t>(scenario);
    serial::puts("[RECOVERY9-ARMED] scenario=0x");
    serial::put_hex32(gxos_recovery9_mode);
    serial::puts(" delivery=hardware rexx=disabled\n");
    if (scenario == Recovery9Scenario::PageFault ||
        scenario == Recovery9Scenario::DoubleFault) {
        if (!::kernel::shell::rexx_recovery8_trigger_guard_page_fault(
                scenario == Recovery9Scenario::DoubleFault)) {
            gxos_recovery9_mode = 0u;
            serial::puts("[RECOVERY9] guard-reservation=failed\n");
        }
        return;
    }
    if (scenario == Recovery9Scenario::InvalidOpcode ||
        scenario == Recovery9Scenario::Nested) recovery9_invalid_opcode();

    // External hardware injection is required. Bound the wait even if PIT stops.
    const uint64_t start = pit::ticks();
    for (uint64_t spins = 0; spins < 1000000000ull && pit::ticks() - start < 500u; ++spins)
        asm volatile ("pause" ::: "memory");
    gxos_recovery9_mode = 0u;
    serial::puts("[RECOVERY9] injection=NOT_RUN timeout=1\n");
}
