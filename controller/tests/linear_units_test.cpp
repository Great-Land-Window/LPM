#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/linear_units.h"

int main() {
    using namespace LinearUnits;
    int32_t um, counts;
    CHECK(mmToUm(123.4, um) && um == 123400 && umToMm(um) == 123.4);
    CHECK(mmToUm(0.1, um) && um == 100);
    CHECK(mmToUm(-5.0, um) && um == -5000);
    CHECK(umToCounts(um, 160, counts) && counts == -800);
    CHECK(countsToUm(counts, 160, um) && um == -5000);
    CHECK(umToCounts(10000, 26.7346886, counts) && counts == 267);
    CHECK(countsToUm(267, 26.7346886, um) && um == 9987);
    CHECK(umToCounts(-100, 25, counts) && counts == -3);
    CHECK(!mmToUm(NAN, um) && !mmToUm(2147483.648, um));
    CHECK(!umToCounts(INT32_MAX, 2000, counts));
    CHECK(!countsToUm(INT32_MIN, 160, um));
    CHECK(!countsToUm(10, 0, um) && !umToCounts(10, INFINITY, counts));
    uint32_t rate;
    CHECK(rateToCounts(405, 160, 65, rate) && rate == 64);
    CHECK(!rateToCounts(405, 160, 64, rate));
    CHECK(!rateToCounts(6, 160, 64, rate));
}
