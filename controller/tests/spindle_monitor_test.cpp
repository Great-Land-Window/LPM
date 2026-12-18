#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/spindle_monitor.h"

int main() {
    uint32_t measured = 0;
    CHECK(spindlePulseDurationToRpm(1250, measured) && measured == 12000);
    CHECK(spindlePulseDurationToRpm(2500, measured) && measured == 6000);
    CHECK(!spindlePulseDurationToRpm(0, measured));
    uint16_t mv = 99;
    CHECK(initialSpindleCommandMv(1, 6000, mv) && mv == 5000);
    CHECK(initialSpindleCommandMv(2, 12000, mv) && mv == 5000);
    CHECK(initialSpindleCommandMv(3, 12000, mv) && mv == 10000);
    CHECK(!initialSpindleCommandMv(3, 12001, mv));
    CHECK(!initialSpindleCommandMv(0, 0, mv));
    SpindleMonitor m;
    SpindleMonitorConfig c{900, 1100, 1000, 100, 250};
    CHECK(m.start(c, 0xfffffff0u));
    CHECK(m.sample(500, 10) == SpindleMonitorState::SpinningUp);
    CHECK(m.sample(1000, 100) == SpindleMonitorState::Ready);
    CHECK(m.sample(800, 110) == SpindleMonitorState::Ready);
    CHECK(m.sample(1000, 150) == SpindleMonitorState::Ready);
    CHECK(m.sample(1200, 160) == SpindleMonitorState::Ready);
    CHECK(m.tick(259) == SpindleMonitorState::Ready);
    CHECK(m.tick(260) == SpindleMonitorState::FaultSpeed);
    CHECK(m.sample(1000, 261) == SpindleMonitorState::FaultSpeed);
    CHECK(!m.start(c, 261));
    m.stop();
    CHECK(m.start(c, 100));
    CHECK(m.tick(350) == SpindleMonitorState::FaultFeedback);
    m.stop();
    c.feedbackTimeoutMs = 2000;
    CHECK(m.start(c, 100));
    CHECK(m.sample(500, 200) == SpindleMonitorState::SpinningUp);
    CHECK(m.tick(1100) == SpindleMonitorState::FaultSpinup);
    m.stop();
    c.outOfRangeDelayMs = 0;
    CHECK(!m.start(c, 0));
}
