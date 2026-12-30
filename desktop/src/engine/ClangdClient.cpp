#include "engine/ClangdClient.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace codelabe::engine {

namespace {

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

std::string toLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string detectCompileCommandsDir(const std::filesystem::path& repoRoot) {
    const std::vector<std::filesystem::path> candidates = {
        repoRoot,
        repoRoot / "build",
        repoRoot / "out" / "build",
        repoRoot / "cmake-build-debug",
        repoRoot / "cmake-build-release"
    };
    for (const auto& dir : candidates) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(dir / "compile_commands.json", ec)) {
            return dir.string();
        }
    }
    return {};
}

std::string readFileText(const std::filesystem::path& absPath) {
    std::ifstream ifs(absPath, std::ios::binary);
    if (!ifs.is_open()) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

int resolveIdentifierCharacter(const std::string& fileText, int lineZeroBased, int requestedChar, const std::string& symbolShortName) {
    if (requestedChar > 0) return requestedChar;

    std::istringstream iss(fileText);
    std::string lineText;
    int currentLine = 0;
    while (std::getline(iss, lineText)) {
        if (currentLine == lineZeroBased) {
            if (!symbolShortName.empty()) {
                const auto pos = lineText.find(symbolShortName);
                if (pos != std::string::npos) {
                    return static_cast<int>(pos);
                }
            }
            // Fallback: skip leading whitespace and class/struct keywords
            std::size_t idx = 0;
            while (idx < lineText.size() && std::isspace(static_cast<unsigned char>(lineText[idx]))) {
                ++idx;
            }
            for (const std::string_view kw : {"class ", "struct ", "enum class ", "enum ", "virtual "}) {
                if (lineText.substr(idx).starts_with(kw)) {
                    idx += kw.size();
                    while (idx < lineText.size() && std::isspace(static_cast<unsigned char>(lineText[idx]))) {
                        ++idx;
                    }
                }
            }
            return static_cast<int>(idx);
        }
        ++currentLine;
    }
    return 0;
}

LspTypeHierarchyItem parseHierarchyItem(const nlohmann::json& j) {
    LspTypeHierarchyItem item;
    item.name = j.value("name", "");
    item.detail = j.value("detail", "");
    item.uri = j.value("uri", "");
    if (j.contains("selectionRange") && j["selectionRange"].contains("start")) {
        item.line = j["selectionRange"]["start"].value("line", 0);
        item.character = j["selectionRange"]["start"].value("character", 0);
    } else if (j.contains("range") && j["range"].contains("start")) {
        item.line = j["range"]["start"].value("line", 0);
        item.character = j["range"]["start"].value("character", 0);
    }
    item.rawItem = j;
    return item;
}

#ifdef _WIN32
std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0
    );
    if (needed <= 0) return {};
    std::wstring wide(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed
    );
    return wide;
}

std::wstring quoteWindowsArg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return arg;
    }
    std::wstring out = L"\"";
    for (auto it = arg.begin(); ; ++it) {
        std::size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if (it == arg.end()) {
            out.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(*it);
        } else {
            out.append(backslashes, L'\\');
            out.push_back(*it);
        }
    }
    out.push_back(L'"');
    return out;
}
#endif

} // namespace

struct ClangdClient::ProcessHandles {
#ifdef _WIN32
    HANDLE processHandle{nullptr};
    HANDLE threadHandle{nullptr};
    HANDLE stdinWrite{nullptr};
    HANDLE stdoutRead{nullptr};
#else
    pid_t pid{-1};
    int stdinWrite{-1};
    int stdoutRead{-1};
#endif
};

ClangdClient::ClangdClient(std::string clangdExecutable)
    : executable_(std::move(clangdExecutable)),
      process_(std::make_unique<ProcessHandles>()) {}

ClangdClient::~ClangdClient() {
    stop();
}

std::string ClangdClient::frameJsonRpc(const nlohmann::json& message) {
    const std::string body = message.dump();
    return "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

std::optional<nlohmann::json> ClangdClient::parseFramedJsonRpc(const std::string& buffer) {
    const auto headerEnd = buffer.find("\r\n\r\n");
    if (headerEnd == std::string::npos) return std::nullopt;
    const std::string payload = buffer.substr(headerEnd + 4);
    try {
        return nlohmann::json::parse(payload);
    } catch (...) {
        return std::nullopt;
    }
}

std::string ClangdClient::pathToFileUri(const std::filesystem::path& absPath) {
    std::error_code ec;
    auto normalized = std::filesystem::weakly_canonical(absPath, ec);
    std::string generic = ec ? absPath.generic_string() : normalized.generic_string();

    std::string encoded;
    encoded.reserve(generic.size() + 16);
    for (unsigned char c : generic) {
        if (c == ' ' || c == '%' || c == '#' || c == '?') {
            char hex[4];
            std::snprintf(hex, sizeof(hex), "%%%02X", static_cast<unsigned int>(c));
            encoded += hex;
        } else {
            encoded.push_back(static_cast<char>(c));
        }
    }

    if (!encoded.empty() && encoded.front() == '/') {
        return "file://" + encoded;
    }
    return "file:///" + encoded;
}

std::string ClangdClient::fileUriToPath(const std::string& uri) {
    constexpr std::string_view kPrefix = "file://";
    std::string raw = uri;
    if (raw.starts_with(kPrefix)) {
        raw.erase(0, kPrefix.size());
    }
    std::string decoded;
    decoded.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '%' && i + 2 < raw.size()) {
            const int hi = hexValue(raw[i + 1]);
            const int lo = hexValue(raw[i + 2]);
            if (hi >= 0 && lo >= 0) {
                decoded.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        decoded.push_back(raw[i]);
    }
    // Strip leading slash before Windows drive letters (/C:/foo -> C:/foo)
    if (decoded.size() >= 3 && decoded[0] == '/' &&
        std::isalpha(static_cast<unsigned char>(decoded[1])) && decoded[2] == ':') {
        decoded.erase(0, 1);
    }
    return decoded;
}

nlohmann::json ClangdClient::buildInitializeRequest(int requestId, const std::string& rootUri) const {
    return {
        {"jsonrpc", "2.0"},
        {"id", requestId},
        {"method", "initialize"},
        {"params", {
            {"processId", nullptr},
            {"rootUri", rootUri},
            {"capabilities", {
                {"textDocument", {
                    {"typeHierarchy", {{"dynamicRegistration", false}}}
                }}
            }}
        }}
    };
}

nlohmann::json ClangdClient::buildDidOpenNotification(
    const std::string& fileUri,
    const std::string& languageId,
    const std::string& text,
    int version
) const {
    return {
        {"jsonrpc", "2.0"},
        {"method", "textDocument/didOpen"},
        {"params", {
            {"textDocument", {
                {"uri", fileUri},
                {"languageId", languageId},
                {"version", version},
                {"text", text}
            }}
        }}
    };
}

nlohmann::json ClangdClient::buildTypeHierarchyRequest(
    int requestId,
    const std::string& fileUri,
    int line,
    int character
) const {
    return {
        {"jsonrpc", "2.0"},
        {"id", requestId},
        {"method", "textDocument/prepareTypeHierarchy"},
        {"params", {
            {"textDocument", {{"uri", fileUri}}},
            {"position", {{"line", line}, {"character", character}}}
        }}
    };
}

nlohmann::json ClangdClient::buildSupertypesRequest(int requestId, const nlohmann::json& hierarchyItem) const {
    return {
        {"jsonrpc", "2.0"},
        {"id", requestId},
        {"method", "typeHierarchy/supertypes"},
        {"params", {
            {"item", hierarchyItem}
        }}
    };
}

nlohmann::json ClangdClient::buildSubtypesRequest(int requestId, const nlohmann::json& hierarchyItem) const {
    return {
        {"jsonrpc", "2.0"},
        {"id", requestId},
        {"method", "typeHierarchy/subtypes"},
        {"params", {
            {"item", hierarchyItem}
        }}
    };
}

bool ClangdClient::isRunning() const noexcept {
    return running_.load();
}

std::string ClangdClient::lastError() const {
    std::lock_guard<std::mutex> lock(ioMutex_);
    return lastError_;
}

bool ClangdClient::spawnProcessLocked(const std::vector<std::string>& args, const std::string& workingDir) {
#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE childStdinRead = nullptr;
    HANDLE parentStdinWrite = nullptr;
    HANDLE parentStdoutRead = nullptr;
    HANDLE childStdoutWrite = nullptr;

    if (!CreatePipe(&childStdinRead, &parentStdinWrite, &sa, 0)) {
        lastError_ = "Failed to create clangd stdin pipe.";
        return false;
    }
    if (!CreatePipe(&parentStdoutRead, &childStdoutWrite, &sa, 0)) {
        CloseHandle(childStdinRead);
        CloseHandle(parentStdinWrite);
        lastError_ = "Failed to create clangd stdout pipe.";
        return false;
    }

    SetHandleInformation(parentStdinWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(parentStdoutRead, HANDLE_FLAG_INHERIT, 0);

    HANDLE nulHandle = CreateFileW(
        L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ,
        &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr
    );

    std::wstring cmdLine;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmdLine.push_back(L' ');
        cmdLine += quoteWindowsArg(utf8ToWide(args[i]));
    }
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');

    std::wstring workDirW = utf8ToWide(workingDir);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = childStdinRead;
    si.hStdOutput = childStdoutWrite;
    si.hStdError = (nulHandle != INVALID_HANDLE_VALUE) ? nulHandle : childStdoutWrite;

    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(
        nullptr,
        cmdBuf.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        workDirW.empty() ? nullptr : workDirW.c_str(),
        &si,
        &pi
    );

    CloseHandle(childStdinRead);
    CloseHandle(childStdoutWrite);
    if (nulHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(nulHandle);
    }

    if (!ok) {
        CloseHandle(parentStdinWrite);
        CloseHandle(parentStdoutRead);
        lastError_ = "Unable to launch '" + executable_ + "' (ensure clangd is installed and in PATH).";
        return false;
    }

    process_->processHandle = pi.hProcess;
    process_->threadHandle = pi.hThread;
    process_->stdinWrite = parentStdinWrite;
    process_->stdoutRead = parentStdoutRead;
    return true;
#else
    int inPipe[2]{-1, -1};
    int outPipe[2]{-1, -1};
    if (pipe(inPipe) != 0) {
        lastError_ = "Failed to create clangd stdin pipe.";
        return false;
    }
    if (pipe(outPipe) != 0) {
        close(inPipe[0]);
        close(inPipe[1]);
        lastError_ = "Failed to create clangd stdout pipe.";
        return false;
    }

    const pid_t pid = fork();
    if (pid < 0) {
        close(inPipe[0]);
        close(inPipe[1]);
        close(outPipe[0]);
        close(outPipe[1]);
        lastError_ = "Failed to fork clangd subprocess.";
        return false;
    }

    if (pid == 0) {
        dup2(inPipe[0], STDIN_FILENO);
        dup2(outPipe[1], STDOUT_FILENO);
        const int devNull = open("/dev/null", O_WRONLY);
        if (devNull >= 0) {
            dup2(devNull, STDERR_FILENO);
            close(devNull);
        }
        close(inPipe[0]);
        close(inPipe[1]);
        close(outPipe[0]);
        close(outPipe[1]);

        if (!workingDir.empty()) {
            [[maybe_unused]] const int rc = chdir(workingDir.c_str());
        }

        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (const auto& a : args) {
            argv.push_back(const_cast<char*>(a.c_str()));
        }
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(inPipe[0]);
    close(outPipe[1]);

    const int flags = fcntl(outPipe[0], F_GETFL, 0);
    if (flags >= 0) {
        fcntl(outPipe[0], F_SETFL, flags | O_NONBLOCK);
    }

    process_->pid = pid;
    process_->stdinWrite = inPipe[1];
    process_->stdoutRead = outPipe[0];
    return true;
#endif
}

void ClangdClient::terminateProcessLocked() {
#ifdef _WIN32
    if (process_->stdinWrite) {
        CloseHandle(process_->stdinWrite);
        process_->stdinWrite = nullptr;
    }
    if (process_->stdoutRead) {
        CloseHandle(process_->stdoutRead);
        process_->stdoutRead = nullptr;
    }
    if (process_->processHandle) {
        if (WaitForSingleObject(process_->processHandle, 250) == WAIT_TIMEOUT) {
            TerminateProcess(process_->processHandle, 0);
            WaitForSingleObject(process_->processHandle, 500);
        }
        CloseHandle(process_->processHandle);
        process_->processHandle = nullptr;
    }
    if (process_->threadHandle) {
        CloseHandle(process_->threadHandle);
        process_->threadHandle = nullptr;
    }
#else
    if (process_->stdinWrite >= 0) {
        close(process_->stdinWrite);
        process_->stdinWrite = -1;
    }
    if (process_->stdoutRead >= 0) {
        close(process_->stdoutRead);
        process_->stdoutRead = -1;
    }
    if (process_->pid > 0) {
        int status = 0;
        pid_t w = waitpid(process_->pid, &status, WNOHANG);
        if (w == 0) {
            kill(process_->pid, SIGTERM);
            for (int i = 0; i < 10; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                w = waitpid(process_->pid, &status, WNOHANG);
                if (w != 0) break;
            }
            if (w == 0) {
                kill(process_->pid, SIGKILL);
                waitpid(process_->pid, &status, 0);
            }
        }
        process_->pid = -1;
    }
#endif
    running_.store(false);
    readBuffer_.clear();
    openedDocVersions_.clear();
    activeRepoRoot_.clear();
}

bool ClangdClient::writeAllLocked(const std::string& payload) {
#ifdef _WIN32
    if (!process_->stdinWrite) return false;
    std::size_t writtenTotal = 0;
    while (writtenTotal < payload.size()) {
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(
            std::min<std::size_t>(payload.size() - writtenTotal, 65536)
        );
        if (!WriteFile(process_->stdinWrite, payload.data() + writtenTotal, chunk, &written, nullptr) || written == 0) {
            return false;
        }
        writtenTotal += written;
    }
    return true;
#else
    if (process_->stdinWrite < 0) return false;
    std::size_t writtenTotal = 0;
    while (writtenTotal < payload.size()) {
        const ssize_t n = write(
            process_->stdinWrite,
            payload.data() + writtenTotal,
            payload.size() - writtenTotal
        );
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        writtenTotal += static_cast<std::size_t>(n);
    }
    return true;
#endif
}

int ClangdClient::readChunkLocked(char* buf, std::size_t bufSize, int timeoutMs) {
#ifdef _WIN32
    if (!process_->stdoutRead) return -1;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (true) {
        DWORD available = 0;
        if (!PeekNamedPipe(process_->stdoutRead, nullptr, 0, nullptr, &available, nullptr)) {
            return -1;
        }
        if (available > 0) {
            DWORD bytesRead = 0;
            const DWORD toRead = static_cast<DWORD>(std::min<std::size_t>(bufSize, available));
            if (!ReadFile(process_->stdoutRead, buf, toRead, &bytesRead, nullptr)) {
                return -1;
            }
            return static_cast<int>(bytesRead);
        }
        if (process_->processHandle &&
            WaitForSingleObject(process_->processHandle, 0) == WAIT_OBJECT_0) {
            return -1;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
#else
    if (process_->stdoutRead < 0) return -1;
    struct pollfd pfd{};
    pfd.fd = process_->stdoutRead;
    pfd.events = POLLIN;

    const int rc = poll(&pfd, 1, std::max(0, timeoutMs));
    if (rc == 0) return 0;
    if (rc < 0) {
        return (errno == EINTR) ? 0 : -1;
    }
    if (pfd.revents & (POLLIN | POLLHUP)) {
        const ssize_t n = read(process_->stdoutRead, buf, bufSize);
        if (n > 0) return static_cast<int>(n);
        if (n == 0) return -1;
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
        return -1;
    }
    return -1;
#endif
}

bool ClangdClient::sendMessageLocked(const nlohmann::json& message) {
    return writeAllLocked(frameJsonRpc(message));
}

std::optional<nlohmann::json> ClangdClient::tryPopMessageLocked() {
    auto headerEnd = readBuffer_.find("\r\n\r\n");
    std::size_t sepLen = 4;
    if (headerEnd == std::string::npos) {
        headerEnd = readBuffer_.find("\n\n");
        sepLen = 2;
        if (headerEnd == std::string::npos) {
            return std::nullopt;
        }
    }

    const std::string headerBlock = readBuffer_.substr(0, headerEnd);
    std::size_t contentLength = 0;
    bool foundLength = false;

    std::istringstream hss(headerBlock);
    std::string line;
    while (std::getline(hss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = toLowerAscii(std::string_view(line).substr(0, colon));
        if (key == "content-length") {
            try {
                contentLength = static_cast<std::size_t>(std::stoul(line.substr(colon + 1)));
                foundLength = true;
            } catch (...) {
                foundLength = false;
            }
        }
    }

    if (!foundLength) {
        readBuffer_.erase(0, headerEnd + sepLen);
        return std::nullopt;
    }

    const std::size_t bodyStart = headerEnd + sepLen;
    if (readBuffer_.size() < bodyStart + contentLength) {
        return std::nullopt;
    }

    const std::string body = readBuffer_.substr(bodyStart, contentLength);
    readBuffer_.erase(0, bodyStart + contentLength);

    try {
        return nlohmann::json::parse(body);
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<nlohmann::json> ClangdClient::readResponseForIdLocked(int expectedId, int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    char chunk[4096];

    while (true) {
        while (auto msg = tryPopMessageLocked()) {
            if (msg->contains("id") && (*msg)["id"].is_number_integer() &&
                (*msg)["id"].get<int>() == expectedId) {
                return msg;
            }
            // Ignore asynchronous LSP notifications (publishDiagnostics, logMessage, etc.)
        }

        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            return std::nullopt;
        }
        const int remainingMs = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()
        );
        const int bytesRead = readChunkLocked(chunk, sizeof(chunk), std::max(1, remainingMs));
        if (bytesRead < 0) {
            return std::nullopt;
        }
        if (bytesRead > 0) {
            readBuffer_.append(chunk, static_cast<std::size_t>(bytesRead));
        }
    }
}

bool ClangdClient::start(
    const std::string& repoRootPath,
    const std::string& compileCommandsDir,
    int initTimeoutMs
) {
    std::lock_guard<std::mutex> lock(ioMutex_);
    if (running_.load() && activeRepoRoot_ == repoRootPath) {
        return true;
    }
    if (running_.load()) {
        terminateProcessLocked();
    }

    lastError_.clear();
    readBuffer_.clear();
    openedDocVersions_.clear();
    nextRequestId_ = 1;

    std::vector<std::string> args = {
        executable_,
        "--log=error",
        "--background-index=false",
        "--clang-tidy=false"
    };

    std::string cdbDir = compileCommandsDir;
    if (cdbDir.empty() && !repoRootPath.empty()) {
        cdbDir = detectCompileCommandsDir(std::filesystem::path(repoRootPath));
    }
    if (!cdbDir.empty()) {
        args.push_back("--compile-commands-dir=" + cdbDir);
    }

    if (!spawnProcessLocked(args, repoRootPath)) {
        return false;
    }

    const int initId = nextRequestId_++;
    const std::string rootUri = pathToFileUri(std::filesystem::path(repoRootPath));
    if (!sendMessageLocked(buildInitializeRequest(initId, rootUri))) {
        lastError_ = "Failed to send LSP initialize request to clangd.";
        terminateProcessLocked();
        return false;
    }

    const auto initResp = readResponseForIdLocked(initId, initTimeoutMs);
    if (!initResp.has_value() || initResp->contains("error")) {
        lastError_ = "clangd did not respond to LSP initialize (ensure '" + executable_ + "' is installed in PATH).";
        terminateProcessLocked();
        return false;
    }

    sendMessageLocked({
        {"jsonrpc", "2.0"},
        {"method", "initialized"},
        {"params", nlohmann::json::object()}
    });

    running_.store(true);
    activeRepoRoot_ = repoRootPath;
    return true;
}

void ClangdClient::stop() {
    std::lock_guard<std::mutex> lock(ioMutex_);
    if (!running_.load()) {
        terminateProcessLocked();
        return;
    }

    const int shutdownId = nextRequestId_++;
    sendMessageLocked({
        {"jsonrpc", "2.0"},
        {"id", shutdownId},
        {"method", "shutdown"},
        {"params", nullptr}
    });
    readResponseForIdLocked(shutdownId, 300);
    sendMessageLocked({
        {"jsonrpc", "2.0"},
        {"method", "exit"},
        {"params", nullptr}
    });
    terminateProcessLocked();
}

LspTypeHierarchyResult ClangdClient::queryTypeHierarchy(
    const std::string& absFilePath,
    int lineZeroBased,
    int character,
    const std::string& symbolShortName,
    int timeoutMs
) {
    std::lock_guard<std::mutex> lock(ioMutex_);
    LspTypeHierarchyResult result;

    if (!running_.load()) {
        result.errorMessage = lastError_.empty()
            ? "clangd subprocess is not running."
            : lastError_;
        return result;
    }

    const std::filesystem::path filePath(absFilePath);
    const std::string fileText = readFileText(filePath);
    if (fileText.empty()) {
        result.errorMessage = "Source file cannot be read for clangd query: " + absFilePath;
        return result;
    }

    const std::string fileUri = pathToFileUri(filePath);
    const int targetChar = resolveIdentifierCharacter(fileText, lineZeroBased, character, symbolShortName);

    auto verIt = openedDocVersions_.find(fileUri);
    if (verIt == openedDocVersions_.end()) {
        openedDocVersions_[fileUri] = 1;
        if (!sendMessageLocked(buildDidOpenNotification(fileUri, "cpp", fileText, 1))) {
            result.errorMessage = "Failed to send textDocument/didOpen to clangd.";
            terminateProcessLocked();
            return result;
        }
    } else {
        verIt->second += 1;
        if (!sendMessageLocked({
                {"jsonrpc", "2.0"},
                {"method", "textDocument/didChange"},
                {"params", {
                    {"textDocument", {{"uri", fileUri}, {"version", verIt->second}}},
                    {"contentChanges", nlohmann::json::array({{{"text", fileText}}})}
                }}
            })) {
            result.errorMessage = "Failed to send textDocument/didChange to clangd.";
            terminateProcessLocked();
            return result;
        }
    }

    const int prepId = nextRequestId_++;
    if (!sendMessageLocked(buildTypeHierarchyRequest(prepId, fileUri, lineZeroBased, targetChar))) {
        result.errorMessage = "Failed to send textDocument/prepareTypeHierarchy.";
        terminateProcessLocked();
        return result;
    }

    const auto prepResp = readResponseForIdLocked(prepId, timeoutMs);
    if (!prepResp.has_value()) {
        result.errorMessage = "Timed out waiting for clangd prepareTypeHierarchy response.";
        return result;
    }
    if (prepResp->contains("error")) {
        result.errorMessage = (*prepResp)["error"].value("message", "clangd returned LSP error.");
        return result;
    }
    if (!prepResp->contains("result") || !(*prepResp)["result"].is_array() || (*prepResp)["result"].empty()) {
        result.ok = true;
        result.errorMessage = "clangd found no type hierarchy item at this symbol (place cursor on a C++ class/struct).";
        return result;
    }

    const nlohmann::json& firstItem = (*prepResp)["result"].front();
    result.target = parseHierarchyItem(firstItem);

    const int superId = nextRequestId_++;
    if (sendMessageLocked(buildSupertypesRequest(superId, firstItem))) {
        if (auto resp = readResponseForIdLocked(superId, timeoutMs);
            resp.has_value() && resp->contains("result") && (*resp)["result"].is_array()) {
            for (const auto& entry : (*resp)["result"]) {
                result.supertypes.push_back(parseHierarchyItem(entry));
            }
        }
    }

    const int subId = nextRequestId_++;
    if (sendMessageLocked(buildSubtypesRequest(subId, firstItem))) {
        if (auto resp = readResponseForIdLocked(subId, timeoutMs);
            resp.has_value() && resp->contains("result") && (*resp)["result"].is_array()) {
            for (const auto& entry : (*resp)["result"]) {
                result.subtypes.push_back(parseHierarchyItem(entry));
            }
        }
    }

    result.ok = true;
    return result;
}

} // namespace codelabe::engine
