#include "bus/message_bus.hpp"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace comm {
namespace {

class MessageBusImpl : public IMessageBus {
public:
    SubscriptionId subscribe(const std::string& topic, MessageCallback cb) override {
        if (!cb) {
            return kInvalidSubscriptionId;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        SubscriptionId id = next_id_++;
        auto entry = std::make_shared<Entry>(id, topic, std::move(cb), true);
        by_id_.emplace(id, entry);
        by_topic_[topic].push_back(std::move(entry));
        return id;
    }

    bool unsubscribe(SubscriptionId id) override {
        if (id == kInvalidSubscriptionId) {
            return false;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = by_id_.find(id);
        if (it == by_id_.end()) {
            return false;
        }
        auto entry = it->second;
        entry->active.store(false, std::memory_order_release);
        by_id_.erase(it);

        auto topic_it = by_topic_.find(entry->topic);
        if (topic_it != by_topic_.end()) {
            auto& list = topic_it->second;
            list.erase(std::remove(list.begin(), list.end(), entry), list.end());
            if (list.empty()) {
                by_topic_.erase(topic_it);
            }
        }
        return true;
    }

    void publish(const std::string& topic, const std::string& payload) override {
        std::vector<std::shared_ptr<Entry>> snapshot;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto append = [&](const std::string& key) {
                auto it = by_topic_.find(key);
                if (it != by_topic_.end()) {
                    snapshot.insert(snapshot.end(), it->second.begin(), it->second.end());
                }
            };
            append("");
            if (!topic.empty()) {
                append(topic);
            }
        }

        // Callbacks outside locks: re-entrant publish/unsubscribe will not deadlock
        for (const auto& entry : snapshot) {
            if (entry->active.load(std::memory_order_acquire)) {
                entry->cb(topic, payload);
            }
        }
    }

    void clear() override {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& kv : by_id_) {
            kv.second->active.store(false, std::memory_order_release);
        }
        by_id_.clear();
        by_topic_.clear();
    }

private:
    struct Entry {
        SubscriptionId id;
        std::string topic;
        MessageCallback cb;
        std::atomic<bool> active;

        Entry(SubscriptionId i, std::string t, MessageCallback c, bool a)
            : id(i), topic(std::move(t)), cb(std::move(c)), active(a) {}
    };

    std::mutex mutex_;
    SubscriptionId next_id_{1};
    std::unordered_map<SubscriptionId, std::shared_ptr<Entry>> by_id_;
    std::unordered_map<std::string, std::vector<std::shared_ptr<Entry>>> by_topic_;
};

} // namespace

IMessageBus& IMessageBus::instance() {
    static MessageBusImpl bus;
    return bus;
}

std::unique_ptr<IMessageBus> IMessageBus::create() {
    return std::make_unique<MessageBusImpl>();
}

} // namespace comm
