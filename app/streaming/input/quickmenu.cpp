#include "quickmenu.h"

#include "streaming/session.h"

#include <Limelight.h>

#include <QFont>
#include <QLocale>
#include <QPainter>
#include <QTime>

#include <algorithm>
#include <cmath>

#define TICK_INTERVAL_MS 25

// Auto-repeat timings for held directions and keys
#define REPEAT_DELAY_MS 380
#define REPEAT_INTERVAL_MS 90

// How long keys stay down, so games that poll the keyboard don't miss them
#define KEY_HOLD_MS 50

#define STICK_THRESHOLD 18000
#define TRIGGER_THRESHOLD 100

// Sources of a held key that aren't gamepad buttons
#define REPEAT_SOURCE_LT 1000
#define REPEAT_SOURCE_RT 1001
#define REPEAT_SOURCE_TOUCH 1002

// Windows virtual key codes expected by the host
#define HVK_BACK 0x08
#define HVK_TAB 0x09
#define HVK_RETURN 0x0D
#define HVK_ESCAPE 0x1B
#define HVK_SPACE 0x20
#define HVK_LEFT 0x25
#define HVK_UP 0x26
#define HVK_RIGHT 0x27
#define HVK_DOWN 0x28
#define HVK_DELETE 0x2E
#define HVK_LWIN 0x5B
#define HVK_F1 0x70
#define HVK_LSHIFT 0xA0
#define HVK_LCONTROL 0xA2
#define HVK_LMENU 0xA4

static const QColor k_PanelColor(22, 25, 32, 238);
static const QColor k_KeyColor(52, 57, 70);
static const QColor k_FunctionKeyColor(37, 41, 52);
static const QColor k_AccentColor(91, 184, 245);
static const QColor k_TextColor(240, 243, 248);
static const QColor k_DimTextColor(165, 173, 188);
static const QColor k_DangerColor(255, 120, 110);

QuickMenu::QuickMenu(SdlInputHandler& input)
    : m_Input(input),
      m_Timer(0),
      m_Page(Page::Closed),
      m_Selected(0),
      m_MainSelected(0),
      m_SurfaceWidth(0),
      m_SurfaceHeight(0),
      m_SelectedKey(0),
      m_Layer(Layer::Letters),
      m_Modifiers(0),
      m_ShiftLocked(false),
      m_KeyboardOnTop(false),
      m_DpadX(0),
      m_DpadY(0),
      m_StickX(0),
      m_StickY(0),
      m_DirX(0),
      m_DirY(0),
      m_NextMoveTime(0),
      m_LtDown(false),
      m_RtDown(false),
      m_RepeatVk(0),
      m_RepeatSource(-1),
      m_NextKeyRepeatTime(0),
      m_TouchedItem(-1)
{
}

QuickMenu::~QuickMenu()
{
    stopTimer();
}

Uint32 QuickMenu::timerCallback(Uint32 interval, void*)
{
    // Handle the tick on the main thread
    SDL_Event event = {};
    event.type = SDL_USEREVENT;
    event.user.code = SDL_CODE_QUICK_MENU_TICK;
    SDL_PushEvent(&event);
    return interval;
}

void QuickMenu::ensureTimer()
{
    if (m_Timer == 0) {
        m_Timer = SDL_AddTimer(TICK_INTERVAL_MS, timerCallback, nullptr);
    }
}

void QuickMenu::stopTimer()
{
    if (m_Timer != 0) {
        SDL_RemoveTimer(m_Timer);
        m_Timer = 0;
    }
}

void QuickMenu::open(Page page)
{
    m_DpadX = m_DpadY = m_StickX = m_StickY = m_DirX = m_DirY = 0;
    m_LtDown = m_RtDown = false;
    m_RepeatVk = 0;
    m_MainSelected = 0;
    setPage(page);
    ensureTimer();
}

void QuickMenu::close()
{
    if (isOpen()) {
        m_Page = Page::Closed;
        m_RepeatVk = 0;
        m_Modifiers = 0;
        m_ShiftLocked = false;
        Session::get()->getOverlayManager().setOverlaySurface(Overlay::OverlayMenu, nullptr);
        m_Input.notifyQuickMenuClosed();
    }
}

void QuickMenu::setPage(Page page)
{
    m_Page = page;
    m_TouchedItem = -1;
    m_RepeatVk = 0;

    if (page == Page::Keyboard) {
        m_Layer = Layer::Letters;
        m_Modifiers = 0;
        m_ShiftLocked = false;
        buildKeys();

        // Start in the middle of the letters
        for (int i = 0; i < m_Keys.size(); i++) {
            if (m_Keys[i].label == "g") {
                m_SelectedKey = i;
                break;
            }
        }
    }
    else {
        m_Selected = page == Page::Main ? m_MainSelected : 0;
        buildItems();
    }

    redraw();
}

void QuickMenu::buildItems()
{
    m_Items.clear();

    auto onOff = [](bool on) { return on ? tr("On") : tr("Off"); };

    switch (m_Page) {
    case Page::Main:
        m_Items.append({tr("Keyboard"), "", Action::Keyboard, {}, false});
        m_Items.append({tr("Special keys"), "", Action::SpecialKeys, {}, false});
        if (SystemKeyboard::isSupported()) {
            // Doesn't depend on Windows being able to show its own
            m_Items.append({tr("Moonlight keyboard"), "", Action::BuiltInKeyboard, {}, false});
        }
        if (m_Input.hasGamepad()) {
            m_Items.append({tr("Control mouse with gamepad"), onOff(m_Input.isGamepadMouseActive()), Action::GamepadMouse, {}, false});
        }
        m_Items.append({tr("Touchscreen"), m_Input.isTouchTrackpad() ? tr("Trackpad") : tr("Direct touch"), Action::TouchMode, {}, false});
        m_Items.append({tr("Performance stats"),
                        onOff(Session::get()->getOverlayManager().isOverlayEnabled(Overlay::OverlayDebug)),
                        Action::Stats, {}, false});
        m_Items.append({tr("Type clipboard text"), "", Action::Paste, {}, false});
        if (m_Input.canMinimize()) {
            m_Items.append({tr("Minimize Moonlight"), "", Action::Minimize, {}, false});
        }
        m_Items.append({tr("Disconnect (keep game running)"), "", Action::Disconnect, {}, false});
        m_Items.append({tr("Quit game on host"), "", Action::QuitGame, {}, true});
        break;

    case Page::SpecialKeys:
        m_Items.append({"Esc", "", Action::SendCombo, {HVK_ESCAPE}, false});
        m_Items.append({"Windows", "", Action::SendCombo, {HVK_LWIN}, false});
        m_Items.append({"Alt + Tab", "", Action::SendCombo, {HVK_LMENU, HVK_TAB}, false});
        m_Items.append({"Alt + Enter", "", Action::SendCombo, {HVK_LMENU, HVK_RETURN}, false});
        m_Items.append({"Win + D", "", Action::SendCombo, {HVK_LWIN, 'D'}, false});
        m_Items.append({"Win + G", "", Action::SendCombo, {HVK_LWIN, 'G'}, false});
        m_Items.append({"Ctrl + Shift + Esc", "", Action::SendCombo, {HVK_LCONTROL, HVK_LSHIFT, HVK_ESCAPE}, false});
        m_Items.append({"Alt + F4", "", Action::SendCombo, {HVK_LMENU, HVK_F1 + 3}, true});
        break;

    case Page::ConfirmQuit:
        m_Items.append({tr("Cancel"), "", Action::Back, {}, false});
        m_Items.append({tr("Quit game"), "", Action::ConfirmQuit, {}, true});
        break;

    default:
        break;
    }

    m_Selected = qBound(0, m_Selected, (int)m_Items.size() - 1);
}

void QuickMenu::activateItem(int index)
{
    if (index < 0 || index >= m_Items.size()) {
        return;
    }

    // Copied because closing or switching pages can rebuild the list
    const Item item = m_Items[index];
    m_Selected = index;
    if (m_Page == Page::Main) {
        m_MainSelected = index;
    }

    switch (item.action) {
    case Action::Keyboard:
        openKeyboard();
        break;
    case Action::BuiltInKeyboard:
        setPage(Page::Keyboard);
        break;
    case Action::SpecialKeys:
        setPage(Page::SpecialKeys);
        break;
    case Action::GamepadMouse:
        m_Input.toggleGamepadMouse();
        close();
        break;
    case Action::TouchMode:
        m_Input.toggleTouchMode();
        buildItems();
        redraw();
        break;
    case Action::Stats:
    {
        auto& overlays = Session::get()->getOverlayManager();
        overlays.setOverlayState(Overlay::OverlayDebug, !overlays.isOverlayEnabled(Overlay::OverlayDebug));
        buildItems();
        redraw();
        break;
    }
    case Action::Paste:
        close();
        m_Input.pasteClipboard();
        break;
    case Action::Minimize:
        close();
        m_Input.minimizeWindow();
        break;
    case Action::QuitGame:
        setPage(Page::ConfirmQuit);
        break;
    case Action::ConfirmQuit:
        Session::get()->setQuitHostApp();
        Q_FALLTHROUGH();
    case Action::Disconnect:
    {
        close();

        SDL_Event event = {};
        event.type = SDL_QUIT;
        event.quit.timestamp = SDL_GetTicks();
        SDL_PushEvent(&event);
        break;
    }
    case Action::Back:
        goBack();
        break;
    case Action::SendCombo:
        // Close first, since the host may react by changing what is on screen
        close();
        sendKeyCombo(item.keys);
        break;
    }
}

void QuickMenu::openKeyboard()
{
    if (SystemKeyboard::isSupported()) {
        close();
        if (m_Input.openSystemKeyboard()) {
            return;
        }
        open(Page::Keyboard);
    }
    else {
        setPage(Page::Keyboard);
    }
}

void QuickMenu::goBack()
{
    if (m_Page == Page::SpecialKeys || m_Page == Page::ConfirmQuit) {
        setPage(Page::Main);
    }
    else {
        close();
    }
}

// Keyboard layout

void QuickMenu::buildKeys()
{
    m_Keys.clear();

    int row = 0;
    auto add = [&](const QString& label, const QString& shifted, KeyType type, int code, float width) {
        m_Keys.append({label, shifted, type, code, width, QRectF(), row});
    };
    auto addVk = [&](const QString& label, int vk, float width) {
        add(label, QString(), KeyType::VirtualKey, vk, width);
    };

    // Rows of 10 characters. Every row is 12.5 units wide.
    QString rows[3];
    QString shiftedRows[3];
    switch (m_Layer) {
    case Layer::Letters:
        rows[0] = "qwertyuiop";
        rows[1] = "asdfghjkl'";
        rows[2] = "zxcvbnm,.?";
        shiftedRows[1] = "ASDFGHJKL\"";
        shiftedRows[2] = "ZXCVBNM;:/";
        break;
    case Layer::Accents:
        rows[0] = QStringLiteral("\u00e1\u00e0\u00e2\u00e3\u00e4\u00e5\u00e6\u00e9\u00e8\u00ea");
        rows[1] = QStringLiteral("\u00eb\u00ed\u00ec\u00ee\u00ef\u00f3\u00f2\u00f4\u00f5\u00f6");
        rows[2] = QStringLiteral("\u00fa\u00f9\u00fb\u00fc\u00e7\u00f1\u00f8,.?");
        break;
    case Layer::Symbols:
        rows[0] = "@#$%&*()-_";
        rows[1] = "+=/\\|~^[]\"";
        rows[2] = "{}<>;:!,.?";
        break;
    }

    auto addChars = [&](int index, int from, int to) {
        for (int i = from; i < to; i++) {
            QChar c = rows[index][i];
            QChar s = shiftedRows[index].isEmpty() ? c.toUpper() : shiftedRows[index][i];
            bool isLetter = c >= 'a' && c <= 'z';
            add(QString(c), QString(s), isLetter ? KeyType::Char : KeyType::Text, isLetter ? c.toUpper().unicode() : 0, 1);
        }
    };

    addVk("Esc", HVK_ESCAPE, 1);
    for (int i = 0; i < 10; i++) {
        if (m_Layer == Layer::Symbols) {
            // Shift gives access to F11 and F12
            add(QString("F%1").arg(i + 1), i < 2 ? QString("F%1").arg(i + 11) : QString(), KeyType::VirtualKey, HVK_F1 + i, 1);
        }
        else {
            int digit = (i + 1) % 10;
            add(QString::number(digit), QString(QLatin1String("!@#$%^&*()")[i]), KeyType::Char, '0' + digit, 1);
        }
    }
    addVk(QStringLiteral("\u232b"), HVK_BACK, 1.5f);

    row++;
    addVk("Tab", HVK_TAB, 1.25f);
    addChars(0, 0, 10);
    addVk("Del", HVK_DELETE, 1.25f);

    row++;
    add("Ctrl", QString(), KeyType::Modifier, ModCtrl, 1.25f);
    addChars(1, 0, 10);
    addVk("Enter", HVK_RETURN, 1.25f);

    row++;
    add("Shift", QString(), KeyType::Modifier, ModShift, 1.5f);
    addChars(2, 0, 9);
    addVk(QStringLiteral("\u2191"), HVK_UP, 1);
    addChars(2, 9, 10);

    row++;
    add("Win", QString(), KeyType::Modifier, ModWin, 1.25f);
    add("Alt", QString(), KeyType::Modifier, ModAlt, 1.25f);
    add(m_Layer == Layer::Accents ? "abc" : QStringLiteral("\u00e1\u00e7\u00f1"), QString(), KeyType::AccentLayer, 0, 1.25f);
    add(m_Layer == Layer::Symbols ? "abc" : "#+=", QString(), KeyType::SymbolLayer, 0, 1.25f);
    addVk(tr("Space"), HVK_SPACE, 2.5f);
    add(QStringLiteral("\u21c5"), QString(), KeyType::Move, 0, 1);
    add(QStringLiteral("\u2715"), QString(), KeyType::Close, 0, 1);
    addVk(QStringLiteral("\u2190"), HVK_LEFT, 1);
    addVk(QStringLiteral("\u2193"), HVK_DOWN, 1);
    addVk(QStringLiteral("\u2192"), HVK_RIGHT, 1);

    m_SelectedKey = qBound(0, m_SelectedKey, (int)m_Keys.size() - 1);
}

void QuickMenu::pressKey(const Key& keyRef)
{
    // Copied because layer changes rebuild the list
    const Key key = keyRef;
    bool shift = m_Modifiers & ModShift;

    switch (key.type) {
    case KeyType::Modifier:
        if (key.code == ModShift) {
            // Off -> next key only -> locked -> off
            if (!shift) {
                m_Modifiers |= ModShift;
            }
            else if (!m_ShiftLocked) {
                m_ShiftLocked = true;
            }
            else {
                m_Modifiers &= ~ModShift;
                m_ShiftLocked = false;
            }
        }
        else {
            m_Modifiers ^= key.code;
        }
        redraw();
        return;

    case KeyType::AccentLayer:
        m_Layer = m_Layer == Layer::Accents ? Layer::Letters : Layer::Accents;
        buildKeys();
        redraw();
        return;

    case KeyType::SymbolLayer:
        m_Layer = m_Layer == Layer::Symbols ? Layer::Letters : Layer::Symbols;
        buildKeys();
        redraw();
        return;

    case KeyType::Move:
        m_KeyboardOnTop = !m_KeyboardOnTop;
        redraw();
        return;

    case KeyType::Close:
        close();
        return;

    case KeyType::Char:
    {
        bool isDigit = key.code >= '0' && key.code <= '9';
        if (isDigit && m_Modifiers == ModShift) {
            // The symbols on the digit keys depend on the host's layout, so send the one we display
            sendText(key.shifted);
        }
        else {
            sendKeyWithModifiers((short)key.code);
        }
        break;
    }

    case KeyType::Text:
        sendText(shift ? key.shifted : key.label);
        break;

    case KeyType::VirtualKey:
        if (shift && !key.shifted.isEmpty()) {
            // F11 and F12
            m_Modifiers &= ~ModShift;
            sendKeyWithModifiers((short)(key.code + 10));
            m_Modifiers |= m_ShiftLocked ? ModShift : 0;
        }
        else {
            sendKeyWithModifiers((short)key.code);
        }
        break;
    }

    // Modifiers only apply to a single key, unless Shift is locked
    int remaining = m_ShiftLocked ? ModShift : 0;
    if (m_Modifiers != remaining) {
        m_Modifiers = remaining;
        redraw();
    }
}

// Sending input to the host

static bool isExtendedKey(short vk)
{
    return vk == HVK_LWIN || vk == HVK_DELETE || (vk >= HVK_LEFT && vk <= HVK_DOWN);
}

static char modifierForKey(short vk)
{
    switch (vk) {
    case HVK_LSHIFT:
        return MODIFIER_SHIFT;
    case HVK_LCONTROL:
        return MODIFIER_CTRL;
    case HVK_LMENU:
        return MODIFIER_ALT;
    case HVK_LWIN:
        return MODIFIER_META;
    default:
        return 0;
    }
}

static void sendHostKey(short vk, char modifiers, bool down)
{
    // Letters are sent by meaning rather than by position, because
    // the user picks them by label and not by physical location.
    bool isLetter = vk >= 'A' && vk <= 'Z';
    LiSendKeyboardEvent2((short)(vk | 0x8000),
                         down ? KEY_ACTION_DOWN : KEY_ACTION_UP,
                         (char)(modifiers | (isExtendedKey(vk) ? MODIFIER_EXTENDED : 0)),
                         isLetter ? SS_KBE_FLAG_NON_NORMALIZED : 0);
}

void QuickMenu::sendKeyCombo(const QVector<short>& vks)
{
    // Finish the previous key first, so quick typing doesn't merge or reorder keys
    releasePendingKeys(true);

    Uint32 releaseTime = SDL_GetTicks() + KEY_HOLD_MS;
    char modifiers = 0;
    for (short vk : vks) {
        // Released in the reverse order
        m_PendingReleases.prepend({vk, modifiers, releaseTime});

        modifiers |= modifierForKey(vk);
        sendHostKey(vk, modifiers, true);
    }

    ensureTimer();
}

void QuickMenu::sendKeyWithModifiers(short vk)
{
    QVector<short> vks;
    if (m_Modifiers & ModCtrl) {
        vks.append(HVK_LCONTROL);
    }
    if (m_Modifiers & ModAlt) {
        vks.append(HVK_LMENU);
    }
    if (m_Modifiers & ModShift) {
        vks.append(HVK_LSHIFT);
    }
    if (m_Modifiers & ModWin) {
        vks.append(HVK_LWIN);
    }
    vks.append(vk);
    sendKeyCombo(vks);
}

void QuickMenu::sendText(const QString& text)
{
    releasePendingKeys(true);

    QByteArray utf8 = text.toUtf8();
    LiSendUtf8TextEvent(utf8.constData(), (unsigned int)utf8.size());
}

void QuickMenu::releasePendingKeys(bool force)
{
    Uint32 now = SDL_GetTicks();
    while (!m_PendingReleases.isEmpty() &&
           (force || SDL_TICKS_PASSED(now, m_PendingReleases.first().time))) {
        sendHostKey(m_PendingReleases.first().vk, m_PendingReleases.first().modifiers, false);
        m_PendingReleases.removeFirst();
    }
}

// Input handling

bool QuickMenu::tick()
{
    releasePendingKeys(false);

    if (isOpen()) {
        Uint32 now = SDL_GetTicks();

        if ((m_DirX != 0 || m_DirY != 0) && SDL_TICKS_PASSED(now, m_NextMoveTime)) {
            m_NextMoveTime = now + REPEAT_INTERVAL_MS;
            move(m_DirX, m_DirY);
        }

        if (m_RepeatVk != 0 && SDL_TICKS_PASSED(now, m_NextKeyRepeatTime)) {
            m_NextKeyRepeatTime = now + REPEAT_INTERVAL_MS;
            sendKeyCombo({m_RepeatVk});
        }
    }

    return isOpen() || !m_PendingReleases.isEmpty();
}

void QuickMenu::updateDirection()
{
    int x = m_DpadX != 0 ? m_DpadX : m_StickX;
    int y = m_DpadY != 0 ? m_DpadY : m_StickY;
    if (x == m_DirX && y == m_DirY) {
        return;
    }

    m_DirX = x;
    m_DirY = y;
    if (x != 0 || y != 0) {
        m_NextMoveTime = SDL_GetTicks() + REPEAT_DELAY_MS;
        move(x, y);
    }
}

void QuickMenu::move(int dx, int dy)
{
    if (!isKeyboardOpen()) {
        if (dy != 0 && !m_Items.isEmpty()) {
            m_Selected = (m_Selected + dy + m_Items.size()) % m_Items.size();
            redraw();
        }
        return;
    }

    const Key current = m_Keys[m_SelectedKey];
    if (dx != 0) {
        // Wrap around within the row
        int first = m_SelectedKey, last = m_SelectedKey;
        while (first > 0 && m_Keys[first - 1].row == current.row) {
            first--;
        }
        while (last < m_Keys.size() - 1 && m_Keys[last + 1].row == current.row) {
            last++;
        }

        m_SelectedKey += dx;
        if (m_SelectedKey < first) {
            m_SelectedKey = last;
        }
        else if (m_SelectedKey > last) {
            m_SelectedKey = first;
        }
    }
    else if (dy != 0) {
        // Pick the closest key in the next row
        int rows = m_Keys.last().row + 1;
        int targetRow = (current.row + dy + rows) % rows;
        qreal bestDistance = -1;
        for (int i = 0; i < m_Keys.size(); i++) {
            if (m_Keys[i].row == targetRow) {
                qreal distance = std::abs(m_Keys[i].rect.center().x() - current.rect.center().x());
                if (bestDistance < 0 || distance < bestDistance) {
                    bestDistance = distance;
                    m_SelectedKey = i;
                }
            }
        }
    }
    redraw();
}

void QuickMenu::handleButton(Uint8 button, bool pressed)
{
    int value = pressed ? 1 : 0;
    switch (button) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP:
        m_DpadY = -value;
        updateDirection();
        return;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
        m_DpadY = value;
        updateDirection();
        return;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
        m_DpadX = -value;
        updateDirection();
        return;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
        m_DpadX = value;
        updateDirection();
        return;
    default:
        break;
    }

    if (!pressed) {
        if (m_RepeatSource == button) {
            m_RepeatVk = 0;
        }
        return;
    }

    if (!isKeyboardOpen()) {
        switch (button) {
        case SDL_CONTROLLER_BUTTON_A:
            activateItem(m_Selected);
            break;
        case SDL_CONTROLLER_BUTTON_B:
            goBack();
            break;
        case SDL_CONTROLLER_BUTTON_Y:
            openKeyboard();
            break;
        case SDL_CONTROLLER_BUTTON_BACK:
        case SDL_CONTROLLER_BUTTON_START:
            close();
            break;
        default:
            break;
        }
        return;
    }

    auto sendRepeating = [&](short vk) {
        sendKeyWithModifiers(vk);
        m_RepeatVk = vk;
        m_RepeatSource = button;
        m_NextKeyRepeatTime = SDL_GetTicks() + REPEAT_DELAY_MS;
    };

    switch (button) {
    case SDL_CONTROLLER_BUTTON_A:
    {
        const Key key = m_Keys[m_SelectedKey];
        if (key.type == KeyType::VirtualKey && m_Modifiers == 0 &&
                (key.code == HVK_BACK || key.code == HVK_DELETE || isExtendedKey((short)key.code))) {
            sendRepeating((short)key.code);
        }
        else {
            pressKey(key);
        }
        break;
    }
    case SDL_CONTROLLER_BUTTON_B:
    case SDL_CONTROLLER_BUTTON_BACK:
        close();
        break;
    case SDL_CONTROLLER_BUTTON_X:
        sendRepeating(HVK_BACK);
        break;
    case SDL_CONTROLLER_BUTTON_Y:
        sendRepeating(HVK_SPACE);
        break;
    case SDL_CONTROLLER_BUTTON_START:
        sendKeyWithModifiers(HVK_RETURN);
        break;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
        for (const Key& key : std::as_const(m_Keys)) {
            if (key.type == KeyType::Modifier && key.code == ModShift) {
                pressKey(key);
                break;
            }
        }
        break;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
        m_Layer = m_Layer == Layer::Letters ? Layer::Accents :
                  m_Layer == Layer::Accents ? Layer::Symbols : Layer::Letters;
        buildKeys();
        redraw();
        break;
    default:
        break;
    }
}

void QuickMenu::handleAxes(short x, short y, unsigned char lt, unsigned char rt)
{
    // Only use the dominant axis to avoid diagonal movement
    m_StickX = m_StickY = 0;
    if (std::abs((int)x) > std::abs((int)y)) {
        m_StickX = x > STICK_THRESHOLD ? 1 : x < -STICK_THRESHOLD ? -1 : 0;
    }
    else {
        m_StickY = y > STICK_THRESHOLD ? -1 : y < -STICK_THRESHOLD ? 1 : 0;
    }
    updateDirection();

    auto handleTrigger = [&](bool& wasDown, unsigned char value, short vk, int source) {
        bool down = value > TRIGGER_THRESHOLD;
        if (down != wasDown) {
            wasDown = down;
            if (down && isKeyboardOpen()) {
                sendKeyWithModifiers(vk);
                m_RepeatVk = vk;
                m_RepeatSource = source;
                m_NextKeyRepeatTime = SDL_GetTicks() + REPEAT_DELAY_MS;
            }
            else if (!down && m_RepeatSource == source) {
                m_RepeatVk = 0;
            }
        }
    };
    handleTrigger(m_LtDown, lt, HVK_LEFT, REPEAT_SOURCE_LT);
    handleTrigger(m_RtDown, rt, HVK_RIGHT, REPEAT_SOURCE_RT);
}

void QuickMenu::handleKey(SDL_Scancode scancode)
{
    switch (scancode) {
    case SDL_SCANCODE_UP:
        move(0, -1);
        break;
    case SDL_SCANCODE_DOWN:
        move(0, 1);
        break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE:
        activateItem(m_Selected);
        break;
    case SDL_SCANCODE_ESCAPE:
        goBack();
        break;
    default:
        break;
    }
}

int QuickMenu::hitTest(float x, float y, bool& insidePanel)
{
    int windowWidth, windowHeight;
    insidePanel = false;
    if (!getWindowSize(windowWidth, windowHeight)) {
        return -1;
    }

    // The overlay is always drawn at the bottom center of the window
    QPointF point(x * windowWidth - (windowWidth - m_SurfaceWidth) / 2,
                  y * windowHeight - (windowHeight - m_SurfaceHeight));
    insidePanel = m_PanelRect.contains(point);

    if (isKeyboardOpen()) {
        for (int i = 0; i < m_Keys.size(); i++) {
            // Include the gaps between keys
            if (m_Keys[i].rect.adjusted(-4, -4, 4, 4).contains(point)) {
                return i;
            }
        }
    }
    else {
        for (int i = 0; i < m_ItemRects.size(); i++) {
            if (m_ItemRects[i].contains(point)) {
                return i;
            }
        }
    }
    return -1;
}

void QuickMenu::swallowFinger(SDL_FingerID finger)
{
    m_OwnedFingers.insert(finger);
}

bool QuickMenu::handleFinger(SDL_TouchFingerEvent* event)
{
    if (event->type != SDL_FINGERDOWN) {
        if (!m_OwnedFingers.contains(event->fingerId)) {
            return false;
        }

        if (event->type == SDL_FINGERUP) {
            m_OwnedFingers.remove(event->fingerId);

            if (m_RepeatSource == REPEAT_SOURCE_TOUCH) {
                m_RepeatVk = 0;
            }

            if (isOpen() && !isKeyboardOpen() && m_TouchedItem != -1) {
                bool insidePanel;
                int item = hitTest(event->x, event->y, insidePanel);
                int touchedItem = m_TouchedItem;
                m_TouchedItem = -1;
                if (touchedItem == -2) {
                    // Tapping outside of the menu closes it
                    if (!insidePanel) {
                        close();
                    }
                }
                else if (item == touchedItem) {
                    activateItem(item);
                }
            }
        }
        return true;
    }

    if (!isOpen()) {
        return false;
    }

    bool insidePanel;
    int hit = hitTest(event->x, event->y, insidePanel);

    if (isKeyboardOpen()) {
        if (!insidePanel) {
            // Let the user tap on text fields while typing
            return false;
        }

        m_OwnedFingers.insert(event->fingerId);
        if (hit >= 0) {
            const Key key = m_Keys[hit];
            m_SelectedKey = hit;
            redraw();

            bool repeats = m_Modifiers == 0 && key.type == KeyType::VirtualKey &&
                    (key.code == HVK_BACK || key.code == HVK_DELETE || isExtendedKey((short)key.code));
            pressKey(key);
            if (repeats) {
                m_RepeatVk = (short)key.code;
                m_RepeatSource = REPEAT_SOURCE_TOUCH;
                m_NextKeyRepeatTime = SDL_GetTicks() + REPEAT_DELAY_MS;
            }
        }
    }
    else {
        m_OwnedFingers.insert(event->fingerId);
        if (hit >= 0) {
            m_TouchedItem = hit;
            m_Selected = hit;
            redraw();
        }
        else {
            m_TouchedItem = insidePanel ? -1 : -2;
        }
    }
    return true;
}

// Drawing

bool QuickMenu::getWindowSize(int& width, int& height)
{
    SDL_Window* window = m_Input.getWindow();
    if (window == nullptr) {
        return false;
    }

#if SDL_VERSION_ATLEAST(2, 26, 0)
    SDL_GetWindowSizeInPixels(window, &width, &height);
#else
    SDL_GetWindowSize(window, &width, &height);
#endif
    return width > 0 && height > 0;
}

void QuickMenu::redraw()
{
    int windowWidth, windowHeight;
    if (!isOpen() || !getWindowSize(windowWidth, windowHeight)) {
        return;
    }

    QImage image = isKeyboardOpen() ? renderKeyboard(windowWidth, windowHeight)
                                    : renderMenu(windowWidth, windowHeight);

    // Overlays use straight (not premultiplied) alpha
    image = image.convertToFormat(QImage::Format_ARGB32);
    m_SurfaceWidth = image.width();
    m_SurfaceHeight = image.height();

    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, image.width(), image.height(), 32, SDL_PIXELFORMAT_ARGB8888);
    if (surface == nullptr) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Failed to create quick menu surface: %s",
                     SDL_GetError());
        return;
    }

    for (int y = 0; y < image.height(); y++) {
        memcpy((char*)surface->pixels + y * surface->pitch, image.constScanLine(y), image.width() * 4);
    }

    Session::get()->getOverlayManager().setOverlaySurface(Overlay::OverlayMenu, surface);
}

static QFont makeFont(qreal pixelSize, bool bold = false)
{
    QFont font;
    font.setPixelSize(qMax(8, qRound(pixelSize)));
    font.setBold(bold);
    return font;
}

QString QuickMenu::statusText()
{
    QString text = QLocale().toString(QTime::currentTime(), QLocale::ShortFormat);

    int percent = -1;
    SDL_PowerState state = SDL_GetPowerInfo(nullptr, &percent);
    if (percent >= 0 && state != SDL_POWERSTATE_NO_BATTERY && state != SDL_POWERSTATE_UNKNOWN) {
        QString battery = state == SDL_POWERSTATE_ON_BATTERY ? tr("Battery %1%").arg(percent)
                                                             : tr("Battery %1% (plugged in)").arg(percent);
        text = battery + "   " + text;
    }
    return text;
}

qreal QuickMenu::drawHint(QPainter& painter, qreal x, qreal centerY, qreal scale,
                          const QString& button, const QString& text)
{
    qreal height = 34 * scale;

    painter.setFont(makeFont(21 * scale, true));
    qreal width = qMax(height, painter.fontMetrics().horizontalAdvance(button) + 18 * scale);
    QRectF badge(x, centerY - height / 2, width, height);
    painter.setPen(Qt::NoPen);
    painter.setBrush(k_KeyColor);
    painter.drawRoundedRect(badge, height / 2, height / 2);
    painter.setPen(k_AccentColor);
    painter.drawText(badge, Qt::AlignCenter, button);

    painter.setFont(makeFont(22 * scale));
    painter.setPen(k_DimTextColor);
    x += width + 8 * scale;
    qreal textWidth = painter.fontMetrics().horizontalAdvance(text);
    painter.drawText(QRectF(x, centerY - height / 2, textWidth + 4, height), Qt::AlignVCenter | Qt::AlignLeft, text);
    return x + textWidth + 24 * scale;
}

QImage QuickMenu::renderMenu(int windowWidth, int windowHeight)
{
    const qreal unscaledWidth = 860;
    const qreal headerHeight = 92, itemHeight = 74, footerHeight = 70;
    qreal unscaledHeight = headerHeight + itemHeight * m_Items.size() + footerHeight;

    qreal scale = qMin(windowHeight / 1080.0, windowWidth / (unscaledWidth + 40));
    scale = qMin(scale, windowHeight * 0.96 / unscaledHeight);

    int width = qMin(windowWidth, (int)std::ceil(unscaledWidth * scale));
    int panelHeight = (int)std::ceil(unscaledHeight * scale);

    // Transparent space at the bottom centers the panel vertically
    int height = qMin(windowHeight, (windowHeight + panelHeight) / 2);
    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    m_PanelRect = QRectF(0, 0, width, panelHeight);
    painter.setPen(Qt::NoPen);
    painter.setBrush(k_PanelColor);
    painter.drawRoundedRect(m_PanelRect, 24 * scale, 24 * scale);

    qreal margin = 32 * scale;
    QRectF header(margin, 0, width - 2 * margin, headerHeight * scale);
    QString title = m_Page == Page::SpecialKeys ? tr("Special keys") :
                    m_Page == Page::ConfirmQuit ? tr("Quit game? Unsaved progress will be lost.") : tr("Quick menu");
    painter.setPen(k_TextColor);
    painter.setFont(makeFont(34 * scale, true));
    painter.drawText(header, Qt::AlignVCenter | Qt::AlignLeft,
                     painter.fontMetrics().elidedText(title, Qt::ElideRight, (int)header.width()));
    if (m_Page != Page::ConfirmQuit) {
        painter.setPen(k_DimTextColor);
        painter.setFont(makeFont(26 * scale));
        painter.drawText(header, Qt::AlignVCenter | Qt::AlignRight, statusText());
    }

    m_ItemRects.clear();
    for (int i = 0; i < m_Items.size(); i++) {
        const Item& item = m_Items[i];
        QRectF rect(margin / 2, (headerHeight + i * itemHeight) * scale, width - margin, itemHeight * scale);
        m_ItemRects.append(rect);

        bool selected = i == m_Selected;
        if (selected) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(k_AccentColor);
            painter.drawRoundedRect(rect.adjusted(0, 3 * scale, 0, -3 * scale), 14 * scale, 14 * scale);
        }

        QRectF textRect = rect.adjusted(24 * scale, 0, -24 * scale, 0);
        qreal valueWidth = 0;
        if (!item.value.isEmpty()) {
            painter.setFont(makeFont(28 * scale));
            painter.setPen(selected ? QColor(20, 40, 60) : k_AccentColor);
            painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignRight, item.value);
            valueWidth = painter.fontMetrics().horizontalAdvance(item.value) + 20 * scale;
        }

        painter.setFont(makeFont(32 * scale));
        painter.setPen(selected ? QColor(10, 18, 28) : item.destructive ? k_DangerColor : k_TextColor);
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                         painter.fontMetrics().elidedText(item.label, Qt::ElideRight, (int)(textRect.width() - valueWidth)));
    }

    qreal hintY = panelHeight - footerHeight * scale / 2;
    qreal x = drawHint(painter, margin, hintY, scale, "A", tr("Select"));
    x = drawHint(painter, x, hintY, scale, "B", m_Page == Page::Main ? tr("Close") : tr("Back"));
    drawHint(painter, x, hintY, scale, "Y", tr("Keyboard"));

    return image;
}

QImage QuickMenu::renderKeyboard(int windowWidth, int windowHeight)
{
    const qreal rowUnits = 12.5;
    const qreal unscaledWidth = 1560;
    const qreal hintHeight = 58, keyHeight = 86, padding = 16;
    const qreal unscaledHeight = hintHeight + keyHeight * 5 + padding;

    qreal scale = qMin(windowWidth * 0.98 / unscaledWidth, windowHeight / 1080.0);
    int width = (int)std::ceil(unscaledWidth * scale);
    int panelHeight = (int)std::ceil(unscaledHeight * scale);
    int height = m_KeyboardOnTop ? windowHeight : panelHeight;

    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    m_PanelRect = QRectF(0, 0, width, panelHeight);
    painter.setPen(Qt::NoPen);
    painter.setBrush(k_PanelColor);
    painter.drawRoundedRect(m_PanelRect, 18 * scale, 18 * scale);

    qreal hintY = (hintHeight / 2 + 2) * scale;
    qreal x = (padding + 8) * scale;
    x = drawHint(painter, x, hintY, scale, "A", tr("Type"));
    x = drawHint(painter, x, hintY, scale, "B", tr("Close"));
    x = drawHint(painter, x, hintY, scale, "X", tr("Erase"));
    x = drawHint(painter, x, hintY, scale, "Y", tr("Space"));
    x = drawHint(painter, x, hintY, scale, "LB", "Shift");
    x = drawHint(painter, x, hintY, scale, "RB", tr("Symbols"));
    x = drawHint(painter, x, hintY, scale, "LT/RT", tr("Cursor"));
    drawHint(painter, x, hintY, scale, tr("Menu"), "Enter");

    qreal unit = (width - 2 * padding * scale) / rowUnits;
    qreal gap = 4 * scale;
    bool shift = m_Modifiers & ModShift;
    int row = -1;
    qreal keyX = 0;
    for (int i = 0; i < m_Keys.size(); i++) {
        Key& key = m_Keys[i];
        if (key.row != row) {
            row = key.row;
            keyX = padding * scale;
        }

        QRectF cell(keyX, (hintHeight + key.row * keyHeight) * scale, key.width * unit, keyHeight * scale);
        keyX += key.width * unit;
        key.rect = cell.adjusted(gap, gap, -gap, -gap);

        bool character = key.type == KeyType::Char || key.type == KeyType::Text;
        bool active = key.type == KeyType::Modifier && (m_Modifiers & key.code);
        bool selected = i == m_SelectedKey;

        painter.setPen(active ? QPen(k_AccentColor, 3 * scale) : QPen(Qt::NoPen));
        painter.setBrush(selected ? k_AccentColor : character ? k_KeyColor : k_FunctionKeyColor);
        painter.drawRoundedRect(key.rect, 10 * scale, 10 * scale);

        QString label = key.label;
        if (shift && !key.shifted.isEmpty()) {
            label = key.shifted;
        }
        if (active && key.code == ModShift && m_ShiftLocked) {
            label = "SHIFT";
        }

        painter.setPen(selected ? QColor(10, 18, 28) : active ? k_AccentColor : k_TextColor);
        painter.setFont(makeFont((label.size() > 1 ? 26 : 36) * scale));
        painter.drawText(key.rect, Qt::AlignCenter, label);
    }

    return image;
}
