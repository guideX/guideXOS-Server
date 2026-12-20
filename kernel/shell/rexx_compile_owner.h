#ifndef KERNEL_SHELL_REXX_COMPILE_OWNER_H
#define KERNEL_SHELL_REXX_COMPILE_OWNER_H

// Internal parser/compiler interface for the guarded stack. A permit is
// issued only by the fixed continuation and consumed before entering a body.
#include "../../rexx_compiler.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum RexxCompileOperation {
    REXX_COMPILE_PARSE = 1,
    REXX_COMPILE_BYTECODE,
    REXX_COMPILE_DISPOSE_AST
} RexxCompileOperation;

#if defined(GXOS_REXX_OWNERSHIP_TEST) || defined(GXOS_REXX_COMPILE_STACK_AUDIT)
typedef struct RexxQualificationResult {
    RexxParserStatus parser_status;
    RexxCompilerStatus compiler_status;
    size_t instruction_count;
} RexxQualificationResult;
#endif

int rexx_compile_consume_permit(uint64_t permit, RexxCompileOperation operation);

RexxParserStatus rexx_parser_parse_owned(uint64_t permit, RexxParser *parser,
                                        RexxLexer *lexer, RexxAstProgram **program);
int rexx_parser_dispose_owned(uint64_t permit, RexxParser *parser);

RexxCompilerStatus rexx_compiler_compile_owned(uint64_t permit,
                                              const RexxAstProgram *program,
                                              size_t *instruction_count);

#ifdef __cplusplus
}
#endif

#endif
