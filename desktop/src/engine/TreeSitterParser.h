#pragma once

#include "core/Models.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace codelabe::engine {

struct ParseOutput {
    std::vector<core::Symbol> symbols;
    std::vector<std::pair<std::string, std::string>> rawCallPairs;    // callerQname -> calleeName
    std::vector<std::pair<std::string, std::string>> rawInheritPairs; // derivedQname -> baseTypeName
};

class TreeSitterParser {
public:
    TreeSitterParser() = default;

    static std::string normalizeCodeBody(std::string_view code);
    static std::string computeBodyHash(std::string_view code);
    static std::string stripTemplateArgs(std::string_view typeName);

    ParseOutput parseCppSource(int64_t projectId, int64_t fileId, std::string_view source) const;
    ParseOutput parseCmakeSource(int64_t projectId, int64_t fileId, std::string_view source) const;
    ParseOutput parseFile(int64_t projectId, int64_t fileId, const std::filesystem::path& absPath) const;
};

} // namespace codelabe::engine
