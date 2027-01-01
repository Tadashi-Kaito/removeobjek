#include "remove_state.h"
#include "remove_storage.h"
#include "remove_ui.h"
#include "samp_catalog.h"
#include "actor_catalog.h"

#include <algorithm>
#include <android/log.h>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <dlfcn.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <initializer_list>
#include <mutex>
#include <sys/stat.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#if DAMZ_HAS_AML
#include <mod/amlmod.h>
MYMOD(net.damz.mapeditor, DamzMapEditor, 0.7.9, DamzMods)
#endif

#if DAMZ_HAS_IMGUI
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#endif

#define LOG_TAG "DamzMapEditor"

namespace damz::rmobj {
namespace {

constexpr const char* kDataRootPrimary  = "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/DamzMods/MapEditor/maps";
constexpr const char* kDataRootFallback = "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/DamzMods/MapEditor/maps";

constexpr int kTouchRelease = 1;
constexpr int kTouchPush    = 2;
constexpr int kTouchMove    = 3;

struct QueuedTouch {
    int action; // 0 = down, 1 = up, 2 = move
    float x;
    float y;
};

struct RawPool {
    uint8_t* objects;
    uint8_t* byteMap;
    int32_t size;
    int32_t firstFree;
};

struct CachedRemoved {
    uint64_t ruleId = 0;
    void* entityPtr = nullptr;
};

using FindPlayerPedFn      = void* (*)(int);
using FindPlayerCoorsFn    = Vec3 (*)(int);
using CWorldAddRemoveFn    = void (*)(void*);
using FindObjectsInRangeFn = void (*)(const Vec3&, float, bool, short*, short, void**, bool, bool, bool, bool, bool);
using GetPoolObjFn         = void* (*)(int);
using CalcScreenCoors6Fn   = bool (*)(const Vec3&, Vec3*, float*, float*, bool, bool);
using CalcScreenCoors4Fn   = bool (*)(const Vec3&, Vec3*, float*, float*);
using RequestModelFn       = void (*)(int, int);
using LoadRequestedFn      = void (*)(bool);
using HasModelLoadedFn     = bool (*)(int);
using AddPedModelFn        = void* (*)(int);
using SetModelColModelFn   = void (*)(void*, void*, bool);
using RequestSpecialModelFn = void (*)(int, const char*, int);
using ObjectCreate1Fn      = void* (*)(int);
using ObjectCreate2Fn      = void* (*)(int, bool);
using ObjectNewFn          = void* (*)(size_t);
using ObjectCtor2Fn        = void (*)(void*, int, bool);
using CreateRwObjectFn     = void (*)(void*);
using EntityDeleteFn       = void (*)(void*);
using EntityUpdateFn       = void (*)(void*);
using GetColModelFn        = void* (*)(void*);
using PedNewFn             = void* (*)(size_t);
using PedCtorFn            = void (*)(void*, int, uint32_t);
using PopAddPedFn          = void* (*)(int, uint32_t, const Vec3&, bool);
using PopulationRemovePedFn = void (*)(void*);
using SetPosnFn            = void (*)(void*, float, float, float);
using SetHeadingFn         = void (*)(void*, float);
using SetCharCreatedByFn   = void (*)(void*, uint8_t);
using GetBonePosFn         = void (*)(void*, Vec3&, uint32_t, bool);
using GetAnimBlockFn       = void* (*)(const char*);
using GetAnimBlockIdxFn    = int (*)(const char*);
using GetAnimFn            = void* (*)(const char*, const void*);
using UncompressAnimFn     = void (*)(void*);
using AddAnimFn            = void* (*)(void*, void*, int);
using BlendAnimFn          = void* (*)(void*, void*, int, float);
using GetClumpAnimAssociationFn = void* (*)(void*, bool, void*);
using SetAnimBlendToFn          = void (*)(void*, float, float);
using AnimClumpIsInitializedFn  = bool (*)(void*);
constexpr uint64_t kEntityUsesCollisionMask = 1ULL << 0;
constexpr uint64_t kEntityVisibleMask       = 1ULL << 7;

struct ScaledObjectInfo {
    int32_t modelId = 0;
    Vec3 pos { 0.0f, 0.0f, 0.0f };
    float rot[3][3] { {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f} };
    Vec3 scaleVec { 1.0f, 1.0f, 1.0f };
    Vec3 colMin { -0.5f, -0.5f, -0.5f };
    Vec3 colMax { 0.5f, 0.5f, 0.5f };
    float maxRadius = 2.0f;
    bool isScaled = false;
    bool isShrunk = false;
    bool loggedBounds = false;
};

static RemoveState g_state;
static RemoveUiCallbacks g_callbacks;
static std::mutex g_stateMutex;
static std::mutex g_touchMutex;
static std::vector<QueuedTouch> g_touchQueue;
static std::vector<CachedRemoved> g_removedCache;
static std::unordered_set<void*> g_removedPtrs;
static std::string g_logPath;

static void* g_origEglSwapBuffers = nullptr;
static void* g_origGameProcess = nullptr;
static void* g_origTouchEvent = nullptr;

// Resolved GTA SA symbols
static FindPlayerPedFn      g_findPlayerPed = nullptr;
static FindPlayerCoorsFn    g_findPlayerCoors = nullptr;
static CWorldAddRemoveFn    g_worldAdd = nullptr;
static CWorldAddRemoveFn    g_worldRemove = nullptr;
static FindObjectsInRangeFn g_findObjectsInRange = nullptr;
static GetPoolObjFn         g_getPoolObj = nullptr;
static RawPool**            g_objectPoolPtr = nullptr;
static CalcScreenCoors6Fn   g_calcScreenCoors6 = nullptr;
static CalcScreenCoors4Fn   g_calcScreenCoors4 = nullptr;
static volatile uint8_t*    g_userPause = nullptr;
static volatile uint8_t*    g_codePause = nullptr;
static RequestModelFn       g_requestModel = nullptr;
static LoadRequestedFn      g_loadRequested = nullptr;
static HasModelLoadedFn     g_hasModelLoaded = nullptr;
static AddPedModelFn        g_addPedModel = nullptr;
static SetModelColModelFn   g_setModelColModel = nullptr;
static RequestSpecialModelFn g_requestSpecialModel = nullptr;
static void*                g_tempPedColModel = nullptr;
static bool                 g_specialPedModelInitialized[2] = { false, false };
static bool                 g_specialPedRequestIssued[2] = { false, false };
static ObjectCreate1Fn      g_objectCreate1 = nullptr;
static ObjectCreate2Fn      g_objectCreate2 = nullptr;
static ObjectNewFn          g_objectNew = nullptr;
static ObjectCtor2Fn        g_objectCtor2 = nullptr;
static EntityUpdateFn       g_updateRwMatrix = nullptr;
static EntityUpdateFn       g_updateRwFrame = nullptr;
static EntityUpdateFn       g_allocateMatrix = nullptr;
static GetColModelFn        g_getColModel = nullptr;
static void**               g_modelInfoPtrs = nullptr;
static RawPool**            g_pedPoolPtr = nullptr;
static GetPoolObjFn         g_getPed = nullptr;
static PedNewFn             g_civPedNew = nullptr;
static PedCtorFn            g_civPedCtor = nullptr;
static PopAddPedFn          g_popAddPed = nullptr;
static PopulationRemovePedFn g_populationRemovePed = nullptr;
static SetPosnFn            g_setPosn = nullptr;
static SetHeadingFn         g_setHeading = nullptr;
static SetCharCreatedByFn   g_setCharCreatedBy = nullptr;
static GetBonePosFn         g_getBonePos = nullptr;
static GetAnimBlockFn       g_getAnimBlock = nullptr;
static GetAnimBlockIdxFn    g_getAnimBlockIdx = nullptr;
static GetAnimFn            g_getAnim = nullptr;
static UncompressAnimFn     g_uncompressAnim = nullptr;
static AddAnimFn            g_addAnim = nullptr;
static BlendAnimFn          g_blendAnim = nullptr;
static GetClumpAnimAssociationFn g_getClumpAnimAssociation = nullptr;
static SetAnimBlendToFn          g_setAnimBlendTo = nullptr;
static AnimClumpIsInitializedFn  g_animClumpIsInitialized = nullptr;
// 64-bit CBaseModelInfo layout from the Android 2.10 class declaration.
// m_pRwObject follows vptr, name/ref metadata, collision model and LOD distance.
struct BaseModelInfo64Layout {
    uintptr_t vtable;
    uint32_t hashKey;
    char modelName[21];
    int16_t numRefs;
    int16_t txdIndex;
    uint8_t alpha;
    uint8_t num2dEffects;
    int16_t n2dEffects;
    int16_t dynamicIndex;
    uint16_t flags;
    void* colModel;
    float lodDistance;
    void* rwObject;
};
static_assert(offsetof(BaseModelInfo64Layout, rwObject) == 0x40,
              "Unexpected 64-bit CBaseModelInfo layout");

static uint32_t             g_transformLogCount = 0;
static uint32_t             g_rwScaleWarnCount = 0;

// Spawned mapping entities (game thread only)
struct SpawnedMapObj {
    void* ent = nullptr;
    uint64_t mapId = 0;
    int32_t modelId = 0;
    Vec3 pos {};
    Vec3 rot {};
    Vec3 scaleVec { 1.0f, 1.0f, 1.0f };
};

static void* g_previewEntity = nullptr;
static int32_t g_previewModelId = 0;
static Vec3 g_previewPos {};
static std::unordered_map<uint64_t, SpawnedMapObj> g_spawnedMapObjs;
static std::unordered_set<uint64_t> g_loadedMapIds;
static std::unordered_map<void*, ScaledObjectInfo> g_scaledColliders;
static int64_t g_lastMapMaintainMs = 0;
static uint32_t g_staleSkipLogCount = 0;

enum class MapCmdType {
    None = 0,
    SpawnPreview,
    DespawnPreview,
    ApplyPreviewTransform,
    CommitPreviewToId,
    BeginEditPlaced,
    ApplyEditTransform,
    CancelEditPlaced,
    SpawnPlaced,
    DespawnPlaced,
    DespawnMap,
    SpawnMap,
    SpawnAllSavedMaps
};

struct MapCmd {
    MapCmdType type = MapCmdType::None;
    uint64_t objId = 0;
    uint64_t mapId = 0;
    PlacedObject data {};
};

static std::mutex g_mapCmdMutex;
static std::vector<MapCmd> g_mapCmdQueue;

static void EnqueueMapCmd(const MapCmd& cmd) {
    std::lock_guard<std::mutex> lock(g_mapCmdMutex);
    if (cmd.type == MapCmdType::ApplyPreviewTransform || cmd.type == MapCmdType::ApplyEditTransform) {
        for (MapCmd& existing : g_mapCmdQueue) {
            if (existing.type == cmd.type && existing.objId == cmd.objId) {
                existing.data = cmd.data;
                return;
            }
        }
    }
    if (g_mapCmdQueue.size() < 128) {
        g_mapCmdQueue.push_back(cmd);
    }
}

// Runtime flags
static bool g_imguiReady = false;
static std::atomic<int64_t> g_lastGameTickMs{0};
static std::atomic<int64_t> g_lastAutoApplyMs{0};
static std::atomic<int64_t> g_lastLabelUpdateMs{0};
static std::atomic<bool> g_hasPlayer{false};
static std::atomic<bool> g_overlayVisible{false};
constexpr int kMaxFingers = 16;
static std::mutex g_rectMutex;
static UiRect g_hitChipRect {};
static UiRect g_hitPanelRect {};
static bool g_fingerCaptured[kMaxFingers] = {};
static int g_uiFingerId = -1;

static bool PointInRect(float x, float y, const UiRect& r) {
    return r.active && x >= r.x0 && x <= r.x1 && y >= r.y0 && y <= r.y1;
}
static std::atomic<bool> g_pendingApplyAll{false};
static std::atomic<uint64_t> g_pendingRestoreRuleId{0};
static std::atomic<float> g_playerX{0.0f};
static std::atomic<float> g_playerY{0.0f};
static std::atomic<float> g_playerZ{0.0f};
static bool g_lastLoggedVisible = false;
static bool g_loggedFirstDraw = false;

static void WriteLog(const char* fmt, ...) {
    char msg[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "%s", msg);

    if (g_logPath.empty()) return;
    FILE* f = std::fopen(g_logPath.c_str(), "a");
    if (!f) return;

    std::time_t now = std::time(nullptr);
    std::tm tmBuf {};
    localtime_r(&now, &tmBuf);
    char ts[32];
    std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tmBuf);
    std::fprintf(f, "[%s] %s\n", ts, msg);
    std::fclose(f);
}

static int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static void EnsureDir(const std::string& path) {
    mkdir(path.c_str(), 0775);
}

static void InitDataDirectories() {
    g_state.dataRoot = kDataRootPrimary;
    EnsureDir("/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/DamzMods");
    EnsureDir("/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/DamzMods/MapEditor");
    EnsureDir(g_state.dataRoot);

    struct stat st {};
    if (stat(g_state.dataRoot.c_str(), &st) != 0) {
        g_state.dataRoot = kDataRootFallback;
        EnsureDir("/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/DamzMods");
        EnsureDir("/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/DamzMods/MapEditor");
        EnsureDir(g_state.dataRoot);
    }
    g_logPath = g_state.dataRoot + "/DamzMapEditor.log";
    // Reset log file fresh on every GTA SA launch so data does not pile up
    FILE* f = std::fopen(g_logPath.c_str(), "w");
    if (f) {
        std::time_t now = std::time(nullptr);
        std::tm tmBuf {};
        localtime_r(&now, &tmBuf);
        char ts[32];
        std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tmBuf);
        std::fprintf(f, "[%s] === DamzMapEditor v0.7.9 session start (log reset) ===\n", ts);
        std::fclose(f);
    }
}

static bool ReadEntityInfoSafe(void* ent, int32_t& outModelId, Vec3& outPos, bool& outIsBuilding) {
    if (!ent) return false;
    const auto base = reinterpret_cast<uintptr_t>(ent);
    if (base < 0x10000) return false;

    const Vec3 simplePos = *reinterpret_cast<const Vec3*>(base + 0x08);
    void* matrixPtr = *reinterpret_cast<void* const*>(base + 0x18);
    if (matrixPtr && reinterpret_cast<uintptr_t>(matrixPtr) > 0x10000) {
        const Vec3 matPos = *reinterpret_cast<const Vec3*>(reinterpret_cast<uintptr_t>(matrixPtr) + 0x30);
        if (std::isfinite(matPos.x) && std::isfinite(matPos.y) && std::isfinite(matPos.z)) {
            outPos = matPos;
        } else {
            outPos = simplePos;
        }
    } else {
        outPos = simplePos;
    }

    if (!std::isfinite(outPos.x) || !std::isfinite(outPos.y) || !std::isfinite(outPos.z)) {
        return false;
    }

    const int32_t modelIdx = static_cast<int32_t>(*reinterpret_cast<const uint16_t*>(base + 0x32));
    if (modelIdx <= 0 || modelIdx >= 26000) {
        return false;
    }
    outModelId = modelIdx;

    // CEntity::m_nType is 3-bit field (1 = building, 4 = object, 5 = dummy) near +0x38
    const uint8_t entType = (*reinterpret_cast<const uint8_t*>(base + 0x38)) & 0x07;
    outIsBuilding = (entType == 1 || entType == 5);
    return true;
}

static float Dist3D(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static bool ProjectToScreen(const Vec3& world, Vec3& outScreen) {
    float sw = 0.0f, sh = 0.0f;
    if (g_calcScreenCoors6) {
        return g_calcScreenCoors6(world, &outScreen, &sw, &sh, true, true);
    }
    if (g_calcScreenCoors4) {
        return g_calcScreenCoors4(world, &outScreen, &sw, &sh);
    }
    return false;
}

static bool IsModelLoadedInGameInfo(int32_t modelId) {
    if (modelId <= 0 || modelId >= 26000) return false;
    if (!g_modelInfoPtrs) return true; // If symbol absent, let caller guard
    return g_modelInfoPtrs[modelId] != nullptr;
}

static bool ApplyRwFrameScaleOnGameThread(void* ent, const Vec3& pos, const float rot[3][3], const Vec3& scaleVec) {
    if (!ent) return false;
    const auto base = reinterpret_cast<uintptr_t>(ent);
    void* rwObj = *reinterpret_cast<void**>(base + 0x20);
    if (!rwObj || reinterpret_cast<uintptr_t>(rwObj) < 0x10000) return false;

    // On ARM64, RwObject::parent (RwFrame*) is at +0x08; RwFrame::modelling (RwMatrix) is at +0x20.
    void* frame = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(rwObj) + 0x08);
    if (!frame || reinterpret_cast<uintptr_t>(frame) < 0x10000) return false;

    auto* rwMat = reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(frame) + 0x20);
    auto* rwFlags = reinterpret_cast<uint32_t*>(reinterpret_cast<uintptr_t>(frame) + 0x20 + 0x0C);

    // Runtime verification: confirm rwMat->pos matches entity pos before writing scale.
    const float dx = std::fabs(rwMat[12] - pos.x);
    const float dy = std::fabs(rwMat[13] - pos.y);
    const float dz = std::fabs(rwMat[14] - pos.z);
    if (dx > 0.1f || dy > 0.1f || dz > 0.1f) {
        if (g_rwScaleWarnCount < 5) {
            ++g_rwScaleWarnCount;
            WriteLog("WARN: RwFrame->modelling pos mismatch ent=%p rwPos=(%.2f,%.2f,%.2f) entPos=(%.2f,%.2f,%.2f)",
                     ent, rwMat[12], rwMat[13], rwMat[14], pos.x, pos.y, pos.z);
        }
        return false;
    }

    // Apply per-axis scale ONLY to visual RwFrame->modelling so CPlaceable::m_matrix stays orthonormal for physics.
    rwMat[0]  = rot[0][0] * scaleVec.x; rwMat[1]  = rot[1][0] * scaleVec.x; rwMat[2]  = rot[2][0] * scaleVec.x;
    rwMat[4]  = rot[0][1] * scaleVec.y; rwMat[5]  = rot[1][1] * scaleVec.y; rwMat[6]  = rot[2][1] * scaleVec.y;
    rwMat[8]  = rot[0][2] * scaleVec.z; rwMat[9]  = rot[1][2] * scaleVec.z; rwMat[10] = rot[2][2] * scaleVec.z;
    rwMat[12] = pos.x;                  rwMat[13] = pos.y;                  rwMat[14] = pos.z;
    // Clear rwMATRIXTYPEORTHONORMAL (0x2) and rwMATRIXINTERNALIDENTITY (0x20000)
    *rwFlags &= ~0x20002u;
    if (g_updateRwFrame) g_updateRwFrame(ent);
    return true;
}

static bool ReadEntityColBounds(void* ent, Vec3& outMin, Vec3& outMax) {
    if (!ent || !g_getColModel) return false;
    void* colModel = g_getColModel(ent);
    if (!colModel || reinterpret_cast<uintptr_t>(colModel) < 0x10000) return false;

    // CColModel layout: m_boundSphere (0x00..0x13), m_boundBox.min (0x14..0x1F), m_boundBox.max (0x20..0x2B).
    const auto cmBase = reinterpret_cast<uintptr_t>(colModel);
    const Vec3 bmin = *reinterpret_cast<const Vec3*>(cmBase + 0x14);
    const Vec3 bmax = *reinterpret_cast<const Vec3*>(cmBase + 0x20);
    if (!std::isfinite(bmin.x) || !std::isfinite(bmin.y) || !std::isfinite(bmin.z) ||
        !std::isfinite(bmax.x) || !std::isfinite(bmax.y) || !std::isfinite(bmax.z)) {
        return false;
    }
    const float sx = bmax.x - bmin.x;
    const float sy = bmax.y - bmin.y;
    const float sz = bmax.z - bmin.z;
    if (sx <= 0.01f || sy <= 0.01f || sz <= 0.01f || sx > 250.0f || sy > 250.0f || sz > 250.0f) {
        return false;
    }
    outMin = bmin;
    outMax = bmax;
    return true;
}

static void ApplyEntityTransformOnGameThread(void* ent, const Vec3& pos, const Vec3& rotDeg, const Vec3& scaleVec, bool inWorld = true) {
    if (!ent) return;
    const auto base = reinterpret_cast<uintptr_t>(ent);
    if (base < 0x10000) return;

    if (inWorld && g_worldRemove) {
        g_worldRemove(ent);
    }

    const float scX = std::clamp(scaleVec.x, 0.05f, 20.0f); // Lebar
    const float scY = std::clamp(scaleVec.y, 0.05f, 20.0f); // Panjang
    const float scZ = std::clamp(scaleVec.z, 0.05f, 20.0f); // Tinggi
    const bool isScaled = (std::fabs(scX - 1.0f) > 0.01f) ||
                          (std::fabs(scY - 1.0f) > 0.01f) ||
                          (std::fabs(scZ - 1.0f) > 0.01f);
    const bool isShrunk = (std::min({scX, scY, scZ}) < 0.85f);

    const float rx = rotDeg.x * 0.0174532925f;
    const float ry = rotDeg.y * 0.0174532925f;
    const float rz = rotDeg.z * 0.0174532925f;

    const float cx = std::cos(rx), sx = std::sin(rx);
    const float cy = std::cos(ry), sy = std::sin(ry);
    const float cz = std::cos(rz), sz = std::sin(rz);

    // Pure orthonormal rotation matrix Rz * Ry * Rx for CPlaceable::m_matrix (keeps native GTA SA collision solid!)
    float m[3][3];
    m[0][0] = cz * cy;
    m[0][1] = cz * sy * sx - sz * cx;
    m[0][2] = cz * sy * cx + sz * sx;
    m[1][0] = sz * cy;
    m[1][1] = sz * sy * sx + cz * cx;
    m[1][2] = sz * sy * cx - cz * sx;
    m[2][0] = -sy;
    m[2][1] = cy * sx;
    m[2][2] = cy * cx;

    // Simple position + heading (CSimpleTransform: pos@+0x08, heading@+0x14)
    *reinterpret_cast<Vec3*>(base + 0x08) = pos;
    *reinterpret_cast<float*>(base + 0x14) = rz;

    // Ensure CPlaceable::m_matrix is allocated so full 3D rotation works cleanly
    void* matPtr = *reinterpret_cast<void**>(base + 0x18);
    if ((!matPtr || reinterpret_cast<uintptr_t>(matPtr) <= 0x10000) && g_allocateMatrix) {
        g_allocateMatrix(ent);
        matPtr = *reinterpret_cast<void**>(base + 0x18);
    }

    if (matPtr && reinterpret_cast<uintptr_t>(matPtr) > 0x10000) {
        auto* f = reinterpret_cast<float*>(matPtr);
        f[0]  = m[0][0]; f[1]  = m[1][0]; f[2]  = m[2][0]; f[3]  = 0.0f;
        f[4]  = m[0][1]; f[5]  = m[1][1]; f[6]  = m[2][1]; f[7]  = 0.0f;
        f[8]  = m[0][2]; f[9]  = m[1][2]; f[10] = m[2][2]; f[11] = 0.0f;
        f[12] = pos.x;   f[13] = pos.y;   f[14] = pos.z;   f[15] = 0.0f;
    }

    if (g_updateRwMatrix) g_updateRwMatrix(ent);
    bool rwScaled = false;
    if (isScaled) {
        rwScaled = ApplyRwFrameScaleOnGameThread(ent, pos, m, { scX, scY, scZ });
        if (!rwScaled && matPtr && reinterpret_cast<uintptr_t>(matPtr) > 0x10000) {
            // Fallback only if RwFrame layout could not be verified: keep visual scale working.
            auto* f = reinterpret_cast<float*>(matPtr);
            f[0]  = m[0][0] * scX; f[1]  = m[1][0] * scX; f[2]  = m[2][0] * scX;
            f[4]  = m[0][1] * scY; f[5]  = m[1][1] * scY; f[6]  = m[2][1] * scY;
            f[8]  = m[0][2] * scZ; f[9]  = m[1][2] * scZ; f[10] = m[2][2] * scZ;
            if (g_updateRwMatrix) g_updateRwMatrix(ent);
        }
    }
    if (!rwScaled && g_updateRwFrame) {
        g_updateRwFrame(ent);
    }

    // Keep native collision enabled for normal/enlarged objects; for shrunk objects use exact scaled OBB only.
    auto* entityFlags = reinterpret_cast<uint64_t*>(base + 0x28);
    if (entityFlags) {
        if (isShrunk && rwScaled) {
            *entityFlags &= ~kEntityUsesCollisionMask;
        } else {
            *entityFlags |= kEntityUsesCollisionMask;
        }
    }

    // Track scaled OBB collider data so player collides solidly with the exact resized dimensions.
    if (isScaled) {
        ScaledObjectInfo& info = g_scaledColliders[ent];
        info.modelId = static_cast<int32_t>(*reinterpret_cast<const uint16_t*>(base + 0x32));
        info.pos = pos;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                info.rot[r][c] = m[r][c];
        info.scaleVec = { scX, scY, scZ };
        info.isScaled = true;
        info.isShrunk = isShrunk;
        Vec3 bmin {}, bmax {};
        if (ReadEntityColBounds(ent, bmin, bmax)) {
            info.colMin = bmin;
            info.colMax = bmax;
        }
        const float ex = std::max(std::fabs(info.colMin.x), std::fabs(info.colMax.x)) * scX;
        const float ey = std::max(std::fabs(info.colMin.y), std::fabs(info.colMax.y)) * scY;
        const float ez = std::max(std::fabs(info.colMin.z), std::fabs(info.colMax.z)) * scZ;
        info.maxRadius = std::sqrt(ex * ex + ey * ey + ez * ez) + 2.5f;
        if (!info.loggedBounds) {
            info.loggedBounds = true;
            WriteLog("ScaledCol ent=%p rwScaled=%d box=(%.2f..%.2f, %.2f..%.2f, %.2f..%.2f) sc=(%.2f,%.2f,%.2f) r=%.2f",
                     ent, rwScaled ? 1 : 0,
                     info.colMin.x, info.colMax.x, info.colMin.y, info.colMax.y, info.colMin.z, info.colMax.z,
                     scX, scY, scZ, info.maxRadius);
        }
    } else {
        g_scaledColliders.erase(ent);
    }

    if (inWorld && g_worldAdd) {
        g_worldAdd(ent);
    }

    if (g_transformLogCount < 8 || (!matPtr && g_transformLogCount < 20)) {
        ++g_transformLogCount;
        void* rwObj = *reinterpret_cast<void**>(base + 0x20);
        WriteLog("Transform #%u ent=%p inWorld=%d mat=%p rw=%p rwScaled=%d pos=(%.2f,%.2f,%.2f) rot=(%.1f,%.1f,%.1f) sc=(%.2f,%.2f,%.2f)",
                 g_transformLogCount, ent, inWorld ? 1 : 0, matPtr, rwObj, rwScaled ? 1 : 0,
                 pos.x, pos.y, pos.z, rotDeg.x, rotDeg.y, rotDeg.z, scX, scY, scZ);
    }
}

static bool CollectLiveObjectPool(std::unordered_set<void*>& outLive) {
    outLive.clear();
    if (!g_objectPoolPtr || !*g_objectPoolPtr || !g_getPoolObj) return false;
    RawPool* pool = *g_objectPoolPtr;
    if (!pool->objects || !pool->byteMap || pool->size <= 0 || pool->size >= 20000) return false;
    for (int32_t i = 0; i < pool->size; ++i) {
        if (pool->byteMap[i] & 0x80) continue;
        const int handle = (i << 8) | (pool->byteMap[i] & 0x7F);
        void* obj = g_getPoolObj(handle);
        if (obj) outLive.insert(obj);
    }
    return true;
}

static bool IsTrackedEntityLive(void* ent,
                                int32_t expectedModelId,
                                const Vec3& expectedPos,
                                const std::unordered_set<void*>* livePool,
                                bool poolValid) {
    if (!ent) return false;
    const auto addr = reinterpret_cast<uintptr_t>(ent);
    if (addr < 0x10000) return false;
    if (poolValid && livePool && livePool->find(ent) == livePool->end()) {
        return false;
    }
    int32_t curModel = 0;
    Vec3 curPos {};
    bool isBld = false;
    if (!ReadEntityInfoSafe(ent, curModel, curPos, isBld)) {
        return false;
    }
    if (expectedModelId > 0 && curModel != expectedModelId) {
        return false;
    }
    const float dx = curPos.x - expectedPos.x;
    const float dy = curPos.y - expectedPos.y;
    const float dz = curPos.z - expectedPos.z;
    if (dx * dx + dy * dy + dz * dz > 2.5f * 2.5f) {
        return false;
    }
    return true;
}

static void ResolveScaledObjectCollisionsOnGameThread(void* playerPed) {
    if (!playerPed || g_scaledColliders.empty()) return;
    const auto pedBase = reinterpret_cast<uintptr_t>(playerPed);
    if (pedBase < 0x10000) return;

    void* pedMatPtr = *reinterpret_cast<void**>(pedBase + 0x18);
    Vec3 pPos = (pedMatPtr && reinterpret_cast<uintptr_t>(pedMatPtr) > 0x10000)
                    ? Vec3{ reinterpret_cast<float*>(pedMatPtr)[12],
                            reinterpret_cast<float*>(pedMatPtr)[13],
                            reinterpret_cast<float*>(pedMatPtr)[14] }
                    : *reinterpret_cast<Vec3*>(pedBase + 0x08);

    constexpr float kPedRad = 0.36f;
    constexpr float kPedBottom = -1.00f;
    constexpr float kPedTop = 0.80f;
    bool moved = false;

    std::unordered_set<void*> livePool;
    const bool poolValid = CollectLiveObjectPool(livePool);

    for (auto it = g_scaledColliders.begin(); it != g_scaledColliders.end(); ) {
        void* ent = it->first;
        const ScaledObjectInfo& info = it->second;
        ++it;
        if (!ent || !info.isScaled) continue;
        if (poolValid && !IsTrackedEntityLive(ent, info.modelId, info.pos, &livePool, poolValid)) {
            g_scaledColliders.erase(ent);
            continue;
        }

        // Re-keep RwFrame scale alive in case game physics refreshed RwMatrix.
        ApplyRwFrameScaleOnGameThread(ent, info.pos, info.rot, info.scaleVec);

        const float dpx = pPos.x - info.pos.x;
        const float dpy = pPos.y - info.pos.y;
        const float dpz = pPos.z - info.pos.z;
        if (dpx * dpx + dpy * dpy + dpz * dpz > info.maxRadius * info.maxRadius) continue;

        // Project player center into object's local orthonormal space (R^T * dp).
        const float lx = dpx * info.rot[0][0] + dpy * info.rot[1][0] + dpz * info.rot[2][0];
        const float ly = dpx * info.rot[0][1] + dpy * info.rot[1][1] + dpz * info.rot[2][1];
        const float lz = dpx * info.rot[0][2] + dpy * info.rot[1][2] + dpz * info.rot[2][2];

        const float minX = info.colMin.x * info.scaleVec.x;
        const float maxX = info.colMax.x * info.scaleVec.x;
        const float minY = info.colMin.y * info.scaleVec.y;
        const float maxY = info.colMax.y * info.scaleVec.y;
        const float minZ = info.colMin.z * info.scaleVec.z;
        const float maxZ = info.colMax.z * info.scaleVec.z;

        if (lx + kPedRad <= minX || lx - kPedRad >= maxX) continue;
        if (ly + kPedRad <= minY || ly - kPedRad >= maxY) continue;
        if (lz + kPedTop <= minZ || lz + kPedBottom >= maxZ) continue;

        const float pushPosX = maxX - (lx - kPedRad);
        const float pushNegX = (lx + kPedRad) - minX;
        const float pushPosY = maxY - (ly - kPedRad);
        const float pushNegY = (ly + kPedRad) - minY;
        const float pushPosZ = maxZ - (lz + kPedBottom);
        const float pushNegZ = (lz + kPedTop) - minZ;

        // Prefer standing cleanly on top when player's feet are near the upper surface.
        float bestPush = pushPosX;
        int bestAxis = 0; // +X
        if (pushNegX < bestPush) { bestPush = pushNegX; bestAxis = 1; }
        if (pushPosY < bestPush) { bestPush = pushPosY; bestAxis = 2; }
        if (pushNegY < bestPush) { bestPush = pushNegY; bestAxis = 3; }
        if (pushPosZ < bestPush + 0.15f) { bestPush = pushPosZ; bestAxis = 4; }
        if (pushNegZ < bestPush) { bestPush = pushNegZ; bestAxis = 5; }

        if (bestPush <= 0.0f || bestPush > 10.0f) continue;

        float sx = 0.0f, sy = 0.0f, sz = 0.0f;
        switch (bestAxis) {
            case 0: sx =  bestPush; break;
            case 1: sx = -bestPush; break;
            case 2: sy =  bestPush; break;
            case 3: sy = -bestPush; break;
            case 4: sz =  bestPush; break;
            case 5: sz = -bestPush; break;
        }

        // Convert local push back to world space (R * s).
        pPos.x += sx * info.rot[0][0] + sy * info.rot[0][1] + sz * info.rot[0][2];
        pPos.y += sx * info.rot[1][0] + sy * info.rot[1][1] + sz * info.rot[1][2];
        pPos.z += sx * info.rot[2][0] + sy * info.rot[2][1] + sz * info.rot[2][2];
        moved = true;
    }

    if (moved) {
        *reinterpret_cast<Vec3*>(pedBase + 0x08) = pPos;
        if (pedMatPtr && reinterpret_cast<uintptr_t>(pedMatPtr) > 0x10000) {
            auto* f = reinterpret_cast<float*>(pedMatPtr);
            f[12] = pPos.x;
            f[13] = pPos.y;
            f[14] = pPos.z;
        }
        if (g_updateRwMatrix) g_updateRwMatrix(playerPed);
        if (g_updateRwFrame) g_updateRwFrame(playerPed);
    }
}

static void DespawnEntityOnGameThread(void* ent,
                                      bool verifyPool = false,
                                      int32_t expectedModelId = 0,
                                      const Vec3* expectedPos = nullptr,
                                      const std::unordered_set<void*>* prebuiltPool = nullptr,
                                      bool prebuiltPoolValid = false) {
    if (!ent) return;
    g_scaledColliders.erase(ent);
    if (!g_worldRemove) {
        WriteLog("WARN: cannot despawn owned object %p because CWorld::Remove is unavailable.", ent);
        return;
    }
    if (verifyPool) {
        std::unordered_set<void*> localPool;
        const std::unordered_set<void*>* poolPtr = prebuiltPool;
        bool poolValid = prebuiltPoolValid;
        if (!poolPtr) {
            poolValid = CollectLiveObjectPool(localPool);
            poolPtr = &localPool;
        }
        const Vec3 refPos = expectedPos ? *expectedPos : Vec3{};
        const bool ok = expectedPos
                            ? IsTrackedEntityLive(ent, expectedModelId, refPos, poolPtr, poolValid)
                            : (!poolValid || poolPtr->find(ent) != poolPtr->end());
        if (!ok) {
            if (g_staleSkipLogCount < 16) {
                ++g_staleSkipLogCount;
                WriteLog("SKIP despawn stale/recycled entity %p (expectedModel=%d).", ent, expectedModelId);
            }
            return;
        }
    }
    // Only used for verified live entities created by this plugin.
    g_worldRemove(ent);
    auto** vtable = *reinterpret_cast<void***>(ent);
    if (vtable && reinterpret_cast<uintptr_t>(vtable) >= 0x10000 && vtable[1]) {
        reinterpret_cast<EntityDeleteFn>(vtable[1])(ent);
    } else {
        WriteLog("WARN: CObject deleting destructor unavailable for entity %p.", ent);
    }
}

static void* CreateObjectCompat(int modelId) {
    // Android 2.10 exports CObject::Create(int, bool); prefer it first.
    if (g_objectCreate2) {
        return g_objectCreate2(modelId, true);
    }
    if (g_objectCreate1) {
        return g_objectCreate1(modelId);
    }
    if (g_objectNew && g_objectCtor2) {
        // GTA SA CObject::operator new ignores size on pool allocator; 0x200 is safe on ARM64.
        void* mem = g_objectNew(0x200);
        if (mem) {
            g_objectCtor2(mem, modelId, true);
            return mem;
        }
    }
    return nullptr;
}

static bool HasObjectCreator() {
    return (g_objectCreate1 != nullptr) ||
           (g_objectCreate2 != nullptr) ||
           (g_objectNew != nullptr && g_objectCtor2 != nullptr);
}

static void* SpawnObjectOnGameThread(const PlacedObject& obj, std::string& outStatus) {
    if (!HasObjectCreator() || !g_worldAdd) {
        char diag[160];
        std::snprintf(diag, sizeof(diag),
                      "Simbol spawn kurang (C1=%d C2=%d New=%d Ctor=%d Add=%d)",
                      g_objectCreate1 ? 1 : 0,
                      g_objectCreate2 ? 1 : 0,
                      g_objectNew ? 1 : 0,
                      g_objectCtor2 ? 1 : 0,
                      g_worldAdd ? 1 : 0);
        outStatus = diag;
        return nullptr;
    }
    if (obj.modelId <= 0 || obj.modelId >= 26000 || !IsModelLoadedInGameInfo(obj.modelId)) {
        WriteLog("Spawn blocked: model info missing or invalid for ID %d.", obj.modelId);
        outStatus = "Model SA-MP ID " + std::to_string(obj.modelId) + " belum terdaftar di game.";
        return nullptr;
    }
    if (g_requestModel && g_loadRequested) {
        g_requestModel(obj.modelId, 2); // STRFLAG_DONTDELETE
        g_loadRequested(false);
    }
    void* ent = CreateObjectCompat(obj.modelId);
    if (!ent || reinterpret_cast<uintptr_t>(ent) < 0x10000) {
        WriteLog("CreateObjectCompat failed for model ID %d (ent=%p).", obj.modelId, ent);
        outStatus = "Gagal membuat objek model ID " + std::to_string(obj.modelId) + ".";
        return nullptr;
    }

    const uintptr_t base = reinterpret_cast<uintptr_t>(ent);
    auto** vtable = *reinterpret_cast<void***>(ent);
    auto* rwObject = reinterpret_cast<void**>(base + 0x20);
    auto* entityFlags = reinterpret_cast<uint64_t*>(base + 0x28);
    if (entityFlags) *entityFlags |= kEntityVisibleMask;

    if (rwObject && !*rwObject && vtable && vtable[8]) {
        reinterpret_cast<CreateRwObjectFn>(vtable[8])(ent);
    }

    const bool hasRw = (rwObject && *rwObject != nullptr);
    ApplyEntityTransformOnGameThread(ent, obj.pos, obj.rot, obj.scaleVec, false);
    g_worldAdd(ent);

    WriteLog("Spawned SA-MP ID %d (%s) at (%.2f, %.2f, %.2f), entity=%p rw=%p.",
             obj.modelId, obj.name.c_str(), obj.pos.x, obj.pos.y, obj.pos.z,
             ent, rwObject ? *rwObject : nullptr);
    if (hasRw) {
        outStatus = "Spawn OK: ID " + std::to_string(obj.modelId) + " (" + obj.name + ")";
    } else {
        outStatus = "ID " + std::to_string(obj.modelId) + " dibuat, tapi mesh 3D (RW) kosong.";
    }
    return ent;
}

static void ProcessMapCommandsOnGameThread() {
    std::vector<MapCmd> cmds;
    {
        std::lock_guard<std::mutex> lock(g_mapCmdMutex);
        if (g_mapCmdQueue.empty()) return;
        cmds.swap(g_mapCmdQueue);
    }

    std::unordered_set<void*> livePool;
    const bool poolValid = CollectLiveObjectPool(livePool);

    for (const MapCmd& cmd : cmds) {
        std::string status;
        switch (cmd.type) {
            case MapCmdType::SpawnPreview: {
                if (g_previewEntity) {
                    DespawnEntityOnGameThread(g_previewEntity, true, g_previewModelId, &g_previewPos, &livePool, poolValid);
                    livePool.erase(g_previewEntity);
                    g_previewEntity = nullptr;
                }
                g_previewEntity = SpawnObjectOnGameThread(cmd.data, status);
                g_previewModelId = cmd.data.modelId;
                g_previewPos = cmd.data.pos;
                if (g_previewEntity) livePool.insert(g_previewEntity);
                std::lock_guard<std::mutex> slock(g_stateMutex);
                g_state.mapStatus = status;
                break;
            }
            case MapCmdType::DespawnPreview: {
                if (g_previewEntity) {
                    DespawnEntityOnGameThread(g_previewEntity, true, g_previewModelId, &g_previewPos, &livePool, poolValid);
                    livePool.erase(g_previewEntity);
                    g_previewEntity = nullptr;
                    g_previewModelId = 0;
                }
                break;
            }
            case MapCmdType::ApplyPreviewTransform: {
                if (g_previewEntity && IsTrackedEntityLive(g_previewEntity, g_previewModelId, g_previewPos, &livePool, poolValid)) {
                    ApplyEntityTransformOnGameThread(g_previewEntity, cmd.data.pos, cmd.data.rot, cmd.data.scaleVec);
                    g_previewPos = cmd.data.pos;
                } else if (g_previewEntity) {
                    g_scaledColliders.erase(g_previewEntity);
                    g_previewEntity = SpawnObjectOnGameThread(cmd.data, status);
                    g_previewModelId = cmd.data.modelId;
                    g_previewPos = cmd.data.pos;
                    if (g_previewEntity) livePool.insert(g_previewEntity);
                }
                break;
            }
            case MapCmdType::CommitPreviewToId: {
                if (cmd.mapId != 0) g_loadedMapIds.insert(cmd.mapId);
                if (g_previewEntity && IsTrackedEntityLive(g_previewEntity, g_previewModelId, g_previewPos, &livePool, poolValid)) {
                    ApplyEntityTransformOnGameThread(g_previewEntity, cmd.data.pos, cmd.data.rot, cmd.data.scaleVec);
                    g_spawnedMapObjs[cmd.objId] = { g_previewEntity, cmd.mapId, cmd.data.modelId, cmd.data.pos, cmd.data.rot, cmd.data.scaleVec };
                    g_previewEntity = nullptr;
                    g_previewModelId = 0;
                } else {
                    if (g_previewEntity) {
                        g_scaledColliders.erase(g_previewEntity);
                        g_previewEntity = nullptr;
                        g_previewModelId = 0;
                    }
                    void* ent = SpawnObjectOnGameThread(cmd.data, status);
                    if (ent) {
                        livePool.insert(ent);
                        g_spawnedMapObjs[cmd.objId] = { ent, cmd.mapId, cmd.data.modelId, cmd.data.pos, cmd.data.rot, cmd.data.scaleVec };
                    }
                }
                break;
            }
            case MapCmdType::BeginEditPlaced:
            case MapCmdType::ApplyEditTransform:
            case MapCmdType::CancelEditPlaced: {
                if (cmd.mapId != 0) g_loadedMapIds.insert(cmd.mapId);
                auto it = g_spawnedMapObjs.find(cmd.objId);
                if (it != g_spawnedMapObjs.end() && it->second.ent &&
                    IsTrackedEntityLive(it->second.ent, it->second.modelId, it->second.pos, &livePool, poolValid)) {
                    ApplyEntityTransformOnGameThread(it->second.ent, cmd.data.pos, cmd.data.rot, cmd.data.scaleVec);
                    it->second.pos = cmd.data.pos;
                    it->second.rot = cmd.data.rot;
                    it->second.scaleVec = cmd.data.scaleVec;
                    it->second.modelId = cmd.data.modelId;
                } else {
                    // Entity was freed/recycled by GTA SA; respawn cleanly in-place.
                    if (it != g_spawnedMapObjs.end() && it->second.ent) {
                        g_scaledColliders.erase(it->second.ent);
                    }
                    void* ent = SpawnObjectOnGameThread(cmd.data, status);
                    if (ent) {
                        livePool.insert(ent);
                        g_spawnedMapObjs[cmd.objId] = { ent, cmd.mapId, cmd.data.modelId, cmd.data.pos, cmd.data.rot, cmd.data.scaleVec };
                    }
                }
                break;
            }
            case MapCmdType::SpawnPlaced: {
                if (cmd.mapId != 0) g_loadedMapIds.insert(cmd.mapId);
                auto it = g_spawnedMapObjs.find(cmd.objId);
                if (it != g_spawnedMapObjs.end()) {
                    if (it->second.ent) {
                        DespawnEntityOnGameThread(it->second.ent, true, it->second.modelId, &it->second.pos, &livePool, poolValid);
                        livePool.erase(it->second.ent);
                    }
                    g_spawnedMapObjs.erase(it);
                }
                void* ent = SpawnObjectOnGameThread(cmd.data, status);
                if (ent) {
                    livePool.insert(ent);
                    g_spawnedMapObjs[cmd.objId] = { ent, cmd.mapId, cmd.data.modelId, cmd.data.pos, cmd.data.rot, cmd.data.scaleVec };
                }
                break;
            }
            case MapCmdType::DespawnPlaced: {
                auto it = g_spawnedMapObjs.find(cmd.objId);
                if (it != g_spawnedMapObjs.end()) {
                    if (it->second.ent) {
                        DespawnEntityOnGameThread(it->second.ent, true, it->second.modelId, &it->second.pos, &livePool, poolValid);
                        livePool.erase(it->second.ent);
                    }
                    g_spawnedMapObjs.erase(it);
                }
                break;
            }
            case MapCmdType::DespawnMap: {
                g_loadedMapIds.erase(cmd.mapId);
                size_t removedLive = 0;
                size_t skippedStale = 0;
                for (auto it = g_spawnedMapObjs.begin(); it != g_spawnedMapObjs.end(); ) {
                    if (it->second.mapId == cmd.mapId) {
                        if (it->second.ent) {
                            if (IsTrackedEntityLive(it->second.ent, it->second.modelId, it->second.pos, &livePool, poolValid)) {
                                DespawnEntityOnGameThread(it->second.ent, false);
                                livePool.erase(it->second.ent);
                                ++removedLive;
                            } else {
                                g_scaledColliders.erase(it->second.ent);
                                ++skippedStale;
                            }
                        }
                        it = g_spawnedMapObjs.erase(it);
                    } else {
                        ++it;
                    }
                }
                WriteLog("DespawnMap #%llu complete (removedLive=%zu, skippedStale=%zu).",
                         static_cast<unsigned long long>(cmd.mapId), removedLive, skippedStale);
                break;
            }
            case MapCmdType::SpawnMap: {
                g_loadedMapIds.insert(cmd.mapId);
                std::vector<PlacedObject> mapObjs;
                {
                    std::lock_guard<std::mutex> slock(g_stateMutex);
                    for (const MapProject& m : g_state.maps) {
                        if (m.id == cmd.mapId) {
                            mapObjs = m.objects;
                            break;
                        }
                    }
                }
                size_t okCount = 0;
                for (const PlacedObject& o : mapObjs) {
                    auto existing = g_spawnedMapObjs.find(o.id);
                    if (existing != g_spawnedMapObjs.end() && existing->second.ent &&
                        IsTrackedEntityLive(existing->second.ent, existing->second.modelId, existing->second.pos, &livePool, poolValid)) {
                        continue;
                    }
                    if (existing != g_spawnedMapObjs.end() && existing->second.ent) {
                        g_scaledColliders.erase(existing->second.ent);
                    }
                    void* ent = SpawnObjectOnGameThread(o, status);
                    if (ent) {
                        livePool.insert(ent);
                        g_spawnedMapObjs[o.id] = { ent, cmd.mapId, o.modelId, o.pos, o.rot, o.scaleVec };
                        ++okCount;
                    }
                }
                if (okCount > 0) {
                    WriteLog("SpawnMap #%llu spawned %zu object(s).",
                             static_cast<unsigned long long>(cmd.mapId), okCount);
                }
                break;
            }
            case MapCmdType::SpawnAllSavedMaps: {
                std::vector<std::pair<uint64_t, PlacedObject>> allObjs;
                {
                    std::lock_guard<std::mutex> slock(g_stateMutex);
                    for (const MapProject& m : g_state.maps) {
                        g_loadedMapIds.insert(m.id);
                        for (const PlacedObject& o : m.objects) {
                            allObjs.push_back({ m.id, o });
                        }
                    }
                }
                size_t okCount = 0;
                for (const auto& pair : allObjs) {
                    const uint64_t mapId = pair.first;
                    const PlacedObject& o = pair.second;
                    auto existing = g_spawnedMapObjs.find(o.id);
                    if (existing != g_spawnedMapObjs.end() && existing->second.ent &&
                        IsTrackedEntityLive(existing->second.ent, existing->second.modelId, existing->second.pos, &livePool, poolValid)) {
                        continue;
                    }
                    if (existing != g_spawnedMapObjs.end() && existing->second.ent) {
                        g_scaledColliders.erase(existing->second.ent);
                    }
                    void* ent = SpawnObjectOnGameThread(o, status);
                    if (ent) {
                        livePool.insert(ent);
                        g_spawnedMapObjs[o.id] = { ent, mapId, o.modelId, o.pos, o.rot, o.scaleVec };
                        ++okCount;
                    }
                }
                if (okCount > 0) {
                    WriteLog("SpawnAllSavedMaps spawned %zu object(s).", okCount);
                }
                break;
            }
            default:
                break;
        }
    }
}


// ============================================================
// ACTOR RUNTIME SYSTEM (v0.7.0)
// ============================================================
struct SpawnedActorEnt {
    void* ped = nullptr;
    int32_t modelId = 7;
    Vec3 lastPos {};
    std::string appliedAnimBlock;
    std::string appliedAnimName;
    void* appliedAnimHierarchy = nullptr; // Hierarchy currently applied by this plugin.
    int64_t animRetryMs = 0;
    int64_t animBlockReqMs = 0;
    int64_t respawnRetryMs = 0;
    int32_t respawnFailCount = 0;
    bool waitingForModel = false;
    void* heldEnt = nullptr;
    int32_t heldModelId = 0;
    Vec3 heldLastPos {};
    PlacedActor data {};
};

enum class ActorCmdType {
    None = 0,
    Preview,
    PreviewPick,
    PreviewCancel,
    Spawn,
    Transform,
    ApplyAnim,
    ClearAnim,
    SetProp,
    ClearProp,
    Despawn
};

struct ActorCmd {
    ActorCmdType type = ActorCmdType::None;
    uint64_t actorId = 0;
    PlacedActor data {};
};

static std::mutex g_actorCmdMutex;
static std::vector<ActorCmd> g_actorCmdQueue;
static std::unordered_map<uint64_t, SpawnedActorEnt> g_spawnedActors;
static SpawnedActorEnt g_previewActor {};
static PlacedActor g_pendingPreviewData {};
static bool g_pendingPreview = false;
static int64_t g_pendingPreviewRetryMs = 0;
static int64_t g_lastActorMaintainMs = 0;

static void EnqueueActorCmd(const ActorCmd& cmd) {
    std::lock_guard<std::mutex> lock(g_actorCmdMutex);
    if (cmd.type == ActorCmdType::Preview) {
        for (ActorCmd& existing : g_actorCmdQueue) {
            if (existing.type == ActorCmdType::Preview) {
                existing.data = cmd.data;
                return;
            }
        }
    }
    if (cmd.type == ActorCmdType::Transform) {
        for (ActorCmd& existing : g_actorCmdQueue) {
            if (existing.type == ActorCmdType::Transform && existing.actorId == cmd.actorId) {
                existing.data = cmd.data;
                return;
            }
        }
    }
    if (g_actorCmdQueue.size() < 128) {
        g_actorCmdQueue.push_back(cmd);
    }
}


static bool EnsureSpecialMissionPedModel(int32_t modelId, std::string& outStatus) {
    int slot = -1;
    const char* modelName = nullptr;
    if (modelId == 1) {
        slot = 0;
        modelName = "TRUTH";
    } else if (modelId == 2) {
        slot = 1;
        modelName = "MACCER";
    } else {
        return true;
    }

    if (!g_modelInfoPtrs) {
        outStatus = "Tabel model GTA belum tersedia untuk aktor khusus.";
        WriteLog("SpecialPed blocked: model-info table unavailable id=%d.", modelId);
        return false;
    }

    void* modelInfo = g_modelInfoPtrs[modelId];
    if (!g_specialPedModelInitialized[slot]) {
        if (!g_addPedModel || !g_setModelColModel || !g_tempPedColModel) {
            outStatus = "Simbol inisialisasi model khusus " + std::string(modelName) + " belum tersedia.";
            WriteLog("SpecialPed blocked: missing setup symbols id=%d add=%p setCol=%p pedCol=%p.",
                     modelId, reinterpret_cast<void*>(g_addPedModel),
                     reinterpret_cast<void*>(g_setModelColModel), g_tempPedColModel);
            return false;
        }

        // Special mission slots must receive a fresh CPedModelInfo even when another
        // component has already left a non-null model-info pointer in the slot.
        // This mirrors the game's special-character setup used by SA compatibility layers.
        void* previousModelInfo = modelInfo;
        modelInfo = g_addPedModel(modelId);
        if (!modelInfo || reinterpret_cast<uintptr_t>(modelInfo) < 0x10000) {
            outStatus = "Gagal membuat data model khusus " + std::string(modelName) + ".";
            WriteLog("SpecialPed registration failed: AddPedModel returned %p for id=%d previous=%p.",
                     modelInfo, modelId, previousModelInfo);
            return false;
        }

        if (g_modelInfoPtrs[modelId] != modelInfo) {
            outStatus = "Registrasi data model khusus " + std::string(modelName) + " tidak cocok.";
            WriteLog("SpecialPed registration mismatch: id=%d returned=%p table=%p previous=%p.",
                     modelId, modelInfo, g_modelInfoPtrs[modelId], previousModelInfo);
            return false;
        }

        // AddPedModel initializes a fresh CPedModelInfo. Attach the shared pedestrian
        // collision model required by the game before asking the streamer for its DFF/TXD.
        g_setModelColModel(modelInfo, g_tempPedColModel, false);
        g_specialPedModelInitialized[slot] = true;
        WriteLog("SpecialPed model-info initialized: id=%d name=%s previous=%p info=%p col=%p.",
                 modelId, modelName, previousModelInfo, modelInfo, g_tempPedColModel);
    } else {
        modelInfo = g_modelInfoPtrs[modelId];
    }

    if (reinterpret_cast<uintptr_t>(modelInfo) < 0x10000) {
        outStatus = "Data model khusus " + std::string(modelName) + " tidak valid.";
        WriteLog("SpecialPed invalid model-info pointer: id=%d info=%p.", modelId, modelInfo);
        return false;
    }

    auto** vtable = *reinterpret_cast<void***>(modelInfo);
    if (!vtable || !vtable[5]) {
        outStatus = "Tipe data model khusus " + std::string(modelName) + " tidak valid.";
        WriteLog("SpecialPed invalid model-info vtable: id=%d info=%p vtable=%p.",
                 modelId, modelInfo, vtable ? *reinterpret_cast<void**>(vtable) : nullptr);
        return false;
    }

    using GetModelTypeFn = uint8_t (*)(void*);
    const uint8_t modelType = reinterpret_cast<GetModelTypeFn>(vtable[5])(modelInfo);
    if (modelType != 7) { // MI_TYPE_PED
        outStatus = "ID " + std::to_string(modelId) + " bukan data model ped.";
        WriteLog("SpecialPed wrong model type: id=%d info=%p type=%u expected=7.",
                 modelId, modelInfo, static_cast<unsigned>(modelType));
        return false;
    }

    const auto* layout = reinterpret_cast<const BaseModelInfo64Layout*>(modelInfo);
    if (!layout->colModel) {
        if (!g_setModelColModel || !g_tempPedColModel) {
            outStatus = "Collision model khusus " + std::string(modelName) + " belum tersedia.";
            WriteLog("SpecialPed missing collision model: id=%d info=%p setCol=%p pedCol=%p.",
                     modelId, modelInfo, reinterpret_cast<void*>(g_setModelColModel), g_tempPedColModel);
            return false;
        }
        g_setModelColModel(modelInfo, g_tempPedColModel, false);
    }

    if (!g_requestSpecialModel) {
        outStatus = "Streaming khusus " + std::string(modelName) + " tidak tersedia.";
        WriteLog("SpecialPed blocked: CStreaming::RequestSpecialModel missing for id=%d.", modelId);
        return false;
    }

    if (!g_specialPedRequestIssued[slot]) {
        // Truth and Maccer are mission models in slots 1 and 2, not ordinary peds.ide
        // entries. RequestSpecialModel assigns their DFF/TXD streaming metadata by name.
        g_requestSpecialModel(modelId, modelName, 2); // STRFLAG_DONTDELETE
        g_specialPedRequestIssued[slot] = true;
        WriteLog("SpecialPed streaming request issued: id=%d name=%s info=%p.",
                 modelId, modelName, modelInfo);
    }

    return true;
}

static void* GetPedModelRwObject(int32_t modelId,
                                  void** outModelInfo = nullptr,
                                  uint8_t* outModelType = nullptr) {
    if (outModelInfo) *outModelInfo = nullptr;
    if (outModelType) *outModelType = 0xFF;
    if (!g_modelInfoPtrs || modelId < 0 || modelId > 312) return nullptr;

    void* modelInfo = g_modelInfoPtrs[modelId];
    if (!modelInfo || reinterpret_cast<uintptr_t>(modelInfo) < 0x10000) return nullptr;
    if (outModelInfo) *outModelInfo = modelInfo;

    // Android 2.10 CBaseModelInfo::GetModelType is virtual slot 5.
    // MI_TYPE_PED is 7. Do not pass an object/vehicle model to CPopulation::AddPed.
    auto** vtable = *reinterpret_cast<void***>(modelInfo);
    if (!vtable || !vtable[5]) return nullptr;
    using GetModelTypeFn = uint8_t (*)(void*);
    const uint8_t modelType = reinterpret_cast<GetModelTypeFn>(vtable[5])(modelInfo);
    if (outModelType) *outModelType = modelType;

    const auto* layout = reinterpret_cast<const BaseModelInfo64Layout*>(modelInfo);
    void* rwObject = layout->rwObject;
    if (!rwObject || reinterpret_cast<uintptr_t>(rwObject) < 0x10000) return nullptr;
    return rwObject;
}

static bool HasPedCreator() {
    // Actor preview must have the engine's canonical cleanup path. Do not enable
    // spawning if a preview ped could not be safely removed when changing models.
    if (!g_worldAdd || !g_populationRemovePed) return false;
    return (g_civPedNew != nullptr && g_civPedCtor != nullptr) || (g_popAddPed != nullptr);
}

static bool CollectLivePedPool(std::unordered_set<void*>& outLive) {
    outLive.clear();
    if (!g_pedPoolPtr || !*g_pedPoolPtr || !g_getPed) return false;
    RawPool* pool = *g_pedPoolPtr;
    if (!pool->objects || !pool->byteMap || pool->size <= 0 || pool->size >= 10000) return false;
    for (int32_t i = 0; i < pool->size; ++i) {
        if (pool->byteMap[i] & 0x80) continue;
        const int handle = (i << 8) | (pool->byteMap[i] & 0x7F);
        void* ped = g_getPed(handle);
        if (ped) outLive.insert(ped);
    }
    return true;
}

static bool IsTrackedPedLive(void* ped,
                             int32_t expectedModelId,
                             const std::unordered_set<void*>* livePool,
                             bool poolValid) {
    if (!ped) return false;
    if (reinterpret_cast<uintptr_t>(ped) < 0x10000) return false;
    if (poolValid && livePool && livePool->find(ped) == livePool->end()) {
        return false;
    }
    int32_t curModel = 0;
    Vec3 curPos {};
    bool isBld = false;
    if (!ReadEntityInfoSafe(ped, curModel, curPos, isBld)) return false;
    if (expectedModelId > 0 && curModel != expectedModelId) return false;
    return true;
}

static void SetActorStatus(const std::string& msg) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_state.actorStatus = msg;
}

static void ApplyPedTransformOnGameThread(void* ped, const Vec3& pos, const Vec3& rotDeg) {
    if (!ped || reinterpret_cast<uintptr_t>(ped) < 0x10000) return;
    const uintptr_t base = reinterpret_cast<uintptr_t>(ped);
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    const float rad = rotDeg.z * kDegToRad;

    if (g_setPosn) {
        g_setPosn(ped, pos.x, pos.y, pos.z);
    } else {
        *reinterpret_cast<Vec3*>(base + 0x08) = pos;
    }

    // SetHeading only changes the simple placement heading when m_matrix is null.
    // Allocate the real matrix first so actor yaw is written into its live transform.
    auto** matSlot = reinterpret_cast<float**>(base + 0x18);
    float* mat = matSlot ? *matSlot : nullptr;
    if ((!mat || reinterpret_cast<uintptr_t>(mat) < 0x10000) && g_allocateMatrix) {
        g_allocateMatrix(ped);
        mat = matSlot ? *matSlot : nullptr;
    }

    if (g_setHeading) {
        g_setHeading(ped, rad);
    }

    if (mat && reinterpret_cast<uintptr_t>(mat) >= 0x10000) {
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        mat[0] = c; mat[1] = s; mat[2] = 0.0f; mat[3] = 0.0f;
        mat[4] = -s; mat[5] = c; mat[6] = 0.0f; mat[7] = 0.0f;
        mat[8] = 0.0f; mat[9] = 0.0f; mat[10] = 1.0f; mat[11] = 0.0f;
        mat[12] = pos.x; mat[13] = pos.y; mat[14] = pos.z;
    } else {
        WriteLog("Actor rotation matrix unavailable ped=%p alloc=%p.",
                 ped, reinterpret_cast<void*>(g_allocateMatrix));
    }

    void* rwObject = *reinterpret_cast<void**>(base + 0x20);
    if (rwObject && reinterpret_cast<uintptr_t>(rwObject) >= 0x10000) {
        if (g_updateRwMatrix) g_updateRwMatrix(ped);
        if (g_updateRwFrame) g_updateRwFrame(ped);
    }
}

static bool ApplyActorAnimOnGameThread(SpawnedActorEnt& ent, int64_t nowMs) {
    if (!ent.ped || ent.data.animBlock.empty() || ent.data.animName.empty()) return false;
    if (!g_getAnimBlock || !g_getAnim || (!g_addAnim && !g_blendAnim)) return false;

    const uintptr_t base = reinterpret_cast<uintptr_t>(ent.ped);
    void* clump = *reinterpret_cast<void**>(base + 0x20); // CEntity::m_pRwObject (RpClump*)
    if (!clump || reinterpret_cast<uintptr_t>(clump) < 0x10000) return false;

    void* block = g_getAnimBlock(ent.data.animBlock.c_str());
    if (!block) return false;

    // Request IFP streaming only when not already loaded, with cooldown to avoid game-thread stalls.
    if (g_getAnimBlockIdx && g_requestModel && g_loadRequested && nowMs >= ent.animBlockReqMs) {
        const int idx = g_getAnimBlockIdx(ent.data.animBlock.c_str());
        if (idx >= 0) {
            constexpr int kIfpBaseModelId = 25575;
            const int ifpId = idx + kIfpBaseModelId;
            const bool loaded = (g_hasModelLoaded != nullptr) ? g_hasModelLoaded(ifpId) : false;
            if (!loaded) {
                g_requestModel(ifpId, 2);
                g_loadRequested(false);
            }
            ent.animBlockReqMs = nowMs + 2500;
        }
    }

    void* hier = g_getAnim(ent.data.animName.c_str(), block);
    if (!hier) {
        ent.animRetryMs = nowMs + 600;
        return false;
    }
    if (g_uncompressAnim) {
        g_uncompressAnim(hier);
    }
    // BlendAnimation performs the native cross-fade. Do not remove every clump
    // association: GTA ped tasks may still hold pointers to movement/action associations.
    const int flags = ent.data.animLoop ? (0x02 | 0x04) : 0x01; // LOOP | UPDATE_SPEED or STARTED
    void* assoc = nullptr;
    if (g_blendAnim) {
        assoc = g_blendAnim(clump, hier, flags, 8.0f);
    } else if (g_addAnim) {
        assoc = g_addAnim(clump, hier, flags);
    }
    if (assoc) {
        ent.appliedAnimBlock = ent.data.animBlock;
        ent.appliedAnimName = ent.data.animName;
        ent.appliedAnimHierarchy = hier;
        ent.animRetryMs = 0;
        WriteLog("ActorAnim OK id=%llu %s/%s assoc=%p",
                 static_cast<unsigned long long>(ent.data.id),
                 ent.data.animBlock.c_str(), ent.data.animName.c_str(), assoc);
        return true;
    }
    ent.animRetryMs = nowMs + 800;
    return false;
}

static void DespawnActorHeldProp(SpawnedActorEnt& ent,
                                 const std::unordered_set<void*>* liveObjPool,
                                 bool objPoolValid) {
    if (!ent.heldEnt) return;
    DespawnEntityOnGameThread(ent.heldEnt, true, ent.heldModelId, &ent.heldLastPos, liveObjPool, objPoolValid);
    ent.heldEnt = nullptr;
    ent.heldModelId = 0;
}

static void UpdateActorHeldPropOnGameThread(SpawnedActorEnt& ent,
                                            const std::unordered_set<void*>* liveObjPool,
                                            bool objPoolValid) {
    if (ent.data.heldModelId <= 0) {
        DespawnActorHeldProp(ent, liveObjPool, objPoolValid);
        return;
    }
    // Check if held entity needs respawn (missing, changed model, or streamed out)
    const bool needRespawn =
        !ent.heldEnt ||
        ent.heldModelId != ent.data.heldModelId ||
        !IsTrackedEntityLive(ent.heldEnt, ent.heldModelId, ent.heldLastPos, liveObjPool, objPoolValid);

    if (needRespawn) {
        DespawnActorHeldProp(ent, liveObjPool, objPoolValid);
        if (HasObjectCreator() && ent.data.heldModelId > 0 && ent.data.heldModelId < 26000) {
            if (g_requestModel && g_loadRequested) {
                g_requestModel(ent.data.heldModelId, 2);
                g_loadRequested(false);
            }
            void* obj = CreateObjectCompat(ent.data.heldModelId);
            if (obj && reinterpret_cast<uintptr_t>(obj) >= 0x10000) {
                const uintptr_t obase = reinterpret_cast<uintptr_t>(obj);
                auto** ovt = *reinterpret_cast<void***>(obj);
                auto* rwObj = reinterpret_cast<void**>(obase + 0x20);
                auto* eFlags = reinterpret_cast<uint64_t*>(obase + 0x28);
                if (eFlags) {
                    *eFlags |= kEntityVisibleMask;
                    *eFlags &= ~kEntityUsesCollisionMask; // prop in hand shouldn't block player
                }
                if (rwObj && !*rwObj && ovt && ovt[8]) {
                    reinterpret_cast<CreateRwObjectFn>(ovt[8])(obj);
                }
                ent.heldEnt = obj;
                ent.heldModelId = ent.data.heldModelId;
                if (g_worldAdd) g_worldAdd(obj);
            }
        }
    }

    if (!ent.heldEnt || !ent.ped) return;

    // Compute hand bone world position (25 = Right Hand, 35 = Left Hand)
    Vec3 handPos = ent.data.pos;
    bool gotBone = false;
    if (g_getBonePos) {
        const uint32_t boneId = (ent.data.heldHand == 1) ? 35U : 25U;
        g_getBonePos(ent.ped, handPos, boneId, false);
        if (std::isfinite(handPos.x) && std::isfinite(handPos.y) && std::isfinite(handPos.z)) {
            gotBone = true;
        }
    }
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    const float hRad = ent.data.rot.z * kDegToRad;
    const float ch = std::cos(hRad);
    const float sh = std::sin(hRad);
    if (!gotBone) {
        const float side = (ent.data.heldHand == 1) ? -0.32f : 0.32f;
        handPos.x = ent.data.pos.x + side * ch;
        handPos.y = ent.data.pos.y + side * sh;
        handPos.z = ent.data.pos.z + 0.05f;
    }

    // Apply rotated fine offset
    const float ox = ent.data.heldOffset.x;
    const float oy = ent.data.heldOffset.y;
    const float oz = ent.data.heldOffset.z;
    Vec3 finalPos {
        handPos.x + ox * ch - oy * sh,
        handPos.y + ox * sh + oy * ch,
        handPos.z + oz
    };
    Vec3 finalRot {
        ent.data.heldRot.x,
        ent.data.heldRot.y,
        ent.data.rot.z + ent.data.heldRot.z
    };
    Vec3 oneScale { 1.0f, 1.0f, 1.0f };
    ApplyEntityTransformOnGameThread(ent.heldEnt, finalPos, finalRot, oneScale, false);
    ent.heldLastPos = finalPos;
}

static void* SpawnPedOnGameThread(const PlacedActor& actor,
                                  std::string& outStatus,
                                  bool* outWaitingForModel = nullptr) {
    if (outWaitingForModel) *outWaitingForModel = false;
    if (!HasPedCreator()) {
        outStatus = "Simbol spawn aktor belum tersedia.";
        return nullptr;
    }
    if (actor.modelId <= 0 || actor.modelId > 312) {
        outStatus = "ID skin aktor tidak valid: " + std::to_string(actor.modelId);
        return nullptr;
    }
    if (!EnsureSpecialMissionPedModel(actor.modelId, outStatus)) {
        return nullptr;
    }
    // CStreaming::HasModelLoaded is inline in the Android 2.10 headers and is
    // commonly not exported as a dynamic symbol. Checking that optional symbol
    // can silently skip the readiness test. CBaseModelInfo::m_pRwObject is the
    // authoritative prerequisite used by CPed::SetModelIndex/RpAnimBlendClumpInit.
    void* modelInfo = nullptr;
    uint8_t modelType = 0xFF;
    void* modelRwObject = GetPedModelRwObject(actor.modelId, &modelInfo, &modelType);
    if (!modelInfo) {
        outStatus = "Data model GTA untuk aktor ID " + std::to_string(actor.modelId) + " tidak tersedia.";
        WriteLog("SpawnPed blocked: model info missing id=%d table=%p.", actor.modelId, g_modelInfoPtrs);
        return nullptr;
    }
    if (modelType != 7) { // MI_TYPE_PED
        outStatus = "Model ID " + std::to_string(actor.modelId) + " bukan tipe model ped.";
        WriteLog("SpawnPed blocked: wrong model type id=%d info=%p type=%u expected=7.",
                 actor.modelId, modelInfo, static_cast<unsigned>(modelType));
        return nullptr;
    }
    if (!modelRwObject) {
        if (g_requestModel) {
            g_requestModel(actor.modelId, 2); // STRFLAG_DONTDELETE
        }
        if (g_loadRequested) {
            g_loadRequested(false);
        }
        modelRwObject = GetPedModelRwObject(actor.modelId, &modelInfo, &modelType);
    }
    if (modelType != 7) {
        outStatus = "Model ID " + std::to_string(actor.modelId) + " bukan tipe model ped.";
        WriteLog("SpawnPed blocked after streaming: wrong model type id=%d info=%p type=%u expected=7.",
                 actor.modelId, modelInfo, static_cast<unsigned>(modelType));
        return nullptr;
    }
    if (!modelRwObject) {
        if (outWaitingForModel) *outWaitingForModel = true;
        outStatus = "Memuat model aktor ID " + std::to_string(actor.modelId) + "...";
        static int32_t lastWaitModelId = -1;
        static int64_t lastWaitLogMs = 0;
        const int64_t waitNow = NowMs();
        if (lastWaitModelId != actor.modelId || waitNow - lastWaitLogMs >= 1000) {
            WriteLog("SpawnPed deferred: model RW object not ready id=%d info=%p request=%p load=%p hasLoadedSym=%p.",
                     actor.modelId, modelInfo,
                     reinterpret_cast<void*>(g_requestModel),
                     reinterpret_cast<void*>(g_loadRequested),
                     reinterpret_cast<void*>(g_hasModelLoaded));
            lastWaitModelId = actor.modelId;
            lastWaitLogMs = waitNow;
        }
        return nullptr;
    }

    WriteLog("SpawnPed preflight passed: id=%d modelInfo=%p modelType=%u rwTemplate=%p.",
             actor.modelId, modelInfo, static_cast<unsigned>(modelType), modelRwObject);
    const int pedType = (actor.gender == ActorGender::Female) ? 5 : 4; // CIVFEMALE : CIVMALE
    void* ped = nullptr;
    if (g_popAddPed) {
        // Primary path: GTA SA's own safe factory (handles pool stride, AI init, and CWorld::Add cleanly).
        ped = g_popAddPed(pedType, static_cast<uint32_t>(actor.modelId), actor.pos, false);
    } else if (g_civPedNew && g_civPedCtor) {
        ped = g_civPedNew(0x900);
        if (ped) {
            g_civPedCtor(ped, pedType, static_cast<uint32_t>(actor.modelId));
            if (g_worldAdd) g_worldAdd(ped);
        }
    }

    if (!ped || reinterpret_cast<uintptr_t>(ped) < 0x10000) {
        WriteLog("SpawnPed failed for model ID %d.", actor.modelId);
        outStatus = "Gagal spawn aktor ID " + std::to_string(actor.modelId) + ".";
        return nullptr;
    }

    // Defensive postcondition: every live CPed must own its RenderWare clump.
    // If the factory returned a partial entity, remove it through the engine API.
    void* pedRwObject = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(ped) + 0x20);
    if (!pedRwObject || reinterpret_cast<uintptr_t>(pedRwObject) < 0x10000) {
        WriteLog("SpawnPed rejected partial ped: model=%d ped=%p rw=%p.", actor.modelId, ped, pedRwObject);
        if (g_populationRemovePed) g_populationRemovePed(ped);
        outStatus = "Model aktor ID " + std::to_string(actor.modelId) + " belum memiliki clump.";
        return nullptr;
    }

    if (g_setCharCreatedBy) {
        g_setCharCreatedBy(ped, 2); // MISSION_CHAR: prevents population streamer from deleting it
    }
    ApplyPedTransformOnGameThread(ped, actor.pos, actor.rot);

    WriteLog("Spawned Actor ID %d (%s) at (%.2f, %.2f, %.2f), ped=%p.",
             actor.modelId, actor.name.c_str(), actor.pos.x, actor.pos.y, actor.pos.z, ped);
    outStatus = "Aktor OK: " + actor.name + " (ID " + std::to_string(actor.modelId) + ")";
    return ped;
}

static void DespawnPedOnGameThread(void* ped,
                                   int32_t expectedModelId,
                                   const std::unordered_set<void*>* livePedPool,
                                   bool pedPoolValid) {
    if (!ped) return;
    if (!IsTrackedPedLive(ped, expectedModelId, livePedPool, pedPoolValid)) {
        WriteLog("Skip stale ped despawn ptr=%p model=%d", ped, expectedModelId);
        return;
    }
    if (!g_populationRemovePed) {
        WriteLog("WARN: CPopulation::RemovePed is unavailable; refusing unsafe actor cleanup ptr=%p model=%d.", ped, expectedModelId);
        return;
    }
    // CPed's engine-owned removal routine performs the correct world unlink and
    // deleting-destructor sequence. Do not call CWorld::Remove first and do not
    // invoke a guessed vtable destructor slot (the previous path double-removed peds).
    g_populationRemovePed(ped);
    WriteLog("Removed actor through CPopulation::RemovePed ptr=%p model=%d.", ped, expectedModelId);
}

static void ProcessActorCommandsOnGameThread() {
    std::vector<ActorCmd> cmds;
    {
        std::lock_guard<std::mutex> lock(g_actorCmdMutex);
        if (g_actorCmdQueue.empty()) return;
        cmds.swap(g_actorCmdQueue);
    }

    std::unordered_set<void*> livePedPool;
    const bool pedPoolValid = CollectLivePedPool(livePedPool);
    std::unordered_set<void*> liveObjPool;
    const bool objPoolValid = CollectLiveObjectPool(liveObjPool);
    const int64_t now = NowMs();

    for (const ActorCmd& cmd : cmds) {
        std::string status;
        switch (cmd.type) {
            case ActorCmdType::Preview: {
                // A newer preview command supersedes any pending stream request.
                g_pendingPreview = false;
                DespawnActorHeldProp(g_previewActor, &liveObjPool, objPoolValid);
                if (g_previewActor.ped) {
                    DespawnPedOnGameThread(g_previewActor.ped, g_previewActor.modelId, &livePedPool, pedPoolValid);
                }
                g_previewActor = {};
                bool waitingForModel = false;
                void* ped = SpawnPedOnGameThread(cmd.data, status, &waitingForModel);
                if (ped) {
                    g_previewActor.ped = ped;
                    g_previewActor.modelId = cmd.data.modelId;
                    g_previewActor.lastPos = cmd.data.pos;
                    g_previewActor.data = cmd.data;
                    livePedPool.insert(ped);
                    SetActorStatus("Preview: " + cmd.data.name + " (ID " + std::to_string(cmd.data.modelId) + ")");
                } else if (waitingForModel) {
                    g_pendingPreviewData = cmd.data;
                    g_pendingPreview = true;
                    g_pendingPreviewRetryMs = now + 400;
                    SetActorStatus(status);
                } else if (!status.empty()) {
                    SetActorStatus(status);
                }
                break;
            }
            case ActorCmdType::PreviewPick: {
                g_pendingPreview = false;
                auto itOld = g_spawnedActors.find(cmd.actorId);
                if (itOld != g_spawnedActors.end()) {
                    DespawnActorHeldProp(itOld->second, &liveObjPool, objPoolValid);
                    DespawnPedOnGameThread(itOld->second.ped, itOld->second.modelId, &livePedPool, pedPoolValid);
                    g_spawnedActors.erase(itOld);
                }
                SpawnedActorEnt ent;
                if (g_previewActor.ped && g_previewActor.modelId == cmd.data.modelId) {
                    ent = std::move(g_previewActor);
                    g_previewActor = {};
                    ent.data = cmd.data;
                    ent.respawnFailCount = 0;
                    ent.respawnRetryMs = 0;
                    ApplyPedTransformOnGameThread(ent.ped, cmd.data.pos, cmd.data.rot);
                    g_spawnedActors[cmd.actorId] = std::move(ent);
                    SetActorStatus("Aktor dipilih: " + cmd.data.name + " (ID " + std::to_string(cmd.data.modelId) + ")");
                } else {
                    if (g_previewActor.ped) {
                        DespawnPedOnGameThread(g_previewActor.ped, g_previewActor.modelId, &livePedPool, pedPoolValid);
                    }
                    g_previewActor = {};
                    bool waitingForModel = false;
                    void* ped = SpawnPedOnGameThread(cmd.data, status, &waitingForModel);
                    ent.modelId = cmd.data.modelId;
                    ent.lastPos = cmd.data.pos;
                    ent.data = cmd.data;
                    if (ped) {
                        ent.ped = ped;
                        livePedPool.insert(ped);
                        g_spawnedActors[cmd.actorId] = std::move(ent);
                    } else if (waitingForModel) {
                        // The preview may still be streaming when PILIH is pressed.
                        // Keep the selected actor as a pending entry instead of dropping it.
                        ent.waitingForModel = true;
                        ent.respawnRetryMs = now + 400;
                        g_spawnedActors[cmd.actorId] = std::move(ent);
                        WriteLog("Actor selection queued for streaming: model=%d actor=%llu.",
                                 cmd.data.modelId, static_cast<unsigned long long>(cmd.actorId));
                    }
                    if (!status.empty()) SetActorStatus(status);
                }
                break;
            }
            case ActorCmdType::PreviewCancel: {
                g_pendingPreview = false;
                DespawnActorHeldProp(g_previewActor, &liveObjPool, objPoolValid);
                if (g_previewActor.ped) {
                    DespawnPedOnGameThread(g_previewActor.ped, g_previewActor.modelId, &livePedPool, pedPoolValid);
                }
                g_previewActor = {};
                SetActorStatus("Preview aktor dibatalkan.");
                break;
            }
            case ActorCmdType::Spawn: {
                auto itOld = g_spawnedActors.find(cmd.actorId);
                if (itOld != g_spawnedActors.end()) {
                    DespawnActorHeldProp(itOld->second, &liveObjPool, objPoolValid);
                    DespawnPedOnGameThread(itOld->second.ped, itOld->second.modelId, &livePedPool, pedPoolValid);
                    g_spawnedActors.erase(itOld);
                }
                bool waitingForModel = false;
                void* ped = SpawnPedOnGameThread(cmd.data, status, &waitingForModel);
                SpawnedActorEnt ent;
                ent.modelId = cmd.data.modelId;
                ent.lastPos = cmd.data.pos;
                ent.data = cmd.data;
                if (ped) {
                    ent.ped = ped;
                    livePedPool.insert(ped);
                    if (!ent.data.animBlock.empty() && !ent.data.animName.empty()) {
                        ApplyActorAnimOnGameThread(ent, now);
                    }
                    if (ent.data.heldModelId > 0) {
                        UpdateActorHeldPropOnGameThread(ent, &liveObjPool, objPoolValid);
                    }
                    g_spawnedActors[cmd.actorId] = std::move(ent);
                } else if (waitingForModel) {
                    ent.waitingForModel = true;
                    ent.respawnRetryMs = now + 400;
                    g_spawnedActors[cmd.actorId] = std::move(ent);
                    WriteLog("Actor spawn queued for streaming: model=%d actor=%llu.",
                             cmd.data.modelId, static_cast<unsigned long long>(cmd.actorId));
                }
                if (!status.empty()) SetActorStatus(status);
                break;
            }
            case ActorCmdType::Transform: {
                auto it = g_spawnedActors.find(cmd.actorId);
                if (it != g_spawnedActors.end()) {
                    it->second.data.pos = cmd.data.pos;
                    it->second.data.rot = cmd.data.rot;
                    it->second.lastPos = cmd.data.pos;
                    if (IsTrackedPedLive(it->second.ped, it->second.modelId, &livePedPool, pedPoolValid)) {
                        ApplyPedTransformOnGameThread(it->second.ped, cmd.data.pos, cmd.data.rot);
                        UpdateActorHeldPropOnGameThread(it->second, &liveObjPool, objPoolValid);
                    }
                }
                break;
            }
            case ActorCmdType::ApplyAnim: {
                auto it = g_spawnedActors.find(cmd.actorId);
                if (it != g_spawnedActors.end()) {
                    it->second.data.animBlock = cmd.data.animBlock;
                    it->second.data.animName = cmd.data.animName;
                    it->second.data.animLabel = cmd.data.animLabel;
                    it->second.data.animLoop = cmd.data.animLoop;
                    it->second.appliedAnimBlock.clear();
                    it->second.appliedAnimName.clear();
                    if (IsTrackedPedLive(it->second.ped, it->second.modelId, &livePedPool, pedPoolValid)) {
                        const bool ok = ApplyActorAnimOnGameThread(it->second, now);
                        SetActorStatus(ok ? ("Anim aktif: " + cmd.data.animLabel)
                                          : ("Memuat anim: " + cmd.data.animLabel + "..."));
                    }
                }
                break;
            }
            case ActorCmdType::ClearAnim: {
                auto it = g_spawnedActors.find(cmd.actorId);
                if (it != g_spawnedActors.end()) {
                    SpawnedActorEnt& actor = it->second;
                    actor.data.animBlock.clear();
                    actor.data.animName.clear();
                    actor.data.animLabel.clear();
                    actor.appliedAnimBlock.clear();
                    actor.appliedAnimName.clear();

                    bool fadeRequested = false;
                    if (IsTrackedPedLive(actor.ped, actor.modelId, &livePedPool, pedPoolValid) &&
                        actor.appliedAnimHierarchy &&
                        g_getClumpAnimAssociation && g_setAnimBlendTo) {
                        const uintptr_t pedBase = reinterpret_cast<uintptr_t>(actor.ped);
                        void* clump = *reinterpret_cast<void**>(pedBase + 0x20);
                        const bool validClump = clump && reinterpret_cast<uintptr_t>(clump) >= 0x10000;
                        const bool animDataReady = validClump &&
                            (!g_animClumpIsInitialized || g_animClumpIsInitialized(clump));
                        if (animDataReady) {
                            void* association = g_getClumpAnimAssociation(
                                clump, false, actor.appliedAnimHierarchy);
                            if (association && reinterpret_cast<uintptr_t>(association) >= 0x10000) {
                                // Fade out only the animation installed by this plugin.
                                g_setAnimBlendTo(association, 0.0f, 8.0f);
                                fadeRequested = true;
                                WriteLog("ActorAnim clear fade requested actor=%llu hierarchy=%p association=%p.",
                                         static_cast<unsigned long long>(cmd.actorId),
                                         actor.appliedAnimHierarchy, association);
                            }
                        }
                    }
                    actor.appliedAnimHierarchy = nullptr;
                    if (!fadeRequested) {
                        WriteLog("ActorAnim clear: no live plugin association actor=%llu.",
                                 static_cast<unsigned long long>(cmd.actorId));
                    }
                    SetActorStatus("Anim dihentikan.");
                }
                break;
            }
            case ActorCmdType::SetProp: {
                auto it = g_spawnedActors.find(cmd.actorId);
                if (it != g_spawnedActors.end()) {
                    it->second.data.heldModelId = cmd.data.heldModelId;
                    it->second.data.heldName = cmd.data.heldName;
                    it->second.data.heldHand = cmd.data.heldHand;
                    it->second.data.heldOffset = cmd.data.heldOffset;
                    it->second.data.heldRot = cmd.data.heldRot;
                    if (IsTrackedPedLive(it->second.ped, it->second.modelId, &livePedPool, pedPoolValid)) {
                        UpdateActorHeldPropOnGameThread(it->second, &liveObjPool, objPoolValid);
                        SetActorStatus("Pegang: " + cmd.data.heldName);
                    }
                }
                break;
            }
            case ActorCmdType::ClearProp: {
                auto it = g_spawnedActors.find(cmd.actorId);
                if (it != g_spawnedActors.end()) {
                    it->second.data.heldModelId = 0;
                    it->second.data.heldName.clear();
                    DespawnActorHeldProp(it->second, &liveObjPool, objPoolValid);
                    SetActorStatus("Objek pegangan dilepas.");
                }
                break;
            }
            case ActorCmdType::Despawn: {
                auto it = g_spawnedActors.find(cmd.actorId);
                if (it != g_spawnedActors.end()) {
                    DespawnActorHeldProp(it->second, &liveObjPool, objPoolValid);
                    DespawnPedOnGameThread(it->second.ped, it->second.modelId, &livePedPool, pedPoolValid);
                    g_spawnedActors.erase(it);
                    SetActorStatus("Aktor dihapus.");
                }
                break;
            }
            default:
                break;
        }
    }
}

static void MaintainActiveActorsOnGameThread(const Vec3& playerPos, int64_t nowMs) {
    if (g_spawnedActors.empty() && !g_previewActor.ped && !g_pendingPreview) return;
    if (nowMs - g_lastActorMaintainMs < 250) return;
    g_lastActorMaintainMs = nowMs;

    std::unordered_set<void*> livePedPool;
    const bool pedPoolValid = CollectLivePedPool(livePedPool);
    std::unordered_set<void*> liveObjPool;
    const bool objPoolValid = CollectLiveObjectPool(liveObjPool);

    // Retry a preview after streaming finishes. Never call CPopulation::AddPed
    // until the model owns an RW object, otherwise CPed::SetModelIndex may pass a
    // null RpClump into the animation initialization routines.
    if (g_pendingPreview && nowMs >= g_pendingPreviewRetryMs) {
        std::string status;
        bool waitingForModel = false;
        void* ped = SpawnPedOnGameThread(g_pendingPreviewData, status, &waitingForModel);
        if (ped) {
            g_previewActor.ped = ped;
            g_previewActor.modelId = g_pendingPreviewData.modelId;
            g_previewActor.lastPos = g_pendingPreviewData.pos;
            g_previewActor.data = g_pendingPreviewData;
            g_pendingPreview = false;
            livePedPool.insert(ped);
            SetActorStatus("Preview: " + g_pendingPreviewData.name +
                           " (ID " + std::to_string(g_pendingPreviewData.modelId) + ")");
            WriteLog("Actor preview ready after streaming: model=%d ped=%p.",
                     g_pendingPreviewData.modelId, ped);
        } else if (waitingForModel) {
            g_pendingPreviewRetryMs = nowMs + 400;
            if (!status.empty()) SetActorStatus(status);
        } else {
            g_pendingPreview = false;
            if (!status.empty()) SetActorStatus(status);
        }
    }

    // Keep live preview actor pinned in front of the player without wandering.
    if (g_previewActor.ped && IsTrackedPedLive(g_previewActor.ped, g_previewActor.modelId, &livePedPool, pedPoolValid)) {
        ApplyPedTransformOnGameThread(g_previewActor.ped, g_previewActor.data.pos, g_previewActor.data.rot);
    }

    for (auto& kv : g_spawnedActors) {
        SpawnedActorEnt& ent = kv.second;
        const float dx = ent.data.pos.x - playerPos.x;
        const float dy = ent.data.pos.y - playerPos.y;
        const float distSq = dx * dx + dy * dy;

        if (ent.waitingForModel) {
            if (nowMs >= ent.respawnRetryMs) {
                std::string waitStatus;
                bool stillWaitingForModel = false;
                void* ped = SpawnPedOnGameThread(ent.data, waitStatus, &stillWaitingForModel);
                if (ped) {
                    ent.ped = ped;
                    ent.waitingForModel = false;
                    ent.respawnFailCount = 0;
                    ent.respawnRetryMs = 0;
                    ent.appliedAnimBlock.clear();
                    ent.appliedAnimName.clear();
                    ent.appliedAnimHierarchy = nullptr;
                    livePedPool.insert(ped);
                    if (!ent.data.animBlock.empty() && !ent.data.animName.empty()) {
                        ApplyActorAnimOnGameThread(ent, nowMs);
                    }
                    if (ent.data.heldModelId > 0) {
                        UpdateActorHeldPropOnGameThread(ent, &liveObjPool, objPoolValid);
                    }
                    SetActorStatus("Aktor siap: " + ent.data.name + " (ID " +
                                   std::to_string(ent.modelId) + ")");
                    WriteLog("Pending actor spawned after streaming: model=%d actor=%llu ped=%p.",
                             ent.modelId, static_cast<unsigned long long>(kv.first), ped);
                } else if (stillWaitingForModel) {
                    ent.respawnRetryMs = nowMs + 400;
                    if (!waitStatus.empty()) SetActorStatus(waitStatus);
                } else {
                    ent.waitingForModel = false;
                    ent.respawnFailCount = 3;
                    if (!waitStatus.empty()) SetActorStatus(waitStatus);
                    WriteLog("Pending actor spawn stopped: model=%d actor=%llu status=%s.",
                             ent.modelId, static_cast<unsigned long long>(kv.first),
                             waitStatus.c_str());
                }
            }
            continue;
        }

        if (!IsTrackedPedLive(ent.ped, ent.modelId, &livePedPool, pedPoolValid)) {
            if (distSq <= 220.0f * 220.0f && ent.respawnFailCount < 3 && nowMs >= ent.respawnRetryMs) {
                std::string dummy;
                void* ped = SpawnPedOnGameThread(ent.data, dummy);
                if (ped) {
                    ent.ped = ped;
                    ent.respawnFailCount = 0;
                    ent.respawnRetryMs = 0;
                    ent.appliedAnimBlock.clear();
                    ent.appliedAnimName.clear();
                    ent.appliedAnimHierarchy = nullptr;
                    livePedPool.insert(ped);
                    if (!ent.data.animBlock.empty() && !ent.data.animName.empty()) {
                        ApplyActorAnimOnGameThread(ent, nowMs);
                    }
                } else {
                    ent.respawnFailCount++;
                    ent.respawnRetryMs = nowMs + 2500;
                    if (!dummy.empty()) SetActorStatus(dummy);
                }
            }
            continue;
        }

        // Only re-pin transform if ped drifted from saved position (prevents fighting anim/matrix updates).
        int32_t curModel = 0;
        Vec3 curPos {};
        bool isBld = false;
        if (ReadEntityInfoSafe(ent.ped, curModel, curPos, isBld)) {
            const float mx = curPos.x - ent.data.pos.x;
            const float my = curPos.y - ent.data.pos.y;
            const float mz = curPos.z - ent.data.pos.z;
            if (mx * mx + my * my + mz * mz > 0.04f) {
                ApplyPedTransformOnGameThread(ent.ped, ent.data.pos, ent.data.rot);
            }
        }

        // Retry anim if requested block finished streaming.
        if (!ent.data.animBlock.empty() && !ent.data.animName.empty()) {
            const bool needAnim = (ent.appliedAnimBlock != ent.data.animBlock ||
                                   ent.appliedAnimName != ent.data.animName);
            if (needAnim && nowMs >= ent.animRetryMs) {
                ApplyActorAnimOnGameThread(ent, nowMs);
            }
        }

        // Keep held prop synced to hand bone.
        if (ent.data.heldModelId > 0) {
            UpdateActorHeldPropOnGameThread(ent, &liveObjPool, objPoolValid);
        }
    }
}

static void MaintainActiveMapObjectsOnGameThread(const Vec3& playerPos, int64_t nowMs) {
    if (nowMs - g_lastMapMaintainMs < 500) return;
    g_lastMapMaintainMs = nowMs;

    if (g_spawnedMapObjs.empty() && g_loadedMapIds.empty() && g_scaledColliders.empty()) return;

    std::unordered_set<void*> livePool;
    const bool poolValid = CollectLiveObjectPool(livePool);

    // 1. Prune dead/recycled entries from g_scaledColliders.
    if (poolValid) {
        for (auto it = g_scaledColliders.begin(); it != g_scaledColliders.end(); ) {
            if (!IsTrackedEntityLive(it->first, it->second.modelId, it->second.pos, &livePool, poolValid)) {
                it = g_scaledColliders.erase(it);
            } else {
                ++it;
            }
        }
    }

    // 2. Mark any spawned map object freed/recycled by GTA SA streaming as missing (ent = nullptr).
    if (poolValid) {
        for (auto& kv : g_spawnedMapObjs) {
            SpawnedMapObj& entry = kv.second;
            if (entry.ent && !IsTrackedEntityLive(entry.ent, entry.modelId, entry.pos, &livePool, poolValid)) {
                g_scaledColliders.erase(entry.ent);
                entry.ent = nullptr;
            }
        }
    }

    // 3. Auto-respawn missing objects of currently loaded maps when player is within 220m.
    if (g_loadedMapIds.empty()) return;

    std::vector<std::pair<uint64_t, PlacedObject>> candidateObjs;
    {
        std::lock_guard<std::mutex> slock(g_stateMutex);
        for (const MapProject& m : g_state.maps) {
            if (g_loadedMapIds.find(m.id) == g_loadedMapIds.end()) continue;
            for (const PlacedObject& o : m.objects) {
                candidateObjs.push_back({ m.id, o });
            }
        }
    }

    constexpr float kRespawnRadiusSq = 220.0f * 220.0f;
    constexpr size_t kMaxRespawnPerTick = 12;
    size_t respawned = 0;
    std::string status;

    for (const auto& pair : candidateObjs) {
        if (respawned >= kMaxRespawnPerTick) break;
        const uint64_t mapId = pair.first;
        const PlacedObject& o = pair.second;

        auto it = g_spawnedMapObjs.find(o.id);
        if (it != g_spawnedMapObjs.end() && it->second.ent != nullptr) continue;

        const float dx = o.pos.x - playerPos.x;
        const float dy = o.pos.y - playerPos.y;
        const float dz = o.pos.z - playerPos.z;
        if (dx * dx + dy * dy + dz * dz > kRespawnRadiusSq) continue;

        void* ent = SpawnObjectOnGameThread(o, status);
        if (ent) {
            livePool.insert(ent);
            g_spawnedMapObjs[o.id] = { ent, mapId, o.modelId, o.pos, o.rot, o.scaleVec };
            ++respawned;
        }
    }

    if (respawned > 0) {
        WriteLog("MaintainActiveMapObjects respawned %zu streamed-out object(s).", respawned);
    }
}

static void RemoveEntityByRuleOnGameThread(void* ent, uint64_t ruleId) {
    if (!ent || !g_worldRemove) return;
    if (g_removedPtrs.find(ent) != g_removedPtrs.end()) return;

    const uintptr_t base = reinterpret_cast<uintptr_t>(ent);
    if (base > 0x10000) {
        auto* entityFlags = reinterpret_cast<uint64_t*>(base + 0x28);
        *entityFlags &= ~kEntityVisibleMask;
    }
    g_worldRemove(ent);
    g_removedPtrs.insert(ent);
    g_removedCache.push_back({ ruleId, ent });
    g_state.hiddenCount = g_removedPtrs.size();
}

static void RestoreRuleOnGameThread(uint64_t ruleId) {
    if (!g_worldAdd) return;
    size_t restored = 0;
    auto it = g_removedCache.begin();
    while (it != g_removedCache.end()) {
        if (ruleId == 0 || it->ruleId == ruleId) {
            if (it->entityPtr) {
                const uintptr_t base = reinterpret_cast<uintptr_t>(it->entityPtr);
                if (base > 0x10000) {
                    auto* entityFlags = reinterpret_cast<uint64_t*>(base + 0x28);
                    *entityFlags |= kEntityVisibleMask;
                }
                g_worldAdd(it->entityPtr);
                g_removedPtrs.erase(it->entityPtr);
                ++restored;
            }
            it = g_removedCache.erase(it);
        } else {
            ++it;
        }
    }
    g_state.hiddenCount = g_removedPtrs.size();
    if (restored > 0) {
        WriteLog("Restored %zu cached entities for ruleId=%llu.",
                 restored, static_cast<unsigned long long>(ruleId));
    }
}

static void CollectNearbyWorldEntities(const Vec3& center, float radius, std::vector<void*>& outList) {
    outList.clear();
    if (g_findObjectsInRange) {
        constexpr short kMaxEntities = 512;
        void* buf[kMaxEntities] = {};
        short count = 0;
        // Include Buildings (houses, trees, walls, fences), Objects (props), and Dummies
        g_findObjectsInRange(center, radius, false, &count, kMaxEntities, buf, true, false, false, true, true);
        if (count > 0) {
            const int n = std::min<int>(count, kMaxEntities);
            outList.reserve(static_cast<size_t>(n));
            for (int i = 0; i < n; ++i) {
                if (buf[i]) outList.push_back(buf[i]);
            }
        }
        return;
    }

    // Fallback: object pool only
    if (g_objectPoolPtr && *g_objectPoolPtr && g_getPoolObj) {
        RawPool* pool = *g_objectPoolPtr;
        if (pool->objects && pool->byteMap && pool->size > 0 && pool->size < 20000) {
            for (int32_t i = 0; i < pool->size; ++i) {
                if (pool->byteMap[i] & 0x80) continue;
                const int handle = (i << 8) | (pool->byteMap[i] & 0x7F);
                void* obj = g_getPoolObj(handle);
                if (obj) outList.push_back(obj);
            }
        }
    }
}

static void ApplyAllRulesOnGameThread(bool manualTrigger) {
    if (!g_worldRemove) {
        if (manualTrigger) {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            g_state.lastStatus = "CWorld::Remove belum tersedia di game.";
        }
        return;
    }
    std::vector<RemoveRule> activeRules;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        for (const RemoveRule& r : g_state.rules) {
            if (r.enabled && r.modelId > 0) activeRules.push_back(r);
        }
    }
    if (activeRules.empty()) return;

    size_t newlyRemoved = 0;
    std::vector<void*> ents;

    for (const RemoveRule& r : activeRules) {
        CollectNearbyWorldEntities(r.pos, r.radius, ents);
        for (void* ent : ents) {
            if (!ent || g_removedPtrs.count(ent)) continue;
            int32_t modelId = 0;
            Vec3 pos {};
            bool isBld = false;
            if (!ReadEntityInfoSafe(ent, modelId, pos, isBld)) continue;
            if (modelId == r.modelId && Dist3D(pos, r.pos) <= r.radius) {
                RemoveEntityByRuleOnGameThread(ent, r.id);
                ++newlyRemoved;
            }
        }
    }

    if (newlyRemoved > 0) {
        WriteLog("ApplyAll removed %zu entity(ies) (total hidden=%zu).",
                 newlyRemoved, g_removedPtrs.size());
        if (manualTrigger) {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            g_state.lastStatus = "Berhasil hapus " + std::to_string(newlyRemoved) +
                                 " objek (total disembunyikan: " + std::to_string(g_removedPtrs.size()) + ").";
        }
    } else if (manualTrigger) {
        WriteLog("ApplyAll manual: 0 entities matched (%zu active rule(s)).", activeRules.size());
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_state.lastStatus = "Tidak ada objek cocok di sekitar posisi rule (coba perbesar radius).";
    }
}

static void UpdateScreenIdLabelsOnGameThread() {
    bool wantLabels = false;
    float maxDist = 28.0f;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        wantLabels = g_state.showModelIds;
        maxDist = g_state.labelDistance;
    }

    const bool hasProj = (g_calcScreenCoors6 != nullptr) || (g_calcScreenCoors4 != nullptr);
    if (!wantLabels || !hasProj) {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_state.hasScreenProj = hasProj;
        g_state.hasRangeScan = (g_findObjectsInRange != nullptr);
        g_state.screenLabels.clear();
        return;
    }

    const Vec3 p {
        g_playerX.load(std::memory_order_relaxed),
        g_playerY.load(std::memory_order_relaxed),
        g_playerZ.load(std::memory_order_relaxed)
    };

    std::vector<void*> ents;
    CollectNearbyWorldEntities(p, maxDist, ents);

    std::vector<ScreenIdLabel> labels;
    labels.reserve(ents.size());

    for (void* ent : ents) {
        if (!ent || g_removedPtrs.count(ent)) continue;
        int32_t modelId = 0;
        Vec3 pos {};
        bool isBld = false;
        if (!ReadEntityInfoSafe(ent, modelId, pos, isBld)) continue;

        const float d = Dist3D(pos, p);
        if (d > maxDist) continue;

        // Slightly lift label above base origin so it stays clearly attached to the object
        const Vec3 anchor { pos.x, pos.y, pos.z + 0.8f };
        Vec3 scr {};
        if (ProjectToScreen(anchor, scr) && scr.z > 0.1f) {
            labels.push_back({ modelId, scr.x, scr.y, d, isBld });
        }
    }

    std::sort(labels.begin(), labels.end(), [](const ScreenIdLabel& a, const ScreenIdLabel& b) {
        return a.distance < b.distance;
    });
    if (labels.size() > 48) labels.resize(48);

    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_state.hasScreenProj = hasProj;
    g_state.hasRangeScan = (g_findObjectsInRange != nullptr);
    g_state.screenLabels.swap(labels);
}

static bool ContainsAnyCI(const char* text, std::initializer_list<const char*> keys) {
    if (!text) return false;
    std::string lower;
    for (const char* p = text; *p; ++p) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        lower.push_back(c);
    }
    for (const char* k : keys) {
        if (lower.find(k) != std::string::npos) return true;
    }
    return false;
}

static ObjectSubCategory ClassifySampObjectName(const char* name) {
    if (!name || !name[0]) return ObjectSubCategory::MiscProp;

    std::string nl;
    for (const char* p = name; *p; ++p) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        nl.push_back(c);
    }

    auto has = [&nl](std::initializer_list<const char*> keys) -> bool {
        for (const char* k : keys) {
            if (nl.find(k) != std::string::npos) return true;
        }
        return false;
    };
    auto starts = [&nl](std::initializer_list<const char*> keys) -> bool {
        for (const char* k : keys) {
            if (nl.rfind(k, 0) == 0) return true;
        }
        return false;
    };

    // 1. Grafiti / Spray Tag
    if (starts({"spraytag", "tag_", "graffiti"}))
        return ObjectSubCategory::SprayTag;

    // 2. Marker / Panah / Checkpoint
    if (has({"mapmarker", "enexmarker", "arrowtype", "cpsize", "kmb_goflag",
             "finishline", "checkpoint", "racefinish", "property_"}))
        return ObjectSubCategory::MarkerArrow;

    // 3. Efek / Partikel (FX)
    if (nl == "fire" || nl == "explosion_door" || nl == "prt_glass" ||
        nl == "tree_hit_fir" || nl == "tree_hit_palm" || nl == "wallbust" ||
        nl == "spraycanp" || nl == "bloodpool1" || nl == "oilfloorstain1" ||
        nl == "cutscenelighterfl" || nl == "biggreengloop1" || nl == "fakesnow1" ||
        nl == "extinguisher" || nl == "vent" || nl == "vent2" ||
        starts({"explosion_", "prt_", "forcefield"}) ||
        (starts({"fire_"}) && !has({"fire_hat"})) ||
        has({"blood_heli", "boat_prop", "camflash", "carwashspray", "cementp",
             "cloudfast", "coke_puff", "coke_trail", "exhale", "gunflash",
             "gunsmoke", "heli_dust", "insects", "jetpackp", "jetthrust",
             "molotov_flame", "nitrop", "overheat_car", "petrolcan", "puke",
             "shootlight", "tank_fire", "teargas", "ws_factorysmoke", "smoke", "flame"}))
        return ObjectSubCategory::EffectFx;

    // 4. Air / Air Terjun
    if (starts({"water_", "waterplane", "waterfall", "wateruv"}) ||
        nl == "waterfall_end" || nl == "fountain1" || nl == "poolwater1")
        return ObjectSubCategory::Water;

    // 5. Topi / Helm / Rambut
    if (has({"hat", "helmet", "beanie", "beret", "cap", "hair", "bandana", "wig", "headscarf"}) &&
        !has({"chat", "hatch", "phase", "capital", "escape", "landscape", "capture"}))
        return ObjectSubCategory::HatHelmet;

    // 6. Kacamata / Masker / Aksesoris tubuh
    if (has({"glassestype", "policeglasses", "glasses", "mask", "balaclava", "eyepatch",
             "monocle", "moustache", "scarf", "watchtype", "headphone", "backpack",
             "hikerbackpack", "vest", "boxingglove", "wboot", "cjelvishead", "tie",
             "neck", "earring", "belt", "glove"}) &&
        !has({"wineglass", "cocktailglass", "glasssphere", "glasspane", "tube50mglass"}))
        return ObjectSubCategory::Wearable;

    // 7. Polisi / Darurat / SWAT
    if (nl == "landmine1" ||
        has({"police", "swat", "fbi", "handcuff", "badge", "holster", "taser", "shield",
             "ambulance", "firetruck", "towtruck", "cordonstand", "siren", "stinger",
             "roadblock", "trafficcone", "cone", "detective", "marshal", "security", "jail"})) {
        if (has({"light", "strobe", "bar"})) return ObjectSubCategory::Light;
        if (has({"door", "gate"})) return ObjectSubCategory::Door;
        if (has({"tape", "cordon", "barrier", "fence"})) return ObjectSubCategory::Fence;
        return ObjectSubCategory::WeaponPolice;
    }

    // 8. Lampu / Neon / Saklar
    if (has({"neontube", "neon", "discolight", "lightbeam", "bollardlight", "pinspotlight",
             "lightbar", "pointlight", "spotlight", "chandelier", "mirrorball", "hanginglight",
             "paperchaselight", "flashlight", "lamp", "bulb", "lantern", "torch", "strobe",
             "lightswitch", "electricaloutlet", "candle", "light"}) &&
        !has({"flight", "delight", "twilight", "lighter", "skylight"}))
        return ObjectSubCategory::Light;

    // 9. Rambu / Papan / Logo
    if (starts({"taxi0"}) || nl == "whiteboard1" ||
        has({"sign", "logo", "forsale", "billboard", "banner", "poster", "plaque",
             "mplate", "licenseplate", "flag"}))
        return ObjectSubCategory::SignBillboard;

    // 10. Lift / Elevator
    if (has({"elevator", "liftplatform", "lifttype"}) && !has({"door"}))
        return ObjectSubCategory::Elevator;

    // 11. Pintu / Gerbang
    if (has({"door", "gate", "grgdoor", "hatch", "vaultdoor", "hangardoor"}))
        return ObjectSubCategory::Door;

    // 12. Jendela / Kaca
    if (has({"window", "glasssphere", "tube50mglass", "glasspane", "skylight"}))
        return ObjectSubCategory::Window;

    // 13. Pagar / Pembatas
    if (has({"fence", "fensin", "fencing", "barrier", "cage", "areaboundary",
             "railing", "cordon", "guardrail", "walltape"}))
        return ObjectSubCategory::Fence;

    // 14. Loop / Halfpipe / Bowl
    if (has({"loop", "halfpipe", "quarterpipe", "bowl", "funnel", "firehoop", "foamhoop", "helipad"}))
        return ObjectSubCategory::StuntLoop;

    // 15. Tangga
    if (has({"stair", "step", "ladder", "escalator"}))
        return ObjectSubCategory::Stairs;

    // 16. Tube / Terowongan
    if (nl == "rtexturesphere" ||
        has({"tube", "tunnel", "rb25m", "rb50m", "rt25m", "rt50m", "spiraltube", "wstube"}))
        return ObjectSubCategory::StuntTube;

    // 17. Ramp / Tanjakan
    if (has({"ramp", "jump", "kicker", "funbox", "wsdown", "speed_bump"}))
        return ObjectSubCategory::Ramp;

    // 18. Jalan / Jembatan
    if (has({"mroad", "mbridge", "15x125road", "15x62_5road", "15x15road", "ropebridge",
             "footbridge", "bridge", "road", "highway", "track", "wsstraight", "wsbend",
             "wsstart", "wsrocky", "wsroad"}))
        return ObjectSubCategory::RoadBridge;

    // 19. Lantai / Platform
    if (has({"floor", "platform", "landbit", "groundbit", "base125", "base250", "islandbase",
             "cslab", "carpark", "stage", "deck", "slab", "tile", "plane", "edge62_",
             "carpet", "rug", "mat"}))
        return ObjectSubCategory::Floor;

    // 20. Tembok / Dinding
    if ((starts({"wall", "concrete", "cube", "brick", "pillar", "column", "metalpanel"}) || has({"walls", "wall"})) &&
        !has({"wallpaper", "wallet"}))
        return ObjectSubCategory::Wall;

    // 21. Kursi / Sofa
    if (has({"chair", "sofa", "couch", "bench", "stool", "armchair", "seat", "booth",
             "ottoman", "beanbag", "throne", "lounger"}))
        return ObjectSubCategory::ChairSofa;

    // 22. Meja
    if (has({"table", "desk", "counter", "workbench", "nightstand", "dresser", "vanity", "stand"}) &&
        !has({"cordonstand"}))
        return ObjectSubCategory::TableDesk;

    // 23. Tempat Tidur / Kasur
    if (has({"bed", "mattress", "bunk", "crib", "cot", "pillow", "blanket", "sheet"}))
        return ObjectSubCategory::Bed;

    // 24. Lemari / Rak
    if (has({"cabinet", "shelf", "shelves", "wardrobe", "closet", "locker", "bookcase",
             "bookshelf", "cupboard", "drawer", "rack", "chest"}))
        return ObjectSubCategory::CabinetShelf;

    // 25. Dapur / Kamar Mandi
    if (nl == "cauldron1" || nl == "marcosspatula1" || nl == "barbeque1" || nl == "soapbar1" ||
        nl == "cutscenecooker1" || nl == "mkislandcooker1" || nl == "mkextractionhood1" ||
        nl == "cbarsection1" || starts({"mkworktop", "cworktop"}) ||
        has({"fridge", "freezer", "stove", "oven", "microwave", "toaster", "kettle",
             "blender", "sink", "toilet", "bath", "shower", "tub", "faucet", "mirror",
             "laundry", "washer", "dryer", "iron", "pan", "pot", "plate", "fork",
             "spoon", "mug", "cup", "kitchen", "bathroom", "cooker", "worktop"}))
        return ObjectSubCategory::KitchenBath;

    // 26. Elektronik / TV / PC / Audio
    if (nl == "gunvendingmachine1" || nl == "cutsceneremote1" ||
        has({"tv", "television", "monitor", "computer", "laptop", "keyboard", "mouse",
             "speaker", "stereo", "radio", "amp", "mic", "microphone", "camera", "phone",
             "mobile", "pager", "telephone", "projector", "console", "router", "server",
             "printer", "clock", "fan", "heater", "aircon", "acunit", "atm", "arcade",
             "jukebox", "turntable", "vinyl", "vending", "remote"}))
        return ObjectSubCategory::Electronic;

    // 27. Makanan / Minuman
    if (nl == "marcossteak1" || nl == "marcossteak2" || nl == "legham1" ||
        nl == "ciggy1" || starts({"cigarettepack"}) ||
        has({"pizza", "burger", "cluckin", "food", "donut", "bread", "cake", "apple",
             "orange", "banana", "coffee", "beer", "wine", "bottle", "can", "soda",
             "cola", "drink", "glass", "milk", "meat", "fish", "cheese", "egg", "cookie",
             "candy", "icecream", "hotdog", "taco", "burrito", "fries", "tray", "cupcake", "steak"}))
        return ObjectSubCategory::FoodDrink;

    // 28. Kotak / Tong / Kontainer
    if (has({"crate", "barrel", "drum", "box", "cardboard", "pallet", "container",
             "cuntainer", "safe", "suitcase", "briefcase", "bag", "luggage", "sack",
             "trash", "bin", "dumpster", "trolley", "cart"}))
        return ObjectSubCategory::CrateBarrel;

    // 29. Part / Aksesoris Kendaraan
    if (has({"wheel", "tyre", "tire", "spoiler", "bumper", "exhaust", "engine", "car",
             "bike", "boat", "heli", "plane", "snowplow", "crane", "rim", "steering",
             "gearbox", "fuel", "gascan"}))
        return ObjectSubCategory::VehiclePart;

    // 30. Pohon / Tanaman
    if (has({"tree", "palm", "bush", "plant", "grass", "flower", "hedge", "fern",
             "cactus", "leaf", "leaves", "vine", "moss", "bamboo", "shrub", "xmastree",
             "wreath", "ivy", "weed"}))
        return ObjectSubCategory::TreePlant;

    // 31. Batu / Alam / Hewan
    if (has({"rock", "stone", "boulder", "hill", "volcano", "cliff", "log", "firewood",
             "wood", "sand", "dirt", "cow", "deer", "bull", "pig", "dog", "cat", "horse",
             "parrot", "pumpkin", "bone", "skull", "skeleton", "fossil"}))
        return ObjectSubCategory::RockNature;

    // 32. Alat / Perlengkapan
    if (nl == "bucket01" || nl == "toolboard1" || nl == "oxygencylinder1" || nl == "case1" ||
        has({"wrench", "crowbar", "hammer", "screwdriver", "rake", "broom", "spade",
             "shovel", "axe", "saw", "drill", "plier", "fishingrod", "cane", "sword",
             "knife", "bat", "sledge", "pickaxe", "scissors", "rope", "chain", "key",
             "lock", "laserpointer", "weapon", "ammo", "bullet", "bomb", "grenade", "dildo"}))
        return ObjectSubCategory::ToolHandheld;

    // 33. Dekorasi / Lukisan
    if (starts({"xmasorb", "goldrecord", "gtasamap", "goldbar"}) || nl == "coffin01" ||
        has({"painting", "picture", "frame", "photo", "statue", "sculpture", "vase",
             "trophy", "globe", "aquarium", "curtain", "blind", "tapestry", "ornament",
             "decor", "doll", "teddy", "balloon"}))
        return ObjectSubCategory::DecorArt;

    // 34. Mainan / Olahraga / Musik
    if (starts({"pompom"}) || nl == "flyingv01" ||
        has({"ball", "pool", "dart", "chess", "card", "chip", "dice", "poker", "casino",
             "slot", "piano", "guitar", "violin", "gym", "weight", "dumbbell", "barbell",
             "treadmill", "benchpress", "ring", "hoop", "goal", "net", "surf", "skate",
             "ski", "snowboard", "tent", "campfire", "toy"}))
        return ObjectSubCategory::ToySport;

    // 35. Bangunan / Rumah
    if (has({"house", "building", "shop", "mall", "barn", "cabin", "tower", "hangar",
             "garage", "station", "warehouse", "factory", "church", "prison", "appartment",
             "apartment", "hotel", "motel", "club", "ferris", "ufo", "dillimoregas",
             "zombotech", "wellsfargo", "sfharryplums", "samsite", "paradrop", "snowarc",
             "structure", "shack", "hut", "gazebo", "roof", "shed"}))
        return ObjectSubCategory::Building;

    // 36. Interior / Ruangan
    if (has({"inside", "interior", "int", "room", "lobby", "office", "cell", "corridor", "hallway"}))
        return ObjectSubCategory::Interior;

    return ObjectSubCategory::MiscProp;
}

static ObjectSubCategory ClassifyGtaObjectId(int32_t id) {
    // 1. Pohon / Tanaman (trees, palms, bushes, plants, vines)
    if ((id >= 615 && id <= 762) || (id >= 763 && id <= 895) ||
        (id >= 2001 && id <= 2011) || id == 2244 || id == 2245 || id == 2247 ||
        id == 2251 || (id >= 3277 && id <= 3279) || (id >= 3474 && id <= 3515))
        return ObjectSubCategory::TreePlant;

    // 2. Batu / Alam (desert rocks, boulders, cliffs, logs, hay)
    if ((id >= 896 && id <= 906) || (id >= 1303 && id <= 1305) ||
        (id >= 3295 && id <= 3399) || (id >= 3425 && id <= 3457) ||
        (id >= 3525 && id <= 3534) || (id >= 16000 && id <= 16799))
        return ObjectSubCategory::RockNature;

    // 3. Lampu / Neon (streetlights, lamps, traffic lights, floodlights)
    if (id == 1211 || id == 1223 || id == 1226 || id == 1231 || id == 1232 ||
        (id >= 1283 && id <= 1298) || id == 1315 || (id >= 1350 && id <= 1352) ||
        (id >= 1793 && id <= 1805) || (id >= 2070 && id <= 2079) ||
        (id >= 2105 && id <= 2112) || (id >= 3460 && id <= 3473) ||
        (id >= 3516 && id <= 3524) || (id >= 3853 && id <= 3855))
        return ObjectSubCategory::Light;

    // 4. Jendela / Kaca (breakable windows & glass panes)
    if (id == 1649 || (id >= 3850 && id <= 3852) || (id >= 3856 && id <= 3879))
        return ObjectSubCategory::Window;

    // 5. Pintu / Gerbang (gates, garage doors, prison doors, interior doors)
    if ((id >= 966 && id <= 969) || id == 971 || id == 975 || id == 976 ||
        id == 980 || id == 988 || id == 989 ||
        (id >= 1491 && id <= 1569) || (id >= 2927 && id <= 2962) ||
        (id >= 3029 && id <= 3037) || (id >= 3089 && id <= 3099))
        return ObjectSubCategory::Door;

    // 6. Pagar / Pembatas (fences, railings, roadblocks, barbed wire, cones)
    if (id == 970 || (id >= 972 && id <= 974) || id == 978 || id == 979 ||
        (id >= 981 && id <= 987) || (id >= 990 && id <= 998) ||
        (id >= 1400 && id <= 1489) || id == 3276 ||
        (id >= 3280 && id <= 3294) || (id >= 3400 && id <= 3424) || id == 3749)
        return ObjectSubCategory::Fence;

    // 7. Tembok / Dinding (concrete walls, brick walls, panels, compound walls)
    if ((id >= 2910 && id <= 2926) || (id >= 2995 && id <= 3028) ||
        (id >= 3045 && id <= 3088) || id == 3274 || id == 3275 ||
        (id >= 8600 && id <= 8661) || (id >= 9800 && id <= 9899))
        return ObjectSubCategory::Wall;

    // 8. Ramp / Tanjakan (stunt ramps, jump pieces, wedge)
    if ((id >= 1632 && id <= 1634) || id == 1655 || (id >= 3038 && id <= 3044) ||
        id == 13592 || id == 13593 || id == 13641)
        return ObjectSubCategory::Ramp;

    // 9. Tube / Terowongan (stunt tubes, tunnels, pipes)
    if ((id >= 3241 && id <= 3273) || (id >= 18449 && id <= 18631))
        return ObjectSubCategory::StuntTube;

    // 10. Rambu / Papan / Logo (signs, billboards, road signs)
    if ((id >= 1327 && id <= 1349) || (id >= 1353 && id <= 1374) ||
        (id >= 2652 && id <= 2690) || (id >= 3260 && id <= 3265))
        return ObjectSubCategory::SignBillboard;

    // 11. Kotak / Tong / Kontainer (crates, barrels, oil drums, boxes, safes, dumpsters)
    if ((id >= 907 && id <= 965) || (id >= 1215 && id <= 1225) ||
        (id >= 1227 && id <= 1230) || (id >= 1233 && id <= 1282) ||
        (id >= 1299 && id <= 1302) || (id >= 1375 && id <= 1399) ||
        (id >= 2332 && id <= 2335) || (id >= 2963 && id <= 2994) ||
        (id >= 3566 && id <= 3579))
        return ObjectSubCategory::CrateBarrel;

    // 12. Properti Jalan / Kota (bins, benches, hydrants, postboxes, phonebooths, vending)
    if ((id >= 999 && id <= 1214) || (id >= 1306 && id <= 1326) ||
        (id >= 1255 && id <= 1265))
        return ObjectSubCategory::StreetProp;

    // 13. Kursi / Sofa
    if ((id >= 1663 && id <= 1677) || (id >= 1700 && id <= 1731) ||
        (id >= 1752 && id <= 1771) || (id >= 1806 && id <= 1814) ||
        (id >= 2079 && id <= 2104) || (id >= 2120 && id <= 2145) ||
        (id >= 2290 && id <= 2295) || (id >= 2309 && id <= 2310) ||
        (id >= 2350 && id <= 2356) || (id >= 2776 && id <= 2788))
        return ObjectSubCategory::ChairSofa;

    // 14. Meja
    if ((id >= 1594 && id <= 1600) || (id >= 1815 && id <= 1829) ||
        (id >= 1998 && id <= 2000) || (id >= 2080 && id <= 2088) ||
        (id >= 2115 && id <= 2119) || (id >= 2161 && id <= 2170) ||
        (id >= 2180 && id <= 2195) || (id >= 2311 && id <= 2320) ||
        (id >= 2635 && id <= 2645))
        return ObjectSubCategory::TableDesk;

    // 15. Tempat Tidur / Kasur
    if ((id >= 1700 && id <= 1705) || (id >= 1725 && id <= 1729) ||
        (id >= 1745 && id <= 1748) || (id >= 1793 && id <= 1803) ||
        (id >= 2090 && id <= 2094) || (id >= 2296 && id <= 2302) ||
        (id >= 2562 && id <= 2576))
        return ObjectSubCategory::Bed;

    // 16. Lemari / Rak
    if ((id >= 1740 && id <= 1744) || (id >= 2012 && id <= 2069) ||
        (id >= 2131 && id <= 2160) || (id >= 2171 && id <= 2179) ||
        (id >= 2321 && id <= 2331) || (id >= 2464 && id <= 2499))
        return ObjectSubCategory::CabinetShelf;

    // 17. Dapur / Kamar Mandi
    if ((id >= 2127 && id <= 2130) || (id >= 2146 && id <= 2150) ||
        (id >= 2514 && id <= 2534) || (id >= 2577 && id <= 2600))
        return ObjectSubCategory::KitchenBath;

    // 18. Elektronik / TV / PC / Vending / Arcade
    if ((id >= 1518 && id <= 1525) || (id >= 1750 && id <= 1751) ||
        (id >= 1781 && id <= 1792) || (id >= 1950 && id <= 1997) ||
        (id >= 2196 && id <= 2235) || (id >= 2410 && id <= 2435) ||
        (id >= 2770 && id <= 2775))
        return ObjectSubCategory::Electronic;

    // 19. Makanan / Minuman
    if ((id >= 1484 && id <= 1488) || (id >= 1543 && id <= 1546) ||
        (id >= 1664 && id <= 1672) || (id >= 1950 && id <= 1959) ||
        (id >= 2212 && id <= 2223) || (id >= 2647 && id <= 2663) ||
        (id >= 2768 && id <= 2769) || (id >= 2800 && id <= 2860))
        return ObjectSubCategory::FoodDrink;

    // 20. Dekorasi / Lukisan
    if ((id >= 2254 && id <= 2289) || (id >= 2340 && id <= 2349) ||
        (id >= 2601 && id <= 2634))
        return ObjectSubCategory::DecorArt;

    // 21. Lantai / Platform
    if (id == 3095 || id == 3458 || (id >= 3100 && id <= 3240))
        return ObjectSubCategory::Floor;

    // 22. Jalan / Jembatan (roads, highways, bridges)
    if ((id >= 4550 && id <= 4999) || (id >= 6900 && id <= 7199) ||
        (id >= 8400 && id <= 8599))
        return ObjectSubCategory::RoadBridge;

    // 23. Interior / Ruangan (GTA SA interior shell IDs)
    if (id >= 14380 && id <= 15099)
        return ObjectSubCategory::Interior;

    // 24. Bangunan / Rumah (city buildings, houses, shops, warehouses)
    if ((id >= 3580 && id <= 4549) || (id >= 5000 && id <= 6899) ||
        (id >= 7200 && id <= 8399) || (id >= 8662 && id <= 14379) ||
        (id >= 15100 && id <= 15999) || (id >= 16800 && id <= 18448))
        return ObjectSubCategory::Building;

    // 25. Furnitur / Properti lain
    if (id >= 1570 && id <= 2909)
        return ObjectSubCategory::MiscProp;

    return ObjectSubCategory::Building;
}

static void RefreshRegisteredCatalogsOnGameThread() {
    if (!g_modelInfoPtrs) return;
    std::lock_guard<std::mutex> lock(g_stateMutex);
    if (g_state.catalogsScanned) return;

    std::vector<int32_t> gtaIds;
    gtaIds.reserve(4096);
    for (size_t i = 0; i < static_cast<size_t>(ObjectSubCategory::Count); ++i) {
        g_state.gtaCatCounts[i] = 0;
        g_state.sampCatCounts[i] = 0;
    }

    // Scan real registered GTA SA object/vegetation/prop/building slots (skip peds 0..311 and vehicles 400..611)
    for (int32_t id = 615; id < 20000; ++id) {
        if (g_modelInfoPtrs[id] != nullptr) {
            gtaIds.push_back(id);
            g_state.gtaCatCounts[static_cast<size_t>(ObjectSubCategory::All)]++;
            g_state.gtaCatCounts[static_cast<size_t>(ClassifyGtaObjectId(id))]++;
        }
    }

    const auto& sampCat = GetSampCatalog();
    std::vector<size_t> sampReg;
    sampReg.reserve(sampCat.size());
    for (size_t i = 0; i < sampCat.size(); ++i) {
        const int32_t mid = static_cast<int32_t>(sampCat[i].modelId);
        if (mid > 0 && mid < 26000 && g_modelInfoPtrs[mid] != nullptr) {
            sampReg.push_back(i);
        }
    }
    // Count SA-MP categories over registered IDs if any, otherwise full catalog for browsing
    if (!sampReg.empty()) {
        for (size_t idx : sampReg) {
            g_state.sampCatCounts[static_cast<size_t>(ObjectSubCategory::All)]++;
            g_state.sampCatCounts[static_cast<size_t>(ClassifySampObjectName(sampCat[idx].name.c_str()))]++;
        }
    } else {
        for (size_t i = 0; i < sampCat.size(); ++i) {
            g_state.sampCatCounts[static_cast<size_t>(ObjectSubCategory::All)]++;
            g_state.sampCatCounts[static_cast<size_t>(ClassifySampObjectName(sampCat[i].name.c_str()))]++;
        }
    }

    g_state.gtaObjectIds.swap(gtaIds);
    g_state.sampRegisteredIndices.swap(sampReg);
    g_state.catalogsScanned = true;
    WriteLog("Catalog scan: GTA SA=%zu registered IDs, SAMP=%zu / %zu registered IDs.",
             g_state.gtaObjectIds.size(), g_state.sampRegisteredIndices.size(), sampCat.size());
}

static void SetupCallbacks() {
    g_callbacks.onUsePlayerPos = []() {
        g_state.inputPos = {
            g_playerX.load(std::memory_order_relaxed),
            g_playerY.load(std::memory_order_relaxed),
            g_playerZ.load(std::memory_order_relaxed)
        };
        g_state.lastStatus = "Posisi diisi dari player.";
    };

    g_callbacks.onAddAndRemove = []() {
        if (g_state.inputModelId <= 0) {
            g_state.lastStatus = "Model ID tidak valid!";
            return;
        }
        // Always anchor deletion to the player's current position so walking to a new object never uses stale coords
        g_state.inputPos = {
            g_playerX.load(std::memory_order_relaxed),
            g_playerY.load(std::memory_order_relaxed),
            g_playerZ.load(std::memory_order_relaxed)
        };
        RemoveRule r;
        r.id = g_state.nextRuleId++;
        r.modelId = g_state.inputModelId;
        r.pos = g_state.inputPos;
        r.radius = g_state.inputRadius;
        r.label = g_state.inputLabel;
        r.enabled = true;
        g_state.rules.push_back(r);

        std::string err;
        if (SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, &err)) {
            for (const MapProject& m : g_state.maps) {
                if (m.id == g_state.activeMapId) {
                    SaveMapFileAtomic(g_state.dataRoot, m, g_state.rules, nullptr);
                    break;
                }
            }
            g_state.lastStatus = "Rule ID " + std::to_string(r.modelId) + " disimpan ke maps.json.";
        } else {
            g_state.lastStatus = err;
        }
        WriteLog("Added rule #%llu model=%d pos=(%.1f,%.1f,%.1f) r=%.1f",
                 static_cast<unsigned long long>(r.id), r.modelId,
                 r.pos.x, r.pos.y, r.pos.z, r.radius);
        g_pendingApplyAll.store(true, std::memory_order_relaxed);
    };

    g_callbacks.onScanNearby = []() {};
    g_callbacks.onQuickRemoveNearby = [](const NearbyEntity&) {};

    g_callbacks.onToggleRule = [](uint64_t ruleId, bool enabled) {
        for (RemoveRule& r : g_state.rules) {
            if (r.id == ruleId) {
                r.enabled = enabled;
                break;
            }
        }
        SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
        if (enabled) {
            g_pendingApplyAll.store(true, std::memory_order_relaxed);
            g_state.lastStatus = "Rule diaktifkan.";
        } else {
            g_pendingRestoreRuleId.store(ruleId, std::memory_order_relaxed);
            g_state.lastStatus = "Rule dinonaktifkan.";
        }
    };

    g_callbacks.onDeleteRule = [](uint64_t ruleId) {
        g_state.rules.erase(
            std::remove_if(g_state.rules.begin(), g_state.rules.end(),
                           [&](const RemoveRule& r) { return r.id == ruleId; }),
            g_state.rules.end());
        SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
        g_pendingRestoreRuleId.store(ruleId, std::memory_order_relaxed);
        g_state.lastStatus = "Rule dihapus.";
    };

    g_callbacks.onApplyAll = []() {
        g_pendingApplyAll.store(true, std::memory_order_relaxed);
        g_state.lastStatus = "Menerapkan ulang...";
    };

    g_callbacks.onSaveJson = []() {
        std::string err;
        if (SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, &err)) {
            for (const MapProject& m : g_state.maps) {
                if (m.id == g_state.activeMapId) {
                    SaveMapFileAtomic(g_state.dataRoot, m, g_state.rules, nullptr);
                    break;
                }
            }
            g_state.lastStatus = "Disimpan ke maps.json";
        } else {
            g_state.lastStatus = err;
        }
    };

    g_callbacks.onReloadJson = []() {
        std::string err;
        if (LoadMapsFromJson(g_state.dataRoot, g_state.maps, g_state.rules,
                             &g_state.nextMapId, &g_state.nextPlacedObjId, &g_state.nextRuleId, &err)) {
            g_state.lastStatus = "Reload sukses (" + std::to_string(g_state.maps.size()) + " map, " +
                                 std::to_string(g_state.rules.size()) + " rule)";
            g_pendingApplyAll.store(true, std::memory_order_relaxed);
        } else {
            g_state.lastStatus = err;
        }
    };

    g_callbacks.onClearAll = []() {
        g_state.rules.clear();
        SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
        g_pendingRestoreRuleId.store(0xFFFFFFFFULL, std::memory_order_relaxed);
        g_state.lastStatus = "Semua rule dihapus.";
    };

    // --- Mapping Object Spawn Callbacks (v0.5.9: wider spawn distance & fixed preview anchor) ---
    constexpr float kSpawnAheadDist = 6.5f;
    auto makePreviewObj = [kSpawnAheadDist](size_t idx) -> PlacedObject {
        PlacedObject po;
        po.id = 0;
        if (!g_state.hasPreviewAnchor) {
            g_state.previewAnchorPos = {
                g_playerX.load(std::memory_order_relaxed),
                g_playerY.load(std::memory_order_relaxed) + kSpawnAheadDist,
                g_playerZ.load(std::memory_order_relaxed)
            };
            g_state.hasPreviewAnchor = true;
        }
        po.pos = g_state.previewAnchorPos;
        po.rot = { 0.0f, 0.0f, 0.0f };
        po.scale = 1.0f;

        if (g_state.catalogMode == CatalogMode::GtaSa) {
            const auto& list = !g_state.filteredGtaIds.empty() ? g_state.filteredGtaIds : g_state.gtaObjectIds;
            if (!list.empty()) {
                const int32_t mid = list[idx % list.size()];
                po.modelId = mid;
                po.name = std::string(GetSubCategoryLabel(ClassifyGtaObjectId(mid))) + " #" + std::to_string(mid);
                po.category = "GTA";
                return po;
            }
        }

        const auto& sampCat = GetSampCatalog();
        if (!g_state.filteredSampIndices.empty()) {
            const size_t safeIdx = g_state.filteredSampIndices[idx % g_state.filteredSampIndices.size()];
            const SampObjectEntry& def = sampCat[safeIdx];
            po.modelId = static_cast<int32_t>(def.modelId);
            po.name = def.name;
            po.category = "SAMP";
            return po;
        }
        if (!g_state.sampRegisteredIndices.empty()) {
            const size_t safeIdx = g_state.sampRegisteredIndices[idx % g_state.sampRegisteredIndices.size()];
            const SampObjectEntry& def = sampCat[safeIdx];
            po.modelId = static_cast<int32_t>(def.modelId);
            po.name = def.name;
            po.category = "SAMP";
            return po;
        }

        const size_t safeIdx = sampCat.empty() ? 0 : (idx % sampCat.size());
        const SampObjectEntry& def = sampCat[safeIdx];
        po.modelId = static_cast<int32_t>(def.modelId);
        po.name = def.name;
        po.category = "SAMP";
        return po;
    };

    auto findActiveMapMut = []() -> MapProject* {
        for (MapProject& m : g_state.maps) {
            if (m.id == g_state.activeMapId) return &m;
        }
        return nullptr;
    };

    g_callbacks.onCreateMap = []() {
        MapProject m;
        m.id = g_state.nextMapId++;
        std::string entered(g_state.newMapNameBuf);
        while (!entered.empty() && entered.front() == ' ') entered.erase(entered.begin());
        while (!entered.empty() && entered.back() == ' ') entered.pop_back();
        m.name = entered.empty() ? ("Map " + std::to_string(m.id)) : entered;
        g_state.newMapNameBuf[0] = '\0';
        g_state.maps.push_back(m);
        g_state.activeMapId = m.id;
        g_state.mapView = MapView::ActiveMap;
        SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
        SaveMapFileAtomic(g_state.dataRoot, m, g_state.rules, nullptr);
        g_state.mapStatus = m.name + " dibuat (" + SanitizeMapFileName(m.name) + ".json).";
        WriteLog("Created map #%llu (%s).", static_cast<unsigned long long>(m.id), m.name.c_str());
    };

    g_callbacks.onOpenMap = [](uint64_t mapId) {
        g_state.activeMapId = mapId;
        g_state.mapView = MapView::ActiveMap;
        EnqueueMapCmd({ MapCmdType::SpawnMap, 0, mapId, {} });
        g_state.mapStatus = "Map dibuka.";
    };

    g_callbacks.onSaveActiveMap = [findActiveMapMut]() {
        MapProject* active = findActiveMapMut();
        if (!active) {
            g_state.mapStatus = "Tidak ada map aktif untuk disimpan.";
            return;
        }
        std::string err1, err2;
        const bool ok1 = SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, &err1);
        const bool ok2 = SaveMapFileAtomic(g_state.dataRoot, *active, g_state.rules, &err2);
        if (ok1 && ok2) {
            g_state.mapStatus = "Tersimpan: " + SanitizeMapFileName(active->name) + ".json (" +
                                std::to_string(active->objects.size()) + " objek).";
            WriteLog("Saved active map '%s' (%zu objects).", active->name.c_str(), active->objects.size());
        } else {
            g_state.mapStatus = "Gagal simpan: " + (ok1 ? err2 : err1);
            WriteLog("WARN: SaveActiveMap failed: %s / %s", err1.c_str(), err2.c_str());
        }
    };

    g_callbacks.onUnloadActiveMap = [findActiveMapMut]() {
        MapProject* active = findActiveMapMut();
        if (active) {
            EnqueueMapCmd({ MapCmdType::DespawnMap, 0, active->id, {} });
            WriteLog("Unloaded active map '%s' (%zu objects) and returned to list.",
                     active->name.c_str(), active->objects.size());
        }
        EnqueueMapCmd({ MapCmdType::DespawnPreview, 0, 0, {} });
        g_state.editingExistingObj = false;
        g_state.hasPreviewAnchor = false;
        g_state.activeMapId = 0;
        g_state.mapView = MapView::Home;
        g_state.mapStatus = "Map dilepas dari world. Kembali ke daftar map.";
    };

    g_callbacks.onDeleteMap = [](uint64_t mapId) {
        std::string deletedName;
        for (const MapProject& m : g_state.maps) {
            if (m.id == mapId) {
                deletedName = m.name;
                EnqueueMapCmd({ MapCmdType::DespawnMap, 0, mapId, {} });
                break;
            }
        }
        g_state.maps.erase(
            std::remove_if(g_state.maps.begin(), g_state.maps.end(),
                           [&](const MapProject& m) { return m.id == mapId; }),
            g_state.maps.end());
        if (g_state.activeMapId == mapId) {
            g_state.activeMapId = 0;
            g_state.mapView = MapView::Home;
        }
        if (!deletedName.empty()) {
            DeleteMapFile(g_state.dataRoot, deletedName);
        }
        SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
        g_state.mapStatus = "Map dihapus.";
    };

    g_callbacks.onSelectCategoryGta = []() {
        g_state.catalogMode = CatalogMode::GtaSa;
        if (g_state.gtaObjectIds.empty()) {
            g_state.mapStatus = "Daftar objek GTA SA belum siap, coba beberapa detik lagi.";
            return;
        }
        g_state.mapView = MapView::SubCategories;
        g_state.mapStatus = "Pilih kategori objek GTA SA.";
    };

    g_callbacks.onSelectCategorySamp = []() {
        g_state.catalogMode = CatalogMode::Samp;
        g_state.mapView = MapView::SubCategories;
        g_state.mapStatus = "Pilih kategori objek SAMP.";
    };

    g_callbacks.onSelectSubCategory = [makePreviewObj, kSpawnAheadDist](ObjectSubCategory cat) {
        g_state.subCategory = cat;
        g_state.previewIndex = 0;
        g_state.editingExistingObj = false;

        if (g_state.catalogMode == CatalogMode::GtaSa) {
            g_state.filteredGtaIds.clear();
            for (int32_t id : g_state.gtaObjectIds) {
                if (cat == ObjectSubCategory::All || ClassifyGtaObjectId(id) == cat) {
                    g_state.filteredGtaIds.push_back(id);
                }
            }
            if (g_state.filteredGtaIds.empty()) {
                g_state.mapStatus = "Tidak ada objek GTA SA di kategori ini.";
                return;
            }
        } else {
            const auto& sampCat = GetSampCatalog();
            g_state.filteredSampIndices.clear();
            if (!g_state.sampRegisteredIndices.empty()) {
                for (size_t idx : g_state.sampRegisteredIndices) {
                    if (cat == ObjectSubCategory::All || ClassifySampObjectName(sampCat[idx].name.c_str()) == cat) {
                        g_state.filteredSampIndices.push_back(idx);
                    }
                }
            } else {
                for (size_t i = 0; i < sampCat.size(); ++i) {
                    if (cat == ObjectSubCategory::All || ClassifySampObjectName(sampCat[i].name.c_str()) == cat) {
                        g_state.filteredSampIndices.push_back(i);
                    }
                }
            }
            if (g_state.filteredSampIndices.empty()) {
                g_state.mapStatus = "Tidak ada objek SAMP di kategori ini.";
                return;
            }
        }

        // Lock spawn position once when entering preview mode so moving the player doesn't drag the object
        g_state.previewAnchorPos = {
            g_playerX.load(std::memory_order_relaxed),
            g_playerY.load(std::memory_order_relaxed) + kSpawnAheadDist,
            g_playerZ.load(std::memory_order_relaxed)
        };
        g_state.hasPreviewAnchor = true;
        g_state.draftObj = makePreviewObj(g_state.previewIndex);
        g_state.mapView = MapView::Preview;
        g_state.mapStatus = "Preview: " + g_state.draftObj.name;
        EnqueueMapCmd({ MapCmdType::SpawnPreview, 0, g_state.activeMapId, g_state.draftObj });
    };

    g_callbacks.onSearchModelId = [kSpawnAheadDist](int32_t modelId) {
        if (modelId <= 0 || modelId >= 26000) {
            g_state.mapStatus = "Masukkan ID model valid (1 - 25999).";
            return;
        }
        auto ensureAnchor = [kSpawnAheadDist]() {
            if (!g_state.hasPreviewAnchor) {
                g_state.previewAnchorPos = {
                    g_playerX.load(std::memory_order_relaxed),
                    g_playerY.load(std::memory_order_relaxed) + kSpawnAheadDist,
                    g_playerZ.load(std::memory_order_relaxed)
                };
                g_state.hasPreviewAnchor = true;
            }
        };

        auto spawnFound = [&](const std::string& name, const std::string& cat, size_t idx) {
            ensureAnchor();
            g_state.previewIndex = idx;
            PlacedObject po;
            po.id = 0;
            po.modelId = modelId;
            po.name = name;
            po.category = cat;
            po.pos = g_state.previewAnchorPos;
            po.rot = { 0.0f, 0.0f, 0.0f };
            po.scale = 1.0f;
            g_state.draftObj = po;
            g_state.editingExistingObj = false;
            g_state.mapView = MapView::Preview;
            g_state.mapStatus = "Ketemu ID " + std::to_string(modelId) + ": " + name;
            EnqueueMapCmd({ MapCmdType::SpawnPreview, 0, g_state.activeMapId, g_state.draftObj });
        };

        // 1. Search current filtered GTA SA list
        if (g_state.catalogMode == CatalogMode::GtaSa) {
            const auto& flt = !g_state.filteredGtaIds.empty() ? g_state.filteredGtaIds : g_state.gtaObjectIds;
            for (size_t i = 0; i < flt.size(); ++i) {
                if (flt[i] == modelId) {
                    spawnFound(std::string(GetSubCategoryLabel(ClassifyGtaObjectId(modelId))) + " #" + std::to_string(modelId), "GTA", i);
                    return;
                }
            }
        } else {
            // 2. Search current filtered SA-MP list
            const auto& sampCat = GetSampCatalog();
            const auto& flt = !g_state.filteredSampIndices.empty() ? g_state.filteredSampIndices : g_state.sampRegisteredIndices;
            for (size_t i = 0; i < flt.size(); ++i) {
                if (static_cast<int32_t>(sampCat[flt[i]].modelId) == modelId) {
                    spawnFound(sampCat[flt[i]].name, "SAMP", i);
                    return;
                }
            }
        }

        // 3. Fallback: search full GTA SA registered list
        for (size_t i = 0; i < g_state.gtaObjectIds.size(); ++i) {
            if (g_state.gtaObjectIds[i] == modelId) {
                g_state.catalogMode = CatalogMode::GtaSa;
                g_state.subCategory = ObjectSubCategory::All;
                g_state.filteredGtaIds = g_state.gtaObjectIds;
                spawnFound(std::string(GetSubCategoryLabel(ClassifyGtaObjectId(modelId))) + " #" + std::to_string(modelId), "GTA", i);
                return;
            }
        }

        // 4. Fallback: search full SA-MP catalog
        const auto& sampCat = GetSampCatalog();
        for (size_t i = 0; i < sampCat.size(); ++i) {
            if (static_cast<int32_t>(sampCat[i].modelId) == modelId) {
                g_state.catalogMode = CatalogMode::Samp;
                g_state.subCategory = ObjectSubCategory::All;
                g_state.filteredSampIndices.clear();
                for (size_t j = 0; j < sampCat.size(); ++j) g_state.filteredSampIndices.push_back(j);
                spawnFound(sampCat[i].name, "SAMP", i);
                return;
            }
        }

        // 5. Fallback: direct game modelInfo slot check
        if (IsModelLoadedInGameInfo(modelId)) {
            spawnFound("Model #" + std::to_string(modelId), "GTA", 0);
            return;
        }

        g_state.mapStatus = "Model ID " + std::to_string(modelId) + " tidak ditemukan di game.";
    };

    g_callbacks.onPreviewStep = [makePreviewObj](int delta) {
        size_t count = 0;
        if (g_state.catalogMode == CatalogMode::GtaSa) {
            count = !g_state.filteredGtaIds.empty() ? g_state.filteredGtaIds.size() : g_state.gtaObjectIds.size();
        } else if (!g_state.filteredSampIndices.empty()) {
            count = g_state.filteredSampIndices.size();
        } else if (!g_state.sampRegisteredIndices.empty()) {
            count = g_state.sampRegisteredIndices.size();
        } else {
            count = GetSampCatalog().size();
        }
        if (count == 0) return;
        const int64_t n = static_cast<int64_t>(count);
        int64_t next = (static_cast<int64_t>(g_state.previewIndex) + delta) % n;
        if (next < 0) next += n;
        g_state.previewIndex = static_cast<size_t>(next);
        g_state.draftObj = makePreviewObj(g_state.previewIndex);
        g_state.mapStatus = "Preview: " + g_state.draftObj.name;
        EnqueueMapCmd({ MapCmdType::SpawnPreview, 0, g_state.activeMapId, g_state.draftObj });
    };

    g_callbacks.onPreviewCancel = []() {
        g_state.hasPreviewAnchor = false;
        EnqueueMapCmd({ MapCmdType::DespawnPreview, 0, g_state.activeMapId, {} });
        g_state.mapView = MapView::SubCategories;
        g_state.mapStatus = "Kembali ke daftar kategori.";
    };

    g_callbacks.onPreviewPick = []() {
        g_state.editingExistingObj = false;
        g_state.mapView = MapView::Transform;
        g_state.mapStatus = "Atur posisi, scale, dan rotasi lalu tekan SIMPAN.";
    };

    g_callbacks.onTransformChanged = []() {
        if (g_state.editingExistingObj) {
            EnqueueMapCmd({ MapCmdType::ApplyEditTransform, g_state.draftObj.id, g_state.activeMapId, g_state.draftObj });
        } else {
            EnqueueMapCmd({ MapCmdType::ApplyPreviewTransform, 0, g_state.activeMapId, g_state.draftObj });
        }
    };

    g_callbacks.onUsePlayerPosForObject = [kSpawnAheadDist]() {
        g_state.draftObj.pos = {
            g_playerX.load(std::memory_order_relaxed),
            g_playerY.load(std::memory_order_relaxed) + kSpawnAheadDist,
            g_playerZ.load(std::memory_order_relaxed)
        };
        g_state.previewAnchorPos = g_state.draftObj.pos;
        g_state.hasPreviewAnchor = true;
        if (g_state.editingExistingObj) {
            EnqueueMapCmd({ MapCmdType::ApplyEditTransform, g_state.draftObj.id, g_state.activeMapId, g_state.draftObj });
        } else {
            EnqueueMapCmd({ MapCmdType::ApplyPreviewTransform, 0, g_state.activeMapId, g_state.draftObj });
        }
        g_state.mapStatus = "Objek dipindah ke depan player.";
    };

    g_callbacks.onTransformSave = [findActiveMapMut]() {
        MapProject* active = findActiveMapMut();
        if (!active) {
            g_state.mapStatus = "Tidak ada map aktif.";
            return;
        }
        if (g_state.editingExistingObj) {
            for (PlacedObject& o : active->objects) {
                if (o.id == g_state.draftObj.id) {
                    o = g_state.draftObj;
                    break;
                }
            }
            EnqueueMapCmd({ MapCmdType::ApplyEditTransform, g_state.draftObj.id, active->id, g_state.draftObj });
            g_state.mapStatus = "Perubahan objek disimpan.";
        } else {
            PlacedObject saved = g_state.draftObj;
            saved.id = g_state.nextPlacedObjId++;
            active->objects.push_back(saved);
            EnqueueMapCmd({ MapCmdType::CommitPreviewToId, saved.id, active->id, saved });
            g_state.mapStatus = "Tersimpan ke " + active->name + " (" + std::to_string(active->objects.size()) + " objek).";
        }
        g_state.editingExistingObj = false;
        g_state.hasPreviewAnchor = false;
        SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
        SaveMapFileAtomic(g_state.dataRoot, *active, g_state.rules, nullptr);
        g_state.mapView = MapView::ActiveMap;
    };

    g_callbacks.onTransformCancel = []() {
        if (g_state.editingExistingObj) {
            EnqueueMapCmd({ MapCmdType::CancelEditPlaced, g_state.originalEditObj.id, g_state.activeMapId, g_state.originalEditObj });
            g_state.editingExistingObj = false;
        } else {
            EnqueueMapCmd({ MapCmdType::DespawnPreview, 0, g_state.activeMapId, {} });
        }
        g_state.hasPreviewAnchor = false;
        g_state.mapView = MapView::Categories;
        g_state.mapStatus = "Dibatalkan, kembali ke kategori.";
    };

    g_callbacks.onEditPlacedObject = [findActiveMapMut](uint64_t objId) {
        MapProject* active = findActiveMapMut();
        if (!active) return;
        for (const PlacedObject& o : active->objects) {
            if (o.id == objId) {
                g_state.editingExistingObj = true;
                g_state.draftObj = o;
                g_state.originalEditObj = o;
                g_state.mapView = MapView::Transform;
                g_state.mapStatus = "Edit objek ID " + std::to_string(o.modelId);
                return;
            }
        }
    };

    g_callbacks.onDuplicatePlacedObject = [findActiveMapMut](uint64_t objId) {
        MapProject* active = findActiveMapMut();
        if (!active) {
            g_state.mapStatus = "Tidak ada map aktif.";
            return;
        }
        for (const PlacedObject& o : active->objects) {
            if (o.id == objId) {
                PlacedObject copy = o;
                copy.id = g_state.nextPlacedObjId++;
                active->objects.push_back(copy);
                EnqueueMapCmd({ MapCmdType::SpawnPlaced, copy.id, active->id, copy });
                SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
                SaveMapFileAtomic(g_state.dataRoot, *active, g_state.rules, nullptr);
                g_state.editingExistingObj = true;
                g_state.hasPreviewAnchor = false;
                g_state.draftObj = copy;
                g_state.originalEditObj = copy;
                g_state.mapView = MapView::Transform;
                g_state.mapStatus = "Objek disalin (#" + std::to_string(copy.modelId) + "). Geser untuk atur posisi salinan.";
                return;
            }
        }
    };

    g_callbacks.onDuplicateCurrentObject = [findActiveMapMut]() {
        MapProject* active = findActiveMapMut();
        if (!active) {
            g_state.mapStatus = "Tidak ada map aktif.";
            return;
        }
        if (g_state.editingExistingObj) {
            for (PlacedObject& o : active->objects) {
                if (o.id == g_state.draftObj.id) {
                    o = g_state.draftObj;
                    break;
                }
            }
            EnqueueMapCmd({ MapCmdType::ApplyEditTransform, g_state.draftObj.id, active->id, g_state.draftObj });
        } else {
            PlacedObject orig = g_state.draftObj;
            orig.id = g_state.nextPlacedObjId++;
            active->objects.push_back(orig);
            EnqueueMapCmd({ MapCmdType::CommitPreviewToId, orig.id, active->id, orig });
        }

        PlacedObject copy = g_state.draftObj;
        copy.id = g_state.nextPlacedObjId++;
        active->objects.push_back(copy);
        EnqueueMapCmd({ MapCmdType::SpawnPlaced, copy.id, active->id, copy });
        SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
        SaveMapFileAtomic(g_state.dataRoot, *active, g_state.rules, nullptr);

        g_state.editingExistingObj = true;
        g_state.hasPreviewAnchor = false;
        g_state.draftObj = copy;
        g_state.originalEditObj = copy;
        g_state.mapView = MapView::Transform;
        g_state.mapStatus = "Objek disalin (#" + std::to_string(copy.modelId) + "). Geser untuk atur posisi salinan.";
    };

    g_callbacks.onDeletePlacedObject = [findActiveMapMut](uint64_t objId) {
        MapProject* active = findActiveMapMut();
        if (!active) return;
        active->objects.erase(
            std::remove_if(active->objects.begin(), active->objects.end(),
                           [&](const PlacedObject& o) { return o.id == objId; }),
            active->objects.end());
        EnqueueMapCmd({ MapCmdType::DespawnPlaced, objId, active->id, {} });
        SaveMapsAtomic(g_state.dataRoot, g_state.maps, g_state.rules, nullptr);
        SaveMapFileAtomic(g_state.dataRoot, *active, g_state.rules, nullptr);
        g_state.mapStatus = "Objek dihapus dari " + active->name + ".";
    };

    // DrawRemoveObjectUi runs with g_stateMutex already held; UI callbacks execute
    // synchronously on that same thread, so they must not lock g_stateMutex again.
    // --- Actor callbacks (v0.7.2: prevent UI callback self-deadlock) ---
    auto enqueueActorPreviewCurrent = []() {
        const PedCatalogEntry* list = (g_state.actorGender == ActorGender::Female) ? kFemalePeds : kMalePeds;
        const size_t count = (g_state.actorGender == ActorGender::Female) ? kFemalePedCount : kMalePedCount;
        if (count == 0) return;
        const size_t idx = g_state.actorPreviewIndex % count;
        const PedCatalogEntry& e = list[idx];
        g_state.actorPreviewModelId = e.modelId;
        g_state.actorPreviewName = e.name;
        g_state.actorPreviewTag = e.tag;

        if (!g_state.hasActorPreviewAnchor) {
            g_state.actorPreviewAnchorPos = {
                g_playerX.load(std::memory_order_relaxed) + 2.5f,
                g_playerY.load(std::memory_order_relaxed),
                g_playerZ.load(std::memory_order_relaxed)
            };
            g_state.hasActorPreviewAnchor = true;
        }

        PlacedActor prev;
        prev.id = 0;
        prev.modelId = e.modelId;
        prev.name = e.name;
        prev.gender = g_state.actorGender;
        prev.pos = g_state.actorPreviewAnchorPos;
        prev.rot = { 0.0f, 0.0f, 0.0f };
        g_state.actorStatus = "Memuat preview: " + prev.name + "...";
        EnqueueActorCmd({ ActorCmdType::Preview, 0, prev });
    };

    g_callbacks.onActorSelectGender = [enqueueActorPreviewCurrent](ActorGender gender) {
        g_state.actorGender = gender;
        g_state.actorPreviewIndex = 0;
        g_state.hasActorPreviewAnchor = true;
        g_state.actorPreviewAnchorPos = {
            g_playerX.load(std::memory_order_relaxed) + 2.5f,
            g_playerY.load(std::memory_order_relaxed),
            g_playerZ.load(std::memory_order_relaxed)
        };
        g_state.actorView = ActorView::Preview;
        enqueueActorPreviewCurrent();
    };

    g_callbacks.onActorPreviewStep = [enqueueActorPreviewCurrent](int delta) {
        const size_t count = (g_state.actorGender == ActorGender::Female) ? kFemalePedCount : kMalePedCount;
        if (count == 0) return;
        // Stop at catalog boundaries instead of wrapping ID 7 directly to the
        // last male entry (ID 294), which was present in the previous crash dump.
        const int64_t requested = static_cast<int64_t>(g_state.actorPreviewIndex) + delta;
        const size_t next = static_cast<size_t>(std::clamp<int64_t>(
            requested, 0, static_cast<int64_t>(count - 1)));
        if (next == g_state.actorPreviewIndex) {
            g_state.actorStatus = (delta < 0)
                ? "Sudah di aktor pertama."
                : "Sudah di aktor terakhir.";
            return;
        }
        g_state.actorPreviewIndex = next;
        enqueueActorPreviewCurrent();
    };

    g_callbacks.onActorPreviewPick = []() {
        const PedCatalogEntry* list = (g_state.actorGender == ActorGender::Female) ? kFemalePeds : kMalePeds;
        const size_t count = (g_state.actorGender == ActorGender::Female) ? kFemalePedCount : kMalePedCount;
        if (count == 0) return;
        const PedCatalogEntry& e = list[g_state.actorPreviewIndex % count];

        PlacedActor a;
        a.id = g_state.nextActorId++;
        a.modelId = e.modelId;
        a.name = e.name;
        a.gender = g_state.actorGender;
        a.pos = g_state.hasActorPreviewAnchor ? g_state.actorPreviewAnchorPos : Vec3 {
            g_playerX.load(std::memory_order_relaxed) + 2.5f,
            g_playerY.load(std::memory_order_relaxed),
            g_playerZ.load(std::memory_order_relaxed)
        };
        a.rot = { 0.0f, 0.0f, 0.0f };
        g_state.actors.push_back(a);
        g_state.draftActor = a;
        g_state.originalEditActor = a;
        g_state.editingExistingActor = false;
        g_state.hasActorPreviewAnchor = false;
        g_state.actorView = ActorView::Transform;
        g_state.actorStatus = "Aktor dipilih: " + a.name;
        EnqueueActorCmd({ ActorCmdType::PreviewPick, a.id, a });
    };

    g_callbacks.onActorPreviewCancel = []() {
        g_state.hasActorPreviewAnchor = false;
        g_state.actorView = ActorView::Home;
        g_state.actorStatus = "Preview aktor dibatalkan.";
        EnqueueActorCmd({ ActorCmdType::PreviewCancel, 0, {} });
    };
    g_callbacks.onSpawnActor = [](int32_t modelId, const char* name, ActorGender gender) {
        PlacedActor a;
        a.id = g_state.nextActorId++;
        a.modelId = modelId;
        a.name = name ? name : ("Aktor " + std::to_string(modelId));
        a.gender = gender;
        a.pos = {
            g_playerX.load(std::memory_order_relaxed) + 2.5f,
            g_playerY.load(std::memory_order_relaxed),
            g_playerZ.load(std::memory_order_relaxed)
        };
        a.rot = { 0.0f, 0.0f, 0.0f };
        g_state.actors.push_back(a);
        g_state.draftActor = a;
        g_state.originalEditActor = a;
        g_state.editingExistingActor = false;
        g_state.actorView = ActorView::Transform;
        g_state.actorStatus = "Spawn aktor: " + a.name;
        EnqueueActorCmd({ ActorCmdType::Spawn, a.id, a });
    };

    g_callbacks.onEditActor = [](uint64_t actorId) {
        for (const PlacedActor& a : g_state.actors) {
            if (a.id == actorId) {
                g_state.draftActor = a;
                g_state.originalEditActor = a;
                g_state.editingExistingActor = true;
                g_state.actorView = ActorView::Transform;
                g_state.actorStatus = "Mengatur aktor: " + a.name;
                return;
            }
        }
    };

    g_callbacks.onDuplicateActor = [](uint64_t actorId) {
        for (const PlacedActor& orig : g_state.actors) {
            if (orig.id == actorId) {
                PlacedActor copy = orig;
                copy.id = g_state.nextActorId++;
                g_state.actors.push_back(copy);
                g_state.draftActor = copy;
                g_state.originalEditActor = copy;
                g_state.editingExistingActor = true;
                g_state.actorView = ActorView::Transform;
                g_state.actorStatus = "Aktor disalin: " + copy.name;
                EnqueueActorCmd({ ActorCmdType::Spawn, copy.id, copy });
                return;
            }
        }
    };

    g_callbacks.onDeleteActor = [](uint64_t actorId) {
        auto it = std::find_if(g_state.actors.begin(), g_state.actors.end(),
                               [actorId](const PlacedActor& a) { return a.id == actorId; });
        if (it != g_state.actors.end()) {
            g_state.actors.erase(it);
            EnqueueActorCmd({ ActorCmdType::Despawn, actorId, {} });
            g_state.actorStatus = "Aktor dihapus.";
            if (g_state.draftActor.id == actorId) {
                g_state.actorView = ActorView::Home;
            }
        }
    };

    g_callbacks.onActorTransformChanged = []() {
        for (PlacedActor& a : g_state.actors) {
            if (a.id == g_state.draftActor.id) {
                a.pos = g_state.draftActor.pos;
                a.rot = g_state.draftActor.rot;
                break;
            }
        }
        EnqueueActorCmd({ ActorCmdType::Transform, g_state.draftActor.id, g_state.draftActor });
    };

    g_callbacks.onActorUsePlayerPos = []() {
        g_state.draftActor.pos = {
            g_playerX.load(std::memory_order_relaxed) + 2.5f,
            g_playerY.load(std::memory_order_relaxed),
            g_playerZ.load(std::memory_order_relaxed)
        };
        for (PlacedActor& a : g_state.actors) {
            if (a.id == g_state.draftActor.id) {
                a.pos = g_state.draftActor.pos;
                break;
            }
        }
        EnqueueActorCmd({ ActorCmdType::Transform, g_state.draftActor.id, g_state.draftActor });
    };

    g_callbacks.onActorApplyAnim = [](const char* block, const char* name, const char* label, bool loop) {
        g_state.draftActor.animBlock = block ? block : "";
        g_state.draftActor.animName = name ? name : "";
        g_state.draftActor.animLabel = label ? label : "";
        g_state.draftActor.animLoop = loop;
        for (PlacedActor& a : g_state.actors) {
            if (a.id == g_state.draftActor.id) {
                a.animBlock = g_state.draftActor.animBlock;
                a.animName = g_state.draftActor.animName;
                a.animLabel = g_state.draftActor.animLabel;
                a.animLoop = g_state.draftActor.animLoop;
                break;
            }
        }
        EnqueueActorCmd({ ActorCmdType::ApplyAnim, g_state.draftActor.id, g_state.draftActor });
    };

    g_callbacks.onActorClearAnim = []() {
        g_state.draftActor.animBlock.clear();
        g_state.draftActor.animName.clear();
        g_state.draftActor.animLabel.clear();
        for (PlacedActor& a : g_state.actors) {
            if (a.id == g_state.draftActor.id) {
                a.animBlock.clear();
                a.animName.clear();
                a.animLabel.clear();
                break;
            }
        }
        EnqueueActorCmd({ ActorCmdType::ClearAnim, g_state.draftActor.id, {} });
    };

    g_callbacks.onActorSetHeldProp = [](int32_t modelId, const char* name, int8_t hand,
                                        float offX, float offY, float offZ,
                                        float rotX, float rotY, float rotZ) {
        g_state.draftActor.heldModelId = modelId;
        g_state.draftActor.heldName = name ? name : ("Objek #" + std::to_string(modelId));
        g_state.draftActor.heldHand = hand;
        g_state.draftActor.heldOffset = { offX, offY, offZ };
        g_state.draftActor.heldRot = { rotX, rotY, rotZ };
        for (PlacedActor& a : g_state.actors) {
            if (a.id == g_state.draftActor.id) {
                a.heldModelId = g_state.draftActor.heldModelId;
                a.heldName = g_state.draftActor.heldName;
                a.heldHand = g_state.draftActor.heldHand;
                a.heldOffset = g_state.draftActor.heldOffset;
                a.heldRot = g_state.draftActor.heldRot;
                break;
            }
        }
        EnqueueActorCmd({ ActorCmdType::SetProp, g_state.draftActor.id, g_state.draftActor });
    };

    g_callbacks.onActorClearHeldProp = []() {
        g_state.draftActor.heldModelId = 0;
        g_state.draftActor.heldName.clear();
        for (PlacedActor& a : g_state.actors) {
            if (a.id == g_state.draftActor.id) {
                a.heldModelId = 0;
                a.heldName.clear();
                break;
            }
        }
        EnqueueActorCmd({ ActorCmdType::ClearProp, g_state.draftActor.id, {} });
    };

    g_callbacks.onActorSave = []() {
        for (PlacedActor& a : g_state.actors) {
            if (a.id == g_state.draftActor.id) {
                a = g_state.draftActor;
                break;
            }
        }
        g_state.actorView = ActorView::Home;
        g_state.editingExistingActor = false;
        g_state.actorStatus = "Aktor disimpan: " + g_state.draftActor.name;
    };

    g_callbacks.onActorCancel = []() {
        if (g_state.editingExistingActor) {
            for (PlacedActor& a : g_state.actors) {
                if (a.id == g_state.originalEditActor.id) {
                    a = g_state.originalEditActor;
                    break;
                }
            }
            EnqueueActorCmd({ ActorCmdType::Transform, g_state.originalEditActor.id, g_state.originalEditActor });
            g_state.actorStatus = "Perubahan aktor dibatalkan.";
        } else {
            const uint64_t id = g_state.draftActor.id;
            auto it = std::find_if(g_state.actors.begin(), g_state.actors.end(),
                                   [id](const PlacedActor& a) { return a.id == id; });
            if (it != g_state.actors.end()) g_state.actors.erase(it);
            EnqueueActorCmd({ ActorCmdType::Despawn, id, {} });
            g_state.actorStatus = "Spawn aktor dibatalkan.";
        }
        g_state.editingExistingActor = false;
        g_state.actorView = ActorView::Home;
    };
}

#if DAMZ_HAS_IMGUI
static bool LoadCrispSystemFont(ImGuiIO& io) {
    static const char* kFontCandidates[] = {
        "/system/fonts/Roboto-Medium.ttf",
        "/system/fonts/Roboto-Regular.ttf",
        "/system/fonts/DroidSans.ttf"
    };

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;

    for (const char* path : kFontCandidates) {
        struct stat st {};
        if (stat(path, &st) == 0 && st.st_size > 1024) {
            ImFont* font = io.Fonts->AddFontFromFileTTF(path, 24.0f, &cfg);
            if (font) {
                WriteLog("Loaded system font: %s (24px)", path);
                return true;
            }
        }
    }

    io.Fonts->AddFontDefault();
    WriteLog("Fallback to ImGui default font.");
    return false;
}

static void FlushTouchQueue() {
    std::vector<QueuedTouch> batch;
    {
        std::lock_guard<std::mutex> lock(g_touchMutex);
        if (g_touchQueue.empty()) return;
        batch.swap(g_touchQueue);
    }

    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    for (const QueuedTouch& ev : batch) {
        io.AddMousePosEvent(ev.x, ev.y);
        if (ev.action == 0) io.AddMouseButtonEvent(0, true);
        else if (ev.action == 1) io.AddMouseButtonEvent(0, false);
    }
}
#endif

static void HookedGameProcess() {
    if (g_origGameProcess) {
        reinterpret_cast<void (*)()>(g_origGameProcess)();
    }

    const int64_t now = NowMs();
    g_lastGameTickMs.store(now, std::memory_order_relaxed);
    const bool hasPlayer = g_findPlayerPed && (g_findPlayerPed(-1) != nullptr);
    g_hasPlayer.store(hasPlayer, std::memory_order_relaxed);

    if (hasPlayer && g_findPlayerCoors) {
        const Vec3 p = g_findPlayerCoors(-1);
        g_playerX.store(p.x, std::memory_order_relaxed);
        g_playerY.store(p.y, std::memory_order_relaxed);
        g_playerZ.store(p.z, std::memory_order_relaxed);
    }

    if (!hasPlayer) return;

    RefreshRegisteredCatalogsOnGameThread();
    ProcessMapCommandsOnGameThread();
    ProcessActorCommandsOnGameThread();
    if (g_findPlayerCoors) {
        const Vec3 pp = g_findPlayerCoors(-1);
        MaintainActiveMapObjectsOnGameThread(pp, now);
        MaintainActiveActorsOnGameThread(pp, now);
    }
    if (g_findPlayerPed) {
        ResolveScaledObjectCollisionsOnGameThread(g_findPlayerPed(-1));
    }

    const uint64_t restoreId = g_pendingRestoreRuleId.exchange(0, std::memory_order_relaxed);
    if (restoreId != 0) {
        RestoreRuleOnGameThread(restoreId == 0xFFFFFFFFULL ? 0 : restoreId);
    }

    const int64_t lastLbl = g_lastLabelUpdateMs.load(std::memory_order_relaxed);
    if (now - lastLbl >= 60) {
        g_lastLabelUpdateMs.store(now, std::memory_order_relaxed);
        UpdateScreenIdLabelsOnGameThread();
    }

    const int64_t lastAuto = g_lastAutoApplyMs.load(std::memory_order_relaxed);
    const bool autoDue = g_state.autoApply && (now - lastAuto >= 1500);
    const bool manualApply = g_pendingApplyAll.exchange(false, std::memory_order_relaxed);
    if (manualApply || autoDue) {
        g_lastAutoApplyMs.store(now, std::memory_order_relaxed);
        ApplyAllRulesOnGameThread(manualApply);
    }
}

static bool IsActivelyInGame(int64_t& outTickDelta) {
    const int64_t lastTick = g_lastGameTickMs.load(std::memory_order_relaxed);
    outTickDelta = (lastTick > 0) ? (NowMs() - lastTick) : -1;

    const bool hasPlayer = !g_findPlayerPed || g_hasPlayer.load(std::memory_order_relaxed);
    const bool userPaused = g_userPause && (*g_userPause == 1);
    const bool codePaused = g_codePause && (*g_codePause == 1);
    const bool ticking = (lastTick > 0) && (outTickDelta <= 500);

    return hasPlayer && !userPaused && !codePaused && ticking;
}

static EGLBoolean HookedEglSwapBuffers(EGLDisplay display, EGLSurface surface) {
    int64_t tickDelta = -1;
    const bool inGame = IsActivelyInGame(tickDelta);
    g_overlayVisible.store(inGame, std::memory_order_relaxed);

    if (inGame != g_lastLoggedVisible) {
        g_lastLoggedVisible = inGame;
        WriteLog("Visibility -> %s (player=%d, userPause=%d, codePause=%d, tickDelta=%lldms)",
                 inGame ? "VISIBLE" : "HIDDEN",
                 g_hasPlayer.load(std::memory_order_relaxed) ? 1 : 0,
                 g_userPause ? static_cast<int>(*g_userPause) : -1,
                 g_codePause ? static_cast<int>(*g_codePause) : -1,
                 static_cast<long long>(tickDelta));
    }

#if DAMZ_HAS_IMGUI
    EGLint w = 0, h = 0;
    if (inGame &&
        eglQuerySurface(display, surface, EGL_WIDTH, &w) == EGL_TRUE &&
        eglQuerySurface(display, surface, EGL_HEIGHT, &h) == EGL_TRUE &&
        w > 0 && h > 0) {
        GLint prevFbo = 0;
        GLboolean prevColorMask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
        GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
        GLboolean prevStencilTest = glIsEnabled(GL_STENCIL_TEST);
        GLboolean prevCullFace = glIsEnabled(GL_CULL_FACE);
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
        glGetBooleanv(GL_COLOR_WRITEMASK, prevColorMask);

        if (!g_loggedFirstDraw) {
            g_loggedFirstDraw = true;
            WriteLog("First ImGui draw in-game (%dx%d, prevFbo=%d, depth=%d, cull=%d, mask=%d%d%d%d).",
                     w, h, prevFbo, prevDepthTest ? 1 : 0, prevCullFace ? 1 : 0,
                     prevColorMask[0], prevColorMask[1], prevColorMask[2], prevColorMask[3]);
        }

        if (!g_imguiReady) {
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            ImGuiIO& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.LogFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;
            g_state.usingTtfFont = LoadCrispSystemFont(io);
            ApplyRemoveTheme(g_state.uiScale, g_state.uiOpacity);
            ImGui_ImplOpenGL3_Init("#version 300 es");
            g_imguiReady = true;
            WriteLog("Dear ImGui initialized (%dx%d, ttf=%d).", w, h, g_state.usingTtfFont ? 1 : 0);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);

        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(w), static_cast<float>(h));
        io.DeltaTime = 1.0f / 60.0f;
        FlushTouchQueue();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        {
            std::lock_guard<std::mutex> lock(g_stateMutex);
            g_state.inGame = true;
            g_state.playerPos = {
                g_playerX.load(std::memory_order_relaxed),
                g_playerY.load(std::memory_order_relaxed),
                g_playerZ.load(std::memory_order_relaxed)
            };
            DrawRemoveObjectUi(g_state, g_callbacks,
                               static_cast<float>(w), static_cast<float>(h), io.DeltaTime);
            std::lock_guard<std::mutex> rlock(g_rectMutex);
            g_hitChipRect = g_state.chipRect;
            g_hitPanelRect = g_state.panelRect;
        }
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glBindFramebuffer(GL_FRAMEBUFFER, prevFbo);
        glColorMask(prevColorMask[0], prevColorMask[1], prevColorMask[2], prevColorMask[3]);
        if (prevDepthTest) glEnable(GL_DEPTH_TEST);
        if (prevStencilTest) glEnable(GL_STENCIL_TEST);
        if (prevCullFace) glEnable(GL_CULL_FACE);
    } else if (!inGame) {
        std::lock_guard<std::mutex> rlock(g_rectMutex);
        g_hitChipRect = {};
        g_hitPanelRect = {};
    }
#endif

    if (g_origEglSwapBuffers) {
        return reinterpret_cast<EGLBoolean (*)(EGLDisplay, EGLSurface)>(g_origEglSwapBuffers)(display, surface);
    }
    return EGL_FALSE;
}

static void HookedAndTouchEvent(int type, int fingerId, int x, int y) {
    const bool visible = g_overlayVisible.load(std::memory_order_relaxed);
    if (!visible) {
        for (int i = 0; i < kMaxFingers; ++i) g_fingerCaptured[i] = false;
        g_uiFingerId = -1;
        if (g_origTouchEvent) {
            reinterpret_cast<void (*)(int, int, int, int)>(g_origTouchEvent)(type, fingerId, x, y);
        }
        return;
    }

    if (fingerId >= 0 && fingerId < kMaxFingers) {
        const float fx = static_cast<float>(x);
        const float fy = static_cast<float>(y);

        if (type == kTouchPush) {
            UiRect chip {}, panel {};
            {
                std::lock_guard<std::mutex> rlock(g_rectMutex);
                chip = g_hitChipRect;
                panel = g_hitPanelRect;
            }
            const bool hitUi = PointInRect(fx, fy, chip) || PointInRect(fx, fy, panel);
            if (hitUi) {
                g_fingerCaptured[fingerId] = true;
                if (g_uiFingerId == -1) {
                    g_uiFingerId = fingerId;
                    std::lock_guard<std::mutex> lock(g_touchMutex);
                    if (g_touchQueue.size() < 64) {
                        g_touchQueue.push_back(QueuedTouch{ 0, fx, fy });
                    }
                }
                // Swallow push inside UI so GTA SA never triggers look-behind, camera move, or tap
                return;
            }
            g_fingerCaptured[fingerId] = false;
        } else if (type == kTouchMove) {
            if (g_fingerCaptured[fingerId]) {
                if (g_uiFingerId == fingerId) {
                    std::lock_guard<std::mutex> lock(g_touchMutex);
                    if (g_touchQueue.size() < 64) {
                        g_touchQueue.push_back(QueuedTouch{ 2, fx, fy });
                    }
                }
                return;
            }
        } else if (type == kTouchRelease) {
            if (g_fingerCaptured[fingerId]) {
                g_fingerCaptured[fingerId] = false;
                if (g_uiFingerId == fingerId) {
                    std::lock_guard<std::mutex> lock(g_touchMutex);
                    if (g_touchQueue.size() < 64) {
                        g_touchQueue.push_back(QueuedTouch{ 1, fx, fy });
                    }
                    g_uiFingerId = -1;
                }
                return;
            }
        }
    }

    if (g_origTouchEvent) {
        reinterpret_cast<void (*)(int, int, int, int)>(g_origTouchEvent)(type, fingerId, x, y);
    }
}

} // namespace
} // namespace damz::rmobj

#if DAMZ_HAS_AML
ON_MOD_PRELOAD() {
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "DamzMapEditor OnModPreLoad");
}

ON_MOD_LOAD() {
    using namespace damz::rmobj;
    InitDataDirectories();
    std::string mapErr;
    const bool loaded = LoadMapsFromJson(g_state.dataRoot, g_state.maps, g_state.rules,
                                         &g_state.nextMapId, &g_state.nextPlacedObjId, &g_state.nextRuleId, &mapErr);
    const bool ideLoaded = LoadSampCatalogFromIde(g_state.dataRoot);
    WriteLog("SAMP catalog ready: %zu entries (from SAMP.ide=%d).", GetSampCatalog().size(), ideLoaded ? 1 : 0);
    SetupCallbacks();

    WriteLog("OnModLoad ready v0.7.9 (root=%s, loadedRules=%d, count=%zu).",
             g_state.dataRoot.c_str(), loaded ? 1 : 0, g_state.rules.size());

    void* egl = dlopen("libEGL.so", RTLD_NOW);
    void* swapAddr = egl ? dlsym(egl, "eglSwapBuffers") : dlsym(RTLD_DEFAULT, "eglSwapBuffers");
    if (swapAddr && aml) {
        aml->Hook(swapAddr, reinterpret_cast<void*>(&HookedEglSwapBuffers), &g_origEglSwapBuffers);
        WriteLog("Hooked eglSwapBuffers.");
    }

    const uintptr_t gameLib = aml ? aml->GetLib("libGTASA.so") : 0;
    if (gameLib) {
        g_findPlayerPed      = reinterpret_cast<FindPlayerPedFn>(aml->GetSym(gameLib, "_Z13FindPlayerPedi"));
        g_findPlayerCoors    = reinterpret_cast<FindPlayerCoorsFn>(aml->GetSym(gameLib, "_Z15FindPlayerCoorsi"));
        g_worldAdd           = reinterpret_cast<CWorldAddRemoveFn>(aml->GetSym(gameLib, "_ZN6CWorld3AddEP7CEntity"));
        g_worldRemove        = reinterpret_cast<CWorldAddRemoveFn>(aml->GetSym(gameLib, "_ZN6CWorld6RemoveEP7CEntity"));
        g_findObjectsInRange = reinterpret_cast<FindObjectsInRangeFn>(aml->GetSym(gameLib, "_ZN6CWorld18FindObjectsInRangeERK7CVectorfbPssPP7CEntitybbbbb"));
        g_getPoolObj         = reinterpret_cast<GetPoolObjFn>(aml->GetSym(gameLib, "_ZN6CPools9GetObjectEi"));
        g_objectPoolPtr      = reinterpret_cast<RawPool**>(aml->GetSym(gameLib, "_ZN6CPools14ms_pObjectPoolE"));
        g_calcScreenCoors6   = reinterpret_cast<CalcScreenCoors6Fn>(aml->GetSym(gameLib, "_ZN7CSprite15CalcScreenCoorsERK7CVectorPS0_PfS3_bb"));
        g_calcScreenCoors4   = reinterpret_cast<CalcScreenCoors4Fn>(aml->GetSym(gameLib, "_ZN7CSprite15CalcScreenCoorsERK7CVectorPS0_PfS3_"));
        g_userPause          = reinterpret_cast<volatile uint8_t*>(aml->GetSym(gameLib, "_ZN6CTimer11m_UserPauseE"));
        g_codePause          = reinterpret_cast<volatile uint8_t*>(aml->GetSym(gameLib, "_ZN6CTimer11m_CodePauseE"));
        g_requestModel       = reinterpret_cast<RequestModelFn>(aml->GetSym(gameLib, "_ZN10CStreaming12RequestModelEii"));
        g_loadRequested      = reinterpret_cast<LoadRequestedFn>(aml->GetSym(gameLib, "_ZN10CStreaming22LoadAllRequestedModelsEb"));
        g_hasModelLoaded     = reinterpret_cast<HasModelLoadedFn>(aml->GetSym(gameLib, "_ZN10CStreaming14HasModelLoadedEi"));
        g_addPedModel        = reinterpret_cast<AddPedModelFn>(aml->GetSym(gameLib, "_ZN10CModelInfo11AddPedModelEi"));
        g_setModelColModel   = reinterpret_cast<SetModelColModelFn>(aml->GetSym(gameLib, "_ZN14CBaseModelInfo11SetColModelEP9CColModelb"));
        g_requestSpecialModel = reinterpret_cast<RequestSpecialModelFn>(aml->GetSym(gameLib, "_ZN10CStreaming19RequestSpecialModelEiPKci"));
        g_tempPedColModel    = reinterpret_cast<void*>(aml->GetSym(gameLib, "_ZN14CTempColModels15ms_colModelPed1E"));
        g_objectCreate1      = reinterpret_cast<ObjectCreate1Fn>(aml->GetSym(gameLib, "_ZN7CObject6CreateEi"));
        g_objectCreate2      = reinterpret_cast<ObjectCreate2Fn>(aml->GetSym(gameLib, "_ZN7CObject6CreateEib"));
        g_objectNew          = reinterpret_cast<ObjectNewFn>(aml->GetSym(gameLib, "_ZN7CObjectnwEm"));
        if (!g_objectNew) {
            g_objectNew      = reinterpret_cast<ObjectNewFn>(aml->GetSym(gameLib, "_ZN7CObjectnwEj"));
        }
        g_objectCtor2        = reinterpret_cast<ObjectCtor2Fn>(aml->GetSym(gameLib, "_ZN7CObjectC2Eib"));
        if (!g_objectCtor2) {
            g_objectCtor2    = reinterpret_cast<ObjectCtor2Fn>(aml->GetSym(gameLib, "_ZN7CObjectC1Eib"));
        }
        g_updateRwMatrix     = reinterpret_cast<EntityUpdateFn>(aml->GetSym(gameLib, "_ZN7CEntity14UpdateRwMatrixEv"));
        g_updateRwFrame      = reinterpret_cast<EntityUpdateFn>(aml->GetSym(gameLib, "_ZN7CEntity13UpdateRwFrameEv"));
        g_allocateMatrix     = reinterpret_cast<EntityUpdateFn>(aml->GetSym(gameLib, "_ZN10CPlaceable14AllocateMatrixEv"));
        g_getColModel        = reinterpret_cast<GetColModelFn>(aml->GetSym(gameLib, "_ZN7CEntity11GetColModelEv"));
        g_modelInfoPtrs      = reinterpret_cast<void**>(aml->GetSym(gameLib, "_ZN10CModelInfo16ms_modelInfoPtrsE"));

        g_state.hasObjectCreate  = HasObjectCreator();
        g_state.hasStreaming     = (g_requestModel != nullptr && g_loadRequested != nullptr);
        g_state.hasModelInfoPtrs = (g_modelInfoPtrs != nullptr);

        // Actor / Ped / Anim symbols (v0.7.0)
        g_pedPoolPtr        = reinterpret_cast<RawPool**>(aml->GetSym(gameLib, "_ZN6CPools11ms_pPedPoolE"));
        g_getPed            = reinterpret_cast<GetPoolObjFn>(aml->GetSym(gameLib, "_ZN6CPools6GetPedEi"));
        g_civPedNew         = reinterpret_cast<PedNewFn>(aml->GetSym(gameLib, "_ZN12CCivilianPednwEm"));
        if (!g_civPedNew) {
            g_civPedNew     = reinterpret_cast<PedNewFn>(aml->GetSym(gameLib, "_ZN12CCivilianPednwEj"));
        }
        g_civPedCtor        = reinterpret_cast<PedCtorFn>(aml->GetSym(gameLib, "_ZN12CCivilianPedC2E8ePedTypej"));
        if (!g_civPedCtor) {
            g_civPedCtor    = reinterpret_cast<PedCtorFn>(aml->GetSym(gameLib, "_ZN12CCivilianPedC1E8ePedTypej"));
        }
        g_popAddPed         = reinterpret_cast<PopAddPedFn>(aml->GetSym(gameLib, "_ZN11CPopulation6AddPedE8ePedTypejRK7CVectorb"));
        g_populationRemovePed = reinterpret_cast<PopulationRemovePedFn>(aml->GetSym(gameLib, "_ZN11CPopulation9RemovePedEP4CPed"));
        g_setPosn           = reinterpret_cast<SetPosnFn>(aml->GetSym(gameLib, "_ZN10CPlaceable7SetPosnEfff"));
        g_setHeading        = reinterpret_cast<SetHeadingFn>(aml->GetSym(gameLib, "_ZN10CPlaceable10SetHeadingEf"));
        g_setCharCreatedBy  = reinterpret_cast<SetCharCreatedByFn>(aml->GetSym(gameLib, "_ZN4CPed16SetCharCreatedByEh"));
        g_getBonePos        = reinterpret_cast<GetBonePosFn>(aml->GetSym(gameLib, "_ZN4CPed15GetBonePositionER5RwV3djb"));
        g_getAnimBlock      = reinterpret_cast<GetAnimBlockFn>(aml->GetSym(gameLib, "_ZN12CAnimManager17GetAnimationBlockEPKc"));
        g_getAnimBlockIdx   = reinterpret_cast<GetAnimBlockIdxFn>(aml->GetSym(gameLib, "_ZN12CAnimManager22GetAnimationBlockIndexEPKc"));
        g_getAnim           = reinterpret_cast<GetAnimFn>(aml->GetSym(gameLib, "_ZN12CAnimManager12GetAnimationEPKcPK10CAnimBlock"));
        g_uncompressAnim    = reinterpret_cast<UncompressAnimFn>(aml->GetSym(gameLib, "_ZN12CAnimManager19UncompressAnimationEP19CAnimBlendHierarchy"));
        g_addAnim           = reinterpret_cast<AddAnimFn>(aml->GetSym(gameLib, "_ZN12CAnimManager12AddAnimationEP7RpClumpP19CAnimBlendHierarchyi"));
        g_blendAnim         = reinterpret_cast<BlendAnimFn>(aml->GetSym(gameLib, "_ZN12CAnimManager14BlendAnimationEP7RpClumpP19CAnimBlendHierarchyif"));
        g_getClumpAnimAssociation = reinterpret_cast<GetClumpAnimAssociationFn>(aml->GetSym(gameLib, "_Z30RpAnimBlendClumpGetAssociationP7RpClumpbP19CAnimBlendHierarchy"));
        g_setAnimBlendTo = reinterpret_cast<SetAnimBlendToFn>(aml->GetSym(gameLib, "_ZN21CAnimBlendAssociation10SetBlendToEff"));
        g_animClumpIsInitialized = reinterpret_cast<AnimClumpIsInitializedFn>(aml->GetSym(gameLib, "_Z29RpAnimBlendClumpIsInitializedP7RpClump"));

        g_state.hasPedCreate = HasPedCreator();
        g_state.hasAnimApi   = (g_getAnimBlock != nullptr && g_getAnim != nullptr && (g_addAnim != nullptr || g_blendAnim != nullptr));
        WriteLog("SpecialPedSymbols: addPedModel=%p setColModel=%p pedCol=%p requestSpecial=%p.",
                 reinterpret_cast<void*>(g_addPedModel),
                 reinterpret_cast<void*>(g_setModelColModel),
                 g_tempPedColModel,
                 reinterpret_cast<void*>(g_requestSpecialModel));
        WriteLog("ActorSymbols: pedPool=%p getPed=%p civNew=%p civCtor=%p popAdd=%p popRemove=%p setPosn=%p setHdg=%p createdBy=%p bonePos=%p animBlk=%p animIdx=%p getAnim=%p addAnim=%p blendAnim=%p getAnimAssoc=%p setBlendTo=%p animClumpInit=%p",
                 reinterpret_cast<void*>(g_pedPoolPtr),
                 reinterpret_cast<void*>(g_getPed),
                 reinterpret_cast<void*>(g_civPedNew),
                 reinterpret_cast<void*>(g_civPedCtor),
                 reinterpret_cast<void*>(g_popAddPed),
                 reinterpret_cast<void*>(g_populationRemovePed),
                 reinterpret_cast<void*>(g_setPosn),
                 reinterpret_cast<void*>(g_setHeading),
                 reinterpret_cast<void*>(g_setCharCreatedBy),
                 reinterpret_cast<void*>(g_getBonePos),
                 reinterpret_cast<void*>(g_getAnimBlock),
                 reinterpret_cast<void*>(g_getAnimBlockIdx),
                 reinterpret_cast<void*>(g_getAnim),
                 reinterpret_cast<void*>(g_addAnim),
                 reinterpret_cast<void*>(g_blendAnim),
                 reinterpret_cast<void*>(g_getClumpAnimAssociation),
                 reinterpret_cast<void*>(g_setAnimBlendTo),
                 reinterpret_cast<void*>(g_animClumpIsInitialized));

        WriteLog("Symbols: player=%p coors=%p add=%p rem=%p range=%p getObj=%p objPool=%p proj6=%p proj4=%p uPause=%p cPause=%p",
                 reinterpret_cast<void*>(g_findPlayerPed),
                 reinterpret_cast<void*>(g_findPlayerCoors),
                 reinterpret_cast<void*>(g_worldAdd),
                 reinterpret_cast<void*>(g_worldRemove),
                 reinterpret_cast<void*>(g_findObjectsInRange),
                 reinterpret_cast<void*>(g_getPoolObj),
                 reinterpret_cast<void*>(g_objectPoolPtr),
                 reinterpret_cast<void*>(g_calcScreenCoors6),
                 reinterpret_cast<void*>(g_calcScreenCoors4),
                 const_cast<const uint8_t*>(g_userPause),
                 const_cast<const uint8_t*>(g_codePause));
        WriteLog("SpawnSymbols: create1=%p create2=%p opNew=%p ctor2=%p reqModel=%p loadReq=%p hasLoaded=%p modelInfo=%p updMat=%p updFrame=%p allocMat=%p",
                 reinterpret_cast<void*>(g_objectCreate1),
                 reinterpret_cast<void*>(g_objectCreate2),
                 reinterpret_cast<void*>(g_objectNew),
                 reinterpret_cast<void*>(g_objectCtor2),
                 reinterpret_cast<void*>(g_requestModel),
                 reinterpret_cast<void*>(g_loadRequested),
                 reinterpret_cast<void*>(g_hasModelLoaded),
                 reinterpret_cast<void*>(g_modelInfoPtrs),
                 reinterpret_cast<void*>(g_updateRwMatrix),
                 reinterpret_cast<void*>(g_updateRwFrame),
                 reinterpret_cast<void*>(g_allocateMatrix));

        const uintptr_t procAddr = aml->GetSym(gameLib, "_ZN5CGame7ProcessEv");
        if (procAddr) {
            aml->Hook(reinterpret_cast<void*>(procAddr), reinterpret_cast<void*>(&HookedGameProcess), &g_origGameProcess);
            WriteLog("Hooked CGame::Process().");
        }
        const uintptr_t touchAddr = aml->GetSym(gameLib, "_Z14AND_TouchEventiiii");
        if (touchAddr) {
            aml->Hook(reinterpret_cast<void*>(touchAddr), reinterpret_cast<void*>(&HookedAndTouchEvent), &g_origTouchEvent);
            WriteLog("Hooked AND_TouchEvent.");
        }
    } else {
        WriteLog("WARN: libGTASA.so not found.");
    }
}
#endif