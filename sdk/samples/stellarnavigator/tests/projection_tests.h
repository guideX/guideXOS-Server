#pragma once
#include "projection_reference.h"
#include <chrono>

static double projection_norm(stellar_native::Vector3 v) {
    return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
}
static bool projection_near(stellar_native::Vector3 a, stellar_native::Vector3 b, double tol) {
    return std::abs(a.x-b.x)<=tol && std::abs(a.y-b.y)<=tol && std::abs(a.z-b.z)<=tol;
}
static void test_projection(FileReader& file) {
    using namespace stellar_frame;
    using V=stellar_native::Vector3;
    check(kObliquityArcseconds==84381.448,"fixed IAU 1976 J2000 obliquity");
    const V basis[3]={{1,0,0},{0,1,0},{0,0,1}};
    for (unsigned i=0;i<3;++i) {
        V out={}, back={};
        check(rotate(basis[i],false,&out) &&
              projection_near(out,{kProjectionMatrix[0][i],kProjectionMatrix[1][i],
                                    kProjectionMatrix[2][i]},2e-15),"CSPICE basis rotation");
        check(rotate(out,true,&back) && projection_near(back,basis[i],2e-15),"inverse basis rotation");
    }
    V out={}, back={};
    const V v={1234,-5678,9012};
    check(rotate(v,false,&out) && rotate(out,true,&back) && projection_near(v,back,4e-12),
          "rotation round trip");
    check(std::abs(projection_norm(v)-projection_norm(out))<=4e-12,"rotation preserves norm");
    check(rotate({0,0,0},false,&out) && projection_norm(out)==0,"zero vector");
    check(!rotate({0,std::numeric_limits<double>::infinity(),0},false,&out) &&
          !rotate({std::numeric_limits<double>::quiet_NaN(),0,0},true,&out),"reject non-finite vectors");
    double maxError=0;
    for (const auto& ref:kProjectionReferences) {
        V target={}, origin={}, relative={}, projected={};
        bool ok=stellar_native::evaluatePosition(&g_context,ref.target,ref.et,&target)==stellar_native::Error::Ok &&
            stellar_native::evaluatePosition(&g_context,ref.origin,ref.et,&origin)==stellar_native::Error::Ok &&
            stellar_view::relative(target,origin,&relative) && rotate(relative,false,&projected);
        check(ok && projection_near(relative,ref.equatorial,0.0005) &&
              projection_near(projected,ref.ecliptic,0.0005),"CSPICE relative position and ecliptic");
        const double error=std::fmax(std::abs(projected.x-ref.ecliptic.x),
            std::fmax(std::abs(projected.y-ref.ecliptic.y),std::abs(projected.z-ref.ecliptic.z)));
        if (error>maxError) maxError=error;
    }
    std::cout<<"Projection CSPICE maximum axis error: "<<maxError<<" km\n";
    static stellar_trail::Trail trail;
    static stellar_native::RecordCache records;
    stellar_native::clearRecordCache(&records);
    for (const int target : {5,301}) {
        const int origin=target==5?10:3;
        const auto mode=target==5?stellar_view::Mode::Overview:stellar_view::Mode::EarthMoon;
        stellar_trail::Key key={&g_context,target,0,stellar_trail::Duration::Short,mode};
        stellar_trail::begin(&trail,key);
        finish_trail(&trail,&records);
        bool matched=trail.status==stellar_trail::Status::Ready;
        for (const unsigned index : {0u,64u,128u}) {
            const double et=stellar_trail::epochAt(key,index);
            bool found=false;
            for (const auto& ref:kProjectionReferences) {
                if (ref.target!=target || ref.origin!=origin || ref.et!=et) continue;
                V projected={};
                found=rotate(trail.positions[index],false,&projected) &&
                    projection_near(projected,ref.ecliptic,0.0005);
            }
            matched=matched && found;
        }
        check(matched,"ecliptic trail endpoints and center match CSPICE at their own epochs");
    }
    const stellar_view::Viewport viewport={24,181,310,163};
    stellar_view::Point eq={}, ecl={}, zero={}, a={}, b={};
    check(mapPoint(v,{0,0,0},Projection::Equatorial,viewport,10000,&eq) &&
          mapPoint(v,{0,0,0},Projection::Ecliptic,viewport,10000,&ecl) &&
          eq.y!=ecl.y,"projection changes screen geometry");
    check(mapPoint(v,v,Projection::Ecliptic,viewport,10000,&zero) &&
          zero.x==179 && zero.y==263,"origin stays at map center");
    check(!mapPoint({1e9,1e9,1e9},{0,0,0},Projection::Ecliptic,viewport,10000,&eq) &&
          mapSegment({-1e6,0,0},{1e6,0,0},Projection::Ecliptic,viewport,10000,&a,&b) &&
          a.x==24 && b.x==333,"clip transformed segments and reject distant markers");
    check(!mapSegment({0,0,0},{0,std::numeric_limits<double>::quiet_NaN(),0},
          Projection::Ecliptic,viewport,10000,&a,&b),"invalid samples cannot connect");

    PlaybackHost state={}; state.file=&file; state.layoutFits=true;
    gx_host_calls host={}; host.size=sizeof(host);
    host.get_ticks_ms=[](gx_app_context* app){return test_host(app).now;};
    host.log=[](gx_app_context*,const char*)->gx_result{return GX_OK;};
    host.file_read=[](gx_app_context* app,const char*,uint64_t offset,void* buffer,
                      uint32_t size,uint32_t* read)->gx_result {
        return read_file_at(test_host(app).file,offset,buffer,size,read)?GX_OK:GX_ERROR_INVALID_ARGUMENT;
    };
    gx_app_context app={sizeof(gx_app_context),GX_API_VERSION,&host,&state};
    static AppData data;
    FileSource source={}; ProgressContext progress={};
    initialize_explorer(&app,&data,&source,&progress);
    check(data.projection==Projection::Equatorial,"default equatorial projection");
    apply_action(&app,data,Action::Select,4);
    apply_action(&app,data,Action::Trail,0);
    check(finish_trail(data),"prepare Jupiter trail");
    const auto generation=data.trails.current().generations;
    const auto reads=file.successfulDataReads;
    apply_action(&app,data,Action::PlayPause,0);
    const auto tick=data.playback.lastTick;
    apply_action(&app,data,Action::Projection,0);
    check(data.projection==Projection::Ecliptic && data.playback.playing &&
          data.playback.lastTick==tick && selected_target_id(data)==5 &&
          data.explorer.etTdbSeconds==0 && data.trails.current().generations==generation &&
          file.successfulDataReads==reads,"switch during playback preserves state and samples without reads");
    data.playback.direction=stellar_playback::kReverse;
    data.playback.rate=2;
    state.now+=200;
    for (unsigned n=0;n<33;++n) service_playback(&app,data);
    check(data.explorer.etTdbSeconds==-120960 && data.trails.current().key.epoch==-120960,
          "reverse ecliptic playback publishes matching trail");
    apply_action(&app,data,Action::PlayPause,0);
    apply_action(&app,data,Action::Projection,0);
    check(!data.playback.playing && data.explorer.etTdbSeconds==-120960 &&
          data.playback.rate==2 && data.playback.direction==stellar_playback::kReverse,
          "paused switch preserves epoch, rate and direction");
    apply_action(&app,data,Action::View,0);
    apply_action(&app,data,Action::Select,2);
    check(finish_trail(data),"prepare Moon Focus trail");
    const auto focusReads=file.successfulDataReads;
    apply_action(&app,data,Action::Projection,0);
    check(data.focus && data.trails.current().key.mode==stellar_view::Mode::EarthMoon &&
          selected_target_id(data)==301 && file.successfulDataReads==focusReads,
          "Focus switch reuses moving-origin samples");
    apply_action(&app,data,Action::Reset,0);
    check(data.projection==Projection::Equatorial && !data.focus && !data.playback.playing &&
          selected_target_id(data)==399 && data.explorer.etTdbSeconds==0 &&
          data.duration==stellar_trail::Duration::Off,"Reset restores equatorial defaults");
    volatile double sink=0;
    const auto start=std::chrono::steady_clock::now();
    for (unsigned n=0;n<1000000;++n) {
        rotate({v.x+static_cast<double>(n),v.y,v.z},false,&out);
        sink+=out.y;
    }
    const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-start).count();
    std::cout<<"Projection benchmark: "<<ns/1000000.0<<" ns/vector (sink "<<sink<<").\n";
    static V samples[stellar_trail::kSamples];
    for (unsigned i=0;i<stellar_trail::kSamples;++i) samples[i]={v.x+i,v.y-i,v.z+i};
    const auto trailStart=std::chrono::steady_clock::now();
    for (unsigned n=0;n<10000;++n) {
        for (unsigned i=0;i<stellar_trail::kSamples;++i) {
            rotate(samples[i],false,&out);
            sink+=out.y;
        }
    }
    const auto trailNs=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-trailStart).count();
    std::cout<<"Projection benchmark: "<<trailNs/10000.0<<" ns/129-vector trail.\n";
}
