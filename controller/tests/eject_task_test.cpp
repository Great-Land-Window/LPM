#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/eject_task.h"
struct FakeEject {
    bool allowed = true, alarm = false, beam = true;
    int32_t position = 0;
    int stops = 0, moves = 0;
    bool managerReady = true;
    bool clampManagerPermitsEject() { return managerReady; }
    bool permitted() { return allowed; }
    bool fault() { return alarm; }
    bool beam2() { return beam; }
    int32_t mark = 0;
    void markX() { mark = position; }
    bool valid = true;
    bool xTravelUm(int32_t &um) { um = position - mark; return valid; }
    bool velocityUmPerSecond(int32_t) { return true; }
    void stopEject() { ++stops; }
    void finishEject() {}
    bool startEjectMoveUm(int32_t, uint32_t, uint32_t) { ++moves; return true; }
    EjectMove ejectMoveStatus(uint32_t) { return EjectMove::Complete; }
};
int main() {
    FakeEject h;
    EjectTask<FakeEject> task(h);
    EjectConfig c{1000, 100, 500, 250, 1000};
    CHECK(task.start(c, 0));
    task.tick(0); h.position = 50; task.tick(1);
    h.beam = false; task.tick(2); task.tick(3);
    CHECK(task.tick(4) == EjectResult::Complete && h.moves == 1);
    h.beam = true; h.position = 0;
    CHECK(task.start(c, 10)); task.tick(10); h.position = 100;
    CHECK(task.tick(11) == EjectResult::Fault);
    h.position = 0;
    CHECK(task.start(c, 20)); task.tick(20);
    CHECK(task.tick(1020) == EjectResult::TimedOut);
    CHECK(task.start(c, 1030)); task.cancel();
    CHECK(task.result() == EjectResult::Cancelled);
    CHECK(task.start(c, 1031)); task.tick(1031);
    h.valid = false;
    CHECK(task.tick(1032) == EjectResult::Fault && h.moves == 1);
    h.managerReady = false;
    CHECK(!task.start(c, 1033) && task.result() == EjectResult::Rejected);
    h.managerReady = true;
    h.beam = false;
    CHECK(task.start(c, 1034));
    task.tick(1034); task.tick(1035);
    CHECK(h.moves == 2);
    const int previousStops = h.stops;
    h.managerReady = false;
    CHECK(task.tick(1036) == EjectResult::Fault && h.stops == previousStops + 1);
    c.advanceDistanceUm = 0;
    h.managerReady = true;
    CHECK(!task.start(c, 1040));
}
