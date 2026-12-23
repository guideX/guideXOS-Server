#if defined(GXOS_ENABLE_S22R37_PROTECTED_ELF_DIAGNOSTIC) || defined(GXOS_PROTECTED_ELF_HOST_TEST)
#include "include/kernel/protected_elf_loader.h"
#include "include/kernel/physical_frame_owner.h"

namespace kernel { namespace protected_elf {
using namespace memory;

bool release_image(Image* image, const AddressSpacePlatform& platform) {
    if (!image) return false;
    if (!image->space.initialized) return true;
    return destroy_task_address_space(&image->space, platform) == AddressSpaceStatus::Ok;
}

static bool permissions(const TaskAddressSpace& space, const AddressSpacePlatform& p) {
    return verify_task_access(&space,kCode,UserAccess::Read,p)==AddressSpaceStatus::Ok &&
        verify_task_access(&space,kCode,UserAccess::Execute,p)==AddressSpaceStatus::Ok &&
        verify_task_access(&space,kCode,UserAccess::Write,p)==AddressSpaceStatus::AccessDenied &&
        verify_task_access(&space,kData,UserAccess::Write,p)==AddressSpaceStatus::Ok &&
        verify_task_access(&space,kData,UserAccess::Execute,p)==AddressSpaceStatus::AccessDenied &&
        verify_task_access(&space,kStack,UserAccess::Write,p)==AddressSpaceStatus::Ok &&
        verify_task_access(&space,kStack,UserAccess::Execute,p)==AddressSpaceStatus::AccessDenied &&
        verify_task_access(&space,kGuard,UserAccess::Read,p)!=AddressSpaceStatus::Ok;
}

bool map_image(Image* image, const uint8_t* bytes, size_t length,
               uint32_t taskId, uint64_t kernelCr3, const AddressSpacePlatform& p) {
    LoadPlan layout{};
    if (!image || image->space.initialized || !taskId ||
        plan(bytes,length,&layout)!=Error::Ok) return false;
    if (create_task_address_space(&image->space,taskId,kernelCr3,p)!=AddressSpaceStatus::Ok)
        return false;
    const FrameKind kinds[] = {FrameKind::TaskPrivateCode, FrameKind::TaskPrivateData,
                               FrameKind::TaskPrivateStack};
    const uint64_t addresses[] = {kCode,kData,kStack};
    const Segment segments[] = {layout.code,layout.data,Segment{}};
    uint64_t pending=0;
    unsigned index=0;
    for (;index<3;++index) {
        pending=0;
        if (allocate_task_frame(kinds[index],taskId,&pending)!=FrameStatus::Ok) break;
        uint8_t* dest=static_cast<uint8_t*>(task_frame_pointer(pending,kinds[index],taskId));
        if (!dest) break;
        for (size_t n=0;n<kPage;++n) dest[n]=0;
        for (uint64_t n=0;n<segments[index].fileBytes;++n)
            dest[n]=bytes[segments[index].offset+n];
        if (map_task_frame(&image->space,addresses[index],pending,p)!=AddressSpaceStatus::Ok) break;
        pending=0; // Ownership transferred to the address space.
    }
#if defined(GXOS_S22R51_NOTEPAD)
    // Private, zero-filled document and readback pages. The guard stays unmapped.
    if (index==3) {
        for (unsigned page=0;page<3;++page) {
            pending=0;
            if (allocate_task_frame(FrameKind::TaskPrivateData,taskId,&pending)!=FrameStatus::Ok) {
                index=0; break;
            }
            auto* dest=static_cast<uint8_t*>(task_frame_pointer(pending,FrameKind::TaskPrivateData,taskId));
            if (!dest) { index=0; break; }
            for (size_t n=0;n<kPage;++n) dest[n]=0;
            if (map_task_frame(&image->space,kCode+0x4000+page*kPage,pending,p)!=AddressSpaceStatus::Ok) {
                index=0; break;
            }
            pending=0;
        }
        if (pending) { (void)release_task_frame(pending,FrameKind::TaskPrivateData,taskId); pending=0; }
    }
#endif
    if (index==3 && permissions(image->space,p) &&
        verify_task_access(&image->space,layout.entry,UserAccess::Execute,p)==AddressSpaceStatus::Ok)
        return true;
    // A failed map leaves the pending frame unmapped and owned by this loader.
    if (pending) (void)release_task_frame(pending,kinds[index],taskId);
    (void)release_image(image,p);
    return false;
}
} }

#endif
