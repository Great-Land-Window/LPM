#include <cassert>
#include <cstdio>
#include <string>
#include <fstream>
#include <vector>
#define CHECK(c) assert(c)
#include "runtime_fixture.h"
#include "../LPM/machine_ethernet.h"

// Synthetic calibration review exists only in the host build.
static bool reviewSynthetic(const ConfigImage &image) {
    const RuntimeConfig expected = fixture();
    assert(image.machine.home.backoffUm == expected.home.backoffUm);
    assert(image.machine.tools[1].offsetZUm == 1000 && image.machine.tools[1].lengthOffsetUm == -1000);
    assert(image.machine.tools[1].effectiveZUm() == 0);
    assert(image.machine.drillTorque[2].maximumPercent == 25 && image.machine.torque[2].maximumPercent == 50);
    assert(image.layoutCount == 2 && image.layouts[1].clamps.profile == LinealProfile::Mullion);
    uint32_t current;
    assert(image.machine.tools[1].speed.read(6000, current) && current == 4500);
    return image.revision == 3;
}
static bool allowStep = false;
static bool reviewStep(const RuntimeConfig &, const TouchStep &s) {
    const int64_t delta = int64_t(s.targetUm) - s.positionUm[s.axis];
    return allowStep && s.tool == 2 && s.speedUmPerSec <= 1000 && delta >= -1100 && delta <= 1100;
}
static MachineSession api(lpmRuntime, reviewSynthetic, reviewStep);
static int id;
static std::string events;
static bool sawClampDown, sawBlocked, sawUnknown;

static void drain() {
    while (api.pending()) {
        std::string line(reinterpret_cast<const char *>(api.bytes()), api.pending());
        size_t n = line.find('\n');
        assert(n != std::string::npos && n < 4096);
        line.resize(n + 1);
        JsonDocument d;
        assert(!deserializeJson(d, line) && d["v"] == 1);
        // A queued snapshot can predate the current fake pin values.
        if (d["type"] == "status" && d["sampleTimeMs"] == fakeMs) {
            for (unsigned i = 0; i < 4; ++i) {
                JsonVariantConst value = d["clampCommandedDown"][i];
                if (!lpmRuntime.clampCommandsKnown() || lpmRuntime.supervisorFault()) {
                    assert(value.isNull());
                    sawUnknown = true;
                    continue;
                }
                assert(value.is<bool>() && value.as<bool>() == bool(fakePins[clampPins[i]]));
                sawClampDown |= value.as<bool>();
            }
            for (unsigned i = 0; i < 3; ++i) {
                JsonVariantConst value = d["beamBlocked"][i];
                if (!lpmRuntime.beamsSampled() || lpmRuntime.supervisorFault() ||
                    lpmRuntime.startupStatus() == StartupResult::Running) {
                    assert(value.isNull());
                    continue;
                }
                bool broken;
                assert(value.is<bool>() && lpmRuntime.beamState(i, broken) && value.as<bool>() == broken);
                sawBlocked |= broken;
            }
        }
        std::fputs(line.c_str(), stdout);
        events += line;
        api.consume(n + 1);
    }
}
static void connect() {
    id = 0;
    events.clear();
    api.begin(fakeMs);
    drain();
}
static void step(unsigned ms = 10) {
    advance(ms);
    api.tick(fakeMs);
    drain();
}
static void expect(const std::string &text) {
    if (events.find(text) == std::string::npos) {
        fprintf(stderr, "missing %s at %u, id %d\n%s", text.c_str(), fakeMs, id, events.c_str());
        assert(false);
    }
}
static void raw(const std::string &s) {
    events.clear();
    for (char c : s)
        assert(api.receive(c, fakeMs));
    drain();
}
static void send(const std::string &body, const char *result = "complete") {
    raw("{\"v\":1,\"id\":" + std::to_string(++id) + ",\"cmd\":" + body + "}\r\n");
    expect("\"id\":" + std::to_string(id) + ",");
    expect(std::string("\"") + result + "\"");
}
static std::string final(int rid) { return "\"id\":" + std::to_string(rid) + ",\"result\":\"complete\""; }
static void waitFor(int rid) {
    for (int i = 0; i < 800 && events.find(final(rid)) == std::string::npos && !lpmRuntime.supervisorFault();
         ++i)
        step();
    expect(final(rid));
}
static void completeLoad(int request);
static void load(bool mismatch = false) {
    fakePins[beam1Pin] = fakePins[beam2Pin] = fakePins[beam3Pin] = LOW;
    step();
    send(mismatch ? R"("loadAndMeasure","profile":"mullion","leadingAngleDeg":0,"trailingAngleDeg":0,"expectedLengthMm":302)"
                  : R"("loadAndMeasure","profile":"mullion","leadingAngleDeg":0,"trailingAngleDeg":0)", "accepted");
    completeLoad(id);
}
static void completeLoad(int request) {
    const int initialX = ConnectorM0.pos;
    bool fine = false;
    for (int i = 0; i < 800 && !lpmRuntime.linealReferenceValid() && !lpmRuntime.supervisorFault(); ++i) {
        const int v = ConnectorM0.velocity;
        if (fine && v == 8000) {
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
        if (v == 10) {
            ConnectorM0.pos += 30;
            fine = true;
        }
        step();
    }
    expect(final(request));
    expect(R"("referenceTravelMm":{"beam1Span":)");
    expect(R"("beam1To3":263.)");
    int32_t length;
    assert(lpmRuntime.measuredLengthUm(length) && length >= 299900 && length <= 300100);
}
static std::string hole(int job = 1, int expected = 300, int tool = 2) {
    return R"("drill","loadId":)" + std::to_string(job) +
           ",\"expectedLengthMm\":" + std::to_string(expected) + R"(,"tool":)" + std::to_string(tool) +
           R"(,"xMm":10,"yMm":20,"zStartMm":3,"zStopMm":5,"spindleRpm":12000,"feedMmPerSec":0.4)";
}
static void transport() {
    MachineEthernet tcp(lpmRuntime);
    tcp.begin();
    auto service = [&](uint32_t dt) {
        advance(dt);
        tcp.service(fakeMs);
    };
    FakeSocket first, other, stalled, silent, unplug, full;
    first.capacity = 37;
    first.noMemory = true;
    incomingSocket = &first;
    service(10);
    assert(first.output.empty());
    first.noMemory = false;
    incomingSocket = &other;
    service(10);
    assert(!other.live && other.output.find("BUSY") != std::string::npos);
    for (int i = 0; i < 30; ++i)
        service(10);
    assert(first.output.find("\"source\":\"clearcore\"") != std::string::npos);
    first.output.clear();
    first.input = R"({"v":1,"id":1,"cmd":)";
    service(10);
    assert(first.output.empty());
    first.input = R"("getPosition"})"
                  "\n"
                  R"({"v":1,"id":2,"cmd":"getPosition"})"
                  "\n";
    for (int i = 0; i < 20; ++i)
        service(10);
    assert(first.output.find(final(1)) < first.output.find(final(2)) &&
           first.output.find(final(2)) != std::string::npos);
    first.live = false;
    service(10);
    stalled.capacity = 0;
    incomingSocket = &stalled;
    service(10);
    service(1999);
    assert(stalled.live);
    service(1);
    assert(!stalled.live);
    incomingSocket = &silent;
    silent.unacked = true;
    service(10);
    service(10);
    service(2999);
    assert(silent.live);
    service(1);
    assert(!silent.live);
    incomingSocket = &full;
    service(10);
    full.dataTail = 599;
    service(10);
    assert(!full.live);
    incomingSocket = &unplug;
    service(10);
    Ethernet.link = LinkOFF;
    service(10);
    assert(!unplug.live);
}
static void configureNetwork() {
    std::ifstream file("controller/tests/synthetic-config.ndjson");
    std::vector<std::string> records;
    std::string line;
    while (std::getline(file, line)) {
        assert(line.size() + 1 <= 512);
        records.push_back(line.substr(line.find("\"cmd\":") + 6));
        records.back().pop_back();
    }
    assert(records.size() == 27);
    send(R"("configBegin","revision":2,"schemaVersion":1,"layoutCount":2,"pressurePointCount":3)", "UNSUPPORTED_SCHEMA");
    send(records.front());
    send(records[2], "CONFIG_ORDER");
    send(records[1] + ",\"verified\":true", "INVALID_FIELDS");
    send(records[1]);
    send(records[1], "CONFIG_ORDER");
    send(records.back(), "CONFIG_INCOMPLETE");
    send(R"("startup")", "BUSY");
    send(R"("getPosition")");
    send(R"("configAbort","revision":7)", "NO_TRANSFER");
    send(R"("configAbort","revision":2)");
    send(records.back(), "NO_TRANSFER");
    send(records.front());
    api.disconnect();
    connect();
    send(records[1], "NO_TRANSFER");
    send(records.front());
    step(30000);
    send(records[1], "NO_TRANSFER");
    send(records.front());
    fakePins[EstopPin] = LOW;
    step();
    fakePins[EstopPin] = HIGH;
    step();
    send(R"("acknowledge")");
    step();
    send(records[1], "NO_TRANSFER");
    send(R"("configStatus")");
    expect(R"("profileHeights":true)");
    expect(R"("profileHeights":{})");
    expect(R"("leadingTipX":true)");
    expect(R"("continuousX":true)");
    expect(R"("trackedEject":true)");
    for (int rev = 2; rev <= 6; ++rev) {
        for (auto rec : records) {
            rec.replace(rec.find("\"revision\":2") + 11, 1, std::to_string(rev));
            // Older senders may still include retired fields. Neither value is a target.
            if (rev == 2 && rec.find("forwardBeamOffsetMm") != std::string::npos)
                rec += R"(,"forwardReferenceMm":-999)";
            if (rev == 2 && rec.find("reverseStartMm") != std::string::npos)
                rec += R"(,"reverseReferenceMm":-999)";
            if (rev == 3 && rec.find(R"("axis":"x")") != std::string::npos)
                rec += R"(,"minPositionMm":-1,"maxPositionMm":1)";
            if (rev == 6 && rec.find(R"("axis":"y")") != std::string::npos)
                rec.replace(rec.find("-200"), 4, "201");
            if (rev == 4 && rec.find("\"axis\":\"x\"") != std::string::npos)
                rec.replace(rec.find("897.711"), 7, "1500.01");
            if (rev == 2 && rec.find("halfFootprintMm") != std::string::npos) {
                rec.erase(rec.find(R"(,"halfFootprintMm")"), std::string(R"(,"halfFootprintMm":1)").size());
            }
            if (rev == 3 && rec.find("ejectAdvanceVelocityMmPerSec") != std::string::npos) {
                const std::string oldKey = "ejectAdvanceVelocityMmPerSec";
                send(rec + R"(,"ejectReleaseMarginMm":5)", "INVALID_FIELDS");
                rec.replace(rec.find(oldKey), oldKey.size(), "ejectReleaseVelocityMmPerSec");
                send(rec, "INVALID_FIELDS");
                send(rec + R"(,"ejectReleaseMarginMm":0)", "OUT_OF_RANGE");
                rec += R"(,"ejectReleaseMarginMm":5)";
            }
            if (rev == 3 && rec.find("reverseStartMm") != std::string::npos) {
                rec.replace(rec.find("200.002"), 7, "0");
                rec.replace(rec.find("265.273"), 7, "0");
            }
            const std::string tol = R"("lengthToleranceMm":1,)";
            if (rev == 3 && rec.find(tol) != std::string::npos)
                rec.replace(rec.find(tol), tol.size(), R"("lengthToleranceMm":0.05,)");
            const bool sash = rec.find(R"("profile":"sash")") != std::string::npos;
            const bool mullion = rec.find(R"("profile":"mullion")") != std::string::npos;
            // The synthetic B2 clearing event is offset from its synthetic optical X.
            // Align them for the projected square layout while retaining the legacy fixture.
            const std::string b2 = R"("beam2Xmm":72.939)";
            if (rev == 3 && rec.find(b2) != std::string::npos)
                rec.replace(rec.find(b2), b2.size(), R"("beam2Xmm":-99.998)");
            if (rev == 3 && sash) {
                rec.resize(rec.find(R"(,"leadingAtBeam1Mm")"));
                send(rec, "INVALID_FIELDS");
                send(rec + R"(,"overallHeightMm":51)", "OUT_OF_RANGE");
                send(rec + R"(,"overallHeightMm":54)", "OUT_OF_RANGE");
                send(rec + R"(,"overallHeightMm":null)", "INVALID_FIELDS");
                send(rec + R"(,"overallHeightMm":79,"leadingAtBeam3Mm":10)", "INVALID_FIELDS");
                rec += R"(,"overallHeightMm":79)";
            }
            if (rev == 3 && mullion) {
                send(R"("configStatus")");
                expect(R"("sash":{"heightMm":52,"overallHeightMm":null})");
                rec += R"(,"overallHeightMm":77.7)";
                auto conflict = rec;
                conflict.replace(conflict.find("mullion"), 7, "sash");
                conflict.replace(conflict.find("200,"), 3, "450");
                send(conflict, "INVALID_CONFIG");
            }
            bool commit = rec.find("configCommit") != std::string::npos;
            send(rec, commit && (rev == 4 || rev == 6) ? "INVALID_CONFIG"
                      : commit && rev == 5 ? "NOT_COMMISSIONED"
                                           : "complete");
        }
        if (rev == 2) {
            expect("\"commissioned\":false");
            send(R"("startup")", "NOT_CONFIGURED");
        } else {
            send(R"("configStatus")");
            expect("\"physicalRevision\":3");
            expect("\"commissioned\":true");
            expect(R"("sash":{"heightMm":52,"overallHeightMm":79})");
            expect(R"("mullion":{"heightMm":52,"overallHeightMm":77.7})");
        }
        assert(!ConnectorM0.enabled && !fakePins[spindle2EnPin]);
    }
    for (int i=0; i<11; ++i) step();
    send(records.front(), "STALE_REVISION");
    api.disconnect();
    connect();
    expect("\"pressurePsi\":40");
}
static void mastPatterns() {
    auto &red = *CcioMgr.PinByIndex(redMastPin);
    auto &yellow = *CcioMgr.PinByIndex(yellowMastPin);
    auto &green = *CcioMgr.PinByIndex(greenMastPin);
    auto &buzz = *CcioMgr.PinByIndex(buzzMastPin);
    const char *blink = R"("indicator","pulse":"yellow","onMs":250,"offMs":750,"count":0)";
    const char *redBlink = R"("indicator","pulse":"red","onMs":10,"offMs":50,"count":0)";
    const char *begin = R"("configBegin","revision":4,"schemaVersion":2,"layoutCount":1,"pressurePointCount":0)";
    send(blink);
    assert(yellow.active && yellow.State());
    step(250);
    assert(yellow.active && !yellow.State());
    send(begin, "BUSY");
    send(R"("configure","revision":4)", "BUSY");
    const auto starts = yellow.starts, stops = yellow.stops;
    for (auto invalid : {
        R"("indicator","pulse":"yellow","onMs":1,"offMs":1)",
        R"("indicator","pulse":"yellow","onMs":1,"offMs":1,"count":1,"green":true)",
        R"("indicator","pulse":"yellow","onMs":1,"offMs":1,"count":1,"stopPulse":"yellow")",
        R"("indicator","stopPulse":"yellow","beepMs":100)",
        R"("indicator","stopPulse":"blue")", R"("indicator","stopPulse":false)",
        R"("indicator","pulse":"yellow","onMs":1,"offMs":1,"count":false)",
        R"("indicator","pulse":"yellow","onMs":1.5,"offMs":1,"count":1)",
        R"("indicator","pulse":"yellow","onMs":1,"offMs":"1","count":1)",
        R"("indicator","pulse":"blue","onMs":1,"offMs":1,"count":1)",
        R"("indicator","onMs":10)"})
        send(invalid, "INVALID_FIELDS");
    for (auto invalid : {
        R"("indicator","pulse":"yellow","onMs":0,"offMs":1,"count":1)",
        R"("indicator","pulse":"yellow","onMs":1,"offMs":60001,"count":1)",
        R"("indicator","pulse":"yellow","onMs":1,"offMs":1,"count":-1)",
        R"("indicator","pulse":"yellow","onMs":1,"offMs":1,"count":65536)"})
        send(invalid, "OUT_OF_RANGE");
    assert(yellow.starts == starts && yellow.stops == stops && !yellow.State() && yellow.active);
    send(blink); // immediately restart an OFF phase
    send(R"("indicator","pulse":"buzzer","onMs":100,"offMs":150,"count":3)");
    send(R"("indicator","green":true)");
    assert(yellow.State() && buzz.State() && green.State());
    step(100);
    assert(!buzz.State() && buzz.active && yellow.State());
    api.disconnect();
    step(150);
    connect();
    expect(R"("indicator":{"red":false,"yellow":false,"green":true,"buzzer":true})");
    step(100);
    assert(!buzz.State() && buzz.active);
    step(150);
    assert(buzz.State());
    step(100);
    assert(!buzz.State() && !buzz.active && yellow.active);
    step(400);
    assert(yellow.State());
    step(250); // first periodic snapshot after reconnect
    expect(R"("indicator":{"red":false,"yellow":false,"green":true,"buzzer":false})");
    step(750);
    send(R"("indicator","stopPulse":"green")");
    send(R"("indicator","stopPulse":"green")");
    assert(!green.State() && yellow.State());
    send(R"("indicator","beepMs":25)");
    step(10);
    send(R"("indicator","pulse":"buzzer","onMs":60000,"offMs":60000,"count":65535)");
    step(15);
    assert(buzz.active && buzz.State() && buzz.count == 65535 && buzz.on == 60000 && buzz.off == 60000);
    send(R"("indicator","yellow":true,"beepMs":1)");
    assert(!yellow.active && yellow.State() && buzz.State());
    step(1);
    assert(!buzz.active && !buzz.State());
    send(R"("indicator","beepMs":10000)");
    send(R"("indicator","stopPulse":"buzzer")");
    assert(!buzz.active && !buzz.State());
    send(R"("indicator","yellow":false)");
    send(R"("indicator","pulse":"green","onMs":1,"offMs":1,"count":2)");
    step(1);
    assert(green.active && !green.State());
    send(begin, "BUSY");
    step(2);
    assert(!green.active && !green.State());
    send(begin);
    send(R"("configAbort","revision":4)");
    send(blink);
    send(redBlink);
    step(10);
    assert(!red.State() && red.active);
    fakePins[EstopPin] = LOW;
    step();
    assert(!red.active && red.State() && yellow.active);
    expect(R"("indicator":{"red":true,"yellow":true)");
    send(redBlink, "FAULT");
    send(R"("indicator","stopPulse":"red")");
    send(R"("indicator","red":false)");
    assert(red.State() && !red.active);
    fakePins[EstopPin] = HIGH;
    step();
    send(R"("acknowledge")");
    step(60);
    assert(!red.State() && !red.active && yellow.active);
    send(R"("indicator","stopPulse":"yellow")");
    assert(!yellow.active && !yellow.State());
    send(redBlink);
    step(10);
    assert(red.active && !red.State());
    step(50);
    assert(red.active && red.State());
    send(R"("indicator","red":false)");
    assert(!red.active && !red.State());
    CcioMgr.broken = true;
    send(blink, "FAULT");
    CcioMgr.broken = false;
    assert(!yellow.active);
}

int main() {
    initializeFake();
    fakeMs = UINT32_MAX - 990;
    connect();
    expect("\"state\":\"unconfigured\"");
    expect("\"pressurePsi\":null");
    raw(R"({"v":1,"id":1,"cmd":"startup","\u0069d":2})"
        "\n");
    expect("INVALID_JSON");
    raw(R"({"v":1,"id":01,"cmd":"startup"})"
        "\n");
    expect("INVALID_JSON");
    raw(R"({"v":1,"id":1,"cmd":"star\ud800tup"})"
        "\n");
    expect("INVALID_JSON");
    raw(R"({"v":1,"id":1,"cmd":"move","axis":"x","positionMm":1e999})"
        "\n");
    expect("INVALID_JSON");
    send(R"("configure","revision":true)", "INVALID_FIELDS");
    raw(R"({"v":1,"id":1,"cmd":"startup"})"
        "\n");
    expect("INVALID_ID");
    send(R"("unknown")", "UNKNOWN_COMMAND");
    send(R"("getPosition","axis":"x")", "INVALID_FIELDS");
    send(R"("indicator","beepMs":10001)", "OUT_OF_RANGE");
    send(R"("move","axis":"x","deltaMm":"10")", "INVALID_FIELDS");
    send(R"("configure","revision":1)");
    expect("\"revision\":1");
    send(R"("configure","revision":1)", "STALE_REVISION");
    send(R"("startup")", "NOT_CONFIGURED");
    step(999);
    send(R"("getPosition")");
    expect("\"x\":null");
    step(1);
    expect("\"type\":\"status\"");
    assert(!ConnectorM0.enabled);
    send(R"("indicator","pulse":"green","onMs":1,"offMs":1,"count":0)", "NOT_CONFIGURED");
    configureNetwork();
    mastPatterns();
    // Hold a snapshot in the send queue as multiple beam samples arrive.
    api.disconnect();
    connect();
    expect(R"("clampCommandedDown":[null,null,null,null])");
    fakePins[beam1Pin] = HIGH;
    advance(20);
    api.tick(fakeMs);
    size_t bytes = api.pending();
    assert(bytes);
    fakePins[beam2Pin] = HIGH;
    advance(20);
    api.tick(fakeMs);
    assert(bytes == api.pending());
    drain();
    expect(R"("beamBlocked":[true,false,false])");
    step();
    expect(R"("beamBlocked":[true,true,false])");
    fakePins[beam1Pin] = fakePins[beam2Pin] = LOW;
    step(20);
    send(R"("startup")", "accepted");
    simulateLasers = false; // receivers stuck clear with emitters off
    for (int i = 0; i < 22; ++i) step();
    expect("LASER_CHECK_FAILED");
    assert(!ConnectorM0.enabled && !ConnectorM1.enabled && !ConnectorM2.enabled);
    assert(fakePins[laser1Pin] && fakePins[laser2Pin] && fakePins[laser3Pin]);
    simulateLasers = true;
    send(R"("acknowledge")");
    step();
    send(R"("startup")", "accepted");
    int startup = id;
    send(R"("configBegin","revision":4,"schemaVersion":2,"layoutCount":1,"pressurePointCount":0)", "BUSY");
    send(R"("startup")", "BUSY");
    waitFor(startup);
    send(R"("getPosition")");
    expect("\"z\":-5");
    send(R"("indicator","yellow":true,"beepMs":60)");
    assert(fakePins[buzzMastPin] && fakePins[yellowMastPin]);
    api.disconnect();
    step(60);
    assert(!fakePins[buzzMastPin]);
    connect();
    send(R"("move","axis":"y","deltaMm":1,"positionMm":0)", "INVALID_FIELDS");
    send(R"("move","axis":"Y","deltaMm":1.125,"speedMmPerSec":12)", "accepted");
    waitFor(id);
    send(R"("getPosition")");
    expect("\"y\":1.125");
    ConnectorM1.holdMoves = true;
    send(R"("move","axis":"y","deltaMm":1)", "accepted");
    send(R"("cancel")");
    expect("\"result\":\"cancelled\",\"reason\":\"CANCEL\"");
    const char *jog = R"("jogStart","axis":"y","velocityMmPerSec":-1)";
    send(jog);
    send(R"("pause")");
    assert(ConnectorM1.done);
    send(R"("resume")");
    send(R"("move","axis":"y","deltaMm":1)", "accepted");
    const int moveId = id;
    send(R"("pause")", "accepted");
    assert(!ConnectorM1.done);
    ConnectorM1.done = true;
    waitFor(id);
    assert(events.find(final(moveId)) < events.find(final(id)));
    send(jog, "PAUSED");
    send(R"("resume")");
    send(jog);
    step(350);
    send(jog);
    step(499);
    assert(!ConnectorM1.done);
    step(1);
    assert(ConnectorM1.done);
    send(R"("jogStop")");
    ConnectorM1.holdMoves = false;
    send(R"("move","axis":"y","positionMm":201)", "OUT_OF_RANGE");
    send(R"("move","axis":"z","positionMm":-201)", "OUT_OF_RANGE");
    send(R"("move","axis":"x","positionMm":-250)", "accepted");
    waitFor(id);
    const int32_t startX = ConnectorM0.pos;
    send(R"("jogStart","axis":"x","velocityMmPerSec":-1)");
    assert(ConnectorM0.pos == startX - 26 * 30); // finite jog at 26 counts/s
    send(R"("jogStop")");
    send(R"("move","axis":"x","positionMm":0)", "accepted");
    waitFor(id);
    send(R"("spindle","tool":2,"rpm":1,"direction":"cw")", "OUT_OF_RANGE");
    send(R"("spindle","tool":2,"rpm":12000,"direction":"cw")");
    step(100);
    assert(fakePins[spindle2EnPin]);
    send(jog, "SPINDLE_ACTIVE");
    send(R"("spindle","tool":2,"rpm":11000,"direction":"cw")");
    assert(fakePins[spindle2EnPin]);
    send(R"("spindle","tool":2,"rpm":0)");
    step(100);
    const std::string testJog = std::string(jog) + R"(,"spindleTest":true)";
    const char *run = R"("spindle","tool":2,"rpm":12000,"direction":"cw")";
    send(std::string(jog) + R"(,"spindleTest":1)", "INVALID_FIELDS");
    send(testJog, "BUSY");
    ConnectorM1.holdMoves = true;
    for (int i = 0; i < 6; ++i) {
        ConnectorM1.pos = 0;
        send(run);
        send(testJog, "BUSY"); // enable pending
        step(100);
        send(testJog, "BUSY"); // still waiting for first RPM sample
        step();
        send(testJog);
        assert(!ConnectorM1.done && fakePins[spindle2EnPin]);
        send(jog, "SPINDLE_ACTIVE");
        send(run, "BUSY"); // never re-arm while moving
        step(350);
        send(testJog);
        step(499);
        assert(!ConnectorM1.done && fakePins[spindle2EnPin]);
        if (i == 0) step(1); // lease expiry
        if (i == 1) send(R"("jogStop")");
        if (i == 2) send(R"("pause")");
        if (i == 3) send(R"("spindle","tool":2,"rpm":0)");
        if (i == 4) {
            api.disconnect();
            connect();
        }
        if (i == 5) {
            fakePins[EstopPin] = LOW;
            step();
            expect("ESTOP");
            fakePins[EstopPin] = HIGH;
            step();
            send(R"("acknowledge")");
        }
        assert(ConnectorM1.done && !fakePins[spindle2EnPin]);
        if (i == 2) send(R"("resume")");
        step(100);
    }
    ConnectorM1.holdMoves = false;
    ConnectorM1.pos = 0;
    send(R"("loadAndMeasure","profile":"frame","leadingAngleDeg":0,"trailingAngleDeg":0)", "UNSUPPORTED_CUT");
    send(R"("loadAndMeasure","profile":"mullion","leadingAngleDeg":0,"trailingAngleDeg":0,"expectedLengthMm":0)", "OUT_OF_RANGE");
    send(R"("loadAndMeasure","profile":"mullion","leadingAngleDeg":0,"trailingAngleDeg":0,"expectedLengthMm":801)", "OUT_OF_RANGE");
    int retryId = 0;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const uint32_t requested = fakeMs;
        send(R"("loadAndMeasure","profile":"mullion","leadingAngleDeg":0,"trailingAngleDeg":0,"expectedLengthMm":300)", "accepted");
        for (int i = 0; i < 150 && ConnectorM0.velocity != 8000; ++i) step();
        assert(ConnectorM0.velocity == 8000);
        if (attempt == 0) {
            fakePins[beam2Pin] = HIGH;
            step();
            expect("BEAM_ORDER");
            fakePins[beam2Pin] = LOW;
        } else {
            retryId = id;
            if (attempt == 1) send(R"("pause")", "accepted");
            while (fakeMs - requested < 59990) step();
            assert(ConnectorM0.velocity == 8000 && !lpmRuntime.supervisorFault());
            step();
            expect(R"("state":"paused","phase":"awaitStock","activeId":)" + std::to_string(retryId));
            if (attempt == 1) expect(final(id));
            assert(events.find(final(retryId)) == std::string::npos);
            step(61000);
            assert(!ConnectorM0.velocity && ConnectorM0.enabled && !lpmRuntime.supervisorFault());
            send(R"("move","axis":"y","deltaMm":1)", "PAUSED");
            fakePins[beam1Pin] = HIGH;
            step();
            send(R"("resume")", "CAUSE_ACTIVE");
            fakePins[beam1Pin] = LOW;
            step();
            if (attempt == 1) {
                send(R"("cancel")");
                expect(R"("result":"cancelled","reason":"CANCEL")");
            } else if (attempt == 2) {
                api.disconnect();
                connect();
                expect(R"("state":"paused","phase":null,"activeId":null)");
                send(R"("resume")");
                step();
                assert(ConnectorM0.velocity == 0);
            } else {
                send(R"("resume")");
                for (int j = 0; j < 100 && !ConnectorM0.velocity; ++j) step();
                assert(ConnectorM0.velocity == 8000);
            }
            continue;
        }
        step();
        assert(!ConnectorM0.enabled && !lpmRuntime.linealReferenceValid());
        send(R"("acknowledge")");
        step();
    }
    completeLoad(retryId);
    expect("\"loadId\":1");
    send(hole(2), "WRONG_LOAD");
    send(hole(1,301), "JOB_CHANGED");
    send(hole(), "accepted");
    int drill = id;
    send(R"("getPosition")");
    expect("\"leadingXmm\":");
    waitFor(drill);
    assert(ConnectorM2.pos == 480 && fakePins[spindle2EnPin]);
    send(hole(), "accepted");
    assert(fakePins[spindle2EnPin]);
    drill = id;
    send(R"("pause")", "accepted");
    waitFor(id);
    assert(events.find(final(drill)) < events.find(final(id)));
    assert(!fakePins[spindle2EnPin] && ConnectorM2.pos == 480);
    send(hole(), "PAUSED");
    send(R"("resume")");
    send(hole(), "accepted");
    for (int i = 0; i < 100 && ConnectorM2.pos != 800; ++i)
        step();
    assert(ConnectorM2.pos == 800);
    api.disconnect();
    for (int i = 0; i < 20; ++i)
        step();
    connect();
    expect("\"state\":\"paused\"");
    send(R"("cancel")", "PAUSED");
    assert(ConnectorM2.pos == 480 && !fakePins[spindle2EnPin]);
    send(R"("resume")");
    send(hole(), "accepted");
    waitFor(id);
    // Change drives. No repositioning or enable until the coast interval ends.
    send(hole(1, 300, 1), "accepted");
    assert(!fakePins[spindle2EnPin]);
    for (int i = 0; i < 9; ++i) {
        step();
        assert(!fakePins[spindle1EnPin] && ConnectorM2.pos == 480);
    }
    for (int i = 0; i < 150 && events.find(final(id)) == std::string::npos; ++i) {
        if (fakePins[spindle1EnPin]) {
            fakePins[spindle1RPMPin] = LOW;
            lpmRpm1Interrupt();
            fakeUs += 1250;
            fakePins[spindle1RPMPin] = HIGH;
            lpmRpm1Interrupt();
        }
        step();
    }
    expect(final(id));
    assert(fakePins[spindle1EnPin] && ConnectorM2.pos == 560); // (3 + 1 - 0.5) mm
    send(hole(), "accepted");
    waitFor(id);
    assert(!fakePins[spindle1EnPin]);
    for (int i = 0; i < 999; ++i)
        step();
    assert(fakePins[spindle2EnPin]);
    step();
    assert(!fakePins[spindle2EnPin]);
    for (int i = 0; i < 10; ++i)
        step();
    send(R"("findEnd","end":"leading")", "accepted");
    for (int i = 0; i < 300 && events.find(final(id)) == std::string::npos; ++i) {
        fakePins[beam3Pin] = ConnectorM0.velocity == 10;
        if (ConnectorM0.velocity == 10) ConnectorM0.pos += 30;
        step();
    }
    expect(final(id));
    assert(ConnectorM0.pos == 1950);
    auto crossB2 = [](int edge, int offset) {
        fakePins[beam2Pin] = HIGH;
        for (int i = 0; i < 300 && events.find(final(id)) == std::string::npos; ++i) {
            const int v = ConnectorM0.velocity;
            if (v == 2000) {
                assert(ConnectorM0.pos < edge && ConnectorM0.pos >= edge - 35);
                ConnectorM0.pos = edge;
            }
            if (v == 10) ConnectorM0.pos = edge + offset;
            fakePins[beam2Pin] = ConnectorM0.pos < edge;
            step();
            if (events.find("TRAILING_MISMATCH") != std::string::npos) return;
        }
    };
    auto farHole = hole();
    farHole.replace(farHole.find("10,"), 2, "151");
    send(farHole, "accepted");
    crossB2(5347, 0);
    expect(final(id));
    assert(fakePins[spindle2EnPin]);
    send(farHole, "accepted");
    waitFor(id); // same load, no second reference needed
    send(hole(1, 302), "JOB_CHANGED");
    send(R"("findEnd","end":"trailing")", "accepted");
    crossB2(5347, 2);
    expect("TRAILING_MISMATCH");
    expect(R"("ejectRequired":true)");
    expect(R"("trailingErrorMm":)");
    assert(!lpmRuntime.supervisorFault() && ConnectorM0.pos == 5349);
    send(R"("resume")", "EJECT_REQUIRED");
    send(farHole, "EJECT_REQUIRED");
    fakePins[beam2Pin] = HIGH;
    ConnectorM0.holdMoves = true;
    bool sawFast = false, sawRelease = false;
    send(R"("eject","loadId":1)", "accepted");
    for (int i = 0; i < 100 && events.find(final(id)) == std::string::npos; ++i) {
        fakePins[beam3Pin] = LOW;
        if (ConnectorM0.pos >= 5348) fakePins[beam2Pin] = LOW;
        step();
        if (!ConnectorM0.done && !sawFast) {
            sawFast = true;
            assert(ConnectorM0.pos > 6000 && ConnectorM0.pos < 6417);
            // Fake Move jumps to target. Sample before the braking trigger,
            // then after it, without reporting a completed fast move.
            ConnectorM0.pos = 5480;
        } else if (!ConnectorM0.done && !sawRelease) {
            if (ConnectorM0.pos == 5480) ConnectorM0.pos = 6060;
            else {
                assert(ConnectorM0.pos >= 6683 && ConnectorM0.pos <= 6685);
                assert(ConnectorM0.velocityLimit == 1000);
                sawRelease = true;
                ConnectorM0.holdMoves = false;
                ConnectorM0.done = true;
            }
        }
    }
    expect(final(id));
    assert(sawFast && sawRelease);
    assert(!lpmRuntime.linealReferenceValid() && !lpmRuntime.commandedClamps());
    load(true);
    send(hole(2), "LENGTH_MISMATCH");
    send(hole(2, 302), "LENGTH_MISMATCH");
    send(hole(2), "LENGTH_MISMATCH");
    assert(!fakePins[spindle2EnPin]);
    send(R"("pause")");
    send(R"("cancel")");
    step();
    expect(R"("ejectRequired":true)");
    send(hole(2), "EJECT_REQUIRED");
    send(R"("eject","loadId":2)", "accepted");
    send(R"("cancel")");
    expect("cancelled");
    step();
    expect("INTERRUPTED");
    send(R"("acknowledge")");
    step();
    load();
    send(hole(3), "accepted");
    send(R"("pause")", "accepted");
    send(R"("cancel")", "accepted");
    fakePins[EstopPin] = LOW;
    step();
    for (int rid : {id - 2, id - 1, id})
        expect("\"id\":" + std::to_string(rid) + ",\"result\":\"failed\",\"reason\":\"ESTOP\"");
    expect("\"fault\":\"ESTOP\"");
    assert(!ConnectorM0.enabled && !fakePins[spindle2EnPin]);
    send(R"("acknowledge")", "CAUSE_ACTIVE");
    fakePins[EstopPin] = HIGH;
    step();
    ConnectorM0.staleHlfb = true;
    send(R"("acknowledge")", "CAUSE_ACTIVE");
    assert(!ConnectorM0.enabled);
    ConnectorM0.staleHlfb = false;
    ConnectorM0.alert.bit.MotorFaulted = true;
    send(R"("acknowledge")", "CAUSE_ACTIVE");
    assert(ConnectorM0.alert.bit.MotorFaulted && !ConnectorM0.enabled);
    ConnectorM0.alert.reg = 0; // independent simulated service, not cleared by acknowledge
    ConnectorM0.alert.bit.MotionCanceledMotorDisabled = true;
    const int retainedX = ConnectorM0.pos;
    send(R"("acknowledge")");
    assert(ConnectorM0.alert.reg == 0);
    ConnectorM0.status.bit.ReadyState = MotorDriver::MOTOR_ENABLING;
    step();
    expect(R"("recovering":true)");
    assert(!lpmRuntime.permitted());
    send(R"("startup")", "BUSY");
    ConnectorM0.status.bit.ReadyState = MotorDriver::MOTOR_READY;
    ConnectorM1.hlfb = MotorDriver::HLFB_HAS_MEASUREMENT;
    step();
    send(R"("move","axis":"y","deltaMm":1)", "BUSY");
    send(R"("resume")", "BUSY");
    ConnectorM1.hlfb = MotorDriver::HLFB_ASSERTED;
    ConnectorM2.status.bit.StepsActive = true;
    step();
    send(hole(), "BUSY");
    ConnectorM2.status.bit.StepsActive = false;
    step();
    expect(R"("recovering":false)");
    assert(ConnectorM0.pos == retainedX && lpmRuntime.permitted());
    send(hole(), "NO_LOAD");
    load();
    // The same +35% reading is acceptable normally but violates the
    // synthetic feed-only limit after its independent 20 ms deadline.
    ConnectorM2.hlfb = MotorDriver::HLFB_HAS_MEASUREMENT;
    ConnectorM2.torque = 35;
    for (int i = 0; i < 4; ++i)
        step();
    assert(lpmRuntime.torqueStatus(2) == TorqueStatus::InRange);
    ConnectorM2.hlfb = MotorDriver::HLFB_ASSERTED;
    send(hole(4), "accepted");
    for (int i = 0; i < 100 && ConnectorM2.pos != 800; ++i)
        step();
    assert(ConnectorM2.pos == 800);
    ConnectorM2.hlfb = MotorDriver::HLFB_HAS_MEASUREMENT;
    step();
    step();
    assert(lpmRuntime.torqueStatus(2) == TorqueStatus::OutOfRange);
    step();
    expect("TORQUE");
    assert(!ConnectorM2.enabled && !fakePins[spindle2EnPin]);
    ConnectorM2.hlfb = MotorDriver::HLFB_ASSERTED;
    send(R"("acknowledge")");
    step();
    for (int i = 0; i < 10; ++i)
        step();
    fakePins[beam1Pin] = fakePins[beam2Pin] = fakePins[beam3Pin] = LOW;
    step();
    ConnectorM1.holdMoves = true;
    send(R"("move","axis":"y","deltaMm":1)", "accepted");
    api.disconnect();
    step();
    connect();
    expect("LINK_LOST");
    assert(ConnectorM1.done && !ConnectorM1.enabled);
    send(R"("acknowledge")");
    step();
    send(R"("move","axis":"y","deltaMm":1)", "accepted");
    fakeAnalog[manifoldPressurePin] = 4500;
    step();
    expect("LOW_PRESSURE");
    assert(!ConnectorM1.enabled);
    fakeAnalog[manifoldPressurePin] = 5000;
    send(R"("acknowledge")", "CAUSE_ACTIVE");
    for (int i=0; i<11; ++i) step();
    send(R"("acknowledge")");
    step();
    ConnectorM1.holdMoves = false;
    load();
    step();
    step();
    send(R"("move","axis":"y","deltaMm":1)", "LOADED");
    send(R"("move","axis":"y","deltaMm":1,"tool":2)", "INVALID_FIELDS");
    send(R"("move","axis":"y","deltaMm":1,"tool":2,"loadId":5)", "INVALID_FIELDS");
    send(R"("move","axis":"y","deltaMm":1,"tool":2,"loadId":4,"speedMmPerSec":1)", "WRONG_LOAD");
    const std::string touch = R"("move","tool":2,"loadId":5,"speedMmPerSec":1,"deltaMm":0.1,"axis":)";
    send(touch + R"("y")", "OUT_OF_RANGE");
    allowStep = true;
    send(R"("move","axis":"y","deltaMm":2,"tool":2,"loadId":5,"speedMmPerSec":1)", "OUT_OF_RANGE");
    for (auto axis : {R"("x")", R"("y")", R"("z")"}) {
        send(touch + axis, "accepted");
        waitFor(id);
        assert(!fakePins[spindle1EnPin] && !fakePins[spindle2EnPin] && !fakePins[spindle3EnPin]);
        send(R"("getPosition")");
    }
    send(hole(5), "JOB_CHANGED");
    ConnectorM1.holdMoves = true;
    send(touch + R"("y")", "accepted");
    send(R"("cancel")");
    step();
    expect("INTERRUPTED");
    api.disconnect();
    connect();
    send(R"("acknowledge")");
    step();
    ConnectorM1.holdMoves = false;
    load();
    expect(R"("targetLeadingXmm":null)");
    send(hole(6), "accepted");
    const int drilling = id;
    ConnectorM0.holdMoves = true;
    const int initialX = ConnectorM0.pos;
    for (int i = 0; i < 100 && ConnectorM0.done; ++i) step();
    assert(!ConnectorM0.done && ConnectorM0.pos < initialX);
    int target = ConnectorM0.pos;
    ConnectorM0.pos = (target + initialX) / 2;
    ConnectorM0.velocity = -100;
    for (int i = 0; i < 3; ++i) step();
    expect(R"("linealMotion":{"velocityMmPerSec":-)");
    assert(events.find(R"("targetLeadingXmm":null)") == std::string::npos);
    ConnectorM0.pos = target;
    ConnectorM0.velocity = 0;
    ConnectorM0.done = true;
    ConnectorM0.holdMoves = false;
    for (int i = 0; i < 100 && ConnectorM2.pos != 800; ++i) step();
    assert(ConnectorM2.pos == 800);
    ConnectorM2.done = false;
    ConnectorM2.pos = 640;
    ConnectorM2.velocity = 64;
    send(R"("pause")", "accepted");
    const int pause = id;
    send(R"("cancel")", "accepted");
    const int cancelling = id;
    step();
    expect(R"("cancelPending":true)");
    expect(R"("zMotion":{"velocityMmPerSec":0.4,"targetZmm":5})");
    assert(fakePins[spindle2EnPin] && events.find(final(id)) == std::string::npos);
    send(R"("cancel")", "BUSY");
    ConnectorM2.pos = 800;
    ConnectorM2.velocity = 0;
    ConnectorM2.done = true;
    waitFor(cancelling);
    step();
    assert(events.find(final(drilling)) < events.find(final(pause)) &&
           events.find(final(pause)) < events.find(final(cancelling)));
    expect(R"("ejectRequired":true)");
    assert(ConnectorM2.pos == 480 && !fakePins[spindle2EnPin] && !lpmRuntime.supervisorFault());
    api.disconnect();
    connect();
    expect(R"("ejectRequired":true)");
    send(R"("resume")", "EJECT_REQUIRED");
    send(hole(6), "EJECT_REQUIRED");
    send(R"("eject","loadId":6)", "accepted");
    for (int i = 0; i < 100 && events.find(final(id)) == std::string::npos; ++i) {
        fakePins[beam3Pin] = LOW;
        if (ConnectorM0.pos > target) fakePins[beam2Pin] = LOW;
        step();
    }
    expect(final(id));
    assert(!lpmRuntime.linealReferenceValid());
    // Losing the connection cannot turn a cancelled job into a resumable one.
    load();
    send(hole(7), "accepted");
    for (int i = 0; i < 100 && ConnectorM2.pos != 800; ++i) step();
    assert(ConnectorM2.pos == 800);
    send(R"("cancel")", "accepted");
    api.disconnect();
    for (int i = 0; i < 20; ++i) step();
    connect();
    expect(R"("ejectRequired":true)");
    assert(ConnectorM2.pos == 480 && !fakePins[spindle2EnPin]);
    assert(events.find("result") == std::string::npos);
    send(R"("resume")", "EJECT_REQUIRED");
    for (int i = 0; i < 511; ++i)
        assert(api.receive(' ', fakeMs));
    assert(!api.receive(' ', fakeMs) && api.stalled(fakeMs));
    api.disconnect();
    assert(sawClampDown && sawBlocked && sawUnknown);
    transport();
}
