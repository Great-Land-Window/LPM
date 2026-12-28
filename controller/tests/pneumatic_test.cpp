#define LPM_ETHERNET_COMMISSIONING
#define LPM_PNEUMATIC_TEST
#include <cassert>
#include <string>
#define CHECK(x) assert(x)
#include "runtime_fixture.h"
#include "../LPM/machine_ethernet.h"

static MachineSession session(lpmRuntime);
static std::string drain() {
    assert(!fakePins[power4hubPin]);
    assert(!ConnectorM0.enabled && !ConnectorM1.enabled && !ConnectorM2.enabled);
    assert(!fakePins[spindle1EnPin] && !fakePins[spindle2EnPin] && !fakePins[spindle3EnPin]);
    std::string s((const char *)session.bytes(),session.pending());
    session.consume(session.pending());
    return s;
}
static void step(unsigned ms=10) {
    fakePins[beam1Pin]=!fakePins[laser1Pin];
    fakePins[beam2Pin]=!fakePins[laser2Pin];
    fakePins[beam3Pin]=!fakePins[laser3Pin];
    advance(ms);
    session.tick(fakeMs);
    drain();
}
static std::string request(const std::string &body, const char *expected="complete") {
    static int id;
    auto line="{\"v\":1,\"id\":"+std::to_string(++id)+",\"cmd\":"+body+"}\n";
    for (char c:line) assert(session.receive(c,fakeMs));
    auto s=drain();
    assert(s.find(expected)!=std::string::npos);
    return s;
}
static void set(int output, bool on, const char *expected="complete") {
    auto s=request("\"pneumaticTest\",\"output\":"+std::to_string(output)+",\"on\":"+(on?"true":"false"),expected);
    if (output && output<=9 && !strcmp(expected,"complete")) {
        JsonDocument d;
        assert(!deserializeJson(d,s.substr(s.find('\n')+1)));
        auto values=d["pneumaticTest"].as<JsonArrayConst>();
        assert(values.size()==9 && values[output-1].is<bool>() && values[output-1].as<bool>()==on);
        for (unsigned i=0;i<9;++i)
            assert(values[i].as<bool>()==bool(fakePins[i==8?airBurstPin:clampPins[i]]));
    }
}
static void off() {
    for (auto pin:clampPins) assert(!fakePins[pin]);
    assert(!fakePins[airBurstPin]);
}
int main() {
    initializeFake();
    assert(!lpmRuntime.configure(fixture()));
    session.begin(fakeMs);
    assert(drain().find(R"("pneumaticTest":[null,null,null,null,null,null,null,null,null])")!=std::string::npos);
    request(R"("configStatus")",R"("pneumaticTest":true)");
    set(1,true,"NOT_READY");
    for (int i=0;i<100;++i) step();
    set(10,true,"OUT_OF_RANGE");
    set(-1,true,"OUT_OF_RANGE");
    request(R"("pneumaticTest","output":1.5,"on":true)","INVALID_FIELDS");
    request(R"("pneumaticTest","output":1,"on":1)","INVALID_FIELDS");
    request(R"("pneumaticTest","output":1,"on":true,"extra":0)","INVALID_FIELDS");
    const char *begin=R"("configBegin","revision":2,"schemaVersion":2,"layoutCount":2,"pressurePointCount":3)";
    request(begin);
    set(1,true,"BUSY");
    request(R"("configAbort","revision":2)");
    request(R"("startup")","NOT_COMMISSIONED");
    request(R"("jogStart","axis":"y","velocityMmPerSec":1)","NOT_COMMISSIONED");
    off();
    for (int i=0;i<8;++i) {
        set(i+1,true);
        assert(fakePins[clampPins[i]]);
        set(i+1,false);
        off();
    }
    fakeMs=UINT32_MAX-1000;
    set(8,true);
    request(begin,"BUSY");
    set(9,true);
    step(2000);
    set(0,true);
    step(2000);
    assert(fakePins[airBurstPin] && fakePins[clampPins[7]]);
    step(999);
    assert(fakePins[airBurstPin] && fakePins[clampPins[7]]);
    step(1);
    off();
    set(0,true);
    off();
    set(1,true);
    set(0,false);
    off();
    set(9,true);
    session.disconnect();
    off();
    session.begin(fakeMs);
    drain();
    set(7,true);
    fakePins[beam1Pin]=HIGH;
    advance();
    session.tick(fakeMs);
    drain();
    off();
    set(1,true,"NOT_READY");
    step();
    set(7,true);
    fakePins[EstopPin]=LOW;
    step();
    off();
    set(1,true,"NOT_READY");
    fakePins[EstopPin]=HIGH;
    step();
    request(R"("acknowledge")");
    set(1,true,"NOT_READY");
    for (int i=0;i<100;++i) step();
    off();
    set(1,true);
    set(9,true);
    CcioMgr.broken=true;
    step();
    off();
    CcioMgr.broken=false;
    step();
    set(1,true,"NOT_READY");
    session.disconnect();

    // Separate runtime for fresh TCP clients following a latched fault.
    ClearCoreRuntime machine;
    machine.initialize();
    MachineEthernet net(machine);
    net.begin();
    auto service=[&] {
        fakePins[beam1Pin]=!fakePins[laser1Pin];
        fakePins[beam2Pin]=!fakePins[laser2Pin];
        fakePins[beam3Pin]=!fakePins[laser3Pin];
        fakeMs+=10;
        machine.tick(fakeMs);
        net.service(fakeMs);
    };
    for (int i=0;i<100;++i) service();
    FakeSocket first,second;
    incomingSocket=&first;
    first.input="{\"v\":1,\"id\":1,\"cmd\":\"pneumaticTest\",\"output\":9,\"on\":true}\n";
    for (int i=0;i<15;++i) service();
    assert(fakePins[airBurstPin]);
    first.lostState=true;
    incomingSocket=&second;
    second.input="{\"v\":1,\"id\":1,\"cmd\":\"pneumaticTest\",\"output\":0,\"on\":true}\n";
    for (int i=0;i<15;++i) { service(); off(); }
    assert(second.output.find("\"result\":\"complete\"")!=std::string::npos);
    second.input="{\"v\":1,\"id\":2,\"cmd\":\"pneumaticTest\",\"output\":1,\"on\":true}\n";
    for (int i=0;i<15;++i) service();
    assert(fakePins[clampPins[0]]);
    Ethernet.link=LinkOFF;
    service();
    off();
}
