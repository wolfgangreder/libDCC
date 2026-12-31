/* CV storage of the examples: a table of known CVs, values in EEPROM. */
#include "cv_store.h"

#include <avr/eeprom.h>
#include <avr/pgmspace.h>

#define MAGIC  0xDC
#define EE(n)  ((uint8_t *)(uintptr_t)(n))      /* 0: magic, 1...: CVs */

/* EEPROM position of a CV, 0 if it does not exist */
static uint8_t position(uint16_t cv, uint8_t *preset)
{
    uint8_t pos = 1;

    for (uint8_t i = 0; i < cv_block_count; i++) {
        uint16_t offset = cv - pgm_read_word(&cv_blocks[i].first);
        uint8_t count = pgm_read_byte(&cv_blocks[i].count);
        if (offset < count) {
            const uint8_t *d = (const uint8_t *)pgm_read_word(&cv_blocks[i].defaults);
            if (preset)
                *preset = d ? pgm_read_byte(d + offset) : 0;
            return pos + (uint8_t)offset;
        }
        pos += count;
    }
    return 0;
}

bool cv_exists(uint16_t cv)
{
    return position(cv, 0) != 0;
}

uint8_t cv_load(uint16_t cv)
{
    uint8_t pos = position(cv, 0);
    return pos ? eeprom_read_byte(EE(pos)) : 0;
}

void cv_store(uint16_t cv, uint8_t value)
{
    uint8_t pos = position(cv, 0);
    if (pos)
        eeprom_update_byte(EE(pos), value);
}

void cv_defaults(void)
{
    for (uint8_t i = 0; i < cv_block_count; i++) {
        uint16_t cv = pgm_read_word(&cv_blocks[i].first);
        for (uint8_t n = pgm_read_byte(&cv_blocks[i].count); n; n--, cv++) {
            uint8_t value = 0, pos = position(cv, &value);
            eeprom_update_byte(EE(pos), value);
        }
    }
    eeprom_update_byte(EE(0), MAGIC);
}

void cv_init(void)
{
    if (eeprom_read_byte(EE(0)) != MAGIC)
        cv_defaults();
}
