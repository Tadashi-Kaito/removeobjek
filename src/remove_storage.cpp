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

} // namespace

std::string MakeRemovedJsonPath(const std::string& dataRoot) {
    if (dataRoot.empty()) return "removed.json";
    return dataRoot + "/removed.json";
}

bool SaveRulesAtomic(const std::string& dataRoot,
                     const std::vector<RemoveRule>& rules,
                     std::string* outError) {
    const std::string path = MakeRemovedJsonPath(dataRoot);
    const std::string tmpPath = path + ".tmp";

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

    FILE* f = std::fopen(tmpPath.c_str(), "wb");
    if (!f) {
        if (outError) *outError = "Gagal membuka file temp: " + tmpPath;
        return false;
    }
    const std::string content = oss.str();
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
        if (outError) *outError = "Gagal rename atomic ke removed.json.";
        return false;
    }
    return true;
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
        const size_t closeBrace = content.find('}', openBrace + 1);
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

} // namespace damz::rmobj
