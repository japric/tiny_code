#include "core/application.hpp"

#include <atomic>
#include <utility>
#include <vector>

#include "core/module.hpp"
#include "core/registry.hpp"

namespace comm {
namespace {

class ApplicationImpl : public Application {
public:
    explicit ApplicationImpl(IMessageBus* external_bus)
        : loop_(createEventLoop()) {
        if (external_bus != nullptr) {
            bus_ = external_bus;
        } else {
            owned_bus_ = IMessageBus::create();
            bus_ = owned_bus_.get();
        }
    }

    ~ApplicationImpl() override {
        stop();
    }

    IEventLoop& loop() override { return *loop_; }
    IMessageBus& bus() override { return *bus_; }
    ITransport& transport() override { return transport_; }
    LoopbackTransport& loopbackTransport() override { return transport_; }

    bool run() override {
        if (has_run_.exchange(true, std::memory_order_acq_rel)) {
            return false;
        }
        if (!loop_->init()) {
            return false;
        }

        // Route all transport ingress onto the event-loop thread before publishing
        transport_.setReceiveHandler([this](std::string topic, std::string payload) {
            loop_->post([this, t = std::move(topic), p = std::move(payload)]() {
                bus_->publish(t, p);
            });
        });

        if (!transport_.start()) {
            transport_.setReceiveHandler(nullptr);
            return false;
        }

        modules_ = ModuleRegistry::instance().createAll();
        for (auto& mod : modules_) {
            mod->onStart(*this);
        }

        bool ok = loop_->run();

        // Symmetric teardown: cut off external ingress before stopping modules in reverse order
        transport_.stop();
        transport_.setReceiveHandler(nullptr);

        for (auto it = modules_.rbegin(); it != modules_.rend(); ++it) {
            (*it)->onStop(*this);
        }
        modules_.clear();
        return ok;
    }

    void stop() override {
        loop_->stop();
    }

private:
    std::shared_ptr<IEventLoop> loop_;
    std::unique_ptr<IMessageBus> owned_bus_;
    IMessageBus* bus_{nullptr};
    LoopbackTransport transport_;
    std::vector<std::unique_ptr<IModule>> modules_;
    std::atomic<bool> has_run_{false};
};

} // namespace

Application& Application::instance() {
    static ApplicationImpl app(&IMessageBus::instance());
    return app;
}

std::unique_ptr<Application> Application::create(IMessageBus* external_bus) {
    return std::make_unique<ApplicationImpl>(external_bus);
}

} // namespace comm
