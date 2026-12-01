#include "link_frame.h"

uint16_t crc16(const uint8_t *d, size_t n) {
  uint16_t crc = 0xFFFF;
  while (n--) {
    crc ^= (uint16_t)(*d++) << 8;
    for (uint8_t i = 0; i < 8; i++)
      crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

size_t frame_seal(uint8_t *f, size_t bodyLen) {
  uint16_t c = crc16(f, bodyLen);
  f[bodyLen]     = (uint8_t)(c & 0xFF);
  f[bodyLen + 1] = (uint8_t)(c >> 8);
  return bodyLen + 2;
}

uint16_t frame_crc_field(const uint8_t *f, size_t total) {
  return (uint16_t)(f[total - 2] | ((uint16_t)f[total - 1] << 8));
}

bool frame_ok(const uint8_t *f, size_t total) {
  if (total < 3) return false;
  return crc16(f, total - 2) == frame_crc_field(f, total);
}

static bool readN(ByteReader rd, uint8_t *p, size_t n) {
  while (n--) if (!rd(p++)) return false;
  return true;
}

int frame_read(ByteReader rd, uint8_t *buf, size_t cap) {
  if (cap < 1) return -2;
  if (!rd(&buf[0])) return -1;
  size_t total;
  switch (buf[0]) {
    case FT_DATA: {
      if (cap < DATA_HDR_LEN + 2) return -2;
      if (!readN(rd, buf + 1, DATA_HDR_LEN - 1)) return -1;
      size_t clen = (size_t)buf[8] | ((size_t)buf[9] << 8);
      if (clen < 1 + TAG_LEN || clen > 1 + MAX_MSG + TAG_LEN ||
          clen > cap - DATA_HDR_LEN - 2) return -2;
      total = DATA_HDR_LEN + clen + 2;
      if (total > cap) return -2;
      if (!readN(rd, buf + DATA_HDR_LEN, total - DATA_HDR_LEN)) return -1;
      break;
    }
    case FT_ECHO: total = 8; if (cap < total) return -2; if (!readN(rd, buf + 1, total - 1)) return -1; break;
    case FT_CONF: total = 6; if (cap < total) return -2; if (!readN(rd, buf + 1, total - 1)) return -1; break;
    default: return -3;
  }
  return frame_ok(buf, total) ? (int)total : -4;
}

size_t frame_make_echo(uint8_t *f, uint8_t sender, uint16_t seq, uint16_t dataCrc) {
  f[0] = FT_ECHO; f[1] = sender;
  f[2] = (uint8_t)(seq & 0xFF);     f[3] = (uint8_t)(seq >> 8);
  f[4] = (uint8_t)(dataCrc & 0xFF); f[5] = (uint8_t)(dataCrc >> 8);
  return frame_seal(f, 6);
}

size_t frame_make_conf(uint8_t *f, uint8_t sender, uint16_t seq) {
  f[0] = FT_CONF; f[1] = sender;
  f[2] = (uint8_t)(seq & 0xFF); f[3] = (uint8_t)(seq >> 8);
  return frame_seal(f, 4);
}
