#pragma once
#ifdef LPM_BENCH_LASERS
#error "Use the dedicated OPTICS bank. No alternate output paths."
#endif
#include "bench_diagnostics.h"

enum class CommissionBank { INPUTS, MAST, OPTICS, DRY_CLAMP };

class Commissioning {
    struct Test { CommissionBank bank; const char *name; int pin; uint16_t ms; };
    static const Test *tests() {
        static const Test list[] = {
            {CommissionBank::MAST,"green",greenMastPin,500},
            {CommissionBank::MAST,"yellow",yellowMastPin,500},
            {CommissionBank::MAST,"red",redMastPin,500},
            {CommissionBank::MAST,"buzz",buzzMastPin,100},
            {CommissionBank::OPTICS,"laser1",laser1Pin,500},
            {CommissionBank::OPTICS,"laser2",laser2Pin,500},
            {CommissionBank::OPTICS,"laser3",laser3Pin,500},
            {CommissionBank::DRY_CLAMP,"b0",CLEARCORE_PIN_CCIOB0,500},
            {CommissionBank::DRY_CLAMP,"b1",CLEARCORE_PIN_CCIOB1,500},
            {CommissionBank::DRY_CLAMP,"b2",CLEARCORE_PIN_CCIOB2,500},
            {CommissionBank::DRY_CLAMP,"b3",CLEARCORE_PIN_CCIOB3,500},
            {CommissionBank::INPUTS,nullptr,0,0}
        };
        return list;
    }
    const CommissionBank bank_;
    BenchDiagnostics bench_;
    const Test *armed_=nullptr, *running_=nullptr;
    CcioPin *output_=nullptr;
    uint32_t last_=0, since_=0, stable_=0, code_=0;
    bool usb_=false, high_=false, stoppedSeen_=false, verified_=false, lost_=false;
    const char *result_="none";
    uint32_t watchingAt_=0, worstMs_=0, changes_[7]{};
    int previous_=-1;
    bool watching_=false, captured_=false;
    int levels() const {
        return int(high_) | int(digitalRead(spindle1AlarmPin))<<1 |
            int(digitalRead(spindle2AlarmPin))<<2 | int(digitalRead(spindle3AlarmPin))<<3 |
            (dark()<<4);
    }
    int before_=-1, lit_=-1, after_=-1;
    bool carrier_[3]{};
    static int dark() { return int(beam1()) | int(beam2())*2 | int(beam3())*4; }
    bool linked() const { return !lost_ && !CcioMgr.LinkBroken() && CcioMgr.CcioCount()==3; }
    bool permit() const { return usb_ && verified_ && high_ && digitalRead(EstopPin) && linked(); }
    const char *bankName() const {
        switch (bank_) {
        case CommissionBank::MAST: return "MAST green yellow red buzz";
        case CommissionBank::OPTICS: return "OPTICS laser1 laser2 laser3";
        case CommissionBank::DRY_CLAMP: return "DRY_CLAMP b0 b1 b2 b3 (disconnected only)";
        default: return "INPUTS (read only)";
        }
    }
    void stop(const char *reason) {
        if (output_) output_->OutputPulsesStop(true);
        output_=nullptr;
        armed_=running_=nullptr;
        result_=reason;
    }
    static MotorDriver &motor(unsigned i) { return i==0 ? Xaxis : i==1 ? Yaxis : Zaxis; }
    void feedback(unsigned i,char *buf,size_t n) {
        auto &m=motor(i);
        const auto state=m.HlfbState();
        const float pct=m.HlfbPercent();
        if (carrier_[i] && state==MotorDriver::HLFB_HAS_MEASUREMENT && isfinite(pct) && fabs(pct)<=100)
            snprintf(buf,n,"PWM %ld tenths_pct",long(round(pct*10)));
        else snprintf(buf,n,"%s",!carrier_[i]?"carrier unavailable":
            state==MotorDriver::HLFB_ASSERTED?"asserted":
            state==MotorDriver::HLFB_DEASSERTED?"deasserted":"unknown");
    }
public:
    explicit Commissioning(CommissionBank bank):bank_(bank) {}
    void begin() {
        bench_.begin();
        for (unsigned i=0;i<3;++i) {
            motor(i).HlfbMode(MotorDriver::HLFB_MODE_HAS_BIPOLAR_PWM);
            carrier_[i]=motor(i).HlfbCarrier(MotorDriver::HLFB_CARRIER_482_HZ);
        }
        high_=bool(digitalRead(EstopPin));
        stable_=last_=millis();
        lost_=!linked();
    }
    void tick(uint32_t now,bool usb) {
        const bool high=bool(digitalRead(EstopPin));
        const bool gap=now-last_>100;
        if (watching_ && now-last_>worstMs_) worstMs_=now-last_;
        last_=now;
        if (!linked()) lost_=true;
        if (high!=high_ || gap || usb!=usb_) stable_=now;
        high_=high;
        usb_=usb;
        if (!usb || lost_ || gap || !high) {
            if (armed_ || running_) stop("aborted");
            verified_=false;
            if (!usb || lost_ || gap) stoppedSeen_=false;
        }
        if (armed_ && now-since_>=10000) stop("expired");
        if (running_) {
            const uint32_t elapsed=now-since_;
            if (bank_==CommissionBank::OPTICS && elapsed>=250 && elapsed<450) lit_=dark();
            if (elapsed>=running_->ms) {
                if (output_) { output_->OutputPulsesStop(true); output_=nullptr; }
                if (bank_!=CommissionBank::OPTICS) stop("pulse ended");
                else if (elapsed>=750) {
                    after_=dark();
                    const int expected=7^(1<<(running_->name[5]-'1'));
                    stop(before_==7 && lit_==expected && after_==7 ?
                         "receiver matched" : "receiver mismatch");
                }
            }
        }
        if (watching_) {
            if (!usb || lost_) watching_=captured_=false;
            else {
                const int bits=levels();
                for (unsigned i=0;i<7;++i) changes_[i]+=((bits^previous_)>>i)&1;
                previous_=bits;
                if (now-watchingAt_>=10000) { watching_=false; captured_=true; }
            }
        }
        bench_.tick(now);
    }
    int query(const char *cmd,char *out,size_t n) {
        const uint32_t now=millis();
        if (!strcmp(cmd,"help") || !strcmp(cmd,"?"))
            return snprintf(out,n,"LPM commission v1 | %s | status inputs watch report beams faults pressure pressure-sample rpm hlfb outputs | observe-stop observe-release arm NAME run CODE stop | no motor or spindle commands\r\n",bankName());
        if (!strcmp(cmd,"watch")) {
            if (!linked() || !usb_ || watching_ || armed_ || running_)
                return snprintf(out,n,"ERR busy or link unavailable\r\n");
            for (auto &v:changes_) v=0;
            worstMs_=0;
            previous_=levels();
            watchingAt_=now;
            watching_=true;
            captured_=false;
            return snprintf(out,n,"Sampling digital changes for 10 s | query report\r\n");
        }
        if (!strcmp(cmd,"report")) {
            if (!watching_ && !captured_) return snprintf(out,n,"No valid capture\r\n");
            return snprintf(out,n,"%s transitions IO3=%lu DI6/7/8=%lu/%lu/%lu B1/2/3=%lu/%lu/%lu max_loop_ms=%lu\r\n",
                watching_?"running":"complete", (unsigned long)changes_[0],(unsigned long)changes_[1],
                (unsigned long)changes_[2],(unsigned long)changes_[3],(unsigned long)changes_[4],
                (unsigned long)changes_[5],(unsigned long)changes_[6],(unsigned long)worstMs_);
        }
        if (!strcmp(cmd,"status") || !strcmp(cmd,"outputs"))
            return snprintf(out,n,"LPM commission v1 | %s | CCIO=%d link=%s IO3=%d observed=%d armed=%s active=%s last=%s darkMask=%d/%d/%d | no output feedback\r\n",
                bankName(),int(CcioMgr.CcioCount()),linked()?"OK":"LOCKED restart",int(high_),int(verified_),
                armed_?armed_->name:"-",running_?running_->name:"-",result_,before_,lit_,after_);
        if (!strcmp(cmd,"hlfb") || !strcmp(cmd,"torque")) {
            char a[40],b[40],c[40];
            feedback(0,a,sizeof a); feedback(1,b,sizeof b); feedback(2,c,sizeof c);
            return snprintf(out,n,"482 Hz provisional | X=%s Y=%s Z=%s\r\n",a,b,c);
        }
        if (!strcmp(cmd,"stop")) {
            if (watching_) watching_=captured_=false;
            stop("cancelled"); verified_=stoppedSeen_=false;
            return snprintf(out,n,"Cancelled | verify outputs independently\r\n");
        }
        if (!strcmp(cmd,"observe-stop") || !strcmp(cmd,"observe-release")) {
            const bool release=!strcmp(cmd,"observe-release");
            if (!linked() || !usb_ || armed_ || running_ || now-stable_<250 ||
                high_!=release || (release && !stoppedSeen_))
                return snprintf(out,n,"ERR check IO3 sequence, stability and link\r\n");
            stoppedSeen_=!release;
            verified_=release;
            return snprintf(out,n,"Observed IO3=%d | electrical observation only\r\n",int(high_));
        }
        if (!strncmp(cmd,"arm ",4)) {
            if (!permit() || running_ || armed_ || watching_) return snprintf(out,n,"ERR locked or busy\r\n");
            for (auto t=tests(); t->name; ++t) {
                if (t->bank!=bank_ || strcmp(t->name,cmd+4)) continue;
                armed_=t; since_=now; code_=micros()%900000+100000;
                return snprintf(out,n,"Confirm %s %u ms within 10 s with run %lu\r\n",
                    t->name,unsigned(t->ms),static_cast<unsigned long>(code_));
            }
            return snprintf(out,n,"ERR unavailable in this bank\r\n");
        }
        if (!strncmp(cmd,"run ",4)) {
            char token[20];
            snprintf(token,sizeof token,"run %lu",static_cast<unsigned long>(code_));
            if (!armed_ || !permit() || now-since_>=10000 || strcmp(token,cmd)) {
                if (armed_) stop("rejected");
                return snprintf(out,n,"ERR not armed or wrong code\r\n");
            }
            const Test *t=armed_;
            armed_=nullptr;
            before_=lit_=after_=-1;
            if (bank_==CommissionBank::OPTICS && (before_=dark())!=7)
                return snprintf(out,n,"ERR expected all dark\r\n");
            auto *pin=CcioMgr.PinByIndex(static_cast<ClearCorePins>(t->pin));
            if (!pin || !permit()) return snprintf(out,n,"ERR output unavailable\r\n");
            pinMode(t->pin,OUTPUT);
            pin->OutputPulsesStop(true);
            if (!permit()) return snprintf(out,n,"ERR interlock changed\r\n");
            running_=t; output_=pin; since_=now; result_="requested";
            pin->OutputPulsesStart(t->ms,10,1,false);
            return snprintf(out,n,"Requested %s | query outputs for result\r\n",t->name);
        }
        return bench_.query(cmd,out,n);
    }
};
