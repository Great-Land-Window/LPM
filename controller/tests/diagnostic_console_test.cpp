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
#include <string.h>
#include "../LPM/axis_parameters.h"
#include "../LPM/pin_definitions.h"
#include "../LPM/bench_diagnostics.h"

struct Usb {
    const char *rx="";
    char tx[1024]{};
    size_t count=0;
    bool open=true;
    int space=32;
    operator bool() const { return open; }
    int available() { return *rx!=0; }
    int read() { return *rx++; }
    int availableForWrite() { return space; }
    int write(uint8_t c) { CHECK(space>0 && count+1<sizeof tx); tx[count++]=c; tx[count]=0; return 1; }
} usb;
DiagnosticConsole console;
BenchDiagnostics bench;
static void step() {
    const size_t in=strlen(usb.rx), out=usb.count;
    bench.tick(fakeMs);
    console.service(usb,bench,fakeMs);
    CHECK(in-strlen(usb.rx)<=24 && usb.count-out<=32);
}
static const char *send(const char *input) {
    usb.rx=input;
    usb.count=0;
    usb.tx[0]=0;
    for(int i=0;i<64;++i) step();
    CHECK(!*usb.rx);
    return usb.tx;
}
int main() {
    bench.begin();
    fakePins[beam2Pin]=1;
    fakeAnalog[manifoldPressurePin]=3100;
    fakeAnalog[spindle2RPMPin]=5000;
    CHECK(strstr(send("status\r\n"),"motion unavailable"));
    CHECK(strstr(send("pressure\r"),"3100 mV"));
    fakeAnalog[manifoldPressurePin]=1996;
    CHECK(strstr(send("pressure\n"),"4000 uA"));
    fakeAnalog[manifoldPressurePin]=9980;
    CHECK(strstr(send("pressure\n"),"20000 uA"));
    CHECK(strstr(send("inputs\nbeams\n"),"C7/C6/C5=010"));
    CHECK(strstr(send("position\ntorque\n"),"torque X/Y/Z=N/A"));
    CHECK(strstr(send("check-empty\n"),"ERR"));
    CHECK(strstr(send("start\n"),"ERR"));
    CHECK(!strcmp(send("abcdefghijklmnopqrstuvwxyz0123456789status\n"),"ERR invalid line\r\n"));
    CHECK(!strcmp(send("sta\ttus\n"),"ERR invalid line\r\n"));
    CHECK(send("sta")[0]==0);
    fakeMs=2000;
    CHECK(!strcmp(send("tus\n"),"ERR invalid line\r\n"));
    usb.space=0;
    CHECK(send("help\n")[0]==0);
    usb.space=32;
    CHECK(strstr(send(""),"LPM bench v1"));
    send("sta"); usb.open=false; step(); usb.open=true;
    CHECK(strstr(send("tus\n"),"ERR"));
    pulse1.edge(false,UINT32_MAX-99);
    pulse1.edge(true,1150);
    pulse1.edge(false,2400);
    fakeUs=2400;
    auto rpm=send("rpm\n");
    CHECK(strstr(rpm,"logical_low_us=1250 logical_high_us=1250 period_us=2500 provisional_low_rpm=12000"));
    CHECK(strstr(rpm,"5000 mV estimated_rpm=12000"));
    CHECK(strstr(rpm,"S3 no fresh pulse"));
    fakeMs+=500;
    CHECK(strstr(send("rpm\n"),"S1 no fresh pulse"));
    fakeMs=UINT32_MAX-50;
    CHECK(strstr(send("pressure-sample\n"),"Sampling"));
    CHECK(strstr(send("pressure-sample\n"),"ERR"));
    for(int i=0;i<50;++i) {
        fakeMs+=10;
        fakeAnalog[manifoldPressurePin]=4499+2*(i%2);
        step();
    }
    CHECK(strstr(send("pressure\n"),"min_mV=4499 mean_mV=4500 max_mV=4501"));
    send("pressure-sample\n");
    fakeAnalog[manifoldPressurePin]=-1;
    fakeMs+=10;
    step();
    fakeAnalog[manifoldPressurePin]=4500;
    CHECK(strstr(send("pressure\n"),"no valid sample set"));
    CcioMgr.broken=true;
    CHECK(strstr(send("beams\n"),"C7/C6/C5=N/A"));
    CHECK(strstr(send("faults\n"),"CCIO=unavailable"));
    CHECK(!ConnectorM0.enabled && !ConnectorM1.enabled && !ConnectorM2.enabled);
    for(int i=0;i<64;++i) CHECK(fakePins[i]==(i==beam2Pin));
}
