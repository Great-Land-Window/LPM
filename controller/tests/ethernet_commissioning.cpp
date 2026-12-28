#define LPM_ETHERNET_COMMISSIONING
#include <cassert>
#include <string>
#include <fstream>
#define CHECK(x) assert(x)
#include "runtime_fixture.h"
#include "../LPM/machine_ethernet.h"
#include "../LPM/commissioning_monitor.h"

static bool forbidden(const ConfigImage &) { assert(false); return true; }
static MachineSession session(lpmRuntime,forbidden);
static int id;
static void locked() {
    assert(!ConnectorM0.enabled && !ConnectorM1.enabled && !ConnectorM2.enabled);
    assert(!fakePins[power4hubPin] && !fakePins[airBurstPin]);
    assert(!fakePins[spindle1EnPin] && !fakePins[spindle2EnPin] && !fakePins[spindle3EnPin]);
    for (auto pin : clampPins) assert(!fakePins[pin]);
}
static std::string drain() {
    locked();
    auto size=session.pending();
    std::string data((const char *)session.bytes(),size);
    if (size) std::fputs(data.c_str(),stdout);
    session.consume(size);
    return data;
}
static std::string send(const std::string &body, const char *expected="complete") {
    const std::string line="{\"v\":1,\"id\":"+std::to_string(++id)+",\"cmd\":"+body+"}\n";
    for (char c:line) assert(session.receive(c,fakeMs));
    auto reply=drain();
    if (reply.find(expected)==std::string::npos) {
        fprintf(stderr,"%s -> %s",line.c_str(),reply.c_str());
        assert(false);
    }
    return reply;
}
static void step() {
    fakePins[beam1Pin]=!fakePins[laser1Pin];
    fakePins[beam2Pin]=!fakePins[laser2Pin];
    fakePins[beam3Pin]=!fakePins[laser3Pin];
    advance();
    session.tick(fakeMs);
    drain();
}
int main() {
    initializeFake();
    assert(!lpmRuntime.configure(fixture()));
    fakePins[EstopPin]=LOW;
    step();
    session.begin(fakeMs);
    auto status=drain();
    assert(status.find("\"pressureMv\":5000")!=std::string::npos);
    assert(status.find("\"motorEnabled\":[false,false,false]")!=std::string::npos);
    assert(status.find("mast-only-")!=std::string::npos);
    send(R"("indicator","yellow":true)","FAULT");
    assert(fakePins[redMastPin] && !fakePins[yellowMastPin]);
    fakePins[EstopPin]=HIGH;
    step();
    send(R"("acknowledge")");
    for (int i=0;i<100;++i) step();
    assert(!strcmp(lpmRuntime.opticsResult(),"pass"));
    auto cfg=send(R"("configStatus")");
    assert(cfg.find("\"mastCommissioning\":true")!=std::string::npos);
    assert(cfg.find("\"commissioned\":false")!=std::string::npos);
    send(R"("indicator","green":true,"beepMs":100)");
    assert(fakePins[greenMastPin] && fakePins[buzzMastPin]);
    for (int i=0;i<12;++i) step();
    assert(fakePins[greenMastPin] && !fakePins[buzzMastPin]);
    session.disconnect();
    assert(!fakePins[greenMastPin]);
    session.begin(fakeMs);
    drain();
    std::ifstream records("controller/tests/synthetic-config.ndjson");
    std::string rec;
    int count=0;
    while(std::getline(records,rec)) {
        rec.pop_back();
        send(rec.substr(rec.find("\"cmd\":")+6));
        ++count;
    }
    assert(count==27);
    send(R"("configStatus")","\"commissioned\":false");
    send(R"("startup")","NOT_COMMISSIONED");
    send(R"("jogStart","axis":"x","velocityMmPerSec":1)","NOT_COMMISSIONED");
    send(R"("spindle","tool":1,"rpm":1000,"direction":"cw")","NOT_COMMISSIONED");
    send(R"("indicator","pulse":"yellow","onMs":100,"offMs":100,"count":0)");
    assert(fakePins[yellowMastPin]);
    fakePins[EstopPin]=LOW;
    step();
    assert(!fakePins[yellowMastPin] && fakePins[redMastPin]);
    CommissioningMonitor monitor(lpmRuntime);
    char out[512];
    monitor.query("status",out,sizeof out);
    assert(strstr(out,"R/Y/G/buzz=1000"));
    monitor.query("arm laser1",out,sizeof out);
    assert(strstr(out,"Read only"));
    locked();
}
