#include "kernel/shell.h"
#include "kernel/shell/rexx_shell_cmd.h"
#include "kernel/shell/rexx_alloc.h"
#include "kernel/vfs.h"
#include "rexx_cli.h"
#include "rexx_os_io.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern "C" int32_t guidexos_rexx_vfs_open(const char*, uint8_t*);
extern "C" int64_t guidexos_rexx_vfs_size(uint8_t);
extern "C" int32_t guidexos_rexx_vfs_read(uint8_t, void*, uint32_t);
extern "C" int32_t guidexos_rexx_vfs_close(uint8_t);

namespace {

static int s_failures;
static int s_version_calls;
static int s_vfs_open_calls;
static int s_vfs_read_calls;
static int s_vfs_close_calls;
static uint16_t s_vfs_open_flags;
static char s_vfs_open_path[kernel::vfs::VFS_MAX_PATH];
static kernel::vfs::Status s_vfs_open_status = kernel::vfs::VFS_OK;
static kernel::vfs::Status s_vfs_close_status = kernel::vfs::VFS_OK;
static int64_t s_vfs_size = 42;
static int32_t s_vfs_read_count = 2;
static char s_output[8192];
static size_t s_output_length;

static void check(bool condition, const char* label) {
    (void)label;
    if (condition) return;
    ++s_failures;
}

static bool contains(const char* haystack, size_t haystack_length,
                     const char* needle) {
    const size_t needle_length = strlen(needle);
    if (needle_length > haystack_length) return false;
    for (size_t start = 0u; start <= haystack_length - needle_length; ++start)
        if (memcmp(haystack + start, needle, needle_length) == 0) return true;
    return false;
}

static int host_write(void*, RexxOutputStream, const char* bytes, size_t length) {
    if (bytes == NULL || length > sizeof(s_output) - s_output_length) return 0;
    memcpy(s_output + s_output_length, bytes, length);
    s_output_length += length;
    return 1;
}

static int host_flush(void*, RexxOutputStream) { return 1; }

static void reset_output() {
    memset(s_output, 0, sizeof(s_output));
    s_output_length = 0u;
}

static int run_script(const char* path) {
    char program[] = "rexx";
    char* argv[] = { program, const_cast<char*>(path), NULL };
    RexxOutputHost host = {};
    host.write = host_write;
    host.flush = host_flush;
    host.max_stdout_bytes = sizeof(s_output);
    host.max_stderr_bytes = sizeof(s_output);
    return guide_rexx_main_with_address_dispatcher(
        2, argv, &host, NULL, NULL,
        kernel::shell::shell_rexx_address_dispatch, NULL);
}

} // namespace

namespace kernel {
namespace shell {

bool write_rexx_output(const char* bytes, size_t length) {
    return host_write(NULL, REXX_OUTPUT_STDOUT, bytes, length) != 0;
}

bool resolve_rexx_script_path(const char* path, char* output,
                              size_t output_size) {
    if (path == NULL || output == NULL || output_size == 0u) return false;
    const size_t length = strlen(path);
    if (path[0] == '/') {
        if (length >= output_size) return false;
        memcpy(output, path, length + 1u);
        return true;
    }
    static const char prefix[] = "/Documents/";
    if (sizeof(prefix) - 1u + length >= output_size) return false;
    memcpy(output, prefix, sizeof(prefix) - 1u);
    memcpy(output + sizeof(prefix) - 1u, path, length + 1u);
    return true;
}

bool write_rexx_kernel_version() {
    ++s_version_calls;
    return true;
}

} // namespace shell

namespace vfs {

uint8_t open(const char* path, uint16_t flags) {
    ++s_vfs_open_calls;
    s_vfs_open_flags = flags;
    const size_t length = strlen(path);
    if (length < sizeof(s_vfs_open_path)) memcpy(s_vfs_open_path, path, length + 1u);
    return s_vfs_open_status == VFS_OK ? 7u : 0xFFu;
}

Status last_open_status() { return s_vfs_open_status; }
Status close(uint8_t handle) {
    ++s_vfs_close_calls;
    return handle == 7u ? s_vfs_close_status : VFS_ERR_INVALID;
}
int32_t read(uint8_t handle, void* buffer, uint32_t requested) {
    ++s_vfs_read_calls;
    if (handle != 7u || buffer == NULL || requested == 0u) return -1;
    const int32_t count = s_vfs_read_count < static_cast<int32_t>(requested)
        ? s_vfs_read_count : static_cast<int32_t>(requested);
    memset(buffer, 'R', static_cast<size_t>(count));
    return count;
}
int64_t file_size(uint8_t handle) {
    return handle == 7u ? s_vfs_size : -1;
}

} // namespace vfs
} // namespace kernel

int main(int argc, char** argv) {
    static const char kernel[] = "KERNEL";
    static const char spaced[] = "  version  ";
    static const char mixed_case[] = "Version";
    static const char with_argument[] = "version extra";
    static const char with_tab[] = "version\t";
    static const char embedded_nul[] = { 'v', 'e', 'r', '\0', 's', 'i', 'o', 'n' };
    char overlong[256];
    memset(overlong, ' ', sizeof(overlong));
    memcpy(overlong, "version", 7u);

    s_version_calls = 0;
    check(kernel::shell::shell_rexx_address_dispatch(NULL, kernel, sizeof(kernel) - 1u,
                                      spaced, sizeof(spaced) - 1u) == 0,
          "ADDRESS KERNEL accepts exact lower-case version with ASCII spaces");
    check(s_version_calls == 1, "approved command invokes the dedicated version service once");
    check(kernel::shell::shell_rexx_address_dispatch(NULL, kernel, sizeof(kernel) - 1u,
                                      mixed_case, sizeof(mixed_case) - 1u) == 127,
          "mixed-case command is rejected with RC 127");
    check(kernel::shell::shell_rexx_address_dispatch(NULL, kernel, sizeof(kernel) - 1u,
                                      with_argument, sizeof(with_argument) - 1u) == 127,
          "argument-bearing command is rejected with RC 127");
    check(kernel::shell::shell_rexx_address_dispatch(NULL, kernel, sizeof(kernel) - 1u,
                                      with_tab, sizeof(with_tab) - 1u) == 127,
          "tab whitespace is rejected");
    check(kernel::shell::shell_rexx_address_dispatch(NULL, "SHELL", 5u,
                                      spaced, sizeof(spaced) - 1u) == 127,
          "unsupported environment is rejected");
    check(kernel::shell::shell_rexx_address_dispatch(NULL, kernel, sizeof(kernel) - 1u,
                                      embedded_nul, sizeof(embedded_nul)) == 127,
          "embedded-NUL command is rejected");
    check(kernel::shell::shell_rexx_address_dispatch(NULL, kernel, sizeof(kernel) - 1u,
                                      overlong, sizeof(overlong)) == 127,
          "overlong command is rejected");
    check(s_version_calls == 1, "rejected inputs have no version-service side effect");

    s_vfs_open_status = kernel::vfs::VFS_OK;
    uint8_t handle = 0u;
    check(guidexos_rexx_vfs_open("sample.rx", &handle) == 0 && handle == 7u,
          "VFS bridge opens a valid script read-only");
    check(strcmp(s_vfs_open_path, "/Documents/sample.rx") == 0,
          "VFS bridge resolves relative script paths through shell cwd semantics");
    check(s_vfs_open_flags == kernel::vfs::OPEN_READ,
          "VFS bridge requests OPEN_READ only");
    check(guidexos_rexx_vfs_size(handle) == 42,
          "VFS bridge returns the current VFS file size");
    char read_buffer[4] = {};
    check(guidexos_rexx_vfs_read(handle, read_buffer, sizeof(read_buffer)) == 2 &&
          read_buffer[0] == 'R' && read_buffer[1] == 'R',
          "VFS bridge preserves bounded short reads");
    check(guidexos_rexx_vfs_close(handle) == 0 && s_vfs_close_calls == 1,
          "VFS bridge closes its handle");
    s_vfs_open_status = kernel::vfs::VFS_ERR_NOT_FOUND;
    handle = 0u;
    check(guidexos_rexx_vfs_open("/Documents/missing.rx", &handle) == -1 && handle == 0xFFu,
          "VFS missing-file status uses the current last_open_status contract");
    s_vfs_open_status = kernel::vfs::VFS_ERR_TOO_MANY;
    check(guidexos_rexx_vfs_open("/Documents/busy.rx", &handle) == -2,
          "VFS non-not-found failures remain explicit");
    const int open_count_before_long_path = s_vfs_open_calls;
    char long_path[kernel::vfs::VFS_MAX_PATH + 1u];
    memset(long_path, 'p', sizeof(long_path) - 1u);
    long_path[sizeof(long_path) - 1u] = '\0';
    check(guidexos_rexx_vfs_open(long_path, &handle) == -2 &&
          s_vfs_open_calls == open_count_before_long_path,
          "VFS bridge rejects oversized paths before open");

    if (argc == 3) {
        reset_output();
        s_version_calls = 0;
        const int allowed_result = run_script(argv[1]);
        check(allowed_result == 0, "hosted CLI completes an approved ADDRESS script");
        check(s_version_calls == 1,
              "hosted CLI routes ADDRESS through the production policy callback");
        check(s_output_length == 2u && s_output[0] == '0' && s_output[1] == '\n',
              "approved ADDRESS command sets REXX RC to zero");

        reset_output();
        s_version_calls = 0;
        const int rejected_result = run_script(argv[2]);
        check(rejected_result == 0, "hosted CLI completes a rejected ADDRESS script");
        check(s_version_calls == 0,
              "rejected ADDRESS command never reaches the version service");
        check(s_output_length == 4u && memcmp(s_output, "127\n", 4u) == 0,
              "rejected ADDRESS command sets REXX RC to 127");
    } else {
        check(false, "runner supplies approved and rejected REXX fixtures");
    }

    char shell_line[] = "rexx sample.rx";
    int shell_exit = 0;
    reset_output();
    const kernel::shell::RexxShellTokenizeStatus shell_status =
        kernel::shell::shell_cmd_rexx_line(shell_line, &shell_exit);
    check(shell_status == kernel::shell::RexxShellTokenizeStatus::Success &&
          shell_exit == 127,
          "production shell command remains disabled until stack qualification");
    check(contains(s_output, s_output_length,
                   "execution disabled pending private-stack ABI qualification"),
          "disabled shell command explains the outstanding stack gate");
    check(guidexos_rexx_live_allocations() == 0u &&
          guidexos_rexx_live_bytes() == 0u,
          "shell argv allocation is released after the synchronous command");

    if (s_failures != 0) {
        return 1;
    }
    return 0;
}
