// link_frame.h : what goes on the wire, plus CRC-16.
//
//  DATA : [D1][sender][boot x4][seq x2][clen x2][ciphertext+tag (clen)][crc x2]
//  ECHO : [E2][sender][seq x2][crc of the DATA frame x2][crc x2]
//  CONF : [C3][sender][seq x2][crc x2]
//
// All multi-byte numbers are little-endian. The trailing crc covers every
// byte of the frame before it.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define FT_DATA 0xD1
#define FT_ECHO 0xE2
#define FT_CONF 0xC3

#define DATA_HDR_LEN 10
#define TAG_LEN      16
#define MAX_MSG      260                       // largest message before compression
#define WIRE_MAX     (DATA_HDR_LEN + 1 + MAX_MSG + TAG_LEN + 2)
#define CTL_MAX      8

typedef bool (*ByteReader)(uint8_t *out);

uint16_t crc16(const uint8_t *d, size_t n);                       // CCITT-FALSE
size_t   frame_seal(uint8_t *f, size_t bodyLen);                  // append CRC, return total
bool     frame_ok(const uint8_t *f, size_t total);
uint16_t frame_crc_field(const uint8_t *f, size_t total);

// Read one whole frame (type decides the length). Returns its total length,
// or a negative number: -1 timeout, -2 too long, -3 unknown type, -4 bad CRC.
int      frame_read(ByteReader rd, uint8_t *buf, size_t cap);

size_t   frame_make_echo(uint8_t *f, uint8_t sender, uint16_t seq, uint16_t dataCrc);
size_t   frame_make_conf(uint8_t *f, uint8_t sender, uint16_t seq);
