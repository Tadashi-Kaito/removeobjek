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
    Map = 0,
    Remove,
    List,
    Settings
};

enum class MapView {
    Home = 0,
    CreateMap,
    ActiveMap,
    Categories,
    Preview,
    Transform
};

enum class CatalogMode {
    GtaSa = 0,
    Samp = 1
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct UiRect {
    bool active = false;
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
};

struct RemoveRule {
    uint64_t id = 0;
    int32_t modelId = 0;
    Vec3 pos {};
    float radius = 15.0f;
    std::string label;
    bool enabled = true;
};

struct PlacedObject {
    uint64_t id = 0;
    int32_t modelId = 0;
    std::string name;
    std::string category = "SAMP";
    Vec3 pos {};
    Vec3 rot {};       // degrees (X, Y, Z)
    float scale = 1.0f;
};

struct MapProject {
    uint64_t id = 0;
    std::string name;
    std::vector<PlacedObject> objects;
};

struct NearbyEntity {
    int32_t modelId = 0;
    Vec3 pos {};
    float distance = 0.0f;
    bool isBuilding = false;
    void* ptr = nullptr;
};

struct ScreenIdLabel {
    int32_t modelId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float distance = 0.0f;
    bool isBuilding = false;
};

struct RemoveState {
    UiMode uiMode = UiMode::Chip;
    PanelTab tab = PanelTab::Map;
    float slideProgress = 0.0f;

    // Exact screen rectangles for touch hit-testing (no camera lock outside UI)
    UiRect chipRect {};
    UiRect panelRect {};

    // UI appearance
    float uiScale = 1.30f;     // 0.85x - 2.20x
    float uiOpacity = 0.72f;   // 0.25 - 1.00
    bool usingTtfFont = false;

    // Mapping state (v0.5.0)
    MapView mapView = MapView::Home;
    char newMapNameBuf[40] = {};
    std::vector<MapProject> maps;
    uint64_t nextMapId = 1;
    uint64_t nextPlacedObjId = 1;
    uint64_t activeMapId = 0;
    CatalogMode catalogMode = CatalogMode::GtaSa;
    std::vector<int32_t> gtaObjectIds;
    std::vector<size_t> sampRegisteredIndices;
    bool catalogsScanned = false;
    size_t previewIndex = 0;
    bool editingExistingObj = false;
    PlacedObject draftObj {};
    PlacedObject originalEditObj {};
    std::string mapStatus = "Siap membuat map.";
    bool hasObjectCreate = false;
    bool hasStreaming = false;
    bool hasModelInfoPtrs = false;

    // Remove input form (simple ID-based workflow + on-screen numpad)
    int32_t inputModelId = 1226;
    char modelIdBuf[12] = "1226";
    bool showNumpad = false;
    Vec3 inputPos {};
    float inputRadius = 20.0f;
    char inputLabel[64] = {};

    // Show Model ID overlay toggle (attached directly to each 3D object)
    bool showModelIds = false;
    float labelDistance = 28.0f;
    bool autoApply = true;

    // Data
    std::vector<RemoveRule> rules;
    std::vector<NearbyEntity> nearby;
    std::vector<ScreenIdLabel> screenLabels;
    uint64_t nextRuleId = 1;

    // Diagnostics
    Vec3 playerPos {};
    bool inGame = false;
    bool hasScreenProj = false;
    bool hasRangeScan = false;
    size_t hiddenCount = 0;
    std::string dataRoot;
    std::string lastStatus = "Ready";
};

} // namespace damz::rmobj
