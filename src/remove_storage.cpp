#include "remove_storage.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace damz::rmobj {
namespace {

static std::string EscapeJson(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

static bool ExtractNumber(const std::string& obj, const char* key, double& out) {
    const std::string pattern = std::string("\"") + key + "\"";
    const size_t pos = obj.find(pattern);
    if (pos == std::string::npos) return false;
    const size_t colon = obj.find(':', pos + pattern.size());
    if (colon == std::string::npos) return false;
    size_t start = colon + 1;
    while (start < obj.size() && std::isspace(static_cast<unsigned char>(obj[start]))) ++start;
    char* end = nullptr;
    out = std::strtod(obj.c_str() + start, &end);
    return end != (obj.c_str() + start);
}

static bool ExtractBool(const std::string& obj, const char* key, bool& out) {
    const std::string pattern = std::string("\"") + key + "\"";
    const size_t pos = obj.find(pattern);
    if (pos == std::string::npos) return false;
    const size_t colon = obj.find(':', pos + pattern.size());
    if (colon == std::string::npos) return false;
    size_t start = colon + 1;
    while (start < obj.size() && std::isspace(static_cast<unsigned char>(obj[start]))) ++start;
    if (obj.compare(start, 4, "true") == 0) {
        out = true;
        return true;
    }
    if (obj.compare(start, 5, "false") == 0) {
        out = false;
        return true;
    }
    return false;
}

static bool ExtractString(const std::string& obj, const char* key, std::string& out) {
    const std::string pattern = std::string("\"") + key + "\"";
    const size_t pos = obj.find(pattern);
    if (pos == std::string::npos) return false;
    const size_t colon = obj.find(':', pos + pattern.size());
    if (colon == std::string::npos) return false;
    const size_t q1 = obj.find('\"', colon + 1);
    if (q1 == std::string::npos) return false;

    std::string res;
    for (size_t i = q1 + 1; i < obj.size(); ++i) {
        char c = obj[i];
        if (c == '\\' && i + 1 < obj.size()) {
            char next = obj[++i];
            if (next == 'n') res.push_back('\n');
            else if (next == 'r') res.push_back('\r');
            else if (next == 't') res.push_back('\t');
            else res.push_back(next);
        } else if (c == '\"') {
            out = res;
            return true;
        } else {
            res.push_back(c);
        }
    }
    return false;
}

static size_t FindMatchingBrace(const std::string& s, size_t openPos, char openCh, char closeCh) {
    int depth = 0;
    bool inStr = false;
    for (size_t i = openPos; i < s.size(); ++i) {
        const char c = s[i];
        if (inStr) {
            if (c == '\\' && i + 1 < s.size()) {
                ++i;
            } else if (c == '\"') {
                inStr = false;
            }
            continue;
        }
        if (c == '\"') {
            inStr = true;
        } else if (c == openCh) {
            ++depth;
        } else if (c == closeCh) {
            --depth;
            if (depth == 0) return i;
        }
    }
    return std::string::npos;
}

static bool WriteFileAtomic(const std::string& path, const std::string& content, std::string* outError) {
    const std::string tmpPath = path + ".tmp";
    FILE* f = std::fopen(tmpPath.c_str(), "wb");
    if (!f) {
        if (outError) *outError = "Gagal membuka file temp: " + tmpPath;
        return false;
    }
    const size_t written = std::fwrite(content.data(), 1, content.size(), f);
    std::fflush(f);
    std::fclose(f);

    if (written != content.size()) {
        std::remove(tmpPath.c_str());
        if (outError) *outError = "Gagal menulis file JSON.";
        return false;
    }
    if (std::rename(tmpPath.c_str(), path.c_str()) != 0) {
        std::remove(tmpPath.c_str());
        if (outError) *outError = "Gagal rename atomic.";
        return false;
    }
    return true;
}

static std::string ReadFileAll(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::string content;
    char buf[1024];
    while (size_t n = std::fread(buf, 1, sizeof(buf), f)) {
        content.append(buf, n);
    }
    std::fclose(f);
    return content;
}

static void AppendRulesJson(std::ostringstream& oss, const std::vector<RemoveRule>& rules, const char* indent) {
    for (size_t i = 0; i < rules.size(); ++i) {
        const RemoveRule& r = rules[i];
        oss << indent << "  {\n";
        oss << indent << "    \"id\": " << r.id << ",\n";
        oss << indent << "    \"model_id\": " << r.modelId << ",\n";
        oss << indent << "    \"x\": " << r.pos.x << ",\n";
        oss << indent << "    \"y\": " << r.pos.y << ",\n";
        oss << indent << "    \"z\": " << r.pos.z << ",\n";
        oss << indent << "    \"radius\": " << r.radius << ",\n";
        oss << indent << "    \"label\": \"" << EscapeJson(r.label) << "\",\n";
        oss << indent << "    \"enabled\": " << (r.enabled ? "true" : "false") << "\n";
        oss << indent << "  }" << (i + 1 < rules.size() ? "," : "") << "\n";
    }
}

static void AppendObjectsJson(std::ostringstream& oss, const std::vector<PlacedObject>& objects, const char* indent) {
    for (size_t j = 0; j < objects.size(); ++j) {
        const PlacedObject& o = objects[j];
        oss << indent << "  {\n";
        oss << indent << "    \"id\": " << o.id << ",\n";
        oss << indent << "    \"model_id\": " << o.modelId << ",\n";
        oss << indent << "    \"name\": \"" << EscapeJson(o.name) << "\",\n";
        oss << indent << "    \"category\": \"" << EscapeJson(o.category) << "\",\n";
        oss << indent << "    \"x\": " << o.pos.x << ",\n";
        oss << indent << "    \"y\": " << o.pos.y << ",\n";
        oss << indent << "    \"z\": " << o.pos.z << ",\n";
        oss << indent << "    \"rx\": " << o.rot.x << ",\n";
        oss << indent << "    \"ry\": " << o.rot.y << ",\n";
        oss << indent << "    \"rz\": " << o.rot.z << ",\n";
        oss << indent << "    \"scale\": " << o.scale << ",\n";
        oss << indent << "    \"sx\": " << o.scale3.x << ",\n";
        oss << indent << "    \"sy\": " << o.scale3.y << ",\n";
        oss << indent << "    \"sz\": " << o.scale3.z << ",\n";
        oss << indent << "    \"move_step\": " << o.moveStep << ",\n";
        oss << indent << "    \"size_step\": " << o.sizeStep << ",\n";
        oss << indent << "    \"rotate_step\": " << o.rotateStep << "\n";
        oss << indent << "  }" << (j + 1 < objects.size() ? "," : "") << "\n";
    }
}

static bool ParseRulesArray(const std::string& content, std::vector<RemoveRule>& outRules, uint64_t& maxRuleId) {
    const size_t rulesKey = content.find("\"rules\"");
    if (rulesKey == std::string::npos) return false;
    const size_t arrOpen = content.find('[', rulesKey);
    if (arrOpen == std::string::npos) return false;
    const size_t arrClose = FindMatchingBrace(content, arrOpen, '[', ']');
    if (arrClose == std::string::npos) return false;

    size_t cursor = arrOpen + 1;
    while (cursor < arrClose) {
        const size_t openBrace = content.find('{', cursor);
        if (openBrace == std::string::npos || openBrace >= arrClose) break;
        const size_t closeBrace = FindMatchingBrace(content, openBrace, '{', '}');
        if (closeBrace == std::string::npos || closeBrace > arrClose) break;

        const std::string obj = content.substr(openBrace, closeBrace - openBrace + 1);
        cursor = closeBrace + 1;

        double modelVal = 0.0;
        if (!ExtractNumber(obj, "model_id", modelVal)) continue;

        RemoveRule r;
        double idVal = 0.0, xVal = 0.0, yVal = 0.0, zVal = 0.0, radVal = 15.0;
        if (ExtractNumber(obj, "id", idVal) && idVal > 0.0) r.id = static_cast<uint64_t>(idVal);
        else r.id = maxRuleId + 1;
        if (r.id > maxRuleId) maxRuleId = r.id;

        r.modelId = static_cast<int32_t>(modelVal);
        ExtractNumber(obj, "x", xVal);
        ExtractNumber(obj, "y", yVal);
        ExtractNumber(obj, "z", zVal);
        ExtractNumber(obj, "radius", radVal);
        r.pos = { static_cast<float>(xVal), static_cast<float>(yVal), static_cast<float>(zVal) };
        r.radius = (radVal > 0.5) ? static_cast<float>(radVal) : 15.0f;
        ExtractString(obj, "label", r.label);
        ExtractBool(obj, "enabled", r.enabled);
        outRules.push_back(r);
    }
    return true;
}

} // namespace

std::string SanitizeMapFileName(const std::string& mapName) {
    std::string out;
    out.reserve(mapName.size());
    for (unsigned char ch : mapName) {
        if (ch < 32 || ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '\"' || ch == '<' || ch == '>' || ch == '|') {
            out.push_back('_');
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    while (!out.empty() && (out.front() == ' ' || out.front() == '.')) out.erase(out.begin());
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    if (out.empty()) out = "map";
    return out;
}

std::string MakeMapsJsonPath(const std::string& dataRoot) {
    if (dataRoot.empty()) return "maps.json";
    return dataRoot + "/maps.json";
}

std::string MakeMapFilePath(const std::string& dataRoot, const std::string& mapName) {
    const std::string fileName = SanitizeMapFileName(mapName) + ".json";
    if (dataRoot.empty()) return fileName;
    return dataRoot + "/" + fileName;
}

bool SaveMapsAtomic(const std::string& dataRoot,
                    const std::vector<MapProject>& maps,
                    const std::vector<RemoveRule>& rules,
                    std::string* outError) {
    std::ostringstream oss;
    oss << "{\n  \"version\": 2,\n  \"maps\": [\n";
    for (size_t i = 0; i < maps.size(); ++i) {
        const MapProject& m = maps[i];
        oss << "    {\n";
        oss << "      \"id\": " << m.id << ",\n";
        oss << "      \"name\": \"" << EscapeJson(m.name) << "\",\n";
        oss << "      \"objects\": [\n";
        AppendObjectsJson(oss, m.objects, "      ");
        oss << "      ]\n";
        oss << "    }" << (i + 1 < maps.size() ? "," : "") << "\n";
    }
    oss << "  ],\n  \"rules\": [\n";
    AppendRulesJson(oss, rules, "  ");
    oss << "  ]\n}\n";
    return WriteFileAtomic(MakeMapsJsonPath(dataRoot), oss.str(), outError);
}

bool SaveMapFileAtomic(const std::string& dataRoot,
                       const MapProject& map,
                       const std::vector<RemoveRule>& rules,
                       std::string* outError) {
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"version\": 2,\n";
    oss << "  \"id\": " << map.id << ",\n";
    oss << "  \"name\": \"" << EscapeJson(map.name) << "\",\n";
    oss << "  \"objects\": [\n";
    AppendObjectsJson(oss, map.objects, "  ");
    oss << "  ],\n";
    oss << "  \"rules\": [\n";
    AppendRulesJson(oss, rules, "  ");
    oss << "  ]\n";
    oss << "}\n";
    return WriteFileAtomic(MakeMapFilePath(dataRoot, map.name), oss.str(), outError);
}

bool DeleteMapFile(const std::string& dataRoot, const std::string& mapName) {
    const std::string path = MakeMapFilePath(dataRoot, mapName);
    return std::remove(path.c_str()) == 0;
}

bool LoadMapsFromJson(const std::string& dataRoot,
                      std::vector<MapProject>& outMaps,
                      std::vector<RemoveRule>& outRules,
                      uint64_t* outNextMapId,
                      uint64_t* outNextObjId,
                      uint64_t* outNextRuleId,
                      std::string* outError) {
    outMaps.clear();
    outRules.clear();
    uint64_t maxMapId = 0;
    uint64_t maxObjId = 0;
    uint64_t maxRuleId = 0;

    const std::string mapsContent = ReadFileAll(MakeMapsJsonPath(dataRoot));
    bool hasRulesSection = false;

    if (!mapsContent.empty()) {
        const size_t mapsKey = mapsContent.find("\"maps\"");
        if (mapsKey != std::string::npos) {
            const size_t mapsArrOpen = mapsContent.find('[', mapsKey);
            const size_t mapsArrClose = (mapsArrOpen != std::string::npos)
                ? FindMatchingBrace(mapsContent, mapsArrOpen, '[', ']')
                : std::string::npos;
            if (mapsArrOpen != std::string::npos && mapsArrClose != std::string::npos) {
                size_t mapCursor = mapsArrOpen + 1;
                while (mapCursor < mapsArrClose) {
                    const size_t mOpen = mapsContent.find('{', mapCursor);
                    if (mOpen == std::string::npos || mOpen >= mapsArrClose) break;
                    const size_t mClose = FindMatchingBrace(mapsContent, mOpen, '{', '}');
                    if (mClose == std::string::npos || mClose > mapsArrClose) break;
                    mapCursor = mClose + 1;

                    const std::string mapJson = mapsContent.substr(mOpen, mClose - mOpen + 1);
                    MapProject m;
                    double mid = 0.0;
                    if (ExtractNumber(mapJson, "id", mid) && mid > 0.0) m.id = static_cast<uint64_t>(mid);
                    else m.id = maxMapId + 1;
                    if (m.id > maxMapId) maxMapId = m.id;
                    ExtractString(mapJson, "name", m.name);
                    if (m.name.empty()) m.name = "Map " + std::to_string(m.id);

                    const size_t objKey = mapJson.find("\"objects\"");
                    if (objKey != std::string::npos) {
                        const size_t oArrOpen = mapJson.find('[', objKey);
                        const size_t oArrClose = (oArrOpen != std::string::npos)
                            ? FindMatchingBrace(mapJson, oArrOpen, '[', ']')
                            : std::string::npos;
                        if (oArrOpen != std::string::npos && oArrClose != std::string::npos) {
                            size_t objCursor = oArrOpen + 1;
                            while (objCursor < oArrClose) {
                                const size_t oOpen = mapJson.find('{', objCursor);
                                if (oOpen == std::string::npos || oOpen >= oArrClose) break;
                                const size_t oClose = FindMatchingBrace(mapJson, oOpen, '{', '}');
                                if (oClose == std::string::npos || oClose > oArrClose) break;
                                objCursor = oClose + 1;

                                const std::string objJson = mapJson.substr(oOpen, oClose - oOpen + 1);
                                double modelVal = 0.0;
                                if (!ExtractNumber(objJson, "model_id", modelVal)) continue;

                                PlacedObject po;
                                double oid = 0.0, x = 0.0, y = 0.0, z = 0.0, rx = 0.0, ry = 0.0, rz = 0.0, sc = 1.0;\n                                double sx = 1.0, sy = 1.0, sz = 1.0, ms = 0.25, ss = 0.05, rs = 5.0;
                                if (ExtractNumber(objJson, "id", oid) && oid > 0.0) po.id = static_cast<uint64_t>(oid);
                                else po.id = maxObjId + 1;
                                if (po.id > maxObjId) maxObjId = po.id;

                                po.modelId = static_cast<int32_t>(modelVal);
                                ExtractString(objJson, "name", po.name);
                                ExtractString(objJson, "category", po.category);
                                if (po.category.empty()) po.category = "SAMP";
                                ExtractNumber(objJson, "x", x);
                                ExtractNumber(objJson, "y", y);
                                ExtractNumber(objJson, "z", z);
                                ExtractNumber(objJson, "rx", rx);
                                ExtractNumber(objJson, "ry", ry);
                                ExtractNumber(objJson, "rz", rz);
                                ExtractNumber(objJson, "scale", sc);
                                sx = sy = sz = sc;
                                ExtractNumber(objJson, "sx", sx);
                                ExtractNumber(objJson, "sy", sy);
                                ExtractNumber(objJson, "sz", sz);
                                ExtractNumber(objJson, "move_step", ms);
                                ExtractNumber(objJson, "size_step", ss);
                                ExtractNumber(objJson, "rotate_step", rs);
                                po.pos = { static_cast<float>(x), static_cast<float>(y), static_cast<float>(z) };
                                po.rot = { static_cast<float>(rx), static_cast<float>(ry), static_cast<float>(rz) };
                                po.scale = (sc >= 0.05 && sc <= 10.0) ? static_cast<float>(sc) : 1.0f;
                                po.scale3 = { static_cast<float>((sx >= 0.05 && sx <= 10.0) ? sx : sc),
                                              static_cast<float>((sy >= 0.05 && sy <= 10.0) ? sy : sc),
                                              static_cast<float>((sz >= 0.05 && sz <= 10.0) ? sz : sc) };
                                po.moveStep = (ms >= 0.05 && ms <= 5.0) ? static_cast<float>(ms) : 0.25f;
                                po.sizeStep = (ss >= 0.05 && ss <= 1.0) ? static_cast<float>(ss) : 0.05f;
                                po.rotateStep = (rs >= 1.0 && rs <= 90.0) ? static_cast<float>(rs) : 5.0f;
                                m.objects.push_back(po);
                            }
                        }
                    }
                    outMaps.push_back(m);
                }
            }
        }
        hasRulesSection = ParseRulesArray(mapsContent, outRules, maxRuleId);
    }

    // One-time migration fallback if upgrading from older separate removed.json
    if (!hasRulesSection) {
        const std::string legacyPath = dataRoot.empty() ? "removed.json" : (dataRoot + "/removed.json");
        const std::string legacyContent = ReadFileAll(legacyPath);
        if (!legacyContent.empty()) {
            ParseRulesArray(legacyContent, outRules, maxRuleId);
        }
    }

    if (outNextMapId) *outNextMapId = maxMapId + 1;
    if (outNextObjId) *outNextObjId = maxObjId + 1;
    if (outNextRuleId) *outNextRuleId = maxRuleId + 1;

    if (mapsContent.empty() && outRules.empty()) {
        if (outError) *outError = "maps.json belum ada (mulai kosong).";
        return false;
    }
    return true;
}

} // namespace damz::rmobj
