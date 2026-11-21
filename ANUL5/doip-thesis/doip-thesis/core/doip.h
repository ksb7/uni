/*
 * doip.h - DoIP (ISO 13400-2) framing helpers.
 *
 * Portable: no OS, socket or libc I/O dependencies, so the same files
 * build on Linux and on ESP-IDF / Zephyr.
 */
#ifndef DOIP_H
#define DOIP_H

#include <stddef.h>
#include <stdint.h>

#define DOIP_VERSION      0x02u
#define DOIP_VERSION_ANY  0xFFu   /* default version, allowed for vehicle ID requests */
#define DOIP_HDR_LEN      8u
#define DOIP_MAX_PAYLOAD  4096u

/* Payload types (subset) */
enum {
    DOIP_PT_GENERIC_NACK    = 0x0000,
    DOIP_PT_VEHICLE_ID_REQ  = 0x0001,
    DOIP_PT_VEHICLE_ID_RESP = 0x0004,
    DOIP_PT_ROUTING_REQ     = 0x0005,
    DOIP_PT_ROUTING_RESP    = 0x0006,
    DOIP_PT_DIAG_MSG        = 0x8001,
    DOIP_PT_DIAG_ACK        = 0x8002,
    DOIP_PT_DIAG_NACK       = 0x8003
};

/* Generic header NACK codes */
enum {
    DOIP_NACK_INCORRECT_PATTERN = 0x00,
    DOIP_NACK_UNKNOWN_TYPE      = 0x01,
    DOIP_NACK_MSG_TOO_LARGE     = 0x02,
    DOIP_NACK_OUT_OF_MEMORY     = 0x03,
    DOIP_NACK_INVALID_LENGTH    = 0x04
};

/* Return values of doip_frame_len() besides "total frame length" (> 0) */
enum {
    DOIP_FRAME_INCOMPLETE = 0,
    DOIP_FRAME_BAD_HEADER = -1,
    DOIP_FRAME_TOO_LARGE  = -2
};

static inline uint16_t doip_get16(const uint8_t *p)
{
    return (uint16_t)(((unsigned)p[0] << 8) | p[1]);
}

static inline uint32_t doip_get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static inline void doip_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void doip_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* Writes the 8-byte header, returns DOIP_HDR_LEN. */
size_t doip_put_header(uint8_t *out, uint16_t payload_type, uint32_t payload_len);

/*
 * Stream framing: inspects the start of a TCP receive buffer.
 * Returns the total length (header + payload) of the first complete frame,
 * DOIP_FRAME_INCOMPLETE if more bytes are needed, or a negative error.
 */
int doip_frame_len(const uint8_t *buf, size_t len, uint32_t max_payload);

/* Builds a generic header NACK (9 bytes). Returns bytes written. */
size_t doip_build_generic_nack(uint8_t *out, uint8_t code);

#endif /* DOIP_H */
