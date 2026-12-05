// Regression for --help with a long, valid argv[0].

#include "rexx_cli.h"

#include <stddef.h>
#include <string.h>

typedef struct UsageCapture {
    char bytes[4096];
    size_t length;
} UsageCapture;

static int capture_usage(void *opaque,
                         RexxOutputStream stream,
                         const char *bytes,
                         size_t length)
{
    UsageCapture *capture = (UsageCapture *)opaque;
    if (stream != REXX_OUTPUT_STDOUT ||
        length > sizeof(capture->bytes) - capture->length - 1u)
        return 0;
    memcpy(capture->bytes + capture->length, bytes, length);
    capture->length += length;
    capture->bytes[capture->length] = '\0';
    return 1;
}

int main(void)
{
    char program_name[640];
    char *argv[2];
    RexxOutputHost host = {0};
    UsageCapture capture = {{0}, 0u};
    size_t index;
    int result;

    for (index = 0u; index + 1u < sizeof(program_name); ++index)
        program_name[index] = 'x';
    program_name[sizeof(program_name) - 1u] = '\0';
    argv[0] = program_name;
    argv[1] = "--help";
    host.write = capture_usage;
    host.context = &capture;
    host.max_stdout_bytes = sizeof(capture.bytes);

    result = guide_rexx_main_with_output(2, argv, &host);
    if (result != 0 || capture.length <= 512u ||
        strstr(capture.bytes, " <script.rx> [arguments...]\n") == NULL ||
        strstr(capture.bytes, " --help\n") == NULL ||
        strstr(capture.bytes, " -- <script-path> [arguments...]\n") == NULL) {
        return 1;
    }
    return 0;
}
