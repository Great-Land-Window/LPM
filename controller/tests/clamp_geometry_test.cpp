#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/clamp_geometry.h"
int main() {
    // Arbitrary simulation-only dimensions; these are not machine settings.
    ClampAllowedZone zones[] = {{10000, 40000}, {60000, 90000}};
    ClampGeometryInput in{true, true, 0, 100000, 25000, 0, 500, 1000, 1000, 1000, 0, zones, 2};
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::InsideZone);
    in.geometryVerified = false;
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::Unknown);
    in.geometryVerified = true;
    in.workpiecePositionValid = false;
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::Unknown);
    in.workpiecePositionValid = true;
    in.clampXUm = 50000;
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::OutsideZone);
    in.clampXUm = 15000;
    in.velocityUmPerSecond = 10000; // over 0.5 s the lower edge approaches
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::OutsideZone);
    in.velocityUmPerSecond = -10000; // same location, moving away from lower edge
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::InsideZone);
    in.clampXUm = 87000;
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::OutsideZone);
    in.clampXUm = 25000;
    in.velocityUmPerSecond = 0;
    in.positionUncertaintyUm = 13001;
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::OutsideZone);
    in.positionUncertaintyUm = 0;
    in.extraTravelUm = 14001;
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::OutsideZone);
    in.extraTravelUm = 0;
    in.responseTimeMs = 0;
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::Unknown);
    in.responseTimeMs = 500;
    zones[1].beginUm = 30000; // overlapping zones are invalid input
    CHECK(evaluateClampGeometry(in) == ClampGeometryDecision::Unknown);
}
