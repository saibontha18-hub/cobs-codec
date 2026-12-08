#ifndef COBS_H
#define COBS_H

#include <stddef.h>
#include <stdint.h>

/*
 * Consistent Overhead Byte Stuffing (COBS) for packet framing.
 *
 * COBS transforms an arbitrary payload into a form that contains no zero
 * bytes, so 0x00 can be used unambiguously as a packet delimiter on a
 * serial link. Worst-case overhead is 1 byte per 254 payload bytes plus
 * one code byte — far better behaved than escape-based stuffing (e.g.
 * PPP/HDLC), whose overhead is data-dependent and unbounded in the
 * pathological case.
 *
 * Wire format produced by cobs_encode():
 *   [code][non-zero bytes...][code][non-zero bytes...]... 0x00
 * Each code byte n means "the next n-1 bytes are literal data"; a zero
 * byte in the original payload is implied by a code byte < 0xFF that is
 * not followed by 0xFF's worth of data. The trailing 0x00 is the frame
 * delimiter (it is framing, not part of COBS proper).
 *
 * All functions are pure, reentrant, allocation-free, and ISR-safe
 * (no static state, no libc I/O).
 */

/* Status codes returned by the codec. */
typedef enum {
    COBS_OK = 0,
    COBS_FRAME_READY = 1, /* feed() decoded a complete frame */
    COBS_ERR_MALFORMED = -1,  /* input violates the COBS encoding */
    COBS_ERR_OVERFLOW  = -2,  /* destination buffer too small */
} cobs_status_t;

/*
 * Worst-case encoded length for a payload of n bytes, INCLUDING the
 * trailing 0x00 delimiter. Size your destination buffer with this.
 */
#define COBS_ENCODE_BOUND(n) ((n) + (n) / 254 + 2)

/*
 * Encode `src_len` bytes into `dst`. On success sets `*out_len` to the
 * encoded length INCLUDING the trailing 0x00 delimiter.
 * Returns COBS_OK, or COBS_ERR_OVERFLOW if dst_cap is too small
 * (use COBS_ENCODE_BOUND(src_len)).
 */
cobs_status_t cobs_encode(const uint8_t *src, size_t src_len,
                          uint8_t *dst, size_t dst_cap, size_t *out_len);

/*
 * Decode one COBS frame (`src_len` bytes, WITHOUT the trailing delimiter)
 * into `dst`. On success sets `*out_len` to the decoded payload length.
 * Returns COBS_OK, COBS_ERR_MALFORMED (bad code byte, truncated group, or
 * a zero byte inside the frame), or COBS_ERR_OVERFLOW.
 */
cobs_status_t cobs_decode(const uint8_t *src, size_t src_len,
                          uint8_t *dst, size_t dst_cap, size_t *out_len);

/*
 * Streaming decoder: feed a byte stream in whatever chunks arrive
 * (UART RX interrupts, DMA buffers, socket reads) and get whole
 * frames back. State lives in the struct — no statics, no malloc —
 * so one stream per link is cheap, and each stream is safe to feed
 * from a single context (ISR or task, not both at once).
 *
 * The caller owns two buffers: `frame` holds the raw encoded frame
 * being assembled (delimiter excluded), `payload` receives the
 * decoded output when a frame completes. Size the frame buffer
 * with COBS_ENCODE_BOUND(max_payload) and the payload buffer with
 * max_payload.
 */
typedef struct {
    uint8_t *frame;
    size_t frame_cap;
    size_t frame_len;   /* encoded bytes collected for the current frame */
    uint8_t *payload;
    size_t payload_cap;
} cobs_stream_t;

/* Point the stream at its caller-owned buffers and start clean. */
void cobs_stream_init(cobs_stream_t *s, uint8_t *frame_buf, size_t frame_cap,
                      uint8_t *payload_buf, size_t payload_cap);

/*
 * Feed one byte. Returns COBS_OK while a frame is still arriving,
 * COBS_FRAME_READY when the byte was a delimiter that completed a
 * frame (decoded payload is in s->payload, length in *out_len —
 * pass NULL for out_len if you only need the signal), or
 * COBS_ERR_MALFORMED / COBS_ERR_OVERFLOW if the frame was bad or
 * outgrew the buffers. After an error the stream resets itself to
 * the start of the next frame, so one corrupt frame cannot wedge
 * the link. A delimiter with nothing before it (line idle) is
 * ignored, not an error.
 */
cobs_status_t cobs_stream_feed(cobs_stream_t *s, uint8_t byte,
                               size_t *out_len);

#endif /* COBS_H */
