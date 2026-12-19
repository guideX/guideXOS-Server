#define GXOS_S22R39_SERVICE_FIXTURE
#define GXOS_ENABLE_S22R38_PROTECTED_EXECUTION_DIAGNOSTIC
#include "../kernel/core/include/kernel/protected_elf_execution_contract.h"
#include <cstdio>
#include <vector>
#include <fstream>

int main(int argc, char** argv)
{
    if (argc != 2) return 1;
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)),
                               std::istreambuf_iterator<char>());
    using namespace kernel::protected_elf;
    LoadPlan plan{};
    if (bytes.size() != kFileBytes ||
        kernel::protected_elf::plan(bytes.data(), bytes.size(), &plan) != Error::Ok)
        return 2;
    const auto* code = bytes.data() + plan.code.offset;
    if (plan.code.fileBytes <= kExitInstructionOffset + 1u ||
        !valid_guard_read_instruction(code) ||
        code[kExitInstructionOffset] != 0xcdu || code[kExitInstructionOffset + 1u] != 0x80u ||
        plan.data.address != kData || plan.data.memoryBytes < 0x124u)
        return 3;
    std::puts("PASS: S22R39 fixed ELF layout and instruction contracts");
    return 0;
}
