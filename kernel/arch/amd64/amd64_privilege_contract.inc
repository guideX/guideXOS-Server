; AMD64 privilege contract values for NASM sources.
;
; These mirror kernel/core/include/kernel/amd64_protected_task_contract.h
; (shared with Main S22R28 14be308b and CPU Improvements 38693e65).
; scripts/test-amd64-privilege-foundation.ps1 compares every value here
; with the C++ header and fails on any difference. Do not edit one side only.

%define GXOS_KERNEL_CODE_SELECTOR   0x08
%define GXOS_KERNEL_DATA_SELECTOR   0x10
%define GXOS_USER_DATA_SELECTOR     0x1B
%define GXOS_USER_CODE_SELECTOR     0x23
%define GXOS_TSS_SELECTOR           0x28
%define GXOS_USER_RFLAGS            0x02
%define GXOS_TRANSITION_STACK_BYTES 16384
%define GXOS_LIFECYCLE_STACK_BYTES  16384
%define GXOS_USER_EXIT_FRAME_GPRS   15
%define GXOS_MSR_FS_BASE            0xC0000100
%define GXOS_MSR_GS_BASE            0xC0000101
