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
    SubCategories,
    Preview,
    Transform
};

enum class CatalogMode {
    GtaSa = 0,
    Samp = 1
};

enum class ObjectSubCategory : uint8_t {
    All = 0,
    Wall,
    Door,
    Window,
    Fence,
    FloorRoad,
    TunnelTube,
    Building,
    Nature,
    Light,
    Furniture,
    SignMarker,
    AccessoryTool,
    Count
};

inline const char* GetSubCategoryLabel(ObjectSubCategory cat) {
    switch (cat) {
        case ObjectSubCategory::All:           return "Semua";
        case ObjectSubCategory::Wall:          return "Tembok / Dinding";
        case ObjectSubCategory::Door:          return "Pintu / Gerbang";
        case ObjectSubCategory::Window:        return "Jendela / Kaca";
        case ObjectSubCategory::Fence:         return "Pagar / Pembatas";
        case ObjectSubCategory::FloorRoad:     return "Lantai / Atap / Jalan";
        case ObjectSubCategory::TunnelTube:    return "Stunt / Tube / Terowongan";
        case ObjectSubCategory::Building:      return "Bangunan / Struktur";
        case ObjectSubCategory::Nature:        return "Pohon / Tanaman";
        case ObjectSubCategory::Light:         return "Lampu / Efek";
        case ObjectSubCategory::Furniture:     return "Furnitur / Properti";
        case ObjectSubCategory::SignMarker:    return "Rambu / Marker";
        case ObjectSubCategory::AccessoryTool: return "Aksesoris / Alat";
        default:                               return "Semua";
    }
}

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
    float scale = 1.0f; // uniform summary / legacy compat
    Vec3 scaleVec { 1.0f, 1.0f, 1.0f }; // X=Lebar, Y=Panjang, Z=Tinggi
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

    // Mapping state (v0.6.2: button-only transform + per-axis scale X/Y/Z)
    MapView mapView = MapView::Home;
    char newMapNameBuf[40] = {};
    std::vector<MapProject> maps;
    uint64_t nextMapId = 1;
    uint64_t nextPlacedObjId = 1;
    uint64_t activeMapId = 0;
    CatalogMode catalogMode = CatalogMode::GtaSa;
    ObjectSubCategory subCategory = ObjectSubCategory::All;
    std::vector<int32_t> gtaObjectIds;
    std::vector<size_t> sampRegisteredIndices;
    std::vector<int32_t> filteredGtaIds;
    std::vector<size_t> filteredSampIndices;
    size_t gtaCatCounts[static_cast<size_t>(ObjectSubCategory::Count)] = {};
    size_t sampCatCounts[static_cast<size_t>(ObjectSubCategory::Count)] = {};
    bool catalogsScanned = false;
    size_t previewIndex = 0;
    bool editingExistingObj = false;
    bool hasPreviewAnchor = false;
    Vec3 previewAnchorPos {};
    char searchModelIdBuf[12] = {};
    int32_t searchModelId = 0;
    bool showSearchNumpad = false;
    PlacedObject draftObj {};
    PlacedObject originalEditObj {};
    float moveStep = 0.50f;
    float scaleStep = 0.10f;
    float rotStep = 5.0f;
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
