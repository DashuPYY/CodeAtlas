#include "engine/FileWatcher.h"

#include <filesystem>
#include <spdlog/spdlog.h>

namespace codelabe::engine {

FileWatcher::FileWatcher(int64_t projectId, std::string repoRoot, core::EventBus& eventBus)
    : projectId_(projectId), repoRoot_(std::move(repoRoot)), eventBus_(eventBus) {}

FileWatcher::~FileWatcher() {
    stop();
}

void FileWatcher::start() {
    if (running_.exchange(true)) return;
    watcher_ = std::make_unique<efsw::FileWatcher>();
    watchId_ = watcher_->addWatch(repoRoot_, this, true);
    watcher_->watch();
    flushThread_ = std::thread(&FileWatcher::flushLoop, this);
    spdlog::info("efsw FileWatcher started on {}", repoRoot_);
}

void FileWatcher::stop() {
    if (!running_.exchange(false)) return;
    if (watcher_) {
        watcher_->removeWatch(watchId_);
        watcher_.reset();
    }
    if (flushThread_.joinable()) {
        flushThread_.join();
    }
}

void FileWatcher::handleFileAction(
    efsw::WatchID /*watchId*/,
    const std::string& dir,
    const std::string& filename,
    efsw::Action /*action*/,
    std::string /*oldFilename*/
) {
    if (filename.starts_with('.') || dir.find("/.git") != std::string::npos || dir.find("\\.git") != std::string::npos) {
        return;
    }
    const auto full = std::filesystem::path(dir) / filename;
    std::error_code ec;
    const auto rel = std::filesystem::relative(full, repoRoot_, ec).generic_string();
    if (ec || rel.empty()) return;

    std::lock_guard<std::mutex> lock(queueMutex_);
    pendingPaths_.insert(rel);
}

void FileWatcher::flushLoop() {
    while (running_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(350));
        std::vector<std::string> batch;
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            if (pendingPaths_.empty()) continue;
            batch.assign(pendingPaths_.begin(), pendingPaths_.end());
            pendingPaths_.clear();
        }
        eventBus_.publish(core::FileChangedBatchEvent{projectId_, std::move(batch)});
    }
}

} // namespace codelabe::engine
