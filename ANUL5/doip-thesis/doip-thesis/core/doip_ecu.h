/*
 * doip_ecu.h - DoIP entity logic: discovery, routing activation and
 * diagnostic message handling on top of the UDS handler.
 *
 * Transport independent: the caller owns sockets, feeds complete DoIP
 * frames in and sends whatever comes out. One doip_conn_t per TCP
 * connection (UDS session/security state is per connection).
 */
#ifndef DOIP_ECU_H
#define DOIP_ECU_H

#include <stddef.h>
#include <stdint.h>

#include "uds.h"

typedef struct {
    uint16_t logical_addr;
    uint8_t  vin[17];
    uint8_t  eid[6];
    uint8_t  gid[6];
} doip_entity_t;

typedef struct {
    const doip_entity_t *entity;
    uint8_t   routing_active;
    uint16_t  tester_addr;
    uint8_t   close_after;    /* caller should close the TCP connection after sending */
    uds_ctx_t uds;
} doip_conn_t;

void doip_conn_init(doip_conn_t *c, const doip_entity_t *e, uint32_t rng_seed);

/*
 * Handles one complete DoIP frame received over TCP.
 * Writes zero or more reply frames back to back into out.
 * Returns the number of bytes to send (0 = nothing).
 */
size_t doip_conn_handle(doip_conn_t *c, const uint8_t *frame, size_t frame_len,
                        uint8_t *out, size_t out_cap);

/* Handles one UDP datagram (vehicle identification request only). */
size_t doip_handle_udp(const doip_entity_t *e, const uint8_t *dgram, size_t len,
                       uint8_t *out, size_t out_cap);

#endif /* DOIP_ECU_H */
