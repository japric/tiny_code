#ifndef ARCH_COMM_API_COMM_C_API_H
#define ARCH_COMM_API_COMM_C_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Callback invoked on message delivery.
 * topic and payload are NUL-terminated and valid only during the callback.
 */
typedef void (*comm_msg_cb_t)(const char* topic, const char* payload, void* user_data);

/* Returns a non-zero subscription handle on success, or 0 on failure. */
uint64_t comm_subscribe(const char* topic, comm_msg_cb_t cb, void* user_data);

/* Returns 0 on success, non-zero on failure. */
int comm_unsubscribe(uint64_t sub_id);

/* Returns 0 on success, non-zero on failure. */
int comm_publish(const char* topic, const char* payload);

#ifdef __cplusplus
}
#endif

#endif /* ARCH_COMM_API_COMM_C_API_H */
