#pragma once
#include "diagnostic_console.h"

// USB observation only. Do not parse or forward HMI commands here.
class CommissioningMonitor {
    ClearCoreRuntime &runtime;
public:
    explicit CommissioningMonitor(ClearCoreRuntime &machine) : runtime(machine) {}
    int query(const char *cmd, char *out, size_t n) {
        const bool link = ccioBoardCount == 3 && !CcioMgr.LinkBroken();
        if (!strcmp(cmd,"status")) {
            char mast[]="----";
            if (link) for (unsigned i=0;i<4;++i) {
                auto pin=Mast::pin(i);
                if (pin) mast[i]=pin->State()?'1':'0';
            }
            return snprintf(out,n,"LPM Ethernet %s | CCIO=%d link=%s IO3=%d | Ethernet=%s | fault=%d | R/Y/G/buzz=%s | optics=%s channel=%u | motor/spindle commands locked\r\n",
                pneumaticBench?"pneumatic-test":"mast-only",int(ccioBoardCount),link?"OK":"FAULT",int(digitalRead(EstopPin)),
                Ethernet.linkStatus()==LinkON?"up":"down/unknown",int(runtime.currentFault()),mast,
                runtime.opticsResult(),runtime.opticsChannel());
        }
        if (!strcmp(cmd,"inputs")) {
            char beams[]="---";
            if (link) {
                beams[0]=beam1()?'1':'0'; beams[1]=beam2()?'1':'0'; beams[2]=beam3()?'1':'0';
            }
            return snprintf(out,n,"IO3=%d DI6=%d DI7=%d DI8=%d A10_mV=%d A12_mV=%d | beams C7/C6/C5=%s\r\n",
                int(digitalRead(EstopPin)),int(digitalRead(spindle1AlarmPin)),int(digitalRead(spindle2AlarmPin)),
                int(digitalRead(spindle3AlarmPin)),int(analogRead(spindle2RPMPin,MILLIVOLTS)),
                int(analogRead(manifoldPressurePin,MILLIVOLTS)),beams);
        }
        return snprintf(out,n,"Read only | status inputs\r\n");
    }
};
