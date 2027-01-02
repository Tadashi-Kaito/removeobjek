#include "actor_system.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace damz::rmobj {
namespace {

constexpr uint64_t kEntityUsesCollisionMask = 1ULL << 0;
constexpr uint64_t kEntityVisibleMask       = 1ULL << 7;

using CreateRwObjectFn = void (*)(void*);

struct RawPool {
    uint8_t* objects;
    uint8_t* byteMap;
    int32_t size;
    int32_t firstFree;
};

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

static ActorEngineDeps g_deps {};

#define g_state (*g_deps.state)
#define g_stateMutex (*g_deps.stateMutex)
#define WriteLog g_deps.writeLog
#define NowMs g_deps.nowMs
#define ReadEntityInfoSafe g_deps.readEntityInfoSafe
#define IsModelLoadedInGameInfo g_deps.isModelLoadedInGameInfo
#define CollectLiveObjectPool g_deps.collectLiveObjectPool
#define IsTrackedEntityLive g_deps.isTrackedEntityLive
#define HasObjectCreator g_deps.hasObjectCreator
#define CreateObjectCompat g_deps.createObjectCompat
#define ApplyEntityTransformOnGameThread g_deps.applyEntityTransform
#define DespawnEntityOnGameThread g_deps.despawnEntity

#define g_modelInfoPtrs g_deps.modelInfoPtrs
#define g_pedPoolPtr (reinterpret_cast<RawPool**>(g_deps.pedPoolPtrAddr))
#define g_getPed g_deps.getPed
#define g_civPedNew g_deps.civPedNew
#define g_civPedCtor g_deps.civPedCtor
#define g_popAddPed g_deps.popAddPed
#define g_populationRemovePed g_deps.populationRemovePed
#define g_worldAdd g_deps.worldAdd
#define g_requestModel g_deps.requestModel
#define g_requestSpecialChar g_deps.requestSpecialChar
#define g_hasSpecialCharLoaded g_deps.hasSpecialCharLoaded
#define g_setSpecialCharDeletable g_deps.setSpecialCharDeletable
#define g_loadRequested g_deps.loadRequested
#define g_hasModelLoaded g_deps.hasModelLoaded
#define g_updateRwMatrix g_deps.updateRwMatrix
#define g_updateRwFrame g_deps.updateRwFrame
#define g_allocateMatrix g_deps.allocateMatrix
#define g_setPosn g_deps.setPosn
#define g_setHeading g_deps.setHeading
#define g_pedSetHeading g_deps.pedSetHeading
#define g_pedSetAimRot g_deps.pedSetAimRot
#define g_setCharCreatedBy g_deps.setCharCreatedBy
#define g_getBonePos g_deps.getBonePos
#define g_getAnimBlock g_deps.getAnimBlock
#define g_getAnimBlockIdx g_deps.getAnimBlockIdx
#define g_getAnim g_deps.getAnim
#define g_uncompressAnim g_deps.uncompressAnim
#define g_addAnim g_deps.addAnim
#define g_blendAnim g_deps.blendAnim
#define g_removeAllAnims g_deps.removeAllAnims

} // namespace

void InitActorSystem(const ActorEngineDeps& deps) {
    g_deps = deps;
}

// ============================================================
// ACTOR RUNTIME SYSTEM (v0.7.0)
// ============================================================
constexpr int32_t kSpecialCharBaseModelId = 290;
constexpr int32_t kSpecialCharSlotCount   = 10;

struct SpecialCharSlot {
    std::string name;
    int32_t refCount = 0;
};
static SpecialCharSlot g_specialSlots[kSpecialCharSlotCount] {};

static int32_t FindOrReserveSpecialSlot(const std::string& specialName, bool* outReused = nullptr) {
    if (outReused) *outReused = false;
    if (specialName.empty()) return -1;
    // Reuse slot already holding this exact special actor name.
    for (int32_t i = 0; i < kSpecialCharSlotCount; ++i) {
        if (g_specialSlots[i].name == specialName) {
            if (outReused) *outReused = true;
            return i;
        }
    }
    // Otherwise pick an unused slot.
    for (int32_t i = 0; i < kSpecialCharSlotCount; ++i) {
        if (g_specialSlots[i].refCount <= 0) {
            return i;
        }
    }
    return -1;
}

static void AcquireSpecialSlotRef(int32_t runtimeModelId, const std::string& specialName) {
    const int32_t slot = runtimeModelId - kSpecialCharBaseModelId;
    if (slot < 0 || slot >= kSpecialCharSlotCount || specialName.empty()) return;
    g_specialSlots[slot].name = specialName;
    g_specialSlots[slot].refCount++;
}

static void ReleaseSpecialSlotRef(int32_t runtimeModelId, const std::string& specialName) {
    const int32_t slot = runtimeModelId - kSpecialCharBaseModelId;
    if (slot < 0 || slot >= kSpecialCharSlotCount || specialName.empty()) return;
    if (g_specialSlots[slot].refCount > 0) {
        g_specialSlots[slot].refCount--;
    }
    if (g_specialSlots[slot].refCount == 0 && g_specialSlots[slot].name == specialName) {
        g_specialSlots[slot].name.clear();
        if (g_setSpecialCharDeletable) {
            g_setSpecialCharDeletable(slot);
        }
    }
}

struct SpawnedActorEnt {
    void* ped = nullptr;
    int32_t modelId = 7;
    Vec3 lastPos {};
    std::string appliedAnimBlock;
    std::string appliedAnimName;
    int64_t animRetryMs = 0;
    int64_t animBlockReqMs = 0;
    int64_t respawnRetryMs = 0;
    int32_t respawnFailCount = 0;
    bool waitingForModel = false;
    void* heldEnt = nullptr;
    int32_t heldModelId = 0;
    Vec3 heldLastPos {};
    Vec3 heldLastRot {};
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

void EnqueueActorCmd(const ActorCmd& cmd) {
    std::lock_guard<std::mutex> lock(g_actorCmdMutex);
    if (cmd.type == ActorCmdType::Preview) {
        for (ActorCmd& existing : g_actorCmdQueue) {
            if (existing.type == ActorCmdType::Preview) {
                existing.data = cmd.data;
                return;
            }
        }
    }
    if (cmd.type == ActorCmdType::Transform || cmd.type == ActorCmdType::SetProp) {
        for (ActorCmd& existing : g_actorCmdQueue) {
            if (existing.type == cmd.type && existing.actorId == cmd.actorId) {
                existing.data = cmd.data;
                return;
            }
        }
    }
    if (g_actorCmdQueue.size() < 128) {
        g_actorCmdQueue.push_back(cmd);
    }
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

bool HasPedCreator() {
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

static float NormalizeAngleRad(float a) {
    constexpr float kPi = 3.14159265358979323846f;
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

static bool NeedsPedHeadingRepin(void* ped, float targetRotZDeg) {
    if (!ped || reinterpret_cast<uintptr_t>(ped) < 0x10000) return false;
    const uintptr_t base = reinterpret_cast<uintptr_t>(ped);
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    const float tgtRad = targetRotZDeg * kDegToRad;

    // Check both the saved placement heading and the actual matrix heading.
    const float placementRad = *reinterpret_cast<const float*>(base + 0x14);
    if (std::isfinite(placementRad) &&
        std::fabs(NormalizeAngleRad(tgtRad - placementRad)) > 0.03f) {
        return true;
    }

    auto** matSlot = reinterpret_cast<float**>(base + 0x18);
    // Retry the transform if the matrix is absent so ApplyPedTransform can allocate it.
    if (!matSlot || !*matSlot || reinterpret_cast<uintptr_t>(*matSlot) < 0x10000) {
        return true;
    }
    float* m = *matSlot;
    const float curRad = std::atan2(m[1], m[0]);
    return std::fabs(NormalizeAngleRad(tgtRad - curRad)) > 0.03f;
}

static void ApplyPedTransformOnGameThread(void* ped, const Vec3& pos, const Vec3& rotDeg) {
    if (!ped || reinterpret_cast<uintptr_t>(ped) < 0x10000) return;
    const uintptr_t base = reinterpret_cast<uintptr_t>(ped);
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    const float rad = rotDeg.z * kDegToRad;

    // Avoid resetting the ped position when only its heading needs to be corrected.
    int32_t curModel = 0;
    Vec3 curPos {};
    bool isBuilding = false;
    bool needPos = true;
    if (ReadEntityInfoSafe(ped, curModel, curPos, isBuilding)) {
        const float dx = curPos.x - pos.x;
        const float dy = curPos.y - pos.y;
        const float dz = curPos.z - pos.z;
        needPos = (dx * dx + dy * dy + dz * dz) > 0.0001f;
    }

    if (needPos && g_setPosn) {
        g_setPosn(ped, pos.x, pos.y, pos.z);
    }

    if (g_pedSetHeading) {
        g_pedSetHeading(ped, rad);
    }
    if (g_pedSetAimRot) {
        g_pedSetAimRot(ped, rad);
    }
    if (g_setHeading) {
        g_setHeading(ped, rad);
    }

    // Keep CPlaceable's saved placement heading synchronized with the matrix.
    *reinterpret_cast<float*>(base + 0x14) = rad;

    // Allocate CPlaceable::m_matrix when needed; without it the heading cannot be written.
    auto** matSlot = reinterpret_cast<float**>(base + 0x18);
    if (matSlot && (!*matSlot || reinterpret_cast<uintptr_t>(*matSlot) < 0x10000) && g_allocateMatrix) {
        g_allocateMatrix(ped);
    }

    // Write the heading matrix after the native setter so orientation is immediately visible.
    if (matSlot && *matSlot && reinterpret_cast<uintptr_t>(*matSlot) >= 0x10000) {
        float* m = *matSlot;
        const float c = std::cos(rad);
        const float s = std::sin(rad);
        m[0] = c;    m[1] = s;    m[2] = 0.0f; m[3] = 0.0f;
        m[4] = -s;   m[5] = c;    m[6] = 0.0f; m[7] = 0.0f;
        m[8] = 0.0f; m[9] = 0.0f; m[10] = 1.0f; m[11] = 0.0f;
        m[12] = pos.x;
        m[13] = pos.y;
        m[14] = pos.z;
        m[15] = 0.0f;
    }

    // Keep the RenderWare guard: never update a missing ped clump.
    void* rwObject = *reinterpret_cast<void**>(base + 0x20);
    if (rwObject && reinterpret_cast<uintptr_t>(rwObject) >= 0x10000) {
        if (g_updateRwMatrix) g_updateRwMatrix(ped);
        void* frame = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(rwObject) + 0x08);
        if (frame && reinterpret_cast<uintptr_t>(frame) >= 0x10000) {
            auto* rwMat = reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(frame) + 0x20);
            const float c = std::cos(rad);
            const float s = std::sin(rad);
            rwMat[0] = c;    rwMat[1] = s;    rwMat[2] = 0.0f;
            rwMat[4] = -s;   rwMat[5] = c;    rwMat[6] = 0.0f;
            rwMat[8] = 0.0f; rwMat[9] = 0.0f; rwMat[10] = 1.0f;
        }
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
        ent.animRetryMs = 0;
        WriteLog("ActorAnim OK id=%llu %s/%s assoc=%p",
                 static_cast<unsigned long long>(ent.data.id),
                 ent.data.animBlock.c_str(), ent.data.animName.c_str(), assoc);
        return true;
    }
    ent.animRetryMs = nowMs + 800;
    return false;
}

static bool ResetActorAnimToIdleOnGameThread(SpawnedActorEnt& ent) {
    if (!ent.ped || !g_getAnimBlock || !g_getAnim || (!g_blendAnim && !g_addAnim)) return false;
    const uintptr_t base = reinterpret_cast<uintptr_t>(ent.ped);
    void* clump = *reinterpret_cast<void**>(base + 0x20);
    if (!clump || reinterpret_cast<uintptr_t>(clump) < 0x10000) return false;
    void* block = g_getAnimBlock("ped");
    if (!block) return false;
    void* hier = g_getAnim("IDLE_stance", block);
    if (!hier) return false;
    if (g_uncompressAnim) g_uncompressAnim(hier);
    const int flags = 0x02 | 0x04; // LOOP | UPDATE_SPEED
    void* assoc = g_blendAnim ? g_blendAnim(clump, hier, flags, 8.0f)
                              : g_addAnim(clump, hier, flags);
    if (assoc) {
        WriteLog("ActorAnim reset to IDLE_stance id=%llu assoc=%p",
                 static_cast<unsigned long long>(ent.data.id), assoc);
        return true;
    }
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
                                             bool objPoolValid,
                                             std::string* outStatus = nullptr) {
    if (ent.data.heldModelId <= 0) {
        DespawnActorHeldProp(ent, liveObjPool, objPoolValid);
        return;
    }
    if (!ent.ped) return;

    // Resolve the hand bone before creating/adding the prop to the world.
    Vec3 handPos = ent.data.pos;
    bool gotBone = false;
    if (g_getBonePos) {
        const uint32_t boneId = (ent.data.heldHand == 1) ? 35U : 25U;
        Vec3 boneOut = ent.data.pos;
        g_getBonePos(ent.ped, boneOut, boneId, false);
        if (std::isfinite(boneOut.x) && std::isfinite(boneOut.y) && std::isfinite(boneOut.z)) {
            const float bx = boneOut.x - ent.data.pos.x;
            const float by = boneOut.y - ent.data.pos.y;
            const float bz = boneOut.z - ent.data.pos.z;
            if ((bx * bx + by * by + bz * bz) < 25.0f) {
                handPos = boneOut;
                gotBone = true;
            }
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

    const float ox = ent.data.heldOffset.x;
    const float oy = ent.data.heldOffset.y;
    const float oz = ent.data.heldOffset.z;
    const Vec3 finalPos {
        handPos.x + ox * ch - oy * sh,
        handPos.y + ox * sh + oy * ch,
        handPos.z + oz
    };
    const Vec3 finalRot {
        ent.data.heldRot.x,
        ent.data.heldRot.y,
        ent.data.rot.z + ent.data.heldRot.z
    };
    const Vec3 oneScale { 1.0f, 1.0f, 1.0f };

    const bool needRespawn =
        !ent.heldEnt ||
        ent.heldModelId != ent.data.heldModelId ||
        !IsTrackedEntityLive(ent.heldEnt, ent.heldModelId, ent.heldLastPos, liveObjPool, objPoolValid);

    if (needRespawn) {
        DespawnActorHeldProp(ent, liveObjPool, objPoolValid);
        if (!HasObjectCreator() || !g_worldAdd) {
            if (outStatus) *outStatus = "Simbol buat objek pegangan belum tersedia.";
            return;
        }
        if (ent.data.heldModelId <= 0 || ent.data.heldModelId >= 26000 ||
            !IsModelLoadedInGameInfo(ent.data.heldModelId)) {
            WriteLog("HeldProp blocked: model info missing ID %d", ent.data.heldModelId);
            if (outStatus) *outStatus = "ID " + std::to_string(ent.data.heldModelId) +
                                       " (SA-MP) belum terdaftar di game ini.";
            return;
        }
        if (g_requestModel && g_loadRequested) {
            const bool loaded = (g_hasModelLoaded != nullptr) ? g_hasModelLoaded(ent.data.heldModelId) : false;
            if (!loaded) {
                g_requestModel(ent.data.heldModelId, 2);
                g_loadRequested(false);
            }
        }

        void* obj = CreateObjectCompat(ent.data.heldModelId);
        if (!obj || reinterpret_cast<uintptr_t>(obj) < 0x10000) {
            WriteLog("HeldProp create failed ID %d", ent.data.heldModelId);
            if (outStatus) *outStatus = "Gagal buat objek pegangan ID " +
                                       std::to_string(ent.data.heldModelId);
            return;
        }

        const uintptr_t obase = reinterpret_cast<uintptr_t>(obj);
        auto** ovt = *reinterpret_cast<void***>(obj);
        auto* rwObj = reinterpret_cast<void**>(obase + 0x20);
        auto* eFlags = reinterpret_cast<uint64_t*>(obase + 0x28);
        if (eFlags) {
            *eFlags |= kEntityVisibleMask;
            *eFlags &= ~kEntityUsesCollisionMask;
        }
        if (rwObj && !*rwObj && ovt && ovt[8]) {
            reinterpret_cast<CreateRwObjectFn>(ovt[8])(obj);
        }

        // Set the final hand transform before CWorld::Add to register its proper sector.
        ApplyEntityTransformOnGameThread(obj, finalPos, finalRot, oneScale, false);
        g_worldAdd(obj);
        ent.heldEnt = obj;
        ent.heldModelId = ent.data.heldModelId;
        ent.heldLastPos = finalPos;
        ent.heldLastRot = finalRot;

        const bool hasRw = (rwObj && *rwObj != nullptr);
        WriteLog("HeldProp OK id=%llu model=%d ent=%p rw=%p bone=%d",
                 static_cast<unsigned long long>(ent.data.id),
                 ent.data.heldModelId, obj, rwObj ? *rwObj : nullptr, gotBone ? 1 : 0);
        if (outStatus) {
            *outStatus = hasRw ? ("Pegang OK: " + ent.data.heldName)
                               : ("Objek ID " + std::to_string(ent.data.heldModelId) +
                                  " dibuat, tapi mesh 3D kosong.");
        }
        return;
    }

    const float dpx = finalPos.x - ent.heldLastPos.x;
    const float dpy = finalPos.y - ent.heldLastPos.y;
    const float dpz = finalPos.z - ent.heldLastPos.z;
    const float drx = std::fabs(finalRot.x - ent.heldLastRot.x);
    const float dry = std::fabs(finalRot.y - ent.heldLastRot.y);
    const float drz = std::fabs(finalRot.z - ent.heldLastRot.z);
    const bool changed = (dpx * dpx + dpy * dpy + dpz * dpz > 0.000001f) ||
                         (drx > 0.05f || dry > 0.05f || drz > 0.05f);
    if (changed) {
        ApplyEntityTransformOnGameThread(ent.heldEnt, finalPos, finalRot, oneScale, true);
        ent.heldLastPos = finalPos;
        ent.heldLastRot = finalRot;
    }
}

static void* SpawnPedOnGameThread(const PlacedActor& actor,
                                  std::string& outStatus,
                                  bool* outWaitingForModel = nullptr,
                                  int32_t* outRuntimeModelId = nullptr) {
    if (outWaitingForModel) *outWaitingForModel = false;
    if (outRuntimeModelId) *outRuntimeModelId = actor.modelId;
    if (!HasPedCreator()) {
        outStatus = "Simbol spawn aktor belum tersedia.";
        return nullptr;
    }

    const bool isSpecial = (actor.gender == ActorGender::Special) || !actor.specialName.empty();
    int32_t runtimeModelId = actor.modelId;
    int32_t specialSlot = -1;

    if (isSpecial) {
        if (actor.specialName.empty()) {
            outStatus = "Nama karakter spesial kosong.";
            return nullptr;
        }
        if (!g_requestSpecialChar) {
            outStatus = "Simbol RequestSpecialChar belum tersedia di versi GTA SA ini.";
            WriteLog("SpawnPed special blocked: RequestSpecialChar missing for '%s'.", actor.specialName.c_str());
            return nullptr;
        }
        bool reusedSlot = false;
        specialSlot = FindOrReserveSpecialSlot(actor.specialName, &reusedSlot);
        if (specialSlot < 0) {
            outStatus = "Slot karakter spesial penuh (maks 10 karakter unik aktif).";
            return nullptr;
        }
        runtimeModelId = kSpecialCharBaseModelId + specialSlot;
        if (outRuntimeModelId) *outRuntimeModelId = runtimeModelId;

        void* modelInfo = nullptr;
        uint8_t modelType = 0xFF;
        void* modelRwObject = GetPedModelRwObject(runtimeModelId, &modelInfo, &modelType);
        const bool specialReady = (!g_hasSpecialCharLoaded || g_hasSpecialCharLoaded(specialSlot));

        if (!reusedSlot || !modelRwObject || !specialReady) {
            if (!reusedSlot && !g_specialSlots[specialSlot].name.empty() && g_specialSlots[specialSlot].name != actor.specialName) {
                if (g_setSpecialCharDeletable) {
                    g_setSpecialCharDeletable(specialSlot);
                }
            }
            g_specialSlots[specialSlot].name = actor.specialName;
            g_requestSpecialChar(specialSlot, actor.specialName.c_str(), 2); // STRFLAG_DONTDELETE
            if (g_loadRequested) g_loadRequested(false);
            modelRwObject = GetPedModelRwObject(runtimeModelId, &modelInfo, &modelType);
        }
        const bool specialReadyAfter = (!g_hasSpecialCharLoaded || g_hasSpecialCharLoaded(specialSlot));
        if (!modelInfo || modelType != 7) {
            outStatus = "Slot spesial ID " + std::to_string(runtimeModelId) + " belum siap (" + actor.specialName + ").";
            WriteLog("SpawnPed special blocked: slot=%d model=%d name='%s' info=%p type=%u.",
                     specialSlot, runtimeModelId, actor.specialName.c_str(), modelInfo, static_cast<unsigned>(modelType));
            return nullptr;
        }
        if (!modelRwObject || !specialReadyAfter) {
            if (outWaitingForModel) *outWaitingForModel = true;
            outStatus = "Memuat karakter spesial: " + actor.name + "...";
            WriteLog("SpawnPed special deferred: slot=%d model=%d name='%s' rw=%p ready=%d.",
                     specialSlot, runtimeModelId, actor.specialName.c_str(), modelRwObject, specialReadyAfter ? 1 : 0);
            return nullptr;
        }
        WriteLog("SpawnPed special preflight passed: slot=%d model=%d name='%s' info=%p rw=%p.",
                 specialSlot, runtimeModelId, actor.specialName.c_str(), modelInfo, modelRwObject);
    } else {
        if (actor.modelId <= 0 || actor.modelId > 312) {
            outStatus = "ID skin aktor tidak valid: " + std::to_string(actor.modelId);
            return nullptr;
        }
        if (actor.modelId == 1 || actor.modelId == 2) {
            outStatus = "Skin ID " + std::to_string(actor.modelId) + " lama (Truth/Maccer) silakan spawn ulang dari tab SPESIAL.";
            WriteLog("SpawnPed blocked legacy special cutscene actor id=%d to prevent FC.", actor.modelId);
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
    }

    const int pedType = (actor.gender == ActorGender::Female) ? 5 : 4; // CIVFEMALE : CIVMALE
    void* ped = nullptr;
    if (g_popAddPed) {
        // Primary path: GTA SA's own safe factory (handles pool stride, AI init, and CWorld::Add cleanly).
        ped = g_popAddPed(pedType, static_cast<uint32_t>(runtimeModelId), actor.pos, false);
    } else if (g_civPedNew && g_civPedCtor) {
        ped = g_civPedNew(0x900);
        if (ped) {
            g_civPedCtor(ped, pedType, static_cast<uint32_t>(runtimeModelId));
            if (g_worldAdd) g_worldAdd(ped);
        }
    }

    if (!ped || reinterpret_cast<uintptr_t>(ped) < 0x10000) {
        WriteLog("SpawnPed failed for model ID %d (special='%s').", runtimeModelId, actor.specialName.c_str());
        outStatus = isSpecial ? ("Gagal spawn spesial: " + actor.name + ".")
                              : ("Gagal spawn aktor ID " + std::to_string(runtimeModelId) + ".");
        return nullptr;
    }

    // Defensive postcondition: every live CPed must own its RenderWare clump.
    // If the factory returned a partial entity, remove it through the engine API.
    void* pedRwObject = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(ped) + 0x20);
    if (!pedRwObject || reinterpret_cast<uintptr_t>(pedRwObject) < 0x10000) {
        WriteLog("SpawnPed rejected partial ped: model=%d ped=%p rw=%p.", runtimeModelId, ped, pedRwObject);
        if (g_populationRemovePed) g_populationRemovePed(ped);
        outStatus = "Model aktor ID " + std::to_string(runtimeModelId) + " belum memiliki clump.";
        return nullptr;
    }
    if (isSpecial) {
        AcquireSpecialSlotRef(runtimeModelId, actor.specialName);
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

void ProcessActorCommandsOnGameThread() {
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
                    ReleaseSpecialSlotRef(g_previewActor.modelId, g_previewActor.data.specialName);
                }
                g_previewActor = {};
                bool waitingForModel = false;
                int32_t rtModelId = cmd.data.modelId;
                void* ped = SpawnPedOnGameThread(cmd.data, status, &waitingForModel, &rtModelId);
                if (ped) {
                    g_previewActor.ped = ped;
                    g_previewActor.modelId = rtModelId;
                    g_previewActor.lastPos = cmd.data.pos;
                    g_previewActor.data = cmd.data;
                    livePedPool.insert(ped);
                    SetActorStatus(!cmd.data.specialName.empty()
                        ? ("Preview: " + cmd.data.name + " [" + cmd.data.specialName + "]")
                        : ("Preview: " + cmd.data.name + " (ID " + std::to_string(rtModelId) + ")"));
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
                    ReleaseSpecialSlotRef(itOld->second.modelId, itOld->second.data.specialName);
                    g_spawnedActors.erase(itOld);
                }
                SpawnedActorEnt ent;
                const bool matchesPreview = g_previewActor.ped &&
                    (!cmd.data.specialName.empty()
                        ? (g_previewActor.data.specialName == cmd.data.specialName)
                        : (g_previewActor.data.specialName.empty() && g_previewActor.modelId == cmd.data.modelId));
                if (matchesPreview) {
                    ent = std::move(g_previewActor);
                    g_previewActor = {};
                    ent.data = cmd.data;
                    ent.respawnFailCount = 0;
                    ent.respawnRetryMs = 0;
                    ApplyPedTransformOnGameThread(ent.ped, cmd.data.pos, cmd.data.rot);
                    g_spawnedActors[cmd.actorId] = std::move(ent);
                    SetActorStatus(!cmd.data.specialName.empty()
                        ? ("Aktor dipilih: " + cmd.data.name + " [" + cmd.data.specialName + "]")
                        : ("Aktor dipilih: " + cmd.data.name + " (ID " + std::to_string(ent.modelId) + ")"));
                } else {
                    if (g_previewActor.ped) {
                        DespawnPedOnGameThread(g_previewActor.ped, g_previewActor.modelId, &livePedPool, pedPoolValid);
                        ReleaseSpecialSlotRef(g_previewActor.modelId, g_previewActor.data.specialName);
                    }
                    g_previewActor = {};
                    bool waitingForModel = false;
                    int32_t rtModelId = cmd.data.modelId;
                    void* ped = SpawnPedOnGameThread(cmd.data, status, &waitingForModel, &rtModelId);
                    ent.modelId = rtModelId;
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
                    ReleaseSpecialSlotRef(g_previewActor.modelId, g_previewActor.data.specialName);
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
                    ReleaseSpecialSlotRef(itOld->second.modelId, itOld->second.data.specialName);
                    g_spawnedActors.erase(itOld);
                }
                bool waitingForModel = false;
                int32_t rtModelId = cmd.data.modelId;
                void* ped = SpawnPedOnGameThread(cmd.data, status, &waitingForModel, &rtModelId);
                SpawnedActorEnt ent;
                ent.modelId = rtModelId;
                ent.lastPos = cmd.data.pos;
                ent.data = cmd.data;
                if (ped) {
                    ent.ped = ped;
                    livePedPool.insert(ped);
                    if (!ent.data.animBlock.empty() && !ent.data.animName.empty()) {
                        // Defer applying animation slightly after spawn so CPed's initial
                        // idle task / RpClump hierarchy does not overwrite it on frame 0.
                        ent.appliedAnimBlock.clear();
                        ent.appliedAnimName.clear();
                        ent.animRetryMs = now + 450;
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
                    it->second.data.animBlock.clear();
                    it->second.data.animName.clear();
                    it->second.data.animLabel.clear();
                    it->second.appliedAnimBlock.clear();
                    it->second.appliedAnimName.clear();
                    if (IsTrackedPedLive(it->second.ped, it->second.modelId, &livePedPool, pedPoolValid)) {
                        const bool ok = ResetActorAnimToIdleOnGameThread(it->second);
                        SetActorStatus(ok ? "Anim dihentikan (kembali ke idle)." : "Anim dibersihkan.");
                    } else {
                        SetActorStatus("Anim dihentikan.");
                    }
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
                        std::string propStatus;
                        UpdateActorHeldPropOnGameThread(it->second, &liveObjPool, objPoolValid, &propStatus);
                        SetActorStatus(propStatus.empty() ? ("Pegang: " + cmd.data.heldName) : propStatus);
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
                    ReleaseSpecialSlotRef(it->second.modelId, it->second.data.specialName);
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

void MaintainActiveActorsOnGameThread(const Vec3& playerPos, int64_t nowMs) {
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
        int32_t rtModelId = g_pendingPreviewData.modelId;
        void* ped = SpawnPedOnGameThread(g_pendingPreviewData, status, &waitingForModel, &rtModelId);
        if (ped) {
            g_previewActor.ped = ped;
            g_previewActor.modelId = rtModelId;
            g_previewActor.lastPos = g_pendingPreviewData.pos;
            g_previewActor.data = g_pendingPreviewData;
            g_pendingPreview = false;
            livePedPool.insert(ped);
            SetActorStatus(!g_pendingPreviewData.specialName.empty()
                ? ("Preview: " + g_pendingPreviewData.name + " [" + g_pendingPreviewData.specialName + "]")
                : ("Preview: " + g_pendingPreviewData.name + " (ID " + std::to_string(rtModelId) + ")"));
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
                int32_t rtModelId = ent.data.modelId;
                void* ped = SpawnPedOnGameThread(ent.data, waitStatus, &stillWaitingForModel, &rtModelId);
                if (ped) {
                    ent.ped = ped;
                    ent.modelId = rtModelId;
                    ent.waitingForModel = false;
                    ent.respawnFailCount = 0;
                    ent.respawnRetryMs = 0;
                    ent.appliedAnimBlock.clear();
                    ent.appliedAnimName.clear();
                    livePedPool.insert(ped);
                    if (!ent.data.animBlock.empty() && !ent.data.animName.empty()) {
                        ent.appliedAnimBlock.clear();
                        ent.appliedAnimName.clear();
                        ent.animRetryMs = nowMs + 450;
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
                ReleaseSpecialSlotRef(ent.modelId, ent.data.specialName);
                int32_t rtModelId = ent.data.modelId;
                void* ped = SpawnPedOnGameThread(ent.data, dummy, nullptr, &rtModelId);
                if (ped) {
                    ent.ped = ped;
                    ent.modelId = rtModelId;
                    ent.respawnFailCount = 0;
                    ent.respawnRetryMs = 0;
                    ent.appliedAnimBlock.clear();
                    ent.appliedAnimName.clear();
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

        // Re-pin both position and heading; ped AI can overwrite the saved heading.
        bool needRepin = NeedsPedHeadingRepin(ent.ped, ent.data.rot.z);
        if (!needRepin) {
            int32_t curModel = 0;
            Vec3 curPos {};
            bool isBld = false;
            if (ReadEntityInfoSafe(ent.ped, curModel, curPos, isBld)) {
                const float mx = curPos.x - ent.data.pos.x;
                const float my = curPos.y - ent.data.pos.y;
                const float mz = curPos.z - ent.data.pos.z;
                needRepin = (mx * mx + my * my + mz * mz > 0.04f);
            }
        }
        if (needRepin) {
            ApplyPedTransformOnGameThread(ent.ped, ent.data.pos, ent.data.rot);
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


void PinActiveActorHeadingsEveryFrame() {
    if (g_spawnedActors.empty() && !g_previewActor.ped) return;
    auto pinOne = [](void* ped, const Vec3& pos, const Vec3& rotDeg) {
        if (!ped || reinterpret_cast<uintptr_t>(ped) < 0x10000) return;
        const uintptr_t base = reinterpret_cast<uintptr_t>(ped);
        void* rwObject = *reinterpret_cast<void**>(base + 0x20);
        if (!rwObject || reinterpret_cast<uintptr_t>(rwObject) < 0x10000) return;
        constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
        const float rad = rotDeg.z * kDegToRad;
        if (g_pedSetHeading) g_pedSetHeading(ped, rad);
        if (g_pedSetAimRot) g_pedSetAimRot(ped, rad);
        if (g_setHeading) g_setHeading(ped, rad);
        *reinterpret_cast<float*>(base + 0x14) = rad;
        auto** matSlot = reinterpret_cast<float**>(base + 0x18);
        if (matSlot && *matSlot && reinterpret_cast<uintptr_t>(*matSlot) >= 0x10000) {
            float* m = *matSlot;
            const float c = std::cos(rad);
            const float s = std::sin(rad);
            m[0] = c;    m[1] = s;    m[2] = 0.0f; m[3] = 0.0f;
            m[4] = -s;   m[5] = c;    m[6] = 0.0f; m[7] = 0.0f;
            m[8] = 0.0f; m[9] = 0.0f; m[10] = 1.0f; m[11] = 0.0f;
            m[12] = pos.x; m[13] = pos.y; m[14] = pos.z; m[15] = 0.0f;
        }
        if (g_updateRwMatrix) g_updateRwMatrix(ped);
        void* frame = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(rwObject) + 0x08);
        if (frame && reinterpret_cast<uintptr_t>(frame) >= 0x10000) {
            auto* rwMat = reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(frame) + 0x20);
            const float c = std::cos(rad);
            const float s = std::sin(rad);
            rwMat[0] = c;    rwMat[1] = s;    rwMat[2] = 0.0f;
            rwMat[4] = -s;   rwMat[5] = c;    rwMat[6] = 0.0f;
            rwMat[8] = 0.0f; rwMat[9] = 0.0f; rwMat[10] = 1.0f;
        }
        if (g_updateRwFrame) g_updateRwFrame(ped);
    };
    if (g_previewActor.ped) {
        pinOne(g_previewActor.ped, g_previewActor.data.pos, g_previewActor.data.rot);
    }
    for (auto& kv : g_spawnedActors) {
        SpawnedActorEnt& ent = kv.second;
        if (!ent.waitingForModel && ent.ped) {
            pinOne(ent.ped, ent.data.pos, ent.data.rot);
        }
    }
}

} // namespace damz::rmobj
