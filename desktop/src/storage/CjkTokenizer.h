#pragma once

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace codelabe::storage {

namespace detail {

inline bool isCjkCodepoint(uint32_t cp) noexcept {
    return (cp >= 0x3400 && cp <= 0x4DBF) ||
           (cp >= 0x4E00 && cp <= 0x9FFF) ||
           (cp >= 0xF900 && cp <= 0xFAFF);
}

inline void appendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

inline std::vector<uint32_t> decodeUtf8Normalized(std::string_view text) {
    std::vector<uint32_t> cps;
    cps.reserve(text.size());

    size_t i = 0;
    const size_t n = text.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        uint32_t cp = 0;
        size_t len = 1;

        if ((c & 0x80) == 0) {
            cp = c;
            len = 1;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < n) {
            cp = ((c & 0x1F) << 6) |
                 (static_cast<unsigned char>(text[i + 1]) & 0x3F);
            len = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < n) {
            cp = ((c & 0x0F) << 12) |
                 ((static_cast<unsigned char>(text[i + 1]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(text[i + 2]) & 0x3F);
            len = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < n) {
            cp = ((c & 0x07) << 18) |
                 ((static_cast<unsigned char>(text[i + 1]) & 0x3F) << 12) |
                 ((static_cast<unsigned char>(text[i + 2]) & 0x3F) << 6) |
                 (static_cast<unsigned char>(text[i + 3]) & 0x3F);
            len = 4;
        } else {
            // Invalid UTF-8 byte; skip safely
            ++i;
            continue;
        }

        // Normalize full-width ASCII and ideographic space
        if (cp == 0x3000) {
            cp = 0x20;
        } else if (cp >= 0xFF01 && cp <= 0xFF5E) {
            cp -= 0xFEE0;
        }

        cps.push_back(cp);
        i += len;
    }
    return cps;
}

inline bool isAsciiTechChar(uint32_t cp) noexcept {
    return (cp >= '0' && cp <= '9') ||
           (cp >= 'A' && cp <= 'Z') ||
           (cp >= 'a' && cp <= 'z') ||
           cp == '_';
}

inline std::string quoteFtsToken(const std::string& tok) {
    std::string quoted;
    quoted.reserve(tok.size() + 2);
    quoted.push_back('"');
    for (char ch : tok) {
        if (ch == '"') {
            quoted.push_back('"');
        }
        quoted.push_back(ch);
    }
    quoted.push_back('"');
    return quoted;
}

}  // namespace detail

struct DualTrackTokens {
    std::vector<std::string> cjkBigrams;
    std::vector<std::string> techTokens;
};

/**
 * Extracts overlapping CJK 2-grams ("断线重连" -> "断线", "线重", "重连")
 * alongside normalized ASCII symbol subtokens for exact code matching.
 */
inline DualTrackTokens tokenizeCjkAndSymbols(std::string_view text) {
    DualTrackTokens out;
    const auto cps = detail::decodeUtf8Normalized(text);

    std::unordered_set<std::string> seenCjk;
    std::unordered_set<std::string> seenTech;

    std::vector<uint32_t> cjkRun;
    std::string techRun;

    auto flushCjk = [&]() {
        if (cjkRun.empty()) {
            return;
        }
        if (cjkRun.size() == 1) {
            std::string single;
            detail::appendUtf8(single, cjkRun[0]);
            if (seenCjk.insert(single).second) {
                out.cjkBigrams.push_back(std::move(single));
            }
        } else {
            for (size_t i = 0; i + 1 < cjkRun.size(); ++i) {
                std::string bigram;
                detail::appendUtf8(bigram, cjkRun[i]);
                detail::appendUtf8(bigram, cjkRun[i + 1]);
                if (seenCjk.insert(bigram).second) {
                    out.cjkBigrams.push_back(std::move(bigram));
                }
            }
        }
        cjkRun.clear();
    };

    auto flushTech = [&]() {
        if (techRun.empty()) {
            return;
        }
        if (seenTech.insert(techRun).second) {
            out.techTokens.push_back(techRun);
        }
        techRun.clear();
    };

    for (uint32_t cp : cps) {
        if (detail::isCjkCodepoint(cp)) {
            flushTech();
            cjkRun.push_back(cp);
        } else if (detail::isAsciiTechChar(cp)) {
            flushCjk();
            techRun.push_back(static_cast<char>(
                std::tolower(static_cast<unsigned char>(cp))));
        } else {
            flushCjk();
            flushTech();
        }
    }
    flushCjk();
    flushTech();
    return out;
}

/**
 * Expands raw document/symbol text with space-separated CJK overlapping bigrams
 * so SQLite FTS5 unicode61 indexes every 2-char Chinese phrase cleanly.
 */
inline std::string expandCjkBigramForFts(std::string_view raw) {
    const auto tokens = tokenizeCjkAndSymbols(raw);
    std::string expanded;
    expanded.reserve(raw.size() + tokens.cjkBigrams.size() * 8 + 16);
    expanded.append(raw);

    if (!tokens.cjkBigrams.empty()) {
        expanded.push_back('\n');
        for (size_t i = 0; i < tokens.cjkBigrams.size(); ++i) {
            if (i > 0) {
                expanded.push_back(' ');
            }
            expanded.append(tokens.cjkBigrams[i]);
        }
    }
    return expanded;
}

/**
 * Builds a safe SQLite FTS5 MATCH expression combining overlapping CJK bigrams
 * and prefix-capable exact ASCII symbol tokens.
 */
inline std::string buildDualTrackFtsQuery(std::string_view raw) {
    const auto tokens = tokenizeCjkAndSymbols(raw);
    std::vector<std::string> clauses;
    clauses.reserve(tokens.cjkBigrams.size() + tokens.techTokens.size());

    constexpr size_t kMaxClauses = 12;
    for (const auto& bg : tokens.cjkBigrams) {
        if (clauses.size() >= kMaxClauses) {
            break;
        }
        clauses.push_back(detail::quoteFtsToken(bg));
    }
    for (const auto& tk : tokens.techTokens) {
        if (clauses.size() >= kMaxClauses) {
            break;
        }
        if (tk.size() >= 2) {
            clauses.push_back(detail::quoteFtsToken(tk) + "*");
        } else {
            clauses.push_back(detail::quoteFtsToken(tk));
        }
    }

    if (clauses.empty()) {
        return {};
    }

    std::string query;
    for (size_t i = 0; i < clauses.size(); ++i) {
        if (i > 0) {
            query.append(" AND ");
        }
        query.append(clauses[i]);
    }
    return query;
}

}  // namespace codelabe::storage
