#include "cobs.h"

cobs_status_t cobs_encode(const uint8_t *src, size_t src_len,
                          uint8_t *dst, size_t dst_cap, size_t *out_len)
{
    size_t read_idx = 0;   /* next source byte to consume */
    size_t write_idx = 1;  /* next destination byte to fill */
    size_t code_idx = 0;   /* where the current code byte lives */
    uint8_t code = 1;

    if (!src || !dst || !out_len)
        return COBS_ERR_MALFORMED;
    if (dst_cap < COBS_ENCODE_BOUND(src_len))
        return COBS_ERR_OVERFLOW;

    while (read_idx < src_len) {
        if (src[read_idx] == 0) {
            /* End the current run: store its length, start a new one. */
            dst[code_idx] = code;
            code = 1;
            code_idx = write_idx++;
            read_idx++;
        } else {
            dst[write_idx++] = src[read_idx++];
            if (++code == 0xFF) {
                /*
                 * A full 254-byte run: store the code and start a new
                 * run. No implicit zero follows a 0xFF code byte.
                 */
                dst[code_idx] = code;
                code = 1;
                code_idx = write_idx++;
            }
        }
    }

    dst[code_idx] = code;
    dst[write_idx++] = 0x00; /* frame delimiter */
    *out_len = write_idx;
    return COBS_OK;
}

void cobs_stream_init(cobs_stream_t *s, uint8_t *frame_buf, size_t frame_cap,
                      uint8_t *payload_buf, size_t payload_cap)
{
    s->frame = frame_buf;
    s->frame_cap = frame_cap;
    s->frame_len = 0;
    s->payload = payload_buf;
    s->payload_cap = payload_cap;
}

cobs_status_t cobs_stream_feed(cobs_stream_t *s, uint8_t byte,
                               size_t *out_len)
{
    size_t dummy; /* let callers pass NULL when they only need the signal */
    cobs_status_t status;

    if (!s || !s->frame || !s->payload)
        return COBS_ERR_MALFORMED;
    if (!out_len)
        out_len = &dummy;

    if (byte != 0) {
        /* Still inside a frame: collect the byte. */
        if (s->frame_len >= s->frame_cap) {
            /* Frame outgrew the buffer: drop it and resync. */
            s->frame_len = 0;
            return COBS_ERR_OVERFLOW;
        }
        s->frame[s->frame_len++] = byte;
        return COBS_OK;
    }

    /* Delimiter. Nothing before it means line idle, not a frame. */
    if (s->frame_len == 0)
        return COBS_OK;

    status = cobs_decode(s->frame, s->frame_len,
                         s->payload, s->payload_cap, out_len);
    s->frame_len = 0; /* next frame starts clean either way */
    if (status != COBS_OK)
        return status;
    return COBS_FRAME_READY;
}

cobs_status_t cobs_decode(const uint8_t *src, size_t src_len,
                          uint8_t *dst, size_t dst_cap, size_t *out_len)
{
    size_t read_idx = 0;
    size_t write_idx = 0;

    if (!src || !dst || !out_len)
        return COBS_ERR_MALFORMED;

    while (read_idx < src_len) {
        uint8_t code = src[read_idx];

        if (code == 0)
            return COBS_ERR_MALFORMED; /* zero byte inside a frame */
        if (read_idx + code > src_len)
            return COBS_ERR_MALFORMED; /* group runs past the frame end */
        if (write_idx + (size_t)(code - 1) > dst_cap)
            return COBS_ERR_OVERFLOW;

        read_idx++;
        for (uint8_t i = 1; i < code; i++)
            dst[write_idx++] = src[read_idx++];

        /*
         * A code byte < 0xFF implies a zero byte in the original payload,
         * unless it was the frame's final code byte.
         */
        if (code < 0xFF && read_idx < src_len) {
            if (write_idx >= dst_cap)
                return COBS_ERR_OVERFLOW;
            dst[write_idx++] = 0;
        }
    }

    *out_len = write_idx;
    return COBS_OK;
}
