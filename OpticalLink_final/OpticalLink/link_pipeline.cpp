#include <string.h>
#include "link_pipeline.h"
#include "config.h"

extern "C" {
#include "src/heatshrink/heatshrink_encoder.h"
#include "src/heatshrink/heatshrink_decoder.h"
#include "src/ascon/crypto_aead.h"
}

#define FLAG_RAW 0x00
#define FLAG_HS  0x01

static const uint8_t KEY[16] = LINK_KEY_INIT;

// Only one of these is in use at a time, but they are small (~450 B total).
static heatshrink_encoder hse;
static heatshrink_decoder hsd;

// ------------------------------ heatshrink ---------------------------------

// Compress in[0..inLen) into out[0..outCap). False if it doesn't fit.
static bool hs_compress(const uint8_t *in, size_t inLen,
                        uint8_t *out, size_t outCap, size_t *outLen) {
  heatshrink_encoder_reset(&hse);
  size_t sunk = 0, used = 0, n;
  uint8_t scratch;

  // Drain whatever the encoder has ready. Output past outCap = overflow.
  #define DRAIN_ENC()                                                         \
    for (;;) {                                                                \
      HSE_poll_res pr;                                                        \
      if (used < outCap) {                                                    \
        pr = heatshrink_encoder_poll(&hse, out + used, outCap - used, &n);    \
        if (pr < 0) return false;                                             \
        used += n;                                                            \
      } else {                                                                \
        pr = heatshrink_encoder_poll(&hse, &scratch, 1, &n);                  \
        if (pr < 0 || n > 0) return false;                                    \
      }                                                                       \
      if (pr != HSER_POLL_MORE) break;                                        \
    }

  while (sunk < inLen) {
    if (heatshrink_encoder_sink(&hse, (uint8_t *)(in + sunk), inLen - sunk, &n) < 0)
      return false;
    sunk += n;
    DRAIN_ENC();
  }
  while (heatshrink_encoder_finish(&hse) == HSER_FINISH_MORE) {
    DRAIN_ENC();
  }
  *outLen = used;
  return true;
}

static bool hs_decompress(const uint8_t *in, size_t inLen,
                          uint8_t *out, size_t outCap, size_t *outLen) {
  heatshrink_decoder_reset(&hsd);
  size_t sunk = 0, used = 0, n;
  uint8_t scratch;

  #define DRAIN_DEC()                                                         \
    for (;;) {                                                                \
      HSD_poll_res pr;                                                        \
      if (used < outCap) {                                                    \
        pr = heatshrink_decoder_poll(&hsd, out + used, outCap - used, &n);    \
        if (pr < 0) return false;                                             \
        used += n;                                                            \
      } else {                                                                \
        pr = heatshrink_decoder_poll(&hsd, &scratch, 1, &n);                  \
        if (pr < 0 || n > 0) return false;                                    \
      }                                                                       \
      if (pr != HSDR_POLL_MORE) break;                                        \
    }

  while (sunk < inLen) {
    if (heatshrink_decoder_sink(&hsd, (uint8_t *)(in + sunk), inLen - sunk, &n) < 0)
      return false;
    sunk += n;
    DRAIN_DEC();
  }
  while (heatshrink_decoder_finish(&hsd) == HSDR_FINISH_MORE) {
    DRAIN_DEC();
  }
  *outLen = used;
  return true;
}

// -------------------------------- frames -----------------------------------

// Nonce = sender, boot count, sequence number (7 bytes) + 9 zero bytes.
// A given (sender, boot, seq) is never used twice, which is all Ascon needs.
static void makeNonce(const uint8_t *hdr, uint8_t nonce[16]) {
  memset(nonce, 0, 16);
  memcpy(nonce, hdr + 1, 7);
}

size_t pipe_build_data(uint8_t *wire, const uint8_t *msg, size_t msgLen,
                       uint8_t sender, uint32_t boot, uint16_t seq) {
  if (msgLen == 0 || msgLen > MAX_MSG) return 0;

  uint8_t *c = wire + DATA_HDR_LEN;           // flag byte, then body
  size_t cmp = 0, bodyLen;
  if (hs_compress(msg, msgLen, c + 1, MAX_MSG, &cmp) && cmp < msgLen) {
    c[0] = FLAG_HS;
    bodyLen = cmp;
  } else {
    c[0] = FLAG_RAW;                          // tiny/incompressible: send as-is
    memcpy(c + 1, msg, msgLen);
    bodyLen = msgLen;
  }
  size_t mlen = 1 + bodyLen;

  wire[0] = FT_DATA;
  wire[1] = sender;
  wire[2] = (uint8_t)(boot);       wire[3] = (uint8_t)(boot >> 8);
  wire[4] = (uint8_t)(boot >> 16); wire[5] = (uint8_t)(boot >> 24);
  wire[6] = (uint8_t)(seq);        wire[7] = (uint8_t)(seq >> 8);

  uint8_t nonce[16];
  makeNonce(wire, nonce);

  unsigned long long clen = 0;
  // In place: the reference code reads each block before it writes it.
  // The header (type..seq) is authenticated as associated data.
  if (crypto_aead_encrypt(c, &clen, c, mlen, wire, 8, NULL, nonce, KEY) != 0 ||
      clen != mlen + TAG_LEN) return 0;

  wire[8] = (uint8_t)(clen & 0xFF);
  wire[9] = (uint8_t)(clen >> 8);
  return frame_seal(wire, DATA_HDR_LEN + (size_t)clen);
}

int pipe_open_data(uint8_t *wire, size_t total, uint8_t *msg, size_t msgCap,
                   DataHdr *hdr) {
  if (total < (size_t)(DATA_HDR_LEN + 1 + TAG_LEN + 2) || wire[0] != FT_DATA) return -1;
  size_t clen = (size_t)wire[8] | ((size_t)wire[9] << 8);
  if (clen < 1 + TAG_LEN || clen > 1 + MAX_MSG + TAG_LEN ||
      total > WIRE_MAX || clen != total - DATA_HDR_LEN - 2) return -1;

  uint8_t nonce[16];
  makeNonce(wire, nonce);

  uint8_t *c = wire + DATA_HDR_LEN;
  unsigned long long mlen = 0;
  if (crypto_aead_decrypt(c, &mlen, NULL, c, clen, wire, 8, nonce, KEY) != 0) return -2;
  if (mlen < 1 || mlen > 1 + MAX_MSG || mlen != clen - TAG_LEN) return -1;

  size_t n = 0;
  if (c[0] == FLAG_RAW) {
    n = (size_t)mlen - 1;
    if (n > msgCap) return -3;
    memcpy(msg, c + 1, n);
  } else if (c[0] == FLAG_HS) {
    if (!hs_decompress(c + 1, (size_t)mlen - 1, msg, msgCap, &n)) return -3;
  } else {
    return -4;
  }
  if (n == 0) return -1;

  hdr->sender = wire[1];
  hdr->boot = (uint32_t)wire[2] | ((uint32_t)wire[3] << 8) |
              ((uint32_t)wire[4] << 16) | ((uint32_t)wire[5] << 24);
  hdr->seq = (uint16_t)(wire[6] | ((uint16_t)wire[7] << 8));
  return (int)n;
}
