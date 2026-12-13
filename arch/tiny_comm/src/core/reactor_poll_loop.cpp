#include "core/event_loop.hpp"
#include "self_pipe.hpp"

#include <errno.h>
#include <poll.h>

#include <atomic>
#include <chrono>
#include <climits>
#include <exception>
#include <iostream>
#include <mutex>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

namespace comm {
namespace {

// Lightweight poll-based Reactor using self-pipe wakeup and a lazy-deleted min-heap for timers.
class ReactorPollLoop : public IEventLoop {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    ReactorPollLoop() = default;

    // stop() only requests stop (no join); the caller must ensure run() and any
    // other concurrent calls have returned before destruction. wake_pipe_ is
    // closed by its own destructor after stop() above, never before.
    ~ReactorPollLoop() override {
        stop();
    }

    bool init() override {
        std::lock_guard<std::mutex> lock(mutex_);
        return wake_pipe_.open();
    }

    bool run() override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!wake_pipe_.isOpen()) {
                return false;
            }
            if (running_.load(std::memory_order_acquire) || has_run_) {
                return false;
            }
            has_run_ = true;
            if (stop_requested_) {
                return true;
            }
            running_.store(true, std::memory_order_release);
        }

        bool ok = true;
        while (running_.load(std::memory_order_acquire)) {
            struct pollfd pfd {};
            pfd.fd = wake_pipe_.readFd();
            pfd.events = POLLIN;

            const int timeout_ms = computePollTimeoutMs();
            const int ret = ::poll(&pfd, 1, timeout_ms);
            if (ret < 0) {
                if (errno == EINTR) {
                    continue;
                }
                ok = false;
                break;
            }

            if (ret > 0 && (pfd.revents & POLLIN) != 0) {
                wake_pipe_.drain();
            }

            flushPendingTasks();
            if (!running_.load(std::memory_order_acquire)) {
                break;
            }
            fireDueTimers();
        }

        wake_pipe_.drain();
        running_.store(false, std::memory_order_release);
        return ok;
    }

    void stop() override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stop_requested_) {
                return;
            }
            stop_requested_ = true;
            active_ = false;
            running_.store(false, std::memory_order_release);
        }
        wake_pipe_.wake();
    }

    void post(Task task) override {
        if (!task) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!active_) {
                return;
            }
            task_queue_.push(std::move(task));
        }
        wake_pipe_.wake();
    }

    uint64_t scheduleTimer(Task cb, Duration delay, bool repeat) override {
        if (!cb) {
            return 0;
        }
        const Duration clamped = delay < Duration::zero() ? Duration::zero() : delay;
        const uint64_t id = next_timer_id_.fetch_add(1, std::memory_order_relaxed);
        const TimePoint deadline = Clock::now() + clamped;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!active_) {
                return 0;
            }
            constexpr uint64_t kInitialGen = 1;
            timers_.emplace(id, TimerEntry{clamped, repeat, kInitialGen, std::move(cb)});
            timer_heap_.push(HeapNode{deadline, id, kInitialGen});
        }
        wake_pipe_.wake();
        return id;
    }

    void cancelTimer(uint64_t id) override {
        std::lock_guard<std::mutex> lock(mutex_);
        // Lazy deletion: only drop the mapping; stale heap nodes are discarded on pop (O(1) cancel).
        timers_.erase(id);
    }

private:
    struct TimerEntry {
        Duration interval;
        bool repeat;
        uint64_t generation;
        Task callback;
    };

    struct HeapNode {
        TimePoint deadline;
        uint64_t id;
        uint64_t generation;

        bool operator>(const HeapNode& other) const {
            if (deadline != other.deadline) {
                return deadline > other.deadline;
            }
            return id > other.id;
        }
    };

    void pruneStaleHeapTopLocked() {
        while (!timer_heap_.empty()) {
            const HeapNode& top = timer_heap_.top();
            auto it = timers_.find(top.id);
            if (it != timers_.end() && it->second.generation == top.generation) {
                break;
            }
            timer_heap_.pop();
        }
    }

    int computePollTimeoutMs() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!task_queue_.empty() || stop_requested_) {
            return 0;
        }
        pruneStaleHeapTopLocked();
        if (timer_heap_.empty()) {
            return -1;
        }
        const auto now = Clock::now();
        const auto diff = timer_heap_.top().deadline - now;
        if (diff <= Duration::zero()) {
            return 0;
        }
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(diff).count();
        const long long ms = (us + 999) / 1000; // Round up to avoid sub-millisecond busy spin
        if (ms > INT_MAX) {
            return INT_MAX;
        }
        return static_cast<int>(ms);
    }

    void flushPendingTasks() {
        std::queue<Task> pending;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            pending.swap(task_queue_);
        }

        while (!pending.empty()) {
            Task task = std::move(pending.front());
            pending.pop();
            if (task) {
                try {
                    task();
                } catch (const std::exception& e) {
                    std::cerr << "[ReactorPollLoop] task exception: " << e.what() << "\n";
                } catch (...) {
                    std::cerr << "[ReactorPollLoop] unknown task exception\n";
                }
            }
        }
    }

    void fireDueTimers() {
        struct DueItem {
            uint64_t id;
            uint64_t generation;
            Task callback;
        };
        std::vector<DueItem> due;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto now = Clock::now();
            while (!timer_heap_.empty()) {
                pruneStaleHeapTopLocked();
                if (timer_heap_.empty() || timer_heap_.top().deadline > now) {
                    break;
                }
                const HeapNode node = timer_heap_.top();
                timer_heap_.pop();

                auto it = timers_.find(node.id);
                if (it == timers_.end() || it->second.generation != node.generation) {
                    continue;
                }
                Task cb = it->second.callback;
                if (!it->second.repeat) {
                    timers_.erase(it);
                }
                due.push_back(DueItem{node.id, node.generation, std::move(cb)});
            }
        }

        for (auto& item : due) {
            if (item.callback) {
                try {
                    item.callback();
                } catch (const std::exception& e) {
                    std::cerr << "[ReactorPollLoop] timer exception: " << e.what() << "\n";
                } catch (...) {
                    std::cerr << "[ReactorPollLoop] unknown timer exception\n";
                }
            }

            std::lock_guard<std::mutex> lock(mutex_);
            auto it = timers_.find(item.id);
            if (it == timers_.end() || it->second.generation != item.generation) {
                continue; // Cancelled inside callback or one-shot already removed
            }
            if (!active_) {
                timers_.erase(it);
                continue;
            }
            ++it->second.generation;
            const TimePoint next_deadline = Clock::now() + it->second.interval;
            timer_heap_.push(HeapNode{next_deadline, item.id, it->second.generation});
        }
    }

    detail::SelfPipe wake_pipe_;
    std::atomic<bool> running_{false};
    bool has_run_{false};
    bool active_{true};
    bool stop_requested_{false};
    std::mutex mutex_;
    std::queue<Task> task_queue_;
    std::priority_queue<HeapNode, std::vector<HeapNode>, std::greater<HeapNode>> timer_heap_;
    std::unordered_map<uint64_t, TimerEntry> timers_;
    std::atomic<uint64_t> next_timer_id_{1};
};

} // namespace

std::shared_ptr<IEventLoop> createEventLoop() {
    return std::make_shared<ReactorPollLoop>();
}

const char* eventLoopModeName() {
    return "REACTOR_POLL";
}

} // namespace comm
