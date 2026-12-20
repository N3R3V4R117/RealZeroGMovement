#pragma once

// A thrown item reads the vanilla yaw and actor pitch separately instead
// of using the displayed camera. Only the confirmed player branch calls
// this bridge. Keep the game's normal return in all unsupported views.
namespace {
using ThrowPitchFn=float (*)(RE::PlayerCharacter*);
ThrowPitchFn nativeThrowPitch{};

bool activeThrowView(RE::PlayerCharacter* actor,const Frame& f) {
    if (!f.camera || !f.playerHandle || f.playerHandle==UINT32_MAX ||
        f.generation!=resets.load() || f.held || f.preview || f.settling() || f.dialogueRoot ||
        f.orbitView || expired(f) || !f.view.valid() ||
        f.owner.actor!=reinterpret_cast<uintptr_t>(actor) ||
        f.owner.cell!=reinterpret_cast<uintptr_t>(actor->parentCell) ||
        !f.owner.controller || actor->nativeHandle!=f.playerHandle ||
        !actor->IsPlayerRef() || !actor->IsInZeroGravity() || actor->GetGravityScale()!=0.f)
        return false;
    auto* process=actor->currentProcess;
    auto* middle=process ? process->middleHigh : nullptr;
    if (!middle || reinterpret_cast<uintptr_t>(middle->charController.get())!=f.owner.controller)
        return false;
    auto* camera=RE::PlayerCamera::GetSingleton();
    return camera && camera->currentState && camera->cameraRoot.get()==f.camera &&
        targetsPlayer(camera,actor) && (f.third ? camera->IsInThirdPerson() : eyeCamera(camera));
}
}

extern "C" float RZGThrowView(RE::PlayerCharacter* actor,void* request) noexcept {
    const float original=nativeThrowPitch(actor);
    if (!installed.load() || !actor || !request || menuMask.load() || !std::isfinite(original) ||
        actor!=RE::PlayerCharacter::GetSingleton() ||
        loadAt<RE::TESObjectREFR*>(request,0x38)!=static_cast<RE::TESObjectREFR*>(actor))
        return original;
    const auto f=published.snapshot();
    if (!activeThrowView(actor,f)) return original;
    const float yaw=loadAt<float>(request,0x2C);
    if (!std::isfinite(yaw)) return original;
    const auto v=f.view.forward;
    const float horizontal=std::hypot(v.x,v.y);
    // A vertical view has no unique heading. Preserve the native one.
    const float elevation=-std::atan2(v.z,horizontal);
    if (horizontal>1.e-6f) {
        float heading=std::atan2(v.x,v.y);
        if (heading<0) heading+=2.f*pi;
        if (std::abs(std::remainder(heading-yaw,2.f*pi))>1.e-5f)
            std::memcpy(static_cast<std::byte*>(request)+0x2C,&heading,sizeof heading);
    }
    return std::abs(original-elevation)>1.e-5f ? elevation : original;
}
