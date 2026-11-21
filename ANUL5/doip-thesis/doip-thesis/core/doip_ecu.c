#include "doip_ecu.h"

#include <string.h>

#include "doip.h"

#define UDS_RESP_MAX 512u

void doip_conn_init(doip_conn_t *c, const doip_entity_t *e, uint32_t rng_seed)
{
    memset(c, 0, sizeof(*c));
    c->entity = e;
    uds_init(&c->uds, rng_seed);
}

static size_t build_vehicle_id_resp(const doip_entity_t *e, uint8_t *out, size_t cap)
{
    const size_t plen = 33;              /* VIN17 LA2 EID6 GID6 FA1 SYNC1 */
    uint8_t *p;

    if (cap < DOIP_HDR_LEN + plen)
        return 0;

    doip_put_header(out, DOIP_PT_VEHICLE_ID_RESP, (uint32_t)plen);
    p = out + DOIP_HDR_LEN;
    memcpy(p, e->vin, 17);
    doip_put16(p + 17, e->logical_addr);
    memcpy(p + 19, e->eid, 6);
    memcpy(p + 25, e->gid, 6);
    p[31] = 0x00;                        /* no further action required */
    p[32] = 0x00;                        /* VIN/GID synchronized */
    return DOIP_HDR_LEN + plen;
}

static size_t build_routing_resp(const doip_entity_t *e, uint16_t tester,
                                 uint8_t code, uint8_t *out, size_t cap)
{
    const size_t plen = 9;
    uint8_t *p;

    if (cap < DOIP_HDR_LEN + plen)
        return 0;

    doip_put_header(out, DOIP_PT_ROUTING_RESP, (uint32_t)plen);
    p = out + DOIP_HDR_LEN;
    doip_put16(p, tester);
    doip_put16(p + 2, e->logical_addr);
    p[4] = code;
    memset(p + 5, 0, 4);
    return DOIP_HDR_LEN + plen;
}

static size_t build_diag_nack(const doip_entity_t *e, uint16_t tester,
                              uint8_t code, uint8_t *out, size_t cap)
{
    const size_t plen = 5;

    if (cap < DOIP_HDR_LEN + plen)
        return 0;

    doip_put_header(out, DOIP_PT_DIAG_NACK, (uint32_t)plen);
    doip_put16(out + DOIP_HDR_LEN, e->logical_addr);
    doip_put16(out + DOIP_HDR_LEN + 2, tester);
    out[DOIP_HDR_LEN + 4] = code;
    return DOIP_HDR_LEN + plen;
}

size_t doip_handle_udp(const doip_entity_t *e, const uint8_t *dgram, size_t len,
                       uint8_t *out, size_t out_cap)
{
    int fl = doip_frame_len(dgram, len, DOIP_MAX_PAYLOAD);

    if (fl <= 0 || (size_t)fl != len)
        return 0;                        /* malformed datagram: stay silent */

    if (doip_get16(dgram + 2) != DOIP_PT_VEHICLE_ID_REQ)
        return 0;

    if (doip_get32(dgram + 4) != 0) {
        if (out_cap < DOIP_HDR_LEN + 1)
            return 0;
        return doip_build_generic_nack(out, DOIP_NACK_INVALID_LENGTH);
    }
    return build_vehicle_id_resp(e, out, out_cap);
}

static size_t handle_routing_activation(doip_conn_t *c, const uint8_t *p,
                                        uint32_t plen, uint8_t *out, size_t cap)
{
    uint16_t sa;
    uint8_t  type, code;

    if (plen < 7) {
        if (cap < DOIP_HDR_LEN + 1)
            return 0;
        return doip_build_generic_nack(out, DOIP_NACK_INVALID_LENGTH);
    }

    sa = doip_get16(p);
    type = p[2];

    if (sa < 0x0E00 || sa > 0x0FFF)
        code = 0x00;                     /* unknown source address */
    else if (type != 0x00 && type != 0x01)
        code = 0x06;                     /* unsupported activation type */
    else if (c->routing_active && c->tester_addr != sa)
        code = 0x02;                     /* other SA already registered */
    else {
        code = 0x10;                     /* routing successfully activated */
        c->routing_active = 1;
        c->tester_addr = sa;
    }

    if (code != 0x10)
        c->close_after = 1;

    return build_routing_resp(c->entity, sa, code, out, cap);
}

static size_t handle_diag(doip_conn_t *c, const uint8_t *p, uint32_t plen,
                          uint8_t *out, size_t cap)
{
    uint8_t  resp[UDS_RESP_MAX];
    uint16_t sa, ta;
    size_t   rlen, off = 0;

    if (plen < 5) {
        if (cap < DOIP_HDR_LEN + 1)
            return 0;
        return doip_build_generic_nack(out, DOIP_NACK_INVALID_LENGTH);
    }

    sa = doip_get16(p);
    ta = doip_get16(p + 2);

    if (!c->routing_active || sa != c->tester_addr)
        return build_diag_nack(c->entity, sa, 0x02, out, cap);   /* invalid SA */
    if (ta != c->entity->logical_addr)
        return build_diag_nack(c->entity, sa, 0x03, out, cap);   /* unknown TA */

    rlen = uds_process(&c->uds, p + 4, plen - 4, resp, sizeof(resp));

    /* positive ack first, then the UDS response as its own DoIP message */
    if (cap < DOIP_HDR_LEN + 5 + (rlen ? DOIP_HDR_LEN + 4 + rlen : 0))
        return build_diag_nack(c->entity, sa, 0x09, out, cap);   /* out of memory */

    doip_put_header(out, DOIP_PT_DIAG_ACK, 5);
    doip_put16(out + DOIP_HDR_LEN, c->entity->logical_addr);
    doip_put16(out + DOIP_HDR_LEN + 2, sa);
    out[DOIP_HDR_LEN + 4] = 0x00;
    off = DOIP_HDR_LEN + 5;

    if (rlen) {
        doip_put_header(out + off, DOIP_PT_DIAG_MSG, (uint32_t)(4 + rlen));
        doip_put16(out + off + DOIP_HDR_LEN, c->entity->logical_addr);
        doip_put16(out + off + DOIP_HDR_LEN + 2, sa);
        memcpy(out + off + DOIP_HDR_LEN + 4, resp, rlen);
        off += DOIP_HDR_LEN + 4 + rlen;
    }
    return off;
}

size_t doip_conn_handle(doip_conn_t *c, const uint8_t *frame, size_t frame_len,
                        uint8_t *out, size_t out_cap)
{
    const uint8_t *p = frame + DOIP_HDR_LEN;
    uint32_t plen;
    uint16_t type;

    if (frame_len < DOIP_HDR_LEN)
        return 0;

    type = doip_get16(frame + 2);
    plen = doip_get32(frame + 4);
    if ((size_t)plen + DOIP_HDR_LEN != frame_len)
        return 0;

    switch (type) {
    case DOIP_PT_VEHICLE_ID_REQ:
        return doip_handle_udp(c->entity, frame, frame_len, out, out_cap);
    case DOIP_PT_ROUTING_REQ:
        return handle_routing_activation(c, p, plen, out, out_cap);
    case DOIP_PT_DIAG_MSG:
        return handle_diag(c, p, plen, out, out_cap);
    default:
        if (out_cap < DOIP_HDR_LEN + 1)
            return 0;
        return doip_build_generic_nack(out, DOIP_NACK_UNKNOWN_TYPE);
    }
}
