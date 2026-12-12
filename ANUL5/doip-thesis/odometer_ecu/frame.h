// Shared by both boards: keep the two copies identical.
// Frame: D,<HH:MM or --:-->,<odo km>,<trip 0.1 km>,<range km>,<temp 0.1 C>,<CRC8 hex>\n
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr size_t FRAME_MAX = 64;

struct VehicleData {
  int16_t  minuteOfDay;   // 0..1439, or -1 if the clock is not set
  uint32_t odoKm;         // 0..9999999
  uint32_t tripTenths;    // 0..99999
  uint32_t rangeKm;       // 0..9999
  int32_t  tempTenths;    // -500..1000
};

// CRC-8, polynomial 0x07, initial value 0x00
inline uint8_t crc8(const char *data, size_t len) {
  uint8_t crc = 0;
  while (len--) {
    crc ^= (uint8_t)*data++;
    for (int i = 0; i < 8; i++)
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
  }
  return crc;
}

inline void formatClock(int16_t minuteOfDay, char out[6]) {
  if (minuteOfDay < 0 || minuteOfDay > 1439) { strcpy(out, "--:--"); return; }
  unsigned h = (unsigned)minuteOfDay / 60, m = (unsigned)minuteOfDay % 60;
  out[0] = '0' + h / 10; out[1] = '0' + h % 10; out[2] = ':';
  out[3] = '0' + m / 10; out[4] = '0' + m % 10; out[5] = '\0';
}

// Parses "HH:MM"; returns -1 if invalid
inline int16_t parseClock(const char *s) {
  auto digit = [](char c) { return c >= '0' && c <= '9'; };
  if (strlen(s) != 5 || !digit(s[0]) || !digit(s[1]) || s[2] != ':' ||
      !digit(s[3]) || !digit(s[4])) return -1;
  int h = (s[0] - '0') * 10 + (s[1] - '0');
  int m = (s[3] - '0') * 10 + (s[4] - '0');
  return (h < 24 && m < 60) ? (int16_t)(h * 60 + m) : -1;
}

// Strict integer parser: optional '-', 1..7 digits, nothing else
inline bool parseNumber(const char *s, long lo, long hi, long &out) {
  const char *p = (*s == '-') ? s + 1 : s;
  size_t n = strlen(p);
  if (n == 0 || n > 7 || strspn(p, "0123456789") != n) return false;
  long v = strtol(s, nullptr, 10);
  if (v < lo || v > hi) return false;
  out = v;
  return true;
}

inline void buildFrame(const VehicleData &d, char out[FRAME_MAX]) {
  char clock[6];
  formatClock(d.minuteOfDay, clock);
  int n = snprintf(out, FRAME_MAX, "D,%s,%lu,%lu,%lu,%ld", clock,
                   (unsigned long)d.odoKm, (unsigned long)d.tripTenths,
                   (unsigned long)d.rangeKm, (long)d.tempTenths);
  snprintf(out + n, FRAME_MAX - n, ",%02X", crc8(out, n));
}

// 'line' has no trailing newline. 'out' changes only if the whole frame is valid.
inline bool parseFrame(const char *line, VehicleData &out) {
  if (strlen(line) >= FRAME_MAX) return false;
  char copy[FRAME_MAX];
  strcpy(copy, line);

  char *last = strrchr(copy, ',');
  if (!last) return false;
  char expected[3];
  snprintf(expected, sizeof expected, "%02X", crc8(copy, (size_t)(last - copy)));
  if (strcmp(last + 1, expected) != 0) return false;
  *last = '\0';

  char *field[6];
  int count = 0;
  char *p = copy;
  while (p) {
    if (count == 6) return false;
    field[count++] = p;
    p = strchr(p, ',');
    if (p) *p++ = '\0';
  }
  if (count != 6 || strcmp(field[0], "D") != 0) return false;

  VehicleData d;
  d.minuteOfDay = parseClock(field[1]);
  if (d.minuteOfDay < 0 && strcmp(field[1], "--:--") != 0) return false;
  long odo, trip, range, temp;
  if (!parseNumber(field[2], 0, 9999999, odo) || !parseNumber(field[3], 0, 99999, trip) ||
      !parseNumber(field[4], 0, 9999, range) || !parseNumber(field[5], -500, 1000, temp))
    return false;
  d.odoKm = odo; d.tripTenths = trip; d.rangeKm = range; d.tempTenths = temp;
  out = d;
  return true;
}
