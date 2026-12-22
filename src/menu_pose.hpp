#pragma once

// Process open/close synchronously. A draw can occur before any new
// input or task, including the first frame after a many-minute pause.
bool photoCameraActive(RE::PlayerCamera* camera) {
    return camera && camera->currentState && camera->QCameraEquals(RE::CameraState::kPhotoMode);
}

void Publication::menuChanged(unsigned mask,bool controlGap) {
    auto* cameraNow=(mask & resetMenus) ? nullptr : RE::PlayerCamera::GetSingleton();
    const bool specialCamera=photoCameraActive(cameraNow) || conversation::active(cameraNow);
    {
        std::scoped_lock guard(lock);
        if (mask!=menuMask.load()) return;
        if (mask & resetMenus) { publishLocked({}); return; }
        if (!holding.load()) {
            if (!(mask & poseMenus) && !specialCamera && !controlGap) {
                if (mask) publishLocked({});
                return;
            }
            if (controlGap && !frame.owner.actor) return;
            if (frame.owner.actor) source=frame;
            if (!source.owner.actor || source.settling() || source.preview || !source.camera || !source.playerHandle ||
                source.generation!=resets.load() || expired(source) || !source.playerPosition ||
                !source.scene.valid() || !source.view.valid()) {
                if (!frame.preview) publishLocked({});
                return;
            }
            // Freeze the matched pair, never a later photo camera sample.
            if (source.third && !source.renderBasis) source.renderBasis=lastRender.value_or(source.scene);
            if (!source.third && source.rawArms && source.firstCamera)
                source.previousEye=EyePair{*source.rawArms,*source.firstCamera};
            source.initialBasis=false;
            holding.store(true);
            lastRender.reset();
        }
    }
    refreshMenu(!controlGap,controlGap);
}

void Publication::refreshMenu(bool eventOnly,bool controlsBlocked) {
    // Only game-thread input / tasks may query the controller or lock
    // the live skeleton. On a UI event, check the camera and identities
    // only. Never call the engine under the publication mutex.
    Frame saved;
    bool wasDialogue{},wasInteraction{},wasTransfer{};
    {
        std::scoped_lock guard(lock);
        if (!holding.load()) return;
        saved=source;
        wasDialogue=heldDialogue;
        wasInteraction=heldInteraction;
        wasTransfer=frame.transferPane;
    }
    auto* player=RE::PlayerCharacter::GetSingleton();
    auto* cam=RE::PlayerCamera::GetSingleton();
    const unsigned mask=menuMask.load();
    const bool photo=photoCameraActive(cam) || (mask & photoMenu);
    const bool interaction=wasInteraction || (mask & interactionMenus);
    // Keep the transfer pane through either close order. Once inventory
    // closes, a later independent preview must use its own upright rig.
    const bool transfer=(mask & inventoryMenu) && (wasTransfer || (mask & transfers));
    const unsigned overlays=worldMask(mask,transfer);
    const bool inventoryOnly=!transfer && mask==inventoryMenu;
    // The state may bracket the menu on either side. Some conversations
    // also stay in first/third person throughout an entire exchange.
    const bool nativeDialogue=conversation::active(cam);
    const bool talking=!photo && (nativeDialogue || (mask & dialogueMenu));
    const auto now=Clock::now();
    const auto validPlayer=[&] {
        if (!player || reinterpret_cast<uintptr_t>(player)!=saved.owner.actor ||
            !player->IsPlayerRef() || player->nativeHandle!=saved.playerHandle ||
            reinterpret_cast<uintptr_t>(player->parentCell)!=saved.owner.cell) return false;
        if (eventOnly) return true;
        if (!player->IsInZeroGravity() || player->GetGravityScale()!=0.f ||
            static_cast<RE::TESObjectREFR*>(player)->IsDead(false) ||
            player->IsInWater() || player->IsParalyzed()) return false;
        // The director may rebuild the controller or hide the rig
        // during a cut. No movement is issued while holding this pose.
        if (talking || wasDialogue) return true;
        auto* process=player->currentProcess;
        auto* middle=process ? process->middleHigh : nullptr;
        if (middle && reinterpret_cast<uintptr_t>(middle->charController.get())==saved.owner.controller)
            return true;
        if (!interaction || !saved.playerPosition) return false;
        // Never use a controller rebuild to carry a bank across a teleport.
        const auto delta=xyz(player->GetPosition())-*saved.playerPosition;
        return delta.finite() && delta.dot(delta)<16.f;
    };
    const bool valid=!(mask & resetMenus) && saved.generation==resets.load() && validPlayer();
    const bool worldVisible=!(overlays & ~worldMenus) || inventoryOnly;
    const bool gameplay=valid && !photo && worldVisible && cam && cam->currentState &&
        cam->cameraRoot && targetsPlayer(cam,player) &&
        (cam->IsInThirdPerson() || eyeCamera(cam));
    // A camera mod can reveal or rebuild the player model after a cut,
    // including when entering from first person. Reacquire the live rig
    // under the 3D lock on game tasks, never by chasing a saved pointer.
    std::optional<Frame> live;
    RE::NiAVObject* shotRoot=nullptr;
    if (valid && talking) {
        // The dedicated dialogue state may legitimately target the NPC.
        // In a regular view require the same player target as in gameplay.
        if (!(overlays & ~(worldMenus|dialogueMenu)) && cam && cam->currentState && cam->cameraRoot &&
            (nativeDialogue || ((cam->IsInFirstPerson() || cam->IsInThirdPerson()) &&
                                targetsPlayer(cam,player))))
            shotRoot=cam->cameraRoot.get();
        if (shotRoot) {
            if (eventOnly) live=saved;
            else live=playerFrame(player,nullptr,false,saved.scene,saved.view,now);
        }
    } else if (valid && (photo || worldVisible)) {
        // Between cameras, show the body but let the game own the lens.
        // A scripted camera following another actor is never selected.
        auto* root=gameplay ? cam->cameraRoot.get() : nullptr;
        const bool first=gameplay && eyeCamera(cam);
        if (eventOnly) {
            live=saved;
            live->camera=root==saved.camera ? root : nullptr;
            live->third=!first;
        } else {
            if (root && root->parent) root=nullptr;
            live=playerFrame(player,root,first,saved.scene,saved.view,now);
        }
    }

    std::scoped_lock guard(lock);
    if (!holding.load() || mask!=menuMask.load() || saved.time!=source.time ||
        saved.generation!=source.generation) return;
    if (!valid || saved.generation!=resets.load()) { publishLocked({}); return; }
    heldDialogue |= talking;
    heldInteraction |= (mask & interactionMenus)!=0;
    // A lock can outlast the final close notification. A confirmed
    // player camera with locked controls is still part of the interaction.
    // Bound the remaining handoff if the camera or input disappears.
    if (mask || photo || talking || (controlsBlocked && gameplay)) returningUntil={};
    else if (returningUntil==Clock::time_point{}) returningUntil=now+std::chrono::seconds(2);
    else if (now>=returningUntil) { publishLocked({}); return; }

    if (!live && !shotRoot) {
        frame={};
    } else {
        // The saved view is never replaced by a dialogue camera sample.
        // Allow the lens alone if 3D is still loading between cuts.
        frame=saved;
        frame.held=true;
        frame.sideJet=SideJet::none;
        frame.localStrafe={};
        frame.time=now;
        frame.dialogueRoot=shotRoot;
        frame.camera=shotRoot ? nullptr : live->camera;
        frame.body=live && live->body!=shotRoot ? live->body : nullptr;
        frame.arms=frame.camera ? live->arms : nullptr;
        frame.third=shotRoot || live->third;
        if (shotRoot || photo || !frame.third || !(mask & worldMenus)) frame.orbitView.reset();
        if (inventoryOnly && !photo && !shotRoot) {
            // A standalone inventory may render its own character preview.
            // Keep the existing world lens only, never transform that rig.
            if (frame.camera!=saved.camera) frame.camera=nullptr;
            frame.body=frame.arms=nullptr;
        }
        if (shotRoot) {
            // Hold the flight rotation on the animated player only.
            // Rotate around the face the director is targeting. A torso
            // pivot would move an inverted head out of the close-up.
            frame.lift={};
            // An event cannot query the live skeleton. Use the newest
            // confirmed game-thread subject, including a missing body,
            // instead of reverting to the pre-dialogue rig on every cut.
            if (!eventOnly) {
                speaker=Subject{frame.body,live ? *live->playerPosition : *saved.playerPosition,
                                live ? live->headOffset : saved.headOffset};
            }
            if (speaker) {
                frame.body=speaker->body!=shotRoot ? speaker->body : nullptr;
                frame.playerPosition=speaker->position;
                frame.headOffset=speaker->headOffset;
            }
        }
        if (frame.third && !saved.third) {
            // First person normally needs no body render basis. For an
            // EVA photo or dialogue, the last raw eye identifies a staged rig.
            if (saved.firstCamera) frame.renderBasis=saved.firstCamera;
            else if (saved.previousEye) frame.renderBasis=saved.previousEye->camera;
        }
        if (!shotRoot && frame.third && (!saved.third || live->body!=saved.body)) frame.lift=live->lift;
        if (photo || frame.camera!=saved.camera || frame.third!=saved.third) {
            frame.castRadius=0;
            frame.castContact=false;
            frame.cameraStop.reset();
        }
        if (frame.arms!=saved.arms) {
            frame.rawArms.reset();
            frame.firstCamera.reset();
            frame.previousEye.reset();
        }
    }
    frame.transferPane=transfer;
    routeLocked(frame);
}

struct MenuSink : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& e,
                                          RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
        const auto bit=menuBit(std::string_view(e.menuName));
        if (bit) {
            if (e.opening) {
                menuMask.fetch_or(bit);
                if (bit & resetMenus) {
                    ++resets;
                    consoleSwitch.cancel(errors::changed);
                }
            } else menuMask.fetch_and(~bit);
            published.menuChanged(menuMask.load());
            if (e.opening && bit==menuBit("MainMenu") && saveBridge.cancelLoad) saveBridge.cancelLoad();
        }
        return RE::BSEventNotifyControl::kContinue;
    }
} menus;
