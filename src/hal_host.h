/*
 * Simulated hardware for the PC tests, driven by test/sim.c.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef HAL_HOST_H
#define HAL_HOST_H

#define PROGMEM
#define pgm_read_byte(p) (*(const uint8_t *)(p))
#define HAL_ATOMIC
#define hal_barrier() ((void)0)

bool     sim_capture_due(void);
uint16_t sim_capture(void);
uint16_t sim_now(void);
void     sim_timer_at(uint16_t when);
void     sim_timer_stop(void);
bool     sim_timer_due(void);
void     sim_uart_put(uint8_t b);
bool     sim_uart_ready(void);
void     sim_pin(dcc_pin_t pin, bool on);
void     sim_input(bool on);

static inline dcc_result_t hal_init(dcc_t *d) { (void)d; return DCC_OK; }
static inline void hal_stop(dcc_t *d) { (void)d; sim_timer_stop(); }
static inline bool hal_capture_due(const dcc_t *d) { (void)d; return sim_capture_due(); }
static inline bool hal_capture(dcc_t *d, uint16_t *now) { (void)d; *now = sim_capture(); return true; }
static inline void hal_capture_irq_off(dcc_t *d) { (void)d; }
static inline void hal_input_enable(bool on) { sim_input(on); }
static inline uint16_t hal_now(const dcc_t *d) { (void)d; return sim_now(); }
static inline void hal_timer_at(dcc_t *d, uint16_t when) { (void)d; sim_timer_at(when); }
static inline void hal_timer_stop(dcc_t *d) { (void)d; sim_timer_stop(); }
static inline bool hal_timer_due(const dcc_t *d) { (void)d; return sim_timer_due(); }
static inline void hal_timer_irq_off(dcc_t *d) { (void)d; }
static inline bool hal_uart_ready(const dcc_t *d) { (void)d; return sim_uart_ready(); }
static inline void hal_uart_put(dcc_t *d, uint8_t b) { (void)d; sim_uart_put(b); }
static inline void hal_pin_write(dcc_pin_t pin, bool on) { sim_pin(pin, on); }

#endif
