// link_pipeline.h : message -> heatshrink -> Ascon-128 -> DATA frame, and back.
//
// A "message" is [type][data...]:
//   MSG_TEXT : data = the characters
//   MSG_IMG1 : data = [width][height][rows of 1-bit pixels, MSB first,
//                       each row padded to a whole byte]
//
// Inside the encrypted part the sender puts one flag byte in front of the body:
//   0x00 = body is the message as-is  (used when compression would not help)
//   0x01 = body is heatshrink-compressed
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "link_frame.h"

#define MSG_TEXT 0x01
#define MSG_IMG1 0x02

typedef struct {
  uint8_t  sender;
  uint32_t boot;
  uint16_t seq;
} DataHdr;

// Build a complete DATA frame (CRC included) in wire[WIRE_MAX].
// Returns the frame length, or 0 if the message is empty / too big.
size_t pipe_build_data(uint8_t *wire, const uint8_t *msg, size_t msgLen,
                       uint8_t sender, uint32_t boot, uint16_t seq);

// Decrypt + authenticate + decompress a DATA frame whose CRC already checked
// out. The frame buffer is decrypted IN PLACE (don't reuse it afterwards).
// Returns the message length, or: -1 malformed, -2 authentication failed,
// -3 decompression failed, -4 unknown flag.
int pipe_open_data(uint8_t *wire, size_t total, uint8_t *msg, size_t msgCap,
                   DataHdr *hdr);
