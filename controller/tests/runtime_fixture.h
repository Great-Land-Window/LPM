#pragma once
#include "fakes/ClearCore.h"

uint32_t fakeMs = 0, fakeUs = 0;
int fakePins[64] = {}, fakeAnalog[64] = {};
InputManager InputMgr;
Input ConnectorA9(CLEARCORE_PIN_A9), ConnectorA10(CLEARCORE_PIN_A10);
Input ConnectorA11(CLEARCORE_PIN_A11), ConnectorA12(CLEARCORE_PIN_A12);
MotorDriver ConnectorM0, ConnectorM1, ConnectorM2;
MotorManager MotorMgr;
ComPort ConnectorCOM0;
CCIOManager CcioMgr;
SerialFake Serial;

#include "../LPM/axis_parameters.h"
#include "../LPM/pin_definitions.h"
#include "../LPM/motion_task.h"
#include "../LPM/runtime.h"

ClearCoreRuntime lpmRuntime;

static bool simulateLasers = true;
static void advance(uint32_t delta = 10) {
    fakeMs += delta;
    fakeUs += delta * 1000;
    if (simulateLasers && lpmRuntime.startupStatus() == StartupResult::Running) {
        fakePins[beam1Pin] = !fakePins[laser1Pin];
        fakePins[beam2Pin] = !fakePins[laser2Pin];
        fakePins[beam3Pin] = !fakePins[laser3Pin];
    }
    CcioMgr.tick();
    lpmRuntime.tick(fakeMs);
}

static void initializeFake() {
    fakePins[EstopPin] = HIGH;
    // Synthetic mixed polarities. S1 and S2 fault when grounded, S3 is opposite.
    fakePins[spindle1AlarmPin] = fakePins[spindle2AlarmPin] = LOW;
    fakePins[spindle3AlarmPin] = HIGH;
    fakeAnalog[manifoldPressurePin] = 5000;
    fakeAnalog[spindle2RPMPin] = 5000;
    lpmRuntime.initialize();
}

static RuntimeConfig fixture() {
    RuntimeConfig c = initialRuntimeConfig();
    CHECK(c.axisMaxVelocityUmPerSecond[0] == 1500000 && !c.verified && !c.clamps.verified);
    CHECK(!c.clamps.timedValvesVerified && !c.clamps.energizedDownVerified);
    CHECK(c.clamps.linealDirection == 1 && c.clamps.leadingAtBeam1Um == -308000);
    CHECK(c.clamps.leadingAtBeam3Um == 37000 && c.clamps.trailingAtBeam2Um == 37000);
    const int expectedWheelX[] = {-265000, -75000, 55000, 245000};
    for (int i = 0; i < 4; ++i) {
        CHECK(c.clamps.wheels[i].xUm == expectedWheelX[i]);
        CHECK(c.clamps.wheels[i].responseTimeMs == 100);
    }
    CHECK(c.fullScaleCurrentUa == 20000 && c.tools[0].fullScaleRpm == 12000 &&
          c.tools[1].fullScaleRpm == 24000 && c.tools[2].fullScaleRpm == 12000);
    c.verified = true;
    // Synthetic layout. The fake motor advances 7040 counts from beam 1 to 3.
    c.clamps = ClampConfig{true, true, true, 1,
        {{-165000,10,1000,1000}, {-132000,10,1000,1000},
         {-115000,10,1000,1000}, {-70000,10,1000,1000}},
        {{LinealProfile::Mullion, LinealEnd::LowerX, 0, {}, true},
         {LinealProfile::Mullion, LinealEnd::UpperX, 0, {}, true}},
        LinealProfile::Mullion, {true,0}, {true,0}, 300000,
        -190389, 72939, -99998, -50000, 100, 12, 2, -190389, 200000, 800000};
    c.fullScaleCurrentUa = 20000;
    c.maxFeedUmPerSecond = 10000;
    c.zClearanceUm = -5000; c.zClearanceVerified = true;
    c.loadingTimeoutMs = 60000;
    c.motionTimeoutMs = 30000;
    CHECK(c.minimumPressureMv == 4500);
    for (int i = 0; i < 3; ++i) {
        c.minPositionUm[i] = -200000;
        c.maxPositionUm[i] = i == 0 ? 260020 : 200000;
        c.countsPerMm[i] = i == 0 ? 26.7346886 : 160.0;
        c.axisMaxVelocityUmPerSecond[i] = i == 0 ? 897711 : 150000;
        c.axisMaxAccelerationUmPerSecond2[i] = i == 0 ? 3740459 : 625000;
        c.axisEStopDecelerationUmPerSecond2[i] = i == 0 ? 3740459 : 625000;
        c.torque[i] = TorqueLimits{-50, 50, 200};
        c.drillTorque[i] = c.torque[i];
        c.maxJogUmPerSecond[i] = 10000;
        c.tools[i] = RuntimeToolConfig{0, 0, 0, i == 1 ? 24000u : 12000u, true,
            i == 2 ? AlarmLevel::FaultLow : AlarmLevel::FaultHigh,
            0, 1, 10000, 10, 5000, 500, 1000, 100, true, {}};
    }
    c.startup = StartupConfig{5938, 45119, -5000, 30000};
    c.home = LinealHomeConfig{299237, 375, 37405, -1122, 261832,
                              200002, 598474, 74810, 3741, 265273, 30000};
    c.eject = EjectConfig{299237, 37405, 10000, 0};
    return c;
}
