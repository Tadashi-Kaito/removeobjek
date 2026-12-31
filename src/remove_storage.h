#pragma once

#include "remove_state.h"
#include <string>
#include <vector>

namespace damz::rmobj {

std::string MakeRemovedJsonPath(const std::string& dataRoot);
bool SaveRulesAtomic(const std::string& dataRoot,
                     const std::vector<RemoveRule>& rules,
                     std::string* outError = nullptr);
bool LoadRulesFromJson(const std::string& dataRoot,
                       std::vector<RemoveRule>& outRules,
                       uint64_t* outNextId = nullptr,
                       std::string* outError = nullptr);

} // namespace damz::rmobj
