#include "uds.h"

#include <string.h>

/* ---- simulated non-volatile data (stands in for NvM) ------------------- */

typedef struct {
    uint16_t       did;
    const uint8_t *data;
    uint8_t        len;
    uint8_t        needs_unlock;
} did_entry_t;

static const uint8_t DID_VIN[]    = "TESTVIN0000000001";          /* 17 bytes */
static const uint8_t DID_SERIAL[] = "SN-0042";
static const uint8_t DID_SWVER[]  = "1.0.0";
static const uint8_t DID_CALIB[]  = { 0x00, 0x00, 0x00, 0x64 };

static const did_entry_t DID_TABLE[] = {
    { 0xF190, DID_VIN,    sizeof(DID_VIN) - 1,    0 },
    { 0xF18C, DID_SERIAL, sizeof(DID_SERIAL) - 1, 0 },
    { 0xF195, DID_SWVER,  sizeof(DID_SWVER) - 1,  0 },
    { 0x1234, DID_CALIB,  sizeof(DID_CALIB),      1 },
};
#define DID_COUNT (sizeof(DID_TABLE) / sizeof(DID_TABLE[0]))

/* ---- helpers ------------------------------------------------------------ */

static uint32_t xorshift32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static size_t nrc(uint8_t *resp, uint8_t sid, uint8_t code)
{
    resp[0] = 0x7F;
    resp[1] = sid;
    resp[2] = code;
    return 3;
}

void uds_init(uds_ctx_t *u, uint32_t rng_seed)
{
    memset(u, 0, sizeof(*u));
    u->session = UDS_SESSION_DEFAULT;
    u->rng = rng_seed ? rng_seed : 0x6D2B79F5u;
}

uint32_t uds_compute_key(uint32_t seed)
{
    uint32_t x = seed ^ 0xA5C3F00Du;
    x = (x << 7) | (x >> 25);
    return x + 0x13579BDFu;
}

/* ---- services ----------------------------------------------------------- */

static size_t svc_session(uds_ctx_t *u, const uint8_t *req, size_t n,
                          uint8_t *resp)
{
    uint8_t sub;

    if (n != 2)
        return nrc(resp, req[0], UDS_NRC_BAD_LENGTH);

    sub = req[1] & 0x7Fu;
    if (sub != UDS_SESSION_DEFAULT && sub != UDS_SESSION_EXTENDED)
        return nrc(resp, req[0], UDS_NRC_SUBFUNC_NOT_SUPPORTED);

    /* any session change relocks security and drops a pending seed */
    u->session = sub;
    u->unlocked = 0;
    u->seed_valid = 0;

    if (req[1] & 0x80u)
        return 0;

    resp[0] = 0x50;
    resp[1] = sub;
    resp[2] = 0x00; resp[3] = 0x32;   /* P2     = 50 ms   */
    resp[4] = 0x01; resp[5] = 0xF4;   /* P2*    = 5000 ms (10 ms units) */
    return 6;
}

static size_t svc_tester_present(const uint8_t *req, size_t n, uint8_t *resp)
{
    if (n != 2)
        return nrc(resp, req[0], UDS_NRC_BAD_LENGTH);
    if ((req[1] & 0x7Fu) != 0x00)
        return nrc(resp, req[0], UDS_NRC_SUBFUNC_NOT_SUPPORTED);
    if (req[1] & 0x80u)
        return 0;
    resp[0] = 0x7E;
    resp[1] = 0x00;
    return 2;
}

static size_t svc_read_did(const uds_ctx_t *u, const uint8_t *req, size_t n,
                           uint8_t *resp, size_t cap)
{
    size_t i, k, out = 1;

    if (n < 3 || ((n - 1) % 2) != 0)
        return nrc(resp, req[0], UDS_NRC_BAD_LENGTH);

    resp[0] = 0x62;
    for (i = 1; i < n; i += 2) {
        uint16_t did = (uint16_t)(((unsigned)req[i] << 8) | req[i + 1]);
        const did_entry_t *e = NULL;

        for (k = 0; k < DID_COUNT; k++) {
            if (DID_TABLE[k].did == did) {
                e = &DID_TABLE[k];
                break;
            }
        }
        if (e == NULL)
            return nrc(resp, req[0], UDS_NRC_REQUEST_OUT_OF_RANGE);
        if (e->needs_unlock && !u->unlocked)
            return nrc(resp, req[0], UDS_NRC_SECURITY_ACCESS_DENIED);
        if (out + 2 + e->len > cap)
            return nrc(resp, req[0], UDS_NRC_RESPONSE_TOO_LONG);

        resp[out++] = req[i];
        resp[out++] = req[i + 1];
        memcpy(resp + out, e->data, e->len);
        out += e->len;
    }
    return out;
}

static size_t svc_security(uds_ctx_t *u, const uint8_t *req, size_t n,
                           uint8_t *resp)
{
    uint8_t sub;

    if (u->session == UDS_SESSION_DEFAULT)
        return nrc(resp, req[0], UDS_NRC_SERVICE_WRONG_SESSION);
    if (n < 2)
        return nrc(resp, req[0], UDS_NRC_BAD_LENGTH);

    sub = req[1] & 0x7Fu;

    if (sub == 0x01) {                       /* requestSeed */
        if (n != 2)
            return nrc(resp, req[0], UDS_NRC_BAD_LENGTH);
        if (u->fail_count >= UDS_MAX_KEY_ATTEMPTS)
            return nrc(resp, req[0], UDS_NRC_DELAY_NOT_EXPIRED);

        u->seed = u->unlocked ? 0u : xorshift32(&u->rng);
        u->seed_valid = !u->unlocked;

        resp[0] = 0x67;
        resp[1] = 0x01;
        resp[2] = (uint8_t)(u->seed >> 24);
        resp[3] = (uint8_t)(u->seed >> 16);
        resp[4] = (uint8_t)(u->seed >> 8);
        resp[5] = (uint8_t)u->seed;
        return 6;
    }

    if (sub == 0x02) {                       /* sendKey */
        uint32_t key;

        if (n != 6)
            return nrc(resp, req[0], UDS_NRC_BAD_LENGTH);
        if (!u->seed_valid)
            return nrc(resp, req[0], UDS_NRC_REQUEST_SEQUENCE_ERROR);

        key = ((uint32_t)req[2] << 24) | ((uint32_t)req[3] << 16) |
              ((uint32_t)req[4] << 8) | req[5];
        u->seed_valid = 0;                   /* a seed is single use */

        if (key != uds_compute_key(u->seed)) {
            u->fail_count++;
            return nrc(resp, req[0],
                       u->fail_count >= UDS_MAX_KEY_ATTEMPTS
                           ? UDS_NRC_EXCEEDED_ATTEMPTS
                           : UDS_NRC_INVALID_KEY);
        }

        u->unlocked = 1;
        u->fail_count = 0;
        resp[0] = 0x67;
        resp[1] = 0x02;
        return 2;
    }

    return nrc(resp, req[0], UDS_NRC_SUBFUNC_NOT_SUPPORTED);
}

size_t uds_process(uds_ctx_t *u, const uint8_t *req, size_t req_len,
                   uint8_t *resp, size_t resp_cap)
{
    if (req_len == 0 || resp_cap < 16)
        return 0;

    switch (req[0]) {
    case UDS_SID_SESSION_CTRL:   return svc_session(u, req, req_len, resp);
    case UDS_SID_TESTER_PRESENT: return svc_tester_present(req, req_len, resp);
    case UDS_SID_READ_DID:       return svc_read_did(u, req, req_len, resp, resp_cap);
    case UDS_SID_SECURITY:       return svc_security(u, req, req_len, resp);
    default:
        return nrc(resp, req[0], UDS_NRC_SERVICE_NOT_SUPPORTED);
    }
}
