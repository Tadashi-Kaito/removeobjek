#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace damz::rmobj {

enum class UiMode {
    Hidden = 0,
    Chip,
    Panel
};

enum class PanelTab {
    Remove = 0,
    List,
    Settings
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct RemoveRule {
    uint64_t id = 0;
    int32_t modelId = 0;
    Vec3 pos {};
    float radius = 15.0f;
    std::string label;
    bool enabled = true;
};

struct NearbyEntity {
    int32_t modelId = 0;
    Vec3 pos {};
    float distance = 0.0f;
    bool isBuilding = false;
    void* ptr = nullptr;
};

struct RemoveState {
    UiMode uiMode = UiMode::Chip;
    PanelTab tab = PanelTab::Remove;
    float slideProgress = 0.0f;

    // UI appearance
    float uiScale = 1.35f;     // 0.85x - 2.20x
    float uiOpacity = 0.74f;   // 0.25 - 1.00
    bool usingTtfFont = false;

    // Remove input form
    int32_t inputModelId = 1226;
    Vec3 inputPos {};
    float inputRadius = 15.0f;
    char inputLabel[64] = {};
    float scanRadius = 35.0f;
    bool autoApply = true;

    // Data
    std::vector<RemoveRule> rules;
    std::vector<NearbyEntity> nearby;
    uint64_t nextRuleId = 1;

    // Diagnostics
    Vec3 playerPos {};
    bool inGame = false;
    size_t hiddenCount = 0;
    std::string dataRoot;
    std::string lastStatus = "Ready";
};

} // namespace damz::rmobj
