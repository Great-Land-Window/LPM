#include <assert.h>
#include "../LPM/forward_geometry.h"
#include "../LPM/reference_pass.h"

int main() {
    auto g = nominalMachineGeometry();
    ClampConfig c{};
    c.linealDirection = 1;
    c.upperCut = {true,0};
    c.uncertaintyUm = 500;
    c.maxTickMs = 10;
    c.leadingAtBeam1Um = -308000;
    c.leadingAtBeam3Um = 37000;
    AxisDriverUnits x{};
    assert(x.configure(100, 1500000, 3000000, 3000000));
    LinealHomeConfig h{};
    h.forwardSeekVelocityUmPerSecond = 300000;
    auto plan = h;
    assert(resolveForward(g,c,x,plan));
    assert(plan.forwardBeamOffsetUm == 326490); // 345 - 15 - 3 - 0.5 - 0.01 mm
    plan = h;
    c.upperCut.milliDegreesFromSquare = -45000;
    c.leadingAtBeam1Um = -265000;
    c.leadingAtBeam3Um = 69000;
    assert(resolveForward(g,c,x,plan));
    assert(plan.forwardBeamOffsetUm == 315490);
    plan = h;
    c.upperCut.milliDegreesFromSquare = 45000;
    c.leadingAtBeam1Um = -281000;
    c.leadingAtBeam3Um = 75000; // synthetic high tip at Z=70
    assert(resolveForward(g,c,x,plan));
    assert(plan.forwardBeamOffsetUm == 312490); // B2 first, even above wheel track
    plan = h;
    g.beam2.xUm -= 10000;
    assert(resolveForward(g,c,x,plan) && plan.forwardBeamOffsetUm == 302490);
    plan = h;
    c.leadingAtBeam3Um += 501;
    assert(!resolveForward(g,c,x,plan));
    c.leadingAtBeam3Um -= 501;
    c.maxTickMs = 1500;
    assert(!resolveForward(g,c,x,plan));
    plan.forwardBeamOffsetUm = 261832;
    assert(resolveForward(g,c,x,plan) && plan.forwardBeamOffsetUm == 261832);

    // Owner-supplied overall heights. Clamp contact is below the tip on frame.
    g = nominalMachineGeometry();
    c.upperCut = {true,45000};
    c.lowerCut = {true,-45000};
    assert(projectBeamTips(g,68500,c));
    assert(c.leadingAtBeam1Um == -282500 && c.leadingAtBeam3Um == 73500);
    assert(c.trailingAtBeam1Um == -333500 && c.trailingAtBeam2Um == 25500);
    c.upperCut = {true,-45000};
    c.lowerCut = {true,45000};
    assert(projectBeamTips(g,79000,c));
    assert(c.leadingAtBeam1Um == -265000 && c.leadingAtBeam3Um == 69000);
    assert(c.trailingAtBeam1Um == -351000 && c.trailingAtBeam2Um == -20000);
    // Door sash uses the same roller-plane tips despite a taller profile.
    assert(projectBeamTips(g,94400,c));
    assert(c.leadingAtBeam1Um == -265000 && c.leadingAtBeam3Um == 69000);
    assert(c.trailingAtBeam1Um == -351000 && c.trailingAtBeam2Um == -20000);
    c.linealDirection = -1;
    assert(projectBeamTips(g,79000,c) && c.leadingAtBeam3Um == 5000);
    c.upperCut = c.lowerCut = {true,0};
    assert(projectBeamTips(g,77700,c) && c.leadingAtBeam3Um == 37000);
    assert(!projectBeamTips(g,52000,c));

    ReferencePass pass;
    int32_t span, b2, b3;
    pass.start(-30000);
    pass.sample(315000,true,true);
    pass.sample(313900,true,false);
    pass.fineReference(315010,37000);
    assert(!pass.read(span,b2,b3));
    pass.sample(691990,false,true);
    assert(pass.read(span,b2,b3) && span == 1000000 && b2 == 345000 && b3 == 345010);
    pass.start(1000);
    pass.sample(331000,false,false);
    pass.sample(346000,false,true);
    pass.fineReference(346000,37000);
    assert(pass.read(span,b2,b3) && span == 330000 && b2 == 345000 && b3 == 345000);
}
