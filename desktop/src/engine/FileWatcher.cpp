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
    queueCv_.notify_all();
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

    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        pendingPaths_.insert(rel);
    }
    queueCv_.notify_one();
}

void FileWatcher::flushLoop() {
    std::unique_lock<std::mutex> lock(queueMutex_);
    while (running_.load()) {
        queueCv_.wait(lock, [this]() {
            return !running_.load() || !pendingPaths_.empty();
        });
        if (!running_.load()) break;

        // Debounce burst file saves for 350ms while remaining instantly interruptible on stop()
        queueCv_.wait_for(lock, std::chrono::milliseconds(350), [this]() {
            return !running_.load();
        });
        if (!running_.load()) break;
        if (pendingPaths_.empty()) continue;

        std::vector<std::string> batch(pendingPaths_.begin(), pendingPaths_.end());
        pendingPaths_.clear();
        lock.unlock();
        eventBus_.publish(core::FileChangedBatchEvent{projectId_, std::move(batch)});
        lock.lock();
    }
}

} // namespace codelabe::engine
