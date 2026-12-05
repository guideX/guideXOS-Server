#include <Uefi.h>
#include "elf.h"
#include "uefi_shim.h"

EFI_STATUS LoadElf(
    EFI_SYSTEM_TABLE* SystemTable,
    EFI_FILE_PROTOCOL* KernelFile,
    UINT64* kernelBase,
    UINT64* kernelEntryOffset,
    UINT64* outKernelTotalSizeBytes,
    UINT64* outMinLoadVaddr
)
{
    EFI_STATUS status;

    // --- 1. Read ELF header ---
    Elf64_Ehdr ehdr;
    UINTN readSize = sizeof(ehdr);

    status = KernelFile->SetPosition(KernelFile, 0);
    if (EFI_ERROR(status)) {
        Print((CONST CHAR16*)L"ELF: Failed to seek to start: %r\n", status);
        return status;
    }

    status = KernelFile->Read(KernelFile, &readSize, &ehdr);
    if (EFI_ERROR(status) || readSize != sizeof(ehdr)) {
        Print((CONST CHAR16*)L"ELF: Failed to read ELF header\n");
        return EFI_LOAD_ERROR;
    }

    // Basic ELF sanity checks (64-bit, etc.)
    if (ehdr.e_ident[0] != 0x7F ||
        ehdr.e_ident[1] != 'E'  ||
        ehdr.e_ident[2] != 'L'  ||
        ehdr.e_ident[3] != 'F') {
        Print((CONST CHAR16*)L"ELF: Not an ELF file\n");
        return EFI_LOAD_ERROR;
    }

    if (ehdr.e_ident[4] != 2) { // EI_CLASS == ELFCLASS64
        Print((CONST CHAR16*)L"ELF: Not ELF64\n");
        return EFI_LOAD_ERROR;
    }

    if (ehdr.e_phoff == 0 || ehdr.e_phnum == 0) {
        Print((CONST CHAR16*)L"ELF: No program headers\n");
        return EFI_LOAD_ERROR;
    }

    // --- 2. Read program headers ---
    UINTN phTableSize = (UINTN)ehdr.e_phnum * ehdr.e_phentsize;
    Elf64_Phdr* phdrs = (Elf64_Phdr*)LocalAllocatePool(SystemTable, phTableSize);
    if (!phdrs) {
        Print((CONST CHAR16*)L"ELF: Failed to allocate program header table\n");
        return EFI_OUT_OF_RESOURCES;
    }

    status = KernelFile->SetPosition(KernelFile, ehdr.e_phoff);
    if (EFI_ERROR(status)) {
        Print((CONST CHAR16*)L"ELF: Failed to seek to program headers: %r\n", status);
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return status;
    }

    readSize = phTableSize;
    status = KernelFile->Read(KernelFile, &readSize, phdrs);
    if (EFI_ERROR(status) || readSize != phTableSize) {
        Print((CONST CHAR16*)L"ELF: Failed to read program header\n");
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_LOAD_ERROR;
    }

    // --- 3. Find min/max vaddr to determine total image span ---
    UINT64 minLoadVaddr = (UINT64)-1;
    UINT64 maxLoadVaddr = 0;

    for (UINT16 i = 0; i < ehdr.e_phnum; ++i) {
        Elf64_Phdr* ph = (Elf64_Phdr*)((UINT8*)phdrs + i * ehdr.e_phentsize);

        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) {
            continue;
        }

        if (ph->p_vaddr < minLoadVaddr) {
            minLoadVaddr = ph->p_vaddr;
        }

        UINT64 segEnd = ph->p_vaddr + ph->p_memsz;
        if (segEnd > maxLoadVaddr) {
            maxLoadVaddr = segEnd;
        }
    }

    if (minLoadVaddr == (UINT64)-1 || maxLoadVaddr == 0) {
        Print((CONST CHAR16*)L"ELF: No usable PT_LOAD segments\n");
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_LOAD_ERROR;
    }

    UINT64 totalSize = maxLoadVaddr - minLoadVaddr;

    Print((CONST CHAR16*)L"ELF: vaddr range 0x%lx - 0x%lx (size 0x%lx)\n", 
          minLoadVaddr, maxLoadVaddr, totalSize);

    // --- 4. Allocate contiguous physical memory ---
    // The kernel's statically linked xHCI DMA rings are addressed as offsets
    // from KernelPhysicalBase. Keep that base 64 KiB aligned so their loaded
    // physical ranges preserve the boundary-safe layout checked by xHCI.
    static constexpr UINT64 kKernelPhysicalAlignment = 0x10000u;
    static constexpr UINTN kAlignmentPages =
        (UINTN)(kKernelPhysicalAlignment / EFI_PAGE_SIZE);
    static constexpr UINTN kExtraAlignmentPages = kAlignmentPages - 1u;
    const UINT64 maxUint64 = ~(UINT64)0;
    if (totalSize > maxUint64 - (EFI_PAGE_SIZE - 1u)) {
        Print((CONST CHAR16*)L"ELF: Kernel image size overflows page rounding\n");
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_LOAD_ERROR;
    }

    const UINT64 requiredPages64 =
        (totalSize + EFI_PAGE_SIZE - 1u) / EFI_PAGE_SIZE;
    const UINTN maxPages = (UINTN)-1;
    if (requiredPages64 == 0u ||
        requiredPages64 > (UINT64)(maxPages - kExtraAlignmentPages)) {
        Print((CONST CHAR16*)L"ELF: Kernel image page count is too large\n");
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_OUT_OF_RESOURCES;
    }

    const UINTN numPages = (UINTN)requiredPages64;
    const UINTN allocationPages = numPages + kExtraAlignmentPages;
    EFI_PHYSICAL_ADDRESS allocationBase = 0;

    status = SystemTable->BootServices->AllocatePages(
        AllocateAnyPages,
        EfiLoaderData,
        allocationPages,
        &allocationBase
    );
    if (EFI_ERROR(status)) {
        Print((CONST CHAR16*)L"ELF: AllocatePages failed: %r\n", status);
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return status;
    }

    if (allocationBase > maxUint64 - (kKernelPhysicalAlignment - 1u)) {
        SystemTable->BootServices->FreePages(allocationBase, allocationPages);
        Print((CONST CHAR16*)L"ELF: Kernel physical base alignment overflows\n");
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_OUT_OF_RESOURCES;
    }

    const EFI_PHYSICAL_ADDRESS physBase =
        (allocationBase + kKernelPhysicalAlignment - 1u) &
        ~(EFI_PHYSICAL_ADDRESS)(kKernelPhysicalAlignment - 1u);
    const EFI_PHYSICAL_ADDRESS alignmentOffset = physBase - allocationBase;
    if (physBase < allocationBase ||
        alignmentOffset >
            (EFI_PHYSICAL_ADDRESS)kExtraAlignmentPages * EFI_PAGE_SIZE) {
        SystemTable->BootServices->FreePages(allocationBase, allocationPages);
        Print((CONST CHAR16*)L"ELF: Kernel physical base alignment exceeds reserved pages\n");
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_OUT_OF_RESOURCES;
    }

    UINT8* basePtr = (UINT8*)(UINTN)physBase;

    // Zero the entire region first (handles gaps and BSS)
    SetMem(basePtr, (UINTN)totalSize, 0);

    Print((CONST CHAR16*)L"ELF: Allocated %u pages at 0x%lx; aligned kernel base 0x%lx\n",
          (UINT32)allocationPages, allocationBase, physBase);

    // --- 5. Load each PT_LOAD segment at its relative offset ---
    for (UINT16 i = 0; i < ehdr.e_phnum; ++i) {
        Elf64_Phdr* ph = (Elf64_Phdr*)((UINT8*)phdrs + i * ehdr.e_phentsize);

        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) {
            continue;
        }

        UINT64 relativeOffset = ph->p_vaddr - minLoadVaddr;
        UINT8* segDest = basePtr + relativeOffset;

        Print((CONST CHAR16*)L"ELF: Loading seg %u: vaddr=0x%lx -> phys=0x%lx (filesz=0x%lx)\n",
              (UINT32)i, ph->p_vaddr, (UINT64)(UINTN)segDest, ph->p_filesz);

        if (ph->p_filesz > 0) {
            status = KernelFile->SetPosition(KernelFile, ph->p_offset);
            if (EFI_ERROR(status)) {
                Print((CONST CHAR16*)L"ELF: Failed to seek to segment %u: %r\n", i, status);
                LocalFreePool(SystemTable, phdrs, phTableSize);
                return status;
            }

            UINTN segRead = (UINTN)ph->p_filesz;
            status = KernelFile->Read(KernelFile, &segRead, segDest);
            if (EFI_ERROR(status) || segRead != ph->p_filesz) {
                Print((CONST CHAR16*)L"ELF: Failed to read segment %u\n", i);
                LocalFreePool(SystemTable, phdrs, phTableSize);
                return EFI_LOAD_ERROR;
            }
        }
    }

    // --- 6. Compute entry offset ---
    UINT64 entryOffset = ehdr.e_entry - minLoadVaddr;

    // Validate entry point
    bool entryValid = false;
    for (UINT16 i = 0; i < ehdr.e_phnum; ++i) {
        Elf64_Phdr* ph = (Elf64_Phdr*)((UINT8*)phdrs + i * ehdr.e_phentsize);
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;
        if (ehdr.e_entry >= ph->p_vaddr && ehdr.e_entry < ph->p_vaddr + ph->p_memsz) {
            entryValid = true;
            Print((CONST CHAR16*)L"ELF: Entry point in segment %u (vaddr 0x%lx)\n", (UINT32)i, ph->p_vaddr);
            break;
        }
    }
    if (!entryValid) {
        Print((CONST CHAR16*)L"ELF: WARNING - Entry point 0x%lx not in any PT_LOAD segment!\n", ehdr.e_entry);
    }

    if (entryOffset >= totalSize) {
        Print((CONST CHAR16*)L"ELF: ERROR - Entry offset 0x%lx exceeds total size 0x%lx\n",
              entryOffset, totalSize);
        LocalFreePool(SystemTable, phdrs, phTableSize);
        return EFI_LOAD_ERROR;
    }

    Print((CONST CHAR16*)L"ELF: Entry vaddr=0x%lx, offset=0x%lx, physEntry=0x%lx\n",
          ehdr.e_entry, entryOffset, physBase + entryOffset);

    *kernelBase        = (UINT64)physBase;
    *kernelEntryOffset = entryOffset;
    if (outKernelTotalSizeBytes) {
        *outKernelTotalSizeBytes = totalSize;
    }
    if (outMinLoadVaddr) {
        *outMinLoadVaddr = minLoadVaddr;
    }

    LocalFreePool(SystemTable, phdrs, phTableSize);
    return EFI_SUCCESS;
}

