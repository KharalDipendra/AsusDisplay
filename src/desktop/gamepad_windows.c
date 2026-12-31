// Reads all four XInput gamepads as if they were one. XInput has no way to wait for a button, so
// they are asked again and again.
#include "gamepad.h"
#include "base/clock.h"
#include <windows.h>
#include <string.h>
#include <xinput.h>

typedef DWORD(WINAPI *GetState)(DWORD index, XINPUT_STATE *out);

// The gamepad thread's, but for `interrupted`, which any thread may set.
static struct {
    HMODULE library;
    GetState get_state;
    HANDLE interrupted;
    bool connected[XUSER_MAX_COUNT];
    // When all four were asked last.
    u64 looked_at;
} xinput;

// ---- opening

// The older name is for Windows without the newer library.
static HMODULE load_library(void) {
    static const wchar_t *const NAMES[] = {L"xinput1_4.dll", L"xinput9_1_0.dll"};
    HMODULE library = NULL;
    for (size_t i = 0; i < COUNT(NAMES) && !library; i++)
        library = LoadLibraryExW(NAMES[i], NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return library;
}

bool gamepad_open(void) {
    xinput.library = load_library();
    if (!xinput.library) return false;
    xinput.get_state = (GetState)(void *)GetProcAddress(xinput.library, "XInputGetState");
    if (xinput.get_state) xinput.interrupted = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (xinput.interrupted) return true;
    gamepad_close();
    return false;
}

void gamepad_close(void) {
    if (xinput.interrupted) CloseHandle(xinput.interrupted);
    if (xinput.library) FreeLibrary(xinput.library);
    memset(&xinput, 0, sizeof xinput);
}

// ---- reading

static void add_buttons(Pad *pad, const XINPUT_GAMEPAD *g) {
    enum { BUMPERS = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER };
    enum { TRIGGER_PULLED = 200, STICK_PUSHED = 16000 }; // of 255 and 32767
    WORD b = g->wButtons;
    bool triggers = g->bLeftTrigger > TRIGGER_PULLED && g->bRightTrigger > TRIGGER_PULLED;
    pad->toggle |= (b & BUMPERS) == BUMPERS && triggers;
    pad->start |= (b & XINPUT_GAMEPAD_START) != 0;
    pad->back |= (b & XINPUT_GAMEPAD_BACK) != 0;
    pad->a |= (b & XINPUT_GAMEPAD_A) != 0;
    pad->b |= (b & XINPUT_GAMEPAD_B) != 0;
    pad->up |= (b & XINPUT_GAMEPAD_DPAD_UP) || g->sThumbLY > STICK_PUSHED;
    pad->down |= (b & XINPUT_GAMEPAD_DPAD_DOWN) || g->sThumbLY < -STICK_PUSHED;
    pad->left |= (b & XINPUT_GAMEPAD_DPAD_LEFT) || g->sThumbLX < -STICK_PUSHED;
    pad->right |= (b & XINPUT_GAMEPAD_DPAD_RIGHT) || g->sThumbLX > STICK_PUSHED;
}

// Asking for a gamepad that isn't there takes long, so those are asked for less often.
enum { READ_EVERY_MS = 20, LOOK_AGAIN_MS = 1000 };

static Pad read_all(void) {
    Pad pad = {0};
    u64 now = now_ms();
    bool look_for_new = now - xinput.looked_at >= LOOK_AGAIN_MS;
    if (look_for_new) xinput.looked_at = now;
    for (DWORD i = 0; i < COUNT(xinput.connected); i++) {
        if (!xinput.connected[i] && !look_for_new) continue;
        XINPUT_STATE state = {0};
        xinput.connected[i] = xinput.get_state(i, &state) == ERROR_SUCCESS;
        if (xinput.connected[i]) add_buttons(&pad, &state.Gamepad);
    }
    return pad;
}

static bool any_connected(void) {
    for (DWORD i = 0; i < COUNT(xinput.connected); i++)
        if (xinput.connected[i]) return true;
    return false;
}

// This returns more often than `timeout_ms` asks for, so a held direction is never late.
void gamepad_wait(Pad *pad, int timeout_ms) {
    (void)timeout_ms;
    DWORD pause = any_connected() ? READ_EVERY_MS : LOOK_AGAIN_MS;
    if (WaitForSingleObject(xinput.interrupted, pause) == WAIT_TIMEOUT) *pad = read_all();
}

void gamepad_interrupt(void) {
    SetEvent(xinput.interrupted);
}
