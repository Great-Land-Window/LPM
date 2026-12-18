// Arduino IDE: uncomment the next line for the passive USB bench console.
// #define LPM_DIAGNOSTICS
// Without LPM_DIAGNOSTICS this is the machine build. See controller/README.md.
#if defined(LPM_BENCH_LASERS) && !defined(LPM_DIAGNOSTICS)
#error "The bench laser check requires LPM_DIAGNOSTICS"
#endif
#include "ClearCore.h"
#include "axis_parameters.h"
#include "pin_definitions.h"
#ifdef LPM_DIAGNOSTICS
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
#else
#include "motion_state.h"
#include "motion_task.h"
#include "spindle_monitor.h"
#include "spindle_bank.h"
#include "torque_monitor.h"
#include "lineal_home_task.h"
#include "startup_task.h"
#include "runtime.h"

ClearCoreRuntime lpmRuntime;

void setup() {
    Serial.begin(baudRate);
    lpmRuntime.initialize();
}
void loop() {
    lpmRuntime.tick(millis());
    // Ethernet/API handling is to be added here without blocking.
}
#endif
