#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api/comm_c_api.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "CHECK failed at %s:%d: %s\n",                 \
                    __FILE__, __LINE__, #cond);                              \
            abort();                                                         \
        }                                                                    \
    } while (0)

typedef struct {
    int count;
    char last_topic[64];
    char last_payload[64];
} CallbackState;

static void on_message(const char* topic, const char* payload, void* user_data) {
    CallbackState* st = (CallbackState*)user_data;
    st->count += 1;
    snprintf(st->last_topic, sizeof(st->last_topic), "%s", topic);
    snprintf(st->last_payload, sizeof(st->last_payload), "%s", payload);
}

int main(void) {
    CallbackState state1 = {0, "", ""};
    CallbackState state2 = {0, "", ""};

    /* Null parameter checks */
    CHECK(comm_subscribe(NULL, on_message, &state1) == 0);
    CHECK(comm_subscribe("c.topic", NULL, &state1) == 0);
    CHECK(comm_publish(NULL, "msg") != 0);
    CHECK(comm_publish("c.topic", NULL) != 0);
    CHECK(comm_unsubscribe(0) != 0);

    /* Multiple independent subscriptions on the same topic */
    uint64_t id1 = comm_subscribe("c.topic", on_message, &state1);
    uint64_t id2 = comm_subscribe("c.topic", on_message, &state2);
    CHECK(id1 != 0);
    CHECK(id2 != 0);
    CHECK(id1 != id2);

    CHECK(comm_publish("c.topic", "hello-c") == 0);
    CHECK(state1.count == 1);
    CHECK(state2.count == 1);
    CHECK(strcmp(state1.last_topic, "c.topic") == 0);
    CHECK(strcmp(state1.last_payload, "hello-c") == 0);

    /* Unsubscribe id1 only; id2 continues receiving */
    CHECK(comm_unsubscribe(id1) == 0);
    CHECK(comm_unsubscribe(id1) != 0);
    CHECK(comm_publish("c.topic", "second") == 0);
    CHECK(state1.count == 1);
    CHECK(state2.count == 2);
    CHECK(strcmp(state2.last_payload, "second") == 0);

    CHECK(comm_unsubscribe(id2) == 0);
    printf("[test_comm_c_api] all checks passed\n");
    return 0;
}
