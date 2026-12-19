#include "rexx_compiler.h"
#include "rexx_lexer.h"
#include "rexx_parser.h"
#include <stdio.h>

int main(void)
{
    RexxLexer lexer;
    RexxParser parser;
    RexxAstProgram *program = NULL;
    RexxBytecodeChunk *chunk = NULL;
    RexxCompilerError error;
    const char source[] = "say 1";
    if (rexx_lexer_init(&lexer, source, sizeof(source) - 1u) != REXX_LEXER_STATUS_OK ||
        rexx_parser_init(&parser, &lexer) != REXX_PARSER_STATUS_OK ||
        rexx_parser_parse(&parser, &program) != REXX_PARSER_STATUS_OK) return 1;
    if (rexx_compiler_compile(program, &chunk, &error) != REXX_COMPILER_STATUS_OK) {
        rexx_parser_free_ast(program);
        return 2;
    }
    rexx_bytecode_chunk_free(chunk);
    rexx_parser_free_ast(program);
    puts("RECOVERY8R1_HOSTED_COMPILE=PASS");
    return 0;
}
