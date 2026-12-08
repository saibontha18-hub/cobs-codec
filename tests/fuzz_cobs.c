/* Deterministic fuzz for cobs-codec: fixed seed, so every run checks
 * the same inputs. Feeds random bytes at the decoder and the stream
 * decoder, and round-trips random payloads. Run under ASan/UBSan
 * (make fuzz) so any out-of-bounds access or UB fails loudly.
 * Usage: ./fuzz_cobs [iterations]  (default 100000) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cobs.h"

static uint32_t rng_state = 0xC0B5F001u;
static uint32_t rng_next(void)
{
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state;
}

static uint8_t rng_byte(void)
{
    return (uint8_t)(rng_next() >> 24);
}

int main(int argc, char **argv)
{
    static uint8_t payload[640];
    static uint8_t enc[660];
    static uint8_t dec[640];
    static uint8_t frame_buf[660];
    static uint8_t out[640];
    cobs_stream_t st;
    long iterations = 100000;
    long i;
    int failures = 0;

    if (argc > 1)
        iterations = atol(argv[1]);
    if (iterations <= 0)
        iterations = 100000;

    for (i = 0; i < iterations; i++) {
        size_t len = rng_next() % 641;
        size_t j, enc_len = 0, dec_len = 0, out_len = 0;
        cobs_status_t status;

        /* Random payload: half the time force zeros in, since zeros
         * are what make COBS interesting. */
        for (j = 0; j < len; j++) {
            if ((rng_next() & 1) && (rng_next() % 5 == 0))
                payload[j] = 0;
            else
                payload[j] = rng_byte();
        }

        /* 1. Round trip must be exact. */
        status = cobs_encode(payload, len, enc, sizeof(enc), &enc_len);
        if (status != COBS_OK) {
            printf("FAIL iter %ld: encode of %zu bytes -> %d\n",
                   i, len, (int)status);
            failures++;
            break;
        }
        if (enc_len > COBS_ENCODE_BOUND(len)) {
            printf("FAIL iter %ld: encoded %zu > bound %zu\n",
                   i, enc_len, COBS_ENCODE_BOUND(len));
            failures++;
            break;
        }
        status = cobs_decode(enc, enc_len - 1, dec, sizeof(dec), &dec_len);
        if (status != COBS_OK || dec_len != len ||
            memcmp(dec, payload, len) != 0) {
            printf("FAIL iter %ld: round trip broke (status %d, %zu/%zu)\n",
                   i, (int)status, dec_len, len);
            failures++;
            break;
        }

        /* 2. Decode the raw random payload as if it were a frame:
         * must return a valid status and never write past the buffer. */
        status = cobs_decode(payload, len, dec, sizeof(dec), &dec_len);
        if (status != COBS_OK && status != COBS_ERR_MALFORMED &&
            status != COBS_ERR_OVERFLOW) {
            printf("FAIL iter %ld: decode returned bogus status %d\n",
                   i, (int)status);
            failures++;
            break;
        }
        if (status == COBS_OK && dec_len > sizeof(dec)) {
            printf("FAIL iter %ld: decode overran output\n", i);
            failures++;
            break;
        }

        /* 3. Feed the encoded frame through the stream decoder one
         * byte at a time: exactly one frame must come out. */
        cobs_stream_init(&st, frame_buf, sizeof(frame_buf),
                         out, sizeof(out));
        {
            int frames = 0;
            for (j = 0; j < enc_len; j++) {
                status = cobs_stream_feed(&st, enc[j], &out_len);
                if (status == COBS_FRAME_READY) {
                    frames++;
                    if (out_len != len ||
                        memcmp(out, payload, len) != 0) {
                        printf("FAIL iter %ld: stream payload mismatch\n",
                               i);
                        failures++;
                        break;
                    }
                } else if (status != COBS_OK) {
                    printf("FAIL iter %ld: stream feed -> %d\n",
                           i, (int)status);
                    failures++;
                    break;
                }
            }
            if (failures)
                break;
            if (frames != 1) {
                printf("FAIL iter %ld: stream produced %d frames\n",
                       i, frames);
                failures++;
                break;
            }
        }
    }

    printf("fuzz: %ld iterations, %d failures\n", i, failures);
    return failures ? 1 : 0;
}
