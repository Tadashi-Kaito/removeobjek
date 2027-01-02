#pragma once

#include "remove_state.h"
#include <functional>

namespace damz::rmobj {

struct RemoveUiCallbacks {
    // Object removal callbacks
    std::function<void()> onUsePlayerPos;
    std::function<void()> onAddAndRemove;
    std::function<void()> onScanNearby;
    std::function<void(const NearbyEntity&)> onQuickRemoveNearby;
    std::function<void(uint64_t ruleId, bool enabled)> onToggleRule;
    std::function<void(uint64_t ruleId)> onDeleteRule;
    std::function<void()> onApplyAll;
    std::function<void()> onSaveJson;
    std::function<void()> onReloadJson;
    std::function<void()> onClearAll;

    // Mapping / object spawning callbacks (v0.6.4: duplicate object + move speed 0.01-20.0)
    std::function<void()> onCreateMap;
    std::function<void(uint64_t mapId)> onOpenMap;
    std::function<void(uint64_t mapId)> onDeleteMap;
    std::function<void()> onSaveActiveMap;
    std::function<void()> onUnloadActiveMap;
    std::function<void()> onSelectCategoryGta;
    std::function<void()> onSelectCategorySamp;
    std::function<void(ObjectSubCategory cat)> onSelectSubCategory;
    std::function<void(int32_t modelId)> onSearchModelId;
    std::function<void(int delta)> onPreviewStep;
    std::function<void()> onPreviewCancel;
    std::function<void()> onPreviewPick;
    std::function<void()> onTransformChanged;
    std::function<void()> onUsePlayerPosForObject;
    std::function<void()> onTransformSave;
    std::function<void()> onTransformCancel;
    std::function<void(uint64_t objId)> onEditPlacedObject;
    std::function<void(uint64_t objId)> onDuplicatePlacedObject;
    std::function<void()> onDuplicateCurrentObject;
    std::function<void(uint64_t objId)> onDeletePlacedObject;

    // Actor callbacks (v0.7.1: preview mode + freeze fix)
    std::function<void(ActorGender gender)> onActorSelectGender;
    std::function<void(int delta)> onActorPreviewStep;
    std::function<void()> onActorPreviewPick;
    std::function<void()> onActorPreviewCancel;
    std::function<void(int32_t modelId, const char* name, ActorGender gender)> onSpawnActor;
    std::function<void(const char* specialName, const char* name)> onSpawnSpecialActor;
    std::function<void(uint64_t actorId)> onEditActor;
    std::function<void(uint64_t actorId)> onDuplicateActor;
    std::function<void(uint64_t actorId)> onDeleteActor;
    std::function<void()> onActorTransformChanged;
    std::function<void()> onActorUsePlayerPos;
    std::function<void(const char* block, const char* name, const char* label, bool loop)> onActorApplyAnim;
    std::function<void()> onActorClearAnim;
    std::function<void(int32_t modelId, const char* name, int8_t hand, float offX, float offY, float offZ, float rotX, float rotY, float rotZ)> onActorSetHeldProp;
    std::function<void()> onActorClearHeldProp;
    std::function<void()> onActorSave;
    std::function<void()> onActorCancel;

    // Vehicle callbacks
    std::function<void(VehicleCategory cat)> onVehicleSelectCategory;
    std::function<void(int32_t modelId, const char* name, VehicleCategory cat)> onSpawnVehicle;
    std::function<void(uint64_t vehicleId)> onEditVehicle;
    std::function<void(uint64_t vehicleId)> onDuplicateVehicle;
    std::function<void(uint64_t vehicleId)> onDeleteVehicle;
    std::function<void()> onVehicleTransformChanged;
    std::function<void()> onVehicleUsePlayerPos;
    std::function<void()> onVehicleSave;
    std::function<void()> onVehicleCancel;
};

void ApplyRemoveTheme(float scale, float opacity);
void DrawRemoveObjectUi(RemoveState& state,
                        const RemoveUiCallbacks& callbacks,
                        float displayW,
                        float displayH,
                        float dt);

} // namespace damz::rmobj
