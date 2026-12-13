/**
 * @file    node_cal.h
 * @brief   Kalibracja torow pomiarowych MCU (ADR 0004): wspolczynniki CAL_*
 *          i komenda CAL_POINT liczona w wezle.
 */
#ifndef NODE_CAL_H
#define NODE_CAL_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NODE_CAL_MAX_CHANGED 3u     /* C1, C0, CAL_DATE */

/** Przeniesienie parametrow CAL_* na tory node_adc (po starcie i zmianach). */
void node_cal_apply_params(void);

/** Obsluga CAL_POINT. qty = ARG, data/len = dane ramki.
 *  Zwraca kod statusu (MPC_OK / MPC_ERR_*); x_out — srednia nominalna wezla
 *  w jednostkach wielkosci (wazna przy MPC_OK). Po punkcie B changed[]
 *  zawiera id zmienionych parametrow (do zdarzen CONFIG_CHANGED). */
uint8_t node_cal_point(uint8_t qty, const uint8_t *data, uint8_t len, int32_t *x_out,
                       uint8_t changed[NODE_CAL_MAX_CHANGED], uint8_t *n_changed);

#ifdef __cplusplus
}
#endif

#endif /* NODE_CAL_H */
