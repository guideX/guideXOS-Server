#include "kernel/amd64_protected_resource_syscall_contract.h"

using namespace kernel::amd64_protected_resource_syscall;

static int expect(bool value, int code)
{
    return value ? 0 : code;
}

int main()
{
    kernel::amd64_protected_task::UserExitFrame frame{};
    Request request{};

    frame.rax = kResourceOpen;
    frame.rdi = kAbiVersion;
    frame.rsi = kPacManManifestResourceId;
    if (int e = expect(decode_request(frame, &request) &&
                       request.number == kResourceOpen &&
                       request.version == kAbiVersion &&
                       request.object == kPacManManifestResourceId, 1)) return e;
    frame.rdi++;
    if (int e = expect(!decode_request(frame, &request), 2)) return e;
    if (int e = expect(!decode_request(frame, nullptr), 18)) return e;
    frame.rdi = kAbiVersion;
    frame.rsi = 0x0000000100000001ull;
    if (int e = expect(!decode_request(frame, &request), 24)) return e;

    frame = kernel::amd64_protected_task::UserExitFrame{};
    frame.rax = kResourceRead;
    frame.rdi = kAbiVersion;
    frame.rsi = 0x4758000000000001ull;
    frame.rdx = 0x00007F8000003F00ull;
    frame.rcx = 512u;
    if (int e = expect(decode_request(frame, &request) &&
                       request.userBuffer == frame.rdx && request.length == 512u, 3)) return e;
    frame.rcx = 513u;
    if (int e = expect(!decode_request(frame, &request), 4)) return e;
    frame.rcx = 0u;
    if (int e = expect(!decode_request(frame, &request), 5)) return e;
    frame.rcx = 16u;
    frame.rdx = 0u;
    if (int e = expect(!decode_request(frame, &request), 6)) return e;
    frame.rdx = 0x00007F8000003F00ull;
    frame.rdi = kAbiVersion + 1u;
    if (int e = expect(!decode_request(frame, &request), 19)) return e;
    frame.rdi = kAbiVersion;
    frame.rsi = 0u;
    if (int e = expect(!decode_request(frame, &request), 20)) return e;

    frame = kernel::amd64_protected_task::UserExitFrame{};
    frame.rax = kResourceClose;
    frame.rdi = kAbiVersion;
    frame.rsi = 0x4758000000000001ull;
    if (int e = expect(decode_request(frame, &request), 7)) return e;
    frame.rcx = 1u;
    if (int e = expect(!decode_request(frame, &request), 8)) return e;
    frame.rcx = 0u;
    frame.rsi = 0u;
    if (int e = expect(!decode_request(frame, &request), 21)) return e;

    // Legacy EXIT remains operation 1 and is not decoded as a service call.
    frame = kernel::amd64_protected_task::UserExitFrame{};
    frame.rax = kExit;
    frame.rdi = kernel::amd64_protected_task::kExitRequestMagic;
    if (int e = expect(kExit == 1u && !decode_request(frame, &request), 9)) return e;

    const uint64_t limit = kernel::amd64_protected_task::kUserCanonicalLimit;
    if (int e = expect(valid_user_range(0x00007F8000000FF0ull, 32u), 10)) return e;
    if (int e = expect(!valid_user_range(0u, 16u) &&
                       !valid_user_range(0xFFFF800000000000ull, 8u) &&
                       !valid_user_range(limit - 8u, 16u) &&
                       !valid_user_range(0x00007F8000001000ull, 0u), 11)) return e;
    if (int e = expect(!valid_user_range(0x00007F8000001000ull, UINT64_MAX), 22)) return e;
    if (int e = expect(user_mapping_allows(true, true, true, true, true, true), 12)) return e;
    if (int e = expect(!user_mapping_allows(true, false, true, true, true, false) &&
                       !user_mapping_allows(true, true, false, true, true, true) &&
                       !user_mapping_allows(true, true, true, false, true, false) &&
                       !user_mapping_allows(true, true, true, true, false, false) &&
                       !user_mapping_allows(false, true, true, true, true, false) &&
                       user_mapping_allows(true, true, false, true, true, false), 13)) return e;

    if (int e = expect(valid_entry_origin(0x23u, 0x1Bu, 0x00007F8000000010ull,
                                         0x00007F8000003FF0ull, 0x202u), 14)) return e;
    if (int e = expect(!valid_entry_origin(0x08u, 0x10u, 0x1000u, 0x2000u, 0x202u) &&
                       !valid_entry_origin(0x23u, 0x1Bu, 0x0000800000000000ull,
                                           0x00007F8000003FF0ull, 0x202u) &&
                       !valid_entry_origin(0x23u, 0x10u, 0x1000u, 0x2000u, 0x202u) &&
                       !valid_entry_origin(0x23u, 0x1Bu, 0x1000u, 0x2000u, 0x1202u) &&
                       !valid_entry_origin(0x23u, 0x1Bu, 0x1000u, 0x2000u, 0x002u), 15)) return e;

    if (int e = expect(valid_handle_owner(0x4758000000000001ull,
            0x4758000000000001ull, 0x523601u, 0x523601u, 11u, 11u, true), 16)) return e;
    if (int e = expect(!valid_handle_owner(0x4758000000000001ull,
            0x4758000000000001ull, 0x523601u, 0x523602u, 11u, 12u, true) &&
                       !valid_handle_owner(0x4758000000000001ull,
            0x4758000000000001ull, 0x523601u, 0x523601u, 11u, 12u, true) &&
                       !valid_handle_owner(0x4758000000000001ull,
            0x4758000000000002ull, 0x523601u, 0x523601u, 11u, 11u, true) &&
                       !valid_handle_owner(0x4758000000000001ull,
            0x4758000000000001ull, 0x523601u, 0x523601u, 11u, 11u, false) &&
                       !valid_handle_owner(0u, 0u, 0x523601u, 0x523601u, 11u, 11u, true) &&
                       !valid_handle_owner(0x1234u, 0x1234u, 0u, 0x523601u, 11u, 11u, true), 17)) return e;

    if (int e = expect(kPermissionDenied == -1 && kBadHandle == -9 &&
                       kBadAddress == -14 && kNotImplemented == -38 &&
                       kMaximumReadBytes == 512u, 23)) return e;

    frame = kernel::amd64_protected_task::UserExitFrame{};
    frame.rax = kDiagnosticWrite;
    frame.rdi = kAbiVersion;
    frame.rdx = 0x00007F8000001000ull;
    frame.rcx = kMaximumDiagnosticBytes;
    if (int e = expect(decode_request(frame, &request), 25)) return e;
    frame.rcx++;
    if (int e = expect(!decode_request(frame, &request), 26)) return e;
    frame.rcx = 1u;
    frame.rsi = 1u;
    if (int e = expect(!decode_request(frame, &request), 27)) return e;
    frame.rsi = 0u;
    frame.rdx = 0u;
    if (int e = expect(!decode_request(frame, &request), 28)) return e;
    if (int e = expect(handle_capacity_available(2u, 5u) &&
                       !handle_capacity_available(3u, 3u) &&
                       !handle_capacity_available(0u, 6u), 29)) return e;
    if (int e = expect(diagnostic_byte_allowed('A') &&
                       diagnostic_byte_allowed('\n') &&
                       !diagnostic_byte_allowed(0x1bu) &&
                       !diagnostic_byte_allowed(0u), 30)) return e;

    return 0;
}
