/*
 * Frame for a bootloader on AVR DD: polling, no interrupts. It leaves after
 * the first packet that is not for the update; add your own update packets in
 * on_packet(). Writing the flash is not shown.
 */
#include "board.h"

static dcc_t dcc;
static volatile bool leave;

static bool on_packet(const uint8_t *data, uint8_t length)
{
    /* Example: packets starting with 0xFD (253) belong to the update. */
    if (data[0] != 0xFD)
        leave = data[0] != 0xFF;        /* idle packets do not count */
    (void)length;
    return true;
}

static const dcc_hooks_t hooks = { .packet = on_packet };

static const dcc_config_t config = {
    .hooks           = &hooks,
    .manufacturer_id = 13,
    .input_pin       = BOARD_INPUT_PIN,
    .railcom_pin     = DCC_PIN_NONE,
    .ack_pin         = DCC_PIN_NONE,
    .ack_pin2        = DCC_PIN_NONE,
    .capture_timer   = 0,
    .event_channel   = BOARD_EVENT_CHANNEL,
};

int main(void)
{
    board_clock();
    if (dcc_init(&dcc, &config) == DCC_OK) {
        while (!leave) {
            dcc_poll(&dcc);
            dcc_process(&dcc);
        }
        dcc_stop(&dcc);
    }
    /* The application starts behind the boot section; FUSE.BOOTSIZE counts
     * 512-byte pages. */
    ((void (*)(void))(FUSE.BOOTSIZE * 512U / 2))();
    for (;;) { }
}
