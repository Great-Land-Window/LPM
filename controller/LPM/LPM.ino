// Arduino IDE: uncomment the next line for the passive USB bench console.
// #define LPM_DIAGNOSTICS
// Without LPM_DIAGNOSTICS this is the machine build. See controller/README.md.
#if defined(LPM_BENCH_LASERS) && !defined(LPM_DIAGNOSTICS)
#error "The bench laser check requires LPM_DIAGNOSTICS"
#endif
#include "ClearCore.h"
#include "axis_parameters.h"
#include "pin_definitions.h"
#if defined(LPM_ETHERNET_COMMISSIONING) && defined(LPM_DIAGNOSTICS)
#error "Choose either Ethernet commissioning or passive USB diagnostics"
#endif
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

#include "machine_ethernet.h"
ClearCoreRuntime lpmRuntime;
// No local calibration approval policy installed. Network transfers remain motion-locked.
MachineEthernet hmi(lpmRuntime);
#ifdef LPM_ETHERNET_COMMISSIONING
#include "commissioning_monitor.h"
CommissioningMonitor monitor(lpmRuntime);
DiagnosticConsole console;
#endif

void setup() {
    Serial.begin(baudRate);
    lpmRuntime.initialize();
    hmi.begin();
}
void loop() {
    const uint32_t now = millis();
    lpmRuntime.tick(now);
    hmi.service(now);
#ifdef LPM_ETHERNET_COMMISSIONING
    console.service(Serial, monitor, now);
#endif
}
#endif
