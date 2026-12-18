#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/axis_driver_units.h"

int main() {
    AxisDriverUnits x{};
    CHECK(x.configure(26.7346886, 897711, 3740459, 1870230));
    CHECK(x.velocityCountsPerSecond == 24000);
    CHECK(x.accelerationCountsPerSecond2 == 100000);
    CHECK(x.decelerationCountsPerSecond2 == 50000);
    int32_t value;
    CHECK(x.velocity(-299237, value) && value == -8000);
    CHECK(!x.velocity(INT32_MIN, value));
    CHECK(!x.velocity(37, value));
    CHECK(x.position(-1122, value) && value == -30);
    CHECK(!x.position(1, value));
    CHECK(x.travelUm(-100, 6899, value) && value < 261832);
    CHECK(x.travelUm(-100, 6900, value) && value == 261832);
    CHECK(x.travelUm(7092, 0, value) && value == -265273);
    CHECK(!x.travelUm(INT32_MAX, INT32_MIN, value));
    CHECK(!x.travelUm(0, INT32_MAX, value));
    CHECK(!x.configure(160, 1, 625000, 625000));
}
