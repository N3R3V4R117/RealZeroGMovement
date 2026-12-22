#pragma once

// The console itself suspends movement. Hold only one request and only
// for this player and cell. Do not change the camera on the console stack.
struct ConsoleSwitch {
    std::mutex lock;
    std::atomic_bool pending{};
    std::atomic<const char*> result{};
    std::uintptr_t actor{},cell{};
    unsigned handle{},generation{};
    Clock::time_point deadline{};
    const char* blocker{};
    static constexpr char queued[]="RZGToggle queued. Close the console to switch roll and strafe modes.";
    static constexpr char noInput[]="No gameplay input received after closing the console. Check other input mods.";

    const char* request() {
        const auto fail=[](const char* why) {
            errors::log.note("RZGToggle",why);
            return why;
        };
        if (!installed.load()) return fail(errors::stopped ? errors::stopped : "Movement is not initialized.");
        const auto current=resets.load();
        if (menuMask.load() & ~menuBit("Console")) return fail(errors::menu);
        auto* pc=RE::PlayerCharacter::GetSingleton();
        if (!pc || !pc->IsPlayerRef() || !pc->nativeHandle || !pc->parentCell) return fail(errors::wait);
        if (!pc->IsInZeroGravity()) return fail(errors::gravity);
        if (pc->GetGravityScale()!=0.f) return fail(errors::scale);
        std::scoped_lock guard(lock);
        actor=reinterpret_cast<std::uintptr_t>(pc);
        cell=reinterpret_cast<std::uintptr_t>(pc->parentCell);
        handle=pc->nativeHandle;
        generation=current;
        blocker=noInput;
        deadline={};
        pending=true;
        return queued;
    }
    void cancel(const char* why) {
        if (!pending.load()) return;
        std::scoped_lock guard(lock);
        if (pending.exchange(false)) { result=why; errors::log.note("RZGToggle",why); }
    }
    // Allow a short camera/input transition after the console closes. The
    // permanent task also watches for a missing or displaced input hook.
    void poll(const char* reason=nullptr,Clock::time_point now=Clock::now()) {
        if (!pending.load()) return;
        std::scoped_lock guard(lock);
        if (!pending.load()) return;
        const auto mask=menuMask.load();
        if (generation!=resets.load() || (mask & resetMenus)) blocker=errors::changed;
        else if (mask & menuBit("Console")) return;
        else {
            if (reason) blocker=reason;
            if (deadline==Clock::time_point{}) deadline=now+std::chrono::seconds(3);
            if (now<deadline) return;
        }
        pending=false;
        result=blocker;
        errors::log.note("RZGToggle",blocker);
    }
    bool consume(Session owner,unsigned playerHandle,unsigned current) {
        if (!pending.load()) return false;
        std::scoped_lock guard(lock);
        if (!pending.exchange(false)) return false;
        if (generation!=current || generation!=resets.load() || actor!=owner.actor ||
            cell!=owner.cell || handle!=playerHandle) {
            errors::log.note("RZGToggle",errors::changed);
            result=errors::changed;
            return false;
        }
        if (deadline!=Clock::time_point{} && Clock::now()>=deadline) {
            errors::log.note("RZGToggle",blocker);
            result=blocker;
            return false;
        }
        return true;
    }
} consoleSwitch;
