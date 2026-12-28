#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/lineal_home_task.h"

struct FakeHome {
    bool b1 = false, b2 = false, b3 = false, allowed = true, alarm = false;
    int32_t pos = 0, reference = 0, speed = 0;
    int stops = 0, captures = 0;
    bool permitted() { return allowed; }
    bool fault() { return alarm; }
    bool beam1() { return b1; } bool beam2() { return b2; } bool beam3() { return b3; }
    int32_t mark = 0;
    void markX() { mark = pos; }
    bool xTravelUm(int32_t &um) { um = pos - mark; return true; }
    bool velocityUmPerSecond(int32_t v) { speed = v; return true; }
    bool backoffUm(int32_t d, int32_t v) { CHECK(d == -30 && v == 100); return true; }
    bool absoluteUm(int32_t) { return true; }
    HomeMove moveStatus() { return HomeMove::Complete; }
    void stop() { ++stops; speed = 0; }
    bool setEndReferenceUm(bool forward) { reference = forward ? 1 : -1; return true; }
    bool seated = false;
    bool supported() { return seated; }
    bool readyForFine() { return true; }
    bool lengthKnown() { return true; }
    bool contactRequested() { return true; }
    bool wheelsRaised() { return true; }
    bool captureLeading() { ++captures; return true; }
};
int main() {
    FakeHome h;
    LinealHomeTask<FakeHome> task(h);
    LinealHomeConfig c{8000, 10, 1000, -30, 7000,
                       5347, 16000, 2000, 100, 7092, 10000};
    CHECK(task.start(HomeEnd::Forward, c, 0));
    task.tick(0); task.tick(200);
    CHECK(h.speed == 8000);
    h.b1 = true; task.tick(201);
    task.tick(202);
    CHECK(h.speed == 0);
    task.tick(250);
    CHECK(h.speed == 0);
    h.seated = true;
    h.pos = 7000; task.tick(302);
    CHECK(h.captures == 1 && h.speed == 1000);
    h.b3 = true; task.tick(303); task.tick(304);
    h.b3 = false; task.tick(804); CHECK(h.speed == 10);
    h.b3 = true; CHECK(task.tick(805) == HomeResult::Complete);
    CHECK(h.reference == 1);
    h.b1 = false; h.b2 = true; h.b3 = false;
    CHECK(task.start(HomeEnd::Reverse, c, 1000));
    task.tick(1000); task.tick(1001); task.tick(1201);
    task.tick(1202); h.b2 = false; task.tick(1203);
    task.tick(1703);
    h.b2 = true; task.tick(1704); task.tick(1754);
    task.tick(2254); CHECK(h.speed == 10);
    h.b2 = false; CHECK(task.tick(2255) == HomeResult::Complete);
    CHECK(h.reference == -1);
    CHECK(task.start(HomeEnd::Forward, c, 3000));
    task.tick(3000); CHECK(task.tick(13000) == HomeResult::TimedOut);
    CHECK(task.start(HomeEnd::Forward, c, 14000, 60000));
    task.tick(14000); task.tick(14200);
    h.pos += 1000000;
    CHECK(task.tick(74199) == HomeResult::Running && h.speed == 8000);
    CHECK(task.tick(74200) == HomeResult::StockTimeout && h.speed == 0);
    for (unsigned i = 0; i < 3; ++i) {
        h.b1 = h.b2 = h.b3 = false;
        CHECK(task.start(HomeEnd::Forward, c, 75000));
        task.tick(75000); task.tick(75200);
        (i ? h.b2 : h.b3) = true;
        if (i == 2) h.b1 = true; // same sample, order unknown
        CHECK(task.tick(75201) == HomeResult::BeamOrder && h.speed == 0);
    }
    CHECK(task.start(HomeEnd::Forward, c, 76000));
    h.alarm = true; CHECK(task.tick(76001) == HomeResult::Fault);
}
