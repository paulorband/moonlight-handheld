#pragma once

#include "SDL_compat.h"

// Controls the on-screen touch keyboard that comes with Windows.
// All methods must be called on the main thread.
class SystemKeyboard
{
public:
    static constexpr bool isSupported()
    {
#if defined(Q_OS_WIN32)
        return true;
#else
        return false;
#endif
    }

    ~SystemKeyboard() { hide(); }

    // Returns false if the keyboard isn't available
    bool show();
    void hide();

    // Tracks whether the keyboard is on screen. Must be called regularly while isActive() is true.
    void poll();

    // Returns true from the time that show() is called until the keyboard is closed.
    // The keyboard can be used with a gamepad, so don't act on gamepad input meanwhile.
    bool isActive() const { return m_State != State::Closed; }

private:
    enum class State {
        Closed,
        Opening,
        Visible
    };

    State m_State = State::Closed;
    bool m_TogglePending = false;
    Uint32 m_NextPollTime = 0;
    Uint32 m_NextToggleTime = 0;
    Uint32 m_OpenDeadline = 0;
};
