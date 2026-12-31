// Reads all four XInput gamepads as if they were one.
#include "gamepad.h"
#include "base/clock.h"
#include <windows.h>
#include <string.h>
#include <xinput.h>

// Asking for a gamepad that is not there takes long, so those are asked for less often.
enum { READ_EVERY_MS = 20, LOOK_AGAIN_MS = 1000, STICK_PUSHED = 16000, TRIGGER_PULLED = 200 };

typedef DWORD(WINAPI *GetState)(DWORD index, XINPUT_STATE *out);
static HMODULE library;
static GetState get_state;
static HANDLE wake;
static bool connected[XUSER_MAX_COUNT];
static u64 looked_at;

bool gamepad_open(void) {
    static const wchar_t *const NAMES[] = {L"xinput1_4.dll", L"xinput9_1_0.dll"};
    for (size_t i = 0; i < COUNT(NAMES) && !library; i++)
        library = LoadLibraryExW(NAMES[i], NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (library) get_state = (GetState)(void *)GetProcAddress(library, "XInputGetState");
    wake = get_state ? CreateEventW(NULL, TRUE, FALSE, NULL) : NULL;
    if (wake) return true;
    gamepad_close();
    return false;
}

void gamepad_close(void) {
    if (wake) CloseHandle(wake);
    if (library) FreeLibrary(library);
    wake = NULL;
    library = NULL;
    get_state = NULL;
    looked_at = 0;
    memset(connected, 0, sizeof connected);
}

void gamepad_interrupt(void) {
    SetEvent(wake);
}

static void add_pad(Pad *pad, const XINPUT_GAMEPAD *g) {
    enum { BUMPERS = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER };
    WORD b = g->wButtons;
    pad->toggle |= (b & BUMPERS) == BUMPERS && g->bLeftTrigger > TRIGGER_PULLED
                   && g->bRightTrigger > TRIGGER_PULLED;
    pad->start |= (b & XINPUT_GAMEPAD_START) != 0;
    pad->back |= (b & XINPUT_GAMEPAD_BACK) != 0;
    pad->a |= (b & XINPUT_GAMEPAD_A) != 0;
    pad->b |= (b & XINPUT_GAMEPAD_B) != 0;
    pad->up |= (b & XINPUT_GAMEPAD_DPAD_UP) || g->sThumbLY > STICK_PUSHED;
    pad->down |= (b & XINPUT_GAMEPAD_DPAD_DOWN) || g->sThumbLY < -STICK_PUSHED;
    pad->left |= (b & XINPUT_GAMEPAD_DPAD_LEFT) || g->sThumbLX < -STICK_PUSHED;
    pad->right |= (b & XINPUT_GAMEPAD_DPAD_RIGHT) || g->sThumbLX > STICK_PUSHED;
}

static bool any_connected(void) {
    for (DWORD i = 0; i < COUNT(connected); i++)
        if (connected[i]) return true;
    return false;
}

// XInput has no way to wait for a button, so it has to be asked again and again. A held direction
// is handled by the caller.
void gamepad_wait(Pad *pad, int timeout_ms) {
    (void)timeout_ms;
    if (WaitForSingleObject(wake, any_connected() ? READ_EVERY_MS : LOOK_AGAIN_MS) == WAIT_OBJECT_0)
        return;
    u64 now = now_ms();
    bool look = now - looked_at >= LOOK_AGAIN_MS;
    if (look) looked_at = now;
    *pad = (Pad){0};
    for (DWORD i = 0; i < COUNT(connected); i++) {
        XINPUT_STATE state = {0};
        if (!connected[i] && !look) continue;
        connected[i] = get_state(i, &state) == ERROR_SUCCESS;
        if (connected[i]) add_pad(pad, &state.Gamepad);
    }
}
