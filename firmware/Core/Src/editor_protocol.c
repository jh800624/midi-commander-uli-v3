#include "editor_protocol.h"
#include "flash_midi_settings.h"
#include <string.h>

#define CHUNK_BYTES 16U
#define CHUNK_COUNT ((V31_SETTINGS_BYTES + CHUNK_BYTES - 1U) / CHUNK_BYTES)
#define ALL_CHUNKS ((1U << CHUNK_COUNT) - 1U)
#define LEASE_MS 10000U

_Static_assert(V31_SETTINGS_BYTES == 184U && CHUNK_COUNT == 12U,
               "Editor protocol v1 wire size changed");

static const uint8_t prefix[] = {0xf0U, 0x7dU, 0x55U, 0x4cU, 0x49U};
enum { HELLO = 1, READ, BEGIN, WRITE, COMMIT, STATUS, ABORT };
enum { OK, INVALID, STALE, BUSY, OFFLINE };

static uint8_t snapshot[V31_SETTINGS_BYTES], staged[V31_SETTINGS_BYTES];
static uint8_t reading, writing;
static uint16_t received;
static uint32_t read_revision, write_revision, read_tick, write_tick;

void editor_protocol_reset(void)
{
    reading = writing = 0U;
    received = 0U;
}

uint8_t editor_protocol_matches(const uint8_t *data, uint8_t length)
{
    return length >= sizeof(prefix) && memcmp(data, prefix, sizeof(prefix)) == 0;
}

static uint8_t chunk_size(uint8_t index)
{
    const unsigned remaining = V31_SETTINGS_BYTES - (unsigned)index * CHUNK_BYTES;
    return remaining < CHUNK_BYTES ? remaining : CHUNK_BYTES;
}

uint8_t editor_protocol_reply(const uint8_t *request, uint8_t length,
                              uint8_t *reply, uint32_t now)
{
    if (length < 9U || length > EDITOR_FRAME_MAX ||
        !editor_protocol_matches(request, length) || request[5] != 1U ||
        request[length - 1U] != 0xf7U ||
        request[6] < HELLO || request[6] > ABORT) return 0U;
    for (uint8_t i = 1U; i < length - 1U; ++i)
        if (request[i] >= 0x80U) return 0U;

    memcpy(reply, request, 8U);
    reply[6] |= 0x40U;
    uint8_t end = 9U;
    uint8_t result = INVALID;
    const uint8_t body_len = length - 9U;
    const uint8_t index = body_len ? request[8] : 0U;
    const uint32_t revision = v31_settings_revision();
    if (reading && ((uint32_t)(now - read_tick) >= LEASE_MS || revision != read_revision))
        reading = 0U;
    if (writing && ((uint32_t)(now - write_tick) >= LEASE_MS || revision != write_revision))
        writing = 0U;

    switch (request[6]) {
    case HELLO:
        if (body_len) break;
        reply[end++] = 3U;
        reply[end++] = 1U;
        reply[end++] = 0U;
        reply[end++] = CHUNK_COUNT;
        result = OK;
        break;
    case READ:
        if (body_len != 1U || index >= CHUNK_COUNT) break;
        if (index == 0U) {
            v31_settings_export(snapshot);
            read_revision = revision;
            reading = 1U;
        }
        if (!reading) { result = STALE; break; }
        read_tick = now;
        reply[end++] = index;
        memcpy(reply + end, snapshot + (unsigned)index * CHUNK_BYTES, chunk_size(index));
        end += chunk_size(index);
        result = OK;
        break;
    case BEGIN:
        if (body_len) break;
        if (!v3_settings_persistence_enabled()) { result = OFFLINE; break; }
        if (v3_settings_save_status() == V3_SAVE_PENDING) { result = BUSY; break; }
        writing = 1U;
        received = 0U;
        write_revision = revision;
        write_tick = now;
        result = OK;
        break;
    case WRITE:
        if (!body_len || index >= CHUNK_COUNT || body_len != chunk_size(index) + 1U) break;
        if (!writing) { result = STALE; break; }
        memcpy(staged + (unsigned)index * CHUNK_BYTES, request + 9U, chunk_size(index));
        received |= (uint16_t)(1U << index);
        write_tick = now;
        result = OK;
        break;
    case COMMIT:
        if (body_len) break;
        if (!writing || received != ALL_CHUNKS) { result = STALE; break; }
        writing = 0U;
        if (!v3_settings_persistence_enabled()) { result = OFFLINE; break; }
        /* Acceptance into RAM only. The host must wait for SAVED and read back. */
        result = v31_settings_replace(staged) ? OK : INVALID;
        break;
    case STATUS:
        if (body_len) break;
        reply[end++] = v3_settings_save_status();
        reply[end++] = v3_settings_save_error();
        result = OK;
        break;
    case ABORT:
        if (body_len) break;
        writing = 0U;
        received = 0U;
        result = OK;
        break;
    }
    reply[8] = result;
    reply[end++] = 0xf7U;
    return end;
}
