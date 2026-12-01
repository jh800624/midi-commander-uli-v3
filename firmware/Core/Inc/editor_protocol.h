#ifndef EDITOR_PROTOCOL_H
#define EDITOR_PROTOCOL_H

#include <stdint.h>

/* Largest reply: prefix + status + index + 16 bytes + F7 = 27 bytes. */
#define EDITOR_FRAME_MAX (27U)

uint8_t editor_protocol_matches(const uint8_t *data, uint8_t length);
uint8_t editor_protocol_reply(const uint8_t *request, uint8_t length,
                              uint8_t *reply, uint32_t now);
void editor_protocol_reset(void);

/* Driver entry points. Capture/reset are USB callback context; task is main. */
void editor_usb_capture(const uint8_t *data, uint8_t length);
void editor_usb_reset(void);
void editor_usb_task(void);

#endif
