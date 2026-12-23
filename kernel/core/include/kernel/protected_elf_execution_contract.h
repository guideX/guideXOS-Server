#pragma once
#include "protected_elf_contract.h"
#include "amd64_protected_task_contract.h"

namespace kernel { namespace protected_elf {
#if defined(GXOS_S22R51_NOTEPAD)
static const size_t kExitInstructionOffset = 25u;
static const size_t kGuardReadInstructionOffset = 29u;
#elif defined(GXOS_S22R49_PAINT)
static const size_t kExitInstructionOffset = 1209u;
static const size_t kGuardReadInstructionOffset = 1178u;
#elif defined(GXOS_S22R47_CALCULATOR)
static const size_t kExitInstructionOffset = 974u;
static const size_t kGuardReadInstructionOffset = 943u;
#elif defined(GXOS_ENABLE_S22R43R2_SECURITY_DIAGNOSTIC)
static const size_t kExitInstructionOffset = 592u;
static const size_t kGuardReadInstructionOffset = 561u;
#elif defined(GXOS_ENABLE_S22R43_TALLY_COUNTER)
static const size_t kExitInstructionOffset = 583u;
static const size_t kGuardReadInstructionOffset = 552u;
#elif defined(GXOS_ENABLE_S22R42_PROTECTED_WINDOWS)
static const size_t kExitInstructionOffset = 0x207u;
static const size_t kGuardReadInstructionOffset = 0x1d5u;
#elif defined(GXOS_S22R40_MANIFEST_VIEWER) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
static const size_t kExitInstructionOffset = 0x12du;
static const size_t kGuardReadInstructionOffset = 0x121u;
#elif defined(GXOS_S22R39_SERVICE_FIXTURE) && defined(GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC)
static const size_t kExitInstructionOffset = 0xdbu;
static const size_t kGuardReadInstructionOffset = 0x95u;
#else
static const size_t kExitInstructionOffset = 0xd6u;
static const size_t kGuardReadInstructionOffset = 0x90u;
#endif
static const size_t kResultOffset = 16u;

// These offsets describe only the SHA-256-pinned S22R37 fixture.
inline bool valid_fixture_exit(const amd64_protected_task::UserExitFrame& frame,
                               const uint8_t* code, uint64_t expectedRsp)
{
    return code && code[kExitInstructionOffset] == 0xcdu &&
        code[kExitInstructionOffset + 1u] == 0x80u &&
        amd64_protected_task::valid_exit_request(frame,
            kCode + kExitInstructionOffset + 2u, expectedRsp, 0x202u);
}
inline bool valid_fixture_result(const uint8_t* data)
{
    return data && little(data, 4u) == 42u && little(data + kResultOffset, 4u) == 0u;
}
inline bool valid_guard_read_instruction(const uint8_t* code)
{
    return code && code[kGuardReadInstructionOffset] == 0xf3u &&
        code[kGuardReadInstructionOffset + 1u] == 0xa6u;
}
} }
