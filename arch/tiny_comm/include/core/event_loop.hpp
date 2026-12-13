#ifndef ARCH_COMM_CORE_EVENT_LOOP_HPP
#define ARCH_COMM_CORE_EVENT_LOOP_HPP

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

namespace comm {

class IEventLoop {
public:
    using Task = std::function<void()>;
    using Duration = std::chrono::milliseconds;

    virtual ~IEventLoop() = default;

    virtual bool init() = 0;
    // Run-once lifecycle: first call runs until stopped (or returns true immediately if
    // stopped before run); subsequent calls return false.
    virtual bool run() = 0;
    virtual void stop() = 0;

    virtual void post(Task task) = 0;
    virtual uint64_t scheduleTimer(Task cb, Duration delay, bool repeat) = 0;
    virtual void cancelTimer(uint64_t id) = 0;
};

// Creates ReactorLoop, ReactorPollLoop, or QueueLoop based on COMM_LOOP_MODE
std::shared_ptr<IEventLoop> createEventLoop();
const char* eventLoopModeName();

} // namespace comm

#endif // ARCH_COMM_CORE_EVENT_LOOP_HPP
