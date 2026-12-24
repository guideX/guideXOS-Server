#include "viewer_state.h"
#include "reference_frames.h"
#include "date_entry.h"

#include <stddef.h>
#include <stdint.h>

#include <guidexos/ui.h>

namespace {

static const char kDataPath[] =
    "Astronomy.Ephemeris/Data/ephemeris_de440s_chebyshev.sn4bin";
static const int kWindowWidth = 640;
static const int kWindowHeight = 480;
static const gx_rect kPreviousBodyButton = { 20, 52, 100, 30 };
static const gx_rect kNextBodyButton = { 125, 52, 100, 30 };
static const gx_rect kProjectionButton = { 230, 52, 162, 30 };
static const gx_rect kPreviousDayButton = { 20, 91, 100, 30 };
static const gx_rect kResetButton = { 230, 91, 92, 30 };
static const gx_rect kNextDayButton = { 125, 91, 100, 30 };
static const gx_rect kModeButton = { 400, 52, 208, 30 };
static const gx_rect kTrailButton = { 350, 91, 258, 30 };
static const gx_rect kPlayButton = { 20, 127, 134, 27 };
static const gx_rect kReverseButton = { 159, 127, 106, 27 };
static const gx_rect kForwardButton = { 270, 127, 106, 27 };
static const gx_rect kSlowerButton = { 408, 127, 93, 27 };
static const gx_rect kFasterButton = { 506, 127, 102, 27 };
static const gx_rect kDateButton = { 478, 12, 130, 30 };
static const gx_rect kDateDialog = { 52, 188, 536, 161 };
static const gx_rect kDateField = { 72, 234, 496, 30 };
static const gx_rect kDateGo = { 330, 301, 106, 30 };
static const gx_rect kDateCancel = { 442, 301, 126, 30 };
static const stellar_view::Viewport kViewport = { 24, 181, 310, 163 };
static const int kLegendTop = 208;
static const int kLegendRowHeight = 19;

struct AppData {
    stellar_explorer::State explorer;
    int32_t targetIds[stellar_explorer::kMaximumTargets];
    uint32_t targetCount;
    bool datasetReady;
    bool available;
    bool focus;
    stellar_frame::Projection projection;
    stellar_native::Error error;
    stellar_viewer::Frame frame;
    stellar_viewer::Frame pendingFrame;
    stellar_viewer::Coverage coverage;
    stellar_playback::Clock playback;
    bool pending;
    uint64_t proposalTick;
    uint64_t frameCostMs;
    uint64_t proposalElapsed;
    stellar_trail::Duration duration;
    stellar_viewer::Trails trails;
    stellar_trail::Status trailFailure;
    stellar_native::RecordCache records;
    stellar_calendar::Table calendar;
    stellar_calendar::DateEntry dateEntry;
    char utc[stellar_calendar::kTextCapacity];
    bool utcAvailable;
    const char* dateFailure;
};

struct FileSource {
    gx_app_context* app;
    const char* path;
};

struct ProgressContext {
    gx_app_context* app;
};

static stellar_native::Context g_ephemeris;

static void copy_text(char* destination, uint32_t capacity, const char* source) {
    if (!destination || capacity == 0u) return;
    uint32_t index = 0;
    if (source) {
        while (index + 1u < capacity && source[index]) {
            destination[index] = source[index];
            ++index;
        }
    }
    destination[index] = '\0';
}

static bool append_text(char* destination, uint32_t capacity, uint32_t* length,
                        const char* source) {
    if (!destination || !length || !source || *length >= capacity) return false;
    uint32_t index = 0;
    while (source[index]) {
        if (*length + 1u >= capacity) return false;
        destination[(*length)++] = source[index++];
    }
    destination[*length] = '\0';
    return true;
}

static bool append_uint64(char* destination, uint32_t capacity, uint32_t* length,
                          uint64_t value) {
    char reversed[24];
    uint32_t digits = 0;
    do {
        reversed[digits++] = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && digits < sizeof(reversed));
    while (digits > 0u) {
        char digit[2] = { reversed[--digits], '\0' };
        if (!append_text(destination, capacity, length, digit)) return false;
    }
    return true;
}

static bool append_int32(char* destination, uint32_t capacity, uint32_t* length,
                         int32_t value) {
    if (value < 0 && !append_text(destination, capacity, length, "-")) return false;
    const uint32_t magnitude = value < 0
        ? static_cast<uint32_t>(-(value + 1)) + 1u : static_cast<uint32_t>(value);
    return append_uint64(destination, capacity, length, magnitude);
}

static bool has_clock(gx_app_context* app) {
    if (!app || !app->host) return false;
    const gx_host_calls* host = app->host;
    return host->size >= offsetof(gx_host_calls, get_ticks_ms) + sizeof(host->get_ticks_ms) &&
        host->get_ticks_ms;
}

static uint64_t app_ticks_ms(gx_app_context* app) {
    return has_clock(app) ? app->host->get_ticks_ms(app) : 0u;
}

static void emit_stage(gx_app_context* app, const char* name, bool hasValue, uint64_t value) {
    if (!app || !app->host || !app->host->log || !name) return;
    char record[192];
    record[0] = '\0';
    uint32_t length = 0u;
    if (!append_text(record, sizeof(record), &length, "STELLAR_NAVIGATOR_STAGE name=") ||
        !append_text(record, sizeof(record), &length, name) ||
        !append_text(record, sizeof(record), &length, " ticks_ms=") ||
        !append_uint64(record, sizeof(record), &length, app_ticks_ms(app)) ||
        !append_text(record, sizeof(record), &length, " clock=pit-10ms")) return;
    if (hasValue && (!append_text(record, sizeof(record), &length, " value=") ||
        !append_uint64(record, sizeof(record), &length, value))) return;
    app->host->log(app, record);
}

static const char* progress_stage_name(stellar_native::ProgressStage stage) {
    switch (stage) {
    case stellar_native::ProgressStage::AuthenticationStarted: return "authentication-start";
    case stellar_native::ProgressStage::AuthenticationProgress: return "authentication-progress-bytes";
    case stellar_native::ProgressStage::AuthenticationComplete: return "authentication-complete-bytes";
    case stellar_native::ProgressStage::IndexValidationStarted: return "index-validation-start";
    case stellar_native::ProgressStage::IndexValidationComplete: return "index-validation-complete-segments";
    case stellar_native::ProgressStage::TargetRecordSelected: return "target-record-selected-offset";
    case stellar_native::ProgressStage::CoefficientEvaluationStarted: return "coefficient-evaluation-start-offset";
    case stellar_native::ProgressStage::CoefficientEvaluationComplete: return "coefficient-evaluation-complete-offset";
    }
    return "unknown";
}

static void native_progress(void* user, stellar_native::ProgressStage stage, uint64_t value) {
    ProgressContext* progress = static_cast<ProgressContext*>(user);
    if (!progress) return;
    emit_stage(progress->app, progress_stage_name(stage), true, value);
}

static bool format_fixed(double value, uint32_t fractionDigits,
                         char* destination, uint32_t capacity) {
    if (!destination || fractionDigits > 6u || capacity < fractionDigits + 3u ||
        value != value || value > 1.0e12 || value < -1.0e12) return false;
    static const uint64_t scales[] = { 1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u };
    const bool negative = value < 0.0;
    const double magnitude = negative ? -value : value;
    const uint64_t scale = scales[fractionDigits];
    const uint64_t scaled = static_cast<uint64_t>(magnitude * static_cast<double>(scale) + 0.5);
    const uint64_t integerPart = scaled / scale;
    uint64_t fractionalPart = scaled % scale;
    uint64_t remaining = integerPart;
    char reversed[24];
    uint32_t digits = 0;
    do {
        reversed[digits++] = static_cast<char>('0' + (remaining % 10u));
        remaining /= 10u;
    } while (remaining != 0u && digits < sizeof(reversed));

    uint32_t output = 0;
    if (negative) destination[output++] = '-';
    while (digits > 0u) {
        if (output + 1u >= capacity) return false;
        destination[output++] = reversed[--digits];
    }
    if (fractionDigits != 0u) {
        if (output + fractionDigits + 2u > capacity) return false;
        destination[output++] = '.';
        uint64_t divisor = scale / 10u;
        for (uint32_t i = 0; i < fractionDigits; ++i) {
            destination[output++] = static_cast<char>('0' + ((fractionalPart / divisor) % 10u));
            divisor /= 10u;
        }
    }
    destination[output] = '\0';
    return true;
}

static bool format_signed_fixed(double value, uint32_t fractionDigits,
                                char* destination, uint32_t capacity) {
    if (!format_fixed(value, fractionDigits, destination, capacity)) return false;
    if (value >= 0.0) {
        uint32_t length = 0u;
        while (destination[length]) ++length;
        if (length + 1u >= capacity) return false;
        for (uint32_t i = length + 1u; i > 0u; --i) destination[i] = destination[i - 1u];
        destination[0] = '+';
    }
    return true;
}

static bool native_read_at(void* user, uint64_t offset, void* buffer,
                           uint32_t capacity, uint32_t* bytesRead) {
    FileSource* source = static_cast<FileSource*>(user);
    if (bytesRead) *bytesRead = 0;
    if (!source || !source->app || !source->app->host || !buffer || !bytesRead || capacity == 0u)
        return false;
    const gx_host_calls* host = source->app->host;
    if (host->size < offsetof(gx_host_calls, file_read) + sizeof(host->file_read) || !host->file_read)
        return false;
    return host->file_read(source->app, source->path, offset, buffer, capacity, bytesRead) == GX_OK;
}

static gx_result native_file_exists(gx_app_context* app, const char* path, uint32_t* exists) {
    if (!app || !app->host || !exists) return GX_ERROR_INVALID_ARGUMENT;
    const gx_host_calls* host = app->host;
    if (host->size < offsetof(gx_host_calls, file_exists) + sizeof(host->file_exists) || !host->file_exists)
        return GX_ERROR_UNSUPPORTED;
    return host->file_exists(app, path, exists);
}

static void clear_event(gx_event* event) {
    if (!event) return;
    event->size = sizeof(*event);
    event->type = GX_EVENT_NONE;
    event->window = 0;
    event->param1 = 0;
    event->param2 = 0;
    event->param3 = 0;
    event->param4 = 0;
}

static const stellar_explorer::TargetOption* target_option(int32_t naifId) {
    const stellar_explorer::TargetOption* options = stellar_explorer::targetOptions();
    for (uint32_t i = 0; i < stellar_explorer::kMaximumTargets; ++i)
        if (options[i].naifId == naifId) return &options[i];
    return nullptr;
}

static const stellar_native::Segment* target_segment(int32_t naifId) {
    for (uint32_t i = 0; i < g_ephemeris.segmentCount; ++i)
        if (g_ephemeris.segments[i].targetId == naifId) return &g_ephemeris.segments[i];
    return nullptr;
}

static const char* display_status(stellar_native::Error error) {
    switch (error) {
    case stellar_native::Error::Ok: return "successful";
    case stellar_native::Error::ReadFailure: return "ephemeris resource read failed or is missing";
    case stellar_native::Error::DatasetSizeMismatch: return "DE440s resource size mismatch";
    case stellar_native::Error::DatasetHashMismatch: return "DE440s authentication failed";
    case stellar_native::Error::InvalidHeader: return "DE440s header is invalid";
    case stellar_native::Error::UnsupportedFormat: return "DE440s format is unsupported";
    case stellar_native::Error::InvalidIndex: return "DE440s target or center index is invalid";
    case stellar_native::Error::BodyUnavailable: return "unsupported target in the selected DE440s data";
    case stellar_native::Error::EpochOutOfCoverage: return "epoch outside DE440s coverage; no extrapolation";
    case stellar_native::Error::InvalidEpoch: return "invalid ET/TDB epoch";
    case stellar_native::Error::InvalidRecord: return "DE440s record is invalid";
    case stellar_native::Error::InvalidArgument: return "invalid calculation request";
    case stellar_native::Error::NotInitialized: return "DE440s data is not initialized";
    }
    return "calculation failed; see diagnostic record";
}

static int32_t selected_target_id(const AppData& data) {
    if (data.explorer.selectedTargetIndex >= data.targetCount) return 0;
    return data.targetIds[data.explorer.selectedTargetIndex];
}

static void make_result_log(const AppData& data, char* output, uint32_t capacity,
                            uint32_t positionDigits = 3) {
    if (!output || capacity == 0u) return;
    output[0] = '\0';
    uint32_t length = 0u;
    const int32_t targetId = selected_target_id(data);
    const stellar_explorer::TargetOption* option = target_option(targetId);
    const stellar_native::Segment* segment = target_segment(targetId);
    char epoch[48];
    if (!format_signed_fixed(data.explorer.etTdbSeconds, 6u, epoch, sizeof(epoch)))
        copy_text(epoch, sizeof(epoch), "unavailable");
    if (!append_text(output, capacity, &length, "STELLAR_NAVIGATOR_EPHEMERIS status=") ||
        !append_text(output, capacity, &length, data.available ? "available" : "unavailable") ||
        !append_text(output, capacity, &length, " body=") ||
        !append_text(output, capacity, &length, option ? option->label : "unsupported") ||
        !append_text(output, capacity, &length, " target_naif=") ||
        !append_int32(output, capacity, &length, targetId) ||
        !append_text(output, capacity, &length, " center=") ||
        !append_text(output, capacity, &length, segment ? segment->centerBodyId : "unknown") ||
        !append_text(output, capacity, &length, " center_naif=") ||
        !append_int32(output, capacity, &length, segment ? segment->centerId : -1) ||
        !append_text(output, capacity, &length, " origin=ssb origin_naif=0 et_tdb_s=") ||
        !append_text(output, capacity, &length, epoch) ||
        !append_text(output, capacity, &length, " frame=J2000_SSB units=km")) return;
    if (data.available) {
        char x[48], y[48], z[48];
        const stellar_native::Vector3& position = data.frame.ssb[data.explorer.selectedTargetIndex];
        if (!format_fixed(position.x, positionDigits, x, sizeof(x)) ||
            !format_fixed(position.y, positionDigits, y, sizeof(y)) ||
            !format_fixed(position.z, positionDigits, z, sizeof(z))) return;
        if (!append_text(output, capacity, &length, " position_km=(") ||
            !append_text(output, capacity, &length, x) ||
            !append_text(output, capacity, &length, ",") ||
            !append_text(output, capacity, &length, y) ||
            !append_text(output, capacity, &length, ",") ||
            !append_text(output, capacity, &length, z) ||
            !append_text(output, capacity, &length, ") sha256=") ||
            !append_text(output, capacity, &length, stellar_native::datasetSha256())) return;
    } else {
        append_text(output, capacity, &length, " error=");
        append_text(output, capacity, &length, stellar_native::errorText(data.error));
    }
}

static bool draw_label(gx_app_context* app, gx_handle window, int x, int y, const char* text) {
    return gx_draw_label(app, window, x, y, text) == GX_OK;
}

static bool draw_panel(gx_app_context* app, gx_handle window, gx_rect rect, gx_color color) {
    return gx_draw_panel(app, window, rect, color) == GX_OK;
}

static bool draw_button(gx_app_context* app, gx_handle window, gx_rect rect, const char* label) {
    return draw_panel(app, window, rect, 0x404A59u) &&
        draw_label(app, window, rect.x + 12, rect.y + 7, label);
}

// Rasterize a clipped segment as horizontal or vertical runs of native rectangles.
static bool draw_line(gx_app_context* app, gx_handle window, stellar_view::Point a,
                      stellar_view::Point b, gx_color color) {
    int dx=b.x-a.x, dy=b.y-a.y;
    const int sx=dx<0?-1:1, sy=dy<0?-1:1;
    if (dx<0) dx=-dx;
    if (dy<0) dy=-dy;
    if (dx==0 && dy==0) return true;
    const bool horizontal=dx>=dy;
    const int major=horizontal?dx:dy, minor=horizontal?dy:dx;
    int x=a.x, y=a.y, rx=x, ry=y, error=major/2;
    bool ok=true;
    for (int i=0;i<=major;++i) {
        const bool end=i==major;
        int nx=x, ny=y;
        if (!end) {
            if (horizontal) nx+=sx; else ny+=sy;
            error-=minor;
            if (error<0) {
                if (horizontal) ny+=sy; else nx+=sx;
                error+=major;
            }
        }
        if (end || (horizontal ? ny!=y : nx!=x)) {
            const int left=rx<x?rx:x, top=ry<y?ry:y;
            const int width=(rx>x?rx-x:x-rx)+1, height=(ry>y?ry-y:y-ry)+1;
            if (!draw_panel(app,window,{left,top,width,height},color)) ok=false;
            rx=nx; ry=ny;
        }
        x=nx; y=ny;
    }
    return ok;
}

static const gx_color kPastColor=0x58AFC8u;
static const gx_color kFutureColor=0xF0AA59u;
static bool draw_trail(gx_app_context* app, gx_handle window, const AppData& data) {
    const stellar_trail::Trail& trail = data.trails.current();
    if (!data.available || trail.status != stellar_trail::Status::Ready) return true;
    bool ok=true;
    const double radius=data.focus?500000.0:1000000000.0;
    for (uint32_t i=1;i<stellar_trail::kSamples;++i) {
        stellar_view::Point a={}, b={};
        if (stellar_frame::mapSegment(trail.positions[i-1],trail.positions[i],data.projection,
                                          kViewport,radius,&a,&b) &&
            !draw_line(app,window,a,b,i<=stellar_trail::kHalfIntervals?kPastColor:kFutureColor))
            ok=false;
    }
    return ok;
}

static bool map_points(const AppData& data, stellar_view::Point* points, bool* visible) {
    if (!data.available) return false;
    const int32_t origin = data.focus ? 3 : 10;
    uint32_t center = 0;
    while (center < data.targetCount && data.targetIds[center] != origin) ++center;
    if (center == data.targetCount) return false;
    const double radius = data.focus ? 500000.0 : 1000000000.0;
    for (uint32_t i = 0; i < data.targetCount; ++i) {
        visible[i] = stellar_frame::mapPoint(data.frame.ssb[i], data.frame.ssb[center], data.projection,
            kViewport, radius, &points[i], 5);
    }
    return true;
}

static const char* playback_status(const AppData& data) {
    using stellar_playback::Stop;
    switch (data.playback.stop) {
    case Stop::None: return "";
    case Stop::Coverage: return "DE440s limit reached. Choose the other direction.";
    case Stop::ClockUnavailable: return "Playback clock unavailable";
    case Stop::ClockInvalid: return "Playback clock moved backward";
    case Stop::Evaluation: return display_status(data.error);
    case Stop::TrailFailure: return stellar_trail::statusText(data.trailFailure);
    }
    return "";
}

static void refresh_utc(AppData& data) {
    data.utcAvailable = stellar_calendar::etToUtc(data.calendar, data.explorer.etTdbSeconds,
        data.utc, sizeof(data.utc)) == stellar_calendar::Status::Ok;
    if (!data.utcAvailable) data.utc[0]=0;
}

static bool draw_date_entry(gx_app_context* app, gx_handle window, const AppData& data) {
    if (!data.dateEntry.open) return true;
    bool ok=draw_panel(app,window,kDateDialog,0x40516Au);
    if (!draw_label(app,window,72,211,"Jump to UTC | YYYY-MM-DD HH:MM:SS")) ok=false;
    if (!draw_panel(app,window,kDateField,data.dateEntry.replace ? 0x385572u : 0x142033u)) ok=false;
    char text[stellar_calendar::kTextCapacity];
    copy_text(text,sizeof(text),data.dateEntry.text);
    uint32_t length=static_cast<uint32_t>(data.dateEntry.length);
    append_text(text,sizeof(text),&length," UTC");
    if (!draw_label(app,window,82,254,text)) ok=false;
    if (!draw_label(app,window,72,288,data.dateFailure ? data.dateFailure :
        data.dateEntry.status == stellar_calendar::Status::Ok
            ? "Type to replace | Enter to go | Esc to cancel"
            : stellar_calendar::statusText(data.dateEntry.status))) ok=false;
    if (!draw_button(app,window,kDateGo,"Go")) ok=false;
    if (!draw_button(app,window,kDateCancel,"Cancel")) ok=false;
    return ok;
}

static bool draw_content(gx_app_context* app, gx_handle window, const AppData& data) {
    bool ok = true;
    const gx_rect background = {8, 8, 624, 464};
    const gx_rect map = {kViewport.x, kViewport.y, kViewport.width, kViewport.height};
    const gx_rect info = {18, 373, 604, 72};
    if (!draw_panel(app, window, background, 0x142033u)) ok = false;
    if (!draw_label(app, window, 24, 30, "STELLAR NAVIGATOR | Solar System Position Viewer")) ok = false;
    if (!draw_button(app,window,kDateButton,"Date [D]")) ok=false;
    if (!draw_button(app, window, kPreviousBodyButton, "Prev")) ok = false;
    if (!draw_button(app, window, kNextBodyButton, "Next")) ok = false;
    if (!draw_button(app, window, kProjectionButton,
        data.projection == stellar_frame::Projection::Equatorial ? "Ecliptic [P]" : "Equatorial [P]")) ok=false;
    if (!draw_button(app, window, kPreviousDayButton, "- Day")) ok = false;
    if (!draw_button(app, window, kNextDayButton, "+ Day")) ok = false;
    if (!draw_button(app, window, kResetButton, "Reset")) ok = false;
    if (!draw_button(app, window, kModeButton, data.focus ? "Show overview" : "Earth-Moon focus")) ok = false;
    char line[128], number[48];
    uint32_t used = 0;
    line[0]=0;
    append_text(line,sizeof(line),&used,"Trail: ");
    append_text(line,sizeof(line),&used,stellar_trail::label(data.duration));
    if (!draw_button(app,window,kTrailButton,line)) ok=false;
    if (!draw_button(app,window,kPlayButton,data.playback.playing ? "Pause [Space]" : "Play [Space]")) ok=false;
    if (!draw_button(app,window,kReverseButton,"Reverse [B]")) ok=false;
    if (!draw_button(app,window,kForwardButton,"Forward [F]")) ok=false;
    if (!draw_button(app,window,kSlowerButton,"Slower [-]")) ok=false;
    if (!draw_button(app,window,kFasterButton,"Faster [=]")) ok=false;
    line[0]=0;
    used=0;
    append_text(line,sizeof(line),&used,data.playback.playing ? "Playing | " : "Paused | ");
    append_text(line,sizeof(line),&used,data.playback.direction == stellar_playback::kForward
        ? "Forward | " : "Reverse | ");
    append_text(line,sizeof(line),&used,stellar_playback::kRates[data.playback.rate].label);
    if (!draw_label(app,window,350,173,line)) ok=false;
    line[0] = 0;
    used=0;
    append_text(line, sizeof(line), &used, "ET/TDB: ");
    if (format_signed_fixed(data.explorer.etTdbSeconds, 6, number, sizeof(number)))
        append_text(line, sizeof(line), &used, number);
    append_text(line, sizeof(line), &used, " s past J2000");
    if (!draw_label(app, window, 24, 173, line)) ok = false;
    if (!draw_panel(app, window, map, 0x0B1728u)) ok = false;
    if (!draw_panel(app, window, {24,262,310,1}, 0x34445Au)) ok = false;
    if (!draw_panel(app, window, {179,181,1,163}, 0x34445Au)) ok = false;
    if (!draw_label(app, window, 350, 192,
        data.focus ? "Focus | 500,000 km radius" : "Overview | 1e9 km radius")) ok = false;
    if (!draw_trail(app,window,data)) ok=false;
    stellar_view::Point points[6];
    bool visible[6];
    const bool mapped = map_points(data, points, visible);
    if (mapped) {
        static const gx_color colors[6] = {0xFFC34Au,0x59C7E8u,0xC6D1E1u,0xEF8669u,0xC59BE8u,0x77D6A3u};
        for (unsigned pass=0; pass<2; ++pass) {
            for (uint32_t i=0; i<data.targetCount; ++i) {
                if (!visible[i] || ((i == data.explorer.selectedTargetIndex) != (pass == 1))) continue;
                const int x=points[i].x, y=points[i].y;
                if (pass == 1 && !draw_panel(app, window, {x-5,y-5,11,11}, 0xFFFFFFu)) ok = false;
                if (!draw_panel(app, window, {x-2,y-2,5,5}, colors[i])) ok = false;
            }
        }
    }
    static const gx_color legendColors[6] = {0xFFC34Au,0x59C7E8u,0xC6D1E1u,0xEF8669u,0xC59BE8u,0x77D6A3u};
    const stellar_explorer::TargetOption* options = stellar_explorer::targetOptions();
    for (uint32_t i=0; i<data.targetCount; ++i) {
        int y=kLegendTop+15+static_cast<int>(i)*kLegendRowHeight;
        if (i == data.explorer.selectedTargetIndex &&
            !draw_panel(app, window, {344,y-15,274,kLegendRowHeight}, 0x385572u)) ok = false;
        const char* label = "Unknown";
        for (uint32_t j=0; j<6; ++j) if (options[j].naifId == data.targetIds[i]) label=options[j].label;
        if (!draw_panel(app, window, {350,y-10,7,7}, legendColors[i])) ok = false;
        if (!draw_label(app, window, 365, y, label)) ok = false;
    }
    if (!draw_label(app, window, 24, 352, data.projection == stellar_frame::Projection::Equatorial
        ? "J2000 equatorial X-Y | +Y up" : "J2000 mean ecliptic X-Y | +Y up")) ok = false;
    if (!draw_panel(app,window,{350,330,12,8},kPastColor) ||
        !draw_label(app,window,370,340,"Past") ||
        !draw_panel(app,window,{440,330,12,8},kFutureColor) ||
        !draw_label(app,window,460,340,"Future")) ok=false;
    if (!draw_label(app,window,350,359,data.focus ? "Origin: moving Earth-Moon barycenter" : "Origin: Sun")) ok=false;
    if (!draw_panel(app, window, info, 0x202E42u)) ok = false;
    line[0]=0; used=0;
    append_text(line,sizeof(line),&used,"J2000 equatorial SSB km | ");
    const stellar_explorer::TargetOption* option = target_option(selected_target_id(data));
    append_text(line,sizeof(line),&used,option ? option->label : "Unavailable");
    append_text(line,sizeof(line),&used," | NAIF ");
    append_uint64(line,sizeof(line),&used,static_cast<uint64_t>(selected_target_id(data)));
    if (!draw_label(app,window,24,387,line)) ok=false;
    if (data.available) {
        const stellar_native::Vector3& position = data.frame.ssb[data.explorer.selectedTargetIndex];
        const double values[3] = {position.x, position.y, position.z};
        const char* names[3] = {"X: ","Y: ","Z: "};
        for (uint32_t i=0;i<3;++i) {
            line[0]=0; used=0;
            append_text(line,sizeof(line),&used,names[i]);
            if (format_fixed(values[i],3,number,sizeof(number))) append_text(line,sizeof(line),&used,number);
            if (!draw_label(app,window,24+static_cast<int>(i)*200,411,line)) ok=false;
        }
        line[0]=0; used=0;
        const char* stop=playback_status(data);
        append_text(line,sizeof(line),&used,"DE440s | ");
        append_text(line,sizeof(line),&used,*stop ? stop : stellar_trail::statusText(data.trails.current().status));
        if (data.focus && mapped && !visible[data.explorer.selectedTargetIndex])
            append_text(line,sizeof(line),&used," | target outside view");
        if (!draw_label(app,window,24,433,line)) ok=false;
    } else {
        if (!draw_label(app,window,24,411,display_status(data.error))) ok=false;
    }
    line[0]=0; used=0;
    append_text(line,sizeof(line),&used,"UTC: ");
    append_text(line,sizeof(line),&used,data.utcAvailable ? data.utc : "unavailable (outside conversion range)");
    if (data.utcAvailable) append_text(line,sizeof(line),&used," | conversion valid");
    if (!draw_label(app,window,24,459,line)) ok=false;
    if (!draw_date_entry(app,window,data)) ok=false;
    return ok;
}

static bool recalculate(gx_app_context* app, AppData& data, double et) {
    if (!data.datasetReady) return false;
    emit_stage(app, "ephemeris-evaluation-start", false, 0u);
    data.error = stellar_viewer::evaluate(&g_ephemeris, data.targetIds, data.targetCount,
        data.coverage, et, data.records, data.frame);
    emit_stage(app, "ephemeris-evaluation-complete-error-code", true, static_cast<uint64_t>(data.error));
    if (data.error != stellar_native::Error::Ok) return false;
    data.explorer.etTdbSeconds = et;
    data.available = true;
    refresh_utc(data);
    return true;
}

static void initialize_explorer(gx_app_context* app, AppData* data, FileSource* source,
                                ProgressContext* progress) {
    data->duration=stellar_trail::Duration::Off;
    data->trails.clear();
    stellar_native::clearRecordCache(&data->records);
    stellar_playback::reset(data->playback);
    data->pending = false;
    data->focus = false;
    data->projection = stellar_frame::Projection::Equatorial;
    data->calendar=stellar_calendar::builtInTable();
    stellar_calendar::closeEntry(data->dateEntry);
    data->dateFailure=nullptr;
    data->targetCount = 0u;
    data->datasetReady = false;
    data->available = false;
    data->error = stellar_native::Error::ReadFailure;
    data->explorer.selectedTargetIndex = 0u;
    data->explorer.etTdbSeconds = stellar_explorer::kDefaultEpochEtTdbSeconds;
    refresh_utc(*data);

    uint32_t exists = 0u;
    emit_stage(app, "ephemeris-file-check-start", false, 0u);
    const gx_result existsResult = native_file_exists(app, kDataPath, &exists);
    if (existsResult == GX_OK && exists == 0u) return;
    if (existsResult != GX_OK && existsResult != GX_ERROR_UNSUPPORTED) return;
    emit_stage(app, "ephemeris-file-present", false, 0u);

    source->app = app;
    source->path = kDataPath;
    progress->app = app;
    const stellar_native::Reader reader = {
        native_read_at, source, stellar_native::kDatasetBytes, native_progress, progress
    };
    emit_stage(app, "ephemeris-initialize-start", false, 0u);
    data->error = stellar_native::initialize(&g_ephemeris, &reader);
    emit_stage(app, "ephemeris-initialize-complete-error-code", true,
        static_cast<uint64_t>(data->error));
    if (data->error != stellar_native::Error::Ok) return;

    const stellar_explorer::TargetOption* options = stellar_explorer::targetOptions();
    for (uint32_t i = 0; i < stellar_explorer::kMaximumTargets; ++i)
        data->targetIds[i] = options[i].naifId;
    data->error = stellar_viewer::coverage(&g_ephemeris, data->targetIds,
        stellar_explorer::kMaximumTargets, data->coverage);
    if (data->error != stellar_native::Error::Ok) return;
    data->targetCount = stellar_explorer::kMaximumTargets;
    data->datasetReady = true;
    stellar_explorer::initialize(&data->explorer, data->targetCount);
    recalculate(app, *data, data->explorer.etTdbSeconds);
}

static stellar_view::Mode view_mode(const AppData& data) {
    return data.focus ? stellar_view::Mode::EarthMoon : stellar_view::Mode::Overview;
}

static stellar_trail::Key trail_key(const AppData& data, double et) {
    return {&g_ephemeris, selected_target_id(data), et, data.duration, view_mode(data)};
}

static void discard_pending(AppData& data) {
    data.pending = false;
    stellar_trail::clear(&data.trails.pending());
}

static void stop_playback(AppData& data, stellar_playback::Stop reason = stellar_playback::Stop::None) {
    stellar_playback::pause(data.playback, reason);
    discard_pending(data);
}

enum class Action { None, Previous, Next, Select, Earlier, Later, Reset, View, Trail, Projection, Date,
                    PlayPause, Reverse, Forward, Slower, Faster };

static Action key_action(const gx_event& event) {
    if (event.type != GX_EVENT_KEY || event.param2 != GX_KEY_ACTION_DOWN) return Action::None;
    switch (event.param1) {
    case GX_KEY_LEFT: return Action::Previous;
    case GX_KEY_RIGHT: return Action::Next;
    case GX_KEY_DOWN: case '[': case '{': return Action::Earlier;
    case GX_KEY_UP: case ']': case '}': return Action::Later;
    case 'r': case 'R': return Action::Reset;
    case 'm': case 'M': return Action::View;
    case 'p': case 'P': return Action::Projection;
    case 'd': case 'D': return Action::Date;
    case 't': case 'T': return Action::Trail;
    case ' ': return Action::PlayPause;
    case 'b': case 'B': return Action::Reverse;
    case 'f': case 'F': return Action::Forward;
    case '-': case '_': return Action::Slower;
    case '=': case '+': return Action::Faster;
    default: return Action::None;
    }
}

static Action mouse_action(const gx_event& event, const AppData& data, uint32_t& selected) {
    if (!gx_mouse_is_left_down(&event)) return Action::None;
    static const struct { gx_rect rect; Action action; } buttons[] = {
        {kPreviousBodyButton, Action::Previous}, {kNextBodyButton, Action::Next},
        {kPreviousDayButton, Action::Earlier}, {kNextDayButton, Action::Later},
        {kResetButton, Action::Reset}, {kModeButton, Action::View}, {kTrailButton, Action::Trail},
        {kProjectionButton, Action::Projection},
        {kDateButton, Action::Date},
        {kPlayButton, Action::PlayPause}, {kReverseButton, Action::Reverse},
        {kForwardButton, Action::Forward}, {kSlowerButton, Action::Slower}, {kFasterButton, Action::Faster},
    };
    for (const auto& button : buttons)
        if (gx_rect_contains(button.rect, event.param1, event.param2)) return button.action;
    if (!data.available) return Action::None;
    if (gx_rect_contains({344,kLegendTop,274,kLegendRowHeight * static_cast<int>(data.targetCount)},
                         event.param1, event.param2)) {
        selected = static_cast<uint32_t>((event.param2 - kLegendTop) / kLegendRowHeight);
        return Action::Select;
    }
    if (gx_rect_contains({kViewport.x,kViewport.y,kViewport.width,kViewport.height},
                         event.param1,event.param2)) {
        stellar_view::Point points[stellar_explorer::kMaximumTargets];
        bool visible[stellar_explorer::kMaximumTargets];
        if (map_points(data, points, visible)) {
            const int hit = stellar_view::hit(points, visible, data.targetCount, event.param1, event.param2);
            if (hit >= 0) {
                selected = static_cast<uint32_t>(hit);
                return Action::Select;
            }
        }
    }
    return Action::None;
}

static void update_trail(AppData& data) {
    discard_pending(data);
    if (!data.available) return;
    data.duration = stellar_trail::forMode(data.duration, view_mode(data));
    stellar_trail::begin(&data.trails.current(), trail_key(data, data.explorer.etTdbSeconds));
}

static void stop_for_error(AppData& data) {
    stop_playback(data, data.error == stellar_native::Error::EpochOutOfCoverage
        ? stellar_playback::Stop::Coverage : stellar_playback::Stop::Evaluation);
}

// Evaluate into the unpublished frame before changing any visible viewer state.
static const char* submit_date(AppData& data) {
    double et=0;
    data.dateFailure=nullptr;
    if (stellar_calendar::entryToEt(data.dateEntry,data.calendar,&et) != stellar_calendar::Status::Ok)
        return "date-rejected";
    if (!data.datasetReady) {
        data.dateFailure="DE440s is unavailable";
        return "date-rejected";
    }
    if (et<data.coverage.first || et>data.coverage.last) {
        data.dateFailure="Date outside DE440s coverage";
        return "date-rejected";
    }
    const auto error=stellar_viewer::evaluate(&g_ephemeris,data.targetIds,data.targetCount,
        data.coverage,et,data.records,data.pendingFrame);
    if (error != stellar_native::Error::Ok) {
        data.dateFailure=display_status(error);
        return "date-rejected";
    }
    stop_playback(data);
    stellar_viewer::copyFrame(data.frame,data.pendingFrame,data.targetCount);
    data.explorer.etTdbSeconds=et;
    data.error=stellar_native::Error::Ok;
    data.available=true;
    refresh_utc(data);
    stellar_calendar::closeEntry(data.dateEntry);
    data.dateFailure=nullptr;
    update_trail(data);
    return "date-jump";
}

static const char* handle_date_event(const gx_event& event, AppData& data, bool focused) {
    if (event.type == GX_EVENT_KEY && focused && event.param2 == GX_KEY_ACTION_DOWN) {
        if (event.param1 == GX_KEY_ESCAPE) {
            stellar_calendar::closeEntry(data.dateEntry);
            data.dateFailure=nullptr;
            return "date-cancel";
        }
        if (event.param1 == 10 || event.param1 == 13) return submit_date(data);
        if ((event.param3 & GX_KEY_MOD_CTRL) && (event.param1=='a' || event.param1=='A')) {
            stellar_calendar::selectAll(data.dateEntry);
            return "date-edit";
        }
        if (!(event.param3 & (GX_KEY_MOD_CTRL|GX_KEY_MOD_ALT)) &&
            stellar_calendar::editEntry(data.dateEntry,event.param1)) {
            data.dateFailure=nullptr;
            return "date-edit";
        }
    }
    if (gx_mouse_is_left_down(&event)) {
        if (gx_rect_contains(kDateGo,event.param1,event.param2)) return submit_date(data);
        if (gx_rect_contains(kDateCancel,event.param1,event.param2)) {
            stellar_calendar::closeEntry(data.dateEntry);
            data.dateFailure=nullptr;
            return "date-cancel";
        }
        if (gx_rect_contains(kDateField,event.param1,event.param2)) {
            stellar_calendar::selectAll(data.dateEntry);
            return "date-edit";
        }
    }
    return nullptr;
}

// Mouse and keyboard dispatch the same actions before any new playback work.
static const char* apply_action(gx_app_context* app, AppData& data, Action action, uint32_t selected) {
    using namespace stellar_playback;
    switch (action) {
    case Action::Date:
        stellar_calendar::openEntry(data.dateEntry,data.utcAvailable ? data.utc : nullptr);
        data.dateFailure=nullptr;
        return "date-open";
    case Action::PlayPause:
        if (data.playback.playing) {
            stop_playback(data);
            return "pause";
        }
        if (!has_clock(app)) stop_playback(data, Stop::ClockUnavailable);
        else if (!data.available) stop_playback(data, Stop::Evaluation);
        else {
            update_trail(data);
            start(data.playback, data.explorer.etTdbSeconds, app_ticks_ms(app));
        }
        return data.playback.playing ? "play" : "stop";
    case Action::Reverse: case Action::Forward: {
        const int direction = action == Action::Forward ? kForward : kReverse;
        if (data.playback.direction == direction) return nullptr;
        data.playback.direction = direction;
        discard_pending(data);
        if (data.playback.playing) start(data.playback, data.explorer.etTdbSeconds, app_ticks_ms(app));
        else if (data.playback.stop == Stop::Coverage) data.playback.stop = Stop::None;
        return "direction";
    }
    case Action::Slower: case Action::Faster: {
        const uint32_t next = action == Action::Faster ? data.playback.rate + 1 : data.playback.rate - 1;
        if (next >= kRateCount) return nullptr;
        data.playback.rate = next;
        discard_pending(data);
        if (data.playback.playing) start(data.playback, data.explorer.etTdbSeconds, app_ticks_ms(app));
        return "rate";
    }
    case Action::Reset: {
        stop_playback(data);
        stellar_calendar::closeEntry(data.dateEntry);
        data.dateFailure=nullptr;
        reset(data.playback);
        stellar_explorer::State defaults = {};
        if (stellar_explorer::reset(&defaults, data.targetCount) &&
            recalculate(app, data, defaults.etTdbSeconds)) {
            data.explorer = defaults;
            data.focus = false;
            data.projection = stellar_frame::Projection::Equatorial;
            data.duration = stellar_trail::Duration::Off;
            data.trails.clear();
        } else stop_for_error(data);
        return "reset";
    }
    case Action::Earlier: case Action::Later: {
        stop_playback(data);
        stellar_explorer::State candidate = data.explorer;
        if (stellar_explorer::stepEpoch(&candidate, action == Action::Later ? 1 : -1) &&
            recalculate(app, data, candidate.etTdbSeconds)) update_trail(data);
        else stop_for_error(data);
        return "step";
    }
    case Action::Previous: case Action::Next:
        if (!stellar_explorer::stepTarget(&data.explorer, action == Action::Next ? 1 : -1,
                                         data.targetCount)) return nullptr;
        break;
    case Action::Select:
        if (data.explorer.selectedTargetIndex == selected) return nullptr;
        stellar_explorer::selectTarget(&data.explorer, selected, data.targetCount);
        break;
    case Action::View:
        data.focus = !data.focus;
        break;
    case Action::Trail:
        data.duration = stellar_trail::nextForMode(data.duration, view_mode(data));
        break;
    case Action::Projection:
        data.projection = data.projection == stellar_frame::Projection::Equatorial
            ? stellar_frame::Projection::Ecliptic : stellar_frame::Projection::Equatorial;
        // Screen geometry is produced on demand; astronomical frames and trails remain valid.
        return "projection";
    case Action::None:
        return nullptr;
    }
    update_trail(data);
    return "view";
}

static void log_trail(gx_app_context* app, const AppData& data) {
    if (!app || !app->host || !app->host->log) return;
    const stellar_trail::Trail& trail = data.trails.current();
    char line[256]={}, number[48];
    uint32_t used=0;
    append_text(line,sizeof(line),&used,"STELLAR_NAVIGATOR_TRAIL status=");
    append_text(line,sizeof(line),&used,trail.status==stellar_trail::Status::Ready
        ? "ready" : trail.status==stellar_trail::Status::Off ? "off" : "failed");
    append_text(line,sizeof(line),&used," target_naif=");
    append_int32(line,sizeof(line),&used,selected_target_id(data));
    append_text(line,sizeof(line),&used," et_tdb_s=");
    if (format_signed_fixed(data.explorer.etTdbSeconds,6,number,sizeof(number)))
        append_text(line,sizeof(line),&used,number);
    append_text(line,sizeof(line),&used," days_each=");
    append_uint64(line,sizeof(line),&used,static_cast<uint64_t>(stellar_trail::days(data.duration)));
    append_text(line,sizeof(line),&used," origin_naif=");
    append_uint64(line,sizeof(line),&used,data.focus?3u:10u);
    append_text(line,sizeof(line),&used," samples=");
    append_uint64(line,sizeof(line),&used,trail.completed);
    append_text(line,sizeof(line),&used," result=");
    append_text(line,sizeof(line),&used,stellar_trail::statusText(trail.status));
    app->host->log(app,line);
}

static void log_playback(gx_app_context* app, const AppData& data, const char* event) {
    char line[384], epoch[48];
    line[0] = 0;
    uint32_t used = 0;
    auto string = [&](const char* label, const char* value) {
        append_text(line, sizeof(line), &used, label);
        append_text(line, sizeof(line), &used, value);
    };
    auto number = [&](const char* label, uint64_t value) {
        append_text(line, sizeof(line), &used, label);
        append_uint64(line, sizeof(line), &used, value);
    };
    const auto& clock = data.playback;
    string("STELLAR_NAVIGATOR_PLAYBACK event=", event);
    string(" state=", clock.playing ? "playing" : "paused");
    string(" direction=", clock.direction == stellar_playback::kForward ? "forward" : "reverse");
    number(" rate=", stellar_playback::kRates[clock.rate].tdbSecondsPerSecond);
    if (format_signed_fixed(data.explorer.etTdbSeconds, 6, epoch, sizeof(epoch)))
        string(" et_tdb_s=", epoch);
    number(" origin=", data.focus ? 3 : 10);
    number(" days_each=", static_cast<uint64_t>(stellar_trail::days(data.duration)));
    number(" samples=", data.trails.current().completed);
    number(" ticks_ms=", app_ticks_ms(app));
    number(" reason=", static_cast<uint64_t>(clock.stop));
    if (event[0] == 'f') {
        number(" elapsed_ms=", data.proposalElapsed);
        number(" eval_ms=", data.frameCostMs);
        number(" build_ms=", app_ticks_ms(app) - data.proposalTick);
        number(" discarded_ms=", clock.discardedMs);
    }
    app->host->log(app, line);
}

static void log_calendar(gx_app_context* app, const AppData& data, const char* event) {
    char line[256]={}, value[48];
    uint32_t used=0;
    append_text(line,sizeof(line),&used,"STELLAR_NAVIGATOR_CALENDAR event=");
    append_text(line,sizeof(line),&used,event);
    append_text(line,sizeof(line),&used," utc=");
    if (data.utcAvailable) {
        copy_text(value,sizeof(value),data.utc);
        value[10]='T'; value[19]=0;
        append_text(line,sizeof(line),&used,value);
    } else append_text(line,sizeof(line),&used,"unavailable");
    if (format_signed_fixed(data.explorer.etTdbSeconds,6,value,sizeof(value))) {
        append_text(line,sizeof(line),&used," et_tdb_s=");
        append_text(line,sizeof(line),&used,value);
    }
    append_text(line,sizeof(line),&used,data.playback.playing ? " state=playing" : " state=paused");
    append_text(line,sizeof(line),&used,data.utcAvailable ? " conversion=valid" : " conversion=unavailable");
    append_text(line,sizeof(line),&used," target_naif=");
    append_int32(line,sizeof(line),&used,selected_target_id(data));
    append_text(line,sizeof(line),&used," input_status=");
    append_uint64(line,sizeof(line),&used,static_cast<uint64_t>(data.dateEntry.status));
    app->host->log(app,line);
}

static void log_projection(gx_app_context* app, const AppData& data) {
    if (!data.available) return;
    const int32_t origin = data.focus ? 3 : 10;
    uint32_t center=0;
    while (center<data.targetCount && data.targetIds[center]!=origin) ++center;
    if (center==data.targetCount) return;
    stellar_native::Vector3 relative={}, displayed={};
    if (!stellar_view::relative(data.frame.ssb[data.explorer.selectedTargetIndex],
                                data.frame.ssb[center],&relative) ||
        !stellar_frame::displayVector(relative,data.projection,&displayed)) return;
    char line[384], value[48];
    line[0]=0;
    uint32_t used=0;
    append_text(line,sizeof(line),&used,"STELLAR_NAVIGATOR_PROJECTION frame=");
    append_text(line,sizeof(line),&used,data.projection==stellar_frame::Projection::Equatorial
        ? "equatorial" : "ecliptic");
    append_text(line,sizeof(line),&used," origin_naif=");
    append_int32(line,sizeof(line),&used,origin);
    append_text(line,sizeof(line),&used," target_naif=");
    append_int32(line,sizeof(line),&used,selected_target_id(data));
    if (!format_signed_fixed(data.explorer.etTdbSeconds,6,value,sizeof(value))) return;
    append_text(line,sizeof(line),&used," et_tdb_s=");
    append_text(line,sizeof(line),&used,value);
    append_text(line,sizeof(line),&used," units=km xyz=(");
    const double values[3]={displayed.x,displayed.y,displayed.z};
    for (unsigned i=0;i<3;++i) {
        if (!format_fixed(values[i],6,value,sizeof(value))) return;
        if (i) append_text(line,sizeof(line),&used,",");
        append_text(line,sizeof(line),&used,value);
    }
    append_text(line,sizeof(line),&used,")");
    app->host->log(app,line);
}

static const char* service_playback(gx_app_context* app, AppData& data) {
    auto& clock = data.playback;
    if (!clock.playing) return nullptr;
    const uint64_t now = app_ticks_ms(app);
    if (!stellar_playback::observe(clock, now)) {
        discard_pending(data);
        return "stop";
    }
    const auto visibleStatus = data.trails.current().status;
    if (visibleStatus == stellar_trail::Status::Sampling) return nullptr;
    if (!stellar_viewer::publishable(visibleStatus)) {
        data.trailFailure = visibleStatus;
        stop_playback(data, stellar_playback::Stop::TrailFailure);
        return "stop";
    }
    if (!data.pending) {
        if (!stellar_playback::due(clock)) return nullptr;
        data.proposalElapsed = stellar_playback::frameElapsed(clock);
        const double et = stellar_playback::epoch(clock, data.proposalElapsed);
        data.error = stellar_viewer::evaluate(&g_ephemeris, data.targetIds, data.targetCount,
            data.coverage, et, data.records, data.pendingFrame);
        if (data.error != stellar_native::Error::Ok) {
            stop_for_error(data);
            return "stop";
        }
        data.proposalTick = now;
        data.frameCostMs = app_ticks_ms(app) - now;
        stellar_trail::begin(&data.trails.pending(), trail_key(data, et));
        data.pending = true;
    }
    auto& trail = data.trails.pending();
    stellar_trail::advance(&trail, &data.records);
    if (trail.status == stellar_trail::Status::Sampling) return nullptr;
    if (!stellar_viewer::publishable(trail.status)) {
        data.trailFailure = trail.status;
        stop_playback(data, stellar_playback::Stop::TrailFailure);
        return "stop";
    }
    data.explorer.etTdbSeconds = trail.key.epoch;
    stellar_viewer::copyFrame(data.frame, data.pendingFrame, data.targetCount);
    refresh_utc(data);
    data.trails.publish();
    discard_pending(data);
    clock.settledMs = clock.elapsedMs;
    return "frame";
}

} // namespace

extern "C" gx_result GX_CALL gx_main(gx_app_context* app) {
    if (!app || !app->host || app->apiVersion != GX_API_VERSION) return GX_ERROR_INVALID_ARGUMENT;
    const gx_host_calls* host = app->host;
    if (host->size < offsetof(gx_host_calls, file_read) + sizeof(host->file_read) ||
        !host->log || !host->request_window || !host->draw_text || !host->draw_rect ||
        !host->poll_event || !host->file_read) return GX_ERROR_UNSUPPORTED;

    emit_stage(app, "application-entry", false, 0u);
    static AppData data;
    FileSource source = {};
    ProgressContext progress = {};
    initialize_explorer(app, &data, &source, &progress);
    char resultLog[768];
    make_result_log(data, resultLog, sizeof(resultLog));
    emit_stage(app, "ephemeris-result-formatted", false, 0u);
    host->log(app, resultLog[0] ? resultLog : "STELLAR_NAVIGATOR_EPHEMERIS status=log-format-error");

    gx_handle window = 0;
    emit_stage(app, "window-creation-start", false, 0u);
    const gx_result windowResult = host->request_window(app, "Stellar Navigator SN11",
        kWindowWidth, kWindowHeight, &window);
    if (windowResult != GX_OK) {
        stellar_native::shutdown(&g_ephemeris);
        host->log(app, "STELLAR_NAVIGATOR_LIFECYCLE status=window-create-failed");
        return windowResult;
    }
    host->log(app, "STELLAR_NAVIGATOR_UI status=window-created");

    emit_stage(app, "initial-content-render-start", false, 0u);
    const bool firstDrawSucceeded = draw_content(app, window, data);
    host->log(app, firstDrawSucceeded
        ? "STELLAR_NAVIGATOR_UI status=initial-content-drawn"
        : "STELLAR_NAVIGATOR_UI status=initial-draw-failed");
    if (firstDrawSucceeded) emit_stage(app, "application-ready", false, 0u);
    log_playback(app, data, "launch");
    log_calendar(app,data,"launch");
    log_projection(app, data);
    bool done = false;
    bool focused = true;
    while (!done) {
        gx_event event;
        clear_event(&event);
        bool redraw = false;
        const char* operation = nullptr;
        const gx_result eventResult = host->poll_event(app, &event,
            data.pending || data.trails.current().status == stellar_trail::Status::Sampling
                ? 0 : data.playback.playing ? 50 : 500);
        if (eventResult == GX_OK && event.window == window) {
            if (gx_event_is_paint(&event)) {
                redraw = true;
            } else if (event.type == GX_EVENT_WINDOW_FOCUS || event.type == GX_EVENT_WINDOW_BLUR) {
                focused = event.type == GX_EVENT_WINDOW_FOCUS;
            } else if (gx_event_is_close(&event)) {
                done = true;
            } else if (data.dateEntry.open) {
                const bool resetKey=event.type==GX_EVENT_KEY && focused &&
                    event.param2==GX_KEY_ACTION_DOWN && (event.param1=='r' || event.param1=='R');
                const bool resetClick=gx_mouse_is_left_down(&event) &&
                    gx_rect_contains(kResetButton,event.param1,event.param2);
                operation=resetKey || resetClick ? apply_action(app,data,Action::Reset,0)
                    : handle_date_event(event,data,focused);
                redraw=operation != nullptr;
            } else if (focused && gx_event_is_escape_down(&event)) {
                done = true;
            } else {
                uint32_t selected = 0;
                const Action action = event.type == GX_EVENT_KEY && focused
                    ? key_action(event) : mouse_action(event, data, selected);
                operation = apply_action(app, data, action, selected);
                if (operation) {
                    redraw = true;
                    const auto status = data.trails.current().status;
                    if ((action == Action::Reset || action == Action::Trail) &&
                        status == stellar_trail::Status::Off) log_trail(app,data);
                    if (!stellar_viewer::publishable(status) && status != stellar_trail::Status::Sampling)
                        log_trail(app,data);
                }
            }
        } else if (eventResult != GX_OK && eventResult != GX_ERROR_TIMEOUT) {
            host->log(app, "STELLAR_NAVIGATOR_LIFECYCLE status=input-error");
            done = true;
        }
        if (done) break;
        if (data.trails.current().status == stellar_trail::Status::Sampling) {
            stellar_trail::advance(&data.trails.current(),&data.records);
            if (data.trails.current().status != stellar_trail::Status::Sampling) {
                redraw = true;
                log_trail(app,data);
            }
        }
        const char* update = operation ? nullptr : service_playback(app, data);
        if (update) redraw = true;
        if (redraw && !draw_content(app, window, data))
            host->log(app, "STELLAR_NAVIGATOR_UI status=redraw-failed");
        const bool editing=operation && operation[0]=='d' && operation[1]=='a' &&
            operation[2]=='t' && operation[3]=='e' && operation[4]=='-' && operation[5]=='e';
        if ((operation && !editing) || update) {
            const bool frame = update && update[0] == 'f';
            if (frame && data.duration != stellar_trail::Duration::Off) log_trail(app, data);
            const bool dateJump=operation && operation[0]=='d' && operation[1]=='a' &&
                operation[2]=='t' && operation[3]=='e' && operation[5]=='j';
            make_result_log(data, resultLog, sizeof(resultLog), frame || dateJump ? 6 : 3);
            host->log(app, resultLog[0] ? resultLog : "STELLAR_NAVIGATOR_EPHEMERIS status=log-format-error");
            log_playback(app, data, update ? update : operation);
            log_projection(app, data);
            if (operation && ((operation[0]=='d' && operation[1]=='a') ||
                              (operation[0]=='r' && operation[1]=='e' && operation[2]=='s')))
                log_calendar(app,data,operation);
        }
    }

    stop_playback(data);
    log_playback(app, data, "close");
    data.trails.clear();
    stellar_native::clearRecordCache(&data.records);
    stellar_native::shutdown(&g_ephemeris);
    host->log(app, "STELLAR_NAVIGATOR_LIFECYCLE status=initialized-evaluated-shutdown");
    if (host->exit) return host->exit(app, GX_OK);
    return GX_OK;
}
