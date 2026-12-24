#pragma once

#include "calendar_time.h"

namespace stellar_calendar {

// The suffix is supplied by the application. The editable portion is 19 bytes.
struct DateEntry {
    bool open;
    bool replace;
    bool overflow;
    size_t length;
    char text[kTextCapacity];
    Status status;
};

inline void closeEntry(DateEntry& e) {
    e.open=false; e.replace=false; e.overflow=false; e.length=0; e.text[0]=0; e.status=Status::Ok;
}

inline void openEntry(DateEntry& e, const char* current) {
    closeEntry(e);
    e.open=true; e.replace=true;
    const char* source=current ? current : "2000-01-01 11:58:55 UTC";
    while (e.length<19 && source[e.length]) {
        e.text[e.length]=source[e.length]; ++e.length;
    }
    e.text[e.length]=0;
}

inline void selectAll(DateEntry& e) { if (e.open) e.replace=true; }

inline bool editEntry(DateEntry& e, int key) {
    if (!e.open) return false;
    if (key==8) {
        if (e.replace) e.length=0;
        else if (e.length) --e.length;
        e.replace=false; e.overflow=false; e.text[e.length]=0; e.status=Status::Ok;
        return true;
    }
    if (!((key>='0' && key<='9') || key=='-' || key==' ' || key==':')) return false;
    if (e.replace) { e.length=0; e.replace=false; e.overflow=false; }
    if (e.length>=19) { e.overflow=true; e.status=Status::InvalidText; return true; }
    e.text[e.length++]=static_cast<char>(key);
    e.text[e.length]=0; e.status=Status::Ok;
    return true;
}

inline Status entryToEt(DateEntry& e, const Table& table, double* et) {
    char canonical[kTextCapacity];
    if (e.overflow || e.length!=19) return e.status=Status::InvalidText;
    for (size_t i=0;i<19;++i) canonical[i]=e.text[i];
    canonical[19]=' '; canonical[20]='U'; canonical[21]='T'; canonical[22]='C'; canonical[23]=0;
    return e.status=utcToEt(table,canonical,23,et);
}

} // namespace stellar_calendar
