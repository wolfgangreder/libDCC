/* CV storage of the examples: a table of known CVs, values in EEPROM. */
#ifndef CV_STORE_H
#define CV_STORE_H

#include <stdbool.h>
#include <stdint.h>

/* A block of consecutive CVs. defaults may be NULL: all 0. */
typedef struct {
    uint16_t       first;
    uint8_t        count;
    const uint8_t *defaults;            /* PROGMEM */
} cv_block_t;

/* Provided by the example; PROGMEM. At most 254 CVs in total. */
extern const cv_block_t cv_blocks[];
extern const uint8_t    cv_block_count;

void    cv_init(void);                  /* writes the defaults on first start */
void    cv_defaults(void);              /* takes a while: 4 to 10 ms per CV   */
bool    cv_exists(uint16_t cv);
uint8_t cv_load(uint16_t cv);           /* 0 if it does not exist             */
void    cv_store(uint16_t cv, uint8_t value);

#endif
