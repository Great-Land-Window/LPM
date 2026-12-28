#include <assert.h>
#include "../LPM/eject_task.h"

struct FakeEject {
    int32_t tail = 0;
    uint32_t speed = 0;
    bool blocked = false, ready = true, clear = true, finished = false;
    EjectMove move = EjectMove::Complete;
    bool permitted() { return true; }
    bool fault() { return false; }
    bool clampManagerPermitsEject() { return ready; }
    bool beam2() { return blocked; }
    bool exitConfirmed() { return clear; }
    bool startTrackedEject(uint32_t) { return ready; }
    EjectMove trackedEjectStatus(uint32_t) { return move; }
    bool planEject(int32_t &first, int32_t &total) {
        return ejectDistances(tail, 1, 100, 350, 10, first, total);
    }
    bool startEjectMoveUm(int32_t distance, uint32_t velocity, uint32_t) {
        tail += distance;
        speed = velocity;
        return true;
    }
    EjectMove ejectMoveStatus(uint32_t) { return move; }
    void stopEject() { speed = 0; }
    void finishEject() { finished = true; }
};

int main() {
    FakeEject h;
    EjectTask<FakeEject> task(h);
    EjectConfig c{1200000, 300000, 1000, 0};
    assert(ejectSetbackUm(68500,45000) == 68500);
    assert(ejectSetbackUm(79000,-45000) == 79000);
    assert(ejectFastTravel(376000,ejectSetbackUm(0,45000),30000,100,38) == 0);
    assert(ejectFastTravel(376000,68500,30000,100,38) == 277361);
    assert(ejectFastTravel(18000,0,30000,100,38) == 0);
    assert(ejectBrakeReserve(1200000,2992368,10) == 252613);
    int32_t first, total;
    assert(ejectDistances(10, -1, -100, -350, 10, first, total) && first == 120 && total == 360);
    assert(!ejectDistances(0, 1, 100, 110, 10, first, total));
    assert(task.start(c, 0));
    h.blocked = true;
    task.tick(1);
    assert(h.tail == 110 && h.speed == 1200000);
    h.move = EjectMove::Running;
    assert(task.tick(2) == EjectResult::Running);
    h.blocked = false;
    h.move = EjectMove::Complete;
    task.tick(3);
    task.tick(4);
    assert(h.tail == 350 && h.speed == 300000);
    assert(task.tick(5) == EjectResult::Complete && h.finished);
    h = FakeEject{};
    h.tail = 180;
    h.clear = false;
    assert(task.start(c, 10));
    task.tick(11);
    assert(h.tail == 180);
    task.tick(12);
    assert(h.tail == 350 && h.speed == 300000);
    assert(task.tick(13) == EjectResult::Fault && !h.finished && !h.speed);
    h = FakeEject{};
    assert(task.start(c, 20));
    task.tick(21);
    h.blocked = true;
    assert(task.tick(22) == EjectResult::Fault && !h.speed);
    h = FakeEject{};
    assert(task.start(c, 30));
    task.tick(31);
    h.ready = false;
    assert(task.tick(32) == EjectResult::Fault && !h.speed);
    assert(!task.start(c, 33));
    h.ready = true;
    assert(task.start(c, 40));
    assert(task.tick(1040) == EjectResult::TimedOut);
    assert(task.start(c, 1050));
    task.cancel();
    assert(task.result() == EjectResult::Cancelled);
}
