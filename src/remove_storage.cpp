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

} // namespace

std::string MakeRemovedJsonPath(const std::string& dataRoot) {
    if (dataRoot.empty()) return "removed.json";
    return dataRoot + "/removed.json";
}

std::string MakeMapsJsonPath(const std::string& dataRoot) {
    if (dataRoot.empty()) return "maps.json";
    return dataRoot + "/maps.json";
}

bool SaveRulesAtomic(const std::string& dataRoot,
                     const std::vector<RemoveRule>& rules,
                     std::string* outError) {
    std::ostringstream oss;
    oss << "{\n  \"version\": 1,\n  \"rules\": [\n";
    for (size_t i = 0; i < rules.size(); ++i) {
        const RemoveRule& r = rules[i];
        oss << "    {\n";
        oss << "      \"id\": " << r.id << ",\n";
        oss << "      \"model_id\": " << r.modelId << ",\n";
        oss << "      \"x\": " << r.pos.x << ",\n";
        oss << "      \"y\": " << r.pos.y << ",\n";
        oss << "      \"z\": " << r.pos.z << ",\n";
        oss << "      \"radius\": " << r.radius << ",\n";
        oss << "      \"label\": \"" << EscapeJson(r.label) << "\",\n";
        oss << "      \"enabled\": " << (r.enabled ? "true" : "false") << "\n";
        oss << "    }" << (i + 1 < rules.size() ? "," : "") << "\n";
    }
    oss << "  ]\n}\n";
    return WriteFileAtomic(MakeRemovedJsonPath(dataRoot), oss.str(), outError);
}

bool LoadRulesFromJson(const std::string& dataRoot,
                       std::vector<RemoveRule>& outRules,
                       uint64_t* outNextId,
                       std::string* outError) {
    const std::string path = MakeRemovedJsonPath(dataRoot);
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        outRules.clear();
        if (outNextId) *outNextId = 1;
        if (outError) *outError = "removed.json belum ada (mulai kosong).";
        return false;
    }

    std::string content;
    char buf[1024];
    while (size_t n = std::fread(buf, 1, sizeof(buf), f)) {
        content.append(buf, n);
    }
    std::fclose(f);

    outRules.clear();
    uint64_t maxId = 0;

    const size_t rulesPos = content.find("\"rules\"");
    size_t cursor = (rulesPos != std::string::npos) ? rulesPos : 0;

    while (true) {
        const size_t openBrace = content.find('{', cursor);
        if (openBrace == std::string::npos) break;
        const size_t closeBrace = FindMatchingBrace(content, openBrace, '{', '}');
        if (closeBrace == std::string::npos) break;

        const std::string obj = content.substr(openBrace, closeBrace - openBrace + 1);
        cursor = closeBrace + 1;

        double modelVal = 0.0;
        if (!ExtractNumber(obj, "model_id", modelVal)) continue;

        RemoveRule r;
        double idVal = 0.0, xVal = 0.0, yVal = 0.0, zVal = 0.0, radVal = 15.0;
        if (ExtractNumber(obj, "id", idVal) && idVal > 0.0) r.id = static_cast<uint64_t>(idVal);
        else r.id = maxId + 1;
        if (r.id > maxId) maxId = r.id;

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

    if (outNextId) *outNextId = maxId + 1;
    return true;
}

bool SaveMapsAtomic(const std::string& dataRoot,
                    const std::vector<MapProject>& maps,
                    std::string* outError) {
    std::ostringstream oss;
    oss << "{\n  \"version\": 1,\n  \"maps\": [\n";
    for (size_t i = 0; i < maps.size(); ++i) {
        const MapProject& m = maps[i];
        oss << "    {\n";
        oss << "      \"id\": " << m.id << ",\n";
        oss << "      \"name\": \"" << EscapeJson(m.name) << "\",\n";
        oss << "      \"objects\": [\n";
        for (size_t j = 0; j < m.objects.size(); ++j) {
            const PlacedObject& o = m.objects[j];
            oss << "        {\n";
            oss << "          \"id\": " << o.id << ",\n";
            oss << "          \"model_id\": " << o.modelId << ",\n";
            oss << "          \"name\": \"" << EscapeJson(o.name) << "\",\n";
            oss << "          \"category\": \"" << EscapeJson(o.category) << "\",\n";
            oss << "          \"x\": " << o.pos.x << ",\n";
            oss << "          \"y\": " << o.pos.y << ",\n";
            oss << "          \"z\": " << o.pos.z << ",\n";
            oss << "          \"rx\": " << o.rot.x << ",\n";
            oss << "          \"ry\": " << o.rot.y << ",\n";
            oss << "          \"rz\": " << o.rot.z << ",\n";
            oss << "          \"scale\": " << o.scale << "\n";
            oss << "        }" << (j + 1 < m.objects.size() ? "," : "") << "\n";
        }
        oss << "      ]\n";
        oss << "    }" << (i + 1 < maps.size() ? "," : "") << "\n";
    }
    oss << "  ]\n}\n";
    return WriteFileAtomic(MakeMapsJsonPath(dataRoot), oss.str(), outError);
}

bool LoadMapsFromJson(const std::string& dataRoot,
                      std::vector<MapProject>& outMaps,
                      uint64_t* outNextMapId,
                      uint64_t* outNextObjId,
                      std::string* outError) {
    const std::string path = MakeMapsJsonPath(dataRoot);
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        outMaps.clear();
        if (outNextMapId) *outNextMapId = 1;
        if (outNextObjId) *outNextObjId = 1;
        if (outError) *outError = "maps.json belum ada.";
        return false;
    }

    std::string content;
    char buf[1024];
    while (size_t n = std::fread(buf, 1, sizeof(buf), f)) {
        content.append(buf, n);
    }
    std::fclose(f);

    outMaps.clear();
    uint64_t maxMapId = 0;
    uint64_t maxObjId = 0;

    const size_t mapsKey = content.find("\"maps\"");
    if (mapsKey == std::string::npos) {
        if (outNextMapId) *outNextMapId = 1;
        if (outNextObjId) *outNextObjId = 1;
        return true;
    }
    const size_t mapsArrOpen = content.find('[', mapsKey);
    if (mapsArrOpen == std::string::npos) return false;
    const size_t mapsArrClose = FindMatchingBrace(content, mapsArrOpen, '[', ']');
    if (mapsArrClose == std::string::npos) return false;

    size_t mapCursor = mapsArrOpen + 1;
    while (mapCursor < mapsArrClose) {
        const size_t mOpen = content.find('{', mapCursor);
        if (mOpen == std::string::npos || mOpen >= mapsArrClose) break;
        const size_t mClose = FindMatchingBrace(content, mOpen, '{', '}');
        if (mClose == std::string::npos || mClose > mapsArrClose) break;
        mapCursor = mClose + 1;

        const std::string mapJson = content.substr(mOpen, mClose - mOpen + 1);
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
            const size_t oArrClose = (oArrOpen != std::string::npos) ? FindMatchingBrace(mapJson, oArrOpen, '[', ']') : std::string::npos;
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
                    double oid = 0.0, x = 0.0, y = 0.0, z = 0.0, rx = 0.0, ry = 0.0, rz = 0.0, sc = 1.0;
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
                    po.pos = { static_cast<float>(x), static_cast<float>(y), static_cast<float>(z) };
                    po.rot = { static_cast<float>(rx), static_cast<float>(ry), static_cast<float>(rz) };
                    po.scale = (sc >= 0.05 && sc <= 10.0) ? static_cast<float>(sc) : 1.0f;
                    m.objects.push_back(po);
                }
            }
        }
        outMaps.push_back(m);
    }

    if (outNextMapId) *outNextMapId = maxMapId + 1;
    if (outNextObjId) *outNextObjId = maxObjId + 1;
    return true;
}

} // namespace damz::rmobj
