#pragma once

#include "SDL_compat.h"

#include <QCoreApplication>
#include <QImage>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QVector>

class QPainter;
class SdlInputHandler;

#define SDL_CODE_QUICK_MENU_TICK 201

// Gamepad and touch driven menu and on-screen keyboard that is drawn on top of the
// stream when handheld mode is enabled. All methods must be called on the main thread.
class QuickMenu
{
    Q_DECLARE_TR_FUNCTIONS(QuickMenu)

public:
    enum class Page {
        Closed,
        Main,
        SpecialKeys,
        ConfirmQuit,
        Keyboard
    };

    explicit QuickMenu(SdlInputHandler& input);
    ~QuickMenu();

    bool isOpen() const { return m_Page != Page::Closed; }
    bool isKeyboardOpen() const { return m_Page == Page::Keyboard; }

    void open(Page page = Page::Main);
    void close();

    // Redraws the overlay if it's visible (for example, after the renderer was recreated)
    void redraw();

    // Starts the tick timer. It stops by itself when nobody needs it anymore.
    void ensureTimer();

    // Returns true if ticks are still required
    bool tick();
    void stopTimer();

    void handleButton(Uint8 button, bool pressed);

    // Y grows upwards. Triggers range from 0 to 255.
    void handleAxes(short x, short y, unsigned char lt, unsigned char rt);

    void handleKey(SDL_Scancode scancode);

    // Returns true if the event was consumed
    bool handleFinger(SDL_TouchFingerEvent* event);

    // Releases every key that we still hold down on the host
    void releaseKeys() { releasePendingKeys(true); }

    // Ignores a finger until it leaves the screen
    void swallowFinger(SDL_FingerID finger);

private:
    enum class Action {
        Keyboard,
        BuiltInKeyboard,
        SpecialKeys,
        GamepadMouse,
        TouchMode,
        Stats,
        Paste,
        Minimize,
        Disconnect,
        QuitGame,
        ConfirmQuit,
        Back,
        SendCombo
    };

    struct Item {
        QString label;
        QString value;
        Action action;
        QVector<short> keys;
        bool destructive;
    };

    enum class KeyType {
        Char,       // Letter or digit sent as a key event
        Text,       // Symbol sent as UTF-8 text
        VirtualKey, // Non-printable key
        Modifier,
        AccentLayer,
        SymbolLayer,
        Move,
        Close
    };

    enum class Layer {
        Letters,
        Accents,
        Symbols
    };

    enum Modifier {
        ModShift = 0x1,
        ModCtrl = 0x2,
        ModAlt = 0x4,
        ModWin = 0x8
    };

    struct Key {
        QString label;
        QString shifted;
        KeyType type;
        int code;
        float width;
        QRectF rect;
        int row;
    };

    struct PendingRelease {
        short vk;
        char modifiers;
        Uint32 time;
    };

    static Uint32 timerCallback(Uint32 interval, void* param);

    void setPage(Page page);
    void buildItems();
    void buildKeys();
    void activateItem(int index);
    void goBack();
    void openKeyboard();

    void move(int dx, int dy);
    void updateDirection();

    void pressKey(const Key& key);
    void sendKeyCombo(const QVector<short>& vks);
    void sendKeyWithModifiers(short vk);
    void sendText(const QString& text);
    void releasePendingKeys(bool force);

    bool getWindowSize(int& width, int& height);
    QImage renderMenu(int windowWidth, int windowHeight);
    QImage renderKeyboard(int windowWidth, int windowHeight);
    qreal drawHint(QPainter& painter, qreal x, qreal centerY, qreal scale,
                   const QString& button, const QString& text);
    static QString statusText();
    int hitTest(float x, float y, bool& insidePanel);

    SdlInputHandler& m_Input;
    SDL_TimerID m_Timer;
    Page m_Page;
    int m_Selected;
    int m_MainSelected;

    QVector<Item> m_Items;
    QVector<QRectF> m_ItemRects;
    QRectF m_PanelRect;
    int m_SurfaceWidth;
    int m_SurfaceHeight;

    QVector<Key> m_Keys;
    int m_SelectedKey;
    Layer m_Layer;
    int m_Modifiers;
    bool m_ShiftLocked;
    bool m_KeyboardOnTop;

    // Held directional input, with auto-repeat
    int m_DpadX, m_DpadY;
    int m_StickX, m_StickY;
    int m_DirX, m_DirY;
    Uint32 m_NextMoveTime;
    bool m_LtDown, m_RtDown;

    // Held key, with auto-repeat (0 when there is none)
    short m_RepeatVk;
    int m_RepeatSource;
    Uint32 m_NextKeyRepeatTime;

    QVector<PendingRelease> m_PendingReleases;

    QSet<SDL_FingerID> m_OwnedFingers;
    int m_TouchedItem;
};
