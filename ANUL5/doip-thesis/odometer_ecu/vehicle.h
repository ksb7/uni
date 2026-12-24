// ECU data and logic. No hardware calls, so it can be reused after a move to ESP-IDF.
#pragma once
#include "frame.h"

struct Stored {                 // saved to flash as one block
  uint64_t odoMeters;
  uint64_t tripMeters;
};

constexpr uint64_t ODO_MAX_METERS = 9999999999ULL;
constexpr Stored DEFAULTS = { 53390000ULL, 430200ULL };   // 53390 km, trip 430.2 km

struct Vehicle {
  Stored   stored = DEFAULTS;
  uint32_t speedKmh = 0;        // simulated, 0 after every restart
  uint32_t rangeKm = 30;        // simulated
  int32_t  tempTenths = 275;    // simulated, 27.5 C
  uint32_t distanceRemainder = 0;
  int32_t  clockMsOfDay = -1;   // -1 = not set

  void advance(uint32_t elapsedMs) {
    // 1 metre = 3600 units of (km/h * ms)
    uint64_t units = (uint64_t)speedKmh * elapsedMs + distanceRemainder;
    uint64_t metres = units / 3600;
    distanceRemainder = units % 3600;
    stored.odoMeters += metres;
    if (stored.odoMeters > ODO_MAX_METERS) stored.odoMeters = ODO_MAX_METERS;
    stored.tripMeters = (stored.tripMeters + metres) % 10000000ULL;   // wraps at 10000 km
    if (clockMsOfDay >= 0)
      clockMsOfDay = (int32_t)(((uint64_t)clockMsOfDay + elapsedMs) % 86400000ULL);
  }

  void setClock(int16_t minuteOfDay) { clockMsOfDay = (int32_t)minuteOfDay * 60000; }
  void setClockSeconds(int32_t secondOfDay) { clockMsOfDay = secondOfDay * 1000; }
  void resetTrip() { stored.tripMeters = 0; }

  VehicleData snapshot() const {
    VehicleData d;
    d.minuteOfDay = clockMsOfDay < 0 ? -1 : (int16_t)(clockMsOfDay / 60000);
    d.odoKm = (uint32_t)(stored.odoMeters / 1000);
    d.tripTenths = (uint32_t)(stored.tripMeters / 100);
    d.rangeKm = rangeKm;
    d.tempTenths = tempTenths;
    return d;
  }
};
