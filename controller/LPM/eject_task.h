#pragma once
#include <stdint.h>
#include <math.h>

enum class EjectResult : uint8_t { Idle, Running, Complete, Rejected, Fault, TimedOut, Cancelled };
enum class EjectMove : uint8_t { Running, Complete, Failed };

struct EjectConfig {
    int32_t seekVelocityUmPerSecond;
    uint32_t advanceVelocityUmPerSecond;
    uint32_t timeoutMs;
    int32_t releaseMarginUm; // zero retains the schema 2 stop at B2
};

// Maximum possible setback of side contact from the trailing tip. If the
// contact height is unknown, allow for the entire vertical cut projection.
inline int64_t ejectSetbackUm(int32_t height, int32_t angle) {
    if (!angle) return 0;
    if (height <= 0 || angle <= -90000 || angle >= 90000) return INT64_MAX;
    if (angle == 45000 || angle == -45000) return height;
    return int64_t(ceil(height * fabs(tan(angle * (3.141592653589793 / 180000.0)))));
}

// Give the fast command a finite stopping point BEFORE loss of grip.
// Replace that endpoint at the start of normal braking, allowing one
// service interval. A missed update cannot extend the fast move to exit.
inline int32_t ejectFastTravel(int64_t driveDistance, int64_t setback, int32_t margin,
                              uint32_t uncertainty, double stepUm) {
    if (setback >= driveDistance || stepUm <= 0 || stepUm > INT32_MAX) return 0;
    const int64_t room = driveDistance - setback - margin - uncertainty - int64_t(ceil(stepUm)) - 1;
    return room > 0 && room <= INT32_MAX ? int32_t(room) : 0;
}
inline double ejectBrakeReserve(double v, double accel, uint32_t tickMs) {
    return ceil(v*v/(2*accel) + v*tickMs/1000.0);
}

// Use the tracked trailing tip for both finite moves. A clear beam alone
// cannot distinguish stock upstream of the beam from stock already past it.
inline bool ejectDistances(int64_t tail, int direction, int32_t beamTail, int32_t exitX,
                           uint32_t uncertainty, int32_t &first, int32_t &total) {
    if (direction != 1 && direction != -1) return false;
    const int64_t exit = (exitX - tail) * direction;
    const int64_t check = (beamTail - tail) * direction + uncertainty;
    if (exit <= 0 || exit > INT32_MAX || check >= exit) return false;
    first = check > 0 ? int32_t(check) : 0;
    total = int32_t(exit);
    return true;
}

template <typename Hardware>
class EjectTask {
public:
    explicit EjectTask(Hardware &hardware) : h_(hardware) {}
    bool start(const EjectConfig &config, uint32_t now) {
        if (result_ == EjectResult::Running) return false;
        if (!h_.permitted() || h_.fault() || !h_.clampManagerPermitsEject() ||
            config.seekVelocityUmPerSecond <= 0 || !config.advanceVelocityUmPerSecond ||
            config.advanceVelocityUmPerSecond > uint32_t(config.seekVelocityUmPerSecond) ||
            config.releaseMarginUm < 0 || !config.timeoutMs || config.timeoutMs >= 0x80000000UL) {
            result_ = EjectResult::Rejected;
            return false;
        }
        cfg_ = config;
        started_ = now;
        phase_ = Phase::Plan;
        result_ = EjectResult::Running;
        return true;
    }
    EjectResult tick(uint32_t now) {
        if (result_ != EjectResult::Running) return result_;
        if (!h_.permitted() || h_.fault() || !h_.clampManagerPermitsEject()) return fail(EjectResult::Fault);
        if (expired(now)) return fail(EjectResult::TimedOut);
        switch (phase_) {
        case Phase::Plan: {
            if (cfg_.releaseMarginUm) {
                if (!h_.startTrackedEject(now)) return fail(EjectResult::Fault);
                phase_ = Phase::Tracked;
                break;
            }
            int32_t first, total;
            if (!h_.planEject(first, total)) return fail(EjectResult::Fault);
            if (first > 0) {
                if (!h_.startEjectMoveUm(first, cfg_.seekVelocityUmPerSecond, now))
                    return fail(EjectResult::Fault);
                phase_ = Phase::WaitBeam;
            } else phase_ = Phase::Exit;
            break;
        }
        case Phase::Tracked: {
            const EjectMove status = h_.trackedEjectStatus(now);
            if (status == EjectMove::Running) break;
            if (status == EjectMove::Failed || !h_.exitConfirmed()) return fail(EjectResult::Fault);
            h_.finishEject();
            result_ = EjectResult::Complete;
            break;
        }
        case Phase::WaitBeam:
        case Phase::WaitExit: {
            const EjectMove status = h_.ejectMoveStatus(now);
            if (status == EjectMove::Running) break;
            if (status == EjectMove::Failed || h_.beam2()) return fail(EjectResult::Fault);
            if (phase_ == Phase::WaitBeam) phase_ = Phase::Exit;
            else {
                if (!h_.exitConfirmed()) return fail(EjectResult::Fault);
                h_.finishEject();
                result_ = EjectResult::Complete;
            }
            break;
        }
        case Phase::Exit: {
            int32_t first, remaining;
            if (h_.beam2() || !h_.planEject(first, remaining) || first ||
                !h_.startEjectMoveUm(remaining, cfg_.advanceVelocityUmPerSecond, now))
                return fail(EjectResult::Fault);
            phase_ = Phase::WaitExit;
            break;
        }
        }
        return result_;
    }
    bool expired(uint32_t now) const {
        return result_ == EjectResult::Running && now - started_ >= cfg_.timeoutMs;
    }
    void cancel() { if (result_ == EjectResult::Running) fail(EjectResult::Cancelled); }
    EjectResult result() const { return result_; }
private:
    enum class Phase : uint8_t { Plan, Tracked, WaitBeam, Exit, WaitExit };
    EjectResult fail(EjectResult result) { h_.stopEject(); return result_ = result; }
    Hardware &h_;
    EjectConfig cfg_{};
    EjectResult result_ = EjectResult::Idle;
    Phase phase_ = Phase::Plan;
    uint32_t started_ = 0;
};
