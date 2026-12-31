#pragma once
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_set>
#include <vector>

namespace damz::rmobj {

struct SampObjectEntry {
    uint16_t modelId = 0;
    std::string name;
};

static const std::vector<SampObjectEntry>& GetBuiltinSampObjects() {
    static const std::vector<SampObjectEntry> kBuiltin = {
        { 18641, "Flashlight1" },
        { 18646, "PoliceLight1" },
        { 18647, "RedNeonTube1" },
        { 18648, "BlueNeonTube1" },
        { 18649, "GreenNeonTube1" },
        { 18650, "YellowNeonTube1" },
        { 18651, "PinkNeonTube1" },
        { 18652, "WhiteNeonTube1" },
        { 18653, "DiscoLightRed" },
        { 18654, "DiscoLightGreen" },
        { 18655, "DiscoLightBlue" },
        { 18656, "LightBeamWhite" },
        { 18657, "LightBeamRed" },
        { 18658, "LightBeamBlue" },
        { 18680, "explosion_door" },
        { 18724, "shootlight" },
        { 18733, "tree_hit_fir" },
        { 18734, "tree_hit_palm" },
        { 18737, "wallbust" },
        { 18756, "ElevatorDoor1" },
        { 18757, "ElevatorDoor2" },
        { 18778, "RampT1" },
        { 18779, "RampT2" },
        { 18780, "RampT3" },
        { 18781, "MeshRampBig" },
        { 18782, "CookieRamp1" },
        { 18784, "FunBoxRamp1" },
        { 18785, "FunBoxRamp2" },
        { 18786, "FunBoxRamp3" },
        { 18787, "FunBoxRamp4" },
        { 18788, "MRoad40m" },
        { 18789, "MRoad150m" },
        { 18790, "MRoadBend180Deg1" },
        { 18791, "MRoadBend45Deg" },
        { 18792, "MRoadTwist15DegL" },
        { 18793, "MRoadTwist15DegR" },
        { 18794, "MRoadBend15Deg1" },
        { 18795, "MRoadBend15Deg2" },
        { 18796, "MRoadBend15Deg3" },
        { 18797, "MRoadBend15Deg4" },
        { 18798, "MRoadB45T15DegL" },
        { 18799, "MRoadB45T15DegR" },
        { 18800, "MRoadHelix1" },
        { 18801, "MRoadLoop1" },
        { 18802, "MBridgeRamp1" },
        { 18803, "MBridge150m1" },
        { 18804, "MBridge150m2" },
        { 18805, "MBridge150m3" },
        { 18806, "MBridge150m4" },
        { 18807, "MBridge75mHalf" },
        { 18808, "Tube50m1" },
        { 18809, "Tube50mGlass1" },
        { 18810, "Tube50mBulge1" },
        { 18811, "Tube50mGlassBulge1" },
        { 18812, "Tube50mFunnel1" },
        { 18813, "Tube50mGlassFunnel1" },
        { 18814, "Tube50mFunnel2" },
        { 18815, "Tube50mFunnel3" },
        { 18816, "Tube50mFunnel4" },
        { 18817, "Tube50mTSection1" },
    };
    return kBuiltin;
}

inline std::vector<SampObjectEntry>& GetSampCatalog() {
    static std::vector<SampObjectEntry> s_catalog = GetBuiltinSampObjects();
    return s_catalog;
}

// Loads all 1,400+ SAMP objects if user copies SAMP.ide to DamzMods/RemoveObject/SAMP.ide
inline bool LoadSampCatalogFromIde(const std::string& dataRoot) {
    const std::string path = dataRoot.empty() ? "SAMP.ide" : (dataRoot + "/SAMP.ide");
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        GetSampCatalog() = GetBuiltinSampObjects();
        return false;
    }

    std::vector<SampObjectEntry> loaded;
    std::unordered_set<uint16_t> seen;
    char line[512];
    bool inSection = false;

    while (std::fgets(line, sizeof(line), f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) {
            s.pop_back();
        }
        size_t start = 0;
        while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) ++start;
        if (start >= s.size() || s[start] == '#') continue;
        std::string t = s.substr(start);
        if (t == "objs" || t == "tobj" || t == "anim") {
            inSection = true;
            continue;
        }
        if (t == "end") {
            inSection = false;
            continue;
        }
        if (!inSection) continue;

        const size_t c1 = t.find(',');
        if (c1 == std::string::npos) continue;
        const size_t c2 = t.find(',', c1 + 1);
        if (c2 == std::string::npos) continue;

        char* endPtr = nullptr;
        const long mid = std::strtol(t.c_str(), &endPtr, 10);
        if (endPtr == t.c_str() || mid <= 0 || mid >= 26000) continue;

        std::string name = t.substr(c1 + 1, c2 - c1 - 1);
        while (!name.empty() && std::isspace(static_cast<unsigned char>(name.front()))) name.erase(name.begin());
        while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.pop_back();
        if (name.empty() || name == "NoModelFile") continue;

        const auto id16 = static_cast<uint16_t>(mid);
        if (seen.insert(id16).second) {
            loaded.push_back({ id16, name });
        }
    }
    std::fclose(f);

    if (!loaded.empty()) {
        GetSampCatalog().swap(loaded);
        return true;
    }
    GetSampCatalog() = GetBuiltinSampObjects();
    return false;
}

} // namespace damz::rmobj
