#pragma once
#include "Uefi.h"
namespace gx_pci_discovery {
// No protocol calls or allocations are permitted after the first exit attempt.
static inline EFI_STATUS exit_with_map(EFI_BOOT_SERVICES* bs,EFI_HANDLE image,
        EFI_MEMORY_DESCRIPTOR* map,UINTN capacity,UINTN* count,UINTN* descriptorSize) {
    if (!bs || !map || !capacity || !count || !descriptorSize) return EFI_INVALID_PARAMETER;
    for (unsigned attempt=0;attempt<8;++attempt) {
        UINTN bytes=capacity,key=0,stride=0; UINT32 version=0;
        EFI_STATUS status=bs->GetMemoryMap(&bytes,map,&key,&stride,&version);
        if (EFI_ERROR(status)) return status;
        if (stride<sizeof(EFI_MEMORY_DESCRIPTOR) || bytes>capacity || bytes%stride)
            return EFI_INVALID_PARAMETER;
        status=bs->ExitBootServices(image,key);
        if (status==EFI_SUCCESS) { *descriptorSize=stride; *count=bytes/stride; return status; }
        if (status!=EFI_INVALID_PARAMETER) return status;
    }
    return EFI_INVALID_PARAMETER;
}
}
