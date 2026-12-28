#define CHECK(c) do { if (!(c)) __builtin_trap(); } while (0)
#include "../LPM/clamp_control.h"
#include "../../hmi/job_validation.h"

struct Wheels {
    bool down[4]{};
    void writeWheel(size_t i, bool value) { down[i] = value; }
};
using Manager = ClampControl<Wheels>;

// Nominal wheel centers. Synthetic miter, timing approvals and clearances.
static ClampConfig job() {
    return {true,true,true,1,
        {{-265000,100,1000,0},{-75000,100,1000,0},
         {55000,100,1000,0},{245000,100,1000,0}},
        {{LinealProfile::Frame,LinealEnd::LowerX,-45000,{5000,0,0,0},true},
         {LinealProfile::Frame,LinealEnd::UpperX,0,{},true}},
        LinealProfile::Frame,{true,-45000},{true,0},0,
        -308000,37000,37000,380000,1000,10,2,-311000,150000,1000000};
}

static void start(Manager &m, const ClampConfig &c) {
    CHECK(Manager::valid(c,1000000));
    m.begin(c,1000000,0);
    for (int i=10; i<=100; i+=10) CHECK(m.tick(i,0,false));
    CHECK(m.prepare(350000,100) && m.captureLeading(0));
}

int main() {
    Wheels wheels;
    Manager m(wheels);
    ClampConfig c = job();
    // 236 mm from the corrected trailing tip to wheel 2, minus 2 mm of
    // allowances, divided by 110 ms. Always round the speed bound down.
    CHECK(Manager::searchLimit(c,1000000) == 1000000);
    start(m,c);
    int32_t value;
    CHECK(!m.lengthKnown() && !m.measuredLengthUm(value));
    CHECK(!m.holeMotorTargetUm(10000,0,value));
    for (int mm=1; mm<=797; ++mm) {
        const int32_t motor = mm*1000 - (mm > 345 ? 335000 : 0);
        CHECK(m.tick(100+mm*3,motor,mm<797));
        CHECK(!wheels.down[0]);
        if (mm == 234) CHECK(!wheels.down[1] && !m.supported());
        if (mm == 235) CHECK(wheels.down[1] && !m.supported());
        if (mm == 269) CHECK(m.supported());
        if (mm == 345) {
            m.stopped();
            CHECK(m.reference(true,10000));
            CHECK(m.prepare(350000,100+345*3));
        }
        if (mm < 797) CHECK(!m.lengthKnown() && !m.measuredLengthUm(value));
    }
    CHECK(m.measuredLengthUm(value) && value == 800000);
    CHECK(m.trailingUm() == -311000 && !wheels.down[0]);
    CHECK(m.tick(2494,463000,false) && !wheels.down[0] && m.supported());
    CHECK(m.holeMotorTargetUm(100000,0,value) && value == 73000);
    m.invalidate();
    CHECK(!m.measuredLengthUm(value));

    // A short piece clears beam 1 before the fine datum.
    start(m,c);
    CHECK(!m.tick(101,396000,false) && m.tooShort());

    // The trailing edge must be consistent with the configured range and job.
    start(m,c);
    CHECK(!m.tick(101,1000,false));
    start(m,c);
    CHECK(!m.tick(101,1000000,true));
    c.lengthUm = 800000;
    start(m,c);
    CHECK(!m.tick(101,500000,false));
    c.lengthUm = 0;
    c.rules[0].insetUm[1] = 234000;
    CHECK(!Manager::valid(c,1000000));
    c = job();
    c.energizedDownVerified = false;
    CHECK(!Manager::valid(c,1000000));

    const LinealProfile profiles[] = {LinealProfile::Frame, LinealProfile::Sash};
    for (auto profile : profiles) {
        const int length = profile == LinealProfile::Frame ? 400 : 450;
        CHECK(checkJobLengthMm(profile,length,false) == LengthCheck::Accepted);
        CHECK(checkJobLengthMm(profile,length-0.1,false) == LengthCheck::TooShort);
        CHECK(checkJobLengthMm(profile,0,false) == LengthCheck::Invalid);
        CHECK(checkJobLengthMm(profile,0,true) == LengthCheck::MeasureFirst);
        c = job();
        c.profile = c.rules[0].profile = c.rules[1].profile = profile;
        c.lowerCut = {true,0};
        c.rules[0].milliDegreesFromSquare = c.rules[0].insetUm[0] = 0;
        c.trailingAtBeam1Um = -308000;
        c.minimumLengthUm = 0;
        c.lengthUm = length*1000 - 1;
        CHECK(!Manager::valid(c,1000000));
        ++c.lengthUm;
        CHECK(Manager::valid(c,1000000));
        c.lengthUm = 0;
        start(m,c);
        CHECK(m.speedLimit() == (length == 400 ? 936363u : 1000000u));
        for (int mm=1; mm<=length; ++mm) {
            CHECK(m.tick(100+mm*3,mm*1000,mm<length));
            if (mm == 345) {
                CHECK(!m.lengthKnown());
                CHECK(wheels.down[1] && m.supported());
                m.stopped();
                CHECK(m.reference(true,345000));
                CHECK(m.prepare(350000,100+mm*3));
            }
        }
        CHECK(m.measuredLengthUm(value) && value == length*1000);
        m.restoreLimit(1000000);
        if (length == 450) CHECK(m.speedLimit() == 1000000);
        m.stopped();
        m.beginEject();
        CHECK(m.prepare(m.speedLimit(),(100+length*3)));
        // Exercise every remaining handoff at the calculated limit using
        // the full configured loop gap. Only the final release may drop grip.
        bool lastSeated = false;
        for (int i=1; i<=120; ++i) {
            const int pos = length*1000 + static_cast<int64_t>(m.speedLimit())*i/100;
            CHECK(m.tick((100+length*3)+i*10,pos,false));
            if (wheels.down[3] && m.settled()) lastSeated = true;
            CHECK(m.supported() || (lastSeated && !m.commandedDown()));
        }
        CHECK(lastSeated && m.exited());

        // Without an eject request, do not release the last seated wheel.
        start(m,c);
        for (int mm=1; mm<=length; ++mm)
            CHECK(m.tick(100+mm*3,mm*1000,mm<length));
        const auto before = m.commandedDown();
        CHECK(!m.tick(101+length*3,1100000,false));
        CHECK(m.state() == ClampState::Fault && before && m.commandedDown() == before);
    }
    CHECK(checkJobLengthMm(LinealProfile::DoorSash,499.9,false) == LengthCheck::TooShort);
    CHECK(checkJobLengthMm(LinealProfile::DoorSash,500,false) == LengthCheck::Accepted);
    CHECK(checkJobLengthMm(LinealProfile::Mullion,349.9,false,350) == LengthCheck::TooShort);
    CHECK(checkJobLengthMm(LinealProfile::Mullion,350,false,350) == LengthCheck::Accepted);
    CHECK(checkJobLengthMm(LinealProfile::Mullion,400,false,410) == LengthCheck::TooShort);
    CHECK(checkJobLengthMm(LinealProfile::Frame,NAN,false) == LengthCheck::Invalid);
}
