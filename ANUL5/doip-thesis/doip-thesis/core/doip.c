#include "doip.h"

size_t doip_put_header(uint8_t *out, uint16_t payload_type, uint32_t payload_len)
{
    out[0] = DOIP_VERSION;
    out[1] = (uint8_t)~DOIP_VERSION;
    doip_put16(out + 2, payload_type);
    doip_put32(out + 4, payload_len);
    return DOIP_HDR_LEN;
}

int doip_frame_len(const uint8_t *buf, size_t len, uint32_t max_payload)
{
    uint32_t plen;

    if (len < DOIP_HDR_LEN)
        return DOIP_FRAME_INCOMPLETE;

    if (buf[1] != (uint8_t)~buf[0])
        return DOIP_FRAME_BAD_HEADER;
    if (buf[0] != DOIP_VERSION && buf[0] != DOIP_VERSION_ANY)
        return DOIP_FRAME_BAD_HEADER;

    plen = doip_get32(buf + 4);
    if (plen > max_payload)
        return DOIP_FRAME_TOO_LARGE;

    if (len < DOIP_HDR_LEN + plen)
        return DOIP_FRAME_INCOMPLETE;

    return (int)(DOIP_HDR_LEN + plen);
}

size_t doip_build_generic_nack(uint8_t *out, uint8_t code)
{
    doip_put_header(out, DOIP_PT_GENERIC_NACK, 1);
    out[DOIP_HDR_LEN] = code;
    return DOIP_HDR_LEN + 1;
}
