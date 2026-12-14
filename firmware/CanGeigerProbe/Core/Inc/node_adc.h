/**
 * @file    node_adc.h
 * @brief   Tory analogowe sondy: HV, napiecie i prad zasilania, VDDA, temperatura MCU.
 *
 * ADC1 w sekwencji 5 kanalow (CubeMX): IN10 HV_meas (PA5), IN11 VIN_SENSE
 * (PA6), IN12 I_SENS (PA7), VREFINT, czujnik temperatury. Nadprobkowanie 16x
 * z przesunieciem 2 daje wynik 14-bitowy (0..16380). Przeliczenia
 * ratiometryczne wzgledem VREFINT, stale kalibracyjne z pamieci systemowej.
 *
 * Pomiar (E2 krok 2.5): na zadanie (co MEASURE_PERIOD) seria NODE_ADC_WIN
 * skanow, DMA w trybie normalnym (ADR 0002), kolejny skan zlecany po
 * odebraniu poprzedniego. Filtr IQM: kazdy kanal sortowany, srednia
 * srodkowej polowy serii (odrzuca zaklocenia impulsowe, np. od flybacka).
 * Seria trwa ok. 135 ms przy zegarze ADC 4 MHz.
 *
 * Kalibracja (ADR 0004): y = c1 * y_nom + c0 dla napiecia i pradu zasilania
 * oraz HV, nakladana tutaj — wszyscy odbiorcy widza wartosc skorygowana.
 * Srednia wartosci nominalnych z ostatnich pomiarow sluzy CAL_POINT.
 *
 * Wyniki w jednostkach rejestru wielkosci CanBusCommon: TUBE_HV 0,1 V,
 * SUPPLY_VOLTAGE mV, SUPPLY_CURRENT uA, VDDA mV, MCU_TEMP 0,01 degC.
 *
 * Zrodlo: CanGnssNode 22dbe14 (node_adc), rozszerzone o tor HV; filtr IQM
 * wg MPCC 351806e (wsc_adc).
 */
#ifndef NODE_ADC_H
#define NODE_ADC_H

#include "main.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NODE_ADC_WIN 16u        /**< skanow w serii (okno filtru IQM)      */

/** Tory z kalibracja uzytkownika (ADR 0004). */
typedef enum {
    NODE_ADC_CAL_VIN = 0,       /**< SUPPLY_VOLTAGE, mV                     */
    NODE_ADC_CAL_ISENS,         /**< SUPPLY_CURRENT, uA                     */
    NODE_ADC_CAL_HV,            /**< TUBE_HV, 0,1 V                         */
    NODE_ADC_CAL_N
} node_adc_cal_t;

typedef struct {
    bool     valid;           /**< co najmniej jeden komplet pomiarow         */
    uint32_t vdda_mv;         /**< VDDA z VREFINT                             */
    int32_t  hv_dv;           /**< napiecie anodowe, 0,1 V (dzielnik 1:1001)  */
    int32_t  vin_mv;          /**< napiecie zasilania (V_zas, za D7)          */
    int32_t  iin_ua;          /**< prad wejsciowy z INA186A4 (G 200, 0,5 Ohm) */
    bool     iin_saturated;   /**< wyjscie INA186 przy gornej granicy ADC     */
    int32_t  temp_cdeg;       /**< temperatura MCU, 0,01 degC                 */
    uint16_t raw[5];          /**< wynik IQM, skala 14 bit: HV, VIN, I, VREF, TEMP */
    uint32_t seq;             /**< numer kompletu (rosnie co pomiar)          */
} node_adc_t;

/** Kalibracja ADC, zalaczenie INA186 (EN_I_SENS). */
void node_adc_init(ADC_HandleTypeDef *hadc);

/** Zleca serie skanow, gdy poprzednia sie zakonczyla. */
void node_adc_start(void);

/** Prowadzi serie i przelicza wyniki po jej zakonczeniu. true = nowy komplet. */
bool node_adc_poll(void);

/** true, gdy seria jest w toku. */
bool node_adc_busy(void);

/** Ostatnie wyniki. */
const node_adc_t *node_adc_get(void);

/** Wspolczynniki toru: c0 w jednostkach wyniku (mV, uA, 0,1 V), c1 bezwymiarowe. */
void node_adc_set_cal(node_adc_cal_t ch, float c0, float c1);

/** Okno CAL_POINT: srednia wartosci nominalnych (bez korekcji) z ostatnich
 *  8 pomiarow toru i rozrzut max - min (spread moze byc NULL), w jednostkach
 *  wielkosci. false, gdy okno niepelne albo ktorys pomiar okna nasycony. */
bool node_adc_nominal(node_adc_cal_t ch, float *avg, float *spread);

#ifdef __cplusplus
}
#endif

#endif /* NODE_ADC_H */
