#pragma once

namespace obstruction_test {
// Keep the fake engine's camera and camera state separate from the scene node.
// These are the two live offsets read during the last, supplemental query.
struct Camera {
    std::byte pad[0x2B4]{};
    float compression{1};
};
struct State {
    std::byte pad[0x190]{};
    Vec endpoint{};
    std::uint32_t sentinel{0xCC112233};
};
static_assert(offsetof(Camera,compression)==0x2B4 && offsetof(State,endpoint)==0x190);
struct Fixture {
    Camera camera{};
    State state{};
    RE::NiAVObject* root{};
    Vec normal{}, point{}, start{}, end{}, via{};
    const Vec *from{}, *bend{};
    Vec* to{};
    float radius{}, minimum{};
    unsigned queries{}, finishes{};
    void *owner{}, *finishOwner{};
    std::uintptr_t *reference{}, *finishReference{}, arg{};
    bool third{}, discard{}, publishNew{};
};
inline Fixture* active{};

const void* lookup(void* camera,const Frame& f) {
    return camera==&active->camera && f.camera==active->root && f.playerHandle==42 ?
        &active->state : nullptr;
}

bool sweep(void* camera,const Vec* start,Vec* end,float radius,std::uintptr_t* ref,
           const Vec* bend,float minimum) {
    auto& h=*active;
    ++h.queries;
    h.owner=camera; h.reference=ref; h.from=start; h.to=end; h.bend=bend;
    h.radius=radius; h.minimum=minimum;
    if (!start || !end || !camera || !ref) return false;
    h.start=*start; h.end=*end;
    if (bend) h.via=*bend;
    if (h.publishNew) published.publish({});
    if (camera==&h.camera) h.camera.compression=1;
    if (h.discard) return false;
    // Sweep a sphere from the free side of a plane. Deliberately ignore
    // casts starting in solid space to exercise the independent final check.
    const float a=(*start-h.point).dot(h.normal)-radius;
    const float b=(*end-h.point).dot(h.normal)-radius;
    if (!(a>0 && b<0)) return false;
    const float fraction=a/(a-b);
    *end=*start+(*end-*start)*fraction;
    *ref=0xAD12;
    if (camera==&h.camera) h.camera.compression=fraction;
    return true;
}
void finish(void* camera,std::uintptr_t arg,std::uintptr_t* ref,bool third) {
    auto& h=*active;
    ++h.finishes;
    h.finishOwner=camera; h.arg=arg; h.finishReference=ref; h.third=third;
}
}

void obstructionChecks(RE::NiAVObject& camera,RE::NiAVObject& body,RE::NiAVObject& arms) {
    namespace o=obstruction;
    namespace t=obstruction_test;
    const auto previous=published.snapshot();
    const auto saved=camera;
    const auto native=o::original;
    const auto nativeFinish=o::originalFinish;
    const auto lookup=o::liveState;
    t::Fixture h{};
    t::active=&h; h.root=&camera;
    o::original=t::sweep; o::originalFinish=t::finish; o::liveState=t::lookup;
    const auto close=[](Vec a,Vec b){return (a-b).dot(a-b)<1.e-8f;};
    const Vec actor{4,-3,6}, pivot=actor+Vec{0,0,.92f};
    const Vec p=pivot+Vec{.33f,-2.f,1.35f};
    const Vec bend=pivot+Vec{.12f,-.1f,.23f};
    Pose scene{};
    scene.position=p;
    Frame f{&camera,&arms,&body,scene,scene,Clock::now(),true};
    f.playerPosition=actor;
    f.playerHandle=42;
    Pose eva=turnView({},-.79f,.69f,.33f);
    eva.position={-71,22,19};
    const auto stage=[&](const Frame& frame,const Pose& mapping) {
        published.publish({});
        published.publish(frame);
        writePose(camera.local,mapPose({},mapping,frame.scene));
        onWorld(&camera,nullptr);
        published.publish(frame);
    };
    std::uintptr_t ref{};
    for (const auto& mapping : {Pose{},eva}) {
        for (float bank : {pi,pi/2,-pi/2}) {
            const bool floor=bank==pi;
            f.view=turnView(scene,0,0,bank);
            f.lift={0,0,floor ? .14f : 0.f};
            f.time=Clock::now();
            const auto project=[&](Vec v){return pivot+f.lift+f.view.world(v-pivot);};
            h.normal=floor ? Vec{0,0,1} : Vec{bank>0 ? -1.f : 1.f,0,0};
            h.point=floor ? actor : pivot-h.normal*.78f;
            const float radius=floor ? .18f : .114f;
            stage(f,mapping);
            const auto queried=h.queries;
            // This is the two-stage native path. Stage one feeds stage two.
            auto shoulder=bend;
            ref=7;
            check(!o::onSweep(&h.camera,&pivot,&shoulder,radius,&ref,nullptr,0) &&
                  !std::memcmp(&shoulder,&bend,sizeof bend) && ref==7 &&
                  close(h.start,project(pivot)) && close(h.end,project(bend)),
                  "clear shoulder sweep uses rolled endpoints and returns exact native miss");
            auto end=p;
            check(o::onSweep(&h.camera,&shoulder,&end,radius,&ref,nullptr,0) &&
                  h.queries==queried+2 && ref==0xAD12 && h.reference==&ref &&
                  h.owner==&h.camera && !h.bend && h.radius==radius &&
                  close(h.start,project(shoulder)) && close(h.end,project(p)),
                  "second cast follows rolled shoulder and preserves ownership and radius");
            const float distance=(h.start-h.point).dot(h.normal)-radius;
            const float tHit=distance/(h.start-h.end).dot(h.normal);
            check(close(end,shoulder+(p-shoulder)*tHit) && published.snapshot().castContact,
                  "clipped endpoint returned to native unrolled frame");
            auto alternate=p;
            check(o::onSweep(&h.camera,&pivot,&alternate,radius,&ref,&bend,.031f) &&
                  h.bend && close(h.via,project(bend)) && h.minimum==.031f &&
                  near((project(alternate)-h.point).dot(h.normal),radius),
                  "alternate bend projects through the same frame");
            // Model smoothing trying to send the camera beyond the surface.
            h.state.endpoint=p;
            h.camera.compression=.375f;
            ref=0x42;
            const auto finishes=h.finishes;
            o::onFinish(&h.camera,0xABCD,&ref,true);
            check(h.queries==queried+4 && h.finishes==finishes+1 &&
                  h.finishOwner==&h.camera && h.finishReference==&ref && h.arg==0xABCD && h.third &&
                  h.camera.compression==.375f && ref==0x42 && h.state.sentinel==0xCC112233 &&
                  close(h.state.endpoint,p) && close(h.start,pivot) && close(h.end,project(p)) &&
                  h.radius==radius && !h.bend && h.minimum==0,
                  "final probe is independent of native compression, contact and pose");
            const auto delta=project(p)-pivot;
            const auto safe=pivot+delta*((radius-(pivot-h.point).dot(h.normal))/delta.dot(h.normal));
            const auto stop=published.snapshot().cameraStop;
            check(stop && close(stop->nativeEnd,p) && close(stop->safeEnd,safe),
                  "capsule-to-lens sphere cast guards the rolled floor or wall");
            const auto local=camera.local;
            onWorld(&camera,nullptr);
            const auto lens=readPose(camera.world);
            check(close(lens.position,mapping.position+mapping.world(safe)) &&
                  close(lens.up,mapping.world(f.view.up)) && close(lens.forward,mapping.world(f.view.forward)) &&
                  !std::memcmp(&local,&camera.local,sizeof local),
                  "camera stops in scene or EVA without changing lens orientation or native local pose");
            auto jump=scene;
            jump.position=p+Vec{0,-1,0};
            writePose(camera.local,mapPose({},mapping,jump));
            onWorld(&camera,nullptr);
            check(close(readPose(camera.world).position,mapping.position+mapping.world(project(jump.position))),
                  "discard stale stop when camera zoom changes");
            stage(f,mapping);
            check(!published.snapshot().cameraStop && !published.snapshot().castContact &&
                  published.snapshot().castRadius==0,"next input retires previous sweep and stop");
            // The shoulder can begin behind a wall and miss. The independent
            // probe must still pull the camera back to the free side.
            const auto outside=p+Vec{0,.25f,0};
            end=p;
            check(!o::onSweep(&h.camera,&outside,&end,radius,&ref,nullptr,0) &&
                  !published.snapshot().castContact,"outside shoulder miss is preserved");
            o::onFinish(&h.camera,9,&ref,true);
            onWorld(&camera,nullptr);
            check(close(readPose(camera.world).position,mapping.position+mapping.world(safe)),
                  "solid-side shoulder miss corrected from inside the capsule");
            auto restoring=f;
            restoring.preview=true;
            restoring.time=Clock::now();
            menuMask.store(2);
            published.publish({});
            published.publish(restoring);
            end=p;
            o::onSweep(&h.camera,&pivot,&end,radius,&ref,nullptr,0);
            published.publish(restoring);
            o::onFinish(&h.camera,9,&ref,true);
            writePose(camera.local,mapPose({},mapping,scene));
            onWorld(&camera,nullptr);
            check(published.snapshot().cameraStop &&
                  close(readPose(camera.world).position,mapping.position+mapping.world(safe)),
                  "inverted restore keeps first sweep through duplicate refresh and EVA mapping");
            menuMask.store(0);
        }
    }
    // Sweep through a full roll at shallow and steep pitch. These include
    // the nearly inverted and side-on ranges from the transport playtest.
    // Compute the expected lens independently in camera-local coordinates.
    unsigned stopped{},clear{};
    for (const auto& mapping : {Pose{},eva}) {
        for (const auto normal : {Vec{0,0,1},Vec{1,0,0},Vec{0,-1,0}}) {
            for (const float pitch : {-1.29f,-.34f,.13f,.79f,1.31f}) {
                Frame spinning=f;
                spinning.scene=turnView(turnView({},.43f,0,0),0,pitch,0);
                const Vec offset{.57f,-2.35f,1.12f};
                spinning.scene.position=pivot+spinning.scene.world(offset);
                h.normal=normal;
                h.point=pivot-normal*.92f;
                const Vec start=pivot;
                for(int angle=1;angle<=359;angle+=4) {
                    spinning.time=Clock::now();
                    spinning.view=turnView(spinning.scene,0,0,angle*degrees);
                    spinning.lift=headClearance(spinning.scene,spinning.view,{.11f,.03f,1.67f},.92f,1.f).lift;
                    stage(spinning,mapping);
                    const auto target=pivot+spinning.lift+spinning.view.world(offset);
                    const auto gap=(target-h.point).dot(normal)-.18f;
                    h.state.endpoint=spinning.scene.position;
                    auto end=h.state.endpoint;
                    const auto before=published.snapshot();
                    o::onSweep(&h.camera,&start,&end,.18f,&ref,nullptr,0);
                    o::onFinish(&h.camera,0,&ref,true);
                    onWorld(&camera,nullptr);
                    const auto view=readPose(camera.world);
                    const auto local=mapping.local(view.position-mapping.position);
                    const float fraction=gap<0.f ? .74f/(.74f-gap) : 1.f;
                    const auto expected=pivot+(target-pivot)*fraction;
                    check(before.renderBasis && close(local,expected) &&
                          (local-h.point).dot(normal)>.1799f &&
                          close(view.forward,mapping.world(spinning.view.forward)),
                          "simultaneous pitch and roll respect the solid surface and preserve screen direction");
                    if (gap<0.f) ++stopped;
                    else ++clear;
                }
            }
        }
    }
    check(stopped>0 && clear>0,"angle sweep exercised clear views and actual obstructions");
    h.state.endpoint=p;
    h.discard=true;
    f.time=Clock::now();
    t::Camera other{};
    const auto pass=[&](void* owner,const Vec& source,const Vec& via,float radius) {
        const auto startCount=h.queries;
        const auto finishCount=h.finishes;
        auto end=p;
        check(!o::onSweep(owner,&source,&end,radius,&ref,&via,.25f) && h.queries==startCount+1 &&
              h.owner==owner && h.from==&source && h.to==&end && h.bend==&via && h.reference==&ref &&
              h.minimum==.25f && h.radius==radius && !std::memcmp(&end,&p,sizeof end),
              "ineligible sweep forwards native arguments exactly once");
        o::onFinish(owner,123,&ref,true);
        check(h.finishes==finishCount+1 && h.queries==startCount+1 && h.finishOwner==owner,
              "ineligible finish forwards once without additional probes");
    };
    const Pose identity{};
    stage(f,identity);
    pass(&other,pivot,bend,.18f);
    pass(&h.camera,pivot,bend,1.5f);
    pass(&h.camera,pivot,bend,0);
    pass(&h.camera,pivot+Vec{0,30,0},bend,.18f);
    pass(&h.camera,pivot,bend+Vec{0,0,21},.18f);
    menuMask.store(1);
    pass(&h.camera,pivot,bend,.18f);
    menuMask.store(0);
    installed.store(false);
    pass(&h.camera,pivot,bend,.18f);
    installed.store(true);
    auto reject=[&](Frame invalid) {
        stage(invalid,identity);
        pass(&h.camera,pivot,bend,.18f);
    };
    auto bad=f; bad.time-=std::chrono::seconds(1); reject(bad);
    bad=f; bad.third=false; reject(bad);
    bad=f; bad.view=scene; reject(bad);
    bad=f; bad.playerHandle=43; reject(bad);
    bad=f; bad.playerPosition.reset(); reject(bad);
    bad=f; bad.lift.z=std::numeric_limits<float>::quiet_NaN(); reject(bad);
    published.publish({}); published.publish(f);
    pass(&h.camera,pivot,bend,.18f);

    stage(f,identity);
    auto end=p;
    o::onSweep(&h.camera,&pivot,&end,.18f,&ref,nullptr,0);
    const auto count=h.queries;
    h.state.endpoint=p+Vec{31,0,0};
    o::onFinish(&h.camera,0,&ref,true);
    h.state.endpoint=p;
    o::onFinish(&h.camera,0,&ref,false);
    o::onFinish(&other,0,&ref,true);
    check(h.third && h.queries==count && !published.snapshot().cameraStop,
          "outlying endpoint, alternate view and foreign camera cannot request a probe");
    h.discard=false;
    h.publishNew=true;
    o::onFinish(&h.camera,0,&ref,true);
    check(!published.snapshot().cameraStop && !published.snapshot().camera,
          "scene transition inside sweep cannot publish stale contact");
    o::original=native; o::originalFinish=nativeFinish; o::liveState=lookup;
    t::active=nullptr;
    camera=saved;
    published.publish(previous);
}
