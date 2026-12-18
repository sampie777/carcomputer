//
// Created by samuel on 21-7-22.
//

#ifndef APP_TEMPLATE_MCP2515_WRAPPER_H
#define APP_TEMPLATE_MCP2515_WRAPPER_H


#include "canbus.h"

#define MCP2515_EFLG_RXEP   (1 << 3)
#define MCP2515_EFLG_TXBO   (1 << 5)
#define MCP2515_EFLG_RX0OVR (1 << 6)
#define MCP2515_EFLG_RX1OVR (1 << 7)

#ifdef __cplusplus
extern "C" {
#endif

    int mcp2515_init(bool listen_only);
    int mcp2515_read_message(CanMessage *message);
    int mcp2515_send_message(const CanMessage *message);
    int mcp2515_set_diag_filter(uint32_t rx_id);
    uint8_t mcp2515_get_mode();
    uint8_t mcp2515_get_config3();
    uint8_t mcp2515_get_error_flags();
    void mcp2515_clear_rx_overflow();

#ifdef __cplusplus
}
#endif

#endif //APP_TEMPLATE_MCP2515_WRAPPER_H
