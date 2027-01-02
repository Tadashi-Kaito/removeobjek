#include "vehicle_system.h"

#include <cstddef>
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

static void* SpawnVehicleOnGameThread(const PlacedVehicle& vdata,
                                      std::string& outStatus,
                                      bool* outWaitingForModel = nullptr) {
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

    void* veh = g_deps.createCarForScript(vdata.modelId, vdata.pos, 0);
    if (!veh || reinterpret_cast<uintptr_t>(veh) < 0x10000) {
        outStatus = "Gagal spawn kendaraan: " + vdata.name;
        if (g_deps.writeLog) {
            g_deps.writeLog("SpawnVehicle failed: id=%d name='%s'.", vdata.modelId, vdata.name.c_str());
        }
        return nullptr;
    }

    if (g_deps.applyEntityTransform) {
        const Vec3 oneScale { 1.0f, 1.0f, 1.0f };
        g_deps.applyEntityTransform(veh, vdata.pos, vdata.rot, oneScale, false);
    }
    if (g_deps.writeLog) {
        g_deps.writeLog("SpawnVehicle ok: id=%d name='%s' ptr=%p pos=(%.2f,%.2f,%.2f) rotZ=%.1f.",
                        vdata.modelId, vdata.name.c_str(), veh,
                        vdata.pos.x, vdata.pos.y, vdata.pos.z, vdata.rot.z);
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
                void* veh = SpawnVehicleOnGameThread(cmd.data, status, &waiting);
                SpawnedVehicleEnt ent;
                ent.modelId = cmd.data.modelId;
                ent.data = cmd.data;
                if (veh) {
                    ent.veh = veh;
                    livePool.insert(veh);
                    g_spawnedVehicles[cmd.vehicleId] = std::move(ent);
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
                    it->second.data.pos = cmd.data.pos;
                    it->second.data.rot = cmd.data.rot;
                    if (IsTrackedVehicleLive(it->second.veh, it->second.modelId, &livePool, poolValid)
                        && g_deps.applyEntityTransform) {
                        const Vec3 oneScale { 1.0f, 1.0f, 1.0f };
                        g_deps.applyEntityTransform(it->second.veh, cmd.data.pos, cmd.data.rot, oneScale, false);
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
        void* veh = SpawnVehicleOnGameThread(ent.data, status, &stillWaiting);
        if (veh) {
            ent.veh = veh;
            ent.waitingForModel = false;
            ent.respawnFailCount = 0;
            ent.respawnRetryMs = 0;
            livePool.insert(veh);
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
