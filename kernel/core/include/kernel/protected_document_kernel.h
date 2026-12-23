#pragma once
#include "protected_document_abi.h"
#include "protected_document_vfs.h"
#include "protected_resource_service.h"
#include "protected_launch_policy.h"
#include "serial_debug.h"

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
    auto& service=kernel_service();
    Owner owner{caller.identity,caller.generation,grants};
    if (op==OpenOp && service.owned_count(owner)>=1) return TooMany;
    const int64_t result=dispatch(service,copy,owner,op,version,object,address,length,offset);
#if defined(GXOS_S22R51_NOTEPAD_QUALIFICATION)
    static bool probed=false;
    if (!probed && op==OpenOp && result>0) {
        probed=true;
        static const char traversal[]="/Documents/../NOTE.TXT";
        static const char alias[]="/Documents/NOTE~1.TXT";
        const bool denied=service.open(owner,traversal,sizeof(traversal)-1,Read)==Denied &&
            service.open(owner,alias,sizeof(alias)-1,Read)==Denied &&
            service.open({owner.id,owner.generation,0},"/Documents/NOTE.TXT",19,Read)==Denied &&
            service.read({owner.id+1,owner.generation,grants},result,0,nullptr,1)==BadHandle &&
            service.close(owner,0x1234)==BadHandle &&
            dispatch(service,copy,owner,OpenOp,Version,Read,1,19,0)==BadAddress &&
            dispatch(service,copy,owner,ReadOp,Version,result,1,513,0)==Invalid;
        serial::puts(denied ? "[S22R51R3] document-denials=PASS CPL=3\n" :
                              "[S22R51R3] document-denials=FAIL\n");
    }
#endif
    return result;
}
inline void close_task(uint32_t id,uint32_t generation) {
    kernel_service().close_owner({id,generation,0});
}
} }
