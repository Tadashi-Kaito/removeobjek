#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace damz::rmobj {

enum class UiMode {
    Hidden = 0,
    Chip,
    Panel
};

enum class PanelTab {
    Map = 0,
    Actor,
    Vehicle,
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

enum class ActorGender : uint8_t {
    Male = 0,
    Female = 1,
    Special = 2
};

enum class ActorView : uint8_t {
    Home = 0,
    Catalog,
    Preview,
    Transform,
    Anims,
    Props
};

enum class VehicleCategory : uint8_t {
    Motor = 0,
    Mobil = 1,
    Pesawat = 2,
    Perahu = 3
};

enum class VehicleView : uint8_t {
    Home = 0,
    Catalog,
    Transform
};

enum class CatalogMode {
    GtaSa = 0,
    Samp = 1
};

enum class ObjectSubCategory : uint8_t {
    All = 0,
    // Struktur & Arsitektur
    Wall,
    Door,
    Window,
    Fence,
    Floor,
    RoadBridge,
    Stairs,
    Ramp,
    Building,
    Interior,
    Elevator,
    // Stunt & Arena
    StuntTube,
    StuntLoop,
    // Pencahayaan & Efek
    Light,
    EffectFx,
    Water,
    // Alam
    TreePlant,
    RockNature,
    // Furnitur & Properti
    ChairSofa,
    TableDesk,
    Bed,
    CabinetShelf,
    KitchenBath,
    Electronic,
    CrateBarrel,
    FoodDrink,
    DecorArt,
    StreetProp,
    // Rambu & Grafis
    SignBillboard,
    SprayTag,
    MarkerArrow,
    // Aksesoris, Alat & Senjata
    HatHelmet,
    Wearable,
    ToolHandheld,
    WeaponPolice,
    VehiclePart,
    ToySport,
    MiscProp,
    Count
};

inline const char* GetSubCategoryLabel(ObjectSubCategory cat) {
    switch (cat) {
        case ObjectSubCategory::All:           return "Semua";
        case ObjectSubCategory::Wall:          return "Tembok / Dinding";
        case ObjectSubCategory::Door:          return "Pintu / Gerbang";
        case ObjectSubCategory::Window:        return "Jendela / Kaca";
        case ObjectSubCategory::Fence:         return "Pagar / Pembatas";
        case ObjectSubCategory::Floor:         return "Lantai / Platform";
        case ObjectSubCategory::RoadBridge:    return "Jalan / Jembatan";
        case ObjectSubCategory::Stairs:        return "Tangga";
        case ObjectSubCategory::Ramp:          return "Ramp / Tanjakan";
        case ObjectSubCategory::Building:      return "Bangunan / Rumah";
        case ObjectSubCategory::Interior:      return "Interior / Ruangan";
        case ObjectSubCategory::Elevator:      return "Lift / Elevator";
        case ObjectSubCategory::StuntTube:     return "Tube / Terowongan";
        case ObjectSubCategory::StuntLoop:     return "Loop / Halfpipe / Bowl";
        case ObjectSubCategory::Light:         return "Lampu / Neon";
        case ObjectSubCategory::EffectFx:      return "Efek / Partikel (FX)";
        case ObjectSubCategory::Water:         return "Air / Air Terjun";
        case ObjectSubCategory::TreePlant:     return "Pohon / Tanaman";
        case ObjectSubCategory::RockNature:    return "Batu / Alam / Hewan";
        case ObjectSubCategory::ChairSofa:     return "Kursi / Sofa";
        case ObjectSubCategory::TableDesk:     return "Meja";
        case ObjectSubCategory::Bed:           return "Tempat Tidur / Kasur";
        case ObjectSubCategory::CabinetShelf:  return "Lemari / Rak";
        case ObjectSubCategory::KitchenBath:   return "Dapur / Kamar Mandi";
        case ObjectSubCategory::Electronic:    return "Elektronik / TV / PC";
        case ObjectSubCategory::CrateBarrel:   return "Kotak / Tong / Kontainer";
        case ObjectSubCategory::FoodDrink:     return "Makanan / Minuman";
        case ObjectSubCategory::DecorArt:      return "Dekorasi / Lukisan";
        case ObjectSubCategory::StreetProp:    return "Properti Jalan / Kota";
        case ObjectSubCategory::SignBillboard: return "Rambu / Papan / Logo";
        case ObjectSubCategory::SprayTag:      return "Grafiti / Spray Tag";
        case ObjectSubCategory::MarkerArrow:   return "Marker / Panah / Checkpoint";
        case ObjectSubCategory::HatHelmet:     return "Topi / Helm / Rambut";
        case ObjectSubCategory::Wearable:      return "Kacamata / Masker / Aksesoris";
        case ObjectSubCategory::ToolHandheld:  return "Alat / Perlengkapan";
        case ObjectSubCategory::WeaponPolice:  return "Polisi / Darurat / SWAT";
        case ObjectSubCategory::VehiclePart:   return "Part / Aksesoris Kendaraan";
        case ObjectSubCategory::ToySport:      return "Mainan / Olahraga / Musik";
        case ObjectSubCategory::MiscProp:      return "Lainnya / Properti Umum";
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

struct PlacedActor {
    uint64_t id = 0;
    int32_t modelId = 7;
    std::string specialName; // Non-empty for ActorGender::Special (loaded via CStreaming::RequestSpecialChar)
    std::string name;
    ActorGender gender = ActorGender::Male;
    Vec3 pos {};
    Vec3 rot {}; // degrees (X, Y, Z; Z = heading)
    std::string animBlock;
    std::string animName;
    std::string animLabel;
    bool animLoop = true;
    int32_t heldModelId = 0;
    std::string heldName;
    int8_t heldHand = 0; // 0 = Kanan, 1 = Kiri
    Vec3 heldOffset { 0.0f, 0.0f, 0.0f };
    Vec3 heldRot { 0.0f, 0.0f, 0.0f };
};

struct PlacedVehicle {
    uint64_t id = 0;
    int32_t modelId = 411;
    std::string name;
    VehicleCategory category = VehicleCategory::Mobil;
    Vec3 pos {};
    Vec3 rot {}; // degrees (X, Y, Z; Z = heading)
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

    // Actor state (v0.7.1: live preview mode + freeze fix)
    ActorView actorView = ActorView::Home;
    ActorGender actorGender = ActorGender::Male;
    size_t actorPreviewIndex = 0;
    bool hasActorPreviewAnchor = false;
    Vec3 actorPreviewAnchorPos {};
    int32_t actorPreviewModelId = 0;
    std::string actorPreviewName;
    std::string actorPreviewTag;
    std::vector<PlacedActor> actors;
    uint64_t nextActorId = 1;
    bool editingExistingActor = false;
    PlacedActor draftActor {};
    PlacedActor originalEditActor {};
    int32_t actorAnimCategoryIdx = 0;
    char actorPropIdBuf[12] = {};
    bool showActorPropNumpad = false;
    std::string actorStatus = "Siap spawn aktor.";
    bool hasPedCreate = false;
    bool hasAnimApi = false;

    // Vehicle state (KENDARAAN: MOTOR, MOBIL, PESAWAT, PERAHU)
    VehicleView vehicleView = VehicleView::Home;
    VehicleCategory vehicleCategory = VehicleCategory::Mobil;
    std::vector<PlacedVehicle> vehicles;
    uint64_t nextVehicleId = 1;
    bool editingExistingVehicle = false;
    PlacedVehicle draftVehicle {};
    PlacedVehicle originalEditVehicle {};
    std::string vehicleStatus = "Siap spawn kendaraan.";
    bool hasVehicleCreate = false;
    std::unordered_map<uint64_t, uint32_t> mapActorCounts;
    std::unordered_map<uint64_t, uint32_t> mapVehicleCounts;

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
