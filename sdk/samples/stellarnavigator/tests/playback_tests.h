// Include the native entry point to exercise internal publication and input
// dispatch without adding a production test ABI or epoch override.
#include "../main.cpp"
#include "playback_reference.h"

namespace {
struct PlaybackHost {
    FileReader* file;
    uint64_t now;
    unsigned polls;
    unsigned draws;
    unsigned pausedReads;
    bool exercise;
    bool layoutFits;
    std::string trace;
};

static PlaybackHost& test_host(gx_app_context* app) {
    return *static_cast<PlaybackHost*>(app->userData);
}

static bool frame_matches(const AppData& data, unsigned epochIndex) {
    for (uint32_t i = 0; i < data.targetCount; ++i) {
        const auto& expected = kPlaybackReference[epochIndex][i];
        if (!near_reference(data.frame.ssb[i], expected.x, expected.y, expected.z)) return false;
    }
    return data.targetCount == 6;
}

static bool finish_trail(AppData& data) {
    unsigned batches = 0;
    while (data.trails.current().status == stellar_trail::Status::Sampling && batches++ < 33)
        stellar_trail::advance(&data.trails.current(), &data.records);
    return data.trails.current().status == stellar_trail::Status::Ready;
}

static void test_playback(FileReader& file) {
    using namespace stellar_playback;
    using stellar_native::Error;
    Clock a, b;
    reset(a);
    reset(b);
    check(!a.playing && a.direction == kForward && a.rate == kDefaultRate &&
          a.stop == Stop::None, "playback starts paused, forward at one TDB day per second");
    start(a, 4730000000.0, 1000);
    start(b, 4730000000.0, 1000);
    for (uint64_t tick = 1001; tick <= 1500; ++tick) observe(a, tick);
    observe(b, 1500);
    check(a.elapsedMs == b.elapsedMs && epoch(a, a.elapsedMs) == epoch(b, b.elapsedMs),
          "500 one-millisecond updates agree with one 500 ms update near the coverage edge");
    check(frameElapsed(a) == 400 && epoch(a, 501) == 4730043286.4,
          "preserve fractional elapsed time and retain the 100 ms sampling remainder");
    check(observe(a, 1500) && a.elapsedMs == 500, "zero elapsed time adds no clock progress");
    a.settledMs = a.elapsedMs;
    check(!due(a), "same-tick work cannot republish a frame");
    check(observe(a, 10000) && a.elapsedMs == 1000 && a.discardedMs == 8000 && due(a),
          "stall credits at most 500 ms in one wake without catch-up iteration");
    check(!observe(a, 9999) && !a.playing && a.stop == Stop::ClockInvalid,
          "regressing clock pauses playback");
    start(b, 0, UINT64_MAX - 119);
    check(observe(b, 80) && b.elapsedMs == 200 && epoch(b, frameElapsed(b)) == 17280,
          "unsigned native millisecond rollover preserves elapsed time");

    PlaybackHost hostState = {};
    hostState.file = &file;
    hostState.layoutFits = true;
    gx_host_calls host = {};
    host.size = sizeof(host);
    host.get_ticks_ms = [](gx_app_context* app) { return test_host(app).now; };
    host.log = [](gx_app_context* app, const char* line) -> gx_result {
        test_host(app).trace.append(line).append("\n");
        return GX_OK;
    };
    host.file_read = [](gx_app_context* app, const char*, uint64_t offset, void* buffer,
                        uint32_t size, uint32_t* read) -> gx_result {
        return read_file_at(test_host(app).file, offset, buffer, size, read) ? GX_OK : GX_ERROR_INVALID_ARGUMENT;
    };
    gx_app_context app = {sizeof(gx_app_context), GX_API_VERSION, &host, &hostState};
    static AppData data;
    FileSource source = {};
    ProgressContext progress = {};
    initialize_explorer(&app, &data, &source, &progress);
    check(data.available && data.explorer.etTdbSeconds == 0 && selected_target_id(data) == 399 &&
          frame_matches(data, 0), "Earth and all six default positions match independent CSPICE");
    check(data.coverage.first == -4734072000.0 && data.coverage.last == 4735368000.0,
          "all displayed center chains share the authenticated DE440s coverage");
    const auto ticks = host.get_ticks_ms;
    host.get_ticks_ms = nullptr;
    apply_action(&app, data, Action::PlayPause, 0);
    check(!data.playback.playing && data.playback.stop == Stop::ClockUnavailable && frame_matches(data, 0),
          "clockless ABI keeps the default frame available and refuses playback");
    host.get_ticks_ms = ticks;
    const auto initialReads = file.successfulDataReads;
    apply_action(&app, data, Action::PlayPause, 0);
    hostState.now = 199;
    check(!service_playback(&app, data) && file.successfulDataReads == initialReads,
          "no early epoch evaluation before frame cadence");
    hostState.now = 200;
    check(service_playback(&app, data) && data.explorer.etTdbSeconds == 17280 && frame_matches(data, 1),
          "forward publication matches CSPICE for all six targets at one common epoch");
    check(selected_target_id(data) == 399 && file.successfulDataReads == initialReads,
          "warm six-target publication retains selection and reuses coefficient records");
    apply_action(&app, data, Action::PlayPause, 0);
    hostState.now = 20800;
    check(!service_playback(&app, data) && data.explorer.etTdbSeconds == 17280 &&
          file.successfulDataReads == initialReads, "paused event loop performs no evaluation");
    apply_action(&app, data, Action::PlayPause, 0);
    check(!service_playback(&app, data) && data.explorer.etTdbSeconds == 17280,
          "resume has no paused-time debt");
    apply_action(&app, data, Action::Reverse, 0);
    hostState.now += 200;
    check(service_playback(&app, data) && data.explorer.etTdbSeconds == 0 && frame_matches(data, 0),
          "reverse returns all six positions to the initial CSPICE epoch");
    hostState.now += 200;
    check(service_playback(&app, data) && data.explorer.etTdbSeconds == -17280 && frame_matches(data, 2),
          "reverse publication matches CSPICE at negative ET for all six targets");
    apply_action(&app, data, Action::Faster, 0);
    check(data.playback.rate == 2 && data.explorer.etTdbSeconds == -17280 &&
          !service_playback(&app, data), "rate change preserves the published epoch");
    hostState.now += 200;
    check(service_playback(&app, data) && data.explorer.etTdbSeconds == -138240,
          "changed rate applies only to subsequent elapsed time");
    apply_action(&app, data, Action::Later, 0);
    check(!data.playback.playing && data.explorer.etTdbSeconds == -51840,
          "manual day stepping pauses before moving the current epoch");

    apply_action(&app, data, Action::Reset, 0);
    apply_action(&app, data, Action::Select, 4);
    apply_action(&app, data, Action::Trail, 0);
    check(finish_trail(data), "build the Jupiter Overview trail through bounded batches");
    const unsigned generation = data.trails.current().generations;
    apply_action(&app, data, Action::PlayPause, 0);
    check(data.trails.current().generations == generation, "same selected trail reused on Play");
    const auto buildStart = std::chrono::steady_clock::now();
    hostState.now += 200;
    check(!service_playback(&app, data) && data.pending &&
          data.trails.pending().completed == stellar_trail::kBatch &&
          data.trails.current().key.epoch == 0 && data.explorer.etTdbSeconds == 0,
          "unpublished Overview proposal retains the previous frame and exact trail");
    for (unsigned n = 1; n < 33; ++n) service_playback(&app, data);
    const auto buildUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - buildStart).count();
    check(!data.pending && data.trails.current().status == stellar_trail::Status::Ready &&
          data.trails.current().key.epoch == 17280 && data.explorer.etTdbSeconds == 17280 &&
          data.trails.current().key.target == 5 && frame_matches(data, 1),
          "Overview publishes the newly anchored trail and positions together");
    std::cout << "Playback measurement: warm Jupiter short frame and trail " << buildUs
              << " us, " << sizeof(AppData) << " bytes application state, "
              << sizeof(stellar_native::Context) << " bytes evaluator context.\n";

    apply_action(&app, data, Action::View, 0);
    apply_action(&app, data, Action::Select, 2);
    check(finish_trail(data), "switch live to a Moon Focus trail");
    hostState.now += 200;
    for (unsigned n = 0; n < 33; ++n) service_playback(&app, data);
    const auto& focus = data.trails.current();
    check(focus.status == stellar_trail::Status::Ready && focus.key.mode == stellar_view::Mode::EarthMoon &&
          focus.key.target == 301 && focus.key.epoch == data.explorer.etTdbSeconds,
          "Moon Focus playback publishes a complete trail at the new epoch");
    auto moon = data.frame.ssb[2];
    auto emb = data.frame.ssb[5];
    check(near_reference(focus.positions[64], moon.x - emb.x, moon.y - emb.y, moon.z - emb.z),
          "Focus trail center and current Moon marker use the same moving barycenter");
    apply_action(&app, data, Action::Trail, 0);
    check(finish_trail(data), "qualify the complete 30-day Focus trail before a staged failure");
    const double displayedBeforeFailure = data.explorer.etTdbSeconds;
    hostState.now += 200;
    service_playback(&app, data);
    file.zeroProgress = true;
    file.zeroProgressAt = 0;
    for (unsigned n = 1; n < 33 && data.playback.playing; ++n) service_playback(&app, data);
    check(data.playback.stop == Stop::TrailFailure && !data.pending &&
          data.explorer.etTdbSeconds == displayedBeforeFailure &&
          data.trails.current().key.epoch == displayedBeforeFailure &&
          data.trails.current().status == stellar_trail::Status::Ready,
          "pending trail I/O failure preserves the complete visible frame and stops playback");
    file.zeroProgress = false;
    apply_action(&app, data, Action::PlayPause, 0);
    hostState.now += 200;
    service_playback(&app, data);
    const gx_event mouseReset = {sizeof(gx_event), GX_EVENT_MOUSE, 1, 260, 105,
        GX_MOUSE_PACK(GX_MOUSE_BUTTON_LEFT, GX_MOUSE_ACTION_DOWN), 0};
    uint32_t selected = 0;
    apply_action(&app, data, mouse_action(mouseReset, data, selected), selected);
    check(!data.playback.playing && !data.pending && !data.focus && selected_target_id(data) == 399 &&
          frame_matches(data, 0) && data.explorer.etTdbSeconds == 0 &&
          data.trails.current().status == stellar_trail::Status::Off,
          "mouse Reset during Focus playback discards pending work and restores defaults");

    const double edge = data.coverage.last;
    check(recalculate(&app, data, edge) && recalculate(&app, data, data.coverage.first) &&
          recalculate(&app, data, edge - 8640), "evaluate all six targets at both inclusive limits");
    apply_action(&app, data, Action::Trail, 0);
    check(data.trails.current().status == stellar_trail::Status::Coverage,
          "valid near-limit position reports unavailable full trail interval");
    apply_action(&app, data, Action::PlayPause, 0);
    const auto edgeReads = file.successfulDataReads;
    hostState.now += 200;
    check(service_playback(&app, data) && !data.playback.playing && data.playback.stop == Stop::Coverage &&
          data.explorer.etTdbSeconds == edge - 8640 && file.successfulDataReads == edgeReads,
          "outward crossing pauses before reading and preserves visible state");
    check(!service_playback(&app, data) && file.successfulDataReads == edgeReads,
          "boundary stop cannot repeat a failing evaluation");
    apply_action(&app, data, Action::Reverse, 0);
    apply_action(&app, data, Action::PlayPause, 0);
    hostState.now += 200;
    check(service_playback(&app, data) && data.playback.playing &&
          data.explorer.etTdbSeconds == edge - 25920 && data.trails.current().status == stellar_trail::Status::Coverage,
          "reverse away from coverage stop publishes valid markers despite unavailable trail");
    // Fail a later target after the Sun can already be evaluated from cache.
    const auto beforeFailure = data.frame;
    data.records.valid[static_cast<unsigned>(target_segment(399) - g_ephemeris.segments)] = false;
    file.zeroProgress = true;
    file.zeroProgressAt = 0;
    hostState.now += 200;
    check(service_playback(&app, data) && data.error == Error::ReadFailure &&
          !data.playback.playing && !data.pending && data.explorer.etTdbSeconds == edge - 25920 &&
          data.frame.ssb[0].x == beforeFailure.ssb[0].x &&
          data.frame.ssb[5].x == beforeFailure.ssb[5].x &&
          !data.records.valid[static_cast<unsigned>(target_segment(399) - g_ephemeris.segments)],
          "later target failure never publishes a partially evaluated frame");
    file.zeroProgress = false;
    apply_action(&app, data, Action::Reset, 0);
    check(data.available && frame_matches(data, 0), "Reset recovers after the resource becomes readable");
    const auto transitionReads = file.successfulDataReads;
    for (unsigned i = 0; i < 128; ++i) {
        apply_action(&app, data, Action::PlayPause, 0);
        apply_action(&app, data, Action::Reverse, 0);
        apply_action(&app, data, Action::Faster, 0);
        apply_action(&app, data, Action::Faster, 0);
        apply_action(&app, data, Action::Faster, 0);
        apply_action(&app, data, Action::PlayPause, 0);
        apply_action(&app, data, Action::Forward, 0);
        apply_action(&app, data, Action::Slower, 0);
        apply_action(&app, data, Action::Slower, 0);
        apply_action(&app, data, Action::Slower, 0);
    }
    check(!data.playback.playing && data.playback.direction == kForward && data.playback.rate == 0 &&
          !data.pending && data.explorer.etTdbSeconds == 0 && file.successfulDataReads == transitionReads,
          "repeated Play, Pause, direction and rate changes remain bounded without reads");
    stellar_native::shutdown(&g_ephemeris);

    host.request_window = [](gx_app_context*, const char*, int width, int height, gx_handle* window) -> gx_result {
        *window = 1;
        return width == 640 && height == 480 ? GX_OK : GX_ERROR_INVALID_ARGUMENT;
    };
    host.draw_rect = [](gx_app_context* ctx, gx_handle, int x, int y, int w, int h, uint32_t) -> gx_result {
        auto& state = test_host(ctx);
        ++state.draws;
        state.layoutFits = state.layoutFits && x >= 0 && y >= 0 && x+w <= 640 && y+h <= 480;
        return GX_OK;
    };
    host.draw_text = [](gx_app_context* ctx, gx_handle, int x, int y, const char* label) -> gx_result {
        auto& state = test_host(ctx);
        // The bare-metal BitmapFont uses 5x7 glyphs and one pixel of spacing.
        const auto width = 6 * std::char_traits<char>::length(label);
        state.layoutFits = state.layoutFits && x >= 0 && y >= 0 &&
            static_cast<size_t>(x) + width <= 640 && y+7 <= 480;
        return GX_OK;
    };
    host.poll_event = [](gx_app_context* ctx, gx_event* out, int timeout) -> gx_result {
        auto& state = test_host(ctx);
        out->window = 1;
        if (++state.polls == 1) state.pausedReads = state.file->successfulDataReads;
        if (state.polls == 1 && timeout == 500) out->type = GX_EVENT_WINDOW_PAINT;
        else if (state.polls == 2 && state.exercise) {
            out->type = GX_EVENT_KEY;
            out->param1 = ' ';
            out->param2 = GX_KEY_ACTION_DOWN;
        } else if (state.exercise && state.polls <= 6 && timeout == 50) {
            state.now += 50;
            return GX_ERROR_TIMEOUT;
        } else {
            out->type = GX_EVENT_WINDOW_CLOSE;
        }
        return GX_OK;
    };
    hostState.polls = 0;
    hostState.trace.clear();
    hostState.exercise = true;
    check(gx_main(&app) == GX_OK && !g_ephemeris.initialized &&
          hostState.trace.find("event=frame state=playing") != std::string::npos &&
          hostState.trace.find("event=close state=paused") != std::string::npos,
          "normal close during live playback stops work and releases the evaluator");
    hostState.polls = 0;
    hostState.trace.clear();
    hostState.exercise = false;
    check(gx_main(&app) == GX_OK && !g_ephemeris.initialized &&
          hostState.trace.find("event=launch state=paused direction=forward rate=86400 et_tdb_s=+0.000000") != std::string::npos &&
          hostState.trace.find("event=frame") == std::string::npos &&
          hostState.pausedReads == file.successfulDataReads && hostState.layoutFits && hostState.draws > 0,
          "reopen stays paused at ET zero and native controls fit the client without paint-time reads");
}
} // namespace
