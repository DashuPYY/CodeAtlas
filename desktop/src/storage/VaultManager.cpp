#include "storage/VaultManager.h"

#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <unordered_map>

namespace codelabe::storage {

VaultManager::VaultManager(std::filesystem::path vaultRoot)
    : vaultRoot_(std::move(vaultRoot)) {
    std::filesystem::create_directories(vaultRoot_);
}

std::vector<std::string> VaultManager::extractCodeAnchors(std::string_view markdownBody) {
    static const std::regex kPattern(R"(code://([A-Za-z0-9_:.<>/-]+))");
    std::string text(markdownBody);
    std::set<std::string> uniqueAnchors;

    for (auto it = std::sregex_iterator(text.begin(), text.end(), kPattern);
         it != std::sregex_iterator(); ++it) {
        std::string qname = (*it)[1].str();
        while (!qname.empty() && (qname.back() == '.' || qname.back() == ',' || qname.back() == ';' || qname.back() == ':')) {
            qname.pop_back();
        }
        if (!qname.empty()) {
            uniqueAnchors.insert(std::move(qname));
        }
    }
    return {uniqueAnchors.begin(), uniqueAnchors.end()};
}

std::string VaultManager::extractTitle(std::string_view markdownBody, const std::filesystem::path& fallbackPath) {
    std::istringstream iss{std::string(markdownBody)};
    std::string line;
    while (std::getline(iss, line)) {
        if (line.starts_with("# ")) {
            return line.substr(2);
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
    if (!std::filesystem::exists(vaultRoot_)) return 0;

    for (const auto& entry : std::filesystem::recursive_directory_iterator(vaultRoot_)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".md") continue;

        const auto relPath = std::filesystem::relative(entry.path(), vaultRoot_).generic_string();
        const std::string body = readNoteMarkdown(relPath);

        core::Note note;
        note.projectId = projectId;
        note.mdRelPath = relPath;
        note.title = extractTitle(body, entry.path());
        const int64_t noteId = dao.upsertNote(note, body);

        const auto existingAnchors = dao.listAnchorsForNote(noteId);
        std::unordered_map<std::string, core::NoteAnchor> existingByQname;
        for (const auto& existing : existingAnchors) {
            existingByQname[existing.anchoredQname] = existing;
        }

        const auto anchorQnames = extractCodeAnchors(body);
        std::vector<core::NoteAnchor> anchors;
        anchors.reserve(anchorQnames.size());

        for (const auto& qname : anchorQnames) {
            core::NoteAnchor anchor;
            anchor.noteId = noteId;
            anchor.anchoredQname = qname;

            const auto sym = dao.findSymbolByQname(projectId, qname);
            if (sym) {
                anchor.symbolId = sym->id;
                anchor.fileId = sym->fileId;
            }

            if (auto it = existingByQname.find(qname); it != existingByQname.end()) {
                // Preserve historical anchor baseline so GitTracker::checkDocDrift can detect changes
                anchor.anchoredCommit = it->second.anchoredCommit;
                anchor.anchoredBodyHash = it->second.anchoredBodyHash;
                anchor.isDrifted = it->second.isDrifted;
                anchor.driftSummary = it->second.driftSummary;
            } else {
                anchor.anchoredCommit = currentCommitOid;
                if (sym) {
                    anchor.anchoredBodyHash = sym->bodyHash;
                }
            }
            anchors.push_back(std::move(anchor));
        }

        dao.replaceNoteAnchors(noteId, anchors);
        ++syncedCount;
    }

    return syncedCount;
}

std::string VaultManager::readNoteMarkdown(const std::string& mdRelPath) const {
    const auto fullPath = vaultRoot_ / mdRelPath;
    std::ifstream in(fullPath, std::ios::binary);
    if (!in) return {};
    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}

void VaultManager::writeNoteMarkdown(const std::string& mdRelPath, const std::string& content) const {
    const auto fullPath = vaultRoot_ / mdRelPath;
    if (fullPath.has_parent_path()) {
        std::filesystem::create_directories(fullPath.parent_path());
    }
    std::ofstream out(fullPath, std::ios::binary | std::ios::trunc);
    out << content;
}

} // namespace codelabe::storage
