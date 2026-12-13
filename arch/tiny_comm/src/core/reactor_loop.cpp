#include "core/event_loop.hpp"
#include "self_pipe.hpp"

#include <errno.h>
#include <sys/select.h>

#include <atomic>
#include <chrono>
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

// Lightweight self-pipe event loop supporting cross-thread tasks and steady_clock timers.
class ReactorLoop : public IEventLoop {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    ReactorLoop() = default;

    // stop() only requests stop (no join); the caller must ensure run() and any
    // other concurrent calls have returned before destruction. wake_pipe_ is
    // closed by its own destructor after stop() above, never before.
    ~ReactorLoop() override {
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
            fd_set readfds;
            FD_ZERO(&readfds);
            FD_SET(wake_pipe_.readFd(), &readfds);

            struct timeval timeout {};
            struct timeval* timeout_ptr = nullptr;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!task_queue_.empty() || stop_requested_) {
                    timeout.tv_sec = 0;
                    timeout.tv_usec = 0;
                    timeout_ptr = &timeout;
                } else if (!timer_set_.empty()) {
                    auto now = Clock::now();
                    auto diff = timer_set_.begin()->first - now;
                    if (diff <= Duration::zero()) {
                        timeout.tv_sec = 0;
                        timeout.tv_usec = 0;
                    } else {
                        auto us = std::chrono::duration_cast<std::chrono::microseconds>(diff).count();
                        timeout.tv_sec = static_cast<time_t>(us / 1000000);
                        timeout.tv_usec = static_cast<suseconds_t>(us % 1000000);
                    }
                    timeout_ptr = &timeout;
                }
            }

            int ret = ::select(wake_pipe_.readFd() + 1, &readfds, nullptr, nullptr, timeout_ptr);
            if (ret < 0) {
                if (errno == EINTR) {
                    continue;
                }
                ok = false;
                break;
            }

            wake_pipe_.drain();
            processTasks();
            if (!running_.load(std::memory_order_acquire)) {
                break;
            }
            processTimers();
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
        wake_pipe_.wake();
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
                    std::cerr << "[ReactorLoop] task exception: " << e.what() << "\n";
                } catch (...) {
                    std::cerr << "[ReactorLoop] unknown task exception\n";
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
                    std::cerr << "[ReactorLoop] timer exception: " << e.what() << "\n";
                } catch (...) {
                    std::cerr << "[ReactorLoop] unknown timer exception\n";
                }
            }

            std::lock_guard<std::mutex> lock(mutex_);
            auto timer_it = timers_.find(id);
            if (timer_it == timers_.end()) {
                continue; // Cancelled inside callback or one-shot already removed
            }
            if (!active_) {
                timers_.erase(timer_it);
                continue;
            }
            timer_it->second.expire = Clock::now() + timer_it->second.interval;
            timer_set_.emplace(timer_it->second.expire, id);
        }
    }

    detail::SelfPipe wake_pipe_;
    std::atomic<bool> running_{false};
    bool has_run_{false};
    bool active_{true};
    bool stop_requested_{false};
    std::mutex mutex_;
    std::queue<Task> task_queue_;
    std::set<std::pair<TimePoint, uint64_t>> timer_set_;
    std::unordered_map<uint64_t, Timer> timers_;
    std::atomic<uint64_t> next_timer_id_{1};
};

} // namespace

std::shared_ptr<IEventLoop> createEventLoop() {
    return std::make_shared<ReactorLoop>();
}

const char* eventLoopModeName() {
    return "REACTOR";
}

} // namespace comm
