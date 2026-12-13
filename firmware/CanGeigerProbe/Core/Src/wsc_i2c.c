/**
 * @file    wsc_i2c.c
 * @brief   Nieblokujacy menedzer I2C — patrz wsc_i2c.h.
 *
 * Kolejka transakcji oprozniana automatycznie z callbackow HAL (I2C/DMA).
 * Producent (petla glowna) -> wsc_i2c_submit(); konsument (ISR) -> start next.
 *
 * Zrodlo: MPCC 351806e; zmiany bazy wspolnej — patrz wsc_i2c.h.
 */
#include "wsc_i2c.h"
#include <string.h>

#define WSC_I2C_QDEPTH 12u          /* potega dwojki niewymagana */

static I2C_HandleTypeDef *s_hi2c;
static wsc_i2c_pins_t     s_pins;
static uint8_t            s_blk_fails;    /* kolejne bledy transakcji blokujacych */

static wsc_i2c_xfer_t s_q[WSC_I2C_QDEPTH];
static volatile uint16_t s_head;     /* zapis: submit (main)    */
static volatile uint16_t s_tail;     /* zapis: start_next (ISR/main) */
static volatile bool     s_busy;
static volatile uint32_t s_errors;
static uint32_t          s_xfer_start;     /* tik startu biezacego transferu */
static uint32_t          s_recover_cnt;
static bool              s_recovered;

#define WSC_I2C_TIMEOUT_MS 50u
#define WSC_I2C_BLOCKING_FAILS 2u

static void start_next(void);

void wsc_i2c_init(I2C_HandleTypeDef *hi2c, const wsc_i2c_pins_t *pins)
{
    s_hi2c = hi2c;
    s_pins = *pins;
    s_blk_fails = 0u;
    s_head = s_tail = 0;
    s_busy = false;
    s_errors = 0;
    s_recover_cnt = 0;
    s_recovered = false;
    s_xfer_start = 0;
}

static uint16_t q_count(void)
{
    return (uint16_t)((s_head - s_tail + WSC_I2C_QDEPTH) % WSC_I2C_QDEPTH);
}

bool wsc_i2c_submit(const wsc_i2c_xfer_t *xfer)
{
    uint16_t next = (uint16_t)((s_head + 1u) % WSC_I2C_QDEPTH);
    if (next == s_tail) {
        return false;                /* kolejka pelna */
    }
    s_q[s_head] = *xfer;
    s_head = next;

    /* jesli magistrala bezczynna — wystartuj (chronimy przed wyscigiem z ISR) */
    __disable_irq();
    bool kick = !s_busy;
    if (kick) {
        s_busy = true;
    }
    __enable_irq();
    if (kick) {
        start_next();
    }
    return true;
}

bool wsc_i2c_idle(void)
{
    return (!s_busy) && (q_count() == 0u);
}

uint32_t wsc_i2c_errors(void)
{
    return s_errors;
}

/* Wystartowanie kolejnej transakcji z czola kolejki. s_busy juz ustawione. */
static void start_next(void)
{
    if (q_count() == 0u) {
        s_busy = false;
        return;
    }
    s_xfer_start = HAL_GetTick();
    wsc_i2c_xfer_t *x = &s_q[s_tail];
    uint16_t dev = (uint16_t)(x->addr7 << 1);
    HAL_StatusTypeDef st = HAL_ERROR;

    switch (x->op) {
        case WSC_I2C_WRITE:
            st = HAL_I2C_Master_Transmit_DMA(s_hi2c, dev, (uint8_t *)x->wbuf, x->wlen);
            break;
        case WSC_I2C_READ:
            st = HAL_I2C_Master_Receive_DMA(s_hi2c, dev, x->rbuf, x->rlen);
            break;
        case WSC_I2C_WRITEREAD: {
            uint16_t mem = x->wbuf[0];
            uint16_t memsize = (x->wlen >= 2u) ? I2C_MEMADD_SIZE_16BIT : I2C_MEMADD_SIZE_8BIT;
            if (x->wlen >= 2u) {
                mem = (uint16_t)((x->wbuf[0] << 8) | x->wbuf[1]);
            }
            st = HAL_I2C_Mem_Read_DMA(s_hi2c, dev, mem, memsize, x->rbuf, x->rlen);
            break;
        }
    }

    if (st != HAL_OK) {
        /* nie udalo sie wystartowac — zglos blad i przejdz dalej */
        s_errors++;
        wsc_i2c_cb_t cb = x->cb;
        void *ctx = x->ctx;
        s_tail = (uint16_t)((s_tail + 1u) % WSC_I2C_QDEPTH);
        if (cb) {
            cb(ctx, false);
        }
        start_next();
    }
}

/* Wspolne zakonczenie biezacej transakcji (ok/blad) -> callback + nastepna. */
static void finish_current(bool ok)
{
    if (q_count() == 0u) {
        s_busy = false;
        return;
    }
    wsc_i2c_xfer_t *x = &s_q[s_tail];
    wsc_i2c_cb_t cb = x->cb;
    void *ctx = x->ctx;
    s_tail = (uint16_t)((s_tail + 1u) % WSC_I2C_QDEPTH);
    if (!ok) {
        s_errors++;
    }
    if (cb) {
        cb(ctx, ok);
    }
    start_next();
}

/* --------------------------------------------------------------------------- */
/* Callbacki HAL (kontekst przerwania). Wywolywane gdy hi2c == nasza magistrala.*/
void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef *hi2c)
{
    if (hi2c == s_hi2c) { finish_current(true); }
}

void HAL_I2C_MasterRxCpltCallback(I2C_HandleTypeDef *hi2c)
{
    if (hi2c == s_hi2c) { finish_current(true); }
}

void HAL_I2C_MemRxCpltCallback(I2C_HandleTypeDef *hi2c)
{
    if (hi2c == s_hi2c) { finish_current(true); }
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c)
{
    if (hi2c == s_hi2c) { finish_current(false); }
}

/* --------------------------------------------------------------------------- */
/* Odzysk magistrali: 9 impulsow SCL + STOP, reinit. Piny z wsc_i2c_init.       */
static void i2c_delay(void)
{
    for (volatile int d = 0; d < 200; ++d) { __NOP(); }
}

static void i2c_bus_clear(void)
{
    GPIO_InitTypeDef g = {0};
    g.Mode  = GPIO_MODE_OUTPUT_OD;
    g.Pull  = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    g.Pin   = s_pins.scl_pin;
    HAL_GPIO_Init(s_pins.scl_port, &g);
    g.Pin   = s_pins.sda_pin;
    HAL_GPIO_Init(s_pins.sda_port, &g);

    HAL_GPIO_WritePin(s_pins.sda_port, s_pins.sda_pin, GPIO_PIN_SET);   /* zwolnij SDA */
    for (int i = 0; i < 9; ++i) {
        HAL_GPIO_WritePin(s_pins.scl_port, s_pins.scl_pin, GPIO_PIN_RESET);
        i2c_delay();
        HAL_GPIO_WritePin(s_pins.scl_port, s_pins.scl_pin, GPIO_PIN_SET);
        i2c_delay();
    }
    /* warunek STOP: SDA 0->1 przy SCL=1 */
    HAL_GPIO_WritePin(s_pins.sda_port, s_pins.sda_pin, GPIO_PIN_RESET);
    i2c_delay();
    HAL_GPIO_WritePin(s_pins.scl_port, s_pins.scl_pin, GPIO_PIN_SET);
    i2c_delay();
    HAL_GPIO_WritePin(s_pins.sda_port, s_pins.sda_pin, GPIO_PIN_SET);
    i2c_delay();
}

static void i2c_recover(void)
{
    (void)HAL_I2C_DeInit(s_hi2c);
    i2c_bus_clear();
    (void)HAL_I2C_Init(s_hi2c);
    (void)HAL_I2CEx_ConfigAnalogFilter(s_hi2c, I2C_ANALOGFILTER_ENABLE);
    (void)HAL_I2CEx_ConfigDigitalFilter(s_hi2c, 0);
    s_recover_cnt++;
    s_recovered = true;
}

void wsc_i2c_health(uint32_t now_ms)
{
    if (!s_busy) {
        return;
    }
    if ((uint32_t)(now_ms - s_xfer_start) < WSC_I2C_TIMEOUT_MS) {
        return;
    }
    /* transfer zawieszony — przerwij biezacy, odzyskaj magistrale */
    s_errors++;
    wsc_i2c_cb_t cb = NULL;
    void *ctx = NULL;
    if (q_count() > 0u) {
        wsc_i2c_xfer_t *x = &s_q[s_tail];
        cb = x->cb;
        ctx = x->ctx;
        s_tail = (uint16_t)((s_tail + 1u) % WSC_I2C_QDEPTH);
    }
    i2c_recover();
    s_busy = false;
    if (cb) {
        cb(ctx, false);
    }
    /* sprobuj kolejnej transakcji */
    __disable_irq();
    bool kick = (q_count() > 0u) && !s_busy;
    if (kick) { s_busy = true; }
    __enable_irq();
    if (kick) { start_next(); }
}

uint32_t wsc_i2c_recover_count(void)
{
    return s_recover_cnt;
}

bool wsc_i2c_take_recovered(void)
{
    if (!s_recovered) {
        return false;
    }
    s_recovered = false;
    return true;
}

void wsc_i2c_report(bool ok)
{
    if (ok) {
        s_blk_fails = 0u;
        return;
    }
    s_errors++;
    if (++s_blk_fails >= WSC_I2C_BLOCKING_FAILS && !s_busy) {
        s_blk_fails = 0u;
        i2c_recover();
    }
}

void wsc_i2c_clear_counters(void)
{
    s_errors = 0u;
    s_recover_cnt = 0u;
}
