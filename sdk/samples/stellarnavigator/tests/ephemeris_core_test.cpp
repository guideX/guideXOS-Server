#include "../ephemeris_core.h"
#include "../explorer_state.h"
#include "../position_view.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>

struct FileReader {
    std::ifstream file;
    uint64_t sizeLimit;
    uint64_t zeroProgressAt;
    uint32_t successfulDataReads;
    uint32_t zeroProgressReads;
    bool corrupt;
    bool zeroProgress;
};

static stellar_native::Context g_context;
static int g_checks = 0;
static stellar_native::ProgressStage g_progressStages[64];
static uint64_t g_progressValues[64];
static uint32_t g_progressCount = 0u;

static void check(bool passed, const char* name) {
    ++g_checks;
    if (!passed) {
        std::cerr << "FAIL: " << name << '\n';
        std::exit(1);
    }
    std::cout << "PASS: " << name << '\n';
}

static bool read_file_at(void* user, uint64_t offset, void* buffer,
                         uint32_t capacity, uint32_t* bytesRead) {
    FileReader* reader = static_cast<FileReader*>(user);
    if (bytesRead) *bytesRead = 0;
    if (!reader || !buffer || !bytesRead || capacity == 0u) return false;
    if (offset >= reader->sizeLimit) return true;
    if (reader->zeroProgress && offset >= reader->zeroProgressAt) {
        ++reader->zeroProgressReads;
        return true;
    }
    uint64_t available = reader->sizeLimit - offset;
    uint32_t requested = available < capacity ? static_cast<uint32_t>(available) : capacity;
    reader->file.clear();
    reader->file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!reader->file) return false;
    reader->file.read(static_cast<char*>(buffer), static_cast<std::streamsize>(requested));
    *bytesRead = static_cast<uint32_t>(reader->file.gcount());
    if (*bytesRead != 0u) ++reader->successfulDataReads;
    if (reader->corrupt && offset <= 4096u && offset + *bytesRead > 4096u)
        static_cast<uint8_t*>(buffer)[4096u - static_cast<uint32_t>(offset)] ^= 0x01u;
    return reader->file.good() || reader->file.eof();
}

static void record_progress(void*, stellar_native::ProgressStage stage, uint64_t value) {
    if (g_progressCount < 64u) {
        g_progressStages[g_progressCount] = stage;
        g_progressValues[g_progressCount] = value;
        ++g_progressCount;
    }
}

static stellar_native::Reader make_reader(FileReader* file, uint64_t size) {
    stellar_native::Reader reader = { read_file_at, file, size, record_progress, nullptr };
    return reader;
}

static bool has_progress_stage(stellar_native::ProgressStage stage) {
    for (uint32_t i = 0; i < g_progressCount; ++i)
        if (g_progressStages[i] == stage) return true;
    return false;
}

static const stellar_native::Segment* find_segment(int32_t targetId) {
    for (uint32_t i = 0; i < g_context.segmentCount; ++i)
        if (g_context.segments[i].targetId == targetId) return &g_context.segments[i];
    return nullptr;
}

static bool near_reference(const stellar_native::Vector3& value,
                           double x, double y, double z) {
    return std::fabs(value.x - x) <= 0.0005 &&
           std::fabs(value.y - y) <= 0.0005 &&
           std::fabs(value.z - z) <= 0.0005;
}

#include "trajectory_tests.h"
#include "playback_tests.h"
#include "projection_tests.h"
#include "calendar_tests.h"

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: ephemeris_core_test <ephemeris_de440s_chebyshev.sn4bin>\n";
        return 2;
    }
    FileReader file = {};
    file.file.open(argv[1], std::ios::binary);
    file.sizeLimit = stellar_native::kDatasetBytes;
    file.corrupt = false;
    check(file.file.is_open(), "open authenticated DE440s dataset");

    stellar_native::Reader reader = make_reader(&file, stellar_native::kDatasetBytes);
    check(stellar_native::initialize(&g_context, &reader) == stellar_native::Error::Ok,
        "authenticate and initialize bounded dataset index");
    check(g_context.segmentCount == 13u, "validate all 13 indexed segments");

    stellar_native::Vector3 sun={}, earth={}, moon={}, bary={}, rel={};
    check(stellar_native::evaluatePosition(&g_context,10,0,&sun)==stellar_native::Error::Ok &&
          stellar_native::evaluatePosition(&g_context,399,0,&earth)==stellar_native::Error::Ok &&
          stellar_native::evaluatePosition(&g_context,301,0,&moon)==stellar_native::Error::Ok &&
          stellar_native::evaluatePosition(&g_context,3,0,&bary)==stellar_native::Error::Ok,
          "evaluate SSB positions including Earth and Moon center chains");
    check(stellar_view::relative(sun,sun,&rel) && rel.x==0 && rel.y==0 && rel.z==0,
          "Sun is the Sun-relative origin");
    check(stellar_view::relative(earth,sun,&rel) &&
          near_reference(rel,-27566740.482806046+1067706.805380953,
                         132361381.15354352+396036.184795946,
                         57418653.286251314+138065.184286881),
          "Earth Sun-relative vector agrees with independent CSPICE coordinates");
    check(stellar_view::relative(moon,sun,&rel) &&
          near_reference(rel,-27858348.86743948+1067706.805380953,
                         132094664.32014929+396036.184795946,
                         57342550.79915141+138065.184286881),
          "Moon Sun-relative vector agrees with independent CSPICE coordinates");
    stellar_view::Viewport vp={24,153,310,218};
    stellar_view::Point origin={}, east={}, north={};
    stellar_native::Vector3 zero={0,0,0}, e={100,0,0}, n={0,100,0};
    check(stellar_view::project(zero,zero,vp,109,&origin) &&
          stellar_view::project(e,zero,vp,109,&east) &&
          stellar_view::project(n,zero,vp,109,&north) &&
          east.x-origin.x==origin.y-north.y && east.x>origin.x && north.y<origin.y,
          "equal axis scale and positive Y upward");
    check(stellar_view::project(moon,bary,vp,500000,&east,5) &&
          stellar_view::project(earth,bary,vp,500000,&origin,5) &&
          (east.x!=origin.x || east.y!=origin.y), "focus separates Earth and Moon");
    check(!stellar_view::project(zero,zero,{0,0,0,1},1,&origin) &&
          !stellar_view::project(zero,zero,vp,0,&origin) &&
          !stellar_view::project({std::numeric_limits<double>::infinity(),0,0},zero,vp,1,&origin) &&
          !stellar_view::project({1e300,0,0},zero,vp,1,&origin) &&
          !stellar_view::project({std::numeric_limits<double>::quiet_NaN(),0,0},zero,vp,1,&origin),
          "reject invalid dimensions and nonfinite or overflowing projection");
    stellar_view::Point overlap[2]={{100,100},{100,100}};
    bool shown[2]={true,true};
    check(stellar_view::hit(overlap,shown,2,100,100)==-1, "reject ambiguous marker hits");
    shown[1]=false;
    check(stellar_view::hit(overlap,shown,2,100,100)==0 &&
          stellar_view::hit(overlap,shown,2,500,500)==-1, "bounded unique marker hit");
    check(!stellar_view::project({1e9,0,0},zero,vp,1,&origin,5),
          "clip offscreen markers before integer conversion");
    const int32_t expectedTargets[6] = { 10, 399, 301, 4, 5, 3 };
    const char* expectedLabels[6] = {
        "Sun", "Earth geocenter", "Moon", "Mars system barycenter",
        "Jupiter system barycenter", "Earth-Moon barycenter"
    };
    const stellar_explorer::TargetOption* options = stellar_explorer::targetOptions();
    bool targetLabelsMatch = true;
    for (uint32_t i = 0; i < 6u; ++i)
        if (options[i].naifId != expectedTargets[i] ||
            std::string(options[i].label) != expectedLabels[i]) targetLabelsMatch = false;
    check(targetLabelsMatch && stellar_explorer::centerLabel(0) == std::string("Solar-system barycenter") &&
          stellar_explorer::centerLabel(3) == std::string("Earth-Moon barycenter"),
        "label only indexed targets and identify supported centers accurately");

    const int32_t segmentTargets[6] = { 3, 4, 5, 10, 301, 399 };
    const int32_t segmentCenters[6] = { 0, 0, 0, 0, 3, 3 };
    const char* segmentNames[6] = { "emb", "mars", "jupiter", "sun", "moon", "earth" };
    bool frameAndCenterLabelsMatch = true;
    for (uint32_t i = 0; i < 6u; ++i) {
        const stellar_native::Segment* segment = find_segment(segmentTargets[i]);
        if (!segment || segment->centerId != segmentCenters[i] || segment->frameId != 1 ||
            std::string(segment->bodyId) != segmentNames[i] ||
            std::string(segment->centerBodyId) != (segmentCenters[i] == 0 ? "ssb" : "emb"))
            frameAndCenterLabelsMatch = false;
    }
    check(frameAndCenterLabelsMatch,
        "keep each displayed NAIF target, immediate center, and J2000 frame tied to its DE440s segment");

    stellar_explorer::State uiState = {};
    check(stellar_explorer::initialize(&uiState, 6u) &&
          options[uiState.selectedTargetIndex].naifId == 399 && uiState.etTdbSeconds == 0.0,
        "initialize bounded explorer state at Earth and ET/TDB zero");
    check(stellar_explorer::stepTarget(&uiState, 1, 6u) && uiState.selectedTargetIndex == 2u &&
          stellar_explorer::stepTarget(&uiState, -1, 6u) && uiState.selectedTargetIndex == 1u,
        "cycle forward and backward through supported target selections");
    const uint32_t oldTargetIndex = uiState.selectedTargetIndex;
    check(!stellar_explorer::selectTarget(&uiState, 6u, 6u) &&
          !stellar_explorer::stepTarget(&uiState, 0, 6u) &&
          !stellar_explorer::stepTarget(&uiState, 1, 0u) &&
          uiState.selectedTargetIndex == oldTargetIndex,
        "reject unsupported and out-of-bounds UI target transitions");
    check(stellar_explorer::stepEpoch(&uiState, 1) && uiState.etTdbSeconds == 86400.0 &&
          stellar_explorer::stepEpoch(&uiState, -1) && uiState.etTdbSeconds == 0.0 &&
          stellar_explorer::stepEpoch(&uiState, -1) && uiState.etTdbSeconds == -86400.0 &&
          stellar_explorer::reset(&uiState, 6u) &&
          options[uiState.selectedTargetIndex].naifId == 399 && uiState.etTdbSeconds == 0.0,
        "step epoch by plus/minus one TDB day and reset target plus epoch");
    uiState.etTdbSeconds = std::numeric_limits<double>::infinity();
    check(!stellar_explorer::stepEpoch(&uiState, 1) &&
          !stellar_explorer::stepEpoch(&uiState, 0) &&
          stellar_explorer::reset(&uiState, 6u) &&
          options[uiState.selectedTargetIndex].naifId == 399 && uiState.etTdbSeconds == 0.0,
        "reject invalid UI epoch transitions and recover through reset");
    check(stellar_explorer::selectTarget(&uiState, 2u, 6u) &&
          stellar_explorer::reset(&uiState, 6u) &&
          options[uiState.selectedTargetIndex].naifId == 399 && uiState.etTdbSeconds == 0.0,
        "reset from Moon restores Earth geocenter and ET/TDB zero");
    check(stellar_explorer::stepEpoch(&uiState, 1) &&
          stellar_explorer::reset(&uiState, 6u) &&
          options[uiState.selectedTargetIndex].naifId == 399 && uiState.etTdbSeconds == 0.0,
        "reset after forward TDB navigation restores epoch zero");
    check(stellar_explorer::stepEpoch(&uiState, -1) &&
          stellar_explorer::reset(&uiState, 6u) &&
          options[uiState.selectedTargetIndex].naifId == 399 && uiState.etTdbSeconds == 0.0,
        "reset after backward TDB navigation restores epoch zero");
    check(stellar_explorer::selectTarget(&uiState, 2u, 6u) &&
          stellar_explorer::stepEpoch(&uiState, 1) &&
          stellar_explorer::reset(&uiState, 6u) &&
          options[uiState.selectedTargetIndex].naifId == 399 && uiState.etTdbSeconds == 0.0,
        "reset changing both target and epoch restores both defaults");
    stellar_native::Vector3 resetPosition = {};
    check(stellar_native::evaluatePosition(&g_context,
              options[uiState.selectedTargetIndex].naifId, uiState.etTdbSeconds,
              &resetPosition) == stellar_native::Error::Ok &&
          near_reference(resetPosition, -27566740.482806046,
              132361381.15354352, 57418653.286251314),
        "recalculate independently verified Earth reference coordinates after reset");
    const stellar_native::Vector3 firstResetPosition = resetPosition;
    bool repeatedResetStable = true;
    for (uint32_t i = 0; i < 100u && repeatedResetStable; ++i) {
        repeatedResetStable = stellar_explorer::reset(&uiState, 6u) &&
            uiState.selectedTargetIndex == 1u && uiState.etTdbSeconds == 0.0 &&
            stellar_native::evaluatePosition(&g_context, 399, 0.0, &resetPosition) ==
                stellar_native::Error::Ok &&
            resetPosition.x == firstResetPosition.x &&
            resetPosition.y == firstResetPosition.y &&
            resetPosition.z == firstResetPosition.z;
    }
    check(repeatedResetStable,
        "repeated Reset operations preserve deterministic Earth and ET/TDB defaults");
    stellar_explorer::State unavailableDefault = { 0u, 123.0 };
    check(!stellar_explorer::reset(&unavailableDefault, 1u) &&
          unavailableDefault.selectedTargetIndex == 0u && unavailableDefault.etTdbSeconds == 123.0,
        "reject reset when the default Earth target is unavailable without partial state change");
    check(stellar_explorer::selectTarget(&uiState, 2u, 6u) &&
          stellar_explorer::stepEpoch(&uiState, 1) && uiState.selectedTargetIndex == 2u &&
          uiState.etTdbSeconds == 86400.0,
        "target selection and TDB navigation remain usable after Reset");
    bool repeatedStateSafe = stellar_explorer::initialize(&uiState, 6u);
    for (uint32_t i = 0; i < 10000u && repeatedStateSafe; ++i) {
        repeatedStateSafe = stellar_explorer::stepTarget(&uiState, 1, 6u) &&
            stellar_explorer::stepEpoch(&uiState, (i & 1u) ? -1 : 1);
    }
    check(repeatedStateSafe && uiState.selectedTargetIndex < 6u &&
          uiState.etTdbSeconds == 0.0,
        "keep repeated bounded selection and epoch changes finite and allocation-free");

    stellar_native::Vector3 position = {};
    check(stellar_native::evaluatePosition(&g_context, 399, 0.0, &position) == stellar_native::Error::Ok,
        "evaluate Earth at fixed ET 0");
    check(std::fabs(position.x - (-27566740.483)) <= 0.0005 &&
          std::fabs(position.y - 132361381.154) <= 0.0005 &&
          std::fabs(position.z - 57418653.286) <= 0.0005,
        "match hosted SN4 Earth position at ET 0 within 0.001 km display precision");

    // Independent expected positions are from CSPICE spkezr on NASA/JPL
    // de440s.bsp (SHA-256 c1c7feeab882263fc493a9d5a5b2ddd71b54826cdf65d8d17a76126b260a49f2),
    // J2000, NONE, observer 0, using the authentic NAIF target IDs. These
    // references are independent of the native Chebyshev evaluator.
    struct ReferenceCase { int32_t target; double et; double x; double y; double z; };
    const ReferenceCase references[] = {
        { 10, 0.0, -1067706.805380953, -396036.184795946, -138065.184286881 },
        { 399, 0.0, -27566740.482806046, 132361381.15354352, 57418653.286251314 },
        { 301, 0.0, -27858348.86743948, 132094664.32014929, 57342550.79915141 },
        { 4, 0.0, 206980433.8364514, -186417.01143718, -5667227.497526179 },
        { 5, 0.0, 597499876.792548, 408990313.93175864, 160756281.9387201 },
        { 3, 0.0, -27570283.695094064, 132358140.38814957, 57417728.59655908 },
        { 399, 86400.0, -30135977.940415323, 131906095.86075625, 57221275.65356393 },
        { 399, -86400.0, -24989417.632734716, 132775202.38835955, 57598076.33298487 }
    };
    bool independentReferencesMatch = true;
    for (uint32_t i = 0; i < sizeof(references) / sizeof(references[0]); ++i) {
        stellar_native::Vector3 actual = {};
        if (stellar_native::evaluatePosition(&g_context, references[i].target,
                references[i].et, &actual) != stellar_native::Error::Ok ||
            !near_reference(actual, references[i].x, references[i].y, references[i].z))
            independentReferencesMatch = false;
    }
    check(independentReferencesMatch,
        "match independent CSPICE references for all six supported targets and Earth at plus/minus one day");
    check(g_progressCount >= 10u &&
          g_progressStages[0] == stellar_native::ProgressStage::AuthenticationStarted &&
          has_progress_stage(stellar_native::ProgressStage::AuthenticationProgress) &&
          has_progress_stage(stellar_native::ProgressStage::AuthenticationComplete) &&
          has_progress_stage(stellar_native::ProgressStage::IndexValidationStarted) &&
          has_progress_stage(stellar_native::ProgressStage::IndexValidationComplete) &&
          has_progress_stage(stellar_native::ProgressStage::TargetRecordSelected) &&
          has_progress_stage(stellar_native::ProgressStage::CoefficientEvaluationStarted) &&
          has_progress_stage(stellar_native::ProgressStage::CoefficientEvaluationComplete),
        "emit bounded authentication, index, record-selection, and evaluation checkpoints");

    stellar_native::Vector3 repeated = {};
    check(stellar_native::evaluatePosition(&g_context, 399, 0.0, &repeated) == stellar_native::Error::Ok &&
          repeated.x == position.x && repeated.y == position.y && repeated.z == position.z,
        "repeat fixed-epoch evaluation deterministically");
    check(stellar_native::evaluatePosition(&g_context, 399,
          std::numeric_limits<double>::quiet_NaN(), &repeated) == stellar_native::Error::InvalidEpoch,
        "reject NaN ET");
    check(stellar_native::evaluatePosition(&g_context, 399,
          std::numeric_limits<double>::infinity(), &repeated) == stellar_native::Error::InvalidEpoch,
        "reject infinite ET");
    check(stellar_native::evaluatePosition(&g_context, 999, 0.0, &repeated) == stellar_native::Error::BodyUnavailable,
        "reject unsupported target ID");
    check(stellar_native::evaluatePosition(&g_context, 399, 5000000000.0, &repeated) ==
          stellar_native::Error::EpochOutOfCoverage,
        "reject out-of-coverage ET without extrapolation");

    file.zeroProgressAt = 0u;
    file.zeroProgress = true;
    check(stellar_native::evaluatePosition(&g_context, 399, 0.0, &repeated) ==
          stellar_native::Error::ReadFailure,
        "propagate record-read failures to the interactive calculation status");
    file.zeroProgress = false;
    file.zeroProgressAt = 0u;

    check(stellar_native::evaluatePosition(&g_context, 399, 86400.0, &repeated) ==
              stellar_native::Error::Ok &&
          near_reference(repeated, -30135977.940415323, 131906095.86075625, 57221275.65356393),
        "recalculate after repeated UI epoch and target changes without corrupting core state");

    test_trails(file);
    test_playback(file);
    test_projection(file);
    test_calendar(file);
    stellar_native::shutdown(&g_context);
    check(!g_context.initialized &&
          stellar_native::evaluatePosition(&g_context, 399, 0.0, &repeated) ==
              stellar_native::Error::NotInitialized,
        "shutdown releases state and blocks further evaluation");

    reader = make_reader(&file, stellar_native::kDatasetBytes - 1u);
    check(stellar_native::initialize(&g_context, &reader) == stellar_native::Error::DatasetSizeMismatch,
        "reject an undersized dataset before parsing");

    file.sizeLimit = stellar_native::kDatasetBytes;
    reader = make_reader(&file, stellar_native::kDatasetBytes + 1u);
    check(stellar_native::initialize(&g_context, &reader) == stellar_native::Error::DatasetSizeMismatch,
        "reject an oversized dataset before parsing");

    file.corrupt = true;
    reader = make_reader(&file, stellar_native::kDatasetBytes);
    check(stellar_native::initialize(&g_context, &reader) == stellar_native::Error::DatasetHashMismatch,
        "reject modified ephemeris data by trusted SHA-256");

    file.corrupt = false;
    file.sizeLimit = stellar_native::kDatasetBytes - 1u;
    reader = make_reader(&file, stellar_native::kDatasetBytes);
    check(stellar_native::initialize(&g_context, &reader) == stellar_native::Error::ReadFailure,
        "reject a short read at the dataset boundary");

    file.sizeLimit = stellar_native::kDatasetBytes;
    file.zeroProgressAt = 4u * 1024u * 1024u;
    file.successfulDataReads = 0u;
    file.zeroProgressReads = 0u;
    file.zeroProgress = true;
    reader = make_reader(&file, stellar_native::kDatasetBytes);
    const stellar_native::Error zeroProgressResult = stellar_native::initialize(&g_context, &reader);
    check(zeroProgressResult == stellar_native::Error::ReadFailure &&
          file.successfulDataReads == 64u && file.zeroProgressReads == 1u,
        "stop on the first zero-progress read after 64 successful chunks");

    file.zeroProgress = false;
    file.zeroProgressAt = 0u;
    reader = make_reader(&file, stellar_native::kDatasetBytes);
    check(stellar_native::initialize(&g_context, &reader) == stellar_native::Error::Ok,
        "reinitialize successfully after teardown and failed loads");
    stellar_native::shutdown(&g_context);
    file.file.close();

    std::cout << "Native explorer and ephemeris tests: " << g_checks << " passed, 0 failed.\n";
    return 0;
}
