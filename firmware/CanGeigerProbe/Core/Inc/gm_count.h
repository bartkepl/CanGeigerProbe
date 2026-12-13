/**
 * @file    gm_count.h
 * @brief   Tor zliczania impulsow tuby: DAC1 (prog) -> COMP1 -> LPTIM1.
 *
 * COMP1: wejscie + = SIGNAL (PA1), wejscie - = DAC1 kanal 1, polaryzacja
 * odwrocona — spoczynek niski, impuls tuby (spadek SIGNAL ponizej progu)
 * daje stan wysoki; blanking TIM2_OC3 wymusza stan niski i nie tworzy
 * zboczy (PLAN.md §8.1). LPTIM1 liczy zbocza narastajace wyjscia COMP1
 * (filtr cyfrowy 8 probek zegara APB = 2 us przy 4 MHz).
 *
 * Licznik 32-bitowy: 16-bitowy CNT + starsze slowo zwiekszane w przerwaniu
 * ARRM (ARR = 0xFFFF). Odczyt CNT dwukrotny do zgodnosci (RM0394, LPTIM
 * taktowany asynchronicznie wzgledem odczytu).
 */
#ifndef GM_COUNT_H
#define GM_COUNT_H

#include "main.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Ustawia prog, startuje DAC1, COMP1 i LPTIM1. */
void gm_count_init(DAC_HandleTypeDef *hdac, COMP_HandleTypeDef *hcomp,
                   LPTIM_HandleTypeDef *hlptim, uint16_t threshold_mv, uint32_t vdda_mv);

/** Przelicza prog COMP_THRESHOLD (mV) na kod DAC wzgledem zmierzonego VDDA. */
void gm_count_set_threshold(uint16_t threshold_mv, uint32_t vdda_mv);

/** Zliczenia od startu (32 bit, zawijane). */
uint32_t gm_count_total(void);

/** Biezacy stan wyjscia COMP1 (0 = spoczynek). */
uint8_t gm_count_comp_level(void);

#ifdef __cplusplus
}
#endif

#endif /* GM_COUNT_H */
