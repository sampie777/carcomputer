//
// Created by samuel on 19-7-22.
//

#ifndef APP_TEMPLATE_CANBUS_H
#define APP_TEMPLATE_CANBUS_H

#include <stdint.h>
#include "../../../../../state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned long id;
    uint8_t length;
    uint8_t data[8];
} CanMessage;

void canbus_init();
void canbus_check_messages(State *state);
void canbus_check_controller_connection(State *state);
int canbus_send(const CanMessage *message);
int canbus_send_lock_doors(const State *state, bool lock_doors);
int canbus_send_bcm_output_control(uint8_t lid, uint8_t control_param, uint8_t option);
int canbus_send_bcm_action(BcmActionsScreenOptions action);
int canbus_send_seatbelt_message(const State *state, bool set_seatbelt_on);
void canbus_dtc_read_start(State *state);
void canbus_dtc_read_stop(State *state);

#ifdef __cplusplus
}
#endif

#endif //APP_TEMPLATE_CANBUS_H
