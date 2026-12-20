#pragma once

// Only the player's crosshair candidate and resolved manual action pass
// through these callers. Scripted activations never enter these hooks.
namespace reach {
using Candidate=bool (*)(void*,RE::TESObjectREFR*);
using Use=bool (*)(RE::PlayerCharacter*,void*);
Candidate originalCandidate{};
Use originalUse{};
const float* ordinary{};
const std::uint32_t* noCommand{};

bool outOfReach(RE::PlayerCharacter* player,RE::TESObjectREFR* ref) {
    if (!installed.load() || !ordinary || !noCommand || !player || !ref || player==ref ||
        !ref->IsActor() || menuMask.load() || player!=RE::PlayerCharacter::GetSingleton() ||
        !player->IsPlayerRef() || !player->parentCell) return false;
    // Leave existing remote orders and scanner actions to the game.
    if (loadAt<std::uint8_t>(player,0xD78) ||
        loadAt<std::uint32_t>(player,0xD74)!=*noCommand) return false;
    auto* cam=RE::PlayerCamera::GetSingleton();
    if (!cam || !cam->currentState || !cam->cameraRoot || !targetsPlayer(cam,player) ||
        (!cam->IsInFirstPerson() && !cam->IsInThirdPerson()) ||
        !player->IsInZeroGravity() || player->GetGravityScale()!=0.f || ref->IsDead(false)) return false;

    // The ordinary Interface setting defaults to 2.4 m. Do not include
    // command, telekinesis, or teammate bonuses. Measure live reference
    // positions, never a rolled camera, a rendered head or the ship hatch.
    const float limit=*ordinary;
    const auto delta=xyz(ref->GetPosition())-xyz(player->GetPosition());
    if (!(limit>0.f) || !std::isfinite(limit) || !delta.finite()) return false;
    return delta.dot(delta)>limit*limit;
}

bool candidate(void* context,RE::TESObjectREFR* target) {
    // Preserve the game's own occlusion and eligibility decisions.
    if (!originalCandidate(context,target)) return false;
    return !outOfReach(RE::PlayerCharacter::GetSingleton(),target);
}
bool use(RE::PlayerCharacter* player,void* slot) {
    // The caller owns the resolved smart pointer. Recheck in case either
    // participant drifted between the displayed prompt and the input.
    if (slot && outOfReach(player,loadAt<RE::TESObjectREFR*>(slot,0))) return false;
    return originalUse(player,slot);
}
}
