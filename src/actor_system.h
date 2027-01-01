#pragma once

#include "remove_state.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_set>

namespace damz::rmobj {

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

struct ActorEngineDeps {
    RemoveState* state = nullptr;
    std::mutex* stateMutex = nullptr;

    void (*writeLog)(const char* fmt, ...) = nullptr;
    int64_t (*nowMs)() = nullptr;
    bool (*readEntityInfoSafe)(void* ent, int32_t& outModelId, Vec3& outPos, bool& outIsBuilding) = nullptr;
    bool (*isModelLoadedInGameInfo)(int32_t modelId) = nullptr;
    bool (*collectLiveObjectPool)(std::unordered_set<void*>& outLive) = nullptr;
    bool (*isTrackedEntityLive)(void* ent, int32_t expectedModelId, const Vec3& expectedPos,
                                const std::unordered_set<void*>* livePool, bool poolValid) = nullptr;
    bool (*hasObjectCreator)() = nullptr;
    void* (*createObjectCompat)(int modelId) = nullptr;
    void (*applyEntityTransform)(void* ent, const Vec3& pos, const Vec3& rotDeg, const Vec3& scaleVec, bool inWorld) = nullptr;
    void (*despawnEntity)(void* ent, bool verifyPool, int32_t expectedModelId,
                          const Vec3* expectedPos, const std::unordered_set<void*>* prebuiltPool,
                          bool prebuiltPoolValid) = nullptr;

    void** modelInfoPtrs = nullptr;
    void* pedPoolPtrAddr = nullptr; // RawPool**
    void* (*getPed)(int) = nullptr;
    void* (*civPedNew)(size_t) = nullptr;
    void (*civPedCtor)(void*, int, uint32_t) = nullptr;
    void* (*popAddPed)(int, uint32_t, const Vec3&, bool) = nullptr;
    void (*populationRemovePed)(void*) = nullptr;
    void (*worldAdd)(void*) = nullptr;
    void (*requestModel)(int, int) = nullptr;
    void (*requestSpecialChar)(int, const char*, int) = nullptr;
    bool (*hasSpecialCharLoaded)(int) = nullptr;
    void (*setSpecialCharDeletable)(int) = nullptr;
    void (*loadRequested)(bool) = nullptr;
    bool (*hasModelLoaded)(int) = nullptr;
    void (*updateRwMatrix)(void*) = nullptr;
    void (*updateRwFrame)(void*) = nullptr;
    void (*allocateMatrix)(void*) = nullptr;
    void (*setPosn)(void*, float, float, float) = nullptr;
    void (*setHeading)(void*, float) = nullptr;
    void (*pedSetHeading)(void*, float) = nullptr;
    void (*pedSetAimRot)(void*, float) = nullptr;
    void (*setCharCreatedBy)(void*, uint8_t) = nullptr;
    void (*getBonePos)(void*, Vec3&, uint32_t, bool) = nullptr;
    void* (*getAnimBlock)(const char*) = nullptr;
    int (*getAnimBlockIdx)(const char*) = nullptr;
    void* (*getAnim)(const char*, const void*) = nullptr;
    void (*uncompressAnim)(void*) = nullptr;
    void* (*addAnim)(void*, void*, int) = nullptr;
    void* (*blendAnim)(void*, void*, int, float) = nullptr;
    void (*removeAllAnims)(void*) = nullptr;
};

void InitActorSystem(const ActorEngineDeps& deps);
bool HasPedCreator();
void EnqueueActorCmd(const ActorCmd& cmd);
void ProcessActorCommandsOnGameThread();
void MaintainActiveActorsOnGameThread(const Vec3& playerPos, int64_t nowMs);
void PinActiveActorHeadingsEveryFrame();

} // namespace damz::rmobj
