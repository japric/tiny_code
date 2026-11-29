#ifndef ARCH_COMM_CORE_APPLICATION_HPP
#define ARCH_COMM_CORE_APPLICATION_HPP

#include <memory>

#include "bus/message_bus.hpp"
#include "core/event_loop.hpp"
#include "transport/transport.hpp"

namespace comm {

class Application {
public:
    virtual ~Application() = default;

    static Application& instance();

    // Factory for isolated unit tests; when bus is null, uses an independent bus
    static std::unique_ptr<Application> create(IMessageBus* external_bus = nullptr);

    virtual IEventLoop& loop() = 0;
    virtual IMessageBus& bus() = 0;
    virtual ITransport& transport() = 0;
    virtual LoopbackTransport& loopbackTransport() = 0;

    // Run-once lifecycle: subsequent calls on the same instance return false.
    virtual bool run() = 0;
    virtual void stop() = 0;
};

} // namespace comm

#endif // ARCH_COMM_CORE_APPLICATION_HPP
