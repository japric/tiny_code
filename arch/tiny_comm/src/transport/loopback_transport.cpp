#include "transport/transport.hpp"

#include <mutex>
#include <utility>

namespace comm {

struct LoopbackTransport::Impl {
    mutable std::mutex mutex;
    bool running{false};
    ReceiveHandler handler;
    std::vector<TransportMessage> sent;
};

LoopbackTransport::LoopbackTransport() : impl_(std::make_unique<Impl>()) {}

LoopbackTransport::~LoopbackTransport() = default;

bool LoopbackTransport::start() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->running = true;
    return true;
}

void LoopbackTransport::stop() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->running = false;
}

bool LoopbackTransport::send(const std::string& topic, const std::string& payload) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->running) {
        return false;
    }
    impl_->sent.push_back(TransportMessage{topic, payload});
    return true;
}

void LoopbackTransport::setReceiveHandler(ReceiveHandler handler) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->handler = std::move(handler);
}

bool LoopbackTransport::isRunning() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->running;
}

bool LoopbackTransport::inject(const std::string& topic, const std::string& payload) {
    ReceiveHandler handler;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (!impl_->running) {
            return false;
        }
        handler = impl_->handler;
    }
    if (handler) {
        handler(topic, payload);
    }
    return true;
}

std::vector<TransportMessage> LoopbackTransport::sentMessages() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->sent;
}

void LoopbackTransport::clearSentMessages() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->sent.clear();
}

} // namespace comm
