#pragma once

#include "remove_state.h"

#include <cstdint>
#include <mutex>

namespace damz::rmobj {

enum class VehicleCmdType {
    None = 0,
    Spawn,
    Transform,
    Despawn
};

struct VehicleCmd {
    VehicleCmdType type = VehicleCmdType::None;
    uint64_t vehicleId = 0;
    PlacedVehicle data {};
};

struct VehicleEngineDeps {
    RemoveState* state = nullptr;
    std::mutex* stateMutex = nullptr;

    void (*writeLog)(const char* fmt, ...) = nullptr;
    int64_t (*nowMs)() = nullptr;
    void (*applyEntityTransform)(void* ent, const Vec3& pos, const Vec3& rotDeg, const Vec3& scaleVec, bool inWorld) = nullptr;

    void** modelInfoPtrs = nullptr;
    void* vehiclePoolPtrAddr = nullptr; // RawPool**
    void* (*getVehicle)(int) = nullptr;
    void* (*createCarForScript)(int, Vec3, uint8_t) = nullptr;
    void (*worldRemove)(void*) = nullptr;
    void (*requestModel)(int, int) = nullptr;
    void (*loadRequested)(bool) = nullptr;
    bool (*hasModelLoaded)(int) = nullptr;
};

void InitVehicleSystem(const VehicleEngineDeps& deps);
bool HasVehicleCreator();
void EnqueueVehicleCmd(const VehicleCmd& cmd);
void ProcessVehicleCommandsOnGameThread();
void MaintainActiveVehiclesOnGameThread(const Vec3& playerPos, int64_t nowMs);

} // namespace damz::rmobj
