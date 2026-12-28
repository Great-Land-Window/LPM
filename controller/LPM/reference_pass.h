#pragma once
#include <stdint.h>

// Passive observations only. Net X travel stays continuous through the
// fine approach, the negative backoff and the B3 reference assignment.
class ReferencePass {
public:
    void start(int32_t motorUm) {
        *this = ReferencePass{};
        origin_ = motorUm;
        active_ = true;
    }
    void sample(int32_t motorUm, bool b1Blocked, bool b2Blocked) {
        if (!active_) return;
        const int64_t travel = int64_t(motorUm) - origin_;
        if (!b1Blocked && !span_) span_ = travel;
        if (b2Blocked && !b2_) b2_ = travel;
    }
    void fineReference(int32_t beforeUm, int32_t afterUm) {
        if (!active_) return;
        b3_ = int64_t(beforeUm) - origin_;
        origin_ += int64_t(afterUm) - beforeUm;
    }
    bool read(int32_t &span, int32_t &b2, int32_t &b3) const {
        if (!active_ || span_ <= 0 || span_ > INT32_MAX || b2_ <= 0 ||
            b2_ > INT32_MAX || b3_ <= 0 || b3_ > INT32_MAX) return false;
        span = int32_t(span_);
        b2 = int32_t(b2_);
        b3 = int32_t(b3_);
        return true;
    }
private:
    bool active_ = false;
    int64_t origin_ = 0, span_ = 0, b2_ = 0, b3_ = 0;
};
