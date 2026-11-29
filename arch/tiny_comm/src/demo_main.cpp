#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#include "api/comm_c_api.h"
#include "core/application.hpp"
#include "core/event_loop.hpp"
#include "core/registry.hpp"

namespace {

struct DemoStats {
    std::atomic<int> echo_count{0};
    std::atomic<int> heartbeat_count{0};
};

void onEchoMessage(const char* topic, const char* payload, void* user_data) {
    auto* stats = static_cast<DemoStats*>(user_data);
    const int n = stats->echo_count.fetch_add(1) + 1;
    std::printf("[c_api] topic=%s payload=%s count=%d\n", topic, payload, n);
}

void onHeartbeatMessage(const char* topic, const char* payload, void* user_data) {
    auto* stats = static_cast<DemoStats*>(user_data);
    const int n = stats->heartbeat_count.fetch_add(1) + 1;
    std::printf("[c_api] topic=%s payload=%s count=%d\n", topic, payload, n);
}

} // namespace

int main() {
    std::printf("[demo] reg_mode=%s loop_mode=%s\n",
                comm::regModeName(),
                comm::eventLoopModeName());

    comm::registerBuiltinModules();

    DemoStats stats;
    const uint64_t echo_sub = comm_subscribe("echo.out", &onEchoMessage, &stats);
    const uint64_t hb_sub = comm_subscribe("sys.heartbeat", &onHeartbeatMessage, &stats);

    auto& app = comm::Application::instance();

    // External thread simulates incoming transport messages and timed shutdown
    std::thread driver([&app]() {
        while (!app.loopbackTransport().isRunning()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        app.loopbackTransport().inject("echo.in", "ping-1");
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        app.loopbackTransport().inject("echo.in", "ping-2");
        std::this_thread::sleep_for(std::chrono::milliseconds(140));
        app.stop();
    });

    const bool ok = app.run();
    driver.join();

    comm_unsubscribe(echo_sub);
    comm_unsubscribe(hb_sub);

    const auto sent = app.loopbackTransport().sentMessages();
    std::printf("[demo] exited ok=%d echo=%d heartbeat=%d transport_sent=%zu\n",
                ok ? 1 : 0,
                stats.echo_count.load(),
                stats.heartbeat_count.load(),
                sent.size());

    return (ok && stats.echo_count.load() == 2 && stats.heartbeat_count.load() >= 2) ? 0 : 1;
}
