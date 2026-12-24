#include <cstring>
#include <chrono>
#include <iomanip>

struct CalendarReference { const char* utc; double et; bool supported; };
#include "calendar_reference.h"
#include "calendar_positions.h"

static void type_date(stellar_calendar::DateEntry& entry, const char* canonical) {
    stellar_calendar::selectAll(entry);
    for (unsigned i=0;i<19;++i) stellar_calendar::editEntry(entry,canonical[i]);
}

static void test_calendar(FileReader& file) {
    using namespace stellar_calendar;
    const Table table=builtInTable();
    check(table.valid && table.count==28, "validate the complete compiled NAIF leap table");
    check(!validateTable(nullptr,0).valid && !validateTable(kTransitions,0).valid,
          "reject missing and truncated leap data");
    Transition damaged[kTransitionCount];
    for (size_t i=0;i<kTransitionCount;++i) damaged[i]=kTransitions[i];
    damaged[5].taiMinusUtc+=2;
    check(!validateTable(damaged,kTransitionCount).valid, "reject invalid leap offset transitions");
    damaged[5]=kTransitions[5]; damaged[5].day=damaged[4].day;
    check(!validateTable(damaged,kTransitionCount).valid, "reject unordered leap transitions");
    check(leapYear(2000) && !leapYear(1900) && !leapYear(2100) && leapYear(2024) &&
          monthDays(2000,2)==29 && monthDays(2100,2)==28, "apply Gregorian century rules");

    double maximum=0;
    for (const auto& ref : kCalendarReferences) {
        double et=123;
        const auto status=utcToEt(table,ref.utc,std::strlen(ref.utc),&et);
        if (!ref.supported) {
            check(status==Status::OutsideUtc && et==123, "reject pre-1972 Apollo date without changing output");
            continue;
        }
        const double error=std::fabs(et-ref.et);
        if (error>maximum) maximum=error;
        check(status==Status::Ok && error<=1e-6, "UTC to ET agrees with independent CSPICE within 1 us");
        char formatted[kTextCapacity]={};
        check(etToUtc(table,et,formatted,sizeof(formatted))==Status::Ok &&
              std::strcmp(formatted,ref.utc)==0, "UTC label round trips including leap seconds");
        double roundTrip=0;
        check(utcToEt(table,formatted,std::strlen(formatted),&roundTrip)==Status::Ok &&
              std::fabs(roundTrip-et)<=1e-6, "round-trip ET remains within tolerance");
        std::cout << std::setprecision(17) << "CALENDAR_COMPARE|" << ref.utc << "|" << ref.et
                  << "|" << et << "|" << error << "|" << std::fabs(roundTrip-et) << "\n";
    }
    char formatted[kTextCapacity]={};
    check(etToUtc(table,0,formatted,sizeof(formatted))==Status::Ok &&
          std::strcmp(formatted,"2000-01-01 11:58:55 UTC")==0, "ET zero displays actual UTC second");
    double noon=0;
    check(utcToEt(table,"2000-01-01 12:00:00 UTC",23,&noon)==Status::Ok &&
          std::fabs(noon-64.183927284731084)<1e-9, "UTC noon differs from J2000 TDB noon");
    struct Bad { const char* text; Status status; };
    const Bad bad[] = {
        {"2000-13-01 00:00:00 UTC",Status::InvalidDate},
        {"2001-02-29 00:00:00 UTC",Status::InvalidDate},
        {"2000-02-29 24:00:00 UTC",Status::InvalidTime},
        {"2000-02-29 00:60:00 UTC",Status::InvalidTime},
        {"2000-02-29 00:00:61 UTC",Status::InvalidTime},
        {"2016-12-31 22:59:60 UTC",Status::InvalidLeap},
        {"2016-12-30 23:59:60 UTC",Status::InvalidLeap},
        {"1971-12-31 23:59:59 UTC",Status::OutsideUtc},
        {"2027-01-01 00:00:00 UTC",Status::OutsideUtc},
        {"9999-12-31 23:59:59 UTC",Status::OutsideUtc},
        {"2000-01-01 00:00:00 XYZ",Status::InvalidText},
        {"2000-01-01 00:00",Status::InvalidText}
    };
    for (const auto& item : bad) {
        double et=42;
        check(utcToEt(table,item.text,std::strlen(item.text),&et)==item.status && et==42,
              "reject invalid calendar input without changing output");
    }
    double et=0;
    check(utcToEt(table,"2000-01-01 00:00:00 UTC",SIZE_MAX,&et)==Status::InvalidText &&
          utcToEt(validateTable(nullptr,0),"",0,&et)==Status::InvalidTable,
          "bound input length and reject missing conversion data");
    check(etToUtc(table,std::numeric_limits<double>::quiet_NaN(),formatted,sizeof(formatted))==Status::InvalidEpoch &&
          etToUtc(table,0,formatted,2)==Status::InvalidText &&
          etToUtc(table,852033669.1839125,formatted,sizeof(formatted))==Status::OutsideUtc,
          "reject invalid epochs, short buffers and the exclusive UTC boundary");
    double before=0,leap=0,after=0;
    utcToEt(table,"2016-12-31 23:59:59 UTC",23,&before);
    utcToEt(table,"2016-12-31 23:59:60 UTC",23,&leap);
    utcToEt(table,"2017-01-01 00:00:00 UTC",23,&after);
    check(std::fabs(leap-before-1)<1e-6 && std::fabs(after-leap-1)<1e-6,
          "leap transition contains two consecutive physical seconds");
    check(etToUtc(table,leap+0.5,formatted,sizeof(formatted))==Status::Ok &&
          std::strcmp(formatted,"2016-12-31 23:59:60 UTC")==0 &&
          etToUtc(table,after-0.25,formatted,sizeof(formatted))==Status::Ok &&
          std::strcmp(formatted,"2016-12-31 23:59:60 UTC")==0,
          "floor fractional UTC within the leap second");
    DateEntry entry={};
    openEntry(entry,nullptr);
    type_date(entry,"2000-02-29 12:34:56 UTC");
    check(entryToEt(entry,table,&et)==Status::Ok, "bounded native editor accepts a leap-day date");
    editEntry(entry,'9');
    check(entryToEt(entry,table,&et)==Status::InvalidText, "oversized editor input cannot submit a truncated date");
    editEntry(entry,8);
    check(entryToEt(entry,table,&et)==Status::InvalidText, "backspace corrects overflow without accepting incomplete text");
    closeEntry(entry);
    check(!entry.open && entry.length==0, "closing clears pending date input");

    const auto start=std::chrono::steady_clock::now();
    volatile double sink=0;
    for (unsigned i=0;i<100000;++i) {
        utcToEt(table,"2016-12-31 23:59:60 UTC",23,&et); sink=et;
    }
    const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-start).count();
    (void)sink;
    std::cout << "Calendar measurement: " << ns/100000 << " ns/parse+convert; "
              << sizeof(DateEntry) << " bytes editor, " << sizeof(kTransitions)
              << " bytes immutable leap table; max CSPICE error " << maximum << " s.\n";

    gx_host_calls host={};
    host.size=sizeof(host);
    host.log=[](gx_app_context*,const char*) -> gx_result { return GX_OK; };
    host.file_read=[](gx_app_context* app,const char*,uint64_t offset,void* buffer,
                      uint32_t size,uint32_t* read) -> gx_result {
        return read_file_at(static_cast<FileReader*>(app->userData),offset,buffer,size,read)
            ? GX_OK : GX_ERROR_INVALID_ARGUMENT;
    };
    host.get_ticks_ms=[](gx_app_context*) -> uint64_t { return 1000; };
    gx_app_context app={sizeof(gx_app_context),GX_API_VERSION,&host,&file};
    static AppData data;
    FileSource source={}; ProgressContext progress={};
    initialize_explorer(&app,&data,&source,&progress);
    check(data.utcAvailable && std::strcmp(data.utc,"2000-01-01 11:58:55 UTC")==0,
          "initial viewer displays converted ET zero");
    apply_action(&app,data,Action::Select,2);
    apply_action(&app,data,Action::View,0);
    apply_action(&app,data,Action::Projection,0);
    apply_action(&app,data,Action::Trail,0);
    apply_action(&app,data,Action::Reverse,0);
    apply_action(&app,data,Action::Faster,0);
    apply_action(&app,data,Action::PlayPause,0);
    uint32_t selected=0;
    gx_event openMouse={sizeof(gx_event),GX_EVENT_MOUSE,1,500,20,
        GX_MOUSE_PACK(GX_MOUSE_BUTTON_LEFT,GX_MOUSE_ACTION_DOWN),0};
    check(mouse_action(openMouse,data,selected)==Action::Date,
          "native Date button shares its rendered clickable bounds");
    apply_action(&app,data,Action::Date,0);
    for (const char* p="2016-12-30 23:59:60";*p;++p) {
        gx_event key={sizeof(gx_event),GX_EVENT_KEY,1,*p,GX_KEY_ACTION_DOWN,0,0};
        handle_date_event(key,data,true);
    }
    gx_event enter={sizeof(gx_event),GX_EVENT_KEY,1,10,GX_KEY_ACTION_DOWN,0,0};
    check(std::strcmp(handle_date_event(enter,data,true),"date-rejected")==0 && data.playback.playing &&
          data.explorer.etTdbSeconds==0 && selected_target_id(data)==301,
          "real key events reject an invalid leap and preserve playback and selection");
    const auto bounds=data.coverage;
    data.coverage.last=1;
    type_date(data.dateEntry,"2016-12-31 23:59:60 UTC");
    check(std::strcmp(submit_date(data),"date-rejected")==0 && data.playback.playing &&
          data.explorer.etTdbSeconds==0, "DE coverage failure leaves the viewer unchanged");
    data.coverage=bounds;
    check(std::strcmp(handle_date_event(enter,data,true),"date-jump")==0 && !data.playback.playing &&
          data.playback.direction==stellar_playback::kReverse && data.playback.rate==2 &&
          data.focus && data.projection==stellar_frame::Projection::Ecliptic &&
          data.duration==stellar_trail::Duration::Short && selected_target_id(data)==301 &&
          !data.dateEntry.open && std::strcmp(data.utc,"2016-12-31 23:59:60 UTC")==0,
          "valid jump pauses and preserves viewer settings");
    bool positions=true;
    for (unsigned i=0;i<data.targetCount;++i)
        positions=positions && near_reference(data.frame.ssb[i],kLeapPositions[i].x,
            kLeapPositions[i].y,kLeapPositions[i].z);
    check(positions, "all jumped positions match independent CSPICE within 0.0005 km per axis");
    check(finish_trail(data) && data.trails.current().key.epoch==data.explorer.etTdbSeconds &&
          data.trails.current().key.target==301, "jump reanchors the bounded Focus trail");
    const auto oldFrame=data.frame;
    apply_action(&app,data,Action::Date,0);
    type_date(data.dateEntry,"2026-12-31 23:59:59 UTC");
    stellar_native::clearRecordCache(&data.records);
    file.zeroProgress=true; file.zeroProgressAt=0;
    check(std::strcmp(submit_date(data),"date-rejected")==0 &&
          data.explorer.etTdbSeconds==leap && data.frame.ssb[1].x==oldFrame.ssb[1].x &&
          data.frame.ssb[5].z==oldFrame.ssb[5].z && data.trails.current().key.epoch==leap,
          "failed ephemeris read preserves the complete published frame and trail");
    file.zeroProgress=false;
    stellar_calendar::closeEntry(data.dateEntry);
    apply_action(&app,data,Action::Later,0);
    check(data.explorer.etTdbSeconds==leap+86400, "manual stepping remains exactly one TDB day");
    apply_action(&app,data,Action::Date,0);
    gx_event cancel={sizeof(gx_event),GX_EVENT_MOUSE,1,450,310,
        GX_MOUSE_PACK(GX_MOUSE_BUTTON_LEFT,GX_MOUSE_ACTION_DOWN),0};
    const double old=data.explorer.etTdbSeconds;
    check(std::strcmp(handle_date_event(cancel,data,true),"date-cancel")==0 &&
          data.explorer.etTdbSeconds==old && !data.dateEntry.open,
          "mouse cancel preserves the current epoch");
    apply_action(&app,data,Action::Date,0);
    apply_action(&app,data,Action::Reset,0);
    check(!data.dateEntry.open && data.explorer.etTdbSeconds==0 && selected_target_id(data)==399 &&
          !data.focus && !data.playback.playing && data.playback.rate==stellar_playback::kDefaultRate &&
          data.playback.direction==stellar_playback::kForward &&
          data.projection==stellar_frame::Projection::Equatorial &&
          data.duration==stellar_trail::Duration::Off &&
          std::strcmp(data.utc,"2000-01-01 11:58:55 UTC")==0, "reset clears entry and restores all defaults");
    check(recalculate(&app,data,900000000.0) && !data.utcAvailable && data.utc[0]==0 &&
          data.explorer.etTdbSeconds==900000000.0,
          "valid DE440s epochs outside UTC policy remain viewable without invented dates");
    apply_action(&app,data,Action::Reset,0);
    for (unsigned i=0;i<32;++i) {
        apply_action(&app,data,Action::Date,0);
        type_date(data.dateEntry,i%2 ? "2000-01-01 12:00:00 UTC" : "2016-12-31 23:59:60 UTC");
        if (std::strcmp(submit_date(data),"date-jump")!=0) check(false,"repeated jump");
    }
    check(!data.playback.playing && !data.pending && data.trails.current().status==stellar_trail::Status::Off,
          "repeated jumps remain bounded with trails off");
    stellar_native::shutdown(&g_ephemeris);
}
