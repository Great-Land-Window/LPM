#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/fault_supervisor.h"
struct Hardware { int stops = 0; void stopAll() { ++stops; } };
int main() {
    Hardware hardware;
    FaultSupervisor<Hardware> supervisor(hardware);
    TorqueStatus axes[] = {TorqueStatus::InRange, TorqueStatus::NoMeasurement, TorqueStatus::Disabled};
    CHECK(supervisor.tick(false, false, axes, 3, SpindleMonitorState::Ready) == SupervisorFault::None);
    axes[1] = TorqueStatus::Fault;
    CHECK(supervisor.tick(false, false, axes, 3, SpindleMonitorState::Ready) == SupervisorFault::Torque);
    CHECK(hardware.stops == 1);
    CHECK(supervisor.tick(true, true, axes, 3, SpindleMonitorState::FaultSpeed) == SupervisorFault::Torque);
    CHECK(hardware.stops == 1);
    CHECK(!supervisor.acknowledge(false));
    CHECK(supervisor.acknowledge(true));
    axes[1] = TorqueStatus::NoMeasurement;
    CHECK(supervisor.tick(false, false, axes, 3, SpindleMonitorState::FaultFeedback) == SupervisorFault::SpindleFeedback);
    CHECK(hardware.stops == 2);
    CHECK(supervisor.acknowledge(true));
    CHECK(supervisor.tick(true, true, axes, 3, SpindleMonitorState::FaultSpeed) == SupervisorFault::EStop);
    CHECK(hardware.stops == 3);
}
