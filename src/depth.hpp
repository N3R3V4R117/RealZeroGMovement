#pragma once

// The animated near camera and the extra far-camera zoom are separate.
// Looking up moves the animated shoulder forward and turns a vertical
// offset into a second loss of depth. Measure both at the torso pivot
// in scene space, before the camera sweeps and the EVA render transform.
namespace depth {
using Height=float (*)(RE::TESObjectREFR*);
using ActorValue=float (*)(RE::PlayerCharacter*);
Height originalHeight{};
ActorValue pitchOf{}, scaleOf{};
const float* farDistance{};
const std::uint8_t* animated{};

struct Pair { Vec lens,request; };
static_assert(sizeof(Pair)==24 && offsetof(Pair,request)==12);

struct Result { Vec lens; float reference; };
Result stabilize(Vec lens,Vec pivot,float pitch,float yaw,float scale,float extra,float reference) {
    const Result skip{lens,0};
    const auto delta=pivot-lens;
    if (!delta.finite() || delta.dot(delta)>256.f || !(std::abs(pitch)<=1.6f) ||
        !(std::abs(yaw)<100.f) || !(scale>=.5f && scale<=2.f) ||
        !(extra>=0.f && extra<=8.f)) return skip;
    const auto planar=std::cos(pitch);
    const Vec forward{std::sin(yaw)*planar,std::cos(yaw)*planar,-std::sin(pitch)};
    const float depth=delta.dot(forward)/scale-extra;
    if (!(depth>.08f && depth<6.f)) return skip;

    // Follow the user's native shoulder pose at the horizon. Looking
    // down, a new camera, or an aim transition retires stale samples.
    if (pitch>=0.f) return {lens,pitch<.035f ? depth : 0.f};
    // A save or perspective change can start mid-loop. Until we see
    // level flight, estimate the missing depth from the recorded stock
    // near-camera slope (1.7 m/rad), capped at its 2.2 m neutral depth.
    if (!(reference>0.f && reference<6.f))
        reference=std::max(depth,std::min(2.2f,depth-1.7f*pitch));

    // The animation can finish extending after crossing the horizon.
    // Retain that larger clear request for the rest of this upward arc.
    reference=std::max(reference,depth);

    // Only extend the missing component along the sightline. Limit
    // changes near level if an animation changed during the loop.
    const float add=std::clamp(reference-depth,0.f,std::min(2.4f,-2.5f*pitch))*scale;
    const Vec adjusted=lens-forward*add;
    if ((pivot-adjusted).dot(pivot-adjusted)>256.f) return skip;
    return {adjusted,reference};
}

void prepare(void* state,RE::PlayerCharacter* player,const Frame& f) {
    auto* camera=RE::PlayerCamera::GetSingleton();
    if (!camera || !f.playerPosition || !animated || !*animated || !farDistance ||
        !pitchOf || !scaleOf || !obstruction::activeMenu(f) ||
        loadAt<std::uint8_t>(camera,0x2DD) || loadAt<const void*>(camera,0x1A8)==state ||
        !loadAt<const void*>(state,0x1F8) || !loadAt<const void*>(state,0x200) ||
        loadAt<const void*>(state,0x210) || loadAt<float>(state,0x264)!=0.f) return;
    const auto pair=loadAt<Pair>(state,0x190);
    if (std::memcmp(&pair.lens,&pair.request,sizeof(Vec))) return;
    const auto far=loadAt<std::uint8_t>(state,0x28A);
    if (far>1) return;
    const float zoom=far ? loadAt<float>(state,0x228) : 0.f;
    if (!(zoom>=0 && zoom<=3) || (far && !(*farDistance>0 && *farDistance<=6))) return;
    const auto position=xyz(player->GetPosition());
    const auto movement=position-*f.playerPosition;
    if (!movement.finite() || movement.dot(movement)>4.f) return;
    Result result{pair.lens,0};
    // +290 is the native temporary aim zoom. Do not learn its short
    // distance as the reference, or counteract the zoom while aiming.
    if (!loadAt<std::uint8_t>(state,0x290)) {
        const auto pivot=position+Vec{0,0,options.flight.bodyPivot};
        result=stabilize(pair.lens,pivot,pitchOf(player),loadAt<float>(state,0x230),
                         scaleOf(player),far ? *farDistance*zoom : 0.f,f.levelDepth);
    }
    std::scoped_lock guard(published.lock);
    if (!obstruction::current(published.frame,f) || !obstruction::activeMenu(f) ||
        f.generation!=resets.load()) return;
    published.frame.levelDepth=result.reference;
    if (!std::memcmp(&result.lens,&pair.lens,sizeof(Vec))) return;
    auto* slots=static_cast<std::byte*>(state)+0x190;
    if (std::memcmp(slots,&pair,sizeof pair)) return;
    // Keep native requested and current endpoints paired. Walls, hulls,
    // smoothing and the rolled supplemental sweep all see the new request.
    // No post-collision extension or writes to the rig or zoom settings.
    const Pair updated{result.lens,result.lens};
    std::memcpy(slots,&updated,sizeof updated);
}
}
