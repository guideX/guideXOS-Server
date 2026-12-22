#pragma once
#include "protected_document_service.h"

namespace kernel { namespace protected_document {
// Storage adapter contract: create_exclusive, write, sync and close report
// errors; rename never overwrites. A failed rename leaves the source intact.
// A backup is retained if restoration fails. FAT does not provide atomic
// replacement or power-loss guarantees.
template<class Files> class Replacement {
    Files& f_;
public:
    explicit Replacement(Files& f):f_(f) {}
    bool replace(const char*, const uint8_t* data, uint32_t n) {
        static const char target[]="/Documents/NOTE.TXT";
        static const char temp[]="/Documents/NOTE.NEW";
        static const char backup[]="/Documents/NOTE.BAK";
        if (n>MaxBytes || (n && !data) || !f_.trusted() ||
            f_.exists(temp) || f_.exists(backup)) return false;
        int h=f_.create_exclusive(temp);
        if (h<0) return false;
        bool ok=true;
        uint32_t pos=0;
        while (pos<n) {
            uint32_t chunk=n-pos>Transfer ? Transfer : n-pos;
            int64_t r=f_.write(h,data+pos,chunk);
            if (r!=chunk) { ok=false; break; }
            pos+=chunk;
        }
        if (ok) ok=f_.sync(h);
        if (!f_.close(h)) ok=false;
        // Check the staged bytes and length before touching the old document.
        if (ok) {
            h=f_.open_read(temp);
            if (h<0) ok=false;
            else {
                uint8_t buf[Transfer];
                pos=0;
                while (ok && pos<n) {
                    uint32_t chunk=n-pos>Transfer ? Transfer : n-pos;
                    int64_t r=f_.read(h,buf,chunk);
                    if (r!=chunk) { ok=false; break; }
                    for (uint32_t i=0;i<chunk;++i) if (buf[i]!=data[pos+i]) ok=false;
                    pos+=chunk;
                }
                if (ok && f_.read(h,buf,1)!=0) ok=false;
                if (!f_.close(h)) ok=false;
            }
        }
        if (!ok) { f_.remove(temp); return false; }
        bool old=f_.exists(target);
        if (old && !f_.rename(target,backup)) { f_.remove(temp); return false; }
        if (!f_.rename(temp,target)) {
            if (old) f_.rename(backup,target);
            f_.remove(temp); return false;
        }
        // Flush the installed file. If this fails, attempt restoration and
        // preserve the backup if any rollback operation fails.
        h=f_.open_read(target);
        ok=h>=0;
        if (h>=0) {
            ok=f_.sync(h);
            if (!f_.close(h)) ok=false;
        }
        if (!ok) {
            if (f_.rename(target,temp)) {
                if (old) f_.rename(backup,target);
                f_.remove(temp);
            }
            return false;
        }
        if (old) f_.remove(backup); // A retained backup does not invalidate the save.
        return true;
    }
};
} }
