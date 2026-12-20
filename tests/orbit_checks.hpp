#pragma once

void orbitChecks() {
    const auto close=[](Vec a,Vec b) { return (a-b).dot(a-b)<1.e-8f; };
    const auto aligned=[&](const Pose& a,const Pose& b) {
        return close(a.right,b.right) && close(a.forward,b.forward) && close(a.up,b.up);
    };
    constexpr float dt=1.f/60.f, speed=pi;
    FreeOrbit state;
    for (float pitch : {-pi/2,0.f,pi/2,2.2f}) {
        for (float bank : {0.f,pi/2,pi,-pi/2}) {
            Pose base=turnView(turnView(turnView({},.49f,0,0),0,pitch,0),0,0,bank);
            base.position={11,-7,2};
            base.scale=1.2f;
            for (bool horizontal : {true,false}) {
                state.reset();
                check(!state.lens(base),"no orbit before a hold");
                for (int i=1;i<=120;++i) {
                    Axes a{{.5f,-.2f,.1f},horizontal ? 1.f:0.f,horizontal ? 0.f:1.f};
                    state.step(true,a,dt,speed);
                    const auto p=state.lens(base);
                    const float angle=i*speed*dt;
                    const auto toward=horizontal ? base.right : base.up;
                    check(p && p->valid() && close(p->position,base.position) && p->scale==base.scale &&
                          close(p->forward,base.forward*std::cos(angle)+toward*std::sin(angle)) &&
                          close(horizontal ? p->up : p->right,horizontal ? base.up : base.right),
                          "free orbit completes a screen-relative loop at any pitch or bank");
                    check(a.lookRight==0 && a.lookUp==0 && close(a.move,{.5f,-.2f,.1f}),
                          "orbit consumes only look input");
                }
                Axes release{{1,0,0},.4f,-.6f};
                state.step(false,release,dt,speed);
                check(!state.lens(base) && release.lookRight==.4f && release.lookUp==-.6f,
                      "release returns control to flight on the same sample");
            }
        }
    }

    // A held orbit must follow subsequent player roll while leaving thrust
    // and the native follower identical to a pilot who never looked around.
    Flight pilotA, pilotB;
    const Session session{1,2,3};
    const auto scene=turnView({},.8f,.42f,1.2f);
    for (int i=0;i<120;++i) {
        Axes flightAxes{{1,.8f,0},0,0};
        auto lookAxes=flightAxes;
        if (i<30) lookAxes.lookRight=1;
        state.step(true,lookAxes,dt,speed);
        check(pilotA.step(session,flightAxes,dt,false,false,{},scene,speed) &&
              pilotB.step(session,lookAxes,dt,false,false,{},scene,speed) &&
              aligned(pilotA.view,pilotB.view) && close(flightAxes.move,lookAxes.move) &&
              near(flightAxes.lookRight,lookAxes.lookRight) && near(flightAxes.lookUp,lookAxes.lookUp),
              "free orbit does not steer the pilot during simultaneous roll and thrust");
        const auto lens=state.lens(pilotB.view);
        if (i>=29) check(lens && close(lens->forward,pilotB.view.right),
                         "held quarter-turn follows the new player-local right through a roll");
    }
    Axes mixed{{},0,1};
    const auto before=state.lens(scene);
    state.step(true,mixed,1.f,speed);
    const auto after=state.lens(scene);
    check(before && after && close(after->forward,before->forward*std::cos(speed*.1f)+
          before->up*std::sin(speed*.1f)),"second orbit axis uses the current screen and caps long frames");
    mixed.lookUp=std::numeric_limits<float>::quiet_NaN();
    state.step(true,mixed,dt,speed);
    check(!state.lens(scene) && std::isnan(mixed.lookUp),"bad axes discard orbit without masking invalid input");
    mixed={};
    state.step(true,mixed,dt,speed);
    const auto fresh=state.lens(scene);
    check(fresh && aligned(*fresh,scene),"new hold starts at current flight perspective");
    state.reset();
    check(!state.lens(scene),"session reset forgets orbit");
}
