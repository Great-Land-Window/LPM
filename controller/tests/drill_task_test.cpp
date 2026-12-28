#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/drill_task.h"

struct FakeHardware {
    bool valid = true, permitted = true, fault = false, startOk = true;
    int moves = 0, stops = 0, spindleStops = 0, spindleStarts = 0;
    DrillAxis axes[8]{};
    int32_t positions[8]{};
    uint32_t feeds[8]{};
    bool validateDrill(const DrillRequest &) { return valid; }
    bool drillPermitted() { return permitted; }
    bool drillFault() { return fault; }
    bool parkZ(uint32_t now) { return startDrillMove(DrillAxis::Z, -5000, 0, now); }
    bool startDrillMove(DrillAxis axis, int32_t pos, uint32_t feed, uint32_t) {
        if (!startOk) return false;
        axes[moves] = axis; positions[moves] = pos; feeds[moves++] = feed;
        return true;
    }
    DrillMoveStatus drillMoveStatus(uint32_t) { return DrillMoveStatus::Complete; }
    bool startSpindle(uint8_t tool, uint32_t rpm, uint32_t) {
        ++spindleStarts; return tool == 2 && rpm == 12000 && startOk;
    }
    DrillMoveStatus spindleStatus(uint32_t) { return DrillMoveStatus::Complete; }
    void stopDrillMotion() { ++stops; }
    void stopSpindle() { ++spindleStops; }
};

int main() {
    FakeHardware hardware;
    DrillTask<FakeHardware> task(hardware);
    DrillRequest request{2, 10000, 20000, 3000, 5000, 12000, 400};
    CHECK(task.start(request, 0));
    CHECK(!task.start(request, 0));
    for (unsigned i = 0; i < 30 && task.result() == DrillResult::Running; ++i)
        task.tick(i);
    CHECK(task.result() == DrillResult::Complete);
    CHECK(hardware.moves == 6 && hardware.spindleStarts == 1 && hardware.spindleStops == 1);
    CHECK(hardware.axes[0] == DrillAxis::Z && hardware.positions[0] == -5000);
    CHECK(hardware.axes[1] == DrillAxis::Y && hardware.positions[1] == 20000);
    CHECK(hardware.axes[2] == DrillAxis::X && hardware.positions[2] == 10000);
    CHECK(hardware.positions[4] == 5000 && hardware.feeds[4] == 400 && hardware.positions[5] == 3000);
    CHECK(task.start(request, 100));
    hardware.fault = true;
    CHECK(task.tick(101) == DrillResult::Fault);
    CHECK(hardware.stops == 1 && hardware.spindleStops == 2);
    hardware.fault = false;
    request.tool = 0;
    CHECK(!task.start(request, 200));
    request.tool = 2;
    CHECK(task.start(request, 200));
    task.cancel();
    CHECK(task.result() == DrillResult::Cancelled && hardware.stops == 2);
}
