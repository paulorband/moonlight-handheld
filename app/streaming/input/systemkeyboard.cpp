#include <QtGlobal>

#include "systemkeyboard.h"

#ifdef Q_OS_WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>

#define POLL_INTERVAL_MS 100

// How long to wait for the keyboard process to start before trying again
#define LAUNCH_RETRY_MS 300

// How long the keyboard can take to appear
#define OPEN_TIMEOUT_MS 4000

// This is what the touch keyboard button on the taskbar uses. There's no documented way for
// desktop apps to open the keyboard regardless of what has focus and whether there is a
// physical keyboard.
struct ITipInvocation : public IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE Toggle(HWND window) = 0;
};

static const CLSID k_ClsidUIHostNoLaunch =
    { 0x4ce576fa, 0x83dc, 0x4f88, { 0x95, 0x1c, 0x9d, 0x07, 0x82, 0xb4, 0xe3, 0x76 } };
static const IID k_IidTipInvocation =
    { 0x37c994e7, 0x432b, 0x4834, { 0xa2, 0xf7, 0xdc, 0xe1, 0xf1, 0x3b, 0x83, 0x4b } };
static const CLSID k_ClsidFrameworkInputPane =
    { 0xd5120aa3, 0x46ba, 0x44c5, { 0x82, 0x2d, 0xca, 0x80, 0x92, 0xc1, 0xfc, 0x72 } };
static const IID k_IidFrameworkInputPane =
    { 0x5752238b, 0x24f0, 0x495a, { 0x82, 0xf1, 0x2f, 0xd5, 0x93, 0x05, 0x67, 0x96 } };

static HRESULT toggleKeyboard()
{
    ITipInvocation* tip = nullptr;
    HRESULT hr = CoCreateInstance(k_ClsidUIHostNoLaunch, nullptr,
                                  CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER,
                                  k_IidTipInvocation, (void**)&tip);
    if (SUCCEEDED(hr)) {
        hr = tip->Toggle(GetDesktopWindow());
        tip->Release();
    }
    return hr;
}

static bool isKeyboardVisible()
{
    IFrameworkInputPane* pane = nullptr;
    HRESULT hr = CoCreateInstance(k_ClsidFrameworkInputPane, nullptr, CLSCTX_INPROC_SERVER,
                                  k_IidFrameworkInputPane, (void**)&pane);
    if (FAILED(hr)) {
        return false;
    }

    RECT rect = {};
    hr = pane->Location(&rect);
    pane->Release();
    return SUCCEEDED(hr) && rect.right > rect.left && rect.bottom > rect.top;
}

static bool launchKeyboardProcess()
{
    // This must be launched by the shell, because it requires UI access
    WCHAR path[MAX_PATH];
    DWORD length = ExpandEnvironmentStringsW(L"%CommonProgramW6432%\\microsoft shared\\ink\\TabTip.exe",
                                             path, MAX_PATH);
    if (length == 0 || length > MAX_PATH) {
        return false;
    }
    return (INT_PTR)ShellExecuteW(nullptr, L"open", path, nullptr, nullptr, SW_SHOWNOACTIVATE) > 32;
}

bool SystemKeyboard::show()
{
    if (isActive()) {
        return true;
    }

    Uint32 now = SDL_GetTicks();
    if (isKeyboardVisible()) {
        m_State = State::Visible;
        m_NextPollTime = now + POLL_INTERVAL_MS;
        return true;
    }

    HRESULT hr = toggleKeyboard();
    m_TogglePending = FAILED(hr);
    if (FAILED(hr)) {
        // The process that hosts the keyboard may not be running yet
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "Starting the touch keyboard process: %x",
                    (unsigned int)hr);
        if (!launchKeyboardProcess()) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                         "Failed to start the touch keyboard process: %d",
                         (int)GetLastError());
            return false;
        }
    }

    m_State = State::Opening;
    m_NextPollTime = now + POLL_INTERVAL_MS;
    m_NextToggleTime = now + LAUNCH_RETRY_MS;
    m_OpenDeadline = now + OPEN_TIMEOUT_MS;
    return true;
}

void SystemKeyboard::hide()
{
    if (!isActive()) {
        return;
    }

    m_State = State::Closed;

    // Check first, because toggling would open it if the user has already closed it
    if (isKeyboardVisible()) {
        toggleKeyboard();
    }
}

void SystemKeyboard::poll()
{
    Uint32 now = SDL_GetTicks();
    if (!isActive() || !SDL_TICKS_PASSED(now, m_NextPollTime)) {
        return;
    }
    m_NextPollTime = now + POLL_INTERVAL_MS;

    if (isKeyboardVisible()) {
        m_State = State::Visible;
    }
    else if (m_State == State::Visible) {
        m_State = State::Closed;
    }
    else if (SDL_TICKS_PASSED(now, m_OpenDeadline)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "The touch keyboard didn't appear");
        m_State = State::Closed;
    }
    else if (m_TogglePending && SDL_TICKS_PASSED(now, m_NextToggleTime)) {
        m_NextToggleTime = now + LAUNCH_RETRY_MS;
        m_TogglePending = FAILED(toggleKeyboard());
    }
}

#else

bool SystemKeyboard::show()
{
    return false;
}

void SystemKeyboard::hide()
{
}

void SystemKeyboard::poll()
{
}

#endif
