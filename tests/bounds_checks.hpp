#pragma once

void boundsChecks(RE::NiAVObject& body, RE::NiAVObject& other) {
    using Node=RE::NiAVObject;
    struct Fixture {
        Node shape;
        std::byte gap[0x1B0-sizeof(Node)]{};
        TestSkin* skin{};
    } model{};
    static_assert(offsetof(Fixture,skin)==0x1B0);
    static RE::NiTransform observed{};
    static RE::NiUpdateData* received{};
    static unsigned calls{};
    static bool nested{};
    const auto prior=submitBounds;
    const auto saved=published.snapshot();
    const auto original=body.world;
    const auto close=[](Vec a,Vec b){ return (a-b).dot(a-b)<1.e-8f; };
    const auto same=[](const auto& a,const auto& b){return std::memcmp(&a,&b,sizeof a)==0;};
    // Native slot 4E consumes the fresh world for a local sphere and for
    // the rigid box projection. Model the two observations independently.
    submitBounds=[](Node* shape,RE::NiUpdateData* data)->void* {
        ++calls;
        if (nested) {
            nested=false;
            return onBounds(shape,data);
        }
        received=data;
        observed=shape->world;
        const auto pose=readPose(shape->world);
        shape->worldBound.center=pose.position+pose.world({.03f,.08f,.04f})*pose.scale;
        shape->worldBound.radius=.19f*pose.scale;
        return shape;
    };
    auto f=saved;
    f.third=true;
    f.view=turnView({},0,0,pi);
    f.scene={};
    f.playerPosition=Vec{2,4,7};
    f.lift={0,0,.15f};
    f.time=Clock::now();
    published.publish({});
    published.publish(f);
    setXYZ(body.world.translate,*f.playerPosition);
    auto& shape=model.shape;
    Node socket{}, child{}, particle{};
    socket.name="WEAPON"; socket.parent=&body;
    child.parent=&socket;
    particle.name="FXNoGravBoostLeft"; particle.parent=&body;
    shape.parent=&child;
    shape.world.translate={2.1f,4.4f,8.68f};
    shape.world.scale=.85f;
    RE::NiUpdateData data{};
    const auto run=[&](bool adjust,RE::NiUpdateData* args=nullptr) {
        const auto raw=shape.world;
        const auto local=shape.local;
        const auto flags=shape.flags;
        const auto parent=shape.parent;
        const auto n=calls+(nested ? 2u : 1u);
        check(onBounds(&shape,args)==&shape && received==args && calls==n,
              "bounds forwards native result and update data once per call");
        check(same(raw,shape.world) && same(local,shape.local) && shape.parent==parent && flags==shape.flags,
              "geometry world, local, parent and flags preserved");
        const auto p=readPose(raw);
        const auto pivot=*f.playerPosition+Vec{0,0,options.flight.bodyPivot};
        const auto move=[&](Vec point) {
            return adjust ? pivot+f.lift+f.view.world(point-pivot) : point;
        };
        const auto center=p.position+p.world({.03f,.08f,.04f})*p.scale;
        const auto boxAxis=adjust ? f.view.world(p.right) : p.right;
        check(close(shape.worldBound.center,move(center)) && near(shape.worldBound.radius,.19f*p.scale),
              "native sphere follows drawn geometry exactly once");
        check(close(readPose(observed).right,boxAxis) && close(observed.translate,move(p.position)) &&
              near(observed.scale,p.scale),"box calculation sees displayed orientation, translation and scale");
    };
    run(true,&data);
    nested=true;
    run(true);
    child.parent=&other;
    run(false);
    child.parent=&socket;
    shape.parent=&particle;
    run(false);
    shape.parent=&child;
    int collision{};
    shape.collisionObject.ptr=&collision;
    run(false);
    shape.collisionObject.ptr=nullptr;
    shape.flags=1ull<<13;
    run(false);
    shape.flags=0;
    TestSkin skin{};
    model.skin=&skin;
    skin.root=&body;
    run(true);
    skin.root=&child;
    run(true);
    skin.root=&other;
    run(false);
    skin.root=&shape;
    run(false);
    skin.root=nullptr;
    run(false);
    skin.root=&body;
    f.time-=std::chrono::seconds(1);
    published.publish(f);
    run(false);
    f.time=Clock::now();
    f.third=false;
    published.publish(f);
    run(false);
    published.publish({});
    run(false);
    submitBounds=prior;
    body.world=original;
    published.publish(saved);
}
