#pragma once
#include "diagnostic_console.h"
#include "spindle_feedback.h"
#ifdef LPM_BENCH_LASERS
#include "laser_check.h"
#endif

static DiagnosticPulse pulse1, pulse3;
static void benchEdge1() { pulse1.edge(ConnectorA9.StateRT(), micros()); }
static void benchEdge3() { pulse3.edge(ConnectorA11.StateRT(), micros()); }

// Separate firmware image. No machine runtime, motion requests, output
// dispatcher, or configuration overrides are linked into the console.
class BenchDiagnostics {
public:
    void begin() {
        analogReadResolution(adcResolution);
        pinMode(EstopPin, INPUT);
        pinMode(spindle1AlarmPin, INPUT);
        pinMode(spindle2AlarmPin, INPUT);
        pinMode(spindle3AlarmPin, INPUT);
        ConnectorA9.Mode(Connector::INPUT_DIGITAL);
        ConnectorA11.Mode(Connector::INPUT_DIGITAL);
        ConnectorA9.FilterLength(0);
        ConnectorA11.FilterLength(0);
        ConnectorA10.Mode(Connector::INPUT_ANALOG);
        ConnectorA12.Mode(Connector::INPUT_ANALOG);
        irq1_=ConnectorA9.InterruptHandlerSet(benchEdge1, InputManager::CHANGE);
        irq3_=ConnectorA11.InterruptHandlerSet(benchEdge3, InputManager::CHANGE);
        InputMgr.InterruptsEnabled(true);
        CcioPort.Mode(Connector::CCIO);
        CcioPort.PortOpen();
        CcioMgr.CcioRediscoverEnable(false);
        boards_=CcioMgr.CcioCount();
        if (link()) {
            pinMode(beam1Pin, INPUT);
            pinMode(beam2Pin, INPUT);
            pinMode(beam3Pin, INPUT);
#ifdef LPM_BENCH_LASERS
            pinMode(laser1Pin,OUTPUT);
            pinMode(laser2Pin,OUTPUT);
            pinMode(laser3Pin,OUTPUT);
            for (unsigned i=0;i<3;++i) emitter(i,false);
            lasersReady_=true;
#endif
        }
    }
    void tick(uint32_t now) {
#ifdef LPM_BENCH_LASERS
        if (!link()) lasersReady_=false;
        check_.tick(*this,now,laserPermitted());
#endif
        if (collecting_ && now-lastSample_>=10) {
            lastSample_=now;
            const int mv=pressure();
            if (mv<0 || mv>10000) {
                collecting_=false;
                count_=0;
            } else {
                if (mv<minMv_) minMv_=mv;
                if (mv>maxMv_) maxMv_=mv;
                sumMv_+=mv;
                if (++count_==50) collecting_=false;
            }
        }
        sample(ConnectorA9,pulse1,irq1_,s1_,now);
        sample(ConnectorA11,pulse3,irq3_,s3_,now);
    }

    int query(const char *cmd, char *out, size_t size) {
#ifdef LPM_BENCH_LASERS
        if (!strcmp(cmd,"check-empty")) {
            if (!laserPermitted() || !check_.start(millis()))
                return snprintf(out,size,"ERR busy or unavailable\r\n");
            return snprintf(out,size,"Laser test started | query beams for result\r\n");
        }
        if (!strcmp(cmd,"beams"))
            return snprintf(out,size,"B1/B2/B3=%s (1=dark) | last test=%s channel=%u | link=%s\r\n",
                beamBits(),check_.result(),check_.channel(),link()?"OK":"unavailable");
#endif
        if (!strcmp(cmd,"help") || !strcmp(cmd,"?"))
            return snprintf(out,size,"LPM bench v1: status inputs beams pressure pressure-sample rpm faults outputs position torque help"
#ifdef LPM_BENCH_LASERS
                " check-empty (lasers)"
#endif
                "\r\n");
        if (!strcmp(cmd,"status"))
            return snprintf(out,size,"LPM bench v1 | motion unavailable | uptime_ms=%lu | CCIO=%d link=%s | E-stop input=%s | A12=%d mV\r\n",
                static_cast<unsigned long>(millis()),boards_,link()?"OK":"unavailable",estop(),pressure());
        if (!strcmp(cmd,"inputs"))
            return snprintf(out,size,"IO3=%d DI6=%d DI7=%d DI8=%d A9=%d A10_mV=%d A11=%d A12_mV=%d | beams C7/C6/C5=%s\r\n",
                digitalRead(EstopPin),digitalRead(spindle1AlarmPin),digitalRead(spindle2AlarmPin),
                digitalRead(spindle3AlarmPin),int(ConnectorA9.StateRT()),feedback(),int(ConnectorA11.StateRT()),pressure(),beamBits());
        if (!strcmp(cmd,"pressure-sample")) {
            if (collecting_) return snprintf(out,size,"ERR sampling in progress\r\n");
            collecting_=true;
            lastSample_=millis();
            count_=sumMv_=maxMv_=0;
            minMv_=10000;
            return snprintf(out,size,"Sampling A12 | query pressure after 500 ms\r\n");
        }
        if (!strcmp(cmd,"pressure")) {
            const int mv=pressure();
            if (mv<0 || mv>10000) return snprintf(out,size,"A12=%d mV out of range\r\n",mv);
            const long ua=(mv*1000L+pressureShuntOhms/2)/pressureShuntOhms;
            char result[128];
            if (collecting_) snprintf(result,sizeof result,"sampling %d/50",count_);
            else if (count_==50) snprintf(result,sizeof result,
                "last 50 samples ended_ms=%lu min_mV=%d mean_mV=%d max_mV=%d",
                static_cast<unsigned long>(lastSample_),minMv_,(sumMv_+25)/50,maxMv_);
            else snprintf(result,sizeof result,"no valid sample set");
            return snprintf(out,size,"A12=%d mV | 499 ohm estimate=%ld uA | PSI unverified | %s\r\n",mv,ua,result);
        }
        if (!strcmp(cmd,"beams"))
            return snprintf(out,size,"B1/B2/B3 C7/C6/C5=%s | 1=dark or obstructed (provisional)\r\n",beamBits());
        if (!strcmp(cmd,"faults"))
            return snprintf(out,size,"Live inputs only | E-stop=%s CCIO=%s | DI6/7/8 logical (1=pulled low, fault levels unverified)=%d/%d/%d | IRQ1=%d IRQ3=%d\r\n",
                estop(),link()?"OK":"unavailable",digitalRead(spindle1AlarmPin),digitalRead(spindle2AlarmPin),
                digitalRead(spindle3AlarmPin),int(irq1_),int(irq3_));
        if (!strcmp(cmd,"rpm")) {
            char one[144], two[64], three[144];
            describe(s1_,irq1_,one,sizeof one);
            describe(s3_,irq3_,three,sizeof three);
            const int mv=feedback();
            uint32_t rpm;
            if (spindle2FeedbackMvToRpm(mv,rpm))
                snprintf(two,sizeof two,"%d mV estimated_rpm=%lu",mv,static_cast<unsigned long>(spindle2DisplayRpm(rpm)));
            else snprintf(two,sizeof two,"%d mV out of range",mv);
            return snprintf(out,size,"S1 %s\r\nS2 %s\r\nS3 %s\r\n",one,two,three);
        }
        if (!strcmp(cmd,"outputs"))
            return snprintf(out,size,"No motion commands | physical output states unknown"
#ifdef LPM_BENCH_LASERS
                " | laser test %s\r\n",check_.result());
#else
                "\r\n");
#endif
        if (!strcmp(cmd,"position") || !strcmp(cmd,"torque"))
            return snprintf(out,size,"%s X/Y/Z=N/A | motor drivers not configured in bench build\r\n",cmd);
        return snprintf(out,size,"ERR unknown command | type help\r\n");
    }
private:
#ifdef LPM_BENCH_LASERS
    friend class LaserCheck;
    LaserCheck check_;
    bool lasersReady_=false;
    bool laserPermitted() const {
        return lasersReady_ && link() && digitalRead(EstopPin) && bool(Serial);
    }
    unsigned darkMask() { return unsigned(beam1()) | unsigned(beam2())<<1 | unsigned(beam3())<<2; }
    void emitter(unsigned channel,bool on) {
        const int pins[]={laser1Pin,laser2Pin,laser3Pin};
        digitalWrite(pins[channel],on?HIGH:LOW);
    }
#endif
    struct Reading {
        PulseSample pulse{};
        uint32_t updated=0;
        bool valid=false;
    } s1_,s3_;
    template<class Pin>
    static void sample(Pin &pin, DiagnosticPulse &source, bool attached, Reading &r, uint32_t now) {
        if (!attached) return;
        if (r.valid && now-r.updated>=500) r.valid=false;
        if (!source.pending()) return;
        // Mask only this channel during the snapshot.
        pin.InterruptEnable(false);
        PulseSample next;
        const bool fresh=source.take(next);
        pin.InterruptEnable(true);
        if (fresh) {
            r.pulse=next;
            r.updated=now;
            r.valid=micros()-next.atUs<500000 && next.periodUs<=500000 &&
                    next.lowUs && next.highUs && next.periodUs;
        }
    }
    static void describe(const Reading &r,bool attached,char *dst,size_t size) {
        if (!attached || !r.valid) {
            snprintf(dst,size,"%s",attached?"no fresh pulse":"interrupt unavailable");
            return;
        }
        const PulseSample &s=r.pulse;
        uint32_t rpm=0;
        spindlePulseDurationToRpm(s.lowUs,rpm);
        snprintf(dst,size,"logical_low_us=%lu logical_high_us=%lu period_us=%lu provisional_low_rpm=%lu",
            static_cast<unsigned long>(s.lowUs),static_cast<unsigned long>(s.highUs),
            static_cast<unsigned long>(s.periodUs),static_cast<unsigned long>(rpm));
    }
    bool link() const { return boards_>=3 && !CcioMgr.LinkBroken(); }
    const char *beamBits() {
        if (!link()) return "N/A";
        bits_[0]=beam1()?'1':'0';
        bits_[1]=beam2()?'1':'0';
        bits_[2]=beam3()?'1':'0';
        return bits_;
    }
    static const char *estop() { return digitalRead(EstopPin)?"HIGH":"LOW (assumed active)"; }
    static int pressure() { return analogRead(manifoldPressurePin,MILLIVOLTS); }
    static int feedback() { return analogRead(spindle2RPMPin,MILLIVOLTS); }
    bool collecting_=false;
    uint32_t lastSample_=0;
    int count_=0, sumMv_=0, minMv_=0, maxMv_=0;
    int boards_=0;
    bool irq1_=false,irq3_=false;
    char bits_[4]{};
};
