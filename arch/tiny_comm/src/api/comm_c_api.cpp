#include "api/comm_c_api.h"

#include <string>

#include "bus/message_bus.hpp"

extern "C" {

uint64_t comm_subscribe(const char* topic, comm_msg_cb_t cb, void* user_data) {
    if (topic == nullptr || cb == nullptr) {
        return 0;
    }
    try {
        return comm::IMessageBus::instance().subscribe(
            std::string(topic),
            [cb, user_data](const std::string& t, const std::string& p) {
                cb(t.c_str(), p.c_str(), user_data);
            });
    } catch (...) {
        return 0;
    }
}

int comm_unsubscribe(uint64_t sub_id) {
    if (sub_id == 0) {
        return -1;
    }
    try {
        return comm::IMessageBus::instance().unsubscribe(sub_id) ? 0 : -1;
    } catch (...) {
        return -1;
    }
}

int comm_publish(const char* topic, const char* payload) {
    if (topic == nullptr || payload == nullptr) {
        return -1;
    }
    try {
        comm::IMessageBus::instance().publish(std::string(topic), std::string(payload));
        return 0;
    } catch (...) {
        return -1;
    }
}

} // extern "C"
