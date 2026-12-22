#pragma once

// Included in the callback namespace after the menu/pose definitions.
// The script owns inventory. This sink only observes our utility weapon.
// No inventory calls or flight changes while the engine dispatches events.
struct SwitchItem final : RE::BSTEventSink<RE::TESEquipEvent> {
    struct Ticket {
        std::uintptr_t actor{},cell{};
        std::uint32_t handle{},generation{};
        bool operator==(const Ticket&) const = default;
    };
    std::mutex lock;
    Ticket owner{};
    bool down{};
    std::atomic_bool pending{};

    RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent& e,
                                          RE::BSTEventSource<RE::TESEquipEvent>*) override {
        constexpr auto next=RE::BSEventNotifyControl::kContinue;
        // Local form 800 in a small master. Only consult the form table
        // for the player and verify the specific EDID before acting.
        const auto id=static_cast<std::uint32_t>(e.baseObject);
        if (!installed.load() || (id & 0xFF000FFFu)!=0xFE000800u) return next;
        auto* pc=RE::PlayerCharacter::GetSingleton();
        if (!pc || e.actor.get()!=pc || !pc->IsPlayerRef() || !isSwitchItem(id)) return next;
        if (!e.equipped) {
            std::scoped_lock guard(lock);
            down=false; // Do not cancel a selection before Favorites closes.
            return next;
        }
        const auto current=resets.load();
        if ((menuMask.load() & resetMenus) || !pc->parentCell) return next;
        if (menuMask.load() & (photoMenu|dialogueMenu)) {
            errors::log.note("Radio",errors::menu);
            return next;
        }
        if (!pc->IsInZeroGravity()) {
            errors::log.note("Radio",errors::gravity);
            return next;
        }
        if (pc->GetGravityScale()!=0.f) {
            errors::log.note("Radio",errors::scale);
            return next;
        }
        const Ticket ticket{reinterpret_cast<std::uintptr_t>(pc),
                            reinterpret_cast<std::uintptr_t>(pc->parentCell),pc->nativeHandle,current};
        {
            // A load can emit equipment events. Require an active player
            // flight or its frozen inventory view, never a preview.
            std::scoped_lock guard(published.lock);
            const auto& f=published.holding.load() ? published.source : published.frame;
            if (f.generation!=current || f.owner.actor!=ticket.actor || f.owner.cell!=ticket.cell ||
                f.playerHandle!=ticket.handle || f.preview || f.settling()) {
                errors::log.note("Radio","No matching active flight. Let movement resume before selecting again.");
                return next;
            }
        }
        std::scoped_lock guard(lock);
        if (owner!=ticket) { owner=ticket; down=false; pending=false; }
        if (!down) {
            down=true;
            // Two complete activations in the same paused menu cancel.
            pending=!pending.load();
            if (!pending.load()) errors::log.note("Radio","Two selections cancelled. Select once and close the menu.");
        }
        return next;
    }

    void clear() {
        std::scoped_lock guard(lock);
        if (pending.load()) errors::log.note("Radio",errors::changed);
        owner={};
        down=false;
        pending=false;
    }
    bool consume(Session session,std::uint32_t handle,unsigned generation) {
        if (!pending.load()) return false;
        std::scoped_lock guard(lock);
        if (!pending.exchange(false)) return false;
        if (owner==Ticket{session.actor,session.cell,handle,generation}) return true;
        errors::log.note("Radio",errors::changed);
        return false;
    }
} switchItem;
