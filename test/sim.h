/* Simulated track signal and hardware for the PC tests. */
#ifndef SIM_H
#define SIM_H

#include "dcc.h"

typedef struct { uint8_t byte; double us; } sim_tx_t;   /* us after packet end */

extern dcc_t    sim_dcc;
extern bool     sim_cutout;         /* station makes a RailCom cutout       */
extern bool     sim_poll;           /* use dcc_poll() instead of interrupts */
extern bool     sim_auto_process;   /* dcc_process() after each packet      */
extern double   sim_one, sim_zero;  /* half-bit times in us                 */
extern int      sim_preamble;
extern sim_tx_t sim_tx[64];         /* UART bytes since the last packet     */
extern int      sim_tx_count;
extern bool     sim_input_is_on;
extern double   sim_input_on_us;    /* when the input was switched on again */
extern int      sim_pulses[256];    /* finished pulses per pin              */
extern double   sim_pulse_ms;       /* length of the last one               */

void sim_reset(const dcc_config_t *config);
void sim_half(double us);
void sim_bit(int one);
void sim_ones(int n);
void sim_raw(const uint8_t *data, int n);           /* without checksum     */
void sim_packet(int n, ...);                        /* checksum is added    */
void sim_idle(void);
void sim_reset_packet(void);
void sim_wait_ms(double ms);

/* tests */
extern int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; \
    printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long a_ = (long)(a), b_ = (long)(b); checks++; if (a_ != b_) { failures++; \
    printf("%s:%d: %s is %ld, expected %ld\n", __FILE__, __LINE__, #a, a_, b_); } } while (0)

#endif
