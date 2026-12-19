#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "rexx_recovery8r2_ownership_test_support.h"
#include "../kernel/core/include/kernel/amd64_memory_foundation.h"
#include "../kernel/core/include/kernel/guarded_supervisor_stack.h"
#include "../kernel/shell/rexx_alloc.h"
#include "../kernel/shell/rexx_invocation_gate.h"
#include "../rexx_os_io.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

using namespace kernel::shell;

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #condition); \
        std::exit(1); \
    } \
} while (false)

namespace {
const char kGoodSource[] = "do i = 1 to 2\nsay i + 2\nend\n";
uintptr_t mapped_low;
uintptr_t mapped_top;
bool fail_reserve;
bool fail_release;
size_t reserves;
size_t releases;
bool probe_wrong_stack;
bool probe_reentry;
size_t concurrent_denials;
size_t callback_denials;
uint64_t active_permit;
RexxCompileOperation active_operation;
uint64_t last_permit[4];

inline uintptr_t read_rsp()
{
    uintptr_t rsp;
    asm volatile ("mov %%rsp, %0" : "=r"(rsp) :: "memory");
    return rsp;
}

void check_denied(uint64_t permit, RexxCompileOperation operation)
{
    RexxAstProgram ast{};
    RexxAstProgram* parsed = &ast;
    RexxParser parser{};
    RexxLexer lexer{};
    size_t instructions = 123u;
    if (operation == REXX_COMPILE_PARSE) {
        CHECK(rexx_parser_parse_owned(permit, &parser, &lexer, &parsed) ==
              REXX_PARSER_STATUS_RESOURCE_LIMIT);
        CHECK(parsed == &ast && parser.allocation_list == nullptr);
    } else if (operation == REXX_COMPILE_BYTECODE) {
        CHECK(rexx_compiler_compile_owned(permit, &ast, &instructions) ==
              REXX_COMPILER_STATUS_RESOURCE_LIMIT);
        CHECK(instructions == 123u);
    } else {
        CHECK(!rexx_parser_dispose_owned(permit, &parser));
    }
}

void check_busy()
{
    char unowned = 0;
    RexxQualificationResult result{REXX_PARSER_STATUS_OK, REXX_COMPILER_STATUS_OK, 123u};
    CHECK(!guidexos_rexx_invocation_release(&unowned));
    CHECK(!guidexos_rexx_invocation_try_acquire(&unowned));
    CHECK(rexx_os_set_vfs_operations(nullptr, nullptr) == REXX_OS_IO_BUSY);
    CHECK(rexx_os_set_address_dispatcher(nullptr, nullptr) == REXX_OS_IO_BUSY);
    CHECK(rexx_qualification_compile(kGoodSource, sizeof(kGoodSource) - 1u, &result) ==
          RexxPrivateStackStatus::InvocationBusy);
    CHECK(result.instruction_count == 123u);
}

RexxQualificationResult compile(const std::string& source)
{
    RexxQualificationResult result{};
    const uintptr_t before = read_rsp();
    const auto status = rexx_qualification_compile(source.data(), source.size(), &result);
    const uintptr_t after = read_rsp();
    CHECK(before == after);
    CHECK(status == RexxPrivateStackStatus::Success);
    CHECK(guidexos_rexx_live_allocations() == 0u && guidexos_rexx_live_bytes() == 0u);
    CHECK(mapped_low == 0u && mapped_top == 0u && reserves == releases);
    CHECK(rexx_os_set_vfs_operations(nullptr, nullptr) == REXX_OS_IO_OK);
    CHECK(rexx_os_set_address_dispatcher(nullptr, nullptr) == REXX_OS_IO_OK);
    return result;
}
} // namespace

namespace kernel {
namespace memory {
AddressSpacePlatform amd64_address_space_platform() { return {}; }

GuardedStackStatus reserve_rexx_supervisor_stack(uint32_t owner,
    const AddressSpacePlatform&, GuardedSupervisorStack* stack)
{
    CHECK(mapped_low == 0u && !stack->active && owner != 0u);
    if (fail_reserve) {
        fail_reserve = false;
        return GuardedStackStatus::OutOfFrames;
    }
    const size_t bytes = kSupervisorStackPageBytes + kRexxGuardedStackUsableBytes;
    void* base = VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_NOACCESS);
    CHECK(base != nullptr);
    const auto low = reinterpret_cast<uintptr_t>(base) + kSupervisorStackPageBytes;
    CHECK(VirtualAlloc(reinterpret_cast<void*>(low), kRexxGuardedStackUsableBytes,
                       MEM_COMMIT, PAGE_READWRITE) == reinterpret_cast<void*>(low));
    mapped_low = low;
    mapped_top = low + kRexxGuardedStackUsableBytes;
    *stack = {reinterpret_cast<uintptr_t>(base), mapped_low, mapped_top,
              kRexxGuardedStackUsableBytes, owner, kRexxGuardedStackPages, true};
    ++reserves;
    return GuardedStackStatus::Ok;
}

GuardedStackStatus release_rexx_supervisor_stack(GuardedSupervisorStack* stack,
                                                 const AddressSpacePlatform&)
{
    const uintptr_t rsp = read_rsp();
    CHECK(stack->active && stack->usableBase == mapped_low);
    CHECK(rsp < mapped_low || rsp >= mapped_top);
    if (fail_release) {
        fail_release = false;
        return GuardedStackStatus::TlbInvalidationFailure;
    }
    CHECK(VirtualFree(reinterpret_cast<void*>(stack->guardBase), 0u, MEM_RELEASE));
    *stack = {};
    mapped_low = mapped_top = 0u;
    ++releases;
    return GuardedStackStatus::Ok;
}
} // namespace memory

namespace shell {
void rexx_qualification_observe_permit(uint64_t permit, RexxCompileOperation operation)
{
    const uintptr_t rsp = read_rsp();
    CHECK(rsp >= mapped_low && rsp < mapped_top);
    MEMORY_BASIC_INFORMATION guard{};
    CHECK(VirtualQuery(reinterpret_cast<void*>(mapped_low - 4096u), &guard, sizeof(guard)));
    CHECK(guard.State == MEM_RESERVE);
    const auto wrong_operation = operation == REXX_COMPILE_PARSE
        ? REXX_COMPILE_BYTECODE : REXX_COMPILE_PARSE;
    check_denied(permit, wrong_operation);
    if (last_permit[operation] != 0u) check_denied(last_permit[operation], operation);
    last_permit[operation] = active_permit = permit;
    active_operation = operation;

    if (probe_wrong_stack) {
        const size_t before = guidexos_rexx_test_allocation_attempts();
        std::thread contender([permit, operation] {
            const uintptr_t contender_rsp = read_rsp();
            CHECK(contender_rsp < mapped_low || contender_rsp >= mapped_top);
            check_denied(permit, operation);
            check_busy();
        });
        contender.join();
        ++concurrent_denials;
        CHECK(guidexos_rexx_test_allocation_attempts() == before);
    }
}
} // namespace shell
} // namespace kernel

extern "C" void rexx_qualification_allocation_observer()
{
    CHECK(read_rsp() >= mapped_low && read_rsp() < mapped_top);
    if (!probe_reentry || callback_denials >= 2u) return;
    if ((callback_denials == 0u && active_operation != REXX_COMPILE_PARSE) ||
        (callback_denials == 1u && active_operation != REXX_COMPILE_BYTECODE)) return;
    ++callback_denials;
    const size_t before = guidexos_rexx_test_allocation_attempts();
    check_denied(active_permit, active_operation);
    RexxParser parser{};
    CHECK(rexx_parser_init(&parser, nullptr) == REXX_PARSER_STATUS_RESOURCE_LIMIT);
    CHECK(rexx_parser_parse(&parser, nullptr) == REXX_PARSER_STATUS_RESOURCE_LIMIT);
    CHECK(rexx_compiler_compile(nullptr, nullptr, nullptr) == REXX_COMPILER_STATUS_RESOURCE_LIMIT);
    check_busy();
    CHECK(guidexos_rexx_test_allocation_attempts() == before);
}

extern "C" int32_t guidexos_rexx_vfs_open(const char*, uint8_t*) { return -1; }
extern "C" int64_t guidexos_rexx_vfs_size(uint8_t) { return -1; }
extern "C" int32_t guidexos_rexx_vfs_read(uint8_t, void*, uint32_t) { return -1; }
extern "C" int32_t guidexos_rexx_vfs_close(uint8_t) { return -1; }

int main()
{
    guidexos_rexx_test_fail_on(0u);
    check_denied(1u, REXX_COMPILE_PARSE);
    check_denied(2u, REXX_COMPILE_BYTECODE);
    check_denied(3u, REXX_COMPILE_DISPOSE_AST);
    CHECK(guidexos_rexx_test_allocation_attempts() == 0u && reserves == 0u);

    char owner = 0;
    CHECK(guidexos_rexx_invocation_try_acquire(&owner));
    check_busy();
    CHECK(reserves == 0u);
    CHECK(guidexos_rexx_invocation_release(&owner));

    probe_wrong_stack = probe_reentry = true;
    auto result = compile(kGoodSource);
    CHECK(result.parser_status == REXX_PARSER_STATUS_OK);
    CHECK(result.compiler_status == REXX_COMPILER_STATUS_OK && result.instruction_count > 0u);
    CHECK(concurrent_denials == 3u && callback_denials == 2u);
    check_denied(last_permit[REXX_COMPILE_PARSE], REXX_COMPILE_PARSE);
    check_denied(last_permit[REXX_COMPILE_BYTECODE], REXX_COMPILE_BYTECODE);
    probe_wrong_stack = probe_reentry = false;
    const size_t allocation_attempts = guidexos_rexx_test_allocation_attempts();
    std::puts("PASS guarded RSP, single-use permits, wrong stack, callback reentry, mutation and concurrency");

    size_t parser_failures = 0u;
    size_t compiler_failures = 0u;
    CHECK(allocation_attempts > 0u);
    for (size_t attempt = 1u; attempt <= allocation_attempts; ++attempt) {
        guidexos_rexx_test_fail_on(attempt);
        result = compile(kGoodSource);
        CHECK(result.instruction_count == 0u);
        if (result.parser_status == REXX_PARSER_STATUS_OK) {
            CHECK(result.compiler_status == REXX_COMPILER_STATUS_OUT_OF_MEMORY);
            ++compiler_failures;
        } else {
            CHECK(result.parser_status == REXX_PARSER_STATUS_OUT_OF_MEMORY);
            ++parser_failures;
        }
    }
    CHECK(parser_failures > 0u && compiler_failures > 0u);
    guidexos_rexx_test_fail_on(0u);
    CHECK(compile(kGoodSource).compiler_status == REXX_COMPILER_STATUS_OK);

    CHECK(compile("say ('unterminated").parser_status == REXX_PARSER_STATUS_LEXER_ERROR);
    CHECK(compile("if 1 then do\nsay 2\n").parser_status == REXX_PARSER_STATUS_SYNTAX_ERROR);
    const std::string deep_parens = "say " + std::string(140u, '(') +
        "1" + std::string(140u, ')') + "\n";
    CHECK(compile(deep_parens).parser_status == REXX_PARSER_STATUS_RESOURCE_LIMIT);
    std::string deep_ast = "say 1";
    for (size_t i = 0; i < 140u; ++i) deep_ast += "+1";
    result = compile(deep_ast);
    CHECK(result.parser_status == REXX_PARSER_STATUS_OK);
    CHECK(result.compiler_status == REXX_COMPILER_STATUS_RESOURCE_LIMIT);
    CHECK(compile(kGoodSource).compiler_status == REXX_COMPILER_STATUS_OK);

    fail_reserve = true;
    CHECK(rexx_qualification_compile(kGoodSource, sizeof(kGoodSource) - 1u, &result) ==
          RexxPrivateStackStatus::StackReservationFailure);
    CHECK(mapped_low == 0u && reserves == releases);
    fail_release = true;
    CHECK(rexx_qualification_compile(kGoodSource, sizeof(kGoodSource) - 1u, &result) ==
          RexxPrivateStackStatus::StackReleaseFailure);
    CHECK(mapped_low != 0u && reserves == releases + 1u);
    check_denied(last_permit[REXX_COMPILE_PARSE], REXX_COMPILE_PARSE);
    CHECK(compile(kGoodSource).compiler_status == REXX_COMPILER_STATUS_OK);
    std::printf("PASS RSP restoration, malformed input, depth limits, release/retry, and OOM sweep (%zu parser, %zu compiler)\n",
                parser_failures, compiler_failures);
}
