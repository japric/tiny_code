#ifndef ARCH_COMM_TRANSPORT_TRANSPORT_HPP
#define ARCH_COMM_TRANSPORT_TRANSPORT_HPP

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace comm {

struct TransportMessage {
    std::string topic;
    std::string payload;
};

class ITransport {
public:
    using ReceiveHandler = std::function<void(std::string topic, std::string payload)>;

    virtual ~ITransport() = default;

    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual bool send(const std::string& topic, const std::string& payload) = 0;
    virtual void setReceiveHandler(ReceiveHandler handler) = 0;
};

class LoopbackTransport : public ITransport {
public:
    LoopbackTransport();
    ~LoopbackTransport() override;

    bool start() override;
    void stop() override;
    bool send(const std::string& topic, const std::string& payload) override;
    void setReceiveHandler(ReceiveHandler handler) override;

    bool isRunning() const;
    bool inject(const std::string& topic, const std::string& payload);
    std::vector<TransportMessage> sentMessages() const;
    void clearSentMessages();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace comm

#endif // ARCH_COMM_TRANSPORT_TRANSPORT_HPP
