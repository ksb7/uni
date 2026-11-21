/*
 * uds.h - minimal UDS (ISO 14229-1) service handler, the "DCM" of this ECU.
 *
 * Services: 0x10 DiagnosticSessionControl, 0x3E TesterPresent,
 *           0x22 ReadDataByIdentifier, 0x27 SecurityAccess.
 * Portable C, no dynamic allocation.
 */
#ifndef UDS_H
#define UDS_H

#include <stddef.h>
#include <stdint.h>

#define UDS_SID_SESSION_CTRL   0x10u
#define UDS_SID_TESTER_PRESENT 0x3Eu
#define UDS_SID_READ_DID       0x22u
#define UDS_SID_SECURITY       0x27u

#define UDS_SESSION_DEFAULT    0x01u
#define UDS_SESSION_EXTENDED   0x03u

#define UDS_NRC_SERVICE_NOT_SUPPORTED   0x11u
#define UDS_NRC_SUBFUNC_NOT_SUPPORTED   0x12u
#define UDS_NRC_BAD_LENGTH              0x13u
#define UDS_NRC_RESPONSE_TOO_LONG       0x14u
#define UDS_NRC_REQUEST_OUT_OF_RANGE    0x31u
#define UDS_NRC_SECURITY_ACCESS_DENIED  0x33u
#define UDS_NRC_INVALID_KEY             0x35u
#define UDS_NRC_EXCEEDED_ATTEMPTS       0x36u
#define UDS_NRC_DELAY_NOT_EXPIRED       0x37u
#define UDS_NRC_REQUEST_SEQUENCE_ERROR  0x24u
#define UDS_NRC_SERVICE_WRONG_SESSION   0x7Fu

#define UDS_MAX_KEY_ATTEMPTS   3u

typedef struct {
    uint8_t  session;      /* UDS_SESSION_* */
    uint8_t  unlocked;     /* security level 1 unlocked */
    uint8_t  seed_valid;   /* a seed was issued and not yet consumed */
    uint8_t  fail_count;   /* consecutive wrong keys */
    uint32_t seed;
    uint32_t rng;          /* xorshift32 state, must be non-zero */
} uds_ctx_t;

/* rng_seed: platform entropy (getrandom / esp_random). 0 is replaced by a constant. */
void uds_init(uds_ctx_t *u, uint32_t rng_seed);

/*
 * Seed->key function. Deliberately a stand-in algorithm for the thesis;
 * swap in a different one here without touching the rest of the stack.
 */
uint32_t uds_compute_key(uint32_t seed);

/*
 * Processes one UDS request. Writes the response to resp (cap >= 16).
 * Returns the response length, or 0 when no response must be sent
 * (suppressPositiveResponse bit set and the response is positive).
 */
size_t uds_process(uds_ctx_t *u, const uint8_t *req, size_t req_len,
                   uint8_t *resp, size_t resp_cap);

#endif /* UDS_H */
