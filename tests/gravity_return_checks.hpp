#pragma once

void gravityReturnChecks(RE::PlayerCharacter& pc,RE::PlayerCamera& cam,RE::NiAVObject& camera,
                         RE::NiAVObject& arms,RE::NiAVObject& body,RE::NiAVObject& other,
                         auto& manager,auto& tick,const auto& render) {
    using Mode=RE::CameraState;
    const auto close=[](Vec a,Vec b) { return (a-b).dot(a-b)<1.e-8f; };
    const auto aligned=[&](const Pose& a,const Pose& b) {
        return a.valid() && close(a.forward,b.forward) && close(a.up,b.up) && close(a.right,b.right);
    };
    // Exercise each branch of the shortest-turn extraction, including
    // exact half-turns around mixed axes in a moving native frame.
    auto base=turnView({},.55f,-.71f,0);
    base.position={12,17,25};
    const auto moving=turnView(base,-.54f,.17f,0);
    for (auto axis : {Vec{1,0,0},Vec{0,1,0},Vec{0,0,1},Vec{2,-1,.7f},Vec{-1,3,-1},Vec{-2,.5f,3}}) {
        axis=axis.unit();
        auto rotate=[&](Pose p,float a){return turnView(p,-axis.z*a,axis.x*a,axis.y*a);};
        for (int i=-360;i<=360;++i) {
            const auto target=rotate(base,i*degrees);
            const auto q=ViewCorrection::between(base,target);
            check(q.angle<=pi+.00001f && aligned(q.apply(base,1),target) &&
                  aligned(q.apply(moving,0),moving),"shortest turn endpoints, including poles");
            if (std::abs(i)!=180) {
                const int shortWay=i>180 ? i-360 : i< -180 ? i+360 : i;
                const auto halfway=q.apply(moving,.5f);
                check(aligned(halfway,rotate(moving,shortWay*degrees*.5f)) &&
                      close(halfway.position,moving.position),"shortest arc follows a changing native view");
            }
        }
    }

    const auto oldDelta=realTimeDelta;
    const auto oldBridge=saveBridge;
    const auto oldLocation=pc.location;
    const auto oldHome=home;
    const auto oldMode=cam.mode;
    const auto oldWanted=wanted;
    const auto oldCamera=camera.local;
    const auto oldArms=arms.local;
    const auto oldBody=body.world;
    const auto oldPitch=options.flight.pitchBody;
    float dt=1.f/60.f;
    realTimeDelta=&dt;
    pc.location={};
    home=false;
    options.flight.pitchBody=true;
    static bool captured{};
    saveBridge.capture=[](auto*,const Pose&,bool,FlightMode) {captured=true;};
    saveBridge.forget=[] {captured=false;};
    const auto begin=[&](Mode mode,float bank) {
        ++resets;
        cam.mode=mode;
        wanted={};
        pc.zero=true;
        pc.gravity=0;
        camera.local={};
        camera.local.translate=mode==Mode::kThirdPerson ? Vec{.31f,-2.1f,1.52f} : Vec{0,0,1.67f};
        arms.local={};
        body.world={};
        tick();
        pilot.flight.view=turnView({},0,0,bank);
        tick();
        render(arms);
        render(camera);
        check(captured && !pilot.leveling,"flight is saveable before gravity returns");
        wanted={{.62f,-.5f,.3f},.91f,-.84f};
        pc.gravity=.5f;
    };
    const auto unchanged=[&] {
        const auto input=tick();
        check(!std::memcmp(&input,&wanted,sizeof input),"gravity owns input immediately");
        check(!pilot.flight.owner.actor && !pilot.padModifier,"gravity retires pilot");
        check(!captured,"gravity clears saved flight angle");
    };
    for (auto mode : {Mode::kFirstPerson,Mode::kIronSights,Mode::kThirdPerson}) {
        const bool third=mode==Mode::kThirdPerson;
        for (int fps : {20,30,60,120,240}) for (float bank : {pi,pi*.5f,-pi*.5f,1.5f*pi}) {
            dt=1.f/fps;
            begin(mode,bank);
            const auto start=readPose(camera.world);
            if (bank<0) {pc.gravity=0;pc.zero=false;}
            unchanged();
            render(camera);
            check(published.snapshot().settling() && aligned(readPose(camera.world),start) &&
                  close(camera.world.translate,start.position),"first gravity frame preserves the displayed pose");
            check(near(pilot.leveling->duration,bank==pi ? .34f : .24f),"short angle-based duration");
            float lastAngle=bank==pi ? pi : pi*.5f;
            int steps=0;
            while (pilot.leveling && steps<fps) {
                ++steps;
                const auto native=turnView({},.24f*steps*dt,-.35f*steps*dt,0);
                writePose(camera.local,native);
                camera.local.translate=third ? Vec{.31f,-2.1f,1.52f} : Vec{0,0,1.67f};
                unchanged();
                render(arms);
                render(camera);
                const auto shown=readPose(camera.world);
                const auto angle=ViewCorrection::between(native,shown).angle;
                check(angle<=lastAngle+.0001f && shown.valid(),"return converges while native look moves");
                lastAngle=angle;
                if (!third) check(close(shown.position,camera.local.translate),"first-person eye never displaced");
                if (!pilot.leveling) break;
                const auto f=published.snapshot();
                check(f.settling() && f.sideJet==SideJet::none && !f.held && !f.preview &&
                      aligned(shown,f.lensView()) && !bodyMotion(other,f),"visual release is player-only");
                if (third) {
                    const auto motion=bodyMotion(body,f);
                    check(motion && aligned(motion->to,shown),"third-person body and camera return together");
                    const auto path=obstruction::path(f);
                    check((path && close(path->project(camera.local.translate),shown.position)) ||
                          angle<.0001f,"collision follows the returning shoulder");
                }
            }
            check(!pilot.leveling && !published.matches(&camera) && !published.visual &&
                  lastAngle<.0001f && steps*dt<=.34f+dt+.0001f && steps*dt>=.23f,
                  "native presentation fully restored at every frame rate");
            unchanged();
            check(!published.matches(&camera),"steady gravity cannot restart the animation");
        }
    }
    dt=1.f/60;
    begin(Mode::kThirdPerson,pi);
    unchanged();
    unchanged();
    const auto partial=published.snapshot().view;
    pc.gravity=0;
    wanted={};
    tick();
    check(!pilot.leveling && captured && pilot.flight.mode.normalMode && aligned(pilot.flight.view,partial),
          "a short gravity pulse resumes flight from the partial bank");

    begin(Mode::kThirdPerson,pi);
    auto orbit=published.snapshot();
    orbit.orbitView=turnView(orbit.view,.89f,-.35f,0);
    published.publish(orbit);
    unchanged();
    auto initial=published.snapshot();
    check(initial.settling() && aligned(initial.lensView(),orbit.lensView()) && aligned(initial.view,orbit.view),
          "orbit and body start at their own displayed rotations");
    unchanged();
    const auto during=published.snapshot();
    const float heldTime=1.f;
    std::memcpy(manager.data()+0xAC,&heldTime,sizeof heldTime);
    manager[0xB2]=std::byte{1};
    wanted={};
    pc.gravity=0;
    tick();
    check(aligned(pilot.flight.view,during.view) && aligned(published.snapshot().lensView(),during.lensView()),
          "Select orbit cannot become the flight heading when zero G returns");
    manager[0xB2]=std::byte{};
    const float released=0;
    std::memcpy(manager.data()+0xAC,&released,sizeof released);

    options.flight.pitchBody=false;
    begin(Mode::kThirdPerson,pi*.5f);
    pc.gravity=0;
    wanted={};
    pilot.flight.view=turnView(turnView(turnView({},.4f,0,0),0,.7f,0),0,0,pi*.5f);
    tick();
    const auto pilotView=pilot.flight.view;
    pc.gravity=1;
    unchanged();
    check(aligned(published.snapshot().view,turnView({},0,0,pi*.5f)) &&
          aligned(published.snapshot().lensView(),pilotView),"roll-only body keeps a separate lens");
    pc.gravity=0;
    tick();
    check(aligned(pilot.flight.view,pilotView),"roll-only body does not discard flight pitch");
    options.flight.pitchBody=true;

    for (auto mode : {Mode::kFirstPerson,Mode::kThirdPerson}) {
        begin(mode,pi*.5f);
        unchanged();
        dt=.22f;
        unchanged();
        const auto raw=turnView({},.13f,.07f,0);
        const auto tail=published.snapshot();
        writePose(camera.local,raw);
        render(camera);
        const auto expected=rebase(raw,tail.scene,tail.lensView());
        check(tail.settling() && aligned(readPose(camera.world),expected),
              "landing animation after input still updates the displayed camera");
        unchanged();
        render(camera);
        check(!published.visual && aligned(readPose(camera.world),raw),"last draw returns to native");
        dt=1.f/60.f;
    }
    begin(Mode::kThirdPerson,pi);
    unchanged();
    menus.ProcessEvent({"PauseMenu",true},nullptr);
    check(!published.holding && !published.visual,"pause cannot freeze a gravity return as flight");
    menus.ProcessEvent({"PauseMenu",false},nullptr);
    unchanged();
    check(!published.visual && !pilot.leveling,"resume cannot revive an expired turn");

    begin(Mode::kThirdPerson,pi);
    cam.target=0x91;
    unchanged();
    cam.target=pc.nativeHandle;
    check(!published.matches(&camera),"a foreign camera cannot inherit the release");
    begin(Mode::kFirstPerson,pi);
    unchanged();
    ++resets;
    unchanged();
    check(!published.matches(&camera),"load cancels a pending release");
    begin(Mode::kFirstPerson,pi);
    unchanged();
    cam.mode=Mode::kThirdPerson;
    unchanged();
    check(!published.visual,"different perspective retires the previous rig");
    begin(Mode::kThirdPerson,pi);
    const auto oldCell=pc.parentCell;
    int otherCell{};
    pc.parentCell=&otherCell;
    unchanged();
    pc.parentCell=oldCell;
    check(!published.visual,"no turn across a cell boundary");
    begin(Mode::kThirdPerson,pi);
    unchanged();
    auto stale=published.snapshot();
    stale.uprightAt=Clock::now()-std::chrono::milliseconds(1);
    published.publish(stale);
    render(camera);
    check(!obstruction::path(stale) && aligned(readPose(camera.world),readPose(camera.local)),
          "stopped input cannot leave a tilted render or collision pass behind");
    unchanged();
    begin(Mode::kFirstPerson,0);
    unchanged();
    check(!published.matches(&camera),"already upright hands off immediately");
    pc.location=oldLocation;
    camera.local=oldCamera;
    arms.local=oldArms;
    body.world=oldBody;
    pc.gravity=1;
    pc.zero=true;
    realTimeDelta=oldDelta;
    saveBridge=oldBridge;
    home=oldHome;
    wanted=oldWanted;
    cam.mode=oldMode;
    options.flight.pitchBody=oldPitch;
}
