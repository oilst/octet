// The only way to the SessionController. It makes the controller safe for hosts that call from many threads.
//
// The controller belongs to one thread at a time. Most calls come from the message thread, but some hosts
// call prepareToPlay, getStateInformation and setStateInformation from a different thread. A wait for the
// message thread (MessageManagerLock) can deadlock there, because the host can block its message thread
// during the call. So the gate uses a lock, with two rules:
// - No code calls the host while it holds the lock. Notifications go out after the release.
// - The holder of the lock never waits for the message thread, only for the threads that check and load
// parts.
#pragma once
#include "octet/core/SessionController.h"
#include "plugin/ParameterBank.h"
#include <juce_core/juce_core.h>
#include <utility>

namespace octet {

class SessionGate {
public:
    SessionGate(BackendRegistry& registry, Engine& engine, ParameterBank& parameters)
        : parameters_(parameters), controller_(registry, engine) {
        // The controller calls this before it gives a new program to the engine. The host gets the value
        // later.
        controller_.onParameterChanged = [&parameters](int slot, SessionController::Param kind, float value) {
            parameters.followValue(slot, kind, value);
        };
    }

    /// Calls action(SessionController&). Before it, host parameter changes go to the session. After it, the
    /// parameters follow the session and the host gets the changes.
    template <typename Action> void edit(Action&& action) {
        {
            const juce::ScopedLock lock(lock_);
            editLocked(std::forward<Action>(action));
        }
        parameters_.notifyHost();
    }

    /// Like edit(), but gives up at once if a different thread works on the session. For timers.
    template <typename Action> bool tryEdit(Action&& action) {
        {
            const juce::ScopedTryLock lock(lock_);
            if (!lock.isLocked())
                return false;
            editLocked(std::forward<Action>(action));
        }
        parameters_.notifyHost();
        return true;
    }

    /// Calls action(const SessionController&). Use it only for short work.
    template <typename Action> bool tryRead(Action&& action) const {
        const juce::ScopedTryLock lock(lock_);
        if (!lock.isLocked())
            return false;
        std::forward<Action>(action)(controller_);
        return true;
    }

private:
    template <typename Action> void editLocked(Action&& action) {
        parameters_.applyHostChanges(controller_);
        std::forward<Action>(action)(controller_);
        if (std::exchange(seenRevision_, controller_.revision()) != controller_.revision())
            parameters_.followSession(controller_.session());
    }

    ParameterBank& parameters_;
    mutable juce::CriticalSection lock_;
    std::uint64_t seenRevision_ = ~std::uint64_t{0};
    SessionController controller_; // last: its destructor joins the worker
};

} // namespace octet
