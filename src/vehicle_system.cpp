#include "vehicle_system.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <dlfcn.h>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace damz::rmobj {
namespace {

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
static_assert(offsetof(BaseModelInfo64Layout, colModel) == 0x30,
              "Unexpected 64-bit CBaseModelInfo colModel offset");

struct SpawnedVehicleEnt {
    void* veh = nullptr;
    int32_t modelId = 411;
    bool waitingForModel = false;
    int64_t respawnRetryMs = 0;
    int32_t respawnFailCount = 0;
    PlacedVehicle data {};
};

static VehicleEngineDeps g_deps {};
static std::mutex g_vehCmdMutex;
static std::vector<VehicleCmd> g_vehCmdQueue;
static std::unordered_map<uint64_t, SpawnedVehicleEnt> g_spawnedVehicles;

static void SetVehicleStatus(const std::string& msg) {
    if (!g_deps.state || !g_deps.stateMutex) return;
    std::lock_guard<std::mutex> lock(*g_deps.stateMutex);
    g_deps.state->vehicleStatus = msg;
}

static bool CollectLiveVehiclePool(std::unordered_set<void*>& outLive) {
    outLive.clear();
    if (!g_deps.vehiclePoolPtrAddr || !g_deps.getVehicle) return false;
    RawPool* pool = *reinterpret_cast<RawPool**>(g_deps.vehiclePoolPtrAddr);
    if (!pool || !pool->byteMap || pool->size <= 0 || pool->size > 4096) return false;
    for (int32_t i = 0; i < pool->size; ++i) {
        if (pool->byteMap[i] & 0x80) continue; // free slot
        const int32_t handle = (i << 8) | static_cast<int32_t>(pool->byteMap[i]);
        void* v = g_deps.getVehicle(handle);
        if (v && reinterpret_cast<uintptr_t>(v) > 0x10000) {
            outLive.insert(v);
        }
    }
    return true;
}

static bool IsTrackedVehicleLive(void* veh,
                                 int32_t expectedModelId,
                                 const std::unordered_set<void*>* livePool,
                                 bool poolValid) {
    if (!veh || reinterpret_cast<uintptr_t>(veh) < 0x10000) return false;
    if (poolValid && livePool && livePool->find(veh) == livePool->end()) return false;
    // Android 2.10 ARM64 CEntity::m_nModelIndex is at offset +0x32 (uint16_t).
    const uint16_t curModel = *reinterpret_cast<const uint16_t*>(reinterpret_cast<uintptr_t>(veh) + 0x32);
    if (expectedModelId > 0 && curModel != expectedModelId) return false;
    return true;
}

static void* GetVehicleModelRwObject(int32_t modelId, void** outModelInfo, uint8_t* outModelType) {
    if (outModelInfo) *outModelInfo = nullptr;
    if (outModelType) *outModelType = 0xFF;
    if (!g_deps.modelInfoPtrs || modelId < 400 || modelId > 611) return nullptr;
    void* info = g_deps.modelInfoPtrs[modelId];
    if (!info || reinterpret_cast<uintptr_t>(info) < 0x10000) return nullptr;
    if (outModelInfo) *outModelInfo = info;
    if (outModelType) {
        using GetModelTypeFn = uint8_t (*)(void*);
        void** vtable = *reinterpret_cast<void***>(info);
        if (vtable && reinterpret_cast<uintptr_t>(vtable) > 0x10000) {
            // Android 2.10 CBaseModelInfo::GetModelType is virtual slot 5.
            GetModelTypeFn fn = reinterpret_cast<GetModelTypeFn>(vtable[5]);
            if (fn && reinterpret_cast<uintptr_t>(fn) > 0x10000) {
                *outModelType = fn(info);
            }
        }
    }
    const auto* layout = reinterpret_cast<const BaseModelInfo64Layout*>(info);
    return layout->rwObject;
}

using FindGroundZ3DFn = float (*)(float x, float y, float z, bool* outResult, void** outEntity);
using FindGroundZ2DFn = float (*)(float x, float y);
static bool g_groundSymResolved = false;
static FindGroundZ3DFn g_findGroundZ3D = nullptr;
static FindGroundZ2DFn g_findGroundZ2D = nullptr;

static void EnsureGroundZSymbols() {
    if (g_groundSymResolved) return;
    g_groundSymResolved = true;
    void* handle = dlopen("libGTASA.so", RTLD_NOLOAD);
    if (!handle) handle = dlopen("libGTASA.so", RTLD_LAZY);
    if (handle) {
        g_findGroundZ3D = reinterpret_cast<FindGroundZ3DFn>(
            dlsym(handle, "_ZN6CWorld22FindGroundZFor3DCoordEfffPbPP7CEntity"));
        g_findGroundZ2D = reinterpret_cast<FindGroundZ2DFn>(
            dlsym(handle, "_ZN6CWorld19FindGroundZForCoordEff"));
    }
    if (g_deps.writeLog) {
        g_deps.writeLog("VehicleGroundSymbols: z3d=%p z2d=%p",
                        reinterpret_cast<void*>(g_findGroundZ3D),
                        reinterpret_cast<void*>(g_findGroundZ2D));
    }
}

static float GetVehicleBaseHeightOffset(void* modelInfo, VehicleCategory cat) {
    if (modelInfo && reinterpret_cast<uintptr_t>(modelInfo) > 0x10000) {
        const auto* layout = reinterpret_cast<const BaseModelInfo64Layout*>(modelInfo);
        void* colModel = layout->colModel;
        if (colModel && reinterpret_cast<uintptr_t>(colModel) > 0x10000) {
            const float minZ = *reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(colModel) + 0x14 + 0x08);
            if (std::isfinite(minZ) && minZ < -0.1f && minZ > -5.0f) {
                return std::clamp(-minZ, 0.25f, 3.5f);
            }
        }
    }
    switch (cat) {
        case VehicleCategory::Motor:   return 0.62f;
        case VehicleCategory::Pesawat: return 1.25f;
        case VehicleCategory::Perahu:  return 0.45f;
        case VehicleCategory::Mobil:
        default:                       return 0.72f;
    }
}

static bool ComputeGroundedVehicleZ(const Vec3& pos, void* modelInfo, VehicleCategory cat, float& outZ) {
    EnsureGroundZSymbols();
    const float baseOffset = GetVehicleBaseHeightOffset(modelInfo, cat);
    if (g_findGroundZ3D) {
        bool found = false;
        void* hitEnt = nullptr;
        const float gz = g_findGroundZ3D(pos.x, pos.y, pos.z + 2.5f, &found, &hitEnt);
        if (found && std::isfinite(gz) && gz > -200.0f && gz < 5000.0f) {
            outZ = gz + baseOffset;
            return true;
        }
    }
    if (g_findGroundZ2D) {
        const float gz = g_findGroundZ2D(pos.x, pos.y);
        if (std::isfinite(gz) && gz > -200.0f && gz < 5000.0f) {
            outZ = gz + baseOffset;
            return true;
        }
    }
    return false;
}

static void SyncDraftVehicleZ(uint64_t vehicleId, float groundedZ) {
    if (!g_deps.state || !g_deps.stateMutex) return;
    std::lock_guard<std::mutex> lock(*g_deps.stateMutex);
    for (PlacedVehicle& v : g_deps.state->vehicles) {
        if (v.id == vehicleId) {
            v.pos.z = groundedZ;
            break;
        }
    }
    if (g_deps.state->draftVehicle.id == vehicleId) {
        g_deps.state->draftVehicle.pos.z = groundedZ;
    }
    if (g_deps.state->originalEditVehicle.id == vehicleId) {
        g_deps.state->originalEditVehicle.pos.z = groundedZ;
    }
}

static void* SpawnVehicleOnGameThread(const PlacedVehicle& vdata,
                                      std::string& outStatus,
                                      bool* outWaitingForModel = nullptr,
                                      Vec3* outOutPos = nullptr) {
    if (outWaitingForModel) *outWaitingForModel = false;
    if (!HasVehicleCreator()) {
        outStatus = "Simbol spawn kendaraan belum tersedia.";
        return nullptr;
    }
    if (vdata.modelId < 400 || vdata.modelId > 611) {
        outStatus = "ID kendaraan tidak valid: " + std::to_string(vdata.modelId);
        return nullptr;
    }

    void* modelInfo = nullptr;
    uint8_t modelType = 0xFF;
    void* rwObj = GetVehicleModelRwObject(vdata.modelId, &modelInfo, &modelType);
    if (!modelInfo) {
        outStatus = "Data model kendaraan ID " + std::to_string(vdata.modelId) + " tidak tersedia.";
        if (g_deps.writeLog) {
            g_deps.writeLog("SpawnVehicle blocked: model info missing id=%d.", vdata.modelId);
        }
        return nullptr;
    }
    if (modelType != 6) { // MI_TYPE_VEHICLE
        outStatus = "Model ID " + std::to_string(vdata.modelId) + " bukan tipe kendaraan.";
        if (g_deps.writeLog) {
            g_deps.writeLog("SpawnVehicle blocked: wrong model type id=%d type=%u expected=6.",
                            vdata.modelId, static_cast<unsigned>(modelType));
        }
        return nullptr;
    }
    if (!rwObj) {
        if (g_deps.requestModel) g_deps.requestModel(vdata.modelId, 2); // STRFLAG_DONTDELETE
        if (g_deps.loadRequested) g_deps.loadRequested(false);
        rwObj = GetVehicleModelRwObject(vdata.modelId, &modelInfo, &modelType);
    }
    if (!rwObj) {
        if (outWaitingForModel) *outWaitingForModel = true;
        outStatus = "Memuat kendaraan: " + vdata.name + "...";
        return nullptr;
    }

    Vec3 spawnPos = vdata.pos;
    float groundedZ = spawnPos.z;
    if (ComputeGroundedVehicleZ(spawnPos, modelInfo, vdata.category, groundedZ)) {
        spawnPos.z = groundedZ;
    } else {
        // Fallback: undo the +0.6m lift added by onSpawnVehicle so tires sit near ground
        spawnPos.z -= 0.6f;
    }

    void* veh = g_deps.createCarForScript(vdata.modelId, spawnPos, 0);
    if (!veh || reinterpret_cast<uintptr_t>(veh) < 0x10000) {
        outStatus = "Gagal spawn kendaraan: " + vdata.name;
        if (g_deps.writeLog) {
            g_deps.writeLog("SpawnVehicle failed: id=%d name='%s'.", vdata.modelId, vdata.name.c_str());
        }
        return nullptr;
    }

    if (g_deps.applyEntityTransform) {
        const Vec3 oneScale { 1.0f, 1.0f, 1.0f };
        g_deps.applyEntityTransform(veh, spawnPos, vdata.rot, oneScale, false);
    }
    if (outOutPos) *outOutPos = spawnPos;
    if (g_deps.writeLog) {
        g_deps.writeLog("SpawnVehicle ok: id=%d name='%s' ptr=%p pos=(%.2f,%.2f,%.2f) rotZ=%.1f.",
                        vdata.modelId, vdata.name.c_str(), veh,
                        spawnPos.x, spawnPos.y, spawnPos.z, vdata.rot.z);
    }
    outStatus = "Kendaraan siap: " + vdata.name + " (ID " + std::to_string(vdata.modelId) + ")";
    return veh;
}

static void DespawnVehicleOnGameThread(void* veh,
                                       int32_t expectedModelId,
                                       const std::unordered_set<void*>* livePool,
                                       bool poolValid) {
    if (!IsTrackedVehicleLive(veh, expectedModelId, livePool, poolValid)) {
        if (g_deps.writeLog) {
            g_deps.writeLog("DespawnVehicle skipped (not live): ptr=%p model=%d.", veh, expectedModelId);
        }
        return;
    }
    if (g_deps.worldRemove) {
        g_deps.worldRemove(veh);
    }
    if (g_deps.writeLog) {
        g_deps.writeLog("Removed vehicle ptr=%p model=%d.", veh, expectedModelId);
    }
}

} // namespace

void InitVehicleSystem(const VehicleEngineDeps& deps) {
    g_deps = deps;
}

bool HasVehicleCreator() {
    return g_deps.createCarForScript != nullptr;
}

void EnqueueVehicleCmd(const VehicleCmd& cmd) {
    std::lock_guard<std::mutex> lock(g_vehCmdMutex);
    if (cmd.type == VehicleCmdType::Transform) {
        for (auto it = g_vehCmdQueue.rbegin(); it != g_vehCmdQueue.rend(); ++it) {
            if (it->type == VehicleCmdType::Transform && it->vehicleId == cmd.vehicleId) {
                it->data = cmd.data;
                return;
            }
        }
    }
    g_vehCmdQueue.push_back(cmd);
}

void ProcessVehicleCommandsOnGameThread() {
    std::vector<VehicleCmd> cmds;
    {
        std::lock_guard<std::mutex> lock(g_vehCmdMutex);
        if (g_vehCmdQueue.empty()) return;
        cmds.swap(g_vehCmdQueue);
    }

    std::unordered_set<void*> livePool;
    const bool poolValid = CollectLiveVehiclePool(livePool);
    (void)poolValid;
    const int64_t now = g_deps.nowMs ? g_deps.nowMs() : 0;

    for (const VehicleCmd& cmd : cmds) {
        std::string status;
        switch (cmd.type) {
            case VehicleCmdType::Spawn: {
                auto itOld = g_spawnedVehicles.find(cmd.vehicleId);
                if (itOld != g_spawnedVehicles.end()) {
                    DespawnVehicleOnGameThread(itOld->second.veh, itOld->second.modelId, &livePool, poolValid);
                    g_spawnedVehicles.erase(itOld);
                }
                bool waiting = false;
                Vec3 actualPos = cmd.data.pos;
                void* veh = SpawnVehicleOnGameThread(cmd.data, status, &waiting, &actualPos);
                SpawnedVehicleEnt ent;
                ent.modelId = cmd.data.modelId;
                ent.data = cmd.data;
                ent.data.pos = actualPos;
                if (veh) {
                    ent.veh = veh;
                    livePool.insert(veh);
                    g_spawnedVehicles[cmd.vehicleId] = std::move(ent);
                    SyncDraftVehicleZ(cmd.vehicleId, actualPos.z);
                } else if (waiting) {
                    ent.waitingForModel = true;
                    ent.respawnRetryMs = now + 400;
                    g_spawnedVehicles[cmd.vehicleId] = std::move(ent);
                }
                if (!status.empty()) SetVehicleStatus(status);
                break;
            }
            case VehicleCmdType::Transform: {
                auto it = g_spawnedVehicles.find(cmd.vehicleId);
                if (it != g_spawnedVehicles.end()) {
                    const bool xyMoved = (std::fabs(cmd.data.pos.x - it->second.data.pos.x) > 0.001f) ||
                                         (std::fabs(cmd.data.pos.y - it->second.data.pos.y) > 0.001f);
                    const bool zMoved  = (std::fabs(cmd.data.pos.z - it->second.data.pos.z) > 0.001f);
                    Vec3 nextPos = cmd.data.pos;
                    if (xyMoved && !zMoved && g_deps.modelInfoPtrs
                        && it->second.modelId >= 400 && it->second.modelId <= 611) {
                        void* modelInfo = g_deps.modelInfoPtrs[it->second.modelId];
                        float gz = nextPos.z;
                        if (ComputeGroundedVehicleZ(nextPos, modelInfo, it->second.data.category, gz)) {
                            nextPos.z = gz;
                            SyncDraftVehicleZ(cmd.vehicleId, gz);
                        }
                    }
                    it->second.data.pos = nextPos;
                    it->second.data.rot = cmd.data.rot;
                    if (IsTrackedVehicleLive(it->second.veh, it->second.modelId, &livePool, poolValid)
                        && g_deps.applyEntityTransform) {
                        const Vec3 oneScale { 1.0f, 1.0f, 1.0f };
                        g_deps.applyEntityTransform(it->second.veh, nextPos, cmd.data.rot, oneScale, false);
                    }
                }
                break;
            }
            case VehicleCmdType::Despawn: {
                auto it = g_spawnedVehicles.find(cmd.vehicleId);
                if (it != g_spawnedVehicles.end()) {
                    DespawnVehicleOnGameThread(it->second.veh, it->second.modelId, &livePool, poolValid);
                    g_spawnedVehicles.erase(it);
                    SetVehicleStatus("Kendaraan dihapus.");
                }
                break;
            }
            default:
                break;
        }
    }
}

void MaintainActiveVehiclesOnGameThread(const Vec3& playerPos, int64_t nowMs) {
    (void)playerPos;
    if (g_spawnedVehicles.empty()) return;

    std::unordered_set<void*> livePool;
    const bool poolValid = CollectLiveVehiclePool(livePool);

    uint64_t editingVehicleId = 0;
    if (g_deps.state && g_deps.stateMutex) {
        std::lock_guard<std::mutex> lock(*g_deps.stateMutex);
        if (g_deps.state->vehicleView == VehicleView::Transform) {
            editingVehicleId = g_deps.state->draftVehicle.id;
        }
    }

    for (auto& kv : g_spawnedVehicles) {
        SpawnedVehicleEnt& ent = kv.second;

        // While editing position/rotation, pin vehicle every frame without CWorld remove/add
        // so it stays completely still (no gravity drop, suspension bounce, or pop-in motion).
        if (!ent.waitingForModel && kv.first == editingVehicleId) {
            if (IsTrackedVehicleLive(ent.veh, ent.modelId, &livePool, poolValid)
                && g_deps.applyEntityTransform) {
                const Vec3 oneScale { 1.0f, 1.0f, 1.0f };
                g_deps.applyEntityTransform(ent.veh, ent.data.pos, ent.data.rot, oneScale, false);
            }
            continue;
        }

        if (!ent.waitingForModel) continue;
        if (nowMs < ent.respawnRetryMs) continue;

        std::string status;
        bool stillWaiting = false;
        Vec3 actualPos = ent.data.pos;
        void* veh = SpawnVehicleOnGameThread(ent.data, status, &stillWaiting, &actualPos);
        if (veh) {
            ent.veh = veh;
            ent.data.pos = actualPos;
            ent.waitingForModel = false;
            ent.respawnFailCount = 0;
            ent.respawnRetryMs = 0;
            livePool.insert(veh);
            SyncDraftVehicleZ(kv.first, actualPos.z);
            if (!status.empty()) SetVehicleStatus(status);
        } else if (stillWaiting) {
            ent.respawnRetryMs = nowMs + 400;
            if (!status.empty()) SetVehicleStatus(status);
        } else {
            ent.waitingForModel = false;
            ent.respawnFailCount = 3;
            if (!status.empty()) SetVehicleStatus(status);
        }
    }
}

} // namespace damz::rmobj
