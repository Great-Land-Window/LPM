#pragma once
#include <stdint.h>

// X is distance back from the entering end of the lineal. Y and Z use
// calibrated machine datums. The controller applies tool offsets once.
struct DrillRequest {
    uint8_t tool;
    int32_t xUm; // part X, never a raw motor or fixed machine coordinate
    int32_t yUm;
    int32_t zStartUm;
    int32_t zStopUm;
    uint32_t spindleRpm;
    uint32_t feedUmPerSecond;
};

enum class DrillResult : uint8_t { Idle, Running, Complete, Rejected, Fault, Cancelled };
enum class DrillAxis : uint8_t { X, Y, Z };
enum class DrillMoveStatus : uint8_t { Running, Complete, Failed };

// Hardware adapter owns coordinate conversion, tool offsets, motion timeouts,
// speed calibration and spindle feedback. Methods are nonblocking.
template <typename Hardware>
class DrillTask {
public:
    explicit DrillTask(Hardware &hardware) : hardware_(hardware) {}

    bool start(const DrillRequest &request, uint32_t nowMs) {
        if (result_ == DrillResult::Running) return false;
        if (request.tool < 1 || request.tool > 3 || !request.spindleRpm ||
            !request.feedUmPerSecond || request.zStartUm == request.zStopUm ||
            !hardware_.validateDrill(request)) {
            result_ = DrillResult::Rejected;
            return false;
        }
        request_ = request;
        result_ = DrillResult::Running;
        phase_ = Phase::Park;
        issued_ = false;
        (void)nowMs;
        return true;
    }

    DrillResult tick(uint32_t nowMs) {
        if (result_ != DrillResult::Running) return result_;
        if (!hardware_.drillPermitted() || hardware_.drillFault()) return fail();
        switch (phase_) {
        case Phase::Park:
            return move(DrillAxis::Z, hardware_.clearanceUm(), 0, Phase::Y, nowMs);
        case Phase::Y:
            return move(DrillAxis::Y, request_.yUm, 0, Phase::X, nowMs);
        case Phase::X:
            return move(DrillAxis::X, request_.xUm, 0, Phase::StartSpindle, nowMs);
        case Phase::StartSpindle:
            if (!hardware_.startSpindle(request_.tool, request_.spindleRpm, nowMs)) return fail();
            phase_ = Phase::WaitSpindle;
            return result_;
        case Phase::WaitSpindle: {
            DrillMoveStatus status = hardware_.spindleStatus(nowMs);
            if (status == DrillMoveStatus::Failed) return fail();
            if (status == DrillMoveStatus::Complete) phase_ = Phase::Approach;
            return result_;
        }
        case Phase::Approach:
            return move(DrillAxis::Z, request_.zStartUm, 0, Phase::Feed, nowMs);
        case Phase::Feed:
            return move(DrillAxis::Z, request_.zStopUm, request_.feedUmPerSecond,
                        Phase::Retract, nowMs);
        case Phase::Retract:
            return move(DrillAxis::Z, request_.zStartUm, 0, Phase::Clear, nowMs);
        case Phase::Clear:
            return move(DrillAxis::Z, hardware_.clearanceUm(), 0, Phase::Stop, nowMs);
        case Phase::Stop:
            hardware_.stopSpindle();
            return result_ = DrillResult::Complete;
        }
        return fail();
    }

    void cancel() {
        if (result_ == DrillResult::Running) {
            hardware_.stopDrillMotion();
            hardware_.stopSpindle();
            result_ = DrillResult::Cancelled;
        }
    }
    DrillResult result() const { return result_; }

private:
    enum class Phase : uint8_t { Park, Y, X, StartSpindle, WaitSpindle, Approach, Feed, Retract, Clear, Stop };
    DrillResult move(DrillAxis axis, int32_t coordinateUm, uint32_t feedUmPerSecond,
                     Phase next, uint32_t nowMs) {
        if (!issued_) {
            if (!hardware_.startDrillMove(axis, coordinateUm, feedUmPerSecond, nowMs)) return fail();
            issued_ = true;
            return result_;
        }
        DrillMoveStatus status = hardware_.drillMoveStatus(nowMs);
        if (status == DrillMoveStatus::Failed) return fail();
        if (status == DrillMoveStatus::Complete) {
            issued_ = false;
            phase_ = next;
        }
        return result_;
    }
    DrillResult fail() {
        hardware_.stopDrillMotion();
        hardware_.stopSpindle();
        return result_ = DrillResult::Fault;
    }
    Hardware &hardware_;
    DrillRequest request_{};
    DrillResult result_ = DrillResult::Idle;
    Phase phase_ = Phase::Park;
    bool issued_ = false;
};
