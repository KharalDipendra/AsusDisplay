; =============================================================================
; AssemblyDisplay - Common x86-64 MASM Definitions, Win32/D2D1/DWrite Constants
; =============================================================================

; --- Product Lines ---
PL_GAMING       EQU 0
PL_MAINSTREAM   EQU 1
PL_PORTABLE     EQU 2
PL_PROART       EQU 3
PL_UNKNOWN      EQU 4

; --- Feature Kinds ---
KIND_CONTINUOUS EQU 0
KIND_ENUM       EQU 1
KIND_TOGGLE     EQU 2
KIND_ACTION     EQU 3
KIND_INFO       EQU 4

; --- Feature Groups ---
GRP_PICTURE     EQU 0
GRP_COLOR       EQU 1
GRP_HDR         EQU 2
GRP_GAMING      EQU 3
GRP_GAMEPLUS    EQU 4
GRP_OLED        EQU 5
GRP_SPATIAL     EQU 6
GRP_SYSTEM      EQU 7
GRP_PIP         EQU 8
GRP_OSD         EQU 9
GRP_INFO        EQU 10

; --- Pages (matching gui/src/state/page.rs) ---
PAGE_PICTURE    EQU 0
PAGE_COLOR      EQU 1
PAGE_GAMING     EQU 2
PAGE_OLED       EQU 3
PAGE_SPATIAL    EQU 4
PAGE_INPUTS     EQU 5
PAGE_PROART     EQU 6
PAGE_ZENSCREEN  EQU 7
PAGE_SYSTEM     EQU 8
PAGE_PROFILES   EQU 9
PAGE_HOTKEYS    EQU 10
PAGE_LIGHTBAR   EQU 11
PAGE_SETTINGS   EQU 12
PAGE_COUNT      EQU 13

; --- Feature Table Modes ---
TBL_ANY         EQU 0
TBL_NEW         EQU 1
TBL_LEGACY      EQU 2
TBL_OLD_LAYOUT  EQU 3

; --- Feature Flags ---
FF_PACKED       EQU 01h
FF_HIDE_OLED    EQU 02h
FF_FORCE        EQU 04h
FF_GAMING_ONLY  EQU 08h
FF_PROART_ONLY  EQU 10h
FF_NON_DOCK     EQU 20h
FF_DOCK_ONLY    EQU 40h
FF_NON_PROART   EQU 80h

; --- Lock Reasons ---
LOCK_NONE           EQU 0
LOCK_GENERIC        EQU 1
LOCK_CT_NOT_USER    EQU 2
LOCK_NO_HDR_SIGNAL  EQU 3
LOCK_PROXIMITY_OFF  EQU 4

; --- VCP Codes ---
VCP_BRIGHTNESS      EQU 10h
VCP_CONTRAST        EQU 12h
VCP_COLOR_TEMP      EQU 14h
VCP_RED_GAIN        EQU 16h
VCP_GREEN_GAIN      EQU 18h
VCP_BLUE_GAIN       EQU 1Ah
VCP_INPUT_SOURCE    EQU 60h
VCP_VOLUME          EQU 62h
VCP_GAMMA           EQU 72h
VCP_MCU_FIRMWARE    EQU 79h
VCP_SHARPNESS       EQU 87h
VCP_SATURATION      EQU 8Ah
VCP_MUTE            EQU 8Dh
VCP_HUE             EQU 90h
VCP_ORIENTATION     EQU 0AAh
VCP_USAGE_HOURS     EQU 0C0h
VCP_OSD_LANGUAGE    EQU 0CCh
VCP_BATTERY         EQU 0D5h
VCP_POWER_MODE      EQU 0D6h
VCP_PD_IN           EQU 0D8h
VCP_PD_OUT          EQU 0D9h
VCP_MODE            EQU 0DCh
VCP_HDR             EQU 0E2h
VCP_PROART_PRESET   EQU 0E3h
VCP_BLUE_LIGHT      EQU 0E6h
VCP_OSD_OPERATE     EQU 0EBh
VCP_RESET_MODE      EQU 0ECh
VCP_TABLE_VERSION   EQU 0EFh
VCP_OLD_BLUE_LIGHT  EQU 0F0h
VCP_HDR_LEGACY      EQU 0F8h
VCP_SYSTEM_SWITCHES EQU 0FCh
VCP_TOGGLES         EQU 0FDh
VCP_FIRMWARE        EQU 0FFh

PIXEL_CLEANING_BIT  EQU 0010h

; --- App Themes ---
THEME_ROSEPINE      EQU 0
THEME_ROSEPINE_LT   EQU 1
THEME_ROG           EQU 2
THEME_STANDARD      EQU 3
THEME_PROART        EQU 4
THEME_AUTO          EQU 5

; --- Text Rendering Modes ---
TEXT_SMOOTH         EQU 0   ; D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE (2)
TEXT_CLEARTYPE      EQU 1   ; D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE (1)
TEXT_SYSTEM         EQU 2   ; D2D1_TEXT_ANTIALIAS_MODE_DEFAULT   (0)

; --- Icon IDs ---
ICO_LOGO            EQU 0
ICO_SUN             EQU 1
ICO_DROP            EQU 2
ICO_CROSSHAIR       EQU 3
ICO_SHIELD          EQU 4
ICO_GLASSES         EQU 5
ICO_PIP             EQU 6
ICO_KEYBOARD        EQU 7
ICO_MONITOR         EQU 8
ICO_LIGHTBAR        EQU 9
ICO_DIAL            EQU 10
ICO_BATTERY         EQU 11
ICO_LAYERS          EQU 12
ICO_GEAR            EQU 13
ICO_REFRESH         EQU 14
ICO_UNDO            EQU 15
ICO_CHEVRON         EQU 16
ICO_CHECK           EQU 17
ICO_IDENTIFY        EQU 18
ICO_WIN_MIN         EQU 19
ICO_WIN_MAX         EQU 20
ICO_WIN_RESTORE     EQU 21
ICO_WIN_CLOSE       EQU 22

; --- Hit-Test Widget Kinds ---
HIT_NONE            EQU 0
HIT_MONITOR_TAB     EQU 1
HIT_NAV_PAGE        EQU 2
HIT_BTN_IDENTIFY    EQU 3
HIT_BTN_RESCAN      EQU 4
HIT_WIN_MIN         EQU 5
HIT_WIN_MAX         EQU 6
HIT_WIN_CLOSE       EQU 7
HIT_SLIDER          EQU 8
HIT_SWITCH          EQU 9
HIT_SEGMENT         EQU 10
HIT_DROPDOWN        EQU 11
HIT_DROPDOWN_OPT    EQU 12
HIT_ACTION_BTN      EQU 13
HIT_UNDO_BTN        EQU 14
HIT_SWITCH_TO_USER  EQU 15
HIT_COMPARE_BTN     EQU 16
HIT_REVERT_ALL      EQU 17
HIT_KEEP_BASELINE   EQU 18
HIT_TOAST_UNDO      EQU 19
HIT_MODAL_CANCEL    EQU 20
HIT_MODAL_OK        EQU 21
HIT_MODAL_REVERT    EQU 22
HIT_MODAL_BACKDROP  EQU 23
HIT_SETTING_SEG     EQU 24
HIT_SETTING_SW      EQU 25
HIT_SETTING_SLIDER  EQU 26
HIT_SETTING_BTN     EQU 27
HIT_SETTING_DD      EQU 28
HIT_OS_SW           EQU 29
HIT_OS_SEG          EQU 30
HIT_OS_BTN          EQU 31
HIT_OSD_BTN         EQU 32
HIT_PROFILE_INPUT   EQU 33
HIT_PROFILE_SAVE    EQU 34
HIT_PROFILE_APPLY   EQU 35
HIT_PROFILE_DEL     EQU 36
HIT_SCHED_SW        EQU 37
HIT_SCHED_ADD       EQU 38
HIT_SCHED_DEL       EQU 39
HIT_SCHED_DD        EQU 40
HIT_APPSYNC_SW      EQU 41
HIT_APPSYNC_INPUT   EQU 42
HIT_APPSYNC_ADD     EQU 43
HIT_APPSYNC_DEL     EQU 44
HIT_APPSYNC_DD      EQU 45
HIT_HK_SW           EQU 46
HIT_HK_MOD          EQU 47
HIT_HK_KEY_DD       EQU 48
HIT_HK_RESET        EQU 49
HIT_TEXT_INPUT      EQU 50

; --- Custom Window Messages ---
WM_APP              EQU 8000h
WM_APP_WORKER_DONE  EQU 8001h
WM_APP_TRAY         EQU 8002h

; --- Win32 Constants ---
NULL                EQU 0
TRUE                EQU 1
FALSE               EQU 0
INVALID_HANDLE_VAL  EQU -1

WS_OVERLAPPED       EQU 00000000h
WS_POPUP            EQU 80000000h
WS_VISIBLE          EQU 10000000h
WS_MINIMIZEBOX      EQU 00020000h
WS_MAXIMIZEBOX      EQU 00010000h
WS_THICKFRAME       EQU 00040000h
WS_SYSMENU          EQU 00080000h
WS_CAPTION          EQU 00C00000h
WS_CLIPCHILDREN     EQU 02000000h
WS_CLIPSIBLINGS     EQU 04000000h

WS_EX_APPWINDOW     EQU 00040000h
WS_EX_TOPMOST       EQU 00000008h
WS_EX_TRANSPARENT   EQU 00000020h
WS_EX_TOOLWINDOW    EQU 00000080h
WS_EX_LAYERED       EQU 00080000h
WS_EX_NOACTIVATE    EQU 08000000h

CS_VREDRAW          EQU 0001h
CS_HREDRAW          EQU 0002h
CS_DBLCLKS          EQU 0008h

WM_CREATE           EQU 0001h
WM_DESTROY          EQU 0002h
WM_SIZE             EQU 0005h
WM_SETFOCUS         EQU 0007h
WM_KILLFOCUS        EQU 0008h
WM_PAINT            EQU 000Fh
WM_CLOSE            EQU 0010h
WM_QUIT             EQU 0012h
WM_ERASEBKGND       EQU 0014h
WM_SHOWWINDOW       EQU 0018h
WM_SETCURSOR        EQU 0020h
WM_GETMINMAXINFO    EQU 0024h
WM_NCCALCSIZE       EQU 0083h
WM_NCHITTEST        EQU 0084h
WM_KEYDOWN          EQU 0100h
WM_CHAR             EQU 0102h
WM_SYSCOMMAND       EQU 0112h
WM_COMMAND          EQU 0111h
WM_TIMER            EQU 0113h
WM_MOUSEMOVE        EQU 0200h
WM_LBUTTONDOWN      EQU 0201h
WM_LBUTTONUP        EQU 0202h
WM_LBUTTONDBLCLK    EQU 0203h
WM_RBUTTONUP        EQU 0205h
WM_MOUSEWHEEL       EQU 020Ah
WM_MOUSELEAVE       EQU 02A3h
WM_DPICHANGED       EQU 02E0h
WM_HOTKEY           EQU 0312h
WM_PRINT            EQU 0317h
WM_PRINTCLIENT      EQU 0318h
WM_SETTINGCHANGE    EQU 001Ah
WM_DISPLAYCHANGE    EQU 007Eh

HTCLIENT            EQU 1
HTCAPTION           EQU 2
HTLEFT              EQU 10
HTRIGHT             EQU 11
HTTOP               EQU 12
HTTOPLEFT           EQU 13
HTTOPRIGHT          EQU 14
HTBOTTOM            EQU 15
HTBOTTOMLEFT        EQU 16
HTBOTTOMRIGHT       EQU 17

SW_HIDE             EQU 0
SW_SHOWNORMAL       EQU 1
SW_SHOWMINIMIZED    EQU 2
SW_SHOWMAXIMIZED    EQU 3
SW_SHOW             EQU 5
SW_MINIMIZE         EQU 6
SW_RESTORE          EQU 9

SWP_NOSIZE          EQU 0001h
SWP_NOMOVE          EQU 0002h
SWP_NOZORDER        EQU 0004h
SWP_NOACTIVATE      EQU 0010h
SWP_FRAMECHANGED    EQU 0020h
SWP_SHOWWINDOW      EQU 0040h

IDC_ARROW           EQU 32512
IDC_IBEAM           EQU 32513
IDC_HAND            EQU 32649

VK_BACK             EQU 08h
VK_TAB              EQU 09h
VK_RETURN           EQU 0Dh
VK_SHIFT            EQU 10h
VK_CONTROL          EQU 11h
VK_ESCAPE           EQU 1Bh
VK_SPACE            EQU 20h
VK_PRIOR            EQU 21h
VK_NEXT             EQU 22h
VK_END              EQU 23h
VK_HOME             EQU 24h
VK_LEFT             EQU 25h
VK_UP               EQU 26h
VK_RIGHT            EQU 27h
VK_DOWN             EQU 28h
VK_DELETE           EQU 2Eh

MOD_ALT             EQU 0001h
MOD_CONTROL         EQU 0002h
MOD_SHIFT           EQU 0004h
MOD_NOREPEAT        EQU 4000h

PM_NOREMOVE         EQU 0000h
PM_REMOVE           EQU 0001h

; --- Registry Constants ---
HKEY_CURRENT_USER   EQU 80000001h
HKEY_LOCAL_MACHINE  EQU 80000002h
RRF_RT_REG_DWORD    EQU 00000010h
RRF_RT_REG_BINARY   EQU 00000008h
RRF_RT_REG_SZ       EQU 00000002h
KEY_READ            EQU 00020019h
KEY_SET_VALUE       EQU 00000002h
REG_SZ              EQU 1
REG_DWORD           EQU 4

; --- File I/O Constants ---
GENERIC_READ        EQU 80000000h
GENERIC_WRITE       EQU 40000000h
FILE_SHARE_READ     EQU 00000001h
OPEN_EXISTING       EQU 3
CREATE_ALWAYS       EQU 2
FILE_ATTRIBUTE_NORM EQU 00000080h
STD_OUTPUT_HANDLE   EQU -11
STD_ERROR_HANDLE    EQU -12

; --- Shell / Tray / AppBar ---
NIM_ADD             EQU 0
NIM_MODIFY          EQU 1
NIM_DELETE          EQU 2
NIF_MESSAGE         EQU 00000001h
NIF_ICON            EQU 00000002h
NIF_TIP             EQU 00000004h
ABM_GETSTATE        EQU 4
ABM_SETSTATE        EQU 10
ABS_AUTOHIDE        EQU 1
TPM_RIGHTBUTTON     EQU 0002h
TPM_RETURNCMD       EQU 0100h
MF_STRING           EQU 00000000h
MF_SEPARATOR        EQU 00000800h
MF_CHECKED          EQU 00000008h
MF_GRAYED           EQU 00000001h

; --- DisplayConfig Constants ---
QDC_ONLY_ACTIVE_PATHS                   EQU 2
DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE    EQU 1
DISPLAYCONFIG_DEVICE_INFO_GET_TARGET    EQU 2
DISPLAYCONFIG_DEVICE_INFO_GET_ADV_COLOR EQU 9
DISPLAYCONFIG_DEVICE_INFO_SET_ADV_COLOR EQU 10
ENUM_CURRENT_SETTINGS                   EQU -1
DM_DISPLAYORIENTATION                   EQU 00000080h
DM_PELSWIDTH                            EQU 00080000h
DM_PELSHEIGHT                           EQU 00100000h
CDS_UPDATEREGISTRY                      EQU 1
MONITOR_DEFAULTTONEAREST                EQU 2
TH32CS_SNAPPROCESS                      EQU 2

; --- DWM Constants ---
DWMWA_USE_IMMERSIVE_DARK_MODE           EQU 20
DWMWA_WINDOW_CORNER_PREFERENCE          EQU 33
DWMWCP_ROUND                            EQU 2

; --- Direct2D / DirectWrite Vtable Offsets (Verified against Windows SDK 10.0.26100.0) ---
VT_RELEASE                  EQU 010h

; ID2D1Factory
VT_D2DFAC_CREATE_PATH       EQU 050h
VT_D2DFAC_CREATE_HWND_RT    EQU 070h
VT_D2DFAC_CREATE_DC_RT      EQU 080h
VT_DCRT_BIND_DC             EQU 1C8h

; ID2D1HwndRenderTarget
VT_RT_CREATE_SOLID_BRUSH    EQU 040h
VT_RT_DRAW_LINE             EQU 078h
VT_RT_DRAW_RECT             EQU 080h
VT_RT_FILL_RECT             EQU 088h
VT_RT_DRAW_RRECT            EQU 090h
VT_RT_FILL_RRECT            EQU 098h
VT_RT_DRAW_ELLIPSE          EQU 0A0h
VT_RT_FILL_ELLIPSE          EQU 0A8h
VT_RT_DRAW_GEOM             EQU 0B0h
VT_RT_FILL_GEOM             EQU 0B8h
VT_RT_DRAW_TEXT             EQU 0D8h
VT_RT_SET_TRANSFORM         EQU 0F0h
VT_RT_SET_AA_MODE           EQU 100h
VT_RT_SET_TEXT_AA_MODE      EQU 110h
VT_RT_PUSH_CLIP             EQU 168h
VT_RT_POP_CLIP              EQU 170h
VT_RT_CLEAR                 EQU 178h
VT_RT_BEGIN_DRAW            EQU 180h
VT_RT_END_DRAW              EQU 188h
VT_RT_SET_DPI               EQU 198h
VT_RT_RESIZE                EQU 1D0h

; ID2D1SolidColorBrush
VT_BRUSH_SET_COLOR          EQU 040h

; IDWriteFactory
VT_DWFAC_CREATE_TEXT_FMT    EQU 078h
VT_DWFAC_CREATE_TEXT_LAYOUT EQU 090h

; IDWriteTextFormat
VT_TF_SET_TEXT_ALIGN        EQU 018h
VT_TF_SET_PARA_ALIGN        EQU 020h
VT_TF_SET_WORD_WRAP         EQU 028h
VT_TF_SET_TRIMMING          EQU 048h

; IDWriteTextLayout
VT_TL_GET_METRICS           EQU 1E0h

; Direct2D/DWrite enum values
D2D1_FACTORY_TYPE_SINGLE    EQU 0
D2D1_AA_PER_PRIMITIVE       EQU 0
D2D1_AA_ALIASED             EQU 1
D2D1_TEXT_AA_DEFAULT        EQU 0
D2D1_TEXT_AA_CLEARTYPE      EQU 1
D2D1_TEXT_AA_GRAYSCALE      EQU 2
DWRITE_FACTORY_TYPE_SHARED  EQU 0
DWRITE_FONT_WEIGHT_REGULAR  EQU 400
DWRITE_FONT_WEIGHT_MEDIUM   EQU 500
DWRITE_FONT_WEIGHT_SEMIBOLD EQU 600
DWRITE_FONT_WEIGHT_BOLD     EQU 700
DWRITE_FONT_STYLE_NORMAL    EQU 0
DWRITE_FONT_STRETCH_NORMAL  EQU 5
DWRITE_TEXT_ALIGN_LEADING   EQU 0
DWRITE_TEXT_ALIGN_TRAILING  EQU 1
DWRITE_TEXT_ALIGN_CENTER    EQU 2
DWRITE_PARA_ALIGN_NEAR      EQU 0
DWRITE_PARA_ALIGN_FAR       EQU 1
DWRITE_PARA_ALIGN_CENTER    EQU 2
DWRITE_WORD_WRAP_WRAP       EQU 0
DWRITE_WORD_WRAP_NO_WRAP    EQU 1

; =============================================================================
; Core Data Structures
; =============================================================================

CHOICE_DEF STRUCT 8
    ch_raw      DWORD ?
    ch_pad      DWORD ?
    ch_name     QWORD ?
    ch_label    QWORD ?
CHOICE_DEF ENDS

FEATURE_DEF STRUCT 8
    fdef_key        QWORD ?     ; +0
    fdef_label      QWORD ?     ; +8
    fdef_group      DWORD ?     ; +16
    fdef_code       BYTE  ?     ; +20
    fdef_kind       BYTE  ?     ; +21
    fdef_table      BYTE  ?     ; +22
    fdef_flags      BYTE  ?     ; +23
    fdef_mask       WORD  ?     ; +24
    fdef_bit        WORD  ?     ; +26
    fdef_need_cnt   BYTE  ?     ; +28
    fdef_avoid_cnt  BYTE  ?     ; +29
    fdef_choice_cnt WORD  ?     ; +30
    fdef_choices    QWORD ?     ; +32
    fdef_note       QWORD ?     ; +40
    fdef_need       WORD  4 DUP(?) ; +48
    fdef_avoid      WORD  2 DUP(?) ; +56
    fdef_line_mask  DWORD ?     ; +60
    fdef_page       BYTE  ?     ; +64
    fdef_section    BYTE  ?     ; +65
    fdef_pad        WORD  ?     ; +66
    fdef_key_hash   DWORD ?     ; +68
    fdef_pad2       QWORD ?     ; +72 -> sizeof = 80
FEATURE_DEF ENDS

EDID_DATA STRUCT 8
    edid_valid      DWORD ?     ; +0
    edid_mfg        BYTE  4 DUP(?)  ; +4
    edid_name       BYTE  64 DUP(?) ; +8
    edid_serial     BYTE  56 DUP(?) ; +72 -> sizeof = 128
EDID_DATA ENDS

CAPS_DATA STRUCT 8
    caps_present    QWORD 4 DUP(?)    ; +0    (32 bytes: 256-bit presence mask)
    caps_ranges     DWORD 256 DUP(?)  ; +32   (1024 bytes: low16=start, hi16=len)
    caps_pool       WORD  512 DUP(?)  ; +1056 (1024 bytes)
    caps_pool_len   DWORD ?           ; +2080
    caps_valid      DWORD ?           ; +2084
    caps_raw        BYTE  4056 DUP(?) ; +2088 -> sizeof = 6144
CAPS_DATA ENDS

LIVE_FEAT STRUCT 8
    lf_def          QWORD ?           ; +0
    lf_current      WORD  ?           ; +8
    lf_max          WORD  ?           ; +10
    lf_raw_cur      WORD  ?           ; +12
    lf_raw_max      WORD  ?           ; +14
    lf_on           BYTE  ?           ; +16
    lf_supported    BYTE  ?           ; +17
    lf_locked       BYTE  ?           ; +18
    lf_pending      BYTE  ?           ; +19
    lf_has_base     BYTE  ?           ; +20
    lf_changed      BYTE  ?           ; +21
    lf_base_on      BYTE  ?           ; +22
    lf_choice_idx   SBYTE ?           ; +23
    lf_base_cur     WORD  ?           ; +24
    lf_base_raw     WORD  ?           ; +26
    lf_avail_cnt    WORD  ?           ; +28
    lf_scale        WORD  ?           ; +30
    lf_avail_idx    BYTE  40 DUP(?)   ; +32
    lf_text         BYTE  56 DUP(?)   ; +72 -> sizeof = 128
LIVE_FEAT ENDS

MAX_MONITORS        EQU 8
MAX_MON_FEATS       EQU 72

MONITOR_REC STRUCT 8
    mon_hphys           QWORD ?               ; +0
    mon_hmon            QWORD ?               ; +8
    mon_last_qpc        QWORD ?               ; +16
    mon_id              BYTE  64 DUP(?)       ; +24
    mon_model           BYTE  64 DUP(?)       ; +88
    mon_serial          BYTE  64 DUP(?)       ; +152
    mon_conn            BYTE  32 DUP(?)       ; +216
    mon_edid            EDID_DATA <>          ; +248 (128)
    mon_caps            CAPS_DATA <>          ; +376 (6144)
    mon_line            DWORD ?               ; +6520
    mon_is_oled         BYTE  ?               ; +6524
    mon_is_dock         BYTE  ?               ; +6525
    mon_is_self_cal     BYTE  ?               ; +6526
    mon_is_asus         BYTE  ?               ; +6527
    mon_new_table       BYTE  ?               ; +6528
    mon_old_layout      BYTE  ?               ; +6529
    mon_loaded          BYTE  ?               ; +6530
    mon_failed          BYTE  ?               ; +6531
    mon_comparing       BYTE  ?               ; +6532
    mon_usage_unit      BYTE  ?               ; +6533
    mon_reloading_mode  BYTE  ?               ; +6534
    mon_pad0            BYTE  ?               ; +6535
    mon_ver_cur         WORD  ?               ; +6536
    mon_ver_max         WORD  ?               ; +6538
    mon_fw_raw          WORD  ?               ; +6540
    mon_mcu_raw         WORD  ?               ; +6542
    mon_os_x            SDWORD ?              ; +6544
    mon_os_y            SDWORD ?              ; +6548
    mon_os_w            SDWORD ?              ; +6552
    mon_os_h            SDWORD ?              ; +6556
    mon_work_x          SDWORD ?              ; +6560
    mon_work_y          SDWORD ?              ; +6564
    mon_work_w          SDWORD ?              ; +6568
    mon_work_h          SDWORD ?              ; +6572
    mon_os_hz           DWORD ?               ; +6576
    mon_os_rot          DWORD ?               ; +6580
    mon_os_hdr_sup      BYTE  ?               ; +6584
    mon_os_hdr_on       BYTE  ?               ; +6585
    mon_os_primary      BYTE  ?               ; +6586
    mon_os_valid        BYTE  ?               ; +6587
    mon_feat_cnt        DWORD ?               ; +6588
    mon_adapter_lo      DWORD ?               ; +6592
    mon_adapter_hi      SDWORD ?              ; +6596
    mon_target_id       DWORD ?               ; +6600
    mon_pad1            DWORD ?               ; +6604
    mon_shadow_ok       BYTE  256 DUP(?)      ; +6608
    mon_shadow_cur      WORD  256 DUP(?)      ; +6864
    mon_shadow_max      WORD  256 DUP(?)      ; +7376
    mon_base_ok         BYTE  256 DUP(?)      ; +7888
    mon_base_val        WORD  256 DUP(?)      ; +8144
    mon_cmp_ok          BYTE  256 DUP(?)      ; +8656
    mon_cmp_val         WORD  256 DUP(?)      ; +8912
    mon_feats           LIVE_FEAT MAX_MON_FEATS DUP(<>) ; +9424 (9216 bytes)
    mon_feat_ht         BYTE  256 DUP(?)                ; +18640 (O(1) FNV-1a lookup: feat_idx+1)
MONITOR_REC ENDS

; --- Theme Palette (17 colors: 0x00RRGGBB or 0xAARRGGBB for soft/hover) ---
THEME_PALETTE STRUCT 4
    pal_base            DWORD ?     ; +0
    pal_surface         DWORD ?     ; +4
    pal_overlay         DWORD ?     ; +8
    pal_hover           DWORD ?     ; +12
    pal_border_subtle   DWORD ?     ; +16
    pal_border_ctrl     DWORD ?     ; +20
    pal_text            DWORD ?     ; +24
    pal_subtle          DWORD ?     ; +28
    pal_muted           DWORD ?     ; +32
    pal_accent          DWORD ?     ; +36
    pal_accent_soft     DWORD ?     ; +40 (alpha in high byte)
    pal_accent_hover    DWORD ?     ; +44 (alpha in high byte)
    pal_foam            DWORD ?     ; +48
    pal_gold            DWORD ?     ; +52
    pal_love            DWORD ?     ; +56
    pal_love_soft       DWORD ?     ; +60 (alpha in high byte)
    pal_love_hover      DWORD ?     ; +64 (alpha in high byte)
    pal_backdrop        DWORD ?     ; +68 (alpha in high byte)
THEME_PALETTE ENDS

; --- Hit Region (recorded during layout/render for O(N) precise mouse hit-testing) ---
MAX_HIT_REGIONS EQU 512

HIT_REGION STRUCT 4
    hr_x        REAL4 ?     ; +0
    hr_y        REAL4 ?     ; +4
    hr_w        REAL4 ?     ; +8
    hr_h        REAL4 ?     ; +12
    hr_kind     DWORD ?     ; +16
    hr_id       DWORD ?     ; +20 (feature idx / page / monitor idx / etc.)
    hr_sub      DWORD ?     ; +24 (choice idx / segment idx / extra param)
    hr_flags    DWORD ?     ; +28 (bit0=disabled, bit1=overlay_layer)
HIT_REGION ENDS

; --- AppSync / Schedule / Profiles / Hotkeys Structs ---
MAX_PROFILES        EQU 24
MAX_SCHED_ENTRIES   EQU 24
MAX_APPSYNC_RULES   EQU 32
MAX_HOTKEYS         EQU 21

PROFILE_ENTRY STRUCT 8
    prof_name       BYTE  64 DUP(?)
    prof_model      BYTE  64 DUP(?)
    prof_cnt        DWORD ?
    prof_pad        DWORD ?
    prof_codes      BYTE  48 DUP(?)
    prof_vals       WORD  48 DUP(?)
PROFILE_ENTRY ENDS

SCHED_ENTRY STRUCT 4
    se_hour         BYTE  ?
    se_min          BYTE  ?
    se_enabled      BYTE  ?
    se_has_bright   BYTE  ?
    se_bright       WORD  ?
    se_has_prof     BYTE  ?
    se_pad          BYTE  ?
    se_prof         BYTE  56 DUP(?)
SCHED_ENTRY ENDS

APPSYNC_RULE STRUCT 8
    ar_name         BYTE  48 DUP(?)
    ar_proc         BYTE  64 DUP(?)
    ar_mask         QWORD ?
    ar_mode         WORD  ?
    ar_has_mode     BYTE  ?
    ar_has_prof     BYTE  ?
    ar_enabled      BYTE  ?
    ar_pad          BYTE  3 DUP(?)
    ar_prof         BYTE  48 DUP(?)
APPSYNC_RULE ENDS

HOTKEY_BINDING STRUCT 4
    hk_action       DWORD ?     ; 0..20
    hk_enabled      BYTE  ?
    hk_ctrl         BYTE  ?
    hk_alt          BYTE  ?
    hk_shift        BYTE  ?
    hk_vk           DWORD ?     ; Win32 VK code
    hk_key_idx      DWORD ?     ; index into HK_KEY_CHOICES (0..25)
HOTKEY_BINDING ENDS

; --- GUI Settings ---
GUI_SETTINGS STRUCT 8
    set_theme           DWORD ?     ; 0..5
    set_text_mode       DWORD ?     ; 0..2
    set_lang            DWORD ?     ; 0..11
    set_sync_osd_lang   BYTE  ?
    set_autostart       BYTE  ?
    set_sync_bright     BYTE  ?
    set_mode_sync       BYTE  ?
    set_auto_rotate     BYTE  ?
    set_target_mode     BYTE  ?
    set_hk_enabled      BYTE  ?
    set_hk_cursor       BYTE  ?
    set_hk_ez_nav       BYTE  ?
    set_hk_gamepad      BYTE  ?
    set_sched_enabled   BYTE  ?
    set_appsync_enabled BYTE  ?
    set_appsync_on_mon  BYTE  ?
    set_export_dwc      BYTE  ?
    set_auto_updates    BYTE  ?
    set_pad0            BYTE  ?
    set_idle_mins       WORD  ?
    set_idle_level      WORD  ?
    set_appsync_poll_ms DWORD ?
    set_sleep_mult_x10  DWORD ?     ; 10=1.0x, 15=1.5x, 20=2.0x, 30=3.0x
    set_os_sys_light    BYTE  ?
    set_os_app_light    BYTE  ?
    set_taskbar_hide    BYTE  ?
    set_pad1            BYTE  ?
GUI_SETTINGS ENDS

; --- Worker Command Queue Entry ---
WCMD_NONE           EQU 0
WCMD_DISCOVER       EQU 1
WCMD_LOAD           EQU 2
WCMD_WRITE          EQU 3
WCMD_COMPARE_HOLD   EQU 4
WCMD_COMMIT_BASE    EQU 5
WCMD_REVERT_BASE    EQU 6
WCMD_REVERT_QUIT    EQU 7
WCMD_OS_HDR         EQU 8
WCMD_OS_ROTATE      EQU 9
WCMD_OS_TASKBAR     EQU 10
WCMD_OS_THEME       EQU 11
WCMD_OS_REFRESH     EQU 12
WCMD_PROF_SAVE      EQU 13
WCMD_PROF_APPLY     EQU 14
WCMD_PROF_DELETE    EQU 15
WCMD_REPORT         EQU 16
WCMD_HOTKEY         EQU 17
WCMD_SHUTDOWN       EQU 18

MAX_WCMDS           EQU 64

WORKER_CMD STRUCT 8
    wc_kind         DWORD ?
    wc_mon          DWORD ?
    wc_param1       DWORD ?     ; feat_idx or vcp_val or degrees or action
    wc_param2       DWORD ?     ; force or enable or delta
    wc_text         BYTE  64 DUP(?)
WORKER_CMD ENDS

; --- D2D1 Structs ---
D2D1_RECT_F STRUCT 4
    rc_l    REAL4 ?
    rc_t    REAL4 ?
    rc_r    REAL4 ?
    rc_b    REAL4 ?
D2D1_RECT_F ENDS

D2D1_ROUNDED_RECT STRUCT 4
    rrc_l   REAL4 ?
    rrc_t   REAL4 ?
    rrc_r   REAL4 ?
    rrc_b   REAL4 ?
    rrc_rx  REAL4 ?
    rrc_ry  REAL4 ?
D2D1_ROUNDED_RECT ENDS

D2D1_ELLIPSE STRUCT 4
    el_x    REAL4 ?
    el_y    REAL4 ?
    el_rx   REAL4 ?
    el_ry   REAL4 ?
D2D1_ELLIPSE ENDS

D2D1_COLOR_F STRUCT 4
    cf_r    REAL4 ?
    cf_g    REAL4 ?
    cf_b    REAL4 ?
    cf_a    REAL4 ?
D2D1_COLOR_F ENDS

D2D1_MATRIX_3X2_F STRUCT 4
    m11     REAL4 ?
    m12     REAL4 ?
    m21     REAL4 ?
    m22     REAL4 ?
    m_dx    REAL4 ?
    m_dy    REAL4 ?
D2D1_MATRIX_3X2_F ENDS

; --- Helper Macro for COM Vtable Calls ---
; Usage: call QWORD PTR [rax + VT_OFFSET] after loading rcx = obj, rax = [rcx]
