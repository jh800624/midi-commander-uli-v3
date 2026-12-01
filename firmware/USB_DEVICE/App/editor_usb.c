#include "editor_protocol.h"
#include "usbd_midi_if.h"
#include "midi_defines.h"
#include "stm32f1xx_hal.h"
#include <string.h>

/* Editor uses stop-and-wait: one complete request at a time. IRQ only copies
 * validated-length bytes; no EEPROM or configuration mutation from USB IRQ. */
static uint8_t mailbox[EDITOR_FRAME_MAX];
static volatile uint8_t mailbox_length;
static volatile uint32_t link_epoch;

void editor_usb_capture(const uint8_t *data, uint8_t length)
{
    if (length < 9U || length > sizeof(mailbox) || mailbox_length) return;
    memcpy(mailbox, data, length);
    mailbox_length = length;
}

void editor_usb_reset(void)
{
    abort_sysex_message();
    mailbox_length = 0U;
    ++link_epoch;
}

static uint8_t pack_sysex(const uint8_t *raw, uint8_t length, uint8_t *packet)
{
    uint8_t written = 0U;
    while (length) {
        const uint8_t count = length > 3U ? 3U : length;
        packet[written] = length > 3U ? CIN_SYSEX_STARTS_OR_CONTINUES :
                          (CIN_SYSEX_ENDS_WITH_FOLLOWING_SINGLE_BYTE + count - 1U);
        memset(packet + written + 1U, 0, 3U);
        memcpy(packet + written + 1U, raw, count);
        written += 4U;
        raw += count;
        length -= count;
    }
    return written;
}

void editor_usb_task(void)
{
    static uint32_t current_epoch;
    static uint8_t packet[((EDITOR_FRAME_MAX + 2U) / 3U) * 4U];
    static uint8_t packet_length;
    uint8_t request[EDITOR_FRAME_MAX], reply[EDITOR_FRAME_MAX], length = 0U;

    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (current_epoch != link_epoch) {
        current_epoch = link_epoch;
        packet_length = 0U;
        editor_protocol_reset();
    }
    if (packet_length) {
        /* Keep on BUSY; discard on link loss (reset invalidates the epoch). */
        if (USBD_MIDI_SendPacket(packet, packet_length) != USBD_BUSY)
            packet_length = 0U;
    }
    if (!packet_length && mailbox_length) {
        length = mailbox_length;
        memcpy(request, mailbox, length);
        mailbox_length = 0U;
    }
    if (primask == 0U) __enable_irq();

    if (length) {
        const uint8_t reply_length = editor_protocol_reply(request, length, reply, HAL_GetTick());
        if (reply_length) packet_length = pack_sysex(reply, reply_length, packet);
    }
}
