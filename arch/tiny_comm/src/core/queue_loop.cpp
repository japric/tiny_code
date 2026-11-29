#include "core/event_loop.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <iostream>
#include <mutex>
#include <queue>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace comm {
namespace {

// Condition-variable task queue event loop without POSIX fd dependencies.
class QueueLoop : public IEventLoop {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    QueueLoop() = default;
    ~QueueLoop() override { stop(); }

    bool init() override { return true; }

    bool run() override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (running_.load(std::memory_order_acquire) || has_run_) {
                return false;
            }
            has_run_ = true;
            if (stop_requested_) {
                return true;
            }
            running_.store(true, std::memory_order_release);
        }

        while (running_.load(std::memory_order_acquire)) {
            {
                std::unique_lock<std::mutex> lock(mutex_);
                if (task_queue_.empty() && !stop_requested_) {
                    if (timer_set_.empty()) {
                        cv_.wait(lock, [this]() {
                            return stop_requested_ || !task_queue_.empty() || !timer_set_.empty();
                        });
                    } else {
                        TimePoint next_expire = timer_set_.begin()->first;
                        if (next_expire > Clock::now()) {
                            cv_.wait_until(lock, next_expire, [this, next_expire]() {
                                return stop_requested_ || !task_queue_.empty() ||
                                       timer_set_.empty() || timer_set_.begin()->first < next_expire;
                            });
                        }
                    }
                }
            }

            processTasks();
            if (!running_.load(std::memory_order_acquire)) {
                break;
            }
            processTimers();
        }

        running_.store(false, std::memory_order_release);
        return true;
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
        cv_.notify_all();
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
        cv_.notify_one();
    }

    uint64_t scheduleTimer(Task cb, Duration delay, bool repeat) override {
        if (!cb) {
            return 0;
        }
        Duration clamped = delay < Duration::zero() ? Duration::zero() : delay;
        uint64_t id = next_timer_id_.fetch_add(1, std::memory_order_relaxed);
        TimePoint expire = Clock::now() + clamped;
        Timer timer{id, expire, clamped, repeat, std::move(cb)};
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!active_) {
                return 0;
            }
            timers_.emplace(id, std::move(timer));
            timer_set_.emplace(expire, id);
        }
        cv_.notify_one();
        return id;
    }

    void cancelTimer(uint64_t id) override {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = timers_.find(id);
        if (it == timers_.end()) {
            return;
        }
        timer_set_.erase(std::make_pair(it->second.expire, id));
        timers_.erase(it);
    }

private:
    struct Timer {
        uint64_t id;
        TimePoint expire;
        Duration interval;
        bool repeat;
        Task callback;
    };

    void processTasks() {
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
                    std::cerr << "[QueueLoop] task exception: " << e.what() << "\n";
                } catch (...) {
                    std::cerr << "[QueueLoop] unknown task exception\n";
                }
            }
        }
    }

    void processTimers() {
        std::vector<std::pair<uint64_t, Task>> expired;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto now = Clock::now();
            while (!timer_set_.empty()) {
                auto it = timer_set_.begin();
                if (it->first > now) {
                    break;
                }
                uint64_t id = it->second;
                timer_set_.erase(it);

                auto timer_it = timers_.find(id);
                if (timer_it == timers_.end()) {
                    continue;
                }
                Task cb = timer_it->second.callback;
                if (!timer_it->second.repeat) {
                    timers_.erase(timer_it);
                }
                expired.emplace_back(id, std::move(cb));
            }
        }

        for (auto& item : expired) {
            uint64_t id = item.first;
            Task& cb = item.second;
            if (cb) {
                try {
                    cb();
                } catch (const std::exception& e) {
                    std::cerr << "[QueueLoop] timer exception: " << e.what() << "\n";
                } catch (...) {
                    std::cerr << "[QueueLoop] unknown timer exception\n";
                }
            }

            std::lock_guard<std::mutex> lock(mutex_);
            auto timer_it = timers_.find(id);
            if (timer_it == timers_.end()) {
                continue;
            }
            if (!active_) {
                timers_.erase(timer_it);
                continue;
            }
            timer_it->second.expire = Clock::now() + timer_it->second.interval;
            timer_set_.emplace(timer_it->second.expire, id);
        }
    }

    std::atomic<bool> running_{false};
    bool has_run_{false};
    bool active_{true};
    bool stop_requested_{false};
    std::mutex mutex_;
    std::condition_variable cv_;
    std::queue<Task> task_queue_;
    std::set<std::pair<TimePoint, uint64_t>> timer_set_;
    std::unordered_map<uint64_t, Timer> timers_;
    std::atomic<uint64_t> next_timer_id_{1};
};

} // namespace

std::shared_ptr<IEventLoop> createEventLoop() {
    return std::make_shared<QueueLoop>();
}

const char* eventLoopModeName() {
    return "QUEUE";
}

} // namespace comm
