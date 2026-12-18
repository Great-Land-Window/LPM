#define assert(condition) do { if (!(condition)) __builtin_trap(); } while (0)
#include "../LPM/motion_task.h"

struct FakeAxis {
    enum { MOVE_TARGET_ABSOLUTE, HLFB_ASSERTED };
    struct Status { struct { bool AlertsPresent = false; } bit; } status;
    bool accepted = true;
    bool complete = false;
    int hlfb = 0;
    int commands = 0;
    int stops = 0;
    Status StatusReg() const { return status; }
    bool Move(int32_t) { ++commands; return accepted; }
    bool Move(int32_t, int) { ++commands; return accepted; }
    void MoveStopAbrupt() { ++stops; }
    bool StepsComplete() const { return complete; }
    int HlfbState() const { return hlfb; }
};

int main() {
    FakeAxis axis;
    MotionTask<FakeAxis> task(axis);
    assert(task.start(100, true, 0xfffffff0u, 50));
    assert(!task.start(200, false, 1, 50));
    assert(axis.commands == 1);
    assert(task.tick(10) == MoveResult::Running);
    axis.complete = true;
    assert(task.tick(11) == MoveResult::Running);
    axis.hlfb = FakeAxis::HLFB_ASSERTED;
    assert(task.tick(12) == MoveResult::Complete);
    axis.complete = false;
    assert(task.start(5, false, 0xfffffff0u, 50));
    assert(task.tick(34) == MoveResult::TimedOut);
    assert(axis.stops == 1);
    assert(task.start(5, false, 100, 50));
    axis.status.bit.AlertsPresent = true;
    assert(task.tick(101) == MoveResult::Fault);
    assert(axis.stops == 2);
    assert(!task.start(5, false, 102, 50));
    axis.status.bit.AlertsPresent = false;
    assert(!task.start(5, false, 102, 0));
    axis.accepted = false;
    assert(!task.start(5, false, 102, 50));
    axis.accepted = true;
    assert(task.start(5, false, 103, 50));
    task.cancel();
    assert(task.result() == MoveResult::Cancelled && axis.stops == 3);
}
