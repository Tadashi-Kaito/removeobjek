#include "remove_state.h"
#include "remove_storage.h"
#include "remove_ui.h"

#include <algorithm>
#include <android/log.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <dlfcn.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <mutex>
#include <sys/stat.h>
#include <unordered_set>
#include <vector>

#if DAMZ_HAS_AML
#include <mod/amlmod.h>
MYMOD(net.damz.removeobject64, DamzRemoveObject, 0.3.1, DamzMods)
#endif

#if DAMZ_HAS_IMGUI
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#endif

#define LOG_TAG "DamzRemoveObject"

namespace damz::rmobj {
namespace {

constexpr const char* kDataRootPrimary  = "/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/DamzMods/RemoveObject";
constexpr const char* kDataRootFallback = "/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/DamzMods/RemoveObject";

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
    EnsureDir("/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/DamzMods");
    EnsureDir(g_state.dataRoot);

    struct stat st {};
    if (stat(g_state.dataRoot.c_str(), &st) != 0) {
        g_state.dataRoot = kDataRootFallback;
        EnsureDir("/storage/emulated/0/Android_unprotected/data/com.rockstargames.gtasa/files/DamzMods");
        EnsureDir(g_state.dataRoot);
    }
    g_logPath = g_state.dataRoot + "/DamzRemoveObject.log";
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

static void RemoveEntityByRuleOnGameThread(void* ent, uint64_t ruleId) {
    if (!ent || !g_worldRemove) return;
    if (g_removedPtrs.find(ent) != g_removedPtrs.end()) return;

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
        void* buf[128] = {};
        short count = 0;
        // Include Buildings (houses, trees, walls, fences), Objects (props), and Dummies
        g_findObjectsInRange(center, radius, false, &count, 128, buf, true, false, false, true, true);
        if (count > 0) {
            const int n = std::min<int>(count, 128);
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

static void ApplyAllRulesOnGameThread() {
    if (!g_worldRemove) return;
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
        RemoveRule r;
        r.id = g_state.nextRuleId++;
        r.modelId = g_state.inputModelId;
        r.pos = g_state.inputPos;
        r.radius = g_state.inputRadius;
        r.label = g_state.inputLabel;
        r.enabled = true;
        g_state.rules.push_back(r);

        std::string err;
        if (SaveRulesAtomic(g_state.dataRoot, g_state.rules, &err)) {
            g_state.lastStatus = "Rule ID " + std::to_string(r.modelId) + " disimpan & diterapkan.";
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
        SaveRulesAtomic(g_state.dataRoot, g_state.rules, nullptr);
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
        SaveRulesAtomic(g_state.dataRoot, g_state.rules, nullptr);
        g_pendingRestoreRuleId.store(ruleId, std::memory_order_relaxed);
        g_state.lastStatus = "Rule dihapus.";
    };

    g_callbacks.onApplyAll = []() {
        g_pendingApplyAll.store(true, std::memory_order_relaxed);
        g_state.lastStatus = "Menerapkan ulang...";
    };

    g_callbacks.onSaveJson = []() {
        std::string err;
        if (SaveRulesAtomic(g_state.dataRoot, g_state.rules, &err)) {
            g_state.lastStatus = "Disimpan ke removed.json";
        } else {
            g_state.lastStatus = err;
        }
    };

    g_callbacks.onReloadJson = []() {
        std::string err;
        if (LoadRulesFromJson(g_state.dataRoot, g_state.rules, &g_state.nextRuleId, &err)) {
            g_state.lastStatus = "Reload sukses (" + std::to_string(g_state.rules.size()) + " rule)";
            g_pendingApplyAll.store(true, std::memory_order_relaxed);
        } else {
            g_state.lastStatus = err;
        }
    };

    g_callbacks.onClearAll = []() {
        g_state.rules.clear();
        SaveRulesAtomic(g_state.dataRoot, g_state.rules, nullptr);
        g_pendingRestoreRuleId.store(0xFFFFFFFFULL, std::memory_order_relaxed);
        g_state.lastStatus = "Semua rule dihapus.";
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
    if (g_pendingApplyAll.exchange(false, std::memory_order_relaxed) || autoDue) {
        g_lastAutoApplyMs.store(now, std::memory_order_relaxed);
        ApplyAllRulesOnGameThread();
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
            if (PointInRect(fx, fy, chip) || PointInRect(fx, fy, panel)) {
                g_fingerCaptured[fingerId] = true;
                if (g_uiFingerId == -1) {
                    g_uiFingerId = fingerId;
                    std::lock_guard<std::mutex> lock(g_touchMutex);
                    if (g_touchQueue.size() < 64) {
                        g_touchQueue.push_back(QueuedTouch{ 0, fx, fy });
                    }
                }
                // Swallow push inside UI so GTA SA never triggers look-behind or camera tap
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
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "DamzRemoveObject64 OnModPreLoad");
}

ON_MOD_LOAD() {
    using namespace damz::rmobj;
    InitDataDirectories();
    std::string loadErr;
    const bool loaded = LoadRulesFromJson(g_state.dataRoot, g_state.rules, &g_state.nextRuleId, &loadErr);
    SetupCallbacks();

    WriteLog("OnModLoad ready v0.3.1 (root=%s, loadedRules=%d, count=%zu).",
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
