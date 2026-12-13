#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "bus/message_bus.hpp"
#include "core/application.hpp"
#include "core/event_loop.hpp"
#include "core/module.hpp"
#include "core/registry.hpp"

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n",                  \
                         __FILE__, __LINE__, #cond);                               \
            std::abort();                                                          \
        }                                                                          \
    } while (0)

namespace {

void testBuiltinModulesAndEndToEnd() {
    comm::registerBuiltinModules();

    auto& reg = comm::ModuleRegistry::instance();
    auto created = reg.createAll();
    CHECK(created.size() == 2);

    std::set<std::string> names;
    for (const auto& mod : created) {
        names.insert(mod->name());
    }
    CHECK(names.size() == 2);
    CHECK(names.count("echo") == 1);
    CHECK(names.count("heartbeat") == 1);

    auto app = comm::Application::create();
    std::vector<std::string> echoed;
    std::atomic<int> heartbeats{0};

    const auto echo_sub = app->bus().subscribe(
        "echo.out",
        [&echoed](const std::string& /*topic*/, const std::string& payload) {
            echoed.push_back(payload);
        });
    const auto hb_sub = app->bus().subscribe(
        "sys.heartbeat",
        [&heartbeats](const std::string& /*topic*/, const std::string& /*payload*/) {
            heartbeats.fetch_add(1);
        });

    std::thread producer([&app]() {
        while (!app->loopbackTransport().isRunning()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(app->loopbackTransport().inject("echo.in", "hello"));
        CHECK(app->loopbackTransport().inject("echo.in", "world"));
        std::this_thread::sleep_for(std::chrono::milliseconds(130));
        app->stop();
    });

    CHECK(app->run());
    producer.join();

    app->bus().unsubscribe(echo_sub);
    app->bus().unsubscribe(hb_sub);

    CHECK(echoed.size() == 2);
    CHECK(echoed[0] == "echo:hello");
    CHECK(echoed[1] == "echo:world");
    CHECK(heartbeats.load() >= 1);
    CHECK(app->loopbackTransport().sentMessages().size() == 2);
    CHECK(!app->loopbackTransport().inject("echo.in", "after-stop"));
}

void testEventLoopPostStopAndExceptionIsolation() {
    auto loop = comm::createEventLoop();
    CHECK(loop->init());

    std::vector<int> order;
    std::thread::id loop_tid;

    std::thread runner([&]() {
        loop_tid = std::this_thread::get_id();
        CHECK(loop->run());
    });

    // Post tasks from another thread including an exception-throwing task
    loop->post([&]() { order.push_back(1); });
    loop->post([]() { throw std::runtime_error("isolated task error"); });
    loop->post([&]() {
        CHECK(std::this_thread::get_id() == loop_tid);
        order.push_back(2);
        loop->stop();
        loop->stop(); // idempotent duplicate stop inside callback
    });

    runner.join();
    loop->stop(); // idempotent stop after run exited
    CHECK(!loop->run()); // run-once contract: second run returns false

    CHECK(order.size() == 2);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);

    // Stop before first run returns true once, then subsequent run returns false
    auto stopped_loop = comm::createEventLoop();
    CHECK(stopped_loop->init());
    stopped_loop->stop();
    CHECK(stopped_loop->run());
    CHECK(!stopped_loop->run());
}

void testEventLoopTimers() {
    auto loop = comm::createEventLoop();
    CHECK(loop->init());

    std::vector<std::string> events;
    uint64_t repeat_id = 0;
    int repeat_count = 0;

    // Schedule a slow timer first, then insert an earlier timer while loop is running
    const uint64_t slow_id = loop->scheduleTimer(
        [&]() {
            events.push_back("slow");
            loop->stop();
        },
        std::chrono::milliseconds(160),
        false);
    CHECK(slow_id != 0);

    repeat_id = loop->scheduleTimer(
        [&]() {
            ++repeat_count;
            events.push_back("repeat");
            if (repeat_count == 2) {
                // Self-cancel inside repeating callback must not reschedule
                loop->cancelTimer(repeat_id);
            }
        },
        std::chrono::milliseconds(30),
        true);
    CHECK(repeat_id != 0);

    std::thread injector([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        const uint64_t early_id = loop->scheduleTimer(
            [&]() { events.push_back("early"); },
            std::chrono::milliseconds(5),
            false);
        CHECK(early_id != 0);
    });

    CHECK(loop->run());
    injector.join();

    CHECK(repeat_count == 2);
    CHECK(!events.empty());
    CHECK(events.front() == "early");
    CHECK(events.back() == "slow");
}

// Cancel a pending one-shot timer from another thread before it fires.
// The loop must run past the canceled deadline so the stale heap node is
// actually popped (covers REACTOR_POLL lazy-deletion tombstone branch).
void testCancelPendingFutureTimer() {
    auto loop = comm::createEventLoop();
    CHECK(loop->init());

    std::vector<std::string> events;
    bool future_fired = false;

    // Far-future one-shot timer to be canceled before it fires.
    const uint64_t future_id = loop->scheduleTimer(
        [&]() { future_fired = true; events.push_back("future"); },
        std::chrono::milliseconds(80),
        false);
    CHECK(future_id != 0);

    // Cancel it from another thread shortly after run() begins.
    std::thread canceller([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        loop->cancelTimer(future_id);
    });

    // Stop the loop only after the canceled timer's deadline has passed, so the
    // stale heap node is popped and甄别为墓碑 in the REACTOR_POLL path.
    loop->scheduleTimer(
        [&]() { events.push_back("stop"); loop->stop(); },
        std::chrono::milliseconds(150),
        false);

    CHECK(loop->run());
    canceller.join();

    CHECK(!future_fired);
    // "stop" present, "future" absent.
    CHECK(events.size() == 1);
    CHECK(events.back() == "stop");
}

void testMessageBusPubSubAndReentrancy() {
    auto bus = comm::IMessageBus::create();

    std::vector<std::string> exact_log;
    std::vector<std::string> wild_log;

    const auto s1 = bus->subscribe("t.a", [&](const std::string& topic, const std::string& payload) {
        exact_log.push_back(topic + "=" + payload);
    });
    const auto s2 = bus->subscribe("t.a", [&](const std::string& /*topic*/, const std::string& payload) {
        exact_log.push_back("dup:" + payload);
    });
    const auto sw = bus->subscribe("", [&](const std::string& topic, const std::string& payload) {
        wild_log.push_back(topic + "=" + payload);
    });

    CHECK(s1 != comm::kInvalidSubscriptionId);
    CHECK(s2 != comm::kInvalidSubscriptionId);
    CHECK(s1 != s2);

    bus->publish("t.a", "v1");
    CHECK(exact_log.size() == 2);
    CHECK(wild_log.size() == 1);

    // Unsubscribing one handle on the same topic keeps the other active
    CHECK(bus->unsubscribe(s2));
    CHECK(!bus->unsubscribe(s2));
    bus->publish("t.a", "v2");
    CHECK(exact_log.size() == 3);
    CHECK(wild_log.size() == 2);

    // Reentrancy: callback A unsubscribes B (also in snapshot), self-unsubscribes, and publishes nested topic
    int b_calls = 0;
    int nested_calls = 0;
    comm::SubscriptionId sub_a = comm::kInvalidSubscriptionId;
    comm::SubscriptionId sub_b = comm::kInvalidSubscriptionId;

    const auto sub_nested = bus->subscribe("t.nested", [&](const std::string&, const std::string&) {
        ++nested_calls;
    });

    sub_a = bus->subscribe("t.reenter", [&](const std::string&, const std::string&) {
        bus->unsubscribe(sub_b);
        bus->unsubscribe(sub_a);
        bus->publish("t.nested", "ok");
    });
    sub_b = bus->subscribe("t.reenter", [&](const std::string&, const std::string&) {
        ++b_calls;
    });

    bus->publish("t.reenter", "go");
    CHECK(b_calls == 0);
    CHECK(nested_calls == 1);

    // Second publish must not fire self-unsubscribed sub_a
    bus->publish("t.reenter", "go2");
    CHECK(nested_calls == 1);

    CHECK(bus->unsubscribe(sub_nested));
    CHECK(bus->unsubscribe(s1));
    CHECK(bus->unsubscribe(sw));
}

void testTopicPublisherDeduplication() {
    auto bus = comm::IMessageBus::create();
    std::vector<std::string> ints;
    std::vector<std::string> bools;

    bus->subscribe("pub.int", [&](const std::string&, const std::string& p) { ints.push_back(p); });
    bus->subscribe("pub.bool", [&](const std::string&, const std::string& p) { bools.push_back(p); });

    comm::TopicPublisher<int> int_pub(*bus, "pub.int");
    CHECK(int_pub.publish(0));   // first publish always fires even for default value
    CHECK(!int_pub.publish(0));  // duplicate skipped
    CHECK(int_pub.publish(42));
    CHECK(!int_pub.publish(42));

    CHECK(ints.size() == 2);
    CHECK(ints[0] == "0");
    CHECK(ints[1] == "42");

    comm::TopicPublisher<bool> bool_pub(*bus, "pub.bool");
    CHECK(bool_pub.publish(false));
    CHECK(!bool_pub.publish(false));
    CHECK(bool_pub.publish(true));
    CHECK(bools.size() == 2);
    CHECK(bools[0] == "false");
    CHECK(bools[1] == "true");
}

void testSymmetricShutdownOrder() {
    std::vector<std::string> trace;

    class ProbeModule : public comm::IModule {
    public:
        ProbeModule(std::string mod_name, std::vector<std::string>& log)
            : name_(std::move(mod_name)), log_(log) {}

        const char* name() const override { return name_.c_str(); }

        void onStart(comm::Application& app) override {
            CHECK(app.loopbackTransport().isRunning());
            log_.push_back("start:" + name_);
            if (name_ == "m2") {
                app.loop().post([&app]() { app.stop(); });
            }
        }

        void onStop(comm::Application& app) override {
            // transport must already be stopped before any module onStop runs
            CHECK(!app.loopbackTransport().isRunning());
            log_.push_back("stop:" + name_);
        }

    private:
        std::string name_;
        std::vector<std::string>& log_;
    };

    auto& reg = comm::ModuleRegistry::instance();
    reg.clear();
    reg.registerFactory([&]() { return std::make_unique<ProbeModule>("m1", trace); });
    reg.registerFactory([&]() { return std::make_unique<ProbeModule>("m2", trace); });

    auto app = comm::Application::create();
    CHECK(app->run());
    CHECK(!app->run()); // run-once contract: second run returns false without restarting modules

    CHECK(trace.size() == 4);
    CHECK(trace[0] == "start:m1");
    CHECK(trace[1] == "start:m2");
    CHECK(trace[2] == "stop:m2");
    CHECK(trace[3] == "stop:m1");
}

} // namespace

int main() {
    testBuiltinModulesAndEndToEnd();
    testEventLoopPostStopAndExceptionIsolation();
    testEventLoopTimers();
    testCancelPendingFutureTimer();
    testMessageBusPubSubAndReentrancy();
    testTopicPublisherDeduplication();
    testSymmetricShutdownOrder();
    std::printf("[test_comm] all tests passed (reg=%s, loop=%s)\n",
                comm::regModeName(),
                comm::eventLoopModeName());
    return 0;
}
