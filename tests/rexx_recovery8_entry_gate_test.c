#include "rexx_cli.h"
#include "rexx_os_io.h"
#include "rexx_output.h"
#include "kernel/shell/rexx_compile_owner.h"

#include <stdio.h>
#include <string.h>

static unsigned int callback_calls;
static unsigned int native_vfs_calls;
static unsigned int checks;
static unsigned int failures;

#define CHECK(condition, description) do { \
    ++checks; \
    if (!(condition)) { \
        ++failures; \
        fprintf(stderr, "FAIL: %s\n", description); \
    } \
} while (0)

static int test_output_write(void *context, RexxOutputStream stream,
                             const char *bytes, size_t length)
{
    (void)context;
    (void)stream;
    (void)bytes;
    (void)length;
    ++callback_calls;
    return 1;
}

static int test_output_flush(void *context, RexxOutputStream stream)
{
    (void)context;
    (void)stream;
    ++callback_calls;
    return 1;
}

static int32_t test_vm_output(void *context, const char *bytes, size_t length)
{
    (void)context;
    (void)bytes;
    (void)length;
    ++callback_calls;
    return 1;
}

static int32_t test_vm_command(void *context, const char *command,
                               size_t command_length)
{
    (void)context;
    (void)command;
    (void)command_length;
    ++callback_calls;
    return 0;
}

static RexxVMInputReadStatus test_input_reader(void *context,
                                               RexxVMInputLine *line)
{
    (void)context;
    (void)line;
    ++callback_calls;
    return REXX_VM_INPUT_READ_UNAVAILABLE;
}

static RexxVMOutputCapabilityReadStatus test_output_capability(
    void *context, RexxVMOutputCapability *capability)
{
    (void)context;
    (void)capability;
    ++callback_calls;
    return REXX_VM_OUTPUT_CAPABILITY_READ_UNSUPPORTED;
}

static RexxVMClockReadStatus test_clock(void *context,
                                       RexxVMClockReading *reading)
{
    (void)context;
    (void)reading;
    ++callback_calls;
    return REXX_VM_CLOCK_READ_UNAVAILABLE;
}

static int32_t test_address(void *context, const char *environment,
                            size_t environment_length, const char *command,
                            size_t command_length)
{
    (void)context;
    (void)environment;
    (void)environment_length;
    (void)command;
    (void)command_length;
    ++callback_calls;
    return 0;
}

static RexxVMByteStreamResolveStatus test_stream_resolve(
    void *context, int use_default, const unsigned char *name,
    size_t name_length, RexxVMByteStreamInfo *info)
{
    (void)context;
    (void)use_default;
    (void)name;
    (void)name_length;
    (void)info;
    ++callback_calls;
    return REXX_VM_BYTE_STREAM_RESOLVE_UNKNOWN;
}

static RexxVMByteStreamReadStatus test_stream_read(
    void *context, const void *identity, size_t requested,
    RexxVMByteStreamRead *read_result)
{
    (void)context;
    (void)identity;
    (void)requested;
    (void)read_result;
    ++callback_calls;
    return REXX_VM_BYTE_STREAM_READ_UNAVAILABLE;
}

static RexxOSIOStatus test_vfs_open(void *context, const char *path,
                                    void **out_handle)
{
    (void)context;
    (void)path;
    (void)out_handle;
    ++callback_calls;
    return REXX_OS_IO_NOT_FOUND;
}

static RexxOSIOStatus test_vfs_size(void *context, void *handle,
                                    uint64_t *out_size)
{
    (void)context;
    (void)handle;
    (void)out_size;
    ++callback_calls;
    return REXX_OS_IO_READ_FAILED;
}

static RexxOSIOStatus test_vfs_read(void *context, void *handle,
                                    void *buffer, uint32_t requested,
                                    uint32_t *out_read)
{
    (void)context;
    (void)handle;
    (void)buffer;
    (void)requested;
    (void)out_read;
    ++callback_calls;
    return REXX_OS_IO_READ_FAILED;
}

static RexxOSIOStatus test_vfs_close(void *context, void *handle)
{
    (void)context;
    (void)handle;
    ++callback_calls;
    return REXX_OS_IO_OK;
}

int32_t guidexos_rexx_vfs_open(const char *path, uint8_t *out_handle)
{
    (void)path;
    if (out_handle != NULL) *out_handle = UINT8_MAX;
    ++native_vfs_calls;
    return -1;
}

int64_t guidexos_rexx_vfs_size(uint8_t handle)
{
    (void)handle;
    ++native_vfs_calls;
    return -1;
}

int32_t guidexos_rexx_vfs_read(uint8_t handle, void *buffer,
                               uint32_t requested)
{
    (void)handle;
    (void)buffer;
    (void)requested;
    ++native_vfs_calls;
    return -1;
}

int32_t guidexos_rexx_vfs_close(uint8_t handle)
{
    (void)handle;
    ++native_vfs_calls;
    return -1;
}

int main(void)
{
    char *argv[] = { (char *)"rexx", (char *)"qualified.rx", NULL };
    RexxOutputHost output = { test_output_write, test_output_flush, NULL,
                              0u, 0u, NULL };
    RexxOutputContext output_context;
    RexxVMByteStreamProvider stream_provider;
    RexxOSVFSOperations vfs_operations;
    RexxVM vm;
    RexxBytecodeChunk chunk;
    RexxVMOutputCapability output_capability;
    RexxVMClockReading clock_reading;
    RexxVMByteStreamConditionStatus stream_status;
    RexxValue charin_result = REXX_VALUE_INIT;
    char *source = NULL;
    size_t source_size = 0u;
    RexxLexer lexer;
    RexxParser parser;
    RexxAstProgram ast;
    RexxAstProgram *parsed = &ast;
    RexxBytecodeChunk *compiled = &chunk;
    RexxCompilerError compiler_error;

    memset(&stream_provider, 0, sizeof(stream_provider));
    stream_provider.resolve = test_stream_resolve;
    stream_provider.read = test_stream_read;
    memset(&vfs_operations, 0, sizeof(vfs_operations));
    vfs_operations.open = test_vfs_open;
    vfs_operations.size = test_vfs_size;
    vfs_operations.read = test_vfs_read;
    vfs_operations.close = test_vfs_close;
    memset(&vm, 0, sizeof(vm));
    memset(&chunk, 0, sizeof(chunk));
    memset(&ast, 0, sizeof(ast));
    CHECK(rexx_lexer_init(&lexer, "say 1", 5u) == REXX_LEXER_STATUS_OK,
          "lexer initializes for direct parser test");
    CHECK(rexx_parser_init(&parser, &lexer) == REXX_PARSER_STATUS_RESOURCE_LIMIT,
          "direct parser initialization fails before lexing");
    CHECK(rexx_parser_parse(&parser, &parsed) == REXX_PARSER_STATUS_RESOURCE_LIMIT &&
              parsed == NULL && parser.error.status == REXX_PARSER_STATUS_RESOURCE_LIMIT &&
              parser.allocation_list == NULL,
          "direct parser entry fails closed before AST allocation");
    CHECK(rexx_compiler_compile(&ast, &compiled, &compiler_error) ==
              REXX_COMPILER_STATUS_RESOURCE_LIMIT && compiled == NULL &&
              compiler_error.status == REXX_COMPILER_STATUS_RESOURCE_LIMIT,
          "direct compiler entry fails closed without a chunk");
    size_t instruction_count = 42u;
    CHECK(rexx_parser_parse_owned(5u, &parser, &lexer, &parsed) ==
              REXX_PARSER_STATUS_RESOURCE_LIMIT && parsed == NULL &&
              parser.allocation_list == NULL,
          "guarded parser rejects a fabricated permit in the production profile");
    CHECK(rexx_compiler_compile_owned(6u, &ast, &instruction_count) ==
              REXX_COMPILER_STATUS_RESOURCE_LIMIT && instruction_count == 42u,
          "guarded compiler rejects a fabricated permit in the production profile");

    CHECK(guide_rexx_main(2, argv) == 127,
          "direct CLI entry returns RC 127");
    CHECK(guide_rexx_main_with_output(2, argv, &output) == 127,
          "output-host CLI entry returns RC 127");
    CHECK(guide_rexx_main_with_services(2, argv, &output, test_clock,
                                        NULL) == 127,
          "service CLI entry returns RC 127");
    CHECK(guide_rexx_main_with_address_dispatcher(
              2, argv, &output, test_clock, NULL, test_address, NULL) == 127,
          "custom ADDRESS CLI entry returns RC 127");
    CHECK(guide_rexx_main_with_stream_provider(
              2, argv, &output, test_clock, NULL, &stream_provider, NULL) == 127,
          "custom byte-stream CLI entry returns RC 127");
    CHECK(callback_calls == 0u,
          "rejected CLI entry points do not invoke supplied callbacks");

    CHECK(rexx_os_set_vfs_operations(&vfs_operations, NULL) ==
              REXX_OS_IO_BACKEND_UNAVAILABLE,
          "kernel profile rejects arbitrary VFS callback registration");
    CHECK(rexx_os_set_address_dispatcher(test_address, NULL) ==
              REXX_OS_IO_BACKEND_UNAVAILABLE,
          "kernel profile rejects arbitrary ADDRESS callback registration");
    CHECK(rexx_os_dispatch_address("KERNEL", 6u, "version", 7u) == 127,
          "unconfigured ADDRESS remains fail-closed with RC 127");
    CHECK(callback_calls == 0u,
          "rejected callback registrations are not invoked");
    rexx_output_init(&output_context, &output);
    CHECK(rexx_output_write(&output_context, REXX_OUTPUT_STDOUT, "x", 1u) == 0,
          "direct kernel output helper rejects a host writer callback");
    CHECK(rexx_output_flush(&output_context, REXX_OUTPUT_STDOUT) == 0,
          "direct kernel output helper rejects a host flush callback");
    CHECK(callback_calls == 0u,
          "direct output helper rejection invokes no host callbacks");

    CHECK(rexx_os_read_file_ex("qualified.rx", &source, &source_size) ==
              REXX_OS_IO_NOT_FOUND,
          "VFS read uses the fixed native backend after custom registration rejection");
    CHECK(source == NULL && source_size == 0u && native_vfs_calls == 1u,
          "native VFS target is the only file callback reached");

    CHECK(rexx_vm_init(&vm, 0u) == REXX_VM_STATUS_OK,
          "VM can be initialized for direct-execution gate check");
    rexx_vm_set_command_dispatcher(&vm, test_vm_command, NULL);
    rexx_vm_set_address_dispatcher(&vm, test_address, NULL);
    rexx_vm_set_output_writer(&vm, test_vm_output, NULL);
    rexx_vm_set_clock_reader(&vm, test_clock, NULL);
    CHECK(vm.command_dispatcher == NULL && vm.address_dispatcher == NULL &&
              vm.output_writer == NULL && vm.clock_reader == NULL,
          "void VM callback setters clear unqualified kernel callbacks");
    CHECK(rexx_vm_set_input_reader(&vm, test_input_reader, NULL) ==
              REXX_VM_STATUS_RESOURCE_LIMIT,
          "kernel profile rejects VM input callback registration");
    CHECK(rexx_vm_set_byte_stream_provider(&vm, &stream_provider, NULL) ==
              REXX_VM_STATUS_RESOURCE_LIMIT,
          "kernel profile rejects VM byte-stream callback registration");
    CHECK(rexx_vm_set_output_capability_reader(
              &vm, test_output_capability) == REXX_VM_STATUS_RESOURCE_LIMIT,
          "kernel profile rejects VM output-capability callback registration");

    /* The VM struct is public for hosted embeddings. Exercise direct callback
     * field injection too, so the helper APIs cannot invoke a provider even
     * when a caller bypasses the registration setters. */
    vm.command_dispatcher = test_vm_command;
    vm.address_dispatcher = test_address;
    vm.output_writer = test_vm_output;
    vm.output_capability_reader = test_output_capability;
    vm.clock_reader = test_clock;
    vm.input_reader = test_input_reader;
    vm.byte_stream_provider = stream_provider;
    callback_calls = 0u;
    CHECK(rexx_vm_clock_read_for_clause(&vm, &clock_reading) ==
              REXX_VM_STATUS_CLOCK_UNAVAILABLE,
          "direct clock helper reports unavailable without calling its provider");
    CHECK(rexx_vm_resolve_byte_stream_status(&vm, 1, NULL, 0u,
                                              &stream_status) ==
              REXX_VM_STATUS_OK && stream_status.valid != 0u &&
              stream_status.last_status ==
                  REXX_VM_STATUS_BYTE_STREAM_UNAVAILABLE,
          "direct byte-stream resolver reports unavailable without callback");
    CHECK(rexx_vm_charin(&vm, 1, NULL, 0u, 0, 0u, 0u,
                         &charin_result) ==
              REXX_VM_STATUS_BYTE_STREAM_UNAVAILABLE,
          "direct CHARIN helper is unavailable without provider calls");
    CHECK(rexx_vm_get_output_capability(&vm, &output_capability) ==
              REXX_VM_OUTPUT_CAPABILITY_QUERY_UNSUPPORTED,
          "direct output-capability query rejects provider callbacks");
    CHECK(rexx_vm_execute(&vm, &chunk) == REXX_VM_STATUS_RESOURCE_LIMIT,
          "direct VM execution API rejects the disabled kernel profile");
    CHECK(vm.execution_active == 0u &&
              vm.error.status == REXX_VM_STATUS_RESOURCE_LIMIT,
          "direct VM rejection does not enter execution or retain callbacks");
    CHECK(callback_calls == 0u,
          "direct VM and helper rejections do not invoke installed callbacks");
    rexx_value_clear(&charin_result);
    rexx_vm_free(&vm);

    if (failures != 0u) {
        fprintf(stderr, "RECOVERY8_ENTRY_GATE=FAIL checks=%u failures=%u\n",
                checks, failures);
        return 1;
    }
    printf("RECOVERY8_ENTRY_GATE=PASS checks=%u failures=0\n", checks);
    return 0;
}
