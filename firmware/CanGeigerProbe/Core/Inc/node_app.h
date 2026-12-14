/**
 * @file    node_app.h
 * @brief   Aplikacja CanGeigerProbe — inicjalizacja, petla glowna, zadania.
 *
 * Wszystkie ramki na magistrali sa ramkami CanBusCommon (profil 2, rewizja
 * 2.1): identyfikatory, kody i uklady ladunkow pochodza z protocol_gen.h,
 * generowanego z common.yaml i protocol/device.yaml.
 *
 * Podzial (E2 krok 2.3):
 *   - node_app  — inicjalizacja, zadania schedulera (wsc_sched): pomiar ADC,
 *     telemetria, HEARTBEAT, status (wsc_status, zbocze CRITICAL_ALARM);
 *     stan czujnikow; nastawy z parametrow;
 *   - node_cmd  — dyspozytor komend REQUEST;
 *   - node_tx   — nadawanie zdarzen, odpowiedzi i transferow STREAM.
 *
 * Zakres funkcji:
 *   - zdarzenia BOOT, HEARTBEAT, SENSOR_FAULT / SENSOR_BACK, BUS_RECOVERED
 *     (CAN i I2C), CONFIG_CHANGED, CRITICAL_ALARM;
 *   - telemetria: SUPPLY_VOLTAGE, SUPPLY_CURRENT, MCU_TEMP, VDDA; kanaly
 *     radiometryczne i TUBE_HV z VALID = 0 do E3/E4 (device.yaml);
 *   - komendy: PING, GET_INFO, GET_STATUS, GET_CAPABILITIES, READ_AVG,
 *     GET_TIME, SET_TIME, RESET, ENTER_BOOTLOADER, GET_COUNTERS,
 *     CLEAR_COUNTERS, READ_PARAM, WRITE_PARAM, SAVE_CONFIG, LOAD_DEFAULTS,
 *     LIST_PARAMS, LIST_CHANNELS, GET_STATUS_EXT, SELF_TEST, LIST_SENSORS,
 *     READ_SENSOR, CAL_POINT (wsc_cal, ADR 0010 CanBusCommon; metrologia
 *     ADR 0004 sondy) oraz wlasne READ_RAW_COUNTS (tor zliczania)
 *     i GET_HV_STATUS; pozostale -> ERR_UNKNOWN_CMD; SET_TIME_SYNC
 *     przyjmowane bez odpowiedzi (odbiornik osi czasu poziomu 1, krok 2.6);
 *   - niezawodnosc (E2 krok 2.4): wsc_safety (wyjatki -> rekord .noinit
 *     i reset, licznik startow, petla resetow, PVD, zapas stosu),
 *     wsc_selftest (POST i test okresowy), IWDG ok. 2 s; pola BOOT
 *     i HEARTBEAT.FLAGS z tych zrodel;
 *   - pomiary (E2 krok 2.5): seria skanow ADC co MEASURE_PERIOD z filtrem
 *     IQM, korekcja CAL_* (ADR 0004), SENSOR_FAULT przy braku kompletow;
 *   - CAPABILITIES zglasza wylacznie zaimplementowane zdolnosci
 *     (NODE_CAPABILITIES).
 *
 * Generator HV pozostaje wylaczony: TIM2 nie jest uruchamiany, PA2 (bramka
 * klucza) trzymana nisko przez R7 (ADR 0003 p. 5).
 */
#ifndef NODE_APP_H
#define NODE_APP_H

#include "main.h"
#include "protocol_gen.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Zdolnosci obrazu — tylko to, co zaimplementowane (CONFORMANCE.md).
 * Docelowa maska MPC_CAPABILITIES z device.yaml osiagana etapami E2-E5. */
#define NODE_CAPABILITIES (MPC_CAP_TELEMETRY | MPC_CAP_PARAMS_NV | MPC_CAP_RTC | \
                           MPC_CAP_BOOTLOADER | MPC_CAP_LIST_PARAMS | \
                           MPC_CAP_LIST_CHANNELS | MPC_CAP_COUNTERS | MPC_CAP_CAL_LOCK | \
                           MPC_CAP_STATUS_EXT | MPC_CAP_SELF_TEST | MPC_CAP_SENSORS | \
                           MPC_CAP_CAL_POINT | MPC_CAP_TIME_SYNC | \
                           MPC_CAP_ADDR_CONFLICT_DETECT)

void node_app_init(void);
void node_app_poll(void);

/* --- dla node_cmd --- */

/** Przeniesienie parametrow na peryferia i zadania (po WRITE_PARAM, LOAD_DEFAULTS). */
void node_app_apply_params(void);

/** Wartosc kanalu w jednostkach rejestru wielkosci; false = kanal nieznany. */
bool node_app_channel_value(uint8_t qty, int32_t *value, uint8_t *flags);

/** Reset po nadaniu odpowiedzi; to_bootloader — z zadaniem wejscia do BL. */
void node_app_request_reset(bool to_bootloader);

/** Biezacy obraz GET_STATUS. */
void node_app_status(uint8_t st[MPC_STATUS_LEN]);

/** Zerowanie licznikow GET_COUNTERS (CAN, I2C). */
void node_app_clear_counters(void);

/** Autotest (POST): maska usterek BOOT.POST_MASK, 0 = komplet zaliczony. */
uint8_t node_app_post(void);

/** Obraz GET_STATUS_EXT (13 B). */
void node_app_status_ext(uint8_t d[MPC_STATUS_EXT_LEN]);

/** Zegar ustawiony komenda SET_TIME (waznosc RTC dla CAL_DATE). */
void node_app_note_time_set(void);

/** RTC ustawiony od startu: SET_TIME albo przyjete SET_TIME_SYNC. */
bool node_app_time_synced(void);

/** SET_TIME_SYNC z magistrali (ARG = adres zrodla) — odbiornik osi czasu
 *  poziomu 1 (wsc_timesync, CanBusCommon ADR 0007). Bez odpowiedzi. */
void node_app_time_sync_rx(uint8_t src, const uint8_t *data, uint8_t len);

/** Status czujnika wg pozycji w mpc_sensor_ids (MPC_SSTAT_*). */
uint8_t node_app_sensor_status(uint8_t idx);

#ifdef __cplusplus
}
#endif

#endif /* NODE_APP_H */
