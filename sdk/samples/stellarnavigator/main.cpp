#include "ephemeris_core.h"
#include "explorer_state.h"

#include <stddef.h>
#include <stdint.h>

#include <guidexos/ui.h>

namespace {

static const char kDataPath[] =
    "Astronomy.Ephemeris/Data/ephemeris_de440s_chebyshev.sn4bin";
static const int kWindowWidth = 640;
static const int kWindowHeight = 480;
static const gx_rect kPreviousBodyButton = { 34, 112, 112, 34 };
static const gx_rect kNextBodyButton = { 494, 112, 112, 34 };
static const gx_rect kPreviousDayButton = { 34, 216, 142, 34 };
static const gx_rect kResetButton = { 249, 216, 142, 34 };
static const gx_rect kNextDayButton = { 464, 216, 142, 34 };

struct AppData {
    stellar_explorer::State explorer;
    int32_t targetIds[stellar_explorer::kMaximumTargets];
    uint32_t targetCount;
    bool datasetReady;
    bool available;
    stellar_native::Error error;
    stellar_native::Vector3 positionKm;
    char status[160];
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

static uint64_t app_ticks_ms(gx_app_context* app) {
    if (!app || !app->host) return 0u;
    const gx_host_calls* host = app->host;
    if (host->size < offsetof(gx_host_calls, get_ticks_ms) + sizeof(host->get_ticks_ms) ||
        !host->get_ticks_ms) return 0u;
    return host->get_ticks_ms(app);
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

static const char* center_name(int32_t naifId) {
    return stellar_explorer::centerLabel(naifId);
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

static void make_result_log(const AppData& data, char* output, uint32_t capacity) {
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
        if (!format_fixed(data.positionKm.x, 3u, x, sizeof(x)) ||
            !format_fixed(data.positionKm.y, 3u, y, sizeof(y)) ||
            !format_fixed(data.positionKm.z, 3u, z, sizeof(z))) return;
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
    return gx_draw_button(app, window, rect, label, 0) == GX_OK;
}

static bool draw_content(gx_app_context* app, gx_handle window, const AppData& data) {
    const gx_rect background = { 8, 8, 624, 464 };
    const gx_rect bodyPanel = { 18, 72, 604, 84 };
    const gx_rect epochPanel = { 18, 166, 604, 96 };
    const gx_rect resultPanel = { 18, 272, 604, 142 };
    bool success = true;
    if (!draw_panel(app, window, background, 0x142033u)) success = false;
    if (!draw_label(app, window, 24, 30, "STELLAR NAVIGATOR SN11")) success = false;
    if (!draw_label(app, window, 24, 53, "Interactive DE440s ephemeris explorer")) success = false;
    if (!draw_panel(app, window, bodyPanel, 0x202E42u)) success = false;
    if (!draw_label(app, window, 34, 91, "Celestial body")) success = false;
    if (!draw_button(app, window, kPreviousBodyButton, "< Previous")) success = false;
    if (!draw_button(app, window, kNextBodyButton, "Next >")) success = false;

    char targetLine[96];
    targetLine[0] = '\0';
    uint32_t targetLength = 0u;
    const int32_t targetId = selected_target_id(data);
    const stellar_explorer::TargetOption* option = target_option(targetId);
    if (option && append_text(targetLine, sizeof(targetLine), &targetLength, option->label) &&
        append_text(targetLine, sizeof(targetLine), &targetLength, " (NAIF ") &&
        append_int32(targetLine, sizeof(targetLine), &targetLength, targetId) &&
        append_text(targetLine, sizeof(targetLine), &targetLength, ")")) {
        if (!draw_label(app, window, 171, 126, targetLine)) success = false;
    } else if (!draw_label(app, window, 171, 126, "No supported target available")) {
        success = false;
    }

    if (!draw_panel(app, window, epochPanel, 0x202E42u)) success = false;
    char epochLine[96];
    char epochValue[48];
    if (format_signed_fixed(data.explorer.etTdbSeconds, 6u, epochValue, sizeof(epochValue))) {
        epochLine[0] = '\0';
        uint32_t epochLength = 0u;
        if (append_text(epochLine, sizeof(epochLine), &epochLength, "Epoch ET/TDB: ") &&
            append_text(epochLine, sizeof(epochLine), &epochLength, epochValue) &&
            append_text(epochLine, sizeof(epochLine), &epochLength, " s past J2000")) {
            if (!draw_label(app, window, 34, 185, epochLine)) success = false;
        }
    } else if (!draw_label(app, window, 34, 185, "Epoch ET/TDB: invalid")) {
        success = false;
    }
    if (!draw_button(app, window, kPreviousDayButton, "- 1 day")) success = false;
    if (!draw_button(app, window, kResetButton, "Reset")) success = false;
    if (!draw_button(app, window, kNextDayButton, "+ 1 day")) success = false;

    if (!draw_panel(app, window, resultPanel, 0x202E42u)) success = false;
    if (!draw_label(app, window, 34, 291,
            "Coordinates: J2000 frame, solar-system barycenter origin (NAIF 0)")) success = false;
    const stellar_native::Segment* segment = target_segment(targetId);
    char centerLine[112];
    centerLine[0] = '\0';
    uint32_t centerLength = 0u;
    if (segment && append_text(centerLine, sizeof(centerLine), &centerLength, "Immediate center: ") &&
        append_text(centerLine, sizeof(centerLine), &centerLength, center_name(segment->centerId)) &&
        append_text(centerLine, sizeof(centerLine), &centerLength, " (NAIF ") &&
        append_int32(centerLine, sizeof(centerLine), &centerLength, segment->centerId) &&
        append_text(centerLine, sizeof(centerLine), &centerLength, ")")) {
        if (!draw_label(app, window, 34, 314, centerLine)) success = false;
    } else if (!draw_label(app, window, 34, 314, "Immediate center: unavailable")) {
        success = false;
    }

    if (data.available) {
        char line[72];
        char number[48];
        if (format_fixed(data.positionKm.x, 3u, number, sizeof(number))) {
            line[0] = '\0';
            uint32_t used = 0u;
            append_text(line, sizeof(line), &used, "X: ");
            append_text(line, sizeof(line), &used, number);
            append_text(line, sizeof(line), &used, " km");
            if (!draw_label(app, window, 34, 345, line)) success = false;
        }
        if (format_fixed(data.positionKm.y, 3u, number, sizeof(number))) {
            line[0] = '\0';
            uint32_t used = 0u;
            append_text(line, sizeof(line), &used, "Y: ");
            append_text(line, sizeof(line), &used, number);
            append_text(line, sizeof(line), &used, " km");
            if (!draw_label(app, window, 234, 345, line)) success = false;
        }
        if (format_fixed(data.positionKm.z, 3u, number, sizeof(number))) {
            line[0] = '\0';
            uint32_t used = 0u;
            append_text(line, sizeof(line), &used, "Z: ");
            append_text(line, sizeof(line), &used, number);
            append_text(line, sizeof(line), &used, " km");
            if (!draw_label(app, window, 434, 345, line)) success = false;
        }
        if (!draw_label(app, window, 34, 383, "Calculation: successful")) success = false;
    } else {
        if (!draw_label(app, window, 34, 350, "Position: unavailable")) success = false;
        char statusLine[104];
        statusLine[0] = '\0';
        uint32_t statusLength = 0u;
        if (append_text(statusLine, sizeof(statusLine), &statusLength, "Calculation: ") &&
            append_text(statusLine, sizeof(statusLine), &statusLength, display_status(data.error))) {
            if (!draw_label(app, window, 34, 383, statusLine)) success = false;
        }
    }

    if (data.datasetReady) {
        if (!draw_label(app, window, 24, 434, "DE440s SNEPH04B v1 authenticated by SHA-256")) success = false;
    } else {
        if (!draw_label(app, window, 24, 434, "DE440s resource unavailable; see calculation status")) success = false;
    }
    if (!draw_label(app, window, 24, 458,
            "Click controls or use Left/Right body, Up/Down day, R reset. Escape closes.")) success = false;
    return success;
}

static bool is_target_in_segments(int32_t targetId) {
    for (uint32_t i = 0; i < g_ephemeris.segmentCount; ++i)
        if (g_ephemeris.segments[i].targetId == targetId) return true;
    return false;
}

static void recalculate(gx_app_context* app, AppData* data) {
    data->available = false;
    data->positionKm = { 0.0, 0.0, 0.0 };
    if (!data->datasetReady) return;
    const int32_t targetId = selected_target_id(*data);
    emit_stage(app, "ephemeris-evaluation-start", false, 0u);
    data->error = stellar_native::evaluatePosition(&g_ephemeris, targetId,
        data->explorer.etTdbSeconds, &data->positionKm);
    emit_stage(app, "ephemeris-evaluation-complete-error-code", true,
        static_cast<uint64_t>(data->error));
    if (data->error == stellar_native::Error::Ok) {
        data->available = true;
        copy_text(data->status, sizeof(data->status), "successful");
    } else {
        copy_text(data->status, sizeof(data->status), stellar_native::errorText(data->error));
    }
}

static void initialize_explorer(gx_app_context* app, AppData* data, FileSource* source,
                                ProgressContext* progress) {
    data->targetCount = 0u;
    data->datasetReady = false;
    data->available = false;
    data->error = stellar_native::Error::ReadFailure;
    data->positionKm = { 0.0, 0.0, 0.0 };
    data->explorer.selectedTargetIndex = 0u;
    data->explorer.etTdbSeconds = stellar_explorer::kDefaultEpochEtTdbSeconds;
    copy_text(data->status, sizeof(data->status), "DE440s data file could not be read.");

    uint32_t exists = 0u;
    emit_stage(app, "ephemeris-file-check-start", false, 0u);
    const gx_result existsResult = native_file_exists(app, kDataPath, &exists);
    if (existsResult == GX_OK && exists == 0u) {
        copy_text(data->status, sizeof(data->status), "Required DE440s data file is missing.");
        return;
    }
    if (existsResult != GX_OK && existsResult != GX_ERROR_UNSUPPORTED) {
        copy_text(data->status, sizeof(data->status), "DE440s data availability check failed.");
        return;
    }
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
    if (data->error != stellar_native::Error::Ok) {
        copy_text(data->status, sizeof(data->status), stellar_native::errorText(data->error));
        return;
    }
    data->datasetReady = true;

    const stellar_explorer::TargetOption* options = stellar_explorer::targetOptions();
    for (uint32_t i = 0; i < stellar_explorer::kMaximumTargets; ++i) {
        if (is_target_in_segments(options[i].naifId) && data->targetCount < stellar_explorer::kMaximumTargets)
            data->targetIds[data->targetCount++] = options[i].naifId;
    }
    if (data->targetCount == 0u) {
        data->error = stellar_native::Error::BodyUnavailable;
        copy_text(data->status, sizeof(data->status), "No supported explorer targets are indexed.");
        return;
    }

    if (!stellar_explorer::initialize(&data->explorer, data->targetCount)) {
        data->error = stellar_native::Error::InvalidArgument;
        copy_text(data->status, sizeof(data->status), "Explorer state could not be initialized.");
        return;
    }
    for (uint32_t i = 0; i < data->targetCount; ++i) {
        if (data->targetIds[i] == 399) {
            stellar_explorer::selectTarget(&data->explorer, i, data->targetCount);
            break;
        }
    }
    copy_text(data->status, sizeof(data->status), "authenticated and indexed");
    recalculate(app, data);
}

static bool apply_target_step(AppData* data, int32_t direction) {
    return stellar_explorer::stepTarget(&data->explorer, direction, data->targetCount);
}

static bool apply_epoch_step(AppData* data, int32_t direction) {
    return stellar_explorer::stepEpoch(&data->explorer, direction);
}

static bool apply_reset(AppData* data) {
    if (!data || !stellar_explorer::reset(&data->explorer, data->targetCount)) return false;
    data->available = false;
    data->error = data->datasetReady
        ? stellar_native::Error::Ok : stellar_native::Error::ReadFailure;
    data->positionKm = { 0.0, 0.0, 0.0 };
    copy_text(data->status, sizeof(data->status), "reset to Earth geocenter and ET/TDB zero");
    return true;
}

static bool handle_mouse_action(const gx_event& event, AppData* data) {
    if (GX_MOUSE_ACTION(event.param3) != GX_MOUSE_ACTION_DOWN ||
        GX_MOUSE_BUTTON(event.param3) != GX_MOUSE_BUTTON_LEFT) return false;
    if (gx_rect_contains(kPreviousBodyButton, event.param1, event.param2))
        return apply_target_step(data, -1);
    if (gx_rect_contains(kNextBodyButton, event.param1, event.param2))
        return apply_target_step(data, 1);
    if (gx_rect_contains(kPreviousDayButton, event.param1, event.param2))
        return apply_epoch_step(data, -1);
    if (gx_rect_contains(kNextDayButton, event.param1, event.param2))
        return apply_epoch_step(data, 1);
    if (gx_rect_contains(kResetButton, event.param1, event.param2))
        return apply_reset(data);
    return false;
}

static bool handle_key_action(const gx_event& event, AppData* data) {
    if (event.type != GX_EVENT_KEY || event.param2 != GX_KEY_ACTION_DOWN) return false;
    if (event.param1 == GX_KEY_LEFT) return apply_target_step(data, -1);
    if (event.param1 == GX_KEY_RIGHT) return apply_target_step(data, 1);
    if (event.param1 == GX_KEY_UP || event.param1 == ']' || event.param1 == '}')
        return apply_epoch_step(data, 1);
    if (event.param1 == GX_KEY_DOWN || event.param1 == '[' || event.param1 == '{')
        return apply_epoch_step(data, -1);
    if (event.param1 == 'r' || event.param1 == 'R')
        return apply_reset(data);
    return false;
}

} // namespace

extern "C" gx_result GX_CALL gx_main(gx_app_context* app) {
    if (!app || !app->host || app->apiVersion != GX_API_VERSION) return GX_ERROR_INVALID_ARGUMENT;
    const gx_host_calls* host = app->host;
    if (host->size < offsetof(gx_host_calls, file_read) + sizeof(host->file_read) ||
        !host->log || !host->request_window || !host->draw_text || !host->draw_rect ||
        !host->poll_event || !host->file_read) return GX_ERROR_UNSUPPORTED;

    emit_stage(app, "application-entry", false, 0u);
    AppData data = {};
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
    bool done = false;
    while (!done) {
        gx_event event;
        clear_event(&event);
        const gx_result eventResult = host->poll_event(app, &event, 500);
        if (eventResult == GX_OK && event.window == window) {
            if (gx_event_is_paint(&event)) {
                if (!draw_content(app, window, data))
                    host->log(app, "STELLAR_NAVIGATOR_UI status=redraw-failed");
            } else if (gx_event_is_close(&event) || gx_event_is_escape_down(&event)) {
                done = true;
            } else if (handle_mouse_action(event, &data) || handle_key_action(event, &data)) {
                recalculate(app, &data);
                make_result_log(data, resultLog, sizeof(resultLog));
                host->log(app, resultLog[0] ? resultLog : "STELLAR_NAVIGATOR_EPHEMERIS status=log-format-error");
                if (!draw_content(app, window, data))
                    host->log(app, "STELLAR_NAVIGATOR_UI status=redraw-failed");
            }
        } else if (eventResult != GX_OK && eventResult != GX_ERROR_TIMEOUT) {
            host->log(app, "STELLAR_NAVIGATOR_LIFECYCLE status=input-error");
            done = true;
        }
    }

    stellar_native::shutdown(&g_ephemeris);
    host->log(app, "STELLAR_NAVIGATOR_LIFECYCLE status=initialized-evaluated-shutdown");
    if (host->exit) return host->exit(app, GX_OK);
    return GX_OK;
}
