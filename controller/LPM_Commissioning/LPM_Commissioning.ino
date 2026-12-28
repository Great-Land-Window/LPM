// Start with INPUTS. Select only one bank after the isolation and wiring
// checks in docs/commissioning-usb.md. No machine or Ethernet runtime.
#include "ClearCore.h"
#include "axis_parameters.h"
#include "pin_definitions.h"
#include "commissioning.h"

constexpr CommissionBank selectedBank = CommissionBank::INPUTS;
Commissioning station(selectedBank);
DiagnosticConsole console;

void setup() {
    Serial.begin(baudRate);
    station.begin();
}
void loop() {
    const uint32_t now = millis();
    station.tick(now, bool(Serial));
    console.service(Serial, station, now);
}
