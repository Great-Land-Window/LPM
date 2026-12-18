// Standalone Arduino IDE bench sketch. No motion runtime or emitter test.
#ifdef LPM_BENCH_LASERS
#error "Laser testing is unavailable in the passive sketch"
#endif
#include "ClearCore.h"
#include "axis_parameters.h"
#include "pin_definitions.h"
#include "bench_diagnostics.h"
BenchDiagnostics bench;
DiagnosticConsole console;
void setup() {
    Serial.begin(baudRate);
    bench.begin();
}
void loop() {
    const uint32_t now = millis();
    bench.tick(now);
    console.service(Serial, bench, now);
}
