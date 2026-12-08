/* cobs-codec test suite: known vectors, round trips, error cases,
 * streaming decoder. Self-contained — no test framework, just main()
 * and a tally. */
#include <stdio.h>
#include <string.h>

#include "cobs.h"

static int checks;
static int failures;

#define CHECK(cond)                                                      \
    do {                                                                 \
        checks++;                                                        \
        if (!(cond)) {                                                   \
            failures++;                                                  \
            printf("  FAIL line %d: %s\n", __LINE__, #cond);             \
        }                                                                \
    } while (0)

/* Deterministic PRNG so the round-trip tests are reproducible. */
static uint32_t rng_state = 0x12345678u;
static uint32_t rng_next(void)
{
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state;
}

static void fill_pattern(uint8_t *buf, size_t len, int pattern)
{
    size_t i;
    switch (pattern) {
    case 0: /* all zeros — worst case for code bytes */
        memset(buf, 0, len);
        break;
    case 1: /* all 0xFF — no zeros at all */
        memset(buf, 0xFF, len);
        break;
    case 2: /* alternating zero / 0xFF */
        for (i = 0; i < len; i++)
            buf[i] = (i & 1) ? 0xFF : 0x00;
        break;
    case 3: /* pseudo-random bytes */
        for (i = 0; i < len; i++)
            buf[i] = (uint8_t)(rng_next() >> 24);
        break;
    default: /* pseudo-random with a zero forced every 7th byte */
        for (i = 0; i < len; i++)
            buf[i] = (i % 7 == 0) ? 0 : (uint8_t)(rng_next() >> 24);
        break;
    }
}

/* One known encode vector: payload -> exact encoded bytes (with delimiter). */
static void check_vector(const uint8_t *payload, size_t payload_len,
                         const uint8_t *encoded, size_t encoded_len)
{
    uint8_t enc[700];
    uint8_t dec[700];
    size_t enc_len = 0, dec_len = 0;
    size_t i;

    CHECK(cobs_encode(payload, payload_len, enc, sizeof(enc), &enc_len)
          == COBS_OK);
    CHECK(enc_len == encoded_len);
    CHECK(memcmp(enc, encoded, encoded_len) == 0);
    /* No zero byte anywhere except the trailing delimiter. */
    for (i = 0; i + 1 < enc_len; i++)
        CHECK(enc[i] != 0);
    CHECK(enc[enc_len - 1] == 0);
    /* Decode the frame without its delimiter and compare. */
    CHECK(cobs_decode(enc, enc_len - 1, dec, sizeof(dec), &dec_len)
          == COBS_OK);
    CHECK(dec_len == payload_len);
    CHECK(memcmp(dec, payload, payload_len) == 0);
}

static void test_known_vectors(void)
{
    static const uint8_t v0[] = { 0x01, 0x00 };
    static const uint8_t p1[] = { 0x00 };
    static const uint8_t v1[] = { 0x01, 0x01, 0x00 };
    static const uint8_t p2[] = { 0x11, 0x22, 0x00, 0x33 };
    static const uint8_t v2[] = { 0x03, 0x11, 0x22, 0x02, 0x33, 0x00 };
    static const uint8_t p3[] = { 0x11, 0x22, 0x33, 0x44 };
    static const uint8_t v3[] = { 0x05, 0x11, 0x22, 0x33, 0x44, 0x00 };
    static const uint8_t p4[] = { 0x11, 0x00, 0x00, 0x00 };
    static const uint8_t v4[] = { 0x02, 0x11, 0x01, 0x01, 0x01, 0x00 };
    static uint8_t p254[254];
    static uint8_t v254[257];
    static uint8_t p255[255];
    static uint8_t v255[258];
    static uint8_t pzeros[254];
    static uint8_t vzeros[256];
    size_t i;

    printf("known vectors\n");
    {
        /* The encoder rejects a NULL source even for length 0, so the
         * empty-payload vector uses a dummy non-NULL pointer. */
        static const uint8_t empty[1] = { 0 };
        check_vector(empty, 0, v0, sizeof(v0));
    }
    check_vector(p1, sizeof(p1), v1, sizeof(v1));
    check_vector(p2, sizeof(p2), v2, sizeof(v2));
    check_vector(p3, sizeof(p3), v3, sizeof(v3));
    check_vector(p4, sizeof(p4), v4, sizeof(v4));

    /* 254 non-zero bytes: one full 0xFF run, then a trailing 0x01. */
    memset(p254, 0x11, sizeof(p254));
    v254[0] = 0xFF;
    memset(v254 + 1, 0x11, 254);
    v254[255] = 0x01;
    v254[256] = 0x00;
    check_vector(p254, sizeof(p254), v254, sizeof(v254));

    /* 255 non-zero bytes: full run, then a one-byte run. */
    memset(p255, 0x11, sizeof(p255));
    v255[0] = 0xFF;
    memset(v255 + 1, 0x11, 254);
    v255[255] = 0x02;
    v255[256] = 0x11;
    v255[257] = 0x00;
    check_vector(p255, sizeof(p255), v255, sizeof(v255));

    /* 254 zeros: every zero is its own one-byte run. */
    memset(pzeros, 0, sizeof(pzeros));
    for (i = 0; i < sizeof(vzeros) - 1; i++)
        vzeros[i] = 0x01;
    vzeros[sizeof(vzeros) - 1] = 0x00;
    check_vector(pzeros, sizeof(pzeros), vzeros, sizeof(vzeros));
}

static void test_round_trips(void)
{
    /* Lengths chosen to straddle the 254-byte run boundary. */
    static const size_t lens[] = {
        0, 1, 2, 3, 5, 17, 100, 253, 254, 255, 256, 300, 508, 509, 600
    };
    static uint8_t payload[600];
    static uint8_t enc[620];
    static uint8_t dec[600];
    size_t li, pat;
    size_t enc_len, dec_len;
    size_t i;

    printf("round trips\n");
    for (li = 0; li < sizeof(lens) / sizeof(lens[0]); li++) {
        for (pat = 0; pat < 5; pat++) {
            size_t len = lens[li];
            fill_pattern(payload, len, (int)pat);
            CHECK(cobs_encode(payload, len, enc, sizeof(enc), &enc_len)
                  == COBS_OK);
            /* Encoded size never exceeds the documented bound. */
            CHECK(enc_len <= COBS_ENCODE_BOUND(len));
            for (i = 0; i + 1 < enc_len; i++)
                CHECK(enc[i] != 0);
            CHECK(cobs_decode(enc, enc_len - 1, dec, sizeof(dec),
                              &dec_len) == COBS_OK);
            CHECK(dec_len == len);
            CHECK(memcmp(dec, payload, len) == 0);
        }
    }
}

static void test_errors(void)
{
    static const uint8_t zero_in_frame[] = { 0x00 };
    static const uint8_t truncated[] = { 0x05, 0x11 };
    static const uint8_t bad_second_group[] = { 0x02, 0x11, 0x22 };
    static const uint8_t single_code[] = { 0x01 };
    static const uint8_t two_codes[] = { 0x01, 0x01 };
    uint8_t buf[16];
    uint8_t tiny[2];
    size_t out_len = 0;

    printf("error cases\n");
    /* A zero byte inside the frame is malformed. */
    CHECK(cobs_decode(zero_in_frame, sizeof(zero_in_frame),
                      buf, sizeof(buf), &out_len) == COBS_ERR_MALFORMED);
    /* A group that runs past the end of the frame is malformed. */
    CHECK(cobs_decode(truncated, sizeof(truncated),
                      buf, sizeof(buf), &out_len) == COBS_ERR_MALFORMED);
    CHECK(cobs_decode(bad_second_group, sizeof(bad_second_group),
                      buf, sizeof(buf), &out_len) == COBS_ERR_MALFORMED);
    /* A lone 0x01 code decodes to an empty payload. */
    CHECK(cobs_decode(single_code, sizeof(single_code),
                      buf, sizeof(buf), &out_len) == COBS_OK);
    CHECK(out_len == 0);
    /* Two 0x01 codes decode to a single zero byte. */
    CHECK(cobs_decode(two_codes, sizeof(two_codes),
                      buf, sizeof(buf), &out_len) == COBS_OK);
    CHECK(out_len == 1 && buf[0] == 0);
    /* Destination too small, both directions. */
    CHECK(cobs_encode((const uint8_t *)"hello", 5,
                      tiny, sizeof(tiny), &out_len) == COBS_ERR_OVERFLOW);
    CHECK(cobs_decode((const uint8_t *)"\x05hello", 6,
                      tiny, sizeof(tiny), &out_len) == COBS_ERR_OVERFLOW);
    /* NULL arguments are malformed, not a crash. */
    CHECK(cobs_encode(NULL, 1, buf, sizeof(buf), &out_len)
          == COBS_ERR_MALFORMED);
    CHECK(cobs_decode(NULL, 1, buf, sizeof(buf), &out_len)
          == COBS_ERR_MALFORMED);
    CHECK(cobs_decode((const uint8_t *)"\x01", 1, buf, sizeof(buf), NULL)
          == COBS_ERR_MALFORMED);
}

/* Feed an encoded frame through the stream decoder, optionally in two
 * chunks, and expect exactly one completed frame with this payload. */
static void stream_one_frame(const uint8_t *payload, size_t payload_len,
                             size_t split_at)
{
    uint8_t enc[700];
    uint8_t frame_buf[700];
    uint8_t out[700];
    cobs_stream_t st;
    size_t enc_len = 0, out_len = 0;
    size_t i;
    int frames = 0;
    cobs_status_t status;

    CHECK(cobs_encode(payload, payload_len, enc, sizeof(enc), &enc_len)
          == COBS_OK);
    cobs_stream_init(&st, frame_buf, sizeof(frame_buf), out, sizeof(out));
    for (i = 0; i < enc_len; i++) {
        status = cobs_stream_feed(&st, enc[i], &out_len);
        if (status == COBS_FRAME_READY) {
            frames++;
            CHECK(out_len == payload_len);
            CHECK(memcmp(out, payload, payload_len) == 0);
        } else {
            CHECK(status == COBS_OK);
        }
        /* Splitting delivery mid-frame must not change anything. */
        if (split_at != 0 && i + 1 == split_at)
            CHECK(frames == 0);
    }
    CHECK(frames == 1);
}

static void test_streaming(void)
{
    static const uint8_t p1[] = { 0x11, 0x22, 0x00, 0x33 };
    static const uint8_t p2[] = { 0x00 };
    uint8_t enc[700];
    uint8_t frame_buf[700];
    uint8_t out[700];
    cobs_stream_t st;
    size_t enc_len = 0, out_len = 0;
    size_t i;
    int frames = 0;
    cobs_status_t status;

    printf("streaming decoder\n");
    stream_one_frame(p1, sizeof(p1), 0);
    stream_one_frame(p1, sizeof(p1), 3); /* split mid-frame */
    stream_one_frame(p2, sizeof(p2), 0);
    {   /* empty payload (dummy pointer; see known-vectors note) */
        static const uint8_t p0[1] = { 0 };
        stream_one_frame(p0, 0, 0);
    }

    /* Two frames back to back, byte at a time. */
    cobs_stream_init(&st, frame_buf, sizeof(frame_buf), out, sizeof(out));
    CHECK(cobs_encode(p1, sizeof(p1), enc, sizeof(enc), &enc_len)
          == COBS_OK);
    for (i = 0; i < enc_len; i++) {
        status = cobs_stream_feed(&st, enc[i], &out_len);
        if (status == COBS_FRAME_READY)
            frames++;
        else
            CHECK(status == COBS_OK);
    }
    CHECK(cobs_encode(p2, sizeof(p2), enc, sizeof(enc), &enc_len)
          == COBS_OK);
    for (i = 0; i < enc_len; i++) {
        status = cobs_stream_feed(&st, enc[i], &out_len);
        if (status == COBS_FRAME_READY) {
            frames++;
            CHECK(out_len == sizeof(p2) && out[0] == 0);
        } else {
            CHECK(status == COBS_OK);
        }
    }
    CHECK(frames == 2);

    /* Stray delimiters (line idle) between frames are ignored. */
    cobs_stream_init(&st, frame_buf, sizeof(frame_buf), out, sizeof(out));
    CHECK(cobs_stream_feed(&st, 0x00, &out_len) == COBS_OK);
    CHECK(cobs_stream_feed(&st, 0x00, &out_len) == COBS_OK);
    CHECK(cobs_encode(p1, sizeof(p1), enc, sizeof(enc), &enc_len)
          == COBS_OK);
    frames = 0;
    for (i = 0; i < enc_len; i++) {
        status = cobs_stream_feed(&st, enc[i], &out_len);
        if (status == COBS_FRAME_READY)
            frames++;
    }
    CHECK(frames == 1);

    /* A corrupt frame is reported, then the next good frame still lands. */
    cobs_stream_init(&st, frame_buf, sizeof(frame_buf), out, sizeof(out));
    CHECK(cobs_stream_feed(&st, 0x05, &out_len) == COBS_OK);
    CHECK(cobs_stream_feed(&st, 0x11, &out_len) == COBS_OK);
    CHECK(cobs_stream_feed(&st, 0x00, &out_len) == COBS_ERR_MALFORMED);
    CHECK(cobs_encode(p1, sizeof(p1), enc, sizeof(enc), &enc_len)
          == COBS_OK);
    frames = 0;
    for (i = 0; i < enc_len; i++) {
        status = cobs_stream_feed(&st, enc[i], &out_len);
        if (status == COBS_FRAME_READY)
            frames++;
    }
    CHECK(frames == 1);

    /* A frame that outgrows the buffer errors, then sync recovers. */
    {
        uint8_t small_frame[4];
        uint8_t small_out[700];
        cobs_stream_t st2;
        cobs_stream_init(&st2, small_frame, sizeof(small_frame),
                         small_out, sizeof(small_out));
        CHECK(cobs_encode(p1, sizeof(p1), enc, sizeof(enc), &enc_len)
              == COBS_OK);
        status = COBS_OK;
        for (i = 0; i < enc_len && status == COBS_OK; i++)
            status = cobs_stream_feed(&st2, enc[i], &out_len);
        CHECK(status == COBS_ERR_OVERFLOW);
        /* Same stream, a short frame afterwards still decodes. */
        CHECK(cobs_encode(p2, sizeof(p2), enc, sizeof(enc), &enc_len)
              == COBS_OK);
        frames = 0;
        for (i = 0; i < enc_len; i++) {
            status = cobs_stream_feed(&st2, enc[i], &out_len);
            if (status == COBS_FRAME_READY)
                frames++;
        }
        CHECK(frames == 1);
    }

    /* out_len may be NULL when the caller only needs the signal. */
    cobs_stream_init(&st, frame_buf, sizeof(frame_buf), out, sizeof(out));
    CHECK(cobs_encode(p1, sizeof(p1), enc, sizeof(enc), &enc_len)
          == COBS_OK);
    frames = 0;
    for (i = 0; i < enc_len; i++) {
        status = cobs_stream_feed(&st, enc[i], NULL);
        if (status == COBS_FRAME_READY)
            frames++;
    }
    CHECK(frames == 1);
}

int main(void)
{
    test_known_vectors();
    test_round_trips();
    test_errors();
    test_streaming();

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
