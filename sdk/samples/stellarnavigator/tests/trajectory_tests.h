#pragma once
#include "../trajectory.h"
#include "trail_reference.h"
#include <chrono>

static void finish_trail(stellar_trail::Trail* trail, stellar_native::RecordCache* records) {
    for (unsigned n=0; n<stellar_trail::kSamples &&
         trail->status==stellar_trail::Status::Sampling; ++n)
        stellar_trail::advance(trail,records);
}
static void test_trails(FileReader& file) {
    using namespace stellar_trail;
    static Trail trail;
    static stellar_native::RecordCache records;
    clear(&trail);
    stellar_native::clearRecordCache(&records);
    Key key={&g_context,399,0,Duration::Off,stellar_view::Mode::Overview};
    begin(&trail,key);
    check(trail.status==Status::Off && trail.completed==0,"Off publishes no samples");
    check(next(Duration::Off)==Duration::Short && next(Duration::Extended)==Duration::Off &&
          days(Duration::Medium)==30 && days(Duration::Long)==365 &&
          days(Duration::Extended)==1826,"duration cycling and two-sided presets");
    check(nextForMode(Duration::Medium,stellar_view::Mode::EarthMoon)==Duration::Off &&
          forMode(Duration::Extended,stellar_view::Mode::EarthMoon)==Duration::Medium &&
          forMode(Duration::Long,stellar_view::Mode::Overview)==Duration::Long,
          "limit Focus duration to resolve lunar motion");
    key.duration=Duration::Short;
    Key coarse=key;
    coarse.mode=stellar_view::Mode::EarthMoon; coarse.duration=Duration::Extended;
    begin(&trail,coarse);
    check(trail.status==Status::DurationUnavailable && trail.completed==0,
          "reject undersampled long Focus trails");
    check(epochAt(key,0)==-604800 && epochAt(key,64)==0 && epochAt(key,128)==604800 &&
          kSamples==129 && kBatch==4,"sample endpoints, center and bounded batch");
    begin(&trail,key);
    advance(&trail,&records);
    check(trail.status==Status::Sampling && trail.completed==4,"sampling advances by bounded work");
    finish_trail(&trail,&records);
    check(trail.status==Status::Ready && trail.completed==kSamples,"publish only complete trails");
    const stellar_native::Vector3 first=trail.positions[0];
    static stellar_native::Vector3 original[kSamples];
    for (unsigned i=0;i<kSamples;++i) original[i]=trail.positions[i];
    const unsigned generation=trail.generations;
    const unsigned reads=file.successfulDataReads;
    begin(&trail,key);
    stellar_view::Point a={},b={};
    for (unsigned i=1;i<kSamples;++i)
        stellar_view::projectSegment(trail.positions[i-1],trail.positions[i],
                                    {24,150,310,194},1e9,&a,&b);
    check(trail.generations==generation && file.successfulDataReads==reads,
          "same key and repeated redraw reuse samples without ephemeris reads");
    key.epoch=86400;
    begin(&trail,key);
    check(trail.status==Status::Sampling && trail.completed==0,"epoch change invalidates published trail");
    finish_trail(&trail,&records);
    key.epoch=0;
    begin(&trail,key);
    finish_trail(&trail,&records);
    check(trail.status==Status::Ready && first.x==trail.positions[0].x &&
          first.y==trail.positions[0].y && first.z==trail.positions[0].z,
          "returning to original epoch reproduces deterministic samples");
    bool identical=trail.status==Status::Ready;
    for (unsigned i=0;i<kSamples;++i)
        identical=identical && original[i].x==trail.positions[i].x &&
            original[i].y==trail.positions[i].y && original[i].z==trail.positions[i].z;
    check(identical,"all 129 sample vectors match after returning to the original epoch");
    check(trail.positions[0].x!=trail.positions[kSamples-1].x ||
          trail.positions[0].y!=trail.positions[kSamples-1].y,
          "retain distinct time endpoints without closing the trajectory");
    key.target=301; key.mode=stellar_view::Mode::EarthMoon;
    begin(&trail,key); finish_trail(&trail,&records);
    check(trail.status==Status::Ready && trail.key.target==301 &&
          trail.key.mode==stellar_view::Mode::EarthMoon,"target and focus changes invalidate trail");
    key.target=10; key.mode=stellar_view::Mode::Overview;
    begin(&trail,key); finish_trail(&trail,&records);
    bool stationary=trail.status==Status::Ready;
    for (unsigned i=0;i<kSamples;++i)
        stationary=stationary && trail.positions[i].x==0 && trail.positions[i].y==0 &&
                   trail.positions[i].z==0;
    check(stationary,"Sun-relative Sun remains stationary");
    key.target=999; begin(&trail,key);
    check(trail.status==Status::Unsupported && trail.completed==0,"reject unsupported trail targets");
    key.target=399; key.epoch=std::numeric_limits<double>::quiet_NaN(); begin(&trail,key);
    check(trail.status==Status::InvalidEpoch && trail.completed==0,"reject invalid trail epoch");
    double lo=0,hi=0;
    check(stellar_native::positionCoverage(&g_context,399,&lo,&hi)==stellar_native::Error::Ok &&
          lo<0 && hi>0,"coverage includes intermediate centers");
    key.epoch=lo; begin(&trail,key);
    check(trail.status==Status::Coverage && trail.completed==0,"reject entire interval crossing coverage");
    key.epoch=lo+7*86400; begin(&trail,key); finish_trail(&trail,&records);
    check(trail.status==Status::Ready,"accept interval beginning at coverage boundary");
    key.epoch=hi-7*86400+1; begin(&trail,key);
    check(trail.status==Status::Coverage,"reject interval beyond upper coverage boundary");
    key.epoch=0; begin(&trail,key);
    stellar_native::clearRecordCache(&records);
    advance(&trail,&records);
    check(trail.status==Status::Sampling && trail.completed==kBatch,
          "partial samples remain unpublished");
    stellar_native::clearRecordCache(&records);
    file.zeroProgress=true; file.zeroProgressAt=0;
    advance(&trail,&records);
    check(trail.status==Status::ReadFailure && trail.completed==0,
          "read failure discards all published sample counts");
    file.zeroProgress=false;
    // Compare samples against independent CSPICE spkpos results.
    bool match=true;
    for (const TrailReference& ref : kTrailReferences) {
        key.target=ref.target; key.epoch=ref.day*86400.0;
        key.duration=ref.duration==7?Duration::Short:ref.duration==30?Duration::Medium:
            ref.duration==365?Duration::Long:Duration::Extended;
        key.mode=ref.origin==10?stellar_view::Mode::Overview:stellar_view::Mode::EarthMoon;
        begin(&trail,key); finish_trail(&trail,&records);
        if (trail.status!=Status::Ready ||
            !near_reference(trail.positions[ref.index],ref.x,ref.y,ref.z)) match=false;
    }
    check(match,"14 independent CSPICE trail samples match within 0.0005 km per axis");
    const stellar_view::Viewport vp={24,150,310,194};
    const stellar_native::Vector3 left={-2e9,0,0}, right={2e9,0,0}, above={0,2e9,0};
    check(stellar_view::projectSegment(left,right,vp,1e9,&a,&b) &&
          a.x==24 && b.x==333 && a.y==247 && b.y==247,
          "clip a segment crossing both horizontal map edges");
    check(stellar_view::projectSegment({0,-2e9,0},above,vp,1e9,&a,&b) &&
          a.y==343 && b.y==150 && a.x==b.x,"clip vertical segment with positive Y upward");
    check(!stellar_view::projectSegment(left,right,{0,0,0,100},1e9,&a,&b) &&
          !stellar_view::projectSegment({std::numeric_limits<double>::infinity(),0,0},right,
                                        vp,1e9,&a,&b),"reject invalid viewport and nonfinite segment");
    check(!stellar_view::projectSegment({0,2e9,0},{1e9,2e9,0},vp,1e9,&a,&b),
          "omit wholly offscreen segments");
    check(stellar_view::projectSegment({0,0,0},{1e8,1e8,0},vp,1e9,&a,&b) &&
          b.x-a.x==a.y-b.y,"equal X/Y scale in clipped trajectory projection");
    key.target=5; key.epoch=0; key.duration=Duration::Extended; key.mode=stellar_view::Mode::Overview;
    stellar_native::clearRecordCache(&records);
    const unsigned before=file.successfulDataReads;
    const auto start=std::chrono::steady_clock::now();
    begin(&trail,key); finish_trail(&trail,&records);
    const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-start).count();
    std::cout << "Trail measurement: extended Jupiter " << elapsed << " us, "
              << file.successfulDataReads-before << " record reads, "
              << sizeof(Trail)+sizeof(records) << " bytes fixed storage.\n";
    check(trail.status==Status::Ready && file.successfulDataReads-before<kSamples*2,
          "coefficient cache reduces reads across samples");
    bool stable=true;
    clear(&trail);
    for (unsigned i=0;i<1000;++i) {
        key.epoch=(i&1u)?86400:0;
        begin(&trail,key);
        if (trail.status!=Status::Sampling) stable=false;
        clear(&trail);
    }
    stellar_native::clearRecordCache(&records);
    check(stable && trail.status==Status::Off && trail.completed==0,
          "repeated cancellation and reset release published state without allocation");
}
