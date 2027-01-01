#pragma once

#include "remove_state.h"
#include <string>
#include <vector>

namespace damz::rmobj {

std::string SanitizeMapFileName(const std::string& mapName);
std::string MakeMapsJsonPath(const std::string& dataRoot);
std::string MakeMapFilePath(const std::string& dataRoot, const std::string& mapName);

// Saves all maps AND removed-object rules together into maps.json
// (no separate removed.json is written).
bool SaveMapsAtomic(const std::string& dataRoot,
                    const std::vector<MapProject>& maps,
                    const std::vector<RemoveRule>& rules,
                    std::string* outError = nullptr);

// Saves a single map (plus removed-object rules) into <dataRoot>/<MapName>.json.
bool SaveMapFileAtomic(const std::string& dataRoot,
                       const MapProject& map,
                       const std::vector<RemoveRule>& rules,
                       std::string* outError = nullptr);

bool DeleteMapFile(const std::string& dataRoot, const std::string& mapName);

// Loads maps AND removed-object rules from maps.json.
// Falls back to legacy removed.json once if maps.json has no "rules" section yet.
bool LoadMapsFromJson(const std::string& dataRoot,
                      std::vector<MapProject>& outMaps,
                      std::vector<RemoveRule>& outRules,
                      uint64_t* outNextMapId = nullptr,
                      uint64_t* outNextObjId = nullptr,
                      uint64_t* outNextRuleId = nullptr,
                      std::string* outError = nullptr);

} // namespace damz::rmobj
