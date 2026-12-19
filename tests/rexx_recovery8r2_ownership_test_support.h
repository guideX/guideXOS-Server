#ifndef TESTS_REXX_RECOVERY8R2_OWNERSHIP_TEST_SUPPORT_H
#define TESTS_REXX_RECOVERY8R2_OWNERSHIP_TEST_SUPPORT_H

#if !defined(GXOS_REXX_OWNERSHIP_TEST) || !defined(GXOS_BARE_METAL) || \
    !defined(GXOS_REXX_INTEGRATION) || !defined(GXOS_REXX_RECOVERY7_GUARDED_STACK)
#error "This interface is for the isolated guarded-stack qualification harness"
#endif

#include "../kernel/shell/rexx_compile_owner.h"
#include "../kernel/shell/rexx_private_stack.h"

namespace kernel {
namespace shell {

struct RexxQualificationResult {
    RexxParserStatus parser_status;
    RexxCompilerStatus compiler_status;
    size_t instruction_count;
};

RexxPrivateStackStatus rexx_qualification_compile(
    const char* source, size_t length, RexxQualificationResult* result);

// Test executable only. Production has no permit issuance or observation path.
void rexx_qualification_observe_permit(uint64_t permit, RexxCompileOperation operation);

} // namespace shell
} // namespace kernel
#endif
