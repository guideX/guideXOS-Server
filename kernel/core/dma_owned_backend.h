#pragma once
#include "dma_owned_pages.h"

namespace kernel { namespace dma_authority {
// Wrap a future hardware backend with the same ownership ledger used by
// allocation. The wrapped backend must return Complete only after installation
// is effective, and remove must return true only after hardware invalidation.
// Neither this adapter nor the ledger supplies isolation evidence.
class OwnedBackend {
    OwnedPages& pages_;
    const Backend& hardware_;
    static OwnedBackend& self(void* p) { return *static_cast<OwnedBackend*>(p); }
    static bool observe(void* p,uint16_t s,uint8_t b,uint8_t d,uint8_t f,Identity& id,unsigned& w) {
        auto& a=self(p); return a.hardware_.observe && a.hardware_.observe(a.hardware_.context,s,b,d,f,id,w);
    }
    static bool isolation(void* p,const Identity& id) {
        auto& a=self(p); return a.hardware_.isolation_ready && a.hardware_.isolation_ready(a.hardware_.context,id);
    }
    static bool ready(void* p,const Identity& id) {
        auto& a=self(p); return a.hardware_.ready_to_enable && a.hardware_.ready_to_enable(a.hardware_.context,id);
    }
    static Install install(void* p,const Identity& id,const Buffer& b) {
        auto& a=self(p); OwnedPages::Token t{};
        if (!a.hardware_.install || !a.pages_.pin(b,t)) return Install::FailedClean;
        const Install result=a.hardware_.install(a.hardware_.context,id,b);
        if (result==Install::FailedClean) {
            // FailedClean guarantees no permission was installed.
            if (!a.pages_.unpin_after_invalidation(t)) { a.pages_.quarantine(t); return Install::Partial; }
        } else if (result!=Install::Complete) a.pages_.quarantine(t);
        return result;
    }
    static bool drain(void* p,const Identity& id) {
        auto& a=self(p); return a.hardware_.drain && a.hardware_.drain(a.hardware_.context,id);
    }
    static bool remove(void* p,const Identity& id,const Buffer& b) {
        auto& a=self(p); OwnedPages::Token t{};
        if (!a.pages_.pinned(b,t)) return false;
        if (!a.hardware_.remove || !a.hardware_.remove(a.hardware_.context,id,b)) {
            a.pages_.quarantine(t); return false;
        }
        if (!a.pages_.unpin_after_invalidation(t)) { a.pages_.quarantine(t); return false; }
        return true;
    }
public:
    Backend backend;
    constexpr OwnedBackend(OwnedPages& pages,const Backend& hardware)
        : pages_(pages),hardware_(hardware),backend{this,observe,isolation,ready,install,drain,remove} {}
    OwnedBackend(const OwnedBackend&)=delete;
    OwnedBackend& operator=(const OwnedBackend&)=delete;
};
} }
