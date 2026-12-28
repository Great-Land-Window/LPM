#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/startup_task.h"
struct FakeStartup {
    bool estop = false, alarm = false, power = false;
    int enables = 0, moves = 0, stops = 0, references = 0;
    StartupAxis enabled[3]{};
    unsigned lit = 7, blocked = 0;
    unsigned darkMask() { return (lit ^ 7u) | blocked; }
    void emitter(unsigned channel, bool on) {
        if (on) lit |= 1u << channel;
        else lit &= ~(1u << channel);
    }
    void safeOutputs() {}
    void hubPower(bool value) { power = value; }
    bool estopActive() { return estop; }
    bool fault() { return alarm; }
    bool configureAxes() { return true; }
    bool enable(StartupAxis axis) { enabled[enables++] = axis; return true; }
    bool ready(StartupAxis) { return true; }
    bool relativeUm(StartupAxis, int32_t) { ++moves; return true; }
    bool parkZ(uint32_t) { ++moves; return true; }
    StartupMove moveStatus(StartupAxis) { return StartupMove::Complete; }
    bool setReferenceUm(StartupAxis a, int32_t um) {
        CHECK((a == StartupAxis::Y && um == 0) || (a == StartupAxis::Z && um == -45119));
        ++references;
        return true;
    }
    void stop() { ++stops; }
};
int main() {
    FakeStartup h;
    StartupTask<FakeStartup> task(h);
    StartupConfig c{5938, 45119, -5000, 10000};
    h.power = true;
    h.blocked = 1;
    CHECK(!task.start(c, 0));
    h.blocked = 0;
    CHECK(task.start(c, 0));
    for (unsigned t = 10; t <= 700; t += 5) {
        task.tick(t);
        const unsigned phase=t/100;
        CHECK(h.lit==(phase==7 ? 7u : phase%2 ? 1u<<(phase/2) : 0u));
        CHECK(!h.enables && h.power);
    }
    CHECK(h.lit == 7 && h.power && !h.enables);
    h.blocked = 2;
    CHECK(task.tick(770) == StartupResult::Running);
    CHECK(task.tick(775) == StartupResult::LaserFault && !h.enables);
    h.blocked = 0;
    CHECK(task.start(c, 2400));
    task.cancel();
    CHECK(h.lit == 7 && task.result() == StartupResult::Cancelled);
    CHECK(task.start(c, 2500));
    CHECK(task.tick(2601) == StartupResult::LaserFault && h.lit == 7);
    CHECK(task.start(c, 2700)); h.estop = true;
    CHECK(task.tick(2701) == StartupResult::Fault && h.lit == 7);
    h.estop = false;
    CHECK(task.start(c, 3000));
    for (unsigned t = 3010; t <= 3795; t += 5) task.tick(t);
    CHECK(h.power && !h.enables);
    task.tick(3800);
    CHECK(!h.power && h.lit == 7);
    h.blocked = 1;
    CHECK(task.tick(3801) == StartupResult::Interrupted && !h.enables);
    h.blocked = 0;
    CHECK(task.start(c, 5500));
    for (unsigned t = 5510; t <= 7900; t += 10) task.tick(t);
    CHECK(task.tick(17900) == StartupResult::TimedOut);
    CHECK(task.start(c, 18000));
    for (unsigned t = 18010; t <= 25500; t += 10) task.tick(t);
    CHECK(task.result() == StartupResult::Complete && h.lit == 7 && h.power);
    CHECK(h.enables == 3 && h.enabled[0] == StartupAxis::Z && h.enabled[2] == StartupAxis::X);
    CHECK(h.moves == 2 && h.references == 2);
}
