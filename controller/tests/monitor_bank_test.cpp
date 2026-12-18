#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/spindle_bank.h"
#include "../LPM/torque_monitor.h"

int main() {
    SpindleMonitor monitors[4];
    SpindleBank bank(monitors, 4);
    SpindleMonitorConfig rpm{900, 1100, 1000, 100, 500};
    CHECK(!bank.start(4, rpm, 0));
    CHECK(bank.start(2, rpm, 0));
    CHECK(!bank.start(0, rpm, 0));
    CHECK(bank.sample(0, 1000, 1) == SpindleMonitorState::Idle);
    CHECK(bank.sample(2, 1000, 1) == SpindleMonitorState::Ready);
    CHECK(bank.sample(2, 500, 2) == SpindleMonitorState::Ready);
    CHECK(bank.tick(102) == SpindleMonitorState::FaultSpeed);
    CHECK(!bank.start(1, rpm, 103));
    bank.stop();
    CHECK(bank.start(3, rpm, 104));
    bank.stop();

    TorqueMonitor torque;
    TorqueLimits limits{-60.0f, 70.0f, 100};
    CHECK(torque.configure(limits));
    CHECK(torque.sample(20.0f, 0) == TorqueStatus::InRange);
    CHECK(torque.sample(-61.0f, 0xfffffff0u) == TorqueStatus::OutOfRange);
    CHECK(torque.sample(-61.0f, 84) == TorqueStatus::Fault);
    CHECK(torque.unavailable() == TorqueStatus::Fault);
    CHECK(!torque.configure(limits));
    torque.disable();
    CHECK(torque.configure(limits));
    CHECK(torque.sample(80.0f, 10) == TorqueStatus::OutOfRange);
    CHECK(torque.unavailable() == TorqueStatus::NoMeasurement);
    CHECK(torque.sample(80.0f, 200) == TorqueStatus::OutOfRange);
    CHECK(torque.sample(0.0f, 201) == TorqueStatus::InRange);
    CHECK(torque.sample(80.0f, 300) == TorqueStatus::OutOfRange);
    CHECK(torque.sample(0.0f, 400) == TorqueStatus::Fault);
}
