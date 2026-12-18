#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

// The only consumer of the USB RX queue and only producer of USB TX data.
// One response at a time, with bounded work even if the host stops reading.
class DiagnosticConsole {
public:
    template<class Port, class Device>
    void service(Port &usb, Device &device, uint32_t now) {
        if (!usb) {
            used_ = sent_ = size_ = 0;
            discard_ = false;
            return;
        }
        if (used_ && now - lastByte_ >= 2000) discard_ = true;
        for (int n=0; n<24 && !size_ && usb.available()>0; ++n) {
            const int c=usb.read();
            if (c<0) break;
            lastByte_=now;
            if (c=='\r' || c=='\n') {
                if (!used_ && !discard_) continue;
                line_[used_]=0;
                int count=discard_ ? snprintf(reply_,sizeof reply_,"ERR invalid line\r\n") :
                    device.query(line_,reply_,sizeof reply_);
                if (count<=0 || static_cast<size_t>(count)>=sizeof reply_)
                    count=snprintf(reply_,sizeof reply_,"ERR reply size\r\n");
                size_=count;
                used_=0;
                discard_=false;
            } else if (c<32 || c>126 || used_>=sizeof line_-1) discard_=true;
            else if (!discard_) line_[used_++]=static_cast<char>(c);
        }
        for (int n=0; n<32 && sent_<size_ && usb.availableForWrite()>0; ++n) {
            if (!usb.write(static_cast<uint8_t>(reply_[sent_]))) break;
            ++sent_;
        }
        if (sent_==size_) sent_=size_=0;
    }
private:
    char line_[32]{}, reply_[512]{};
    size_t used_=0, sent_=0, size_=0;
    uint32_t lastByte_=0;
    bool discard_=false;
};

// Capture both logical widths and a full falling-edge period. Never wait for
// an edge. Read the snapshot only while the matching input interrupt is masked.
struct PulseSample {
    uint32_t lowUs, highUs, periodUs, atUs;
};
class DiagnosticPulse {
public:
    void edge(bool high, uint32_t now) {
        if (high) {
            if (started_ && !rose_) { rise_=now; rose_=true; }
            return;
        }
        if (started_ && rose_) {
            low_=rise_-fall_;
            high_=now-rise_;
            period_=now-fall_;
            at_=now;
            pending_=true;
        }
        fall_=now;
        started_=true;
        rose_=false;
    }
    bool pending() const { return pending_; }
    bool take(PulseSample &s) {
        if (!pending_) return false;
        s={low_,high_,period_,at_};
        pending_=false;
        return true;
    }
private:
    volatile uint32_t rise_=0, fall_=0, low_=0, high_=0, period_=0, at_=0;
    volatile bool started_=false, rose_=false, pending_=false;
};
