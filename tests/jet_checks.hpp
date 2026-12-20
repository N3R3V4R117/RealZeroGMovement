#pragma once

// Replay creation, attachment, ordinary scene traversal and the separate
// pooled simulation clock. Use a native-style parent × local composer in
// place of the other callbacks' simpler local-copy fixture.
namespace jet_test {
using N=RE::NiAVObject;
using X=RE::NiTransform;
unsigned ticks{}, nativeCalls{};
N* received{};
float seconds{};
X atTick{};
Pose compose(const Pose& a,const Pose& b) {
    return {a.world(b.right),a.world(b.forward),a.world(b.up),
            a.position+a.world(b.position)*a.scale,a.scale*b.scale};
}
X transform(Pose p) {
    X out{};
    writePose(out,p);
    out.scale=p.scale;
    return out;
}
void* native(N* node,RE::NiUpdateData*) {
    ++nativeCalls;
    if (!node->parent) node->world=node->local;
    else if (node->flags&(1ull<<45)) node->world=node->parent->world;
    else node->world=transform(compose(readPose(node->parent->world),readPose(node->local)));
    return node;
}
void sample(N* node,float dt) {
    ++ticks;
    received=node;
    seconds=dt;
    atTick=node->world;
}
bool close(Vec a,Vec b) { return (a-b).dot(a-b)<2.5e-8f; }
bool close(Pose a,Pose b) {
    return close(a.position,b.position) && close(a.right,b.right) && close(a.forward,b.forward) &&
           close(a.up,b.up) && near(a.scale,b.scale);
}
bool same(const X& a,const X& b) { return std::memcmp(&a,&b,sizeof a)==0; }
}

void jetChecks() {
    using namespace jet_test;
    const auto lastFrame=published.snapshot();
    const auto lastWorld=updateWorld;
    const auto lastTick=jets::original;
    const auto lastTable=particleTable;
    const auto lastOptions=options;
    updateWorld=native;
    jets::original=sample;
    options.flight.pitchBody=true;
    particleTable=0xAA08;
    N body,arms,camera,pack,fx,nozzle,npc,foreign,other;
    RigidFixture fixture;
    auto& puff=fixture.shape;
    puff.table=particleTable;
    fixture.skin=&nozzle;
    pack.parent=&body; pack.name="C_BackPack";
    fx.parent=&pack; fx.name="Spacesuit_Assault_01_BoostPackFX_C";
    nozzle.parent=&fx; nozzle.flags=0xE;
    foreign.parent=&npc; foreign.name=fx.name;
    other.parent=&foreign; other.name="FXNoGravBoostRight";
    const Vec actor{5,-7,2};
    Frame f{&camera,&arms,&body,{},{},Clock::now(),true};
    f.playerPosition=actor;
    f.playerHandle=0x42;
    const auto publish=[&] {
        f.time=Clock::now();
        published.publish(f);
        if (f.renderBasis) {
            std::scoped_lock lock(published.lock);
            published.frame.renderBasis=f.renderBasis;
        }
    };
    const auto refresh=[&] {
        const auto before=puff.world;
        const auto count=ticks;
        jets::onTick(&puff,.0152f);
        check(ticks==count+1 && received==&puff && seconds==.0152f && same(before,atTick),
              "manager forwards one native velocity sample before changing the emitter");
    };
    Pose evamap{{0,1,0},{0,0,1},{1,0,0},{-85,33,90}};
    for (const auto& mapping : {Pose{},evamap}) {
        Pose rig=turnView({},.2f,0,0);
        rig.position=actor;
        body.world=transform(compose(mapping,rig));
        const auto bodyBefore=body.world;
        for (auto name : {"FXNoGravBoostRight","FXNoGravBoostLeft","FXNoGravBoostTop",
                          "FXNoGravBoostBottom","FXNoGravBoostMiddle"}) {
            nozzle.name=name;
            Pose socket=turnView({},-.8f,.4f,.2f);
            socket.position={.1f,-.2f,.05f};
            nozzle.local=transform(socket);
            Pose local=turnView({},.1f,.2f,-.3f);
            local.position={.023f,-.034f,.012f};
            puff.local=transform(local);
            const auto localBefore=puff.local, socketBefore=nozzle.local;
            // One particle lives through the entire roll. Only four scene
            // updates run. Animation and view change on every manager tick.
            for (int i=0;i<=144;++i) {
                const auto bank=i*2.5f*degrees;
                f.scene=turnView({},-.4f,.27f,0);
                f.view=i==144 ? f.scene : turnView(turnView({},.33f,.92f*std::sin(bank),0),0,0,bank);
                f.lift={0,0,i>=55 && i<94 ? .16f : 0.f};
                f.renderBasis=compose(mapping,f.scene);
                publish();
                Pose mount=turnView({},.57f,.14f*std::sin(bank),-.12f);
                mount.position=actor+Vec{.01f*std::sin(bank),-.39f,1.47f};
                mount.scale=1.17f;
                fx.world=transform(compose(mapping,mount));
                const auto fxBefore=fx.world;
                // Independent oracle rotating a point and all three axes
                // around the player's visible torso pivot before EVA staging.
                const auto project=[&](Pose raw) {
                    const auto turn=[&](Vec a) { return f.view.world(f.scene.local(a)); };
                    const auto pivot=actor+Vec{0,0,options.flight.bodyPivot};
                    return compose(mapping,Pose{turn(raw.right),turn(raw.forward),turn(raw.up),
                        pivot+f.lift+turn(raw.position-pivot),raw.scale});
                };
                const auto portPose=compose(mount,socket);
                const auto expected=project(compose(portPose,local));
                if (!(i%45)) {
                    const auto prior=nativeCalls;
                    check(onWorld(&nozzle,nullptr)==&nozzle && nativeCalls==prior+1 &&
                          close(readPose(nozzle.world),project(portPose)),
                          "zero G outlet is aligned before creation takes the transform");
                    if (!i) {
                        puff.parent=nullptr;
                        check(onParticle(&puff,nullptr)==&puff && close(readPose(puff.world),expected),
                              "initial particle gets exact current port before attachment");
                    }
                    puff.parent=&nozzle;
                    check(onParticle(&puff,nullptr)==&puff && close(readPose(puff.world),expected),
                          "attached particle inherits nozzle exactly once");
                    onWorld(&nozzle,nullptr);
                    onParticle(&puff,nullptr);
                    check(close(readPose(puff.world),expected),"repeated scene traversal cannot add bank");
                }
                if (i==1) {
                    puff.world.translate={-1,-2,-3};
                    check(!close(readPose(puff.world),expected),"stale emitter differs from the live nozzle");
                }
                refresh();
                check(close(readPose(puff.world),expected),
                      "pooled jet follows held thrust through skipped frames, animation, pitch, roll and leveling");
                refresh();
                check(close(readPose(puff.world),expected) && same(puff.local,localBefore) &&
                      same(nozzle.local,socketBefore) && same(body.world,bodyBefore) && same(fx.world,fxBefore),
                      "repeated simulation does not drift or edit upstream animation");
            }
        }
    }

    // Particle sampling can occur after a staged actor has been
    // restored. The pack and the body can momentarily be in different spaces.
    f.view=turnView({},0,0,pi);
    f.scene={};
    f.renderBasis=evamap;
    f.lift={0,0,.14f};
    publish();
    Pose nativePack{};
    nativePack.position=actor+Vec{0,-.26f,1.52f};
    nozzle.local={}; puff.local={};
    for (bool staged : {false,true}) {
        Pose rig{};
        rig.position=actor;
        body.world=transform(staged ? rig : compose(evamap,rig));
        fx.world=transform(staged ? compose(evamap,nativePack) : nativePack);
        const auto expected=f.pivot()+f.lift+f.view.world(nativePack.position-f.pivot());
        refresh();
        check(close(readPose(puff.world).position,staged ? evamap.position+evamap.world(expected) : expected),
              "particle clock selects the live pack coordinate space independently of the actor");
    }
    fx.world.translate={500,600,700};
    puff.world={};
    const auto distant=puff.world;
    refresh();
    check(same(puff.world,distant),"distant unpaired pack is ignored");
    f.lift={};
    f.scene={};
    f.renderBasis.reset();
    body.world={}; body.world.translate=actor;
    fx.world=body.world;
    fx.world.translate=actor+Vec{0,-.3f,1.48f};
    nozzle.name="FXNoGravBoostLeft";
    publish();
    onWorld(&nozzle,nullptr);
    puff.flags=1ull<<45;
    refresh();
    check(close(readPose(puff.world),readPose(nozzle.world)),"copy-parent particle uses displayed port");
    puff.flags=0;
    const auto untouched=[&](const char* label) {
        puff.world={}; puff.world.translate={-1,-2,-3};
        const auto before=puff.world;
        refresh();
        check(same(puff.world,before),label);
    };
    const auto nativePort=[&] {
        native(&nozzle,nullptr);
        const auto before=nozzle.world;
        onWorld(&nozzle,nullptr);
        check(same(before,nozzle.world),"unrelated or disabled port has native transform");
    };
    fx.parent=&npc;
    nativePort(); untouched("matching NPC pack left alone");
    fx.parent=&pack;
    puff.parent=&other;
    untouched("NPC parent wins over retained player source");
    puff.parent=&nozzle;
    fixture.skin=&other;
    untouched("foreign retained source excluded");
    fixture.skin=&nozzle;
    puff.table=0x0010;
    untouched("foreign particle class excluded");
    puff.table=particleTable;
    for (auto name : {"FXNoGravBoostRightOther","FXBooster01","FXCenterMass","C_BackPack",""}) {
        nozzle.name=name; nativePort(); untouched("unrelated name cannot enter pooled path");
    }
    nozzle.name="FXNoGravBoostBottom";
    int collision{};
    nozzle.collisionObject.ptr=&collision;
    nativePort(); untouched("collision-owned outlet rejected");
    nozzle.collisionObject.ptr=nullptr;
    puff.collisionObject.ptr=&collision;
    untouched("collision-owned effect rejected");
    puff.collisionObject.ptr=nullptr;
    menuMask=4;
    nativePort(); untouched("console blocks jet updates"); menuMask=0;
    f.third=false; publish();
    nativePort(); untouched("first person untouched");
    f.third=true; f.time=Clock::now()-std::chrono::seconds(2);
    published.publish(f);
    nativePort(); untouched("stale frame rejected");
    published.publish({});
    nativePort(); untouched("leaving zero gravity disables jet updates");
    published.publish(lastFrame);
    updateWorld=lastWorld;
    jets::original=lastTick;
    particleTable=lastTable;
    options=lastOptions;
}
