#pragma once
#include "protected_document_abi.h"
#include "protected_document_vfs.h"
#include "protected_resource_service.h"
#include "protected_launch_policy.h"

namespace kernel { namespace protected_document {
// Kernel-only adapter. Call only from the authenticated CPL3 service gate.
// The caller and grant bits must be obtained from the current task descriptor.
struct UserCopy {
    const protected_resource_service::Caller& caller;
    bool from_user(uint64_t a,void* p,uint32_t n) {
        return protected_resource_service::copy_from_user(caller,a,p,n);
    }
    bool to_user(uint64_t a,const void* p,uint32_t n) {
        return protected_resource_service::copy_to_user(caller,a,p,n);
    }
};
inline Service<VfsDocuments>& kernel_service() {
    static VfsDocuments files;
    static Service<VfsDocuments> service(files);
    return service;
}
inline int64_t dispatch_kernel(const protected_resource_service::Caller& caller,
    uint64_t op,uint64_t version,uint64_t object,uint64_t address,
    uint64_t length,uint64_t offset) {
    if (caller.capability!=protected_resource_service::Capability::S22R51Notepad)
        return Denied;
    uint32_t grants=0;
    if (caller.grants & protected_launch::DocumentRead) grants|=Read;
    if (caller.grants & protected_launch::DocumentWrite) grants|=Write;
    UserCopy copy{caller};
    return dispatch(kernel_service(),copy,{caller.identity,caller.generation,grants},
                    op,version,object,address,length,offset);
}
inline void close_task(uint32_t id,uint32_t generation) {
    kernel_service().close_owner({id,generation,0});
}
} }
