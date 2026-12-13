/**
 * @file    node_tx.c
 * @brief   Nadawanie ramek spod adresu wezla — patrz node_tx.h.
 */
#include "node_tx.h"
#include "protocol_gen.h"
#include "wsc_can.h"
#include <string.h>

#define STREAM_TX_TIMEOUT_MS 50u

static uint8_t s_node = MPC_NODE_DEFAULT;

void    node_tx_set_node(uint8_t node) { s_node = node; }
uint8_t node_tx_node(void)             { return s_node; }

void node_tx_event(uint8_t src, uint8_t code, const uint8_t *data, uint8_t len)
{
    (void)wsc_can_send(MPC_ID_PACK(MPC_FUNC_EVENT, s_node, src, code), data, len);
}

void node_tx_response(uint8_t op, uint8_t arg, uint8_t status, const uint8_t *data, uint8_t len)
{
    uint8_t d[8];
    if (len > MPC_RESPONSE_MAX_DATA) { len = MPC_RESPONSE_MAX_DATA; }
    d[0] = status;
    if (data != NULL && len > 0u) { memcpy(&d[1], data, len); }
    (void)wsc_can_send(MPC_ID_PACK(MPC_FUNC_RESPONSE, s_node, op, arg), d, (uint8_t)(1u + len));
}

void node_tx_stream_blob(uint8_t op, uint8_t arg, const uint8_t *buf, uint8_t len)
{
    uint8_t idx = 0u;
    uint8_t off = 0u;
    do {
        uint8_t n = (uint8_t)(len - off);
        if (n > MPC_STREAM_MAX_PAYLOAD) { n = MPC_STREAM_MAX_PAYLOAD; }
        const bool last = (uint8_t)(off + n) >= len;
        node_tx_stream_seg(op, arg, idx, last, &buf[off], n);
        off = (uint8_t)(off + n);
        idx++;
    } while (off < len);
}

void node_tx_stream_seg(uint8_t op, uint8_t arg, uint8_t idx, bool last,
                        const uint8_t *buf, uint8_t len)
{
    uint8_t d[8];
    if (len > MPC_STREAM_MAX_PAYLOAD) { len = MPC_STREAM_MAX_PAYLOAD; }
    d[0] = (uint8_t)((idx & MPC_STREAM_IMASK) | (last ? MPC_STREAM_LAST : 0u));
    memcpy(&d[1], buf, len);
    (void)wsc_can_send_wait(MPC_ID_PACK(MPC_FUNC_STREAM, s_node, op, arg), d,
                            (uint8_t)(1u + len), STREAM_TX_TIMEOUT_MS);
}

void node_tx_telemetry(uint8_t qty, const uint8_t d[8])
{
    (void)wsc_can_send(MPC_ID_PACK(MPC_FUNC_TELEMETRY, s_node, qty, 0u), d, 8u);
}
