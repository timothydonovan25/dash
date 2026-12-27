// PCA9955B lamp driver on I2C0 at 1 MHz, driven by registers from the interrupt: one start, one
// interrupt at the end. While the bus is busy only the newest values wait. Nothing here blocks: a dead chip or
// a stuck wire is found by the tick, counted, and retried.
#include <cstring>
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_clk_tree.h"
#include "esp_intr_alloc.h"
#include "esp_private/gpio.h"
#include "esp_private/periph_ctrl.h"
#include "esp_rom_gpio.h"
#include "hal/i2c_hal.h"
#include "hal/i2c_ll.h"
#include "hal/i2c_periph.h"
#include "soc/io_mux_reg.h"
#include "dash/health.h"
#include "dash/latency.h"
#include "dash/pins.h"
#include "dash/time.h"
#include "dash/topics.h"
#include "rt_hw.h"

namespace dash {
std::atomic<uint32_t> g_lamp_errors;

static i2c_dev_t* const HW = &I2C0;
static constexpr uint32_t ERROR_INTR =
    I2C_LL_INTR_NACK | I2C_LL_INTR_TIMEOUT | I2C_LL_INTR_ARBITRATION | I2C_LL_INTR_ST_TO;
static constexpr uint8_t AUTO = 0x80;
enum Reg : uint8_t { MODE1 = 0x00, MODE2 = 0x01, PWM0 = 0x08, IREF0 = 0x18, RAMP0 = 0x28, EFLAG0 = 0x46 };

// Chip start. MODE1 goes alone, because it decides how the register address counts in the others.
enum class Op : uint8_t { InitMode, InitOutputs, InitGradation, InitCurrent, Pwm, Read, ClearFaults };
static Op s_op;
static bool s_down = true;                  // chip needs its start sequence, not before s_retry_at
static bool s_busy;
static int64_t s_retry_at, s_started;
static uint32_t s_fails;                    // in a row
static uint8_t s_want[LAMP_OUTPUTS], s_chip[LAMP_OUTPUTS];
static uint8_t s_lo, s_hi;                  // range now being sent
static bool s_refresh;                      // send all lamps even if nothing changed
static int64_t s_ready_at;                  // when the oldest unsent change arrived, 0 = nothing waits
static int64_t s_edge, s_edge_sent;         // spark behind the waiting and the travelling values
static bool s_read_due, s_clear_due;
static uint8_t s_read_step;
static constexpr uint8_t READ_REG[] = {MODE2, EFLAG0, EFLAG0 + 1, EFLAG0 + 2, IREF0 + 7};
static uint8_t s_read[sizeof READ_REG];
static LampFaults s_faults;

static IRAM_ATTR void command(int i, uint8_t op, uint8_t bytes, bool check_ack, bool nack) {
    i2c_ll_hw_cmd_t c{};
    c.op_code = op;
    c.byte_num = bytes;
    c.ack_en = check_ack;
    c.ack_val = nack;
    i2c_ll_master_write_cmd_reg(HW, c, i);
}
static IRAM_ATTR void go(Op op) {
    s_op = op;
    s_busy = true;
    s_started = now_us();
    i2c_ll_clear_intr_mask(HW, I2C_LL_INTR_MASK);
    i2c_ll_update(HW);
    i2c_ll_start_trans(HW);
}
static IRAM_ATTR void write(Op op, uint8_t reg, const uint8_t* data, uint8_t n) {
    uint8_t head[2] = {uint8_t(i2c_addr::LAMPS << 1), reg};
    i2c_ll_txfifo_rst(HW);
    i2c_ll_write_txfifo(HW, head, 2);
    i2c_ll_write_txfifo(HW, data, n);
    command(0, I2C_LL_CMD_RESTART, 0, false, false);
    command(1, I2C_LL_CMD_WRITE, uint8_t(n + 2), true, false);
    command(2, I2C_LL_CMD_STOP, 0, false, false);
    go(op);
}
static IRAM_ATTR void read_one(uint8_t reg) {
    uint8_t b[3] = {uint8_t(i2c_addr::LAMPS << 1), reg, uint8_t(i2c_addr::LAMPS << 1 | 1)};
    i2c_ll_txfifo_rst(HW);
    i2c_ll_rxfifo_rst(HW);
    i2c_ll_write_txfifo(HW, b, 3);
    command(0, I2C_LL_CMD_RESTART, 0, false, false);
    command(1, I2C_LL_CMD_WRITE, 2, true, false);
    command(2, I2C_LL_CMD_RESTART, 0, false, false);
    command(3, I2C_LL_CMD_WRITE, 1, true, false);
    command(4, I2C_LL_CMD_READ, 1, false, true);
    command(5, I2C_LL_CMD_STOP, 0, false, false);
    go(Op::Read);
}
static IRAM_ATTR void init_step(Op op) {
    uint8_t b[24]{};
    switch (op) {
    case Op::InitMode:                              // awake, no group addresses, count 00h-43h
        write(op, MODE1, b, 1);
        break;
    case Op::InitOutputs:                           // from MODE2: change on STOP, clear old faults
        b[0] = 0x10;
        b[1] = b[2] = 0xaa;                         // OUT0-7: own PWM
        b[3] = 0x2a;                                // OUT8-10 too, 11-15 off
        b[5] = 0xff;                                // group PWM (05h is LEDOUT3 = 0, 07h group period = 0)
        memcpy(b + PWM0 - MODE2, s_want, LAMP_OUTPUTS);
        write(op, AUTO | MODE2, b, IREF0 - MODE2);
        break;
    case Op::InitGradation:                         // all off; 3Fh = output delay, chip default 8
        b[23] = 8;
        write(op, AUTO | RAMP0, b, 24);
        break;
    default:
        memset(b, 0xff, LAMP_OUTPUTS);              // 30 mA with 1.91 kohm; unused outputs 0
        write(Op::InitCurrent, AUTO | IREF0, b, 16);
    }
}

// Starts the most urgent waiting transfer. Only with an idle bus and a running chip.
static IRAM_ATTR void pump() {
    int lo = 0, hi = LAMP_OUTPUTS - 1;
    while (lo < LAMP_OUTPUTS && s_want[lo] == s_chip[lo]) lo++;
    while (hi > lo && s_want[hi] == s_chip[hi]) hi--;
    if (s_refresh) {
        if (lo == LAMP_OUTPUTS) hi = 0;
        lo = 0;
        if (hi < 7) hi = 7;
    }
    if (lo < LAMP_OUTPUTS) {                        // only the changed range: 38 us for two lamps, 92 for eight
        if (s_ready_at) probe(Probe::LampBusWait, now_us() - s_ready_at);
        s_lo = uint8_t(lo);
        s_hi = uint8_t(hi);
        s_refresh = false;
        s_ready_at = 0;
        s_edge_sent = s_edge;
        s_edge = 0;
        memcpy(s_chip + lo, s_want + lo, size_t(hi - lo + 1));
        write(Op::Pwm, uint8_t(AUTO | (PWM0 + lo)), s_chip + lo, uint8_t(hi - lo + 1));
    } else if (s_clear_due) {
        s_clear_due = false;
        const uint8_t clear = 0x10;
        write(Op::ClearFaults, MODE2, &clear, 1);
    } else if (s_read_due) {
        s_read_due = false;
        read_one(READ_REG[s_read_step]);
    }
}
static IRAM_ATTR void fail(Reason why) {
    s_busy = false;
    s_down = true;
    s_edge = s_edge_sent = s_ready_at = 0;
    g_lamp_errors.fetch_add(1, std::memory_order_relaxed);
    if (++s_fails >= 3) health_set(Dev::Lamps, DevState::Fault, why);
    s_retry_at = now_us() + (s_fails < 3 ? 2000 : 100'000);
    i2c_ll_master_fsm_rst(HW);
    i2c_ll_master_clr_bus(HW, I2C_LL_RESET_SLV_SCL_PULSE_NUM_DEFAULT, true);  // runs by itself, ~10 us
}
static IRAM_ATTR void read_done() {
    i2c_ll_read_rxfifo(HW, &s_read[s_read_step], 1);
    if (++s_read_step < sizeof READ_REG) return;
    s_read_step = 0;
    if (s_read[4] != 0xff) return fail(Reason::Reset);  // the chip lost its registers: a dip on its supply
    // The chip tests an output only while it is lit at 8-254. Others keep their last verdict.
    const uint32_t e = s_read[1] | uint32_t(s_read[2]) << 8 | uint32_t(s_read[3]) << 16;
    for (int i = 0; i < LAMP_OUTPUTS; i++) {
        if (s_chip[i] < 8) continue;
        const uint16_t bit = uint16_t(1u << i);
        const uint32_t v = e >> (2 * i) & 3;
        s_faults.short_mask = uint16_t(v & 1 ? s_faults.short_mask | bit : s_faults.short_mask & ~bit);
        s_faults.open_mask = uint16_t(v & 2 ? s_faults.open_mask | bit : s_faults.open_mask & ~bit);
    }
    s_faults.overtemp = s_read[0] & 0x80;
    s_faults.t_us = now_us();
    g_lamp_faults.publish(s_faults);
    s_clear_due = e != 0;
}

static IRAM_ATTR void on_i2c(void*) {
    uint32_t why;
    i2c_ll_get_intr_mask(HW, &why);
    i2c_ll_clear_intr_mask(HW, why);
    if (!s_busy) return;
    if (why & ERROR_INTR)
        return fail(why & I2C_LL_INTR_NACK ? Reason::NoReply : why & I2C_LL_INTR_ARBITRATION ? Reason::BusError : Reason::Timeout);
    if (!(why & I2C_LL_INTR_MST_COMPLETE)) return;
    s_busy = false;
    switch (s_op) {
    case Op::InitMode: return init_step(Op::InitOutputs);
    case Op::InitOutputs: return init_step(Op::InitGradation);
    case Op::InitGradation: return init_step(Op::InitCurrent);
    case Op::InitCurrent:
        s_down = false;
        s_fails = 0;
        s_refresh = true;
        for (int i = 0; i < LAMP_OUTPUTS; i++) s_chip[i] = uint8_t(~s_want[i]);  // unknown: send all
        s_read_step = 0;
        health_set(Dev::Lamps, DevState::Ok);
        break;
    case Op::Pwm:                                   // STOP has just latched the outputs
        if (s_edge_sent) probe(Probe::TachLatch, now_us() - s_edge_sent);
        break;
    case Op::Read:
        read_done();
        if (s_down) return;
        break;
    case Op::ClearFaults: break;
    }
    pump();
}

IRAM_ATTR void lamp_bus_set(const uint8_t* pwm, int64_t edge_us) {
    const bool changed = memcmp(pwm, s_want, LAMP_OUTPUTS) != 0;
    if (!changed && !edge_us) return;
    memcpy(s_want, pwm, LAMP_OUTPUTS);
    // A spark that changes nothing still rewrites the lamps: it heals the chip and gives the probe its
    // longest case.
    if (!changed) s_refresh = true;
    if (s_down) return;
    if (!s_ready_at) s_ready_at = now_us();
    if (!s_edge) s_edge = edge_us;
    if (!s_busy) pump();
}
IRAM_ATTR void lamp_bus_tick(int64_t now, uint32_t tick) {
    if (tick % 200 == 0) s_read_due = true;         // five registers: every one once per second
    if (s_busy) {
        if (now - s_started > 2000) fail(Reason::Timeout);   // the longest transfer takes 0.25 ms
    } else if (!s_down) {
        pump();
    } else if (now >= s_retry_at) {
        i2c_ll_master_clr_bus(HW, 0, false);
        init_step(Op::InitMode);
    }
}

static void pin_setup(int gpio, int out_sig, int in_sig) {
    const gpio_num_t g = gpio_num_t(gpio);
    gpio_set_level(g, 1);
    gpio_input_enable(g);
    gpio_od_enable(g);
    gpio_pullup_en(g);
    gpio_pulldown_dis(g);
    gpio_func_sel(g, PIN_FUNC_GPIO);
    esp_rom_gpio_connect_out_signal(uint32_t(gpio), uint32_t(out_sig), false, false);
    esp_rom_gpio_connect_in_signal(uint32_t(gpio), uint32_t(in_sig), false);
}
void lamp_bus_init() {
    PERIPH_RCC_ATOMIC() {
        i2c_ll_enable_bus_clock(0, true);
        i2c_ll_reset_register(0);
    }
    i2c_ll_enable_controller_clock(HW, true);
    i2c_hal_context_t hal{};
    hal.dev = HW;
    i2c_hal_master_init(&hal);
    uint32_t src_hz = 0;
    esp_clk_tree_src_get_freq_hz(soc_module_clk_t(I2C_CLK_SRC_XTAL), ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &src_hz);
    PERIPH_RCC_ATOMIC() {
        i2c_ll_set_source_clk(HW, I2C_CLK_SRC_XTAL);
        i2c_hal_clk_config_t clk{};
        i2c_ll_master_cal_bus_clk(src_hz, 1'000'000, &clk);
        i2c_ll_master_set_bus_timing(HW, &clk);
    }
    i2c_ll_enable_fifo_mode(HW, true);
    i2c_ll_master_set_filter(HW, 2);                // 50 ns spikes, as Fast-mode Plus asks
    pin_setup(pin::LAMP_SDA, i2c_periph_signal[0].sda_out_sig, i2c_periph_signal[0].sda_in_sig);
    pin_setup(pin::LAMP_SCL, i2c_periph_signal[0].scl_out_sig, i2c_periph_signal[0].scl_in_sig);
    i2c_ll_disable_intr_mask(HW, I2C_LL_INTR_MASK);
    i2c_ll_clear_intr_mask(HW, I2C_LL_INTR_MASK);
    i2c_ll_update(HW);
    if (esp_intr_alloc(i2c_periph_signal[0].irq, ESP_INTR_FLAG_LEVEL3 | ESP_INTR_FLAG_IRAM, on_i2c, nullptr, nullptr) != ESP_OK) {
        health_set(Dev::Lamps, DevState::Fault, Reason::BusError);
        s_retry_at = INT64_MAX;
        return;
    }
    i2c_ll_enable_intr_mask(HW, ERROR_INTR | I2C_LL_INTR_MST_COMPLETE);
}
}  // namespace dash
