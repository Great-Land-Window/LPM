#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/startup_task.h"
struct FakeStartup {
    bool estop = false, alarm = false, power = false;
    int enables = 0, moves = 0, stops = 0, references = 0;
    StartupAxis enabled[3]{};
    void safeOutputs() {}
    void hubPower(bool value) { power = value; }
    bool estopActive() { return estop; }
    bool fault() { return alarm; }
    bool configureAxes() { return true; }
    bool enable(StartupAxis axis) { enabled[enables++] = axis; return true; }
    bool ready(StartupAxis) { return true; }
    bool relativeUm(StartupAxis, int32_t) { ++moves; return true; }
    bool absoluteUm(StartupAxis, int32_t) { ++moves; return true; }
    StartupMove moveStatus(StartupAxis) { return StartupMove::Complete; }
    bool setReferenceUm(StartupAxis, int32_t) { ++references; return true; }
    void stop() { ++stops; }
};
int main() {
    FakeStartup h;
    StartupTask<FakeStartup> task(h);
    StartupConfig c{5938, 45119, -5000, 10000};
    CHECK(task.start(c, 0)); CHECK(!h.power);
    task.tick(2000); CHECK(h.power);
    task.tick(4000); task.tick(4001); task.tick(4002);
    task.tick(5002); task.tick(5003); task.tick(5004); task.tick(5005);
    CHECK(task.tick(5006) == StartupResult::Complete);
    CHECK(h.enables == 3 && h.enabled[0] == StartupAxis::Z && h.enabled[2] == StartupAxis::X);
    CHECK(h.moves == 3 && h.references == 2);
    CHECK(task.start(c, 6000)); h.estop = true;
    CHECK(task.tick(6001) == StartupResult::Fault && h.stops == 1);
    h.estop = false; CHECK(task.start(c, 7000));
    CHECK(task.tick(17000) == StartupResult::TimedOut && h.stops == 2);
}
