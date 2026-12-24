#pragma once

#include <stddef.h>
#include <stdint.h>

namespace stellar_calendar {

// Days are relative to 2000-01-01. Offsets take effect at UTC midnight.
struct Transition { int32_t day; int32_t taiMinusUtc; };

} // namespace stellar_calendar

#include "calendar_transitions.h"

namespace stellar_calendar {

constexpr size_t kTextCapacity = 24; // 23 characters plus NUL
constexpr size_t kTransitionCount = sizeof(kTransitions) / sizeof(kTransitions[0]);
enum class Status { Ok, InvalidText, InvalidDate, InvalidTime, InvalidLeap,
                    OutsideUtc, InvalidTable, InvalidEpoch };

struct Table { const Transition* entries; size_t count; bool valid; };

inline bool leapYear(int y) {
    return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
}

inline int monthDays(int y, int m) {
    static const int lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m < 1 || m > 12) return 0;
    return lengths[m-1] + (m == 2 && leapYear(y) ? 1 : 0);
}

// Called only for validated dates in the bounded 1972..2027 interval.
inline int32_t dayNumber(int y, int m, int d) {
    int32_t n = 0;
    if (y >= 2000) {
        for (int year=2000; year<y; ++year) n += leapYear(year) ? 366 : 365;
    } else {
        for (int year=y; year<2000; ++year) n -= leapYear(year) ? 366 : 365;
    }
    for (int month=1; month<m; ++month) n += monthDays(y,month);
    return n + d - 1;
}

inline Table validateTable(const Transition* entries, size_t count) {
    Table t = {entries, count, false};
    if (!entries || count != kTransitionCount ||
        entries[0].day != dayNumber(1972,1,1) || entries[0].taiMinusUtc != 10)
        return t;
    for (size_t i=1; i<count; ++i) {
        if (entries[i].day <= entries[i-1].day ||
            entries[i].day >= dayNumber(2027,1,1) ||
            entries[i].taiMinusUtc != entries[i-1].taiMinusUtc + 1) return t;
    }
    if (entries[count-1].day != dayNumber(2017,1,1) ||
        entries[count-1].taiMinusUtc != 37) return t;
    t.valid = true;
    return t;
}

inline Table builtInTable() { return validateTable(kTransitions, kTransitionCount); }

// NAIF DELTET model. Reduce to [-pi/2,pi/2] and evaluate a degree-17
// Taylor polynomial. The next term is below 4.4e-14 on this interval.
inline double boundedSin(double x) {
    constexpr double pi = 3.14159265358979323846;
    constexpr double tau = 2.0*pi;
    const int turns = static_cast<int>(x/tau + (x >= 0 ? 0.5 : -0.5));
    x -= static_cast<double>(turns)*tau;
    if (x > pi/2) x = pi-x;
    else if (x < -pi/2) x = -pi-x;
    const double z=x*x;
    double p=1.0/355687428096000.0;
    p=-1.0/1307674368000.0 + z*p;
    p=1.0/6227020800.0 + z*p;
    p=-1.0/39916800.0 + z*p;
    p=1.0/362880.0 + z*p;
    p=-1.0/5040.0 + z*p;
    p=1.0/120.0 + z*p;
    p=-1.0/6.0 + z*p;
    return x*(1.0 + z*p);
}

inline double tdbMinusTt(double et) {
    const double m = 6.239996 + 1.99096871e-7 * et;
    return 0.001657 * boundedSin(m + 0.01671 * boundedSin(m));
}

inline int digits(const char* s, size_t n) {
    int value=0;
    for (size_t i=0; i<n; ++i) {
        if (s[i] < '0' || s[i] > '9') return -1;
        value=value*10+(s[i]-'0');
    }
    return value;
}

inline int64_t transitionUniform(const Transition& t) {
    return static_cast<int64_t>(t.day)*86400 - 43200;
}

// Input length is explicit and must be exactly the canonical format length.
// Output remains unchanged on failure.
inline Status utcToEt(const Table& table, const char* s, size_t length, double* result) {
    if (!table.valid || !table.entries) return Status::InvalidTable;
    if (!s || !result || length != kTextCapacity-1 ||
        s[4]!='-' || s[7]!='-' || s[10]!=' ' || s[13]!=':' || s[16]!=':' ||
        s[19]!=' ' || s[20]!='U' || s[21]!='T' || s[22]!='C') return Status::InvalidText;
    const int y=digits(s,4), m=digits(s+5,2), d=digits(s+8,2);
    const int h=digits(s+11,2), min=digits(s+14,2), sec=digits(s+17,2);
    if (y<0 || m<0 || d<0 || h<0 || min<0 || sec<0) return Status::InvalidText;
    if (m<1 || m>12 || d<1 || d>monthDays(y,m)) return Status::InvalidDate;
    if (h>23 || min>59 || sec>60) return Status::InvalidTime;
    if (y<1972 || y>=2027) return Status::OutsideUtc;
    const int32_t day=dayNumber(y,m,d);
    int offset=table.entries[0].taiMinusUtc;
    for (size_t i=1; i<table.count && table.entries[i].day<=day; ++i)
        offset=table.entries[i].taiMinusUtc;
    if (sec == 60) {
        bool legal=false;
        if (h==23 && min==59) {
            for (size_t i=1; i<table.count; ++i)
                if (table.entries[i].day == day+1) legal=true;
        }
        if (!legal) return Status::InvalidLeap;
    }
    const int64_t uniform=static_cast<int64_t>(day)*86400-43200+h*3600+min*60+sec;
    const double tt=static_cast<double>(uniform) + offset + 32.184;
    double et=tt;
    // Fixed point contraction below 4e-10. Three iterations suffice at binary64.
    for (unsigned i=0; i<3; ++i) et=tt+tdbMinusTt(et);
    *result=et;
    return Status::Ok;
}

inline void putDigits(char* out, int value, unsigned count) {
    while (count) { out[--count]=static_cast<char>('0'+value%10); value/=10; }
}

// Display whole seconds by flooring UTC, snapping within 1 microsecond of an
// integer to compensate for binary64 roundoff at a converted boundary.
inline Status etToUtc(const Table& table, double et, char* out, size_t capacity) {
    if (!table.valid || !table.entries) return Status::InvalidTable;
    if (!out || capacity<kTextCapacity) return Status::InvalidText;
    if (et!=et || et < -1.0e9 || et > 1.0e9) return Status::InvalidEpoch;
    const double tai=et-tdbMinusTt(et)-32.184;
    int64_t whole=static_cast<int64_t>(tai);
    const double diff=tai-static_cast<double>(whole);
    if (diff > 1.0-1.0e-6) ++whole;
    else if (diff < -1.0e-6) --whole;
    const int64_t lower=transitionUniform(table.entries[0])+table.entries[0].taiMinusUtc;
    const int64_t upper=static_cast<int64_t>(dayNumber(2027,1,1))*86400-43200+
        table.entries[table.count-1].taiMinusUtc;
    if (whole<lower || whole>=upper) return Status::OutsideUtc;
    int offset=table.entries[0].taiMinusUtc;
    bool leap=false;
    int32_t day=0;
    int seconds=0;
    for (size_t i=1; i<table.count; ++i) {
        const int64_t boundary=transitionUniform(table.entries[i]);
        if (whole == boundary+table.entries[i-1].taiMinusUtc) {
            leap=true;
            day=table.entries[i].day-1;
            seconds=86400;
            break;
        }
        if (whole < boundary+table.entries[i].taiMinusUtc) break;
        offset=table.entries[i].taiMinusUtc;
    }
    if (!leap) {
        const int64_t shifted=whole-offset+43200;
        int64_t q=shifted/86400, r=shifted%86400;
        if (r<0) { --q; r+=86400; }
        day=static_cast<int32_t>(q);
        seconds=static_cast<int>(r);
    }
    int y=1972;
    int32_t first=dayNumber(y,1,1);
    while (y<2026 && day>=first+(leapYear(y)?366:365)) {
        first+=leapYear(y)?366:365; ++y;
    }
    int m=1, d=static_cast<int>(day-first)+1;
    while (m<12 && d>monthDays(y,m)) { d-=monthDays(y,m); ++m; }
    putDigits(out,y,4); out[4]='-'; putDigits(out+5,m,2); out[7]='-';
    putDigits(out+8,d,2); out[10]=' ';
    putDigits(out+11,leap?23:seconds/3600,2); out[13]=':';
    putDigits(out+14,leap?59:(seconds/60)%60,2); out[16]=':';
    putDigits(out+17,leap?60:seconds%60,2);
    out[19]=' '; out[20]='U'; out[21]='T'; out[22]='C'; out[23]=0;
    return Status::Ok;
}

inline const char* statusText(Status status) {
    switch (status) {
    case Status::Ok: return "UTC conversion available";
    case Status::InvalidText: return "Use YYYY-MM-DD HH:MM:SS UTC";
    case Status::InvalidDate: return "Invalid Gregorian date";
    case Status::InvalidTime: return "Invalid time of day";
    case Status::InvalidLeap: return "No leap second on this date";
    case Status::OutsideUtc: return "UTC supported 1972 through 2026";
    case Status::InvalidTable: return "Leap-second table unavailable";
    case Status::InvalidEpoch: return "UTC unavailable for this ET";
    }
    return "UTC conversion unavailable";
}

} // namespace stellar_calendar
