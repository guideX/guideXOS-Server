#include <cstdio>
#include <fstream>
#include <vector>
#include "../kernel/core/include/kernel/protected_elf_execution_contract.h"
using namespace kernel;
static int checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL line %d\n", __LINE__); } } while (0)
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), {});
    protected_elf::LoadPlan plan{};
    if (protected_elf::plan(bytes.data(), bytes.size(), &plan) != protected_elf::Error::Ok) return 2;
    const uint8_t* code = bytes.data() + plan.code.offset;
    CHECK(protected_elf::valid_guard_read_instruction(code));
    CHECK(!protected_elf::valid_guard_read_instruction(nullptr));
    uint8_t data[32]{}; data[0] = 42;
    CHECK(protected_elf::valid_fixture_result(data));
    data[16] = 1; CHECK(!protected_elf::valid_fixture_result(data));
    CHECK(!protected_elf::valid_fixture_result(nullptr));
    amd64_protected_task::UserExitFrame frame{};
    frame.rip = protected_elf::kCode + protected_elf::kExitInstructionOffset + 2;
    frame.cs = amd64_protected_task::kUserCodeSelector;
    frame.userSs = amd64_protected_task::kUserDataSelector;
    frame.userRsp = protected_elf::kStack + protected_elf::kPage - 16;
    frame.rflags = 0x202; frame.rax = 1;
    frame.rdi = amd64_protected_task::kExitRequestMagic;
    CHECK(protected_elf::valid_fixture_exit(frame, code, frame.userRsp));
    auto bad = frame; bad.cs = 8; CHECK(!protected_elf::valid_fixture_exit(bad, code, frame.userRsp));
    bad = frame; ++bad.rip; CHECK(!protected_elf::valid_fixture_exit(bad, code, frame.userRsp));
    bad = frame; bad.rflags |= 0x3000; CHECK(!protected_elf::valid_fixture_exit(bad, code, frame.userRsp));
    bad = frame; ++bad.userRsp; CHECK(!protected_elf::valid_fixture_exit(bad, code, frame.userRsp));
    bad = frame; ++bad.rdi; CHECK(!protected_elf::valid_fixture_exit(bad, code, frame.userRsp));
    CHECK(!protected_elf::valid_fixture_exit(frame, nullptr, frame.userRsp));
    std::printf("S22R38 execution contract: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
