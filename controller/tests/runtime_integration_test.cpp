#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "runtime_fixture.h"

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
    initializeFake();
    CHECK(fakePins[laser1Pin] && fakePins[laser2Pin] && fakePins[laser3Pin]);
    CHECK(!lpmRuntime.requestStartup(fakeMs)); // default configuration fails closed

    RuntimeConfig c = fixture();
    c.tools[0].offsetZUm = 1000;
    c.tools[0].lengthOffsetUm = -3001; // non-selected tool is 2.001 mm higher
    RuntimeConfig automatic = c;
    automatic.home.forwardBeamOffsetUm = 0;
    automatic.home.forwardSeekVelocityUmPerSecond = 300000;
    automatic.home.forwardSlowVelocityUmPerSecond = 40000;
    CHECK(!lpmRuntime.configure(automatic)); // synthetic events disagree with nominal geometry
    automatic.geometry.beam1.xUm = automatic.clamps.leadingAtBeam1Um;
    automatic.geometry.beam2.xUm = automatic.geometry.beam3.xUm = automatic.clamps.leadingAtBeam3Um;
    CHECK(lpmRuntime.configure(automatic));
    automatic.maxPositionUm[0] = 72000;
    CHECK(lpmRuntime.configure(automatic)); // obsolete X bounds cannot reject B3
    RuntimeConfig invalid = c;
    invalid.minimumPressureMv = 10000;
    CHECK(!lpmRuntime.configure(invalid));
    invalid = c;
    invalid.axisMaxVelocityUmPerSecond[0] = 1500001;
    CHECK(!lpmRuntime.configure(invalid));
    invalid.axisMaxVelocityUmPerSecond[0] = 1500000;
    invalid.eject.seekVelocityUmPerSecond = 1200000;
    CHECK(lpmRuntime.configure(invalid));
    invalid = c;
    invalid.loadingTimeoutMs = 60001;
    CHECK(!lpmRuntime.configure(invalid));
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
    invalid.home.fineVelocityUmPerSecond = 37;
    CHECK(!lpmRuntime.configure(invalid)); // below one count/s
    invalid = c;
    invalid.home.backoffVelocityUmPerSecond = 897712;
    CHECK(!lpmRuntime.configure(invalid)); // above X limit even before quantization
    invalid = c;
    invalid.eject.advanceVelocityUmPerSecond = 1;
    CHECK(!lpmRuntime.configure(invalid)); // rounds to zero
    invalid = c;
    invalid.minPositionUm[2] = -7001; // parked step at -7006.25 um crosses the limit
    CHECK(!lpmRuntime.configure(invalid));
    invalid = c;
    invalid.startup.zHomeOffsetUm = 6000; // highest tip would be above park during Y homing
    CHECK(!lpmRuntime.configure(invalid));
    invalid = c;
    invalid.zClearanceUm = -4999;
    CHECK(!lpmRuntime.configure(invalid));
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
    for (int i=0; i<11; ++i) advance();
    CHECK(lpmRuntime.requestStartup(fakeMs));
    CHECK(!lpmRuntime.configure(c) && !lpmRuntime.requestEject(fakeMs));
    for (int i = 0; i < 800 && lpmRuntime.startupStatus() == StartupResult::Running; ++i) advance();
    CHECK(lpmRuntime.startupStatus() == StartupResult::Complete);
    CHECK(ConnectorM0.enabled && ConnectorM1.enabled && ConnectorM2.enabled);
    CHECK(ConnectorM1.lastRelative == 950 && ConnectorM2.lastRelative == 0);
    CHECK(ConnectorM2.pos == -1121 && ConnectorM1.pos == 0);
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
    invalidHole.xUm = 300001; // beyond the stock, independent of wheel travel
    CHECK(!lpmRuntime.requestDrill(invalidHole, fakeMs));
    CHECK(!fakePins[spindle2EnPin]);
    invalidHole = hole;
    invalidHole.xUm = -1;
    CHECK(!lpmRuntime.requestDrill(invalidHole, fakeMs));
    CHECK(lpmRuntime.requestDrill(hole, fakeMs));
    CHECK(!lpmRuntime.requestHome(HomeEnd::Forward, fakeMs) && !lpmRuntime.requestEject(fakeMs));
    advance();
    CHECK(ConnectorM2.pos == -1121); // same step for startup and pre-hole park
    bool sawFeed = false;
    for (int i = 0; i < 100 && lpmRuntime.drillStatus() == DrillResult::Running; ++i) {
        advance();
        if (ConnectorM2.pos == 800 && ConnectorM2.velocityLimit == 64) sawFeed = true;
    }
    CHECK(sawFeed && ConnectorM0.pos == 267 && ConnectorM1.pos == 3200 && ConnectorM2.pos == 480);
    int32_t um;
    CHECK(lpmRuntime.positionUm(2, um) && um == 3000);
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
        if (!v && ConnectorM0.pos == 5317) fakePins[beam2Pin] = HIGH;
        if (v == 10) ConnectorM0.pos += 30;
        if (v == 2000 || v == 10) fakePins[beam2Pin] = LOW;
        advance();
    }
    CHECK(lpmRuntime.homeStatus() == HomeResult::Complete && ConnectorM0.pos == 5347);
    CHECK(lpmRuntime.commandedClamps() == 8 && fakePins[clampPins[3]]);
    CHECK(lpmRuntime.linealEndsUm(lead, tail) && lead == 200002 && tail == -99998);
    // Both passes use the same leading-tip datum for the 90 mm hole.
    DrillRequest afterReverse = hole;
    afterReverse.xUm = 90000;
    CHECK(lpmRuntime.requestDrill(afterReverse, fakeMs));
    for (int i = 0; i < 100 && lpmRuntime.drillStatus() == DrillResult::Running; ++i) advance();
    CHECK(lpmRuntime.drillStatus() == DrillResult::Complete && ConnectorM0.pos == 2406);
    CHECK(lpmRuntime.linealEndsUm(lead, tail) && lead >= 89981 && lead <= 90019);
    fakePins[beam2Pin] = HIGH;
    CHECK(lpmRuntime.requestEject(fakeMs));
    CHECK(fakePins[clampPins[1]]); // still supporting the stick after the 90 mm hole
    bool sawAdvance = false;
    for (int i = 0; i < 100 && lpmRuntime.ejectStatus() == EjectResult::Running; ++i) {
        CHECK(lpmRuntime.linealReferenceValid());
        fakePins[beam3Pin] = LOW;
        if (ConnectorM0.pos >= 5348) fakePins[beam2Pin] = LOW;
        advance();
        if (ConnectorM0.velocityLimit == 1000) sawAdvance = true;
    }
    CHECK(lpmRuntime.ejectStatus() == EjectResult::Complete && !fakePins[clampPins[3]]);
    CHECK(sawAdvance && ConnectorM0.pos >= 6684 && ConnectorM0.pos <= 6685 && ConnectorM0.velocityLimit == 24000);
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
    for (int i=0; i<12; ++i) advance();
    CHECK(!lpmRuntime.acknowledge());
    fakeAnalog[manifoldPressurePin] = 4600;
    for (int i=0; i<10; ++i) advance();
    CHECK(!lpmRuntime.acknowledge());
    advance();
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
    for (int i=0; i<11; ++i) advance();
    findForwardEnd(true);
    CHECK(lpmRuntime.measuredLengthUm(measuredUm) && measuredUm >= 299900 && measuredUm <= 300100);
    CHECK(lpmRuntime.linealEndsUm(lead,tail) && tail == -190389 && lead - tail == measuredUm);
    CHECK(ConnectorM0.velocity == 0 && lpmRuntime.commandedClamps() == 14);
    advance(); // Measured and stopped. This synthetic tail still covers wheel 1.
    CHECK(lpmRuntime.commandedClamps() == 15);
    CHECK(!lpmRuntime.requestHome(HomeEnd::Forward, fakeMs));
    fakePins[EstopPin] = LOW;
    advance();
    CHECK(!lpmRuntime.measuredLengthUm(measuredUm));
    fakePins[EstopPin] = HIGH;
    CHECK(lpmRuntime.acknowledge());
    advance();
    // Tracked ejection uses B2 as an independent overdue-clear check.
    c.geometry.driveXUm[3] = -60000;
    c.eject.releaseMarginUm = 5000;
    CHECK(lpmRuntime.configure(c));
    for (int i=0; i<11; ++i) advance();
    findForwardEnd(true);
    fakePins[beam2Pin] = HIGH;
    CHECK(lpmRuntime.requestEject(fakeMs));
    for (int i = 0; i < 30 && !lpmRuntime.supervisorFault(); ++i) advance();
    CHECK(lpmRuntime.currentFault() == SupervisorFault::Operation);
    CHECK(!ConnectorM0.enabled && !lpmRuntime.linealReferenceValid());
    fakePins[beam2Pin] = LOW;
    CHECK(lpmRuntime.acknowledge());
    advance();
    // Insufficient room for a fast phase starts directly at the release cap.
    c.eject.releaseMarginUm = 140000;
    CHECK(lpmRuntime.configure(c));
    for (int i=0; i<11; ++i) advance();
    findForwardEnd(true);
    fakePins[beam2Pin] = fakePins[beam3Pin] = LOW;
    CHECK(lpmRuntime.requestEject(fakeMs));
    advance();
    CHECK(ConnectorM0.velocityLimit == 1000);
    for (int i = 0; i < 30 && lpmRuntime.ejectStatus() == EjectResult::Running; ++i) advance();
    CHECK(lpmRuntime.ejectStatus() == EjectResult::Complete);
    c.clamps.minimumLengthUm = 330000;
    CHECK(lpmRuntime.configure(c));
    for (int i=0; i<11; ++i) advance();
    findForwardEnd(true,true);
    CHECK(lpmRuntime.acknowledge());
    advance();
    // A second E-stop preempts recovery. A servo still reporting torque
    // past the deadline must never grant motion permission.
    fakePins[EstopPin] = LOW;
    advance();
    fakePins[EstopPin] = HIGH;
    CHECK(lpmRuntime.acknowledge());
    ConnectorM2.hlfb = MotorDriver::HLFB_HAS_MEASUREMENT;
    advance();
    CHECK(lpmRuntime.recovering() && !lpmRuntime.permitted());
    fakePins[EstopPin] = LOW;
    advance();
    CHECK(lpmRuntime.currentFault() == SupervisorFault::EStop && !ConnectorM2.enabled);
    fakePins[EstopPin] = HIGH;
    CHECK(lpmRuntime.acknowledge());
    advance(c.motionTimeoutMs);
    CHECK(lpmRuntime.currentFault() == SupervisorFault::Timeout);
    CHECK(!lpmRuntime.recovering() && !ConnectorM0.enabled && !ConnectorM1.enabled && !ConnectorM2.enabled);
    ConnectorM2.hlfb = MotorDriver::HLFB_ASSERTED;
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
