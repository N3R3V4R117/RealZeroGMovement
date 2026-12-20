#pragma once

namespace conversation {
// Set on the game thread. The render path only consumes this flag.
std::atomic_bool cinematic{};

bool active(RE::PlayerCamera* cam) {
    return cam && cam->currentState && cam->QCameraEquals(RE::CameraState::kDialogue);
}

// Render can run between the engine changing camera state and delivery
// of the first task or DialogueMenu event. Only sample the live camera
// keys here. Never walk the actor or mutate the flight from this thread.
bool earlyShot(const RE::NiAVObject* root) {
    auto* cam=RE::PlayerCamera::GetSingleton();
    return active(cam) && cam->cameraRoot.get()==root && !(worldMask(menuMask.load()) & ~worldMenus);
}

float bank(const Frame& f) {
    if (std::hypot(f.view.forward.x,f.view.forward.y)>.001f) return bankOf(f.view);
    // At a vertical pole use the last native heading. The horizontal
    // projection of the flight view itself has no defined heading there.
    const auto heading=sightline(f.scene);
    if (!heading) return 0.f;
    return std::atan2(f.view.up.dot(heading->right),f.view.right.dot(heading->right));
}

float shotBank(RE::NiAVObject* lens) {
    if (!installed.load() || !lens || !lens->parent) return 0.f;
    const auto* root=lens->parent;
    const bool heldShot=root==published.dialogue.load(std::memory_order_relaxed);
    if (!heldShot && (root!=published.camera.load(std::memory_order_relaxed) || !earlyShot(root)))
        return 0.f;
    const auto f=published.snapshot();
    if (f.settling() || (heldShot ? f.dialogueRoot!=root : f.camera!=root || f.preview) ||
        f.generation!=resets.load() || expired(f) || (worldMask(menuMask.load(),f.transferPane) & ~(worldMenus|dialogueMenu)) ||
        lens->collisionObject.get() || (lens->flags & (1ull<<45))) return 0.f;
    auto* cam=RE::PlayerCamera::GetSingleton();
    if (!cam || !cam->currentState || cam->cameraRoot.get()!=root ||
        (!active(cam) && (!(menuMask.load() & dialogueMenu) ||
                          !(cam->IsInFirstPerson() || cam->IsInThirdPerson())))) return 0.f;
    const auto angle=bank(f);
    return std::isfinite(angle) && std::abs(angle)>1.e-6f ? angle : 0.f;
}

// NiCamera calls the same world composer as NiNode, inside its own
// update lock, just before it reads the new view for projection. Its rows
// are forward, up, right. Leave the child local transform as the game or
// CinematicConversationCameraSF wrote it, even during the native call.
void* compose(RE::NiAVObject* lens,RE::NiUpdateData* data) {
    // Forward exactly once. Preserve even a nonzero roll, an animated
    // offset, or a deliberately unbanked reverse shot byte for byte.
    auto* result=updateWorld(lens,data);
    if (cinematic.load(std::memory_order_relaxed)) return result;
    const float angle=shotBank(lens);
    if (!angle || !readPose(lens->world).valid()) return result;
    const auto c=std::cos(angle), s=std::sin(angle);
    auto& rows=lens->world.rotate.entry;
    const Vec up=xyz(rows[1]), right=xyz(rows[2]);
    setXYZ(rows[1],up*c+right*s);
    setXYZ(rows[2],right*c-up*s);
    return result;
}
}
