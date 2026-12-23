#pragma once

#include <QTimer>
#include <QEvent>
#include <QHash>
#include <QPair>

#include "SDL_compat.h"

#include "settings/streamingpreferences.h"
#include "streaming/input/systemkeyboard.h"

class SdlGamepadKeyNavigation : public QObject
{
    Q_OBJECT

public:
    SdlGamepadKeyNavigation(StreamingPreferences* prefs);

    ~SdlGamepadKeyNavigation();

    Q_INVOKABLE void enable();

    Q_INVOKABLE void disable();

    Q_INVOKABLE void notifyWindowFocus(bool hasFocus);

    Q_INVOKABLE void setUiNavMode(bool settingsMode);

    Q_INVOKABLE bool getUiNavMode();

    Q_INVOKABLE int getConnectedGamepads();

    // Returns false if there's no system keyboard. Gamepad navigation is paused while it's open.
    Q_INVOKABLE bool showSystemKeyboard();

    Q_INVOKABLE void hideSystemKeyboard();

private:
    void sendKey(QEvent::Type type, Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier);

    void updateTimerState();

    void pumpGamepadEvents();

private slots:
    void onPollingTimerFired();

private:
    StreamingPreferences* m_Prefs;
    QTimer* m_PollingTimer;
    QList<SDL_GameController*> m_Gamepads;
    QHash<QPair<SDL_JoystickID, Uint8>, QPair<Qt::Key, Qt::KeyboardModifiers>> m_ActiveButtonKeys;
    SystemKeyboard m_SystemKeyboard;
    bool m_Enabled;
    bool m_UiNavMode;
    bool m_FirstPoll;
    bool m_HasFocus;
    Uint32 m_LastAxisNavigationEventTime;
};
