#pragma once

#include "remove_state.h"
#include <functional>

namespace damz::rmobj {

struct RemoveUiCallbacks {
    std::function<void()> onUsePlayerPos;
    std::function<void()> onAddAndRemove;
    std::function<void()> onScanNearby;
    std::function<void(const NearbyEntity& ent)> onQuickRemoveNearby;
    std::function<void(uint64_t ruleId, bool enabled)> onToggleRule;
    std::function<void(uint64_t ruleId)> onDeleteRule;
    std::function<void()> onApplyAll;
    std::function<void()> onSaveJson;
    std::function<void()> onReloadJson;
    std::function<void()> onClearAll;
};

void ApplyRemoveTheme(float scale = 1.35f, float opacity = 0.74f);
void DrawRemoveObjectUi(RemoveState& state,
                        const RemoveUiCallbacks& callbacks,
                        float displayW,
                        float displayH,
                        float dt);

} // namespace damz::rmobj
