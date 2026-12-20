#pragma once

// This is an animation cache, separate from the movement fields in the
// input manager. Guard bytes model the neighbor fields of the 0x20 object.
namespace roll_test {
struct Channel {
    std::uintptr_t table{0x1111};
    unsigned count{7};
    float x{};
    std::uintptr_t name{0x2222};
    std::uintptr_t actor{};
};
static_assert(offsetof(Channel,x)==0x0C && offsetof(Channel,actor)==0x18 && sizeof(Channel)==0x20);
float raw{};
int calls{};
void native(void* object) {
    ++calls;
    static_cast<Channel*>(object)->x=raw;
}
SideJet graph(float x) {
    return x<-.4f ? SideJet::right : x>.4f ? SideJet::left : SideJet::none;
}
}

void rollChecks(RE::PlayerCharacter& pc,RE::PlayerCamera& cam,RE::NiAVObject& body,
                RE::NiAVObject& camera,auto& manager,auto& tick) {
    using namespace roll_test;
    const auto previous=jets::sampleX;
    const auto previousY=jets::sampleY,previousZ=jets::sampleZ;
    const auto settings=options;
    auto* child=body.child;
    auto* savedDelta=realTimeDelta;
    const float dt=1.f/60;
    realTimeDelta=&dt;
    jets::sampleX=jets::sampleY=jets::sampleZ=roll_test::native;
    RE::NiAVObject pack,left,right,other;
    body.child=&pack;
    pack.name="C_BackPack"; pack.parent=&body; pack.child=&left;
    left.name="FXNoGravBoostLeft"; left.parent=&pack; left.sibling=&right;
    right.name="FXNoGravBoostRight"; right.parent=&pack;
    Channel c;
    const auto owner=reinterpret_cast<uintptr_t>(&pc);
    c.actor=owner;
    const auto sample=[&](float x=0.f,jets::Sample callback=jets::onSampleX) {
        raw=x;
        const auto before=c;
        const auto inputsBefore=manager;
        const auto callsBefore=calls;
        callback(&c);
        check(calls==callsBefore+1 && c.table==before.table && c.count==before.count &&
              c.name==before.name && c.actor==before.actor && manager==inputsBefore,
              "one native cache update and no changes to input axes, owner or other fields");
        return c.x;
    };
    const auto turn=[&](float x) {
        wanted={{x,0,0},0,0};
        return tick();
    };
    const auto noMotion=[](const Axes& a) {
        return a.move.x==0 && a.move.y==0 && a.move.z==0;
    };
    foreground=true;
    alt=home=false;
    pc.zero=true;
    pc.gravity=1;
    cam.mode=RE::CameraState::kThirdPerson;
    camera.local={};
    turn(0);
    pc.gravity=0;
    turn(0);
    check(pilot.flight.mode.normalMode,"strafe before roll test");
    pilot.flight.switchMode();
    options.flight.deadzone=.12f;
    // Strafe left when upside down. The game needs positive room X for
    // movement, while the right outlet still needs negative pack X.
    RE::ButtonEvent sprint;
    pilot.flight.view=turnView({},0,0,pi);
    wanted={{-1,0,0},0,0};
    const auto inverted=tick(&sprint);
    check(near(inverted.move.x,1) && near(pilot.flight.view.up.z,-1),"inverted strafe keeps bank");
    check(graph(sample(inverted.move.x))==SideJet::right,"inverted Sprint-left fires right nozzle");
    sprint.value=0;
    wanted={};
    tick(&sprint);
    const auto packInput=[&](Vec nativeAxes) {
        return Vec{sample(nativeAxes.x),sample(nativeAxes.y,jets::onSampleY),
                   sample(nativeAxes.z,jets::onSampleZ)};
    };
    // Feed the projected controller values to the actual three callbacks.
    // Movement stays in the room, while the graph sees the original command.
    using Device=RE::InputEvent::DeviceType;
    const auto oldYaw=testYaw;
    for (const auto device : {Device::kGamepad,Device::kKeyboard,Device::kMouse}) {
        sprint.deviceType=device;
        sprint.value=1;
        tick(&sprint);
        for (const float yaw : {0.f,1.2f}) {
            testYaw=yaw;
            for (const float pitch : {-pi/2,-.55f,0.f,pi/2}) {
                for (const float bank : {-pi,-pi/2,-.9f,0.f,pi/2,pi}) {
                    const auto view=turnView(turnView(turnView({},.5f,0,0),0,pitch,0),0,0,bank);
                    pilot.flight.view=view;
                    for (const float x : {-1.f,1.f,.41f,-.41f}) {
                        wanted={{x,0,0},0,0};
                        const auto out=tick();
                        const auto packAxes=packInput(out.move);
                        const float co=std::cos(yaw),si=std::sin(yaw);
                        const Vec world{co*out.move.x+si*out.move.y,-si*out.move.x+co*out.move.y,out.move.z};
                        check(jet_test::close(world,view.right*x) &&
                              jet_test::close(pilot.flight.view.up,view.up),"strafe in screen space without roll");
                        check(graph(packAxes.x)==(x<0 ? SideJet::right : SideJet::left) &&
                              jet_test::close(packAxes,wanted.move),"only the opposite side receives thrust");
                    }
                    wanted={{-.55f,.52f,-.38f},0,0};
                    const auto diagonal=tick();
                    check(jet_test::close(packInput(diagonal.move),wanted.move) &&
                          jet_test::close(diagonal.move,thrust(view,wanted.move,yaw,false)),
                          "diagonal keeps local forward and vertical jets");
                }
            }
        }
        testYaw=0;
        pilot.flight.view={};
        wanted={{0,1,0},0,0};
        check(jet_test::close(tick().move,wanted.move) && !published.strafing.load() &&
              sample()==0,"Sprint forward stays forward and ends the strafe signal");
        for (const float x : {-.4f,0.f,.4f}) {
            const auto cmd=turn(x);
            check(graph(sample(cmd.move.x))==SideJet::none && near(cmd.move.x,x),
                  "small movement keeps the stock side-jet threshold");
        }
        sprint.value=0;
        wanted={{1,0,0},0,0};
        check(noMotion(tick(&sprint)) && !published.strafing.load(),"Sprint release restores roll");
        check(sample(.65f,jets::onSampleY)==.65f && sample(-.82f,jets::onSampleZ)==-.82f,
              "ordinary roll leaves other jet channels untouched");
    }
    testYaw=oldYaw;
    pilot.flight.view=turnView({},0,0,pi/2);
    sprint.deviceType=Device::kGamepad;
    sprint.value=1;
    wanted={{-1,0,0},0,0};
    const auto quarterTurn=tick(&sprint);
    check(near(quarterTurn.move.z,1) && jet_test::close(packInput(quarterTurn.move),wanted.move),
          "quarter turn strafes vertically in the room, right nozzle only");
    c.actor=reinterpret_cast<uintptr_t>(&other);
    check(jet_test::close(packInput(quarterTurn.move),quarterTurn.move),"NPC strafe channels untouched");
    c.actor=owner;
    right.name="Unsupported";
    tick();
    check(jet_test::close(packInput(quarterTurn.move),quarterTurn.move),"missing right outlet leaves all native channels");
    right.name="FXNoGravBoostRight";
    tick();
    menus.ProcessEvent({"PauseMenu",true},nullptr);
    check(jet_test::close(packInput(quarterTurn.move),quarterTurn.move),"pause suppresses strafe correction");
    menus.ProcessEvent({"PauseMenu",false},nullptr);
    cam.mode=RE::CameraState::kFirstPerson;
    pilot.flight.view=turnView({},0,0,pi);
    const auto first=tick(&sprint);
    check(near(first.move.x,1) && jet_test::close(packInput(first.move),first.move),
          "first-person movement works and keeps the arm channels native");
    cam.mode=RE::CameraState::kThirdPerson;
    pilot.flight.view={};
    sprint.disabled=true;
    check(noMotion(tick(&sprint)),"disabled Sprint cannot strafe");
    sprint.disabled=false;
    options.padSprint=false;
    check(noMotion(tick(&sprint)),"gamepad opt-out keeps roll");
    sprint.value=0;
    tick(&sprint);
    options.padSprint=true;
    sprint.deviceType=Device::kKeyboard;
    sprint.value=1;
    options.keySprint=false;
    check(noMotion(tick(&sprint)),"keyboard opt-out keeps roll");
    options.keySprint=true;
    sprint.value=0;
    wanted={};
    tick(&sprint);
    for (const bool invert : {false,true}) {
        options.flight.invertRoll=invert;
        for (const float direction : {-1.f,1.f,-.121f,.121f}) {
            pilot.flight.view={};
            const auto result=turn(direction);
            const bool leftRoll=pilot.flight.view.up.x<0;
            check(noMotion(result) && leftRoll==((direction<0)!=invert),
                  "banking has no translational input, including inverted bindings");
            const auto expected=leftRoll ? SideJet::right : SideJet::left;
            check(graph(sample())==expected,"opposite outlet even just above the stick dead zone");
            check(graph(sample(leftRoll ? 1.f : -1.f))==expected,
                  "roll selects its outlet over a conflicting sideways component");
            const float already=leftRoll ? -.83f : .91f;
            check(sample(already)==already,"native side already active is preserved");
            check(noMotion(turn(0)) && sample()==0,"stick release stops the request at any bank");
        }
    }
    options.flight.invertRoll=false;
    pilot.flight.view={};
    for (int i=0;i<252;i++) {
        const float side=i<241 ? -1.f : 1.f;
        check(noMotion(turn(side)) && graph(sample())==(side<0 ? SideJet::right : SideJet::left),
              "opposite outlet through a full revolution and immediate reversal");
    }
    check(noMotion(turn(.119f)) && sample()==0,"stick noise below dead zone");
    home=true;
    turn(-1);
    check(sample()==0,"leveling does not signal left or right");
    home=false;
    alt=true;
    turn(-1);
    check(sample(.19f)==-1.f,"Left Alt strafe uses local input");
    options.flight.swapStrafe=true;
    check(noMotion(turn(1)) && graph(sample())==SideJet::left,"roll modifier in strafe-by-default mode");
    alt=false;
    turn(1);
    check(sample()==1.f,"releasing roll modifier restores strafe");
    options.flight.swapStrafe=false;
    pilot.flight.view={};
    wanted={{-1,.8f,.2f},0,0};
    const auto result=tick();
    const auto thrustExpected=pilot.flight.view.world({0,.8f,.2f});
    check(jet_test::close(result.move,thrustExpected) && graph(sample(result.move.x))==SideJet::right,
          "roll with forward and vertical thrust keeps the flight vector");
    c.actor=reinterpret_cast<uintptr_t>(&other);
    check(sample(.07f)==.07f,"different actor never receives the player effect");
    c.actor=owner;
    for (const auto menu : {"PauseMenu","PhotoModeMenu"}) {
        turn(-1);
        menus.ProcessEvent({menu,true},nullptr);
        check(sample()==0,"no rolling jet requested by menus");
        menus.ProcessEvent({menu,false},nullptr);
        check(sample()==0,"held frame cannot restart the jet");
        turn(0);
    }
    turn(-1);
    const auto frame=published.snapshot();
    check(graph(sample())==SideJet::right,"regular gameplay resumes");
    for (int i=0;i<3;++i) {
        auto f=frame;
        if (i==0) f.preview=true;
        if (i==1) f.time-=std::chrono::seconds(1);
        if (i==2) ++f.generation;
        published.publish(f);
        check(sample()==0,"no request from load previews, expired frames or reset sessions");
    }
    right.name="Unsupported";
    turn(-1);
    check(sample()==0,"missing opposite nozzle leaves the native value");
    right.name="FXNoGravBoostRight";
    pack.parent=&other;
    turn(-1);
    check(sample()==0,"foreign pack cannot authorize an effect");
    pack.parent=&body;
    body.child=nullptr;
    turn(1);
    check(sample()==0,"no pack means no injected animation cue");
    body.child=&pack;
    cam.mode=RE::CameraState::kFirstPerson;
    turn(-1);
    check(sample()==0,"first-person arm graph remains native");
    cam.mode=RE::CameraState::kThirdPerson;
    turn(1);
    check(graph(sample())==SideJet::left,"third-person effect returns on POV switch");
    pc.gravity=1;
    turn(1);
    check(sample(.25f)==.25f,"normal gravity remains native");
    body.child=child;
    pc.gravity=0;
    wanted={};
    options=settings;
    realTimeDelta=savedDelta;
    jets::sampleX=previous;
    jets::sampleY=previousY;
    jets::sampleZ=previousZ;
}
