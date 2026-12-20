#pragma once

struct RigidFixture {
    RE::NiAVObject shape;
    std::byte padding[0x1B0-sizeof(RE::NiAVObject)]{};
    void* skin{};
    std::byte tail[8]{};
};
static_assert(offsetof(RigidFixture,skin)==0x1B0);

RE::NiTransform submitted{};
int rigidCalls{};
void* geometryStub(RE::NiAVObject* shape,RE::NiUpdateData*) {
    ++rigidCalls;
    submitted=shape->world;
    return shape;
}

void attachmentChecks(RE::NiAVObject& body, RE::NiAVObject& other) {
    using Node=RE::NiAVObject;
    const auto frame=published.snapshot();
    check(frame.third && frame.body==&body,"third-person attachment fixture");
    const auto same=[](const auto& a,const auto& b){return std::memcmp(&a,&b,sizeof a)==0;};
    Node chest{}, socket{}, mount{}, pack{}, fx{}, emitter{}, ik{};
    int collision{};
    chest.name="C_Chest";
    chest.parent=&body;
    chest.collisionObject.ptr=&collision;
    socket.name="WEAPON";
    socket.parent=&chest;
    mount.name="Visual";
    mount.parent=&socket;
    mount.flags=1ull<<45;
    ik.name="L_HandIk";
    ik.parent=&socket;
    RigidFixture object{};
    auto& item=object.shape;
    item.parent=&mount;
    item.world.translate={.4f,-.2f,1.4f};
    item.world.scale=.75f;
    auto expected=item.world;
    check(applyBodyMotion(expected,body,frame),"active attachment fixture");
    submitGeometry=geometryStub;
    const auto rigid=[&](bool correct) {
        const auto prior=rigidCalls;
        const auto original=item.world, local=item.local;
        check(onGeometry(&item,nullptr)==&item && rigidCalls==prior+1,"exactly one native submission");
        check(same(original,item.world) && same(local,item.local),"restore rigid world and keep local transform");
        check(same(submitted,correct ? expected : original),"rigid submission matches expected torso pivot");
    };
    rigid(true);
    rigid(true);
    check(near(submitted.scale,.75f) &&
          near(submitted.rotate.entry[0].w,7),"no drift, preserve scale and padding");
    object.skin=&mount;
    rigid(false);
    object.skin=nullptr;
    item.collisionObject.ptr=&collision;
    rigid(false);
    item.collisionObject.ptr=nullptr;
    item.flags=1ull<<45;
    rigid(true);
    item.flags=0;
    chest.parent=&other;
    rigid(false);
    check(!attachmentSkinBody(&mount,&body),"other actor excluded");
    chest.parent=&chest;
    rigid(false);
    chest.parent=frame.arms;
    rigid(false);
    chest.parent=&body;
    check(!attachmentSkinBody(&ik,&body) && !attachmentSkinBody(&chest,&body) &&
          !attachmentSkinBody(nullptr,&body),"ignore ordinary bones, IK and null skins");
    for (auto name : {"WEAPON","R_BackPackHolster","R_BackPackHolster_Alternate","R_BackPackHolster_LowGrip",
                      "L_BackPackHolster","R_LegHolster","L_HipHolster","WeaponLeft"}) {
        socket.name=name;
        rigid(true);
        check(attachmentSkinBody(&mount,&body)==&body,"independently skinned gear owner resolved");
    }

    // Exercise the actual particle callback, including a newly initialized
    // particle before its source is installed as its live parent.
    pack.name="C_BackPack";
    pack.collisionObject.ptr=&collision;
    pack.parent=&chest;
    fx.name="Spacesuit_Assault_01_BoostPackFX_B";
    fx.parent=&pack;
    emitter.parent=&fx;
    emitter.world.translate={.3f,.6f,1.2f};
    emitter.world.scale=1.5f;
    emitter.world.rotate.entry[0]={0,-1,0,7};
    emitter.world.rotate.entry[1]={1,0,0,8};
    emitter.local=emitter.world; // identity BoostPackFX parent
    const auto parentBefore=emitter.world, rootBefore=body.world;
    particleTable=0xABCDE;
    RigidFixture jet{};
    auto& puff=jet.shape;
    puff.table=particleTable;
    puff.parent=&emitter;
    jet.skin=&emitter; // retained source at +1B0 in a BSParticle
    auto native=emitter.world;
    native.translate={-.3f,.3f,1.35f};
    auto corrected=native;
    check(applyBodyMotion(corrected,body,frame),"expected jet motion");
    const auto fire=[&](const RE::NiTransform& target) {
        const auto prior=updates;
        const auto local=puff.local;
        check(onParticle(&puff,nullptr)==&puff && updates==prior+1,"native particle callback forwarded once");
        const auto a=readPose(puff.world), b=readPose(target);
        const auto close=[](Vec x,Vec y){return (x-y).dot(x-y)<1.e-8f;};
        check(close(a.position,b.position) && close(a.right,b.right) && close(a.up,b.up) &&
              close(a.forward,b.forward) && near(a.scale,b.scale),"correct jet origin and orientation");
        check(same(parentBefore,emitter.world) &&
              same(rootBefore,body.world) && same(local,puff.local),"no drift or socket edit");
    };
    // The native test double copies local into world.
    puff.local=native;
    for (auto name : {"FXNoGravBoostRight","FXNoGravBoostLeft","FXNoGravBoostTop","FXNoGravBoostBottom",
                      "FXNoGravBoostMiddle","FXBooster01","FXBooster02","FXBooster03","FXBooster04","FXCenterMass"}) {
        // A local child of the scaled, rotated zero-G socket produces
        // the same native fixture as a directly composed old boost.
        puff.local=native;
        if (std::string_view(name).starts_with("FXNoGravBoost")) {
            puff.local={};
            puff.local.translate={.2f,-.4f,.1f};
        }
        emitter.name=name;
        fire(corrected);
        fire(corrected);
    }
    emitter.name="FXNoGravBoostLeftOther";
    fire(native);
    emitter.name="FXNoGravBoostLeft";
    puff.collisionObject.ptr=&collision;
    fire(native);
    puff.collisionObject.ptr=nullptr;
    chest.parent=&other;
    fire(native);
    chest.parent=&body;
    Node npc{};
    npc.name="FXNoGravBoostLeft";
    npc.parent=&other;
    puff.parent=&npc;
    fire(native); // live NPC parent wins over an old player source
    puff.parent=nullptr;
    puff.local={};
    puff.local.translate={.2f,-.4f,.1f};
    fire(corrected);
    puff.flags=1ull<<45;
    auto copied=emitter.world;
    check(applyBodyMotion(copied,body,frame),"copied socket fixture");
    fire(copied);
    puff.flags=0;
    puff.table=0x1234;
    fire(puff.local);
    puff.table=particleTable;
    jet.skin=&npc;
    fire(puff.local);
    jet.skin=nullptr;
    fire(puff.local);
    puff.local=native;
    puff.parent=&emitter;
    item.parent=&emitter;
    rigid(false);
    check(!attachmentSkinBody(&item,&body),"no second rotation on particle meshes");
    item.parent=&mount;
    auto suspended=frame;
    suspended.time-=std::chrono::seconds(1);
    published.publish(suspended);
    rigid(false);
    fire(native);
    suspended=frame;
    suspended.third=false;
    published.publish(suspended);
    rigid(false);
    fire(native);
    published.publish(frame);
}
