#include <memory>
#include <string>

#include "bus/message_bus.hpp"
#include "core/application.hpp"
#include "core/module.hpp"
#include "core/registry.hpp"

namespace comm {

class EchoModule : public IModule {
public:
    const char* name() const override { return "echo"; }

    void onStart(Application& app) override {
        sub_id_ = app.bus().subscribe(
            "echo.in",
            [&app](const std::string& /*topic*/, const std::string& payload) {
                const std::string reply = "echo:" + payload;
                app.bus().publish("echo.out", reply);
                app.transport().send("echo.out", reply);
            });
    }

    void onStop(Application& app) override {
        if (sub_id_ != kInvalidSubscriptionId) {
            app.bus().unsubscribe(sub_id_);
            sub_id_ = kInvalidSubscriptionId;
        }
    }

private:
    SubscriptionId sub_id_{kInvalidSubscriptionId};
};

std::unique_ptr<IModule> createEchoModule() {
    return std::make_unique<EchoModule>();
}

COMM_REGISTER_MODULE(EchoModule)

} // namespace comm
