/**
 * @file    node_tx.h
 * @brief   Nadawanie ramek CanBusCommon spod adresu wezla: zdarzenia,
 *          odpowiedzi, transfery STREAM; pomocnicze zapisy little-endian.
 */
#ifndef NODE_TX_H
#define NODE_TX_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Adres wezla uzywany w polu NODE nadawanych ramek. */
void    node_tx_set_node(uint8_t node);
uint8_t node_tx_node(void);

void node_tx_event(uint8_t src, uint8_t code, const uint8_t *data, uint8_t len);
void node_tx_response(uint8_t op, uint8_t arg, uint8_t status, const uint8_t *data, uint8_t len);
/** Transfer bez struktury rekordowej: segmenty wypelniane do 7 B. */
void node_tx_stream_blob(uint8_t op, uint8_t arg, const uint8_t *buf, uint8_t len);
/** Segment transferu z jawnym indeksem (listy rekordow). */
void node_tx_stream_seg(uint8_t op, uint8_t arg, uint8_t idx, bool last,
                        const uint8_t *buf, uint8_t len);
/** Ramka TELEMETRY (8 B). */
void node_tx_telemetry(uint8_t qty, const uint8_t d[8]);

static inline void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static inline void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static inline uint8_t  sat8(uint32_t v)  { return (v > 255u) ? 255u : (uint8_t)v; }
static inline uint16_t sat16(uint32_t v) { return (v > 65535u) ? 65535u : (uint16_t)v; }

#ifdef __cplusplus
}
#endif

#endif /* NODE_TX_H */
