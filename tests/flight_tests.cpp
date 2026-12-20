#include "flight.hpp"
#include <iostream>
#include <limits>
#include <cstdlib>

using namespace rzg;
static unsigned checks{};
void check(bool v, const char* what) {
    ++checks;
    if (!v) {
        std::cerr << "FAIL " << what << '\n';
        std::exit(1);
    }
}
bool near(float x, float y) { return std::abs(x-y) < .00015f; }
bool near(Vec a, Vec b) { return near(a.x,b.x) && near(a.y,b.y) && near(a.z,b.z); }

#include "loop_checks.hpp"

void lockedHorizonChecks() {
    const Session player{4,8,12};
    const auto same=[](const Pose& a,const Pose& b) {
        return near(a.right,b.right) && near(a.forward,b.forward) && near(a.up,b.up);
    };
    for (const float elevation : {-pi/2,-.8f,0.f,.61f,pi/2})
    for (const float bank : {-pi/2,0.f,.78f,pi/2,pi})
    for (const bool first : {false,true})
    for (const bool swap : {false,true}) {
        const auto start=turnView(turnView(turnView({},.38f,0,0),0,elevation,0),0,0,bank);
        Flight f{player,start};
        Settings settings{};
        settings.swapStrafe=swap;
        const auto step=[&](Vec move,float right=0.f,float up=0.f,bool modifier=false) {
            Axes axes{move,right,up};
            check(f.step(player,axes,.1f,modifier,false,settings,{},1.f,first),
                  "valid control mode input");
            return axes.move;
        };
        f.switchMode();
        check(f.mode.normalMode && !f.mode.normalPitch && same(f.view,start),
              "locking chooses the exact current horizon even at a world pole");
        for (const bool modifier : {false,true}) {
            check(near(step({1,0,0},0,0,modifier),start.right) && f.sideJet==SideJet::left,
                  "locked right strafe uses the left jet");
            check(near(step({-1,0,0},0,0,modifier),start.right*-1) && f.sideJet==SideJet::right,
                  "locked left strafe uses the right jet");
            check(near(step({0,1,0},0,0,modifier),start.forward) && same(f.view,start),
                  "modifiers cannot roll or redirect locked forward thrust");
        }
        // Predict in the original lock frame, independent of the implementation.
        // A full yaw cycle while pitched must not tilt the local horizon.
        step({},0,5.f);
        for (int i=1;i<=32;++i) {
            step({},pi*10.f/16);
            const float yaw=pi*i/16;
            const auto heading=start.forward*std::cos(yaw)+start.right*std::sin(yaw);
            const auto lateral=start.right*std::cos(yaw)-start.forward*std::sin(yaw);
            const auto aim=heading*std::cos(.5f)+start.up*std::sin(.5f);
            check(f.view.valid() && near(f.mode.normalPitch,.5f) && near(f.view.right,lateral) &&
                  near(f.view.forward,aim),"pitched yaw stays in the selected local frame");
        }
        check(near(step({0,0,1}),start.up) && near(step({0,0,-1}),start.up*-1),
              "up and down follow the locked horizon while looking up");
        check(near(step({0,-1,0}),f.view.forward*-1),"backward thrust follows the new sightline");
        for (const float limit : {FlightMode::maxPitch,FlightMode::minPitch}) {
            step({},0,limit*40.f);
            check(near(f.mode.normalPitch,limit) &&
                  near(f.view.forward,start.forward*std::cos(limit)+start.up*std::sin(limit)),
                  "both pitch limits are relative to the selected up axis");
        }
        const auto exitView=f.view;
        f.switchMode();
        step({});
        check(!f.mode.normalMode && !f.mode.normalPitch && same(f.view,exitView),
              "unlocking keeps the latest view, including changes made while locked");
        step({1,0,0},0,0,swap);
        check(!near(f.view.up,exitView.up) && near(f.view.forward,exitView.forward),
              "free roll works again with the configured modifier");
        const auto nextUp=f.view.up;
        f.switchMode();
        check(near(step({0,0,1}),nextUp),"relocking replaces the old horizon");
    }
}

int main() {
    loopChecks();
    lockedHorizonChecks();
    const Settings s{};
    const Session player{1,2,3};
    Flight f;
    for (int fps : {20,30,60,90,120,144,240}) {
        f.reset();
        Axes initial{{1,0,0},0,0};
        check(f.step(player,initial,0,false,false,s,{},3.f) && f.mode.normalMode &&
              near(initial.move,{1,0,0}),"first sideways input strafes");
        f.switchMode();
        for (int i=0; i<fps*4; ++i) {
            Axes a{{1,1,0}, 0,0};
            check(f.step(player, a, 1.f/fps, false, false, s,{},3.f), "valid state");
            check(near(a.move, {0,1,0}), "roll plus forward never strafes");
            if (i+1 == fps) check(near(bankOf(f.view),pi/2), "90 degrees after one second");
            if (i+1 == fps*2) check(near(std::abs(bankOf(f.view)),pi), "inverted after two seconds");
        }
        check(near(bankOf(f.view),0), "full turn regardless of framerate");
    }
    f.view=turnView({},0,0,pi/2);
    Axes a{{1,0,0},0,0};
    f.step(player,a,.016f,true,false,s,{},3.f);
    check(near(a.move,{0,0,-1}),"lateral thrust follows tilted screen");
    a = {{0,-1,1},0,0};
    f.step(player,a,.016f,false,false,s,{},3.f);
    check(near(a.move,{1,-1,0}),"local up becomes right");
    f.view=turnView({},0,0,pi);
    a = {{.5f,0,.2f},0,0};
    f.step(player,a,.016f,true,false,s,{},3.f);
    check(near(a.move,{-.5f,0,-.2f}),"thrust remains relative to inverted screen");
    f.view=turnView({},0,0,pi/4);
    a = {{1,1,0},0,0};
    f.step(player,a,.016f,true,false,s,{},3.f);
    check(a.valid() && near(a.move,{1,0,0}),"diagonal thrust bounded and direction preserved");
    f.view=turnView({},0,0,pi/2);
    a = {{0,1,0},0,0};
    f.step(player,a,.016f,true,false,s,{},3.f);
    check(near(a.move,{1,0,0}),"thruster mode uses screen up");
    Settings lateralOnly = s;
    lateralOnly.verticalThrusters = false;
    a = {{1,1,0},0,0};
    f.step(player,a,.016f,true,false,lateralOnly,{},3.f);
    check(near(a.move,{0,1,-1}),"optional lateral only mapping");
    f.view=turnView({},0,0,-.7f);
    a = {{0,0,0},0,0};
    f.step(player,a,.016f,false,false,s,{},3.f);
    check(near(bankOf(f.view),-.7f),"no auto leveling");
    f.step(player,a,.016f,false,true,s,{},3.f);
    check(near(bankOf(f.view),0),"manual level");
    a.move.x=.1f;
    f.step(player,a,.016f,false,false,s,{},3.f);
    check(near(bankOf(f.view),0) && near(a.move.x,0),"dead zone");
    a.move.x=1;
    f.step(player,a,12,false,false,s,{},3.f);
    check(near(bankOf(f.view),9*degrees),"long frame capped");
    a.move.x=-1;
    f.step(player,a,.1f,false,false,s,{},3.f);
    check(near(bankOf(f.view),0),"left opposes right");
    Settings swapped = s;
    swapped.swapStrafe = swapped.invertRoll = true;
    a.move.x=1;
    f.step(player,a,.1f,false,false,swapped,{},3.f);
    check(near(a.move.x,1) && near(bankOf(f.view),0),"strafe default");
    f.step(player,a,.1f,true,false,swapped,{},3.f);
    check(near(a.move.x,0) && bankOf(f.view) < 0,"swapped roll and inversion");
    for (auto session : {Session{4,2,3},Session{4,5,3},Session{4,5,6}}) {
        f.view=turnView({},0,0,1);
        f.step(session,a,.1f,false,false,s,{},3.f);
        check(near(bankOf(f.view),0),"session reset on actor cell or controller change");
    }
    f.view=turnView({},0,0,1);
    check(!f.step({},a,.1f,false,false,s,{},3.f) && near(bankOf(f.view),0),"missing identity");
    a.move.x = 2;
    check(!f.step(player,a,.016f,false,false,s,{},3.f) && a.move.x==2,"unexpected input left intact");
    a = {{1,0,0},std::numeric_limits<float>::quiet_NaN(),0};
    check(!f.step(player,a,.016f,false,false,s,{},3.f) && a.move.x==1,"invalid values left intact");

    // Pitched, non-axis-aligned first person sample from the user's prior EVA camera capture.
    Pose native{{-.79269195f,.60962212f,0},{-.59995627f,-.78012347f,-.17736803f},
                {-.10812752f,-.14059822f,.98414457f},{1.169476f,-.5025334f,1.7618876f},1};
    const auto view=sightline(native);
    check(view && near(view->right,native.right) && near(std::sin(view->elevation),native.forward.z),
          "recover heading and elevation from a tilted view");
    for (float sign : {-1.f,1.f}) {
        Pose vertical{{0,1,0},{0,0,sign},{sign,0,0}};
        const auto pole=sightline(vertical);
        check(pole && near(pole->right,vertical.right) && near(pole->elevation,sign*pi/2),
              "retain camera heading while looking straight up or down");
    }
    for (int i=-360; i<=360; i+=3) {
        const float angle=i*degrees;
        const auto c=turnView(native,0,0,angle);
        check(c.valid() && near(c.position,native.position) && near(c.forward,native.forward),"roll preserves aim and position");
        const auto direction=sightline(c);
        check(direction && near(direction->right,view->right) && near(direction->elevation,view->elevation),
              "camera bank does not feed back into heading or pitch");
        const auto arms=pivoted(native,rebase(native,native,c),s.eyeHeight);
        check(arms.valid() && near(arms.up,c.up) && near(arms.right,c.right),"arms match camera bank");
        check(near(arms.position+arms.up*s.eyeHeight,native.position+native.up*s.eyeHeight),"eye pivot fixed");
        Pose base;
        base.scale = 1.04f;
        const auto body=pivoted(base,turnView(turnView(base,0,pi/4,0),0,0,angle),s.bodyPivot);
        check(body.valid() && near(body.forward, {0,.7071068f,.7071068f}),"third person pitch");
        check(near(body.position+body.up*(base.scale*s.bodyPivot),{0,0,base.scale*s.bodyPivot}),"body pivot fixed");
        Vec v{.23f,.54f,-.61f};
        const auto mapped=native.local(c.world(v));
        check(near(mapped,{v.x*std::cos(angle)+v.z*std::sin(angle),v.y,v.z*std::cos(angle)-v.x*std::sin(angle)}),
              "camera and steering agree");
        check(near(c.local(native.world(mapped)),v),"reversible");
    }
    Pose invalid;
    invalid.right = invalid.up;
    check(!sightline(invalid),"invalid camera basis rejected");
    a={};
    check(!f.step(player,a,.01f,false,false,s,invalid,3.f),"degenerate model ignored");
    invalid = {};
    invalid.position.z = std::numeric_limits<float>::infinity();
    check(!f.step(player,a,.01f,false,false,s,invalid,3.f),"non-finite model ignored");
    std::cout << "Flight checks passed: " << checks << '\n';
}
