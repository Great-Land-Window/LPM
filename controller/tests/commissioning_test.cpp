#include <assert.h>
#include <string.h>
#include "fakes/ClearCore.h"
uint32_t fakeMs=0, fakeUs=0;
int fakePins[64]{}, fakeAnalog[64]{};
InputManager InputMgr;
Input ConnectorA9(CLEARCORE_PIN_A9), ConnectorA10(CLEARCORE_PIN_A10);
Input ConnectorA11(CLEARCORE_PIN_A11), ConnectorA12(CLEARCORE_PIN_A12);
MotorDriver ConnectorM0,ConnectorM1,ConnectorM2;
ComPort ConnectorCOM0;
CCIOManager CcioMgr;
#include "../LPM_Commissioning/axis_parameters.h"
#include "../LPM_Commissioning/pin_definitions.h"
#include "../LPM_Commissioning/commissioning.h"

static char answer[512], token[32];
void query(Commissioning &s,const char *cmd,const char *expected) {
    const int len=s.query(cmd,answer,sizeof answer);
    assert(len>0 && len<512 && strstr(answer,expected));
    assert(!ConnectorM0.enabled && !ConnectorM1.enabled && !ConnectorM2.enabled);
    assert(!fakePins[spindle1EnPin] && !fakePins[spindle2EnPin] && !fakePins[spindle3EnPin]);
}
void advance(Commissioning &s,int ms=10,bool connected=true) {
    fakeMs+=ms; fakeUs+=ms*1000;
    CcioMgr.tick();
    s.tick(fakeMs,connected);
}
void observe(Commissioning &s) {
    fakePins[EstopPin]=0;
    for(int i=0;i<28;++i) advance(s);
    query(s,"observe-stop","IO3=0");
    fakePins[EstopPin]=1;
    for(int i=0;i<28;++i) advance(s);
    query(s,"observe-release","IO3=1");
}
void arm(Commissioning &s,const char *cmd) {
    query(s,cmd,"Confirm");
    auto p=strstr(answer,"run ");
    assert(p && strlen(p)==12);
    memcpy(token,p,10);
    token[10]=0;
}
int main() {
    Commissioning passive(CommissionBank::INPUTS);
    passive.begin();
    observe(passive);
    query(passive,"help","read only");
    query(passive,"arm red","ERR");
    query(passive,"check-empty","ERR");
    query(passive,"hlfb","482 Hz");
    query(passive,"watch","Sampling");
    fakePins[EstopPin]=0;
    advance(passive);
    fakePins[EstopPin]=1;
    for(int i=0;i<999;++i) advance(passive);
    query(passive,"report","complete transitions IO3=2");
    assert(!CcioMgr.OutputPulsesActive());
    Commissioning m(CommissionBank::MAST);
    m.begin();
    advance(m);
    query(m,"observe-release","ERR");
    query(m,"arm green","ERR");
    observe(m);
    query(m,"arm b0","ERR");
    arm(m,"arm green");
    query(m,"run 0","ERR");
    query(m,token,"ERR");
    arm(m,"arm green");
    for(int i=0;i<100;++i) advance(m,100);
    query(m,token,"ERR");
    arm(m,"arm green");
    query(m,token,"Requested");
    assert(fakePins[greenMastPin]);
    query(m,"arm buzz","ERR");
    query(m,token,"ERR");
    fakePins[EstopPin]=0;
    advance(m);
    assert(!CcioMgr.OutputPulsesActive());
    observe(m);
    arm(m,"arm buzz");
    query(m,token,"Requested");
    advance(m,100);
    assert(!fakePins[buzzMastPin]);
    arm(m,"arm yellow");
    query(m,token,"Requested");
    advance(m,101);
    assert(!CcioMgr.OutputPulsesActive());
    observe(m);
    arm(m,"arm red");
    query(m,token,"Requested");
    advance(m,10,false);
    assert(!CcioMgr.OutputPulsesActive());
    Commissioning optics(CommissionBank::OPTICS);
    optics.begin();
    observe(optics);
    arm(optics,"arm laser2");
    query(optics,token,"ERR expected all dark");
    fakePins[beam1Pin]=fakePins[beam2Pin]=fakePins[beam3Pin]=1;
    arm(optics,"arm laser2");
    query(optics,token,"Requested");
    assert(fakePins[laser2Pin] && !fakePins[laser1Pin] && !fakePins[laser3Pin]);
    fakePins[beam2Pin]=0;
    for(int i=0;i<5;++i) advance(optics,100);
    assert(!fakePins[laser2Pin]);
    fakePins[beam2Pin]=1;
    for(int i=0;i<3;++i) advance(optics,100);
    query(optics,"outputs","receiver matched");
    Commissioning dry(CommissionBank::DRY_CLAMP);
    dry.begin();
    observe(dry);
    query(dry,"arm b4","ERR");
    arm(dry,"arm b3");
    query(dry,token,"Requested");
    assert(fakePins[clampPins[3]]);
    query(dry,"stop","Cancelled");
    assert(!CcioMgr.OutputPulsesActive());
    observe(dry);
    arm(dry,"arm b0");
    query(dry,token,"Requested");
    CcioMgr.broken=true;
    advance(dry);
    CcioMgr.broken=false;
    advance(dry);
    query(dry,"status","LOCKED");
    assert(!CcioMgr.OutputPulsesActive());
}
