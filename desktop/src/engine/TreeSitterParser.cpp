#include "engine/TreeSitterParser.h"

#include <tree_sitter/api.h>

#include <cctype>
#include <fstream>
#include <iomanip>
#include <sstream>

extern "C" {
const TSLanguage* tree_sitter_cpp();
const TSLanguage* tree_sitter_cmake();
}

namespace codelabe::engine {

namespace {

std::string sliceNode(TSNode node, std::string_view source) {
    const uint32_t start = ts_node_start_byte(node);
    const uint32_t end = ts_node_end_byte(node);
    if (start >= source.size() || end > source.size() || end < start) {
        return {};
    }
    return std::string(source.substr(start, end - start));
}

std::string extractDeclaratorName(TSNode node, std::string_view source) {
    const std::string_view type = ts_node_type(node);
    if (type == "identifier" || type == "field_identifier" ||
        type == "qualified_identifier" || type == "destructor_name" ||
        type == "operator_name" || type == "type_identifier") {
        return sliceNode(node, source);
    }

    TSNode decl = ts_node_child_by_field_name(node, "declarator", 10);
    if (!ts_node_is_null(decl)) {
        return extractDeclaratorName(decl, source);
    }

    const uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i) {
        std::string found = extractDeclaratorName(ts_node_named_child(node, i), source);
        if (!found.empty()) return found;
    }
    return {};
}

void collectCalls(TSNode node, std::string_view source, const std::string& callerQname, ParseOutput& out) {
    const std::string_view type = ts_node_type(node);
    if (type == "call_expression") {
        TSNode fn = ts_node_child_by_field_name(node, "function", 8);
        if (!ts_node_is_null(fn)) {
            std::string callee = sliceNode(fn, source);
            if (!callee.empty()) {
                out.rawCallPairs.emplace_back(callerQname, std::move(callee));
            }
        }
    }
    const uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i) {
        collectCalls(ts_node_named_child(node, i), source, callerQname, out);
    }
}

void walkCppNode(
    TSNode node,
    int64_t projectId,
    int64_t fileId,
    std::string_view source,
    const std::string& scopePrefix,
    ParseOutput& out
) {
    const std::string_view type = ts_node_type(node);

    if (type == "namespace_definition") {
        TSNode nameNode = ts_node_child_by_field_name(node, "name", 4);
        std::string nsName = ts_node_is_null(nameNode) ? "(anonymous)" : sliceNode(nameNode, source);
        std::string nextScope = scopePrefix.empty() ? nsName : scopePrefix + "::" + nsName;
        const uint32_t count = ts_node_named_child_count(node);
        for (uint32_t i = 0; i < count; ++i) {
            walkCppNode(ts_node_named_child(node, i), projectId, fileId, source, nextScope, out);
        }
        return;
    }

    if (type == "class_specifier" || type == "struct_specifier") {
        TSNode nameNode = ts_node_child_by_field_name(node, "name", 4);
        if (!ts_node_is_null(nameNode)) {
            std::string shortName = sliceNode(nameNode, source);
            std::string qname = scopePrefix.empty() ? shortName : scopePrefix + "::" + shortName;
            std::string body = sliceNode(node, source);

            core::Symbol sym;
            sym.projectId = projectId;
            sym.fileId = fileId;
            sym.qualifiedName = qname;
            sym.shortName = shortName;
            sym.kind = (type == "class_specifier") ? "class" : "struct";
            sym.signature = sym.kind + " " + shortName;
            sym.startLine = static_cast<int>(ts_node_start_point(node).row) + 1;
            sym.endLine = static_cast<int>(ts_node_end_point(node).row) + 1;
            sym.bodyHash = TreeSitterParser::computeBodyHash(body);
            out.symbols.push_back(std::move(sym));

            const uint32_t count = ts_node_named_child_count(node);
            for (uint32_t i = 0; i < count; ++i) {
                walkCppNode(ts_node_named_child(node, i), projectId, fileId, source, qname, out);
            }
            return;
        }
    }

    if (type == "function_definition") {
        TSNode decl = ts_node_child_by_field_name(node, "declarator", 10);
        TSNode bodyNode = ts_node_child_by_field_name(node, "body", 4);
        if (!ts_node_is_null(decl)) {
            std::string name = extractDeclaratorName(decl, source);
            if (!name.empty()) {
                std::string qname = (name.find("::") != std::string::npos || scopePrefix.empty())
                    ? (scopePrefix.empty() ? name : (name.starts_with(scopePrefix) ? name : scopePrefix + "::" + name))
                    : (scopePrefix + "::" + name);

                std::string bodyText = ts_node_is_null(bodyNode)
                    ? sliceNode(node, source)
                    : sliceNode(bodyNode, source);

                core::Symbol sym;
                sym.projectId = projectId;
                sym.fileId = fileId;
                sym.qualifiedName = qname;
                sym.shortName = name;
                sym.kind = (qname.find("::") != std::string::npos) ? "method" : "function";
                sym.signature = sliceNode(decl, source);
                sym.startLine = static_cast<int>(ts_node_start_point(node).row) + 1;
                sym.endLine = static_cast<int>(ts_node_end_point(node).row) + 1;
                sym.bodyHash = TreeSitterParser::computeBodyHash(bodyText);
                out.symbols.push_back(sym);

                if (!ts_node_is_null(bodyNode)) {
                    collectCalls(bodyNode, source, sym.qualifiedName, out);
                }
                return;
            }
        }
    }

    const uint32_t count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < count; ++i) {
        walkCppNode(ts_node_named_child(node, i), projectId, fileId, source, scopePrefix, out);
    }
}

} // namespace

std::string TreeSitterParser::normalizeCodeBody(std::string_view code) {
    std::string out;
    out.reserve(code.size());

    bool inLineComment = false;
    bool inBlockComment = false;
    bool inDoubleQuote = false;
    bool inSingleQuote = false;
    bool escapeNext = false;
    bool lastWasSpace = true;

    for (std::size_t i = 0; i < code.size(); ++i) {
        const char c = code[i];
        const char next = (i + 1 < code.size()) ? code[i + 1] : '\0';

        if (inLineComment) {
            if (c == '\n') {
                inLineComment = false;
                if (!lastWasSpace) {
                    out.push_back(' ');
                    lastWasSpace = true;
                }
            }
            continue;
        }
        if (inBlockComment) {
            if (c == '*' && next == '/') {
                inBlockComment = false;
                ++i;
            }
            continue;
        }
        if (inDoubleQuote) {
            out.push_back(c);
            lastWasSpace = false;
            if (escapeNext) {
                escapeNext = false;
            } else if (c == '\\') {
                escapeNext = true;
            } else if (c == '"') {
                inDoubleQuote = false;
            }
            continue;
        }
        if (inSingleQuote) {
            out.push_back(c);
            lastWasSpace = false;
            if (escapeNext) {
                escapeNext = false;
            } else if (c == '\\') {
                escapeNext = true;
            } else if (c == '\'') {
                inSingleQuote = false;
            }
            continue;
        }

        if (c == '"') {
            inDoubleQuote = true;
            escapeNext = false;
            out.push_back(c);
            lastWasSpace = false;
            continue;
        }
        if (c == '\'') {
            inSingleQuote = true;
            escapeNext = false;
            out.push_back(c);
            lastWasSpace = false;
            continue;
        }
        if (c == '/' && next == '/') {
            inLineComment = true;
            ++i;
            continue;
        }
        if (c == '/' && next == '*') {
            inBlockComment = true;
            ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!lastWasSpace) {
                out.push_back(' ');
                lastWasSpace = true;
            }
            continue;
        }

        out.push_back(c);
        lastWasSpace = false;
    }

    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::string TreeSitterParser::computeBodyHash(std::string_view code) {
    const std::string normalized = normalizeCodeBody(code);
    uint32_t hash = 0x811c9dc5u;
    for (unsigned char c : normalized) {
        hash ^= c;
        hash *= 0x01000193u;
    }
    std::ostringstream oss;
    oss << std::hex << std::setfill('0') << std::setw(8) << hash;
    return oss.str();
}

ParseOutput TreeSitterParser::parseCppSource(int64_t projectId, int64_t fileId, std::string_view source) const {
    ParseOutput output;
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_cpp());

    TSTree* tree = ts_parser_parse_string(
        parser,
        nullptr,
        source.data(),
        static_cast<uint32_t>(source.size())
    );
    if (tree) {
        walkCppNode(ts_tree_root_node(tree), projectId, fileId, source, "", output);
        ts_tree_delete(tree);
    }
    ts_parser_delete(parser);
    return output;
}

ParseOutput TreeSitterParser::parseCmakeSource(int64_t projectId, int64_t fileId, std::string_view source) const {
    ParseOutput output;
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_cmake());

    TSTree* tree = ts_parser_parse_string(
        parser,
        nullptr,
        source.data(),
        static_cast<uint32_t>(source.size())
    );
    if (tree) {
        TSNode root = ts_tree_root_node(tree);
        const uint32_t count = ts_node_named_child_count(root);
        for (uint32_t i = 0; i < count; ++i) {
            TSNode child = ts_node_named_child(root, i);
            if (std::string_view(ts_node_type(child)) == "normal_command") {
                std::string text = sliceNode(child, source);
                if (text.starts_with("add_library") || text.starts_with("add_executable") || text.starts_with("qt_add_executable")) {
                    core::Symbol sym;
                    sym.projectId = projectId;
                    sym.fileId = fileId;
                    sym.qualifiedName = "cmake::target_L" + std::to_string(ts_node_start_point(child).row + 1);
                    sym.shortName = text.substr(0, std::min<std::size_t>(36, text.find('\n')));
                    sym.kind = "target";
                    sym.signature = sym.shortName;
                    sym.startLine = static_cast<int>(ts_node_start_point(child).row) + 1;
                    sym.endLine = static_cast<int>(ts_node_end_point(child).row) + 1;
                    sym.bodyHash = computeBodyHash(text);
                    output.symbols.push_back(std::move(sym));
                }
            }
        }
        ts_tree_delete(tree);
    }
    ts_parser_delete(parser);
    return output;
}

ParseOutput TreeSitterParser::parseFile(int64_t projectId, int64_t fileId, const std::filesystem::path& absPath) const {
    std::ifstream in(absPath, std::ios::binary);
    if (!in) return {};
    std::ostringstream oss;
    oss << in.rdbuf();
    const std::string content = oss.str();

    if (absPath.filename() == "CMakeLists.txt" || absPath.extension() == ".cmake") {
        return parseCmakeSource(projectId, fileId, content);
    }
    return parseCppSource(projectId, fileId, content);
}

} // namespace codelabe::engine
