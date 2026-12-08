# cobs-codec

Consistent Overhead Byte Stuffing (COBS) for packet framing, in C11.
Pure, reentrant, allocation-free — no malloc anywhere, no static state,
so it is safe to call from an ISR or a bare-metal main loop.

I wrote this for the framing problem on serial links: you have a stream
of bytes and need to know where one packet ends and the next begins.
COBS transforms any payload into a form with no zero bytes, so `0x00`
becomes an unambiguous packet delimiter. Worst-case overhead is 1 byte
per 254 payload bytes plus one code byte — far better behaved than
escape-based stuffing (PPP/HDLC), whose overhead is data-dependent
and unbounded in the pathological case.

## Wire format

`cobs_encode()` produces:

```
[code][non-zero bytes...][code][non-zero bytes...]... 0x00
```

Each code byte `n` means "the next `n-1` bytes are literal data". A
zero byte in the original payload is implied by a code byte `< 0xFF`
that is not the frame's last. The trailing `0x00` is the frame
delimiter (framing, not part of COBS proper). Decode with
`cobs_decode()` on the frame *without* the delimiter.

## API

```c
#include "cobs.h"

/* One-shot encode/decode. Size the destination with
 * COBS_ENCODE_BOUND(payload_len). */
cobs_status_t cobs_encode(const uint8_t *src, size_t src_len,
                          uint8_t *dst, size_t dst_cap, size_t *out_len);
cobs_status_t cobs_decode(const uint8_t *src, size_t src_len,
                          uint8_t *dst, size_t dst_cap, size_t *out_len);
```

For byte streams that arrive in arbitrary chunks (UART RX, DMA
buffers), use the streaming decoder instead of buffering whole
frames yourself:

```c
cobs_stream_t st;
uint8_t frame[COBS_ENCODE_BOUND(MAX_PAYLOAD)];
uint8_t payload[MAX_PAYLOAD];

cobs_stream_init(&st, frame, sizeof(frame), payload, sizeof(payload));

/* feed bytes as they arrive */
cobs_status_t s = cobs_stream_feed(&st, byte, &len);
if (s == COBS_FRAME_READY) {
    /* payload[0..len] is one complete decoded frame */
}
```

The stream resets itself after a corrupt frame, so one bad frame
cannot wedge the link, and stray delimiters (line idle) are ignored.

## Build and test

```sh
make          # builds libcobs.a
make test     # unit tests, plain and under ASan/UBSan
make fuzz     # deterministic fuzzer (fixed seed), under ASan/UBSan
make clean
```

## Layout

```
src/cobs.c  src/cobs.h    the codec (encode, decode, streaming decoder)
tests/test_cobs.c         known vectors, round trips, error cases, streaming
tests/fuzz_cobs.c         deterministic round-trip / decoder fuzz
```

## License

MIT — see `LICENSE`.
