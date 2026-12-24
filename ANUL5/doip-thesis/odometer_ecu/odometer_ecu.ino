// Odometer ECU: WT32-ETH01. Stores the vehicle data and sends it to the display.
#include <Preferences.h>
#include "vehicle.h"

#define LAB_CONSOLE 1          // 1 = accept lab commands over USB serial

constexpr int LINK_TX_PIN = 17;              // labelled TXD on the board (not TXD0)
constexpr uint32_t SEND_PERIOD_MS = 1000;
constexpr uint32_t SAVE_PERIOD_MS = 60000;
constexpr uint64_t SAVE_DISTANCE_M = 1000;

HardwareSerial displayLink(2);
Preferences prefs;
Vehicle car;
Stored lastSaved;
uint32_t lastTickMs, lastSendMs, lastSaveMs;
bool storageOk = false;

void save() {
  lastSaveMs = millis();
  if (!storageOk) return;
  if (prefs.putBytes("data", &car.stored, sizeof(Stored)) == sizeof(Stored))
    lastSaved = car.stored;
  else
    Serial.println("ERROR: save failed");
}

void load() {
  storageOk = prefs.begin("odo", false);
  if (!storageOk) { Serial.println("ERROR: storage unavailable"); return; }
  if (!prefs.isKey("data")) { save(); return; }               // first start
  Stored s;
  if (prefs.getBytes("data", &s, sizeof s) == sizeof s) {
    car.stored = lastSaved = s;
  } else {
    storageOk = false;                       // do not overwrite unreadable data
    Serial.println("ERROR: stored data unreadable, showing defaults");
  }
}

void saveIfDue() {
  bool changed = car.stored.odoMeters != lastSaved.odoMeters ||
                 car.stored.tripMeters != lastSaved.tripMeters;
  if (!changed) return;
  if (car.stored.odoMeters - lastSaved.odoMeters >= SAVE_DISTANCE_M ||
      millis() - lastSaveMs >= SAVE_PERIOD_MS)
    save();
}

#if LAB_CONSOLE
void printHelp() {
  Serial.println("time HH:MM[:SS] | speed 0-250 | range 0-9999 | temp -500..1000 (0.1 C)");
  Serial.println("trip reset | status | lab reset");
}

// Accepts HH:MM or HH:MM:SS; returns seconds of day or -1
int32_t parseTimeOfDay(const char *s) {
  int16_t hm = parseClock(s);
  if (strlen(s) == 5) return hm < 0 ? -1 : (int32_t)hm * 60;
  if (strlen(s) == 8 && s[5] == ':' && s[6] >= '0' && s[6] <= '5' &&
      s[7] >= '0' && s[7] <= '9') {
    char hhmm[6]; memcpy(hhmm, s, 5); hhmm[5] = '\0';
    hm = parseClock(hhmm);
    return hm < 0 ? -1 : (int32_t)hm * 60 + (s[6] - '0') * 10 + (s[7] - '0');
  }
  return -1;
}

void handleCommand(const char *cmd) {
  long v;
  if (!strncmp(cmd, "time ", 5) && parseTimeOfDay(cmd + 5) >= 0) {
    car.setClockSeconds(parseTimeOfDay(cmd + 5));
  } else if (!strncmp(cmd, "speed ", 6) && parseNumber(cmd + 6, 0, 250, v)) {
    car.speedKmh = v;
    if (v == 0) save();                      // save when the simulated car stops
  } else if (!strncmp(cmd, "range ", 6) && parseNumber(cmd + 6, 0, 9999, v)) {
    car.rangeKm = v;
  } else if (!strncmp(cmd, "temp ", 5) && parseNumber(cmd + 5, -500, 1000, v)) {
    car.tempTenths = v;
  } else if (!strcmp(cmd, "trip reset")) {
    car.resetTrip(); save();
  } else if (!strcmp(cmd, "lab reset")) {    // restores the demo start values
    car.stored = DEFAULTS; car.distanceRemainder = 0; car.speedKmh = 0; save();
  } else if (strcmp(cmd, "status")) {
    printHelp(); return;
  }
  char frame[FRAME_MAX];
  buildFrame(car.snapshot(), frame);
  Serial.printf("OK  %s\n", frame);
}

void pollConsole() {
  static char buf[32];
  static size_t len = 0;
  static bool overflow = false;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      buf[len] = '\0';
      if (overflow) printHelp();
      else if (len) handleCommand(buf);
      len = 0; overflow = false;
    } else if (len < sizeof(buf) - 1) buf[len++] = c;
    else overflow = true;
  }
}
#endif

void setup() {
  Serial.begin(115200);
  displayLink.begin(115200, SERIAL_8N1, -1, LINK_TX_PIN);   // transmit only
  load();
  lastTickMs = lastSendMs = lastSaveMs = millis();
#if LAB_CONSOLE
  printHelp();
#endif
}

void loop() {
  uint32_t now = millis();
  car.advance(now - lastTickMs);
  lastTickMs = now;

#if LAB_CONSOLE
  pollConsole();
#endif
  saveIfDue();

  if (now - lastSendMs >= SEND_PERIOD_MS) {
    lastSendMs = now;
    char frame[FRAME_MAX];
    buildFrame(car.snapshot(), frame);
    displayLink.print(frame);
    displayLink.print('\n');
  }
  delay(5);
}
