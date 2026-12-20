#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace {
static_assert(offsetof(RE::TESCamera, currentState) == 0x10);
static_assert(RE::CameraState::kThirdPerson == 0x14);
static_assert(RE::CameraState::kPhotoMode == 0x13);

// Same handle comparison as the third-person obstruction callback.
// A scripted camera following a different actor must remain native.
inline bool targetsPlayer(const RE::PlayerCamera* camera,const RE::PlayerCharacter* player) {
    std::uint32_t handle{};
    std::memcpy(&handle,reinterpret_cast<const std::byte*>(camera)+0xB0,sizeof handle);
    return handle && handle!=UINT32_MAX && handle==player->nativeHandle;
}

// The 1.16.244 movement dispatcher (12C62A3..12C633C) adds camera yaw
// minus actor yaw only when this player predicate selects camera-relative
// movement. The rendered camera can already have our roll and pitch applied.
inline float movementYaw(RE::PlayerCharacter* player, RE::PlayerCamera* camera, bool first) {
    if (!player) return 0.f;
    const float actorYaw = player->GetAngleZ();
    if (first || !camera || !camera->currentState || !camera->IsInThirdPerson()) return actorYaw;

    const auto* state = static_cast<const std::byte*>(camera->currentState);
    static const auto base = REX::FModule::GetExecutingModule().GetBaseAddress();
    std::uintptr_t playerTable{}, stateTable{};
    std::memcpy(&playerTable, player, sizeof playerTable);
    std::memcpy(&stateTable, state, sizeof stateTable);
    // Require the exact PlayerCharacter and ThirdPersonState primary tables.
    // In particular, no camera transition or derived state may reach +230.
    if (playerTable != base + 0x4CBC448 || stateTable != base + 0x4D05BC8) return actorYaw;
    std::uint32_t id{};
    std::memcpy(&id, state + 0x50, sizeof id);
    if (id != RE::CameraState::kThirdPerson) return actorYaw;

    const auto predicate = reinterpret_cast<const std::uintptr_t*>(playerTable)[0x17E];
    if (predicate != base + 0x1A338B0) return actorYaw;
    using CameraRelative = bool (*)(RE::PlayerCharacter*);
    if (!reinterpret_cast<CameraRelative>(predicate)(player) || camera->currentState != state) return actorYaw;

    float yaw{};
    std::memcpy(&yaw, state + 0x230, sizeof yaw);
    return std::isfinite(yaw) ? yaw : actorYaw;
}
}
