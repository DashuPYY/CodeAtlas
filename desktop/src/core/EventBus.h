#pragma once

#include <any>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace codelabe::core {

struct GraphUpdatedEvent {
    int64_t projectId{0};
    std::string reason;
};

struct DocDriftDetectedEvent {
    int64_t projectId{0};
    std::vector<int64_t> driftedAnchorIds;
};

struct FileChangedBatchEvent {
    int64_t projectId{0};
    std::vector<std::string> relPaths;
};

struct McpCanvasWriteEvent {
    int64_t projectId{0};
    int64_t canvasNodeId{0};
    std::string summary;
};

/**
 * Thread-safe publish/subscribe event bus bridging background C++20 engine
 * threads with the Qt 6 UI layer without any Qt dependency in core.
 */
class EventBus {
public:
    using SubscriptionId = uint64_t;

    template <typename EventT>
    SubscriptionId subscribe(std::function<void(const EventT&)> handler) {
        std::lock_guard<std::mutex> lock(mutex_);
        const SubscriptionId id = ++nextId_;
        auto& list = listeners_[std::type_index(typeid(EventT))];
        list.push_back({
            id,
            [fn = std::move(handler)](const std::any& payload) {
                fn(std::any_cast<const EventT&>(payload));
            }
        });
        return id;
    }

    template <typename EventT>
    void unsubscribe(SubscriptionId id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = listeners_.find(std::type_index(typeid(EventT)));
        if (it == listeners_.end()) return;
        auto& vec = it->second;
        std::erase_if(vec, [id](const Entry& e) { return e.id == id; });
    }

    template <typename EventT>
    void publish(const EventT& event) const {
        std::vector<std::function<void(const std::any&)>> callbacks;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = listeners_.find(std::type_index(typeid(EventT)));
            if (it == listeners_.end()) return;
            callbacks.reserve(it->second.size());
            for (const auto& entry : it->second) {
                callbacks.push_back(entry.callback);
            }
        }
        const std::any wrapped = event;
        for (const auto& cb : callbacks) {
            cb(wrapped);
        }
    }

private:
    struct Entry {
        SubscriptionId id{0};
        std::function<void(const std::any&)> callback;
    };

    mutable std::mutex mutex_;
    SubscriptionId nextId_{0};
    std::unordered_map<std::type_index, std::vector<Entry>> listeners_;
};

} // namespace codelabe::core
