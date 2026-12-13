#include <stdlib.h>
#include <stdio.h>
#include <windows.h>

#include <stdio.h>
#include <stdint.h>

extern "C" int32_t gxos_amd64_rexx_call_on_private_stack(
    uintptr_t stackTop, int32_t (*entry)(void*), void* context);
extern "C" int32_t gxos_recovery7_stack_entry_alignment(void*);

static void* allocate_guarded_stack(SIZE_T usableBytes, uintptr_t* outTop)
{
    const SIZE_T pageBytes = 4096u;
    const SIZE_T reserveBytes = usableBytes + pageBytes;
    uint8_t* region = static_cast<uint8_t*>(VirtualAlloc(
        nullptr, reserveBytes, MEM_RESERVE, PAGE_NOACCESS));
    if (!region) return nullptr;
    if (!VirtualAlloc(region + pageBytes, usableBytes, MEM_COMMIT, PAGE_READWRITE)) {
        VirtualFree(region, 0u, MEM_RELEASE);
        return nullptr;
    }
    *outTop = reinterpret_cast<uintptr_t>(region + reserveBytes);
    return region;
}

__attribute__((noinline)) static uint64_t five_argument_target(
    uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e)
{
    return a + b + c + d + e;
}

__attribute__((noinline)) static int32_t fixed_frame_entry(void*)
{
    volatile uint8_t frame[12288];
    frame[0] = 20u;
    frame[4096] = 21u;
    frame[8192] = 22u;
    frame[12287] = 23u;
    return static_cast<int32_t>(five_argument_target(1u, 2u, 3u, 4u, 5u) +
                                frame[0] + frame[4096] + frame[8192] + frame[12287]);
}

__attribute__((noinline)) static int32_t dynamic_frame_entry(void*)
{
    const size_t bytes = 15000u;
    volatile uint8_t* frame = static_cast<volatile uint8_t*>(__builtin_alloca(bytes));
    frame[0] = 3u;
    frame[4096] = 4u;
    frame[8192] = 5u;
    frame[12288] = 6u;
    frame[bytes - 1u] = 7u;
    return static_cast<int32_t>(five_argument_target(1u, 2u, 3u, 4u, 5u) +
        frame[0] + frame[4096] + frame[8192] + frame[12288] + frame[bytes - 1u]);
}

static bool child_reports_guard_fault()
{
    char executable[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, executable, MAX_PATH) == 0u) return false;
    char command[MAX_PATH + 32] = {};
    if (snprintf(command, sizeof(command), "\"%s\" --fault-child", executable) < 0)
        return false;

    STARTUPINFOA startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessA(nullptr, command, nullptr, nullptr, FALSE, 0u,
                        nullptr, nullptr, &startup, &process)) return false;
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exitCode = 0u;
    const bool readCode = GetExitCodeProcess(process.hProcess, &exitCode) != 0;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return readCode && exitCode == 0xC0000005u; // STATUS_ACCESS_VIOLATION
}

int main(int argc, char** argv)
{
    if (argc > 1 && argv[1][0] == '-' && argv[1][1] == '-') {
        uintptr_t stackTop = 0u;
        void* stack = allocate_guarded_stack(8u * 1024u, &stackTop);
        if (!stack) return 20;
        (void)gxos_amd64_rexx_call_on_private_stack(
            stackTop, fixed_frame_entry, nullptr);
        return 21; // The probe should have hit the inaccessible lower page.
    }

    uintptr_t stackTop = 0u;
    void* stack = allocate_guarded_stack(60u * 1024u, &stackTop);
    if (!stack) return 1;
    if ((stackTop & 0xFu) != 0u) return 4;
    const int32_t fixedResult = gxos_amd64_rexx_call_on_private_stack(
        stackTop, fixed_frame_entry, nullptr);
    const int32_t dynamicResult = gxos_amd64_rexx_call_on_private_stack(
        stackTop, dynamic_frame_entry, nullptr);
    const int32_t alignmentResult = gxos_amd64_rexx_call_on_private_stack(
        stackTop, gxos_recovery7_stack_entry_alignment, nullptr);
    VirtualFree(stack, 0u, MEM_RELEASE);
    if (fixedResult != 101 || dynamicResult != 40 || alignmentResult != 1) return 2;
    if (!child_reports_guard_fault()) return 3;
    return 0;
}
