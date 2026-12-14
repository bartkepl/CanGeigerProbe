/**
 * @file    node_cal.h
 * @brief   Kalibracja torow MCU: porty wspolnego silnika wsc_cal (CAL_POINT
 *          0x23, CAL_DATE 0x0D — rewizja 2.2, ADR 0010 CanBusCommon) i przeniesienie
 *          wspolczynnikow CAL_* na tory node_adc. Metrologia: ADR 0004 sondy.
 */
#ifndef NODE_CAL_H
#define NODE_CAL_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Rejestracja portow w wsc_cal (okno nominalne, data z RTC, przeladowanie). */
void node_cal_init(void);

/** Przeniesienie parametrow CAL_* na tory node_adc (po starcie i zmianach). */
void node_cal_apply_params(void);

#ifdef __cplusplus
}
#endif

#endif /* NODE_CAL_H */
