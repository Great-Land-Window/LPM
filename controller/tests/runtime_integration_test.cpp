#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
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

static void advance(uint32_t delta = 10) {
    fakeMs += delta;
    fakeUs += delta * 1000;
    lpmRuntime.tick(fakeMs);
}

static void findForwardEnd(bool measure = false, bool shortPiece = false) {
    bool fine = false;
    fakePins[beam1Pin] = fakePins[beam2Pin] = fakePins[beam3Pin] = LOW;
    const int32_t initialX = ConnectorM0.pos;
    CHECK(lpmRuntime.requestHome(HomeEnd::Forward, fakeMs));
    for (int i = 0; i < 3000 && lpmRuntime.homeStatus() == HomeResult::Running; ++i) {
        const int32_t v = ConnectorM0.velocity;
        if (measure && fine && v == 8000) {
            int64_t a,b;
            CHECK(!lpmRuntime.linealEndsUm(a,b) && !lpmRuntime.linealReferenceValid());
            ConnectorM0.pos += 80;
            if (ConnectorM0.pos >= 2930) {
                ConnectorM0.pos = 2930;
                fakePins[beam1Pin] = LOW;
            }
        } else if (v == 8000) {
            if (fakePins[beam1Pin]) ConnectorM0.pos += 80;
            fakePins[beam1Pin] = HIGH;
            if (ConnectorM0.pos - initialX >= 6400) fakePins[beam2Pin] = HIGH;
        }
        fakePins[beam3Pin] = (v == 1000 || v == 10) ? HIGH : LOW;
        if (v == 10) { ConnectorM0.pos += 30; fine = true; }
        advance();
    }
    if (shortPiece) {
        CHECK(lpmRuntime.currentFault() == SupervisorFault::LinealTooShort);
        CHECK(!lpmRuntime.linealReferenceValid() && ConnectorM0.velocity == 0);
        return;
    }
    CHECK(lpmRuntime.homeStatus() == HomeResult::Complete && lpmRuntime.linealReferenceValid());
    CHECK(ConnectorM0.pos == (measure ? 2930 : 1950) && ConnectorM0.lastRelative == -30);
}

int main() {
    fakePins[EstopPin] = HIGH;
    // Synthetic mixed polarities. S1 and S2 fault when grounded, S3 is opposite.
    fakePins[spindle1AlarmPin] = fakePins[spindle2AlarmPin] = LOW;
    fakePins[spindle3AlarmPin] = HIGH;
    fakeAnalog[manifoldPressurePin] = 5000;
    fakeAnalog[spindle2RPMPin] = 5000;
    lpmRuntime.initialize();
    CHECK(fakePins[laser1Pin] && fakePins[laser2Pin] && fakePins[laser3Pin]);
    CHECK(!lpmRuntime.requestStartup(fakeMs)); // default configuration fails closed

    RuntimeConfig c = initialRuntimeConfig();
    CHECK(c.axisMaxVelocityUmPerSecond[0] == 1000000 && !c.verified && !c.clamps.verified);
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
        {{-165000,10,1000,1000,0}, {-132000,10,1000,1000,0},
         {-115000,10,1000,1000,0}, {-70000,10,1000,1000,0}},
        {{LinealProfile::Mullion, LinealEnd::LowerX, 0, {}, true},
         {LinealProfile::Mullion, LinealEnd::UpperX, 0, {}, true}},
        LinealProfile::Mullion, {true,0}, {true,0}, 300000,
        -190389, 72939, -99998, -50000, 100, 12, 2, -190389, 200000, 800000};
    c.fullScaleCurrentUa = 20000;
    c.maxFeedUmPerSecond = 10000;
    c.zClearanceUm = -5000; c.zClearanceVerified = true;
    c.motionTimeoutMs = 30000;
    CHECK(c.minimumPressureMv == 4500);
    c.rpmTolerancePercent = 10;
    c.spinupTimeoutMs = 5000; c.rpmDeviationMs = 500; c.rpmFeedbackTimeoutMs = 1000;
    for (int i = 0; i < 3; ++i) {
        c.minPositionUm[i] = -200000;
        c.maxPositionUm[i] = 200000;
        c.countsPerMm[i] = i == 0 ? 26.7346886 : 160.0;
        c.axisMaxVelocityUmPerSecond[i] = i == 0 ? 897711 : 150000;
        c.axisMaxAccelerationUmPerSecond2[i] = i == 0 ? 3740459 : 625000;
        c.axisEStopDecelerationUmPerSecond2[i] = i == 0 ? 3740459 : 625000;
        c.torque[i] = TorqueLimits{-50, 50, 200};
        c.tools[i] = RuntimeToolConfig{0, 0, 0, i == 1 ? 24000u : 12000u, true,
            i == 2 ? AlarmLevel::FaultLow : AlarmLevel::FaultHigh};
    }
    c.startup = StartupConfig{5938, 45119, -5000, 30000};
    c.home = LinealHomeConfig{299237, 375, 37405, -1122, 261832, 72939,
                              200002, 598474, 74810, -3741, 749, 265273, -14962, 30000};
    c.eject = EjectConfig{299237, 3740459, 37405, 18702, 10000};
    RuntimeConfig invalid = c;
    invalid.minimumPressureMv = 10000;
    CHECK(!lpmRuntime.configure(invalid));
    invalid = c;
    invalid.axisMaxVelocityUmPerSecond[0] = 1000001;
    CHECK(!lpmRuntime.configure(invalid));
    invalid.axisMaxVelocityUmPerSecond[0] = 1000000;
    CHECK(lpmRuntime.configure(invalid));
    invalid = c;
    invalid.clamps.energizedDownVerified = false;
    CHECK(!lpmRuntime.configure(invalid));
    invalid = c;
    invalid.tools[1].alarmLevel = AlarmLevel::Unverified;
    CHECK(!lpmRuntime.configure(invalid));
    invalid = c;
    invalid.tools[0].feedbackVerified = false;
    CHECK(!lpmRuntime.configure(invalid));
    invalid = c;
    invalid.home.forwardFineVelocityUmPerSecond = 37;
    CHECK(!lpmRuntime.configure(invalid)); // below one count/s
    invalid = c;
    invalid.home.reverseBackVelocityUmPerSecond = -897712;
    CHECK(!lpmRuntime.configure(invalid)); // above X limit even before quantization
    invalid = c;
    invalid.eject.advanceDistanceUm = 1;
    CHECK(!lpmRuntime.configure(invalid)); // rounds to zero
    invalid = c;
    invalid.startup.zParkUm = -1;
    CHECK(!lpmRuntime.configure(invalid));
    invalid = c;
    invalid.axisEStopDecelerationUmPerSecond2[1] = 1;
    CHECK(!lpmRuntime.configure(invalid));
    CHECK(lpmRuntime.configure(c));
    fakeAnalog[manifoldPressurePin] = 4500;
    CHECK(!lpmRuntime.requestStartup(fakeMs));
    fakeAnalog[manifoldPressurePin] = 5000;
    CHECK(lpmRuntime.requestStartup(fakeMs));
    CHECK(!lpmRuntime.configure(c) && !lpmRuntime.requestEject(fakeMs));
    for (int i = 0; i < 700 && lpmRuntime.startupStatus() == StartupResult::Running; ++i) advance();
    CHECK(lpmRuntime.startupStatus() == StartupResult::Complete);
    CHECK(ConnectorM0.enabled && ConnectorM1.enabled && ConnectorM2.enabled);
    CHECK(ConnectorM1.lastRelative == 950 && ConnectorM2.lastRelative == 7219);
    CHECK(ConnectorM2.pos == -800 && ConnectorM1.pos == 0);
    CHECK(ConnectorM0.velocityLimit == 24000 && ConnectorM2.velocityLimit == 24000);
    CHECK(ConnectorM0.accelLimit == 100000 && ConnectorM2.decelLimit == 100000);

    DrillRequest hole{2, 10000, 20000, 3000, 5000, 12000, 400};
    CHECK(!lpmRuntime.requestDrill(hole, fakeMs));
    CHECK(!lpmRuntime.requestHome(HomeEnd::Reverse, fakeMs));
    CHECK(!lpmRuntime.requestEject(fakeMs));
    findForwardEnd();
    EndSlope observation;
    CHECK(lpmRuntime.endSlope(HomeEnd::Forward, observation));
    CHECK(observation.beam2Minus3TravelUm < -23900 && observation.beam2Minus3TravelUm > -24000);
    CHECK(observation.milliDegreesFromSquare > 43000 && observation.milliDegreesFromSquare < 45000);
    CHECK(!lpmRuntime.endSlope(HomeEnd::Reverse, observation));
    int64_t lead, tail;
    CHECK(lpmRuntime.linealEndsUm(lead, tail) && lead == 72939 && tail == -227061);
    CHECK(lpmRuntime.clampState() == ClampState::Tracking && fakePins[clampPins[1]]);
    DrillRequest invalidHole = hole;
    invalidHole.feedUmPerSecond = 6; // 0.96 counts/s
    CHECK(!lpmRuntime.requestDrill(invalidHole, fakeMs));
    invalidHole = hole;
    invalidHole.zStopUm = 3001; // same step as 3000
    CHECK(!lpmRuntime.requestDrill(invalidHole, fakeMs));
    invalidHole = hole;
    invalidHole.xUm = 200000; // nearest X step lies outside the limit
    CHECK(!lpmRuntime.requestDrill(invalidHole, fakeMs));
    CHECK(!fakePins[spindle2EnPin]);
    invalidHole = hole;
    invalidHole.xUm = -1;
    CHECK(!lpmRuntime.requestDrill(invalidHole, fakeMs));
    CHECK(lpmRuntime.requestDrill(hole, fakeMs));
    CHECK(!lpmRuntime.requestHome(HomeEnd::Forward, fakeMs) && !lpmRuntime.requestEject(fakeMs));
    bool sawFeed = false;
    for (int i = 0; i < 100 && lpmRuntime.drillStatus() == DrillResult::Running; ++i) {
        advance();
        if (ConnectorM2.pos == 800 && ConnectorM2.velocityLimit == 64) sawFeed = true;
    }
    CHECK(sawFeed && ConnectorM0.pos == 267 && ConnectorM1.pos == 3200 && ConnectorM2.pos == -800);
    int32_t um;
    CHECK(lpmRuntime.positionUm(2, um) && um == -5000);
    CHECK(!lpmRuntime.positionUm(3, um));
    CHECK(lpmRuntime.drillStatus() == DrillResult::Complete);
    CHECK(!fakePins[spindle1EnPin] && !fakePins[spindle2EnPin] && !fakePins[spindle3EnPin]);

    // Alarm before a request, during the enable delay, and while running.
    DrillRequest opposite = hole;
    opposite.tool = 3;
    fakePins[spindle3AlarmPin] = LOW;
    CHECK(!lpmRuntime.requestDrill(opposite, fakeMs));
    fakePins[spindle3AlarmPin] = HIGH;
    fakePins[spindle2AlarmPin] = HIGH;
    CHECK(!lpmRuntime.requestDrill(hole, fakeMs));
    fakePins[spindle2AlarmPin] = LOW;
    for (int running=0; running<=1; ++running) {
        CHECK(lpmRuntime.requestDrill(hole, fakeMs));
        if (running) {
            for (int i=0; i<100 && !fakePins[spindle2EnPin]; ++i) advance();
            CHECK(fakePins[spindle2EnPin]);
        } else {
            advance();
            CHECK(!fakePins[spindle2EnPin]);
        }
        fakePins[spindle2AlarmPin] = HIGH;
        for (int i=0; i<100 && lpmRuntime.currentFault()==SupervisorFault::None; ++i) {
            advance();
            CHECK(running || !fakePins[spindle2EnPin]);
        }
        CHECK(lpmRuntime.currentFault()==SupervisorFault::SpindleDrive);
        CHECK(!fakePins[spindle2EnPin] && !lpmRuntime.acknowledge());
        CHECK(!lpmRuntime.configure(c));
        fakePins[spindle2AlarmPin] = LOW;
        CHECK(lpmRuntime.acknowledge());
        advance();
        findForwardEnd();
    }
    // A sustained speed deviation while a move is active reaches the actual
    // runtime supervisor and disables both the axis and spindle outputs.
    CHECK(lpmRuntime.requestDrill(hole, fakeMs));
    for (int i = 0; i < 100 && !fakePins[spindle2EnPin]; ++i) advance();
    CHECK(fakePins[spindle2EnPin]);
    ConnectorM2.holdMoves = true;
    uint32_t analogRpm = 0;
    for (int i = 0; i < 20 && !lpmRuntime.spindleRpm(1, fakeMs, analogRpm); ++i) advance();
    CHECK(analogRpm == 12000);
    fakeAnalog[spindle2RPMPin] = 10000;
    for (int i = 0; i < 100 && lpmRuntime.currentFault() == SupervisorFault::None; ++i) advance();
    CHECK(lpmRuntime.currentFault() == SupervisorFault::SpindleSpeed);
    CHECK(!ConnectorM2.enabled && !fakePins[spindle2EnPin]);
    ConnectorM2.holdMoves = false;
    fakeAnalog[spindle2RPMPin] = 5000;
    CHECK(lpmRuntime.acknowledge());
    advance();
    CHECK(!lpmRuntime.recovering() && ConnectorM0.enabled);

    findForwardEnd();
    // Exercise both edge-interrupt feedback channels through the real runtime.
    for (int tool = 1; tool <= 3; tool += 2) {
        hole.tool = static_cast<uint8_t>(tool);
        CHECK(lpmRuntime.requestDrill(hole, fakeMs));
        bool sawRpm = false;
        for (int i = 0; i < 100 && lpmRuntime.drillStatus() == DrillResult::Running; ++i) {
            advance();
            const int enablePin = tool == 1 ? spindle1EnPin : spindle3EnPin;
            const int feedbackPin = tool == 1 ? spindle1RPMPin : spindle3RPMPin;
            if (fakePins[enablePin]) {
                fakePins[feedbackPin] = LOW;
                if (tool == 1) lpmRpm1Interrupt(); else lpmRpm3Interrupt();
                fakeUs += 1250;
                fakePins[feedbackPin] = HIGH;
                if (tool == 1) lpmRpm1Interrupt(); else lpmRpm3Interrupt();
            }
            uint32_t rpm = 0;
            if (lpmRuntime.spindleRpm(tool - 1, fakeMs, rpm)) {
                CHECK(rpm == 12000);
                sawRpm = true;
            }
        }
        CHECK(sawRpm && lpmRuntime.drillStatus() == DrillResult::Complete);
    }
    hole.tool = 2;

    CHECK(!lpmRuntime.requestHome(HomeEnd::Forward, fakeMs)); // already loaded
    fakePins[beam2Pin] = HIGH;
    CHECK(lpmRuntime.requestHome(HomeEnd::Reverse, fakeMs));
    advance();
    // Sample the trailing transition during the fake positional move.
    CHECK(ConnectorM0.pos == 5347);
    ConnectorM0.done = false;
    ConnectorM0.pos = 2930;
    fakePins[beam1Pin] = LOW;
    advance();
    int32_t measuredUm;
    CHECK(lpmRuntime.measuredLengthUm(measuredUm) && measuredUm >= 299900 && measuredUm <= 300100);
    ConnectorM0.done = true;
    ConnectorM0.pos = 5347;
    for (int i = 0; i < 3000 && lpmRuntime.homeStatus() == HomeResult::Running; ++i) {
        const int32_t v = ConnectorM0.velocity;
        if (v == -100) fakePins[beam2Pin] = HIGH;
        if (v == 2000 || v == 20) fakePins[beam2Pin] = LOW;
        advance();
    }
    CHECK(lpmRuntime.homeStatus() == HomeResult::Complete && ConnectorM0.pos == -400);
    CHECK(lpmRuntime.commandedClamps() == 8 && fakePins[clampPins[3]]);
    CHECK(lpmRuntime.linealEndsUm(lead, tail) && lead == 200002 && tail == -99998);
    // A positive part coordinate can require a negative motor target after
    // the trailing-end search has reset the step-generator reference.
    DrillRequest afterReverse = hole;
    afterReverse.xUm = 90000;
    CHECK(lpmRuntime.requestDrill(afterReverse, fakeMs));
    for (int i = 0; i < 100 && lpmRuntime.drillStatus() == DrillResult::Running; ++i) advance();
    CHECK(lpmRuntime.drillStatus() == DrillResult::Complete && ConnectorM0.pos == -3341);
    CHECK(lpmRuntime.linealEndsUm(lead, tail) && lead >= 89981 && lead <= 90019);
    fakePins[beam2Pin] = HIGH;
    CHECK(lpmRuntime.requestEject(fakeMs));
    CHECK(fakePins[clampPins[1]]); // still supporting the stick after the 90 mm hole
    bool sawAdvance = false;
    for (int i = 0; i < 100 && lpmRuntime.ejectStatus() == EjectResult::Running; ++i) {
        CHECK(lpmRuntime.linealReferenceValid());
        if (ConnectorM0.pos >= -400) CHECK(!fakePins[clampPins[1]]);
        if (ConnectorM0.velocity == 8000) {
            ConnectorM0.pos += 80;
            if (ConnectorM0.pos >= 600) fakePins[beam2Pin] = LOW;
        }
        advance();
        if (ConnectorM0.velocityLimit == 1000) sawAdvance = true;
    }
    CHECK(lpmRuntime.ejectStatus() == EjectResult::Complete && !fakePins[clampPins[3]]);
    CHECK(sawAdvance && ConnectorM0.lastRelative == 500 && ConnectorM0.velocityLimit == 24000);
    CHECK(!lpmRuntime.linealReferenceValid() && !lpmRuntime.requestDrill(hole, fakeMs));
    findForwardEnd();

    CHECK(lpmRuntime.requestHome(HomeEnd::Reverse, fakeMs));
    advance();
    fakePins[EstopPin] = LOW;
    advance();
    CHECK(lpmRuntime.currentFault() == SupervisorFault::EStop);
    CHECK(!lpmRuntime.linealReferenceValid());
    CHECK(lpmRuntime.homeStatus() == HomeResult::Cancelled);
    CHECK(!ConnectorM0.enabled && !ConnectorM1.enabled && !ConnectorM2.enabled);
    CHECK(!lpmRuntime.acknowledge());
    fakePins[EstopPin] = HIGH;
    CHECK(lpmRuntime.acknowledge());
    CHECK(lpmRuntime.recovering());
    advance();
    CHECK(!lpmRuntime.recovering() && ConnectorM0.enabled);
    CHECK(!lpmRuntime.requestDrill(hole, fakeMs));
    findForwardEnd();

    // Missing/invalid analog feedback during spin-up must latch a fault and
    // remove all spindle enables and axis enables.
    fakeAnalog[spindle2RPMPin] = 11000;
    CHECK(lpmRuntime.requestDrill(hole, fakeMs));
    for (int i = 0; i < 250 && lpmRuntime.currentFault() == SupervisorFault::None; ++i) advance();
    CHECK(lpmRuntime.currentFault() == SupervisorFault::SpindleFeedback);
    CHECK(!ConnectorM0.enabled && !fakePins[spindle2EnPin]);
    CHECK(lpmRuntime.acknowledge());
    fakeAnalog[spindle2RPMPin] = 5000;
    CHECK(lpmRuntime.recovering());
    advance();
    CHECK(!lpmRuntime.recovering() && ConnectorM0.enabled);

    ConnectorM0.hlfb = MotorDriver::HLFB_HAS_MEASUREMENT;
    ConnectorM0.torque = 80;
    advance();
    float measured = 0;
    CHECK(lpmRuntime.torquePercent(0, measured) && measured == 80);
    for (int i = 0; i < 20; ++i) advance();
    CHECK(lpmRuntime.currentFault() == SupervisorFault::Torque);
    CHECK(!ConnectorM0.enabled && !fakePins[spindle2EnPin]);
    ConnectorM0.hlfb = MotorDriver::HLFB_ASSERTED;
    CHECK(lpmRuntime.acknowledge());
    advance();
    CHECK(!lpmRuntime.recovering());
    fakePins[beam1Pin] = fakePins[beam2Pin] = fakePins[beam3Pin] = LOW;
    CHECK(lpmRuntime.requestHome(HomeEnd::Forward, fakeMs));
    fakeAnalog[manifoldPressurePin] = 4500;
    advance();
    CHECK(lpmRuntime.currentFault() == SupervisorFault::Pressure);
    CHECK(!lpmRuntime.acknowledge());
    fakeAnalog[manifoldPressurePin] = 0;
    CHECK(!lpmRuntime.acknowledge());
    fakeAnalog[manifoldPressurePin] = 10001;
    CHECK(!lpmRuntime.acknowledge());
    fakeAnalog[manifoldPressurePin] = 4501;
    CHECK(lpmRuntime.acknowledge());
    advance();
    findForwardEnd();
    CHECK(lpmRuntime.requestEject(fakeMs));
    advance(13); // exceeds the configured clamp service interval
    CHECK(lpmRuntime.currentFault() == SupervisorFault::Clamp);
    CHECK(!ConnectorM0.enabled && !lpmRuntime.linealReferenceValid());
    CHECK(lpmRuntime.ejectStatus() == EjectResult::Cancelled);
    CHECK(lpmRuntime.acknowledge());
    advance();
    CHECK(!lpmRuntime.requestEject(fakeMs));
    c.clamps.lengthUm = 0;
    CHECK(lpmRuntime.configure(c));
    findForwardEnd(true);
    CHECK(lpmRuntime.measuredLengthUm(measuredUm) && measuredUm >= 299900 && measuredUm <= 300100);
    CHECK(lpmRuntime.linealEndsUm(lead,tail) && tail == -190389 && lead - tail == measuredUm);
    CHECK(ConnectorM0.velocity == 0 && lpmRuntime.commandedClamps() == 15);
    CHECK(!lpmRuntime.requestHome(HomeEnd::Forward, fakeMs));
    fakePins[EstopPin] = LOW;
    advance();
    CHECK(!lpmRuntime.measuredLengthUm(measuredUm));
    fakePins[EstopPin] = HIGH;
    CHECK(lpmRuntime.acknowledge());
    advance();
    c.clamps.minimumLengthUm = 330000;
    CHECK(lpmRuntime.configure(c));
    findForwardEnd(true,true);
    CHECK(lpmRuntime.acknowledge());
    advance();
    c.countsPerMm[0] = 27;
    CHECK(lpmRuntime.configure(c));
    CHECK(!lpmRuntime.requestHome(HomeEnd::Forward, fakeMs) && !lpmRuntime.requestEject(fakeMs));
    CcioMgr.broken = true;
    advance();
    CHECK(lpmRuntime.currentFault() == SupervisorFault::CcioLink);
    CHECK(!lpmRuntime.acknowledge());
}
