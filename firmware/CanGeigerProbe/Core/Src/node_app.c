/**
 * @file    node_app.c
 * @brief   Aplikacja CanGeigerProbe — patrz node_app.h.
 *
 * Wzorzec: CanGnssNode 22dbe14 (node_app.c, obraz E1) i MPCC 351806e
 * (wsc_app.c: kolejnosc inicjalizacji, zadania schedulera, status).
 */
#include "node_app.h"
#include "node_cmd.h"
#include "node_tx.h"
#include "node_adc.h"
#include "node_cal.h"
#include "gm_count.h"
#include "wsc_can.h"
#include "wsc_clock.h"
#include "wsc_config.h"
#include "wsc_i2c.h"
#include "wsc_mcp79410.h"
#include "wsc_safety.h"
#include "wsc_sched.h"
#include "wsc_selftest.h"
#include "wsc_status.h"
#include "wsc_watchdog.h"
#include <string.h>

extern ADC_HandleTypeDef   hadc1;
extern CAN_HandleTypeDef   hcan1;
extern COMP_HandleTypeDef  hcomp1;
extern DAC_HandleTypeDef   hdac1;
extern I2C_HandleTypeDef   hi2c1;
extern LPTIM_HandleTypeDef hlptim1;

#define ADC_FAULT_PERIODS    3u      /* brak kompletu przez 3 okresy -> SENSOR_FAULT */
#define ADC_FAULT_MARGIN_MS  500u
#define STATUS_PERIOD_MS     200u
#define STATUS_GRACE_MIN_MS  5000u
#define SELFTEST_PERIOD_MS   2000u
#define WATCHDOG_MS          2000u
#define STACK_LOW_B          128u
#define RESET_LOOP_FAULTS    3u
#define RESET_DELAY_MS       60u
#define BL_DELAY_MS          200u
#define VDDA_NOMINAL_MV      3300u

/* Metadane bootloadera (common/bootloader/bl.h) — do testu CRC obrazu. */
#define BL_META_ADDR         0x08003800u
#define BL_META_MAGIC        0x314D4C42u
#define APP_BASE             0x08004000u
#define APP_MAX              0x3B800u
#define BL_BOOT_REQ_ADDR     0x10000000u
#define BL_BOOT_REQ_MAGIC    0xB00710ADu

/* Indeksy czujnikow wg mpc_sensor_ids (bitmapy PRESENT/FAULT w GET_STATUS). */
enum { SI_GM_TUBE = 0, SI_HV_MON, SI_SUPPLY, SI_MCU };

typedef enum { SS_NONE = 0, SS_PRESENT, SS_FAULT } sensor_state_t;

static uint16_t  s_comp_thr_mv;
static uint32_t  s_vdda_mv = VDDA_NOMINAL_MV;
static uint8_t   s_seq[MPC_CHANNEL_COUNT];

static uint8_t   s_reset_cause;
static uint8_t   s_meta_fail;      /* CRC obrazu niezgodna z metadanymi BL */
static bool      s_time_synced;    /* SET_TIME od startu (ERR2.TIME_UNSYNCED) */
static sensor_state_t s_sensor[MPC_SENSOR_COUNT];

static bool      s_reset_pending;
static uint32_t  s_reset_at;
static uint32_t  s_reset_delay;
static bool      s_low_power;

static int       s_task_tlm = -1;
static int       s_task_hb  = -1;
static int       s_task_adc = -1;
static uint32_t  s_measure_ms = 1000u;
static uint32_t  s_adc_last;       /* tik ostatniego kompletu ADC */

/* --------------------------------------------------------------------------- */
static int32_t cfg(uint8_t id, int32_t fallback)
{
    int32_t v = fallback;
    (void)wsc_config_get(id, &v);
    return v;
}

/* Przeniesienie parametrow na peryferia i zadania. Wolane po starcie,
 * po WRITE_PARAM i po LOAD_DEFAULTS — zmiana dziala od razu (common.yaml). */
void node_app_apply_params(void)
{
    const uint8_t node = (uint8_t)cfg(MPC_PARAM_NODE_ID, MPC_NODE_DEFAULT);
    if (node != node_tx_node()) {
        node_tx_set_node(node);
        wsc_can_set_node(node);
    }
    wsc_sched_set_period(s_task_tlm, (uint32_t)cfg(MPC_PARAM_TELEMETRY_PERIOD, 2000));
    wsc_sched_set_period(s_task_hb,  (uint32_t)cfg(MPC_PARAM_HEARTBEAT_PERIOD, 10000));
    s_measure_ms = (uint32_t)cfg(MPC_PARAM_MEASURE_PERIOD, 1000);
    wsc_sched_set_period(s_task_adc, s_measure_ms);
    node_cal_apply_params();
    s_low_power   = cfg(MPC_PARAM_LOW_POWER, 1) != 0;
    s_comp_thr_mv = (uint16_t)cfg(MPC_PARAM_COMP_THRESHOLD, 2400);
    gm_count_set_threshold(s_comp_thr_mv, s_vdda_mv);
    HAL_GPIO_WritePin(CAN_R_CTRL_GPIO_Port, CAN_R_CTRL_Pin,
                      cfg(MPC_PARAM_CAN_TERMINATION, 1) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void node_app_request_reset(bool to_bootloader)
{
    if (to_bootloader) {
        *(volatile uint32_t *)BL_BOOT_REQ_ADDR = BL_BOOT_REQ_MAGIC;   /* czytany przez BL po resecie */
    }
    s_reset_pending = true;
    s_reset_at = HAL_GetTick();
    s_reset_delay = to_bootloader ? BL_DELAY_MS : RESET_DELAY_MS;
}

void node_app_clear_counters(void)
{
    wsc_can_clear_counters();
    wsc_i2c_clear_counters();
}

/* --------------------------------------------------------------------------- */
static uint8_t read_reset_cause(void)
{
    const uint32_t csr = RCC->CSR;
    uint8_t c = 0u;
    if (csr & RCC_CSR_LPWRRSTF) { c |= MPC_EVT_BOOT_RESET_CAUSE_LPWR; }
    if (csr & RCC_CSR_WWDGRSTF) { c |= MPC_EVT_BOOT_RESET_CAUSE_WWDG; }
    if (csr & RCC_CSR_IWDGRSTF) { c |= MPC_EVT_BOOT_RESET_CAUSE_IWDG; }
    if (csr & RCC_CSR_SFTRSTF)  { c |= MPC_EVT_BOOT_RESET_CAUSE_SOFT; }
    if (csr & RCC_CSR_BORRSTF)  { c |= MPC_EVT_BOOT_RESET_CAUSE_BOR_POR; }
    if (csr & RCC_CSR_PINRSTF)  { c |= MPC_EVT_BOOT_RESET_CAUSE_PIN; }
    if (csr & RCC_CSR_OBLRSTF)  { c |= MPC_EVT_BOOT_RESET_CAUSE_OBL; }
    RCC->CSR |= RCC_CSR_RMVF;   /* bootloader flag nie kasuje — robi to aplikacja */
    return c;
}

/* CRC32 (zlib) obrazu wzgledem metadanych bootloadera, sprzetowa jednostka CRC.
 * Brak metadanych (obraz wgrany z pominieciem bootloadera) -> test pominiety.
 * Uzupelnia wsc_selftest: ten ustala wzorzec CRC przy starcie i wykrywa
 * pozniejsza zmiane, a tu obraz sprawdzany jest wzgledem wartosci z wgrania. */
static bool post_flash(void)
{
    const uint32_t *meta = (const uint32_t *)BL_META_ADDR;
    const uint32_t len = meta[1];
    if (meta[0] != BL_META_MAGIC || len == 0u || len > APP_MAX) {
        return true;
    }
    __HAL_RCC_CRC_CLK_ENABLE();
    CRC->POL  = 0x04C11DB7u;
    CRC->INIT = 0xFFFFFFFFu;
    CRC->CR   = CRC_CR_REV_OUT | CRC_CR_REV_IN_0 | CRC_CR_RESET;   /* odwrocenie bajtow i wyniku */
    const uint8_t *p = (const uint8_t *)APP_BASE;
    for (uint32_t i = 0; i < len; ++i) {
        *(volatile uint8_t *)&CRC->DR = p[i];
    }
    const uint32_t crc = CRC->DR ^ 0xFFFFFFFFu;
    /* Przywrocenie konfiguracji domyslnej CRC (wsc_selftest uzywa jej bez zmian). */
    CRC->POL  = 0x04C11DB7u;
    CRC->INIT = 0xFFFFFFFFu;
    CRC->CR   = CRC_CR_RESET;
    return crc == meta[2];
}

/* Autotest: wsc_selftest (RAM SRAM2+SRAM1, wzorzec CRC flash, CPU, zegar)
 * i CRC obrazu wzgledem metadanych bootloadera. Przy starcie i na SELF_TEST. */
uint8_t node_app_post(void)
{
    const bool meta_ok = post_flash();
    s_meta_fail = meta_ok ? 0u : MPC_EVT_BOOT_POST_MASK_FLASH;
    return (uint8_t)(wsc_selftest_post() | s_meta_fail);
}

static uint8_t post_mask(void)
{
    return (uint8_t)(wsc_selftest_fail() | s_meta_fail);
}

void node_app_note_time_set(void)
{
    s_time_synced = true;
}

bool node_app_time_synced(void)
{
    return s_time_synced;
}

uint8_t node_app_sensor_status(uint8_t idx)
{
    if (idx >= MPC_SENSOR_COUNT) { return MPC_SSTAT_ABSENT; }
    switch (s_sensor[idx]) {
        case SS_PRESENT: return MPC_SSTAT_PRESENT;
        case SS_FAULT:   return MPC_SSTAT_FAULT;
        default:         return MPC_SSTAT_ABSENT;
    }
}

/* GET_STATUS_EXT, 13 B (rewizja 2.1). SYS2 = 0: warstwa wspolna nie definiuje
 * flag w tym bajcie. Os czasu (TIME_SOURCE/TIME_AGE_S) od E2 krok 2.6. */
void node_app_status_ext(uint8_t d[MPC_STATUS_EXT_LEN])
{
    memset(d, 0, MPC_STATUS_EXT_LEN);
    uint8_t err2 = 0u;
    if (cfg(MPC_PARAM_CAL_LOCK, 1) != 0)                 { err2 |= MPC_STATUS_ERR2_CAL_LOCKED; }
    if (!s_time_synced)                                  { err2 |= MPC_STATUS_ERR2_TIME_UNSYNCED; }
    if (wsc_safety_fault_count() >= RESET_LOOP_FAULTS)   { err2 |= MPC_STATUS_ERR2_RESET_LOOP; }
    d[MPC_STATUS_EXT_OFF_ERR2] = err2;
    put_u32(&d[MPC_STATUS_EXT_OFF_UPTIME_S], HAL_GetTick() / 1000u);
    put_u16(&d[MPC_STATUS_EXT_OFF_BOOT_COUNT], wsc_safety_boot_count());
    d[MPC_STATUS_EXT_OFF_LAST_FAULT]  = wsc_safety_last_fault();
    d[MPC_STATUS_EXT_OFF_POST_MASK]   = post_mask();
    d[MPC_STATUS_EXT_OFF_TIME_SOURCE] = MPC_TIME_SOURCE_NONE;
    put_u16(&d[MPC_STATUS_EXT_OFF_TIME_AGE_S], 0xFFFFu);
}

/* --------------------------------------------------------------------------- */
static void set_sensor(uint8_t idx, sensor_state_t st)
{
    const sensor_state_t old = s_sensor[idx];
    if (old == st) { return; }
    s_sensor[idx] = st;
    if (st == SS_FAULT) {
        node_tx_event(mpc_sensor_ids[idx], MPC_EVT_SENSOR_FAULT, NULL, 0u);
    } else if (st == SS_PRESENT && old == SS_FAULT) {
        node_tx_event(mpc_sensor_ids[idx], MPC_EVT_SENSOR_BACK, NULL, 0u);
    }
}

static uint8_t sensors_delivering(void)
{
    uint8_t n = 0u;
    for (uint32_t i = 0; i < MPC_SENSOR_COUNT; ++i) {
        if (s_sensor[i] == SS_PRESENT) { n++; }
    }
    return n;
}

/* --------------------------------------------------------------------------- */
/* Kanaly radiometryczne i TUBE_HV: VALID = 0 do E3/E4 (device.yaml). */
bool node_app_channel_value(uint8_t qty, int32_t *value, uint8_t *flags)
{
    const node_adc_t *a = node_adc_get();
    bool valid;

    *flags = 0u;
    switch (qty) {
        case MPC_QTY_SUPPLY_VOLTAGE: *value = a->vin_mv;    valid = a->valid; break;
        case MPC_QTY_SUPPLY_CURRENT: *value = a->iin_ua;    valid = a->valid;
            if (a->iin_saturated) { *flags |= MPC_TLM_FLAG_RANGE_WARN; }
            break;
        case MPC_QTY_MCU_TEMP:       *value = a->temp_cdeg; valid = a->valid; break;
        case MPC_QTY_VDDA:           *value = (int32_t)a->vdda_mv; valid = a->valid; break;

        case MPC_QTY_CPM:
        case MPC_QTY_DOSE_RATE:
        case MPC_QTY_DOSE_ACC:
        case MPC_QTY_TUBE_HV:        valid = false; break;

        default: return false;
    }
    if (valid) {
        *flags |= (uint8_t)(MPC_TLM_FLAG_VALID | (1u << MPC_TLM_SRC_SHIFT));
    } else {
        *value = 0;
    }
    return true;
}

static void task_telemetry(void *ctx)
{
    (void)ctx;
    for (uint32_t i = 0; i < MPC_CHANNEL_COUNT; ++i) {
        const uint8_t qty = mpc_channel_ids[i];
        int32_t v;
        uint8_t fl;
        if (!node_app_channel_value(qty, &v, &fl)) { continue; }
        uint8_t d[8];
        d[MPC_TLM_OFF_SEQ]   = s_seq[i]++;          /* licznik wg pozycji kanalu */
        d[MPC_TLM_OFF_FLAGS] = fl;
        put_u32(&d[MPC_TLM_OFF_VALUE], (uint32_t)v);
        put_u16(&d[MPC_TLM_OFF_QUAL], 0u);
        node_tx_telemetry(qty, d);
    }
}

static void task_heartbeat(void *ctx)
{
    (void)ctx;
    /* LSE z MFP MCP79410 nieaktywny (np. RTC startowal pozniej) -> ponowna proba. */
    if (!wsc_clock_lse_active()) { (void)wsc_clock_lse_trim(100u); }

    const uint32_t up = HAL_GetTick() / 1000u;
    uint8_t fl = wsc_clock_lse_active() ? MPC_EVT_HEARTBEAT_FLAGS_LSE : 0u;
    if (wsc_safety_vdd_low())                          { fl |= MPC_EVT_HEARTBEAT_FLAGS_VDD_LOW; }
    if (wsc_safety_stack_free() < STACK_LOW_B)         { fl |= MPC_EVT_HEARTBEAT_FLAGS_STACK_LOW; }
    if (wsc_safety_fault_count() >= RESET_LOOP_FAULTS) { fl |= MPC_EVT_HEARTBEAT_FLAGS_RESET_LOOP; }
    if (post_mask() != 0u)                             { fl |= MPC_EVT_HEARTBEAT_FLAGS_SELFTEST; }

    uint8_t d[MPC_EVT_HEARTBEAT_LEN];
    memset(d, 0, sizeof(d));
    put_u16(&d[MPC_EVT_HEARTBEAT_OFF_UPTIME_S], (uint16_t)up);
    d[MPC_EVT_HEARTBEAT_OFF_BUSOFF]   = sat8(wsc_can_busoff_count());
    d[MPC_EVT_HEARTBEAT_OFF_I2C_ERR]  = sat8(wsc_i2c_errors());
    d[MPC_EVT_HEARTBEAT_OFF_CAN_DROP] = sat8(wsc_can_dropped());
    d[MPC_EVT_HEARTBEAT_OFF_SENSORS]  = sensors_delivering();
    d[MPC_EVT_HEARTBEAT_OFF_FLAGS]    = fl;
    node_tx_event(MPC_EVTSRC_SYSTEM, MPC_EVT_HEARTBEAT, d, sizeof(d));

    wsc_safety_boot_ok(up);   /* po stabilnym czasie kasuje licznik petli resetow */
}

/* Okresowy autotest w tle (CRC flash przyrostowo, March bufora SRAM1, ECC). */
static void task_selftest(void *ctx)
{
    (void)ctx;
    wsc_selftest_periodic();
}

static void task_adc(void *ctx)
{
    (void)ctx;
    node_adc_start();
}

/* Obraz statusu z biezacego stanu podsystemow; zbocze krytyczne -> alarm. */
static void status_update(void)
{
    uint16_t present = 0u, fault = 0u;
    for (uint32_t i = 0; i < MPC_SENSOR_COUNT && i < 16u; ++i) {
        if (s_sensor[i] == SS_PRESENT) { present |= (uint16_t)(1u << i); }
        if (s_sensor[i] == SS_FAULT)   { fault   |= (uint16_t)(1u << i); }
    }
    wsc_status_set_sensors(present, fault, sensors_delivering(), present != 0u);
    wsc_status_set_adc_ok(node_adc_get()->valid);
    wsc_status_refresh();
}

static void task_status(void *ctx)
{
    (void)ctx;
    status_update();
    uint8_t alarm[MPC_EVT_CRITICAL_ALARM_LEN];
    if (wsc_status_take_alarm(alarm)) {
        node_tx_event(MPC_EVTSRC_SYSTEM, MPC_EVT_CRITICAL_ALARM, alarm, sizeof(alarm));
    }
}

void node_app_status(uint8_t st[MPC_STATUS_LEN])
{
    status_update();
    wsc_status_snapshot(st);
}

static void send_boot(void)
{
    uint8_t d[MPC_EVT_BOOT_LEN];
    memset(d, 0, sizeof(d));
    d[MPC_EVT_BOOT_OFF_RESET_CAUSE]   = s_reset_cause;
    d[MPC_EVT_BOOT_OFF_PROTO_VERSION] = MPC_PROTO_VERSION;
    d[MPC_EVT_BOOT_OFF_LAST_FAULT]    = wsc_safety_last_fault();
    d[MPC_EVT_BOOT_OFF_FAULT_COUNT]   = wsc_safety_fault_count();
    d[MPC_EVT_BOOT_OFF_BOOT_COUNT]    = (uint8_t)wsc_safety_boot_count();
    d[MPC_EVT_BOOT_OFF_POST_MASK]     = post_mask();
    node_tx_event(MPC_EVTSRC_SYSTEM, MPC_EVT_BOOT, d, sizeof(d));
}

/* --------------------------------------------------------------------------- */
void node_app_init(void)
{
    /* Pulapki bledow, PVD, malowanie stosu, rekord diagnostyczny .noinit. */
    wsc_safety_early_init();
    s_reset_cause = read_reset_cause();

    /* Konfiguracja z NVM (strona 0x0803F800); brak/uszkodzona -> domyslne. */
    wsc_config_init();
    const uint8_t node = (uint8_t)cfg(MPC_PARAM_NODE_ID, MPC_NODE_DEFAULT);
    node_tx_set_node(node);

    uint32_t grace = 2u * (uint32_t)cfg(MPC_PARAM_MEASURE_PERIOD, 1000);
    if (grace < STATUS_GRACE_MIN_MS) { grace = STATUS_GRACE_MIN_MS; }
    wsc_status_init(grace);
    wsc_status_set_reset_cause(s_reset_cause);
    wsc_status_set_config_ok(true);

    /* Magistrala: transceiver w trybie normalnym. */
    HAL_GPIO_WritePin(CAN_STBY_GPIO_Port, CAN_STBY_Pin, GPIO_PIN_RESET);

    /* POST: maska usterek, zero = komplet zaliczony. SRAM2 nie przechowuje
     * danych aplikacji; magic bootloadera zostal juz skonsumowany przez BL. */
    (void)node_app_post();

    /* I2C1: PB6 SCL, PB7 SDA. RTC z wyjsciem 32,768 kHz na MFP (blokujaco —
     * kolejka pusta na starcie), potem LSE (bypass) i autotrim MSI. */
    const wsc_i2c_pins_t pins = { GPIOB, GPIO_PIN_6, GPIOB, GPIO_PIN_7 };
    wsc_i2c_init(&hi2c1, &pins);
    const bool rtc_ok = wsc_mcp79410_init(&hi2c1);
    wsc_i2c_report(rtc_ok);
    wsc_status_set_rtc_ok(rtc_ok);
    wsc_status_set_i2c_ok(rtc_ok);
    (void)wsc_clock_lse_trim(1000u);

    memset(s_sensor, 0, sizeof(s_sensor));   /* GM_TUBE: SS_NONE do E5 (brak HV i tuby) */

    node_adc_init(&hadc1);
    /* Prog wzgledem VDDA nominalnego; korekta po pierwszym pomiarze VDDA. */
    gm_count_init(&hdac1, &hcomp1, &hlptim1,
                  (uint16_t)cfg(MPC_PARAM_COMP_THRESHOLD, 2400), VDDA_NOMINAL_MV);
    wsc_can_init(&hcan1, node);

    wsc_sched_init();
    s_task_tlm = wsc_sched_add(task_telemetry, NULL, 2000u);
    s_task_hb  = wsc_sched_add(task_heartbeat, NULL, 10000u);
    s_task_adc = wsc_sched_add(task_adc, NULL, 1000u);
    (void)wsc_sched_add(task_status, NULL, STATUS_PERIOD_MS);
    (void)wsc_sched_add(task_selftest, NULL, SELFTEST_PERIOD_MS);
    node_app_apply_params();

    send_boot();
    s_adc_last = HAL_GetTick();
    node_adc_start();

    /* IWDG ok. 2 s; odswiezany w petli glownej i w wsc_can_send_wait. */
    wsc_watchdog_init(WATCHDOG_MS);
}

void node_app_poll(void)
{
    const uint32_t now = HAL_GetTick();

    wsc_watchdog_refresh();

    wsc_frame_t f;
    while (wsc_can_recv(&f)) {
        if (MPC_ID_FUNC(f.id) == MPC_FUNC_REQUEST) { node_cmd_handle(&f); }
    }

    (void)gm_count_total();   /* dolicza przyrost CNT; odczyt co <= 1 ms */

    if (node_adc_poll()) {
        const node_adc_t *a = node_adc_get();
        s_adc_last = now;
        s_vdda_mv = a->vdda_mv;
        gm_count_set_threshold(s_comp_thr_mv, s_vdda_mv);
        set_sensor(SI_HV_MON, SS_PRESENT);
        set_sensor(SI_SUPPLY, SS_PRESENT);
        set_sensor(SI_MCU, SS_PRESENT);
    } else if (node_adc_get()->valid &&
               (uint32_t)(now - s_adc_last) > ADC_FAULT_PERIODS * s_measure_ms + ADC_FAULT_MARGIN_MS) {
        /* ADC przestal dostarczac komplety: czujniki na nim oparte w awarii. */
        set_sensor(SI_HV_MON, SS_FAULT);
        set_sensor(SI_SUPPLY, SS_FAULT);
        set_sensor(SI_MCU, SS_FAULT);
    }

    wsc_can_health();
    wsc_i2c_health(now);
    bool recovered = wsc_can_take_recovered();
    if (wsc_i2c_take_recovered()) {
        recovered = true;
        wsc_status_note_i2c_recovered();
    }
    if (recovered) {
        node_tx_event(MPC_EVTSRC_SYSTEM, MPC_EVT_BUS_RECOVERED, NULL, 0u);
    }

    wsc_sched_run(now);
    wsc_can_poll();

    if (s_reset_pending && (uint32_t)(now - s_reset_at) >= s_reset_delay) {
        wsc_can_poll();
        NVIC_SystemReset();
    }

    /* LOW_POWER: Sleep do nastepnego przerwania (SysTick 1 ms, CAN, DMA ADC).
     * Run/Sleep bez Stop 2 — ADR 0002. */
    if (s_low_power) {
        __WFI();
    }
}
