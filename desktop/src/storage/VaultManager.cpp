#include "storage/VaultManager.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace codelabe::storage {

namespace {

std::string trimAscii(std::string_view sv) {
    std::size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    std::size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string stripQuotes(std::string s) {
    if (s.size() >= 2 &&
        ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

bool isSourceLikePath(std::string_view token) {
    if (token.empty() || token.find("://") != std::string_view::npos) return false;
    if (token == "CMakeLists.txt" || token.ends_with("/CMakeLists.txt")) return true;
    static const std::vector<std::string_view> kExts = {
        ".h", ".hpp", ".hh", ".hxx", ".c", ".cc", ".cpp", ".cxx", ".cmake"
    };
    for (auto ext : kExts) {
        if (token.size() > ext.size() && token.ends_with(ext)) return true;
    }
    return false;
}

bool isLikelyCppSymbol(std::string_view token) {
    if (token.size() < 3 || token.size() > 120) return false;
    if (token.find('/') != std::string_view::npos || token.find('\\') != std::string_view::npos) return false;
    if (token.find(' ') != std::string_view::npos) return false;
    if (token.find("::") != std::string_view::npos) return true;

    // Require identifier characters (and optional trailing "()")
    std::string_view core = token;
    if (core.ends_with("()")) core.remove_suffix(2);
    if (core.size() < 3) return false;
    if (!(std::isalpha(static_cast<unsigned char>(core.front())) || core.front() == '_')) return false;
    for (char c : core) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
    }
    return true;
}

std::string normalizeSymbolToken(std::string token) {
    token = trimAscii(token);
    if (token.ends_with("()")) token.resize(token.size() - 2);
    while (!token.empty() &&
           (token.back() == '.' || token.back() == ',' || token.back() == ';' || token.back() == ':')) {
        token.pop_back();
    }
    return token;
}

bool shouldSkipVaultDir(const std::filesystem::path& dirName) {
    const std::string s = dirName.string();
    return s == ".git" || s == ".obsidian" || s == ".trash" ||
           s == "attachments" || s == "assets" || s == "node_modules";
}

void parseFrontmatterBindings(
    std::string_view markdownBody,
    std::set<std::string>& filesOut,
    std::set<std::string>& symbolsOut
) {
    std::istringstream iss{std::string(markdownBody)};
    std::string line;
    if (!std::getline(iss, line) || trimAscii(line) != "---") {
        return;
    }

    enum class ActiveList { None, Files, Symbols };
    ActiveList active = ActiveList::None;

    auto pushInlineList = [&](const std::string& rawVal, std::set<std::string>& target, bool isSym) {
        std::string v = trimAscii(rawVal);
        if (v.size() >= 2 && v.front() == '[' && v.back() == ']') {
            v = v.substr(1, v.size() - 2);
        }
        std::stringstream ss(v);
        std::string item;
        while (std::getline(ss, item, ',')) {
            std::string clean = stripQuotes(trimAscii(item));
            if (isSym) clean = normalizeSymbolToken(clean);
            if (!clean.empty()) target.insert(clean);
        }
    };

    while (std::getline(iss, line)) {
        const std::string trimmed = trimAscii(line);
        if (trimmed == "---" || trimmed == "...") break;
        if (trimmed.empty() || trimmed.starts_with('#')) continue;

        if (trimmed.starts_with("- ")) {
            std::string item = stripQuotes(trimAscii(trimmed.substr(2)));
            if (active == ActiveList::Files && !item.empty()) {
                filesOut.insert(item);
            } else if (active == ActiveList::Symbols) {
                item = normalizeSymbolToken(item);
                if (!item.empty()) symbolsOut.insert(item);
            }
            continue;
        }

        const auto colon = trimmed.find(':');
        if (colon == std::string::npos) {
            active = ActiveList::None;
            continue;
        }

        const std::string key = trimAscii(std::string_view(trimmed).substr(0, colon));
        const std::string val = trimAscii(std::string_view(trimmed).substr(colon + 1));
        if (key == "bind_files" || key == "files" || key == "code_files") {
            active = ActiveList::Files;
            if (!val.empty()) pushInlineList(val, filesOut, false);
        } else if (key == "bind_symbols" || key == "symbols" || key == "code_symbols") {
            active = ActiveList::Symbols;
            if (!val.empty()) pushInlineList(val, symbolsOut, true);
        } else {
            active = ActiveList::None;
        }
    }
}

} // namespace

VaultManager::VaultManager(std::filesystem::path vaultRoot)
    : vaultRoot_(std::move(vaultRoot)) {
    std::error_code ec;
    std::filesystem::create_directories(vaultRoot_, ec);
}

void VaultManager::setRoot(std::filesystem::path vaultRoot) {
    vaultRoot_ = std::move(vaultRoot);
    std::error_code ec;
    if (!vaultRoot_.empty()) {
        std::filesystem::create_directories(vaultRoot_, ec);
    }
}

std::optional<std::string> VaultManager::normalizeNoteRelPath(std::string_view rawPath) {
    std::string clean = trimAscii(rawPath);
    if (clean.empty()) return std::nullopt;
    if (clean.find('\0') != std::string::npos) return std::nullopt;

    std::replace(clean.begin(), clean.end(), '\\', '/');
    while (clean.starts_with("./")) {
        clean.erase(0, 2);
    }
    if (clean.empty() || clean.starts_with('/')) return std::nullopt;
    // Reject Windows drive letter prefixes (e.g. C:/...) or URI schemes
    if (clean.find(':') != std::string::npos) return std::nullopt;

    // Validate path segments strictly (no empty, ".", "..", or hidden control dirs)
    std::vector<std::string> segments;
    std::stringstream ss(clean);
    std::string seg;
    while (std::getline(ss, seg, '/')) {
        if (seg.empty() || seg == "." || seg == "..") {
            return std::nullopt;
        }
        segments.push_back(seg);
    }
    if (segments.empty()) return std::nullopt;

    std::string& filename = segments.back();
    const auto dotPos = filename.rfind('.');
    if (dotPos == std::string::npos) {
        filename += ".md";
    } else {
        std::string ext = filename.substr(dotPos);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        if (ext != ".md") {
            return std::nullopt;
        }
    }

    std::string normalized;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        if (i > 0) normalized.push_back('/');
        normalized += segments[i];
    }
    return normalized;
}

std::optional<std::filesystem::path> VaultManager::resolveSafeNotePath(const std::string& mdRelPath) const {
    if (vaultRoot_.empty()) return std::nullopt;
    const auto normalized = normalizeNoteRelPath(mdRelPath);
    if (!normalized.has_value()) return std::nullopt;

    std::error_code ec;
    const auto canonRoot = std::filesystem::weakly_canonical(vaultRoot_, ec);
    if (ec) return std::nullopt;
    const auto candidate = std::filesystem::weakly_canonical(canonRoot / *normalized, ec);
    if (ec) return std::nullopt;

    const auto relCheck = candidate.lexically_relative(canonRoot);
    if (relCheck.empty() || relCheck.is_absolute() || relCheck.generic_string().starts_with("..")) {
        return std::nullopt;
    }
    return candidate;
}

bool VaultManager::noteExists(const std::string& mdRelPath) const {
    const auto safe = resolveSafeNotePath(mdRelPath);
    if (!safe.has_value()) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(*safe, ec);
}

std::vector<std::string> VaultManager::extractCodeAnchors(std::string_view markdownBody) {
    static const std::regex kPattern(R"(code://([A-Za-z0-9_:.<>/-]+))");
    std::string text(markdownBody);
    std::set<std::string> uniqueAnchors;

    for (auto it = std::sregex_iterator(text.begin(), text.end(), kPattern);
         it != std::sregex_iterator(); ++it) {
        std::string qname = normalizeSymbolToken((*it)[1].str());
        if (!qname.empty()) {
            uniqueAnchors.insert(std::move(qname));
        }
    }
    return {uniqueAnchors.begin(), uniqueAnchors.end()};
}

ExtractedDocBindings VaultManager::extractBindings(std::string_view markdownBody) {
    ExtractedDocBindings result;
    result.codeAnchors = extractCodeAnchors(markdownBody);

    std::set<std::string> filesSet;
    std::set<std::string> symbolsSet;

    // 1. Parse optional Obsidian YAML frontmatter (bind_files / files / bind_symbols / symbols)
    parseFrontmatterBindings(markdownBody, filesSet, symbolsSet);

    // 2. Strip fenced code blocks (``` ... ```) so only inline prose references are matched
    std::string prose;
    prose.reserve(markdownBody.size());
    {
        std::istringstream iss{std::string(markdownBody)};
        std::string line;
        bool inFence = false;
        while (std::getline(iss, line)) {
            const std::string t = trimAscii(line);
            if (t.starts_with("```") || t.starts_with("~~~")) {
                inFence = !inFence;
                continue;
            }
            if (!inFence) {
                prose += line;
                prose.push_back('\n');
            }
        }
    }

    // 3. Extract inline backtick tokens (`src/engine/GitTracker.cpp`, `GitTracker::checkDocDrift`, `GraphDao`)
    static const std::regex kInlineCode(R"(`([^`\r\n]{2,128})`)");
    for (auto it = std::sregex_iterator(prose.begin(), prose.end(), kInlineCode);
         it != std::sregex_iterator(); ++it) {
        std::string tok = trimAscii((*it)[1].str());
        std::replace(tok.begin(), tok.end(), '\\', '/');
        if (tok.starts_with("code://")) continue;

        if (isSourceLikePath(tok)) {
            if (tok.starts_with("./")) tok.erase(0, 2);
            filesSet.insert(tok);
        } else if (isLikelyCppSymbol(tok)) {
            std::string sym = normalizeSymbolToken(tok);
            if (!sym.empty()) symbolsSet.insert(sym);
        }
    }

    // 4. Extract Markdown link targets pointing to source files ([desc](src/foo.cpp))
    static const std::regex kMdLink(R"(\[[^\]]+\]\(([^)\s]+)\))");
    for (auto it = std::sregex_iterator(prose.begin(), prose.end(), kMdLink);
         it != std::sregex_iterator(); ++it) {
        std::string target = (*it)[1].str();
        std::replace(target.begin(), target.end(), '\\', '/');
        const auto hashPos = target.find('#');
        if (hashPos != std::string::npos) target.resize(hashPos);
        if (target.starts_with("./")) target.erase(0, 2);
        if (isSourceLikePath(target)) {
            filesSet.insert(target);
        }
    }

    result.boundFiles.assign(filesSet.begin(), filesSet.end());
    result.boundSymbols.assign(symbolsSet.begin(), symbolsSet.end());
    return result;
}

std::string VaultManager::extractTitle(std::string_view markdownBody, const std::filesystem::path& fallbackPath) {
    std::istringstream iss{std::string(markdownBody)};
    std::string line;
    bool inFrontmatter = false;
    bool firstLine = true;
    while (std::getline(iss, line)) {
        const std::string t = trimAscii(line);
        if (firstLine && t == "---") {
            inFrontmatter = true;
            firstLine = false;
            continue;
        }
        firstLine = false;
        if (inFrontmatter) {
            if (t == "---" || t == "...") inFrontmatter = false;
            continue;
        }
        if (line.starts_with("# ")) {
            return trimAscii(line.substr(2));
        }
    }
    return fallbackPath.stem().string();
}

std::size_t VaultManager::scanAndSyncProject(
    int64_t projectId,
    const std::string& currentCommitOid,
    GraphDao& dao
) {
    std::size_t syncedCount = 0;
    std::error_code ec;
    if (vaultRoot_.empty() || !std::filesystem::exists(vaultRoot_, ec)) return 0;

    // Preload project files & symbols for fast zero-false-positive auto-binding
    const auto projectFiles = dao.listSourceFiles(projectId);
    const auto projectSymbols = dao.listSymbols(projectId);

    std::unordered_map<std::string, const core::SourceFile*> fileByRelPath;
    std::unordered_map<std::string, std::vector<const core::SourceFile*>> filesByBasename;
    for (const auto& sf : projectFiles) {
        fileByRelPath[sf.relPath] = &sf;
        filesByBasename[std::filesystem::path(sf.relPath).filename().string()].push_back(&sf);
    }

    std::unordered_map<std::string, const core::Symbol*> symByQname;
    std::unordered_map<std::string, std::vector<const core::Symbol*>> symsByShortName;
    std::unordered_map<int64_t, const core::Symbol*> primarySymByFileId;
    for (const auto& sym : projectSymbols) {
        symByQname[sym.qualifiedName] = &sym;
        symsByShortName[sym.shortName].push_back(&sym);
        auto it = primarySymByFileId.find(sym.fileId);
        if (it == primarySymByFileId.end() ||
            ((sym.kind == "class" || sym.kind == "struct") &&
             it->second->kind != "class" && it->second->kind != "struct")) {
            primarySymByFileId[sym.fileId] = &sym;
        }
    }

    auto resolveFile = [&](const std::string& candidate) -> const core::SourceFile* {
        if (auto it = fileByRelPath.find(candidate); it != fileByRelPath.end()) {
            return it->second;
        }
        // Suffix match (e.g. "engine/GitTracker.cpp" matching "src/engine/GitTracker.cpp")
        for (const auto& sf : projectFiles) {
            if (sf.relPath.size() > candidate.size() &&
                sf.relPath.ends_with("/" + candidate)) {
                return &sf;
            }
        }
        // Unique basename match (e.g. "GitTracker.cpp")
        const std::string base = std::filesystem::path(candidate).filename().string();
        if (auto it = filesByBasename.find(base); it != filesByBasename.end() && it->second.size() == 1) {
            return it->second.front();
        }
        return nullptr;
    };

    auto resolveSymbol = [&](const std::string& candidate) -> const core::Symbol* {
        if (auto it = symByQname.find(candidate); it != symByQname.end()) {
            return it->second;
        }
        // Suffix qualified match (e.g. "GitTracker::checkDocDrift" matching "codelabe::engine::GitTracker::checkDocDrift")
        if (candidate.find("::") != std::string::npos) {
            for (const auto& sym : projectSymbols) {
                if (sym.qualifiedName.size() > candidate.size() &&
                    sym.qualifiedName.ends_with("::" + candidate)) {
                    return &sym;
                }
            }
        }
        // Unique short name match (prefer class/struct over methods when short name matches)
        if (auto it = symsByShortName.find(candidate); it != symsByShortName.end()) {
            if (it->second.size() == 1) {
                return it->second.front();
            }
            for (const auto* s : it->second) {
                if (s->kind == "class" || s->kind == "struct") return s;
            }
        }
        return nullptr;
    };

    for (auto it = std::filesystem::recursive_directory_iterator(
             vaultRoot_, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (it->is_directory(ec) && shouldSkipVaultDir(it->path().filename())) {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || it->path().extension() != ".md") continue;

        const auto relPath = std::filesystem::relative(it->path(), vaultRoot_, ec).generic_string();
        if (ec || relPath.empty()) continue;

        const std::string body = readNoteMarkdown(relPath);

        core::Note note;
        note.projectId = projectId;
        note.mdRelPath = relPath;
        note.title = extractTitle(body, it->path());
        const int64_t noteId = dao.upsertNote(note, body);

        const auto existingAnchors = dao.listAnchorsForNote(noteId);
        std::unordered_map<std::string, core::NoteAnchor> existingByQname;
        for (const auto& existing : existingAnchors) {
            existingByQname[existing.anchoredQname] = existing;
        }

        const auto bindings = extractBindings(body);
        std::vector<core::NoteAnchor> anchors;
        std::unordered_set<std::string> emittedKeys;

        auto appendAnchor = [&](const std::string& qname, const core::Symbol* sym, std::optional<int64_t> fileIdOverride) {
            if (qname.empty() || !emittedKeys.insert(qname).second) return;

            core::NoteAnchor anchor;
            anchor.noteId = noteId;
            anchor.anchoredQname = qname;
            if (sym) {
                anchor.symbolId = sym->id;
                anchor.fileId = sym->fileId;
            } else if (fileIdOverride) {
                anchor.fileId = fileIdOverride;
            }

            if (auto exIt = existingByQname.find(qname); exIt != existingByQname.end()) {
                // Preserve historical anchor baseline so GitTracker::checkDocDrift detects drift accurately
                anchor.anchoredCommit = exIt->second.anchoredCommit;
                anchor.anchoredBodyHash = exIt->second.anchoredBodyHash;
                anchor.isDrifted = exIt->second.isDrifted;
                anchor.driftSummary = exIt->second.driftSummary;
            } else {
                anchor.anchoredCommit = currentCommitOid;
                if (sym) {
                    anchor.anchoredBodyHash = sym->bodyHash;
                }
            }
            anchors.push_back(std::move(anchor));
        };

        // 1. Explicit code:// anchors (kept even when symbol is deleted so Doc-Drift flags deletion)
        for (const auto& qname : bindings.codeAnchors) {
            appendAnchor(qname, resolveSymbol(qname), std::nullopt);
        }

        // 2. Frontmatter & inline backtick symbol bindings (only kept when matched to a real project symbol)
        for (const auto& symTok : bindings.boundSymbols) {
            if (const auto* sym = resolveSymbol(symTok)) {
                appendAnchor(sym->qualifiedName, sym, std::nullopt);
            }
        }

        // 3. Frontmatter & inline file path bindings (mapped to the file's primary symbol + file_id)
        for (const auto& fileTok : bindings.boundFiles) {
            if (const auto* sf = resolveFile(fileTok)) {
                if (auto pIt = primarySymByFileId.find(sf->id); pIt != primarySymByFileId.end()) {
                    appendAnchor(pIt->second->qualifiedName, pIt->second, sf->id);
                } else {
                    appendAnchor("file:" + sf->relPath, nullptr, sf->id);
                }
            }
        }

        dao.replaceNoteAnchors(noteId, anchors);
        ++syncedCount;
    }

    return syncedCount;
}

std::string VaultManager::readNoteMarkdown(const std::string& mdRelPath) const {
    const auto fullPath = resolveSafeNotePath(mdRelPath);
    if (!fullPath.has_value()) return {};
    std::ifstream in(*fullPath, std::ios::binary);
    if (!in) return {};
    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}

void VaultManager::writeNoteMarkdown(const std::string& mdRelPath, const std::string& content) const {
    const auto fullPath = resolveSafeNotePath(mdRelPath);
    if (!fullPath.has_value()) {
        throw std::invalid_argument("Invalid or unsafe Markdown vault path: " + mdRelPath);
    }
    if (fullPath->has_parent_path()) {
        std::filesystem::create_directories(fullPath->parent_path());
    }
    std::ofstream out(*fullPath, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("Failed to open Markdown file for writing: " + fullPath->string());
    }
    out << content;
}

} // namespace codelabe::storage
