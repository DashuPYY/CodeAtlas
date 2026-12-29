#pragma once

#include "core/EventBus.h"

#include <efsw/efsw.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace codelabe::engine {

class FileWatcher : public efsw::FileWatchListener {
public:
    FileWatcher(int64_t projectId, std::string repoRoot, core::EventBus& eventBus);
    ~FileWatcher() override;

    void start();
    void stop();

    void handleFileAction(
        efsw::WatchID watchId,
        const std::string& dir,
        const std::string& filename,
        efsw::Action action,
        std::string oldFilename
    ) override;

private:
    void flushLoop();

    int64_t projectId_{0};
    std::string repoRoot_;
    core::EventBus& eventBus_;

    std::unique_ptr<efsw::FileWatcher> watcher_;
    efsw::WatchID watchId_{0};
    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::set<std::string> pendingPaths_;
    std::atomic<bool> running_{false};
    std::thread flushThread_;
};

} // namespace codelabe::engine
