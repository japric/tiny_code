#ifndef ARCH_COMM_BUS_MESSAGE_BUS_HPP
#define ARCH_COMM_BUS_MESSAGE_BUS_HPP

#include <cstdint>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>

namespace comm {

using SubscriptionId = uint64_t;
constexpr SubscriptionId kInvalidSubscriptionId = 0;

using MessageCallback = std::function<void(const std::string& topic, const std::string& payload)>;

class IMessageBus {
public:
    virtual ~IMessageBus() = default;

    static IMessageBus& instance();
    static std::unique_ptr<IMessageBus> create();

    // Empty topic subscribes to all published topics (wildcard)
    virtual SubscriptionId subscribe(const std::string& topic, MessageCallback cb) = 0;
    virtual bool unsubscribe(SubscriptionId id) = 0;
    virtual void publish(const std::string& topic, const std::string& payload) = 0;
    virtual void clear() = 0;
};

// Publishes values only on first call or when the value changes (event-loop thread affinity)
template <typename T>
class TopicPublisher {
public:
    TopicPublisher(IMessageBus& bus, std::string topic)
        : bus_(bus), topic_(std::move(topic)) {}

    bool publish(const T& value) {
        if (initialized_ && last_value_ == value) {
            return false;
        }
        last_value_ = value;
        initialized_ = true;
        bus_.publish(topic_, serialize(value));
        return true;
    }

private:
    static std::string serialize(const T& value) {
        if constexpr (std::is_same_v<T, bool>) {
            return value ? "true" : "false";
        } else if constexpr (std::is_same_v<T, std::string>) {
            return value;
        } else {
            std::ostringstream oss;
            oss << value;
            return oss.str();
        }
    }

    IMessageBus& bus_;
    std::string topic_;
    T last_value_{};
    bool initialized_{false};
};

} // namespace comm

#endif // ARCH_COMM_BUS_MESSAGE_BUS_HPP
