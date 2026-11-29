#include "../kernel/core/include/kernel/native_elf_layout.h"

#include <stdio.h>

using namespace kernel::native_elf::layout;

static unsigned int failures = 0;

static void expect(bool condition, const char* name)
{
    if (condition) {
        printf("PASS %s\n", name);
    } else {
        printf("FAIL %s\n", name);
        ++failures;
    }
}

int main()
{
    expect(valid_load_segment_alignment(0u, 0u, 0x200003u),
        "zero ELF p_align is accepted");
    expect(valid_load_segment_alignment(1u, 7u, 0x200003u),
        "unit ELF p_align is accepted");
    expect(valid_load_segment_alignment(0x1000u, 0x190u, 0x201190u),
        "page aligned ELF segment congruence is accepted");
    expect(!valid_load_segment_alignment(3u, 0u, 0u),
        "non power of two ELF p_align is rejected");
    expect(!valid_load_segment_alignment(0x1000u, 0u, 0x201190u),
        "mismatched ELF segment congruence is rejected");

    uintptr_t imageAddress = 0u;
    expect(calculate_runtime_image_address(0x656438u, 0x200000u,
        0x5000u, 0x5FFFu, 0x1000u, &imageAddress) &&
        imageAddress == 0x657000u &&
        ((imageAddress - 0x200000u) & 0xFFFu) == 0u,
        "runtime image placement aligns the ELF load bias");
    expect(calculate_runtime_image_address(0x310000u, 0x200008u,
        0x3000u, 0x3FFFu, 0x1000u, &imageAddress) &&
        ((imageAddress - 0x200008u) & 0xFFFu) == 0u,
        "alignment accounts for a non aligned virtual minimum");
    expect(!calculate_runtime_image_address(0x10008u, 0x200000u,
        0x3000u, 0x3000u, 0x1000u, &imageAddress),
        "insufficient alignment padding is rejected");
    expect(calculate_runtime_image_address(0x1000u, 0x2000u,
        0x100u, 0x10FFu, 0x1000u, &imageAddress),
        "negative ELF load bias can remain aligned");

    if (failures != 0u) {
        printf("%u native ELF layout checks failed\n", failures);
        return 1;
    }
    printf("native ELF layout checks passed\n");
    return 0;
}
