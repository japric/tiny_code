#include <chrono>
#include <cstdint>
#include <memory>

#include "bus/message_bus.hpp"
#include "core/application.hpp"
#include "core/module.hpp"
#include "core/registry.hpp"

namespace comm {

class HeartbeatModule : public IModule {
public:
    const char* name() const override { return "heartbeat"; }

    void onStart(Application& app) override {
        counter_ = 0;
        publisher_ = std::make_unique<TopicPublisher<int>>(app.bus(), "sys.heartbeat");
        timer_id_ = app.loop().scheduleTimer(
            [this]() {
                ++counter_;
                if (publisher_) {
                    publisher_->publish(counter_);
                }
            },
            std::chrono::milliseconds(50),
            true);
    }

    void onStop(Application& app) override {
        if (timer_id_ != 0) {
            app.loop().cancelTimer(timer_id_);
            timer_id_ = 0;
        }
        publisher_.reset();
    }

private:
    uint64_t timer_id_{0};
    int counter_{0};
    std::unique_ptr<TopicPublisher<int>> publisher_;
};

std::unique_ptr<IModule> createHeartbeatModule() {
    return std::make_unique<HeartbeatModule>();
}

COMM_REGISTER_MODULE(HeartbeatModule)

} // namespace comm
