; =============================================================================
; AssemblyDisplay - Complete Direct2D UI Layout, Widgets & All Pages
; Pixel-accurate parity with AsusDisplay GPUI interface (Rosé Pine & all themes)
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN GetTickCount64:PROC
EXTERN IsZoomed:PROC

EXTERN g_monitors:BYTE
EXTERN g_monitor_count:DWORD
EXTERN g_active_mon:DWORD
EXTERN g_active_page:DWORD
EXTERN g_visible_pages:DWORD
EXTERN g_scanning:DWORD
EXTERN g_settings:GUI_SETTINGS
EXTERN g_profiles:BYTE
EXTERN g_profile_cnt:DWORD
EXTERN g_sched_entries:BYTE
EXTERN g_sched_cnt:DWORD
EXTERN g_appsync_rules:BYTE
EXTERN g_appsync_cnt:DWORD
EXTERN g_hotkeys:BYTE
EXTERN g_hk_labels:QWORD
EXTERN g_hk_key_names:QWORD
EXTERN g_toast_msg:BYTE
EXTERN g_toast_err:DWORD
EXTERN g_toast_until:QWORD
EXTERN g_os_sys_light:BYTE
EXTERN g_os_app_light:BYTE
EXTERN g_os_taskbar_hide:BYTE
EXTERN g_main_hwnd:QWORD

EXTERN g_theme_labels:QWORD
EXTERN g_text_labels:QWORD
EXTERN g_lang_labels:QWORD
EXTERN g_page_icons:BYTE
EXTERN g_page_scopes:BYTE
EXTERN theme_get_palette:PROC
EXTERN theme_page_label:PROC
EXTERN monitor_count_changes:PROC

EXTERN g_win_w:REAL4
EXTERN g_win_h:REAL4
EXTERN g_tf_title:QWORD
EXTERN g_tf_body_med:QWORD
EXTERN g_tf_body_reg:QWORD
EXTERN g_tf_num_med:QWORD
EXTERN g_tf_num_reg:QWORD
EXTERN g_tf_num_ctr:QWORD
EXTERN g_tf_num_rgt:QWORD
EXTERN g_tf_meta:QWORD
EXTERN g_tf_section:QWORD
EXTERN g_tf_modal_hdr:QWORD
EXTERN g_tf_modal_body:QWORD

EXTERN d2d_begin_frame:PROC
EXTERN d2d_end_frame:PROC
EXTERN d2d_fill_rect:PROC
EXTERN d2d_fill_rrect:PROC
EXTERN d2d_stroke_rrect:PROC
EXTERN d2d_fill_circle:PROC
EXTERN d2d_stroke_circle:PROC
EXTERN d2d_draw_line:PROC
EXTERN d2d_draw_text:PROC
EXTERN d2d_measure_text_w:PROC
EXTERN d2d_push_clip:PROC
EXTERN d2d_pop_clip:PROC
EXTERN d2d_draw_icon:PROC
EXTERN ui_push_hit:PROC
EXTERN ui_is_hovered:PROC

EXTERN asm_strlen:PROC
EXTERN asm_strcpy:PROC
EXTERN asm_strcat:PROC
EXTERN asm_u32_to_str:PROC
EXTERN asm_streq_ci:PROC

.const
    ALIGN 4
    ; Layout & Token Constants (exact match to gui/src/theme/tokens.rs & shell.rs)
    f_0             REAL4 0.0
    f_0_5           REAL4 0.5
    f_1             REAL4 1.0
    f_1_5           REAL4 1.5
    f_2             REAL4 2.0
    f_3             REAL4 3.0
    f_3_5           REAL4 3.5
    f_4             REAL4 4.0
    f_5             REAL4 5.0
    f_6             REAL4 6.0
    f_7             REAL4 7.0
    f_8             REAL4 8.0
    f_10            REAL4 10.0
    f_11            REAL4 11.0
    f_12            REAL4 12.0
    f_14            REAL4 14.0
    f_16            REAL4 16.0
    f_18            REAL4 18.0
    f_20            REAL4 20.0
    f_22            REAL4 22.0
    f_24            REAL4 24.0
    f_26            REAL4 26.0
    f_28            REAL4 28.0
    f_30            REAL4 30.0
    f_32            REAL4 32.0
    f_36            REAL4 36.0
    f_40            REAL4 40.0
    f_44            REAL4 44.0
    f_46            REAL4 46.0
    f_48            REAL4 48.0
    f_56            REAL4 56.0
    f_58            REAL4 58.0
    f_64            REAL4 64.0
    f_68            REAL4 68.0
    f_78            REAL4 78.0
    f_80            REAL4 80.0
    f_84            REAL4 84.0
    f_96            REAL4 96.0
    f_110           REAL4 110.0
    f_130           REAL4 130.0
    f_138           REAL4 138.0
    f_188           REAL4 188.0
    f_200           REAL4 200.0
    f_208           REAL4 208.0
    f_220           REAL4 220.0
    f_232           REAL4 232.0
    f_300           REAL4 300.0
    f_320           REAL4 320.0
    f_420           REAL4 420.0
    f_440           REAL4 440.0
    f_860           REAL4 860.0

    COL_CLOSE_RED   EQU 00C42B1Ch
    COL_WHITE       EQU 00FFFFFFh

    ; Static UI Strings
    s_app_name      DB "AsusDisplay", 0
    s_identify      DB "Identify", 0
    s_rescan        DB "Rescan", 0
    s_scanning      DB "Scanning...", 0
    s_active_mon    DB "ACTIVE MONITOR", 0
    s_app_hdr       DB "APP", 0
    s_oled_tag      DB "OLED", 0
    s_proart_tag    DB "ProArt", 0
    s_dash          DB 0E2h, 80h, 93h, 0    ; en-dash "–"
    s_select        DB "Select...", 0
    s_no_hdr_sig    DB "No HDR signal", 0

    ; Section Headers (Uppercase)
    s_sec_quick     DB "QUICK PICTURE", 0
    s_sec_tuning    DB "IMAGE TUNING", 0
    s_sec_hdr       DB "HDR", 0
    s_sec_cmp       DB "COMPARE & SYNC", 0
    s_sec_color     DB "COLOR", 0
    s_sec_gaming    DB "GAMING", 0
    s_sec_gp        DB "GAMEPLUS", 0
    s_sec_oled_top  DB "PANEL USAGE & TARGET MODE", 0
    s_sec_prot      DB "PROTECTION", 0
    s_sec_maint     DB "PANEL MAINTENANCE", 0
    s_sec_input     DB "INPUT", 0
    s_sec_pip       DB "PICTURE IN PICTURE", 0
    s_sec_system    DB "SYSTEM", 0
    s_sec_osd       DB "ON-SCREEN MENU", 0
    s_sec_osd_rem   DB "ON-SCREEN MENU REMOTE", 0
    s_sec_dev_info  DB "DEVICE INFO", 0
    s_sec_os_int    DB "OS INTEGRATION & ROTATION", 0
    s_sec_prof      DB "SAVED PROFILES", 0
    s_sec_sched     DB "DAY / NIGHT SCHEDULE", 0
    s_sec_appsync   DB "AUTOMATIC PICTURE MODE", 0
    s_sec_hk_gen    DB "HOTKEYS & EZ OSD", 0
    s_sec_hk_bind   DB "ACTION BINDINGS", 0
    s_sec_set_app   DB "APPEARANCE & LANGUAGE", 0
    s_sec_set_beh   DB "BEHAVIOR & POWER", 0
    s_sec_set_adv   DB "ADVANCED & DIAGNOSTICS", 0

    ; Row labels & hints
    s_os_hdr        DB "OS HDR", 0
    s_os_hdr_h      DB "Toggles Windows HDR output for this display.", 0
    s_os_hdr_no     DB "OS reports HDR unsupported on this output.", 0
    s_hdr_nosig_h   DB "Enable OS HDR or send an HDR signal to select an HDR mode.", 0
    s_cmp_lbl       DB "Before / After Compare", 0
    s_cmp_hint      DB "Temporarily preview your saved baseline, or flip back to compare edits.", 0
    s_cmp_prev      DB "Preview Saved", 0
    s_cmp_rest      DB "Restore Edited", 0
    s_msync_lbl     DB "Same-model Mode Sync", 0
    s_msync_hint    DB "Replicates Picture/Color changes across connected monitors of the same model.", 0
    s_usage_lbl     DB "Panel usage time", 0
    s_usage_hint    DB "Reported directly by the monitor.", 0
    s_tm_lbl        DB "OLED Target Mode", 0
    s_tm_hint       DB "Dims everything behind your active window to reduce OLED wear.", 0
    s_run_pclean    DB "Run Pixel Cleaning...", 0
    s_lock_mode_pfx DB "Not available in ", 0
    s_lock_mode_sfx DB " mode", 0
    s_lock_gen      DB "Not available in current mode", 0
    s_lock_ct       DB "Set Color Temperature to User to adjust RGB gains.", 0
    s_lock_prox     DB "Turn on Proximity Sensor Distance first.", 0
    s_sw_user       DB "Switch to User", 0
    s_up_arr        DB 0E2h, 86h, 91h, 0    ; ↑
    s_dn_arr        DB 0E2h, 86h, 93h, 0    ; ↓
    s_lt_arr        DB 0E2h, 86h, 90h, 0    ; ←
    s_rt_arr        DB 0E2h, 86h, 92h, 0    ; →

    ; OSD Remote & Device Info & OS Integration
    s_osd_menu_row  DB "Menu", 0
    s_osd_menu_h    DB "Open or dismiss the monitor's own OSD menu.", 0
    s_osd_nav_row   DB "Navigation", 0
    s_osd_nav_h     DB "Move through the OSD without reaching behind the monitor.", 0
    s_btn_menu      DB "Menu", 0
    s_btn_back      DB "Back", 0
    s_btn_close     DB "Close", 0
    s_btn_up        DB "Up", 0
    s_btn_down      DB "Down", 0
    s_btn_left      DB "Left", 0
    s_btn_right     DB "Right", 0
    s_btn_enter     DB "Enter", 0
    s_res_lbl       DB "Resolution & Refresh", 0
    s_ser_pfx       DB "Serial: ", 0
    s_orient_lbl    DB "Display Orientation", 0
    s_orient_h      DB "Manually rotate the active monitor via OS display settings.", 0
    s_tb_lbl        DB "Windows Taskbar Auto-Hide", 0
    s_tb_h          DB "Reduces static taskbar burn-in risk on OLED monitors.", 0
    s_osth_lbl      DB "OS Light / Dark Theme", 0
    s_osth_h        DB "Toggles Windows Personalize light or dark mode.", 0
    s_sys_lt        DB "System: Light", 0
    s_sys_dk        DB "System: Dark", 0
    s_app_lt        DB "Apps: Light", 0
    s_app_dk        DB "Apps: Dark", 0
    s_refresh       DB "Refresh", 0

    s_rot_0         DB "0", 0C2h, 0B0h, 0
    s_rot_90        DB "90", 0C2h, 0B0h, 0
    s_rot_180       DB "180", 0C2h, 0B0h, 0
    s_rot_270       DB "270", 0C2h, 0B0h, 0
    g_rot_labels    DQ s_rot_0, s_rot_90, s_rot_180, s_rot_270

    ; Settings Strings
    s_set_theme     DB "App Theme", 0
    s_set_theme_h   DB "Auto matches ROG, ProArt, or Standard to the active monitor.", 0
    s_set_text      DB "Text Rendering", 0
    s_set_text_h    DB "Smooth avoids color fringing on OLED and dark themes; ClearType uses LCD subpixels.", 0
    s_set_lang      DB "Language", 0
    s_set_lang_h    DB "UI display language across navigation and settings.", 0
    s_set_osdl      DB "Sync Monitor OSD Language", 0
    s_set_osdl_h    DB "Updates the monitor's own OSD menu language when changing app language.", 0
    s_set_auto      DB "Launch at login", 0
    s_set_auto_h    DB "Starts AsusDisplay in the system tray when you sign in.", 0
    s_set_syncb     DB "Sync brightness across monitors", 0
    s_set_syncb_h   DB "Adjusts all monitors together while keeping each monitor's brightness offset.", 0
    s_set_idle      DB "Idle dimming (OLED)", 0
    s_set_idle_h    DB "Dims screens when away without triggering display sleep, then restores on input.", 0
    s_set_idlel     DB "Idle dim target brightness", 0
    s_set_idlel_off DB "Enable idle dimming above to adjust target brightness.", 0
    s_set_idlel_on  DB "Brightness level applied while idle.", 0
    s_set_poll      DB "AppSync poll interval", 0
    s_set_poll_h    DB "How often AsusDisplay checks which app is in front.", 0
    s_set_mult      DB "DDC/CI timing", 0
    s_set_mult_h    DB "Raise this if your monitor occasionally drops reads or writes.", 0
    s_set_rep       DB "Support report", 0
    s_set_rep_h     DB "Copies this monitor's details so you can paste them into a bug report.", 0
    s_btn_report    DB "Copy report", 0
    s_set_ver       DB "AsusDisplay 1.2.1 (x86-64 Assembly)", 0
    s_set_ver_h     DB "Pure x86-64 MASM + Direct2D/DirectWrite + DXVA2. Zero CRT.", 0
    s_btn_github    DB "Open GitHub", 0
    s_set_quit      DB "Quit AsusDisplay", 0
    s_set_quit_h    DB "Closing the window keeps it running in the tray. This stops it.", 0
    s_btn_quit      DB "Quit", 0

    s_id_0          DB "Off", 0
    s_id_5          DB "5m", 0
    s_id_10         DB "10m", 0
    s_id_15         DB "15m", 0
    s_id_30         DB "30m", 0
    g_idle_labels   DQ s_id_0, s_id_5, s_id_10, s_id_15, s_id_30

    s_pl_1          DB "1s", 0
    s_pl_2          DB "2s", 0
    s_pl_3          DB "3s", 0
    s_pl_5          DB "5s", 0
    g_poll_labels   DQ s_pl_1, s_pl_2, s_pl_3, s_pl_5

    s_tm_1          DB "1x", 0
    s_tm_15         DB "1.5x", 0
    s_tm_2          DB "2x", 0
    s_tm_3          DB "3x", 0
    g_mult_labels   DQ s_tm_1, s_tm_15, s_tm_2, s_tm_3

    ; Profiles & HotKeys Strings
    s_prof_ph       DB "Profile name, e.g. Night", 0
    s_prof_save     DB "Save current settings", 0
    s_prof_apply    DB "Apply", 0
    s_prof_del      DB "Delete", 0
    s_prof_saved    DB "Saved from ", 0
    s_prof_dwc      DB "Export in DisplayWidget Center format", 0
    s_prof_dwc_h    DB "Exports JSON compatible with official ASUS DisplayWidget Center.", 0
    s_sched_on      DB "Run brightness & profile schedule", 0
    s_sched_h       DB "Automatically change brightness or apply a profile at set times of day.", 0
    s_appsync_on    DB "Switch picture mode for apps", 0
    s_appsync_h     DB "When an app below is running, the monitor switches to its mode or profile.", 0
    s_appsync_mon   DB "Only trigger on active monitor", 0
    s_appsync_mon_h DB "Only switch when the app is in the foreground on that monitor.", 0

    s_hk_en         DB "Enable global hotkeys", 0
    s_hk_en_h       DB "Trigger monitor actions and OSD navigation from anywhere using global keyboard shortcuts.", 0
    s_hk_cur        DB "Target monitor under mouse cursor", 0
    s_hk_cur_h      DB "Controls whichever monitor your mouse cursor is currently on.", 0
    s_hk_ez         DB "EZ OSD keyboard navigation", 0
    s_hk_ez_h       DB "When OSD is opened with the EZ OSD hotkey, Ctrl + Arrows / Enter / Backspace drives the menu.", 0
    s_hk_gp         DB "Gamepad EZ OSD control", 0
    s_hk_gp_h       DB "Press LB+RB+LT+RT on a controller, START to open OSD, and D-pad/A/B to navigate.", 0
    s_hk_rst        DB "Reset keybindings", 0
    s_hk_rst_h      DB "Restores all shortcut combinations to their factory defaults.", 0
    s_btn_rst_def   DB "Reset Defaults", 0
    s_ctrl          DB "Ctrl", 0
    s_alt           DB "Alt", 0
    s_shift         DB "Shift", 0

    ; Placeholder, Footer & Modal strings
    s_ph_scan_t     DB "Looking for monitors...", 0
    s_ph_scan_b     DB "This takes a few seconds.", 0
    s_ph_none_t     DB "No monitors found", 0
    s_ph_none_b     DB "Make sure DDC/CI is turned on in your monitor's menu, then rescan.", 0
    s_ph_load_t     DB "Reading settings from monitor...", 0
    s_ph_load_b     DB "This takes a few seconds the first time.", 0
    s_ph_fail_t     DB "Can't reach monitor", 0
    s_ph_fail_b     DB "Check DDC/CI in the monitor menu, then rescan.", 0
    s_ft_1chg       DB "1 changed setting", 0
    s_ft_nchg       DB " changed settings", 0
    s_ft_sub        DB "Applied live - keep as your new baseline or revert.", 0
    s_ft_cmp_t      DB "Previewing saved baseline", 0
    s_ft_cmp_b      DB "Your edits are paused while comparing.", 0
    s_btn_rev_all   DB "Revert all", 0
    s_btn_keep      DB "Keep", 0
    s_btn_cancel    DB "Cancel", 0
    s_quit_t        DB "Keep monitor changes?", 0
    s_quit_b        DB "Your monitor already has these changes applied. Keep them or revert before quitting?", 0
    s_quit_rev      DB "Revert & Quit", 0
    s_quit_keep     DB "Keep & Quit", 0
    s_reloading     DB "Updating controls...", 0
    s_pct_sfx       DB "%", 0
    s_x_sep         DB "x", 0
    s_at_sep        DB " @ ", 0
    s_hz_sep        DB "Hz (", 0
    s_deg_end       DB 0C2h, 0B0h, ")", 0

.data?
    ALIGN 16
    PUBLIC g_scroll_y
    PUBLIC g_content_h
    PUBLIC g_drag_x_min
    PUBLIC g_drag_x_max
    PUBLIC g_open_dd_kind
    PUBLIC g_open_dd_id
    PUBLIC g_dd_rect
    PUBLIC g_confirm_open
    PUBLIC g_confirm_feat
    PUBLIC g_confirm_val
    PUBLIC g_confirm_title
    PUBLIC g_confirm_body
    PUBLIC g_confirm_ok_lbl
    PUBLIC g_quit_prompt
    PUBLIC g_prof_input
    PUBLIC g_prof_input_len
    PUBLIC g_input_focused

    g_scroll_y          REAL4 ?
    g_content_h         REAL4 ?
    g_drag_x_min        REAL4 ?
    g_drag_x_max        REAL4 ?

    ; Open dropdown popup state (0 = none)
    g_open_dd_kind      DWORD ?     ; HIT_DROPDOWN or HIT_SETTING_DD or HIT_HK_KEY_DD
    g_open_dd_id        DWORD ?
    g_dd_rect           D2D1_RECT_F <> ; anchor rect (x, y_below, w, h)

    ; Confirm modal state
    g_confirm_open      DWORD ?
    g_confirm_feat      DWORD ?
    g_confirm_val       DWORD ?
    g_confirm_title     BYTE  96 DUP(?)
    g_confirm_body      BYTE  192 DUP(?)
    g_confirm_ok_lbl    BYTE  48 DUP(?)
    g_quit_prompt       DWORD ?

    ; Inline profile text input
    g_prof_input        BYTE  64 DUP(?)
    g_prof_input_len    DWORD ?
    g_input_focused     DWORD ?

    ; Scratch text buffer for dynamic formatting during paint
    g_fmt_buf           BYTE  128 DUP(?)
    g_mode_label_buf    BYTE  48 DUP(?)

.code

; =============================================================================
; Helper: Return Active MONITOR_REC* (or 0 if none)
; =============================================================================
get_active_mon_ptr PROC
    mov eax, DWORD PTR g_active_mon
    cmp eax, DWORD PTR g_monitor_count
    jae @none
    imul rax, rax, SIZEOF MONITOR_REC
    lea rcx, g_monitors
    add rax, rcx
    ret
@none:
    xor eax, eax
    ret
get_active_mon_ptr ENDP

; Helper: Apply 40% alpha to an RGB color when disabled
; dim_color(ecx=color, edx=disabled) -> eax=color
dim_color PROC
    mov eax, ecx
    test edx, edx
    jz @ret
    and eax, 00FFFFFFh
    or eax, 66000000h   ; ~40% alpha
@ret:
    ret
dim_color ENDP

; =============================================================================
; Reusable UI Widget Drawers
; =============================================================================

; ui_draw_switch(xmm0=right_x, xmm1=row_cy, r8d=on, r9d=disabled, [rsp+40]=hkind, [rsp+48]=hid, [rsp+56]=hsub)
ui_draw_switch PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 120        ; 3 pushes(24)+8+120 = 152 -> make 128 (24+8+128=160=16*10)
    add rsp, 120
    sub rsp, 128        ; caller arg5 at [rsp+40+24+128] = [rsp+192], arg6=[rsp+200], arg7=[rsp+208]
    movdqu XMMWORD PTR [rsp + 80], xmm6
    movdqu XMMWORD PTR [rsp + 96], xmm7

    mov ebx, r8d        ; on
    mov esi, r9d        ; disabled
    movss xmm6, xmm0
    subss xmm6, DWORD PTR f_40  ; x = right_x - 40
    movss xmm7, xmm1
    subss xmm7, DWORD PTR f_11  ; y = cy - 11

    call theme_get_palette
    mov rdi, rax

    ; Pill background
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    test ebx, ebx
    jz @bg_c
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
@bg_c:
    mov edx, esi
    call dim_color
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_40
    movss xmm3, DWORD PTR f_22
    mov edx, DWORD PTR f_11
    mov DWORD PTR [rsp + 32], edx
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    ; Thumb circle (diameter 16 => r=8)
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_11
    test ebx, ebx
    jz @th_c
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_base]
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_28
    addss xmm0, DWORD PTR f_1
@th_c:
    mov edx, esi
    call dim_color
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_11
    movss xmm2, DWORD PTR f_8
    mov r9d, eax
    call d2d_fill_circle

    ; Push hit region (40x32 Fitts hit target!)
    movss xmm0, xmm6
    movss xmm1, xmm7
    subss xmm1, DWORD PTR f_5
    movss xmm2, DWORD PTR f_40
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR [rsp + 192]
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rsp + 200]
    mov DWORD PTR [rsp + 40], eax
    mov eax, DWORD PTR [rsp + 208]
    mov DWORD PTR [rsp + 48], eax
    mov DWORD PTR [rsp + 56], esi
    call ui_push_hit

    movdqu xmm6, XMMWORD PTR [rsp + 80]
    movdqu xmm7, XMMWORD PTR [rsp + 96]
    add rsp, 128
    pop rdi
    pop rsi
    pop rbx
    ret
ui_draw_switch ENDP

; ui_draw_button(xmm0=x, xmm1=y, xmm2=w, xmm3=h, [rsp+40]=label, [rsp+48]=variant, [rsp+56]=disabled, [rsp+64]=hkind, [rsp+72]=hid, [rsp+80]=hsub)
ui_draw_button PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 160        ; 5 pushes(40)+8+160 = 208 (16-aligned); caller arg5 at [rsp+40+40+160]=[rsp+240]
    movdqu XMMWORD PTR [rsp + 96], xmm6
    movdqu XMMWORD PTR [rsp + 112], xmm7
    movdqu XMMWORD PTR [rsp + 128], xmm8
    movdqu XMMWORD PTR [rsp + 144], xmm9

    movss xmm6, xmm0    ; x
    movss xmm7, xmm1    ; y
    movss xmm8, xmm2    ; w
    movss xmm9, xmm3    ; h
    mov r12, QWORD PTR [rsp + 240]  ; label
    mov ebx, DWORD PTR [rsp + 248]  ; variant (0=Normal,1=Primary,2=Danger)
    mov esi, DWORD PTR [rsp + 256]  ; disabled

    call theme_get_palette
    mov rdi, rax

    ; Hover check
    xor r13d, r13d
    test esi, esi
    jnz @no_hov
    mov ecx, DWORD PTR [rsp + 264]
    mov edx, DWORD PTR [rsp + 272]
    mov r8d, DWORD PTR [rsp + 280]
    call ui_is_hovered
    mov r13d, eax
@no_hov:

    ; Select (bg, fg, border)
    cmp ebx, 1
    je @v_prim
    cmp ebx, 2
    je @v_dang
    ; Normal
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_overlay]
    test r13d, r13d
    jz @n_bg
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
@n_bg:
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    mov edx, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    jmp @draw_b
@v_prim:
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_accent_soft]
    test r13d, r13d
    jz @p_bg
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_accent_hover]
@p_bg:
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
    mov edx, ecx
    jmp @draw_b
@v_dang:
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_love_soft]
    test r13d, r13d
    jz @d_bg
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_love_hover]
@d_bg:
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_love]
    mov edx, ecx

@draw_b:
    mov DWORD PTR [rsp + 80], ecx   ; save fg
    mov DWORD PTR [rsp + 84], edx   ; save border
    mov ecx, eax
    mov edx, esi
    call dim_color
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, xmm9
    mov ecx, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    mov ecx, DWORD PTR [rsp + 84]
    mov edx, esi
    call dim_color
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, xmm9
    mov ecx, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    mov ecx, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], ecx
    call d2d_stroke_rrect

    ; Centered text
    movss DWORD PTR [rsp + 64 + 0], xmm6
    movss DWORD PTR [rsp + 64 + 4], xmm7
    movss xmm0, xmm6
    addss xmm0, xmm8
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm1, xmm7
    addss xmm1, xmm9
    movss DWORD PTR [rsp + 64 + 12], xmm1

    mov ecx, DWORD PTR [rsp + 80]
    mov edx, esi
    call dim_color
    mov rcx, r12
    mov rdx, QWORD PTR g_tf_num_ctr
    mov r8d, eax
    lea r9, [rsp + 64]
    call d2d_draw_text

    ; Hit region
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, xmm9
    mov eax, DWORD PTR [rsp + 264]
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rsp + 272]
    mov DWORD PTR [rsp + 40], eax
    mov eax, DWORD PTR [rsp + 280]
    mov DWORD PTR [rsp + 48], eax
    mov DWORD PTR [rsp + 56], esi
    call ui_push_hit

    movdqu xmm6, XMMWORD PTR [rsp + 96]
    movdqu xmm7, XMMWORD PTR [rsp + 112]
    movdqu xmm8, XMMWORD PTR [rsp + 128]
    movdqu xmm9, XMMWORD PTR [rsp + 144]
    add rsp, 160
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_draw_button ENDP

; ui_draw_slider(xmm0=right_x, xmm1=row_cy, r8d=val, r9d=max, [rsp+40]=readout_or_0, [rsp+48]=disabled, [rsp+56]=hkind, [rsp+64]=hid)
ui_draw_slider PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 152        ; 4 pushes(32)+8+152 = 192 (16-aligned); arg5 at [rsp+40+32+152]=[rsp+224]
    movdqu XMMWORD PTR [rsp + 96], xmm6
    movdqu XMMWORD PTR [rsp + 112], xmm7
    movdqu XMMWORD PTR [rsp + 128], xmm8

    mov ebx, r8d        ; val
    mov esi, r9d        ; max
    test esi, esi
    jnz @m_ok
    mov esi, 100
@m_ok:
    cmp ebx, esi
    jbe @v_ok
    mov ebx, esi
@v_ok:
    mov r12d, DWORD PTR [rsp + 232] ; disabled

    movss xmm6, xmm0
    subss xmm6, DWORD PTR f_300     ; x = right_x - 300
    movss xmm7, xmm1                ; cy

    call theme_get_palette
    mov rdi, rax

    ; Compute ratio = disabled ? 0.0 : val / max
    xorps xmm8, xmm8
    test r12d, r12d
    jnz @have_ratio
    cvtsi2ss xmm8, ebx
    cvtsi2ss xmm0, esi
    divss xmm8, xmm0
@have_ratio:
    ; Track rail: x+8 .. x+212 (len = 204), height = 4px centered at cy
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    mov edx, r12d
    call dim_color
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_8
    movss xmm1, xmm7
    subss xmm1, DWORD PTR f_2
    movss xmm2, DWORD PTR f_200
    addss xmm2, DWORD PTR f_4       ; 204.0
    movss xmm3, DWORD PTR f_4
    mov ecx, DWORD PTR f_2
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    ; Filled portion: len = 204 * ratio
    movss xmm2, DWORD PTR f_200
    addss xmm2, DWORD PTR f_4
    mulss xmm2, xmm8
    movss DWORD PTR [rsp + 80], xmm2 ; save fill_w
    ucomiss xmm2, DWORD PTR f_1
    jb @draw_thumb
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
    mov edx, r12d
    call dim_color
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_8
    movss xmm1, xmm7
    subss xmm1, DWORD PTR f_2
    movss xmm2, DWORD PTR [rsp + 80]
    movss xmm3, DWORD PTR f_4
    mov ecx, DWORD PTR f_2
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

@draw_thumb:
    ; Thumb center: x + 8 + fill_w, cy; radius = 8 (16px diameter)
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    mov edx, r12d
    call dim_color
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_8
    addss xmm0, DWORD PTR [rsp + 80]
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_8
    mov r9d, eax
    call d2d_fill_circle

    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
    mov edx, r12d
    call dim_color
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_8
    addss xmm0, DWORD PTR [rsp + 80]
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_7
    mov r9d, eax
    mov ecx, DWORD PTR f_2
    mov DWORD PTR [rsp + 32], ecx
    call d2d_stroke_circle

    ; Readout string (68px right-aligned at x+232..x+300)
    mov rcx, QWORD PTR [rsp + 224]
    test r12d, r12d
    jz @ro_en
    lea rcx, s_dash
    jmp @ro_draw
@ro_en:
    test rcx, rcx
    jnz @ro_draw
    mov ecx, ebx
    lea rdx, g_fmt_buf
    call asm_u32_to_str
    lea rcx, g_fmt_buf
@ro_draw:
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_232
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss xmm1, xmm7
    subss xmm1, DWORD PTR f_14
    movss DWORD PTR [rsp + 64 + 4], xmm1
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_300
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_14
    movss DWORD PTR [rsp + 64 + 12], xmm1

    mov rdx, QWORD PTR g_tf_num_rgt
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    lea r9, [rsp + 64]
    call d2d_draw_text

    ; Hit region over track (x..x+220, cy-16..cy+16)
    movss xmm0, xmm6
    movss xmm1, xmm7
    subss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_220
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR [rsp + 240]
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rsp + 248]
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], esi   ; sub = max!
    mov DWORD PTR [rsp + 56], r12d  ; flags = disabled
    call ui_push_hit

    movdqu xmm6, XMMWORD PTR [rsp + 96]
    movdqu xmm7, XMMWORD PTR [rsp + 112]
    movdqu xmm8, XMMWORD PTR [rsp + 128]
    add rsp, 152
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_draw_slider ENDP

; ui_draw_dropdown(xmm0=right_x, xmm1=row_cy, xmm2=width, r9=cur_label, [rsp+40]=is_open, [rsp+48]=disabled, [rsp+56]=hkind, [rsp+64]=hid)
ui_draw_dropdown PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 152        ; 4 pushes(32)+8+152 = 192; arg5 at [rsp+40+32+152]=[rsp+224]
    movdqu XMMWORD PTR [rsp + 96], xmm6
    movdqu XMMWORD PTR [rsp + 112], xmm7
    movdqu XMMWORD PTR [rsp + 128], xmm8

    movss xmm8, xmm2                ; w
    movss xmm6, xmm0
    subss xmm6, xmm8                ; x = right_x - w
    movss xmm7, xmm1
    subss xmm7, DWORD PTR f_16      ; y = cy - 16
    mov rbx, r9                     ; label
    mov esi, DWORD PTR [rsp + 224]  ; is_open
    mov r12d, DWORD PTR [rsp + 232] ; disabled

    call theme_get_palette
    mov rdi, rax

    ; Hover
    mov ecx, DWORD PTR [rsp + 240]
    mov edx, DWORD PTR [rsp + 248]
    xor r8d, r8d
    call ui_is_hovered
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_overlay]
    test r12d, r12d
    jnz @bg_go
    test eax, eax
    jz @bg_go
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
@bg_go:
    mov edx, r12d
    call dim_color
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_32
    mov ecx, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    test esi, esi
    jz @br_go
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
@br_go:
    mov edx, r12d
    call dim_color
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_32
    mov ecx, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    mov ecx, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], ecx
    call d2d_stroke_rrect

    ; Current label
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_12
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss DWORD PTR [rsp + 64 + 4], xmm7
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_28
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movss DWORD PTR [rsp + 64 + 12], xmm1

    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    mov edx, r12d
    call dim_color
    mov rcx, rbx
    mov rdx, QWORD PTR g_tf_num_reg
    mov r8d, eax
    lea r9, [rsp + 64]
    call d2d_draw_text

    ; Chevron icon (14x14)
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov edx, r12d
    call dim_color
    mov ecx, ICO_CHEVRON
    movss xmm1, xmm6
    addss xmm1, xmm8
    subss xmm1, DWORD PTR f_24
    movss xmm2, xmm7
    addss xmm2, DWORD PTR f_8
    addss xmm2, DWORD PTR f_1
    movss xmm3, DWORD PTR f_14
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon

    ; If open, record anchor rect for overlay popup!
    test esi, esi
    jz @push_h
    movss DWORD PTR [g_dd_rect + D2D1_RECT_F.rc_l], xmm6
    movss xmm0, xmm7
    addss xmm0, DWORD PTR f_36
    movss DWORD PTR [g_dd_rect + D2D1_RECT_F.rc_t], xmm0
    movss DWORD PTR [g_dd_rect + D2D1_RECT_F.rc_r], xmm8
    mov eax, DWORD PTR f_32
    mov DWORD PTR [g_dd_rect + D2D1_RECT_F.rc_b], eax

@push_h:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR [rsp + 240]
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rsp + 248]
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], r12d
    call ui_push_hit

    movdqu xmm6, XMMWORD PTR [rsp + 96]
    movdqu xmm7, XMMWORD PTR [rsp + 112]
    movdqu xmm8, XMMWORD PTR [rsp + 128]
    add rsp, 152
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_draw_dropdown ENDP

; ui_draw_segmented(xmm0=right_x, xmm1=row_cy, r8=labels_ptr_arr, r9d=count, [rsp+40]=sel_idx, [rsp+48]=disabled, [rsp+56]=hkind, [rsp+64]=hid)
ui_draw_segmented PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 240        ; 7 pushes(56)+8+240 = 304 (16*19); arg5 at [rsp+40+56+240]=[rsp+336]
                        ; [rsp+64..111] = seg_w[8] (32 bytes), [rsp+112..127]=rect
    movdqu XMMWORD PTR [rsp + 160], xmm6
    movdqu XMMWORD PTR [rsp + 176], xmm7
    movdqu XMMWORD PTR [rsp + 192], xmm8
    movdqu XMMWORD PTR [rsp + 208], xmm9

    movss xmm6, xmm0                ; right_x
    movss xmm7, xmm1
    subss xmm7, DWORD PTR f_16      ; y = cy - 16
    mov r12, r8                     ; labels_arr
    mov r13d, r9d                   ; count (max 8)
    cmp r13d, 8
    jbe @c_ok
    mov r13d, 8
@c_ok:
    mov r14d, DWORD PTR [rsp + 336] ; sel_idx
    mov r15d, DWORD PTR [rsp + 344] ; disabled

    ; Measure each option width + 24px horizontal pad
    movss xmm8, DWORD PTR f_4       ; total_w = 4px padding
    xor ebx, ebx
@meas_lp:
    cmp ebx, r13d
    jae @meas_done
    mov rcx, QWORD PTR [r12 + rbx * 8]
    mov rdx, QWORD PTR g_tf_num_med
    call d2d_measure_text_w
    addss xmm0, DWORD PTR f_24
    movss DWORD PTR [rsp + 64 + rbx * 4], xmm0
    addss xmm8, xmm0
    test ebx, ebx
    jz @m_n
    addss xmm8, DWORD PTR f_2
@m_n:
    inc ebx
    jmp @meas_lp
@meas_done:

    call theme_get_palette
    mov rdi, rax

    ; Outer pill container
    movss xmm9, xmm6
    subss xmm9, xmm8                ; left_x = right_x - total_w
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_base]
    mov edx, r15d
    call dim_color
    movss xmm0, xmm9
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_32
    mov ecx, DWORD PTR f_8
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    mov edx, r15d
    call dim_color
    movss xmm0, xmm9
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_32
    mov ecx, DWORD PTR f_8
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    mov ecx, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], ecx
    call d2d_stroke_rrect

    ; Draw each segment
    addss xmm9, DWORD PTR f_2       ; cur_x
    xor ebx, ebx
@seg_lp:
    cmp ebx, r13d
    jae @done
    movss xmm8, DWORD PTR [rsp + 64 + rbx * 4] ; seg_w

    ; Active highlight
    cmp ebx, r14d
    jne @chk_seg_hov
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_overlay]
    mov edx, r15d
    call dim_color
    movss xmm0, xmm9
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_2
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_28
    mov ecx, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    mov rdx, QWORD PTR g_tf_num_ctr
    jmp @seg_txt

@chk_seg_hov:
    mov ecx, DWORD PTR [rsp + 352]
    mov edx, DWORD PTR [rsp + 360]
    mov r8d, ebx
    call ui_is_hovered
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    test r15d, r15d
    jnz @seg_t0
    test eax, eax
    jz @seg_t0
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_text]
@seg_t0:
    mov rdx, QWORD PTR g_tf_num_ctr

@seg_txt:
    mov QWORD PTR [rsp + 104], rdx
    mov edx, r15d
    call dim_color
    mov rdx, QWORD PTR [rsp + 104]
    movss DWORD PTR [rsp + 112 + 0], xmm9
    movss xmm0, xmm7
    addss xmm0, DWORD PTR f_2
    movss DWORD PTR [rsp + 112 + 4], xmm0
    movss xmm1, xmm9
    addss xmm1, xmm8
    movss DWORD PTR [rsp + 112 + 8], xmm1
    movss xmm0, xmm7
    addss xmm0, DWORD PTR f_30
    movss DWORD PTR [rsp + 112 + 12], xmm0

    mov rcx, QWORD PTR [r12 + rbx * 8]
    mov r8d, eax
    lea r9, [rsp + 112]
    call d2d_draw_text

    ; Hit region
    movss xmm0, xmm9
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR [rsp + 352]
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rsp + 360]
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], ebx
    mov DWORD PTR [rsp + 56], r15d
    call ui_push_hit

    addss xmm9, xmm8
    addss xmm9, DWORD PTR f_2
    inc ebx
    jmp @seg_lp

@done:
    movdqu xmm6, XMMWORD PTR [rsp + 160]
    movdqu xmm7, XMMWORD PTR [rsp + 176]
    movdqu xmm8, XMMWORD PTR [rsp + 192]
    movdqu xmm9, XMMWORD PTR [rsp + 208]
    add rsp, 240
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_draw_segmented ENDP

; =============================================================================
; Row Label + Subtitle Helper
; ui_draw_row_text(xmm0=card_x, xmm1=row_y, xmm2=row_h, r9=title, [rsp+40]=hint_or_0, [rsp+48]=hint_color)
; =============================================================================
ui_draw_row_text PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 128        ; 3 pushes(24)+8+128 = 160; arg5=[rsp+192], arg6=[rsp+200]
    movdqu XMMWORD PTR [rsp + 80], xmm6
    movdqu XMMWORD PTR [rsp + 96], xmm7
    movdqu XMMWORD PTR [rsp + 112], xmm8

    movss xmm6, xmm0    ; card_x
    movss xmm7, xmm1    ; row_y
    movss xmm8, xmm2    ; row_h
    mov rbx, r9         ; title
    mov rsi, QWORD PTR [rsp + 192] ; hint

    call theme_get_palette
    mov rdi, rax

    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_16
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_440
    movss DWORD PTR [rsp + 64 + 8], xmm0

    test rsi, rsi
    jz @title_only

    ; Two-line row: title top half, hint bottom half
    movss xmm0, xmm7
    addss xmm0, DWORD PTR f_12
    movss DWORD PTR [rsp + 64 + 4], xmm0
    addss xmm0, DWORD PTR f_22
    movss DWORD PTR [rsp + 64 + 12], xmm0
    mov rcx, rbx
    mov rdx, QWORD PTR g_tf_body_med
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    lea r9, [rsp + 64]
    call d2d_draw_text

    movss xmm0, xmm7
    addss xmm0, DWORD PTR f_36
    movss DWORD PTR [rsp + 64 + 4], xmm0
    addss xmm0, DWORD PTR f_18
    movss DWORD PTR [rsp + 64 + 12], xmm0
    mov rcx, rsi
    mov rdx, QWORD PTR g_tf_meta
    mov r8d, DWORD PTR [rsp + 200]
    lea r9, [rsp + 64]
    call d2d_draw_text
    jmp @done

@title_only:
    movss DWORD PTR [rsp + 64 + 4], xmm7
    movss xmm0, xmm7
    addss xmm0, xmm8
    movss DWORD PTR [rsp + 64 + 12], xmm0
    mov rcx, rbx
    mov rdx, QWORD PTR g_tf_body_med
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    lea r9, [rsp + 64]
    call d2d_draw_text

@done:
    movdqu xmm6, XMMWORD PTR [rsp + 80]
    movdqu xmm7, XMMWORD PTR [rsp + 96]
    movdqu xmm8, XMMWORD PTR [rsp + 112]
    add rsp, 128
    pop rdi
    pop rsi
    pop rbx
    ret
ui_draw_row_text ENDP

; =============================================================================
; Titlebar Renderer (40px height, monitor tabs, Identify, Rescan, - [] x)
; =============================================================================
ui_render_titlebar PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 144        ; 5 pushes(40)+8+144 = 192 (16-aligned)
    movdqu XMMWORD PTR [rsp + 96], xmm6
    movdqu XMMWORD PTR [rsp + 112], xmm7

    call theme_get_palette
    mov rdi, rax

    ; Titlebar fill (0, 0, win_w, 40)
    xorps xmm0, xmm0
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR g_win_w
    movss xmm3, DWORD PTR f_40
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_surface]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect

    ; Bottom 1px border
    xorps xmm0, xmm0
    movss xmm1, DWORD PTR f_40
    subss xmm1, DWORD PTR f_1
    movss xmm2, DWORD PTR g_win_w
    movss xmm3, DWORD PTR f_1
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_subtle]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect

    ; App logo (18x18 at x=14, y=11) + "AsusDisplay"
    mov ecx, ICO_LOGO
    movss xmm1, DWORD PTR f_14
    movss xmm2, DWORD PTR f_11
    movss xmm3, DWORD PTR f_18
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon

    mov DWORD PTR [rsp + 64 + 0], 42200000h ; 40.0
    mov DWORD PTR [rsp + 64 + 4], 0
    mov DWORD PTR [rsp + 64 + 8], 43020000h ; 130.0
    movss xmm0, DWORD PTR f_40
    movss DWORD PTR [rsp + 64 + 12], xmm0
    lea rcx, s_app_name
    mov rdx, QWORD PTR g_tf_num_med
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    lea r9, [rsp + 64]
    call d2d_draw_text

    ; Monitor tabs starting at x=130
    movss xmm6, DWORD PTR f_130
    xor ebx, ebx
    mov esi, DWORD PTR g_monitor_count
@tab_lp:
    cmp ebx, esi
    jae @tabs_done
    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea r12, g_monitors
    add r12, rax

    ; Measure model label
    lea rcx, [r12 + MONITOR_REC.mon_model]
    mov rdx, QWORD PTR g_tf_num_med
    call d2d_measure_text_w
    movss xmm7, xmm0
    movss DWORD PTR [rsp + 80], xmm7 ; model_w

    ; Optional OLED / ProArt tag width
    xor r13, r13
    cmp BYTE PTR [r12 + MONITOR_REC.mon_is_oled], 0
    je @chk_pa_tag
    lea r13, s_oled_tag
    jmp @meas_tag
@chk_pa_tag:
    cmp DWORD PTR [r12 + MONITOR_REC.mon_line], PL_PROART
    jne @no_tag
    lea r13, s_proart_tag
@meas_tag:
    mov rcx, r13
    mov rdx, QWORD PTR g_tf_section
    call d2d_measure_text_w
    addss xmm7, xmm0
    addss xmm7, DWORD PTR f_8
@no_tag:
    addss xmm7, DWORD PTR f_36      ; left pad + dot + gap + right pad

    ; Hover or active fill
    mov ecx, HIT_MONITOR_TAB
    mov edx, ebx
    xor r8d, r8d
    call ui_is_hovered
    cmp ebx, DWORD PTR g_active_mon
    je @tab_act
    test eax, eax
    jz @tab_dot
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
    jmp @tab_bg
@tab_act:
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_overlay]
@tab_bg:
    movss xmm0, xmm6
    movss xmm1, DWORD PTR f_6
    movss xmm2, xmm7
    movss xmm3, DWORD PTR f_28
    mov edx, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], edx
    mov DWORD PTR [rsp + 40], ecx
    call d2d_fill_rrect

@tab_dot:
    ; Status dot color
    mov r9d, DWORD PTR [rdi + THEME_PALETTE.pal_foam]
    cmp BYTE PTR [r12 + MONITOR_REC.mon_failed], 0
    je @d1
    mov r9d, DWORD PTR [rdi + THEME_PALETTE.pal_love]
    jmp @draw_dot
@d1:
    cmp BYTE PTR [r12 + MONITOR_REC.mon_loaded], 0
    jne @d2
    mov r9d, DWORD PTR [rdi + THEME_PALETTE.pal_gold]
    jmp @draw_dot
@d2:
    cmp ebx, DWORD PTR g_active_mon
    jne @draw_dot
    mov r9d, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
@draw_dot:
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_14
    movss xmm1, DWORD PTR f_20
    movss xmm2, DWORD PTR f_3_5
    call d2d_fill_circle

    ; Model text
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_24
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss xmm1, DWORD PTR f_6
    movss DWORD PTR [rsp + 64 + 4], xmm1
    addss xmm0, DWORD PTR [rsp + 80]
    addss xmm0, DWORD PTR f_6
    movss DWORD PTR [rsp + 64 + 8], xmm0
    addss xmm1, DWORD PTR f_28
    movss DWORD PTR [rsp + 64 + 12], xmm1

    mov rdx, QWORD PTR g_tf_num_reg
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    cmp ebx, DWORD PTR g_active_mon
    jne @t_col
    mov rdx, QWORD PTR g_tf_num_med
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
@t_col:
    lea rcx, [r12 + MONITOR_REC.mon_model]
    lea r9, [rsp + 64]
    call d2d_draw_text

    ; Optional tag (OLED / ProArt)
    test r13, r13
    jz @tab_hit
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_24
    addss xmm0, DWORD PTR [rsp + 80]
    addss xmm0, DWORD PTR f_8
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss xmm0, xmm6
    addss xmm0, xmm7
    movss DWORD PTR [rsp + 64 + 8], xmm0
    mov rcx, r13
    mov rdx, QWORD PTR g_tf_section
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_muted]
    lea r9, [rsp + 64]
    call d2d_draw_text

@tab_hit:
    movss xmm0, xmm6
    movss xmm1, DWORD PTR f_6
    movss xmm2, xmm7
    movss xmm3, DWORD PTR f_28
    mov DWORD PTR [rsp + 32], HIT_MONITOR_TAB
    mov DWORD PTR [rsp + 40], ebx
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

    addss xmm6, xmm7
    addss xmm6, DWORD PTR f_4
    inc ebx
    jmp @tab_lp

@tabs_done:
    movss DWORD PTR g_drag_x_min, xmm6

    ; Right side: Window Controls (3 x 46px = 138px)
    movss xmm6, DWORD PTR g_win_w
    subss xmm6, DWORD PTR f_46      ; Close X

    ; Close button
    mov ecx, HIT_WIN_CLOSE
    xor edx, edx
    xor r8d, r8d
    call ui_is_hovered
    mov ebx, eax
    test ebx, ebx
    jz @c_ico
    movss xmm0, xmm6
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR f_46
    movss xmm3, DWORD PTR f_40
    mov DWORD PTR [rsp + 32], COL_CLOSE_RED
    call d2d_fill_rect
@c_ico:
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    test ebx, ebx
    jz @c_ic2
    mov eax, COL_WHITE
@c_ic2:
    mov ecx, ICO_WIN_CLOSE
    movss xmm1, xmm6
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_14
    movss xmm3, DWORD PTR f_12
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon
    movss xmm0, xmm6
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR f_46
    movss xmm3, DWORD PTR f_40
    mov DWORD PTR [rsp + 32], HIT_WIN_CLOSE
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

    ; Maximize / Restore button
    subss xmm6, DWORD PTR f_46
    mov ecx, HIT_WIN_MAX
    xor edx, edx
    xor r8d, r8d
    call ui_is_hovered
    mov ebx, eax
    test ebx, ebx
    jz @mx_ico
    movss xmm0, xmm6
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR f_46
    movss xmm3, DWORD PTR f_40
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect
@mx_ico:
    mov rcx, QWORD PTR g_main_hwnd
    call IsZoomed
    mov ecx, ICO_WIN_MAX
    test eax, eax
    jz @mx_ic2
    mov ecx, ICO_WIN_RESTORE
@mx_ic2:
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    test ebx, ebx
    jz @mx_ic3
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_text]
@mx_ic3:
    movss xmm1, xmm6
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_14
    movss xmm3, DWORD PTR f_12
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon
    movss xmm0, xmm6
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR f_46
    movss xmm3, DWORD PTR f_40
    mov DWORD PTR [rsp + 32], HIT_WIN_MAX
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

    ; Minimize button
    subss xmm6, DWORD PTR f_46
    mov ecx, HIT_WIN_MIN
    xor edx, edx
    xor r8d, r8d
    call ui_is_hovered
    mov ebx, eax
    test ebx, ebx
    jz @mn_ico
    movss xmm0, xmm6
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR f_46
    movss xmm3, DWORD PTR f_40
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect
@mn_ico:
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    test ebx, ebx
    jz @mn_ic2
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_text]
@mn_ic2:
    mov ecx, ICO_WIN_MIN
    movss xmm1, xmm6
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_14
    movss xmm3, DWORD PTR f_12
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon
    movss xmm0, xmm6
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR f_46
    movss xmm3, DWORD PTR f_40
    mov DWORD PTR [rsp + 32], HIT_WIN_MIN
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

    ; Rescan toolbar button (80px wide)
    subss xmm6, DWORD PTR f_84
    mov ecx, HIT_BTN_RESCAN
    xor edx, edx
    xor r8d, r8d
    call ui_is_hovered
    mov ebx, eax
    test ebx, ebx
    jz @rs_ico
    movss xmm0, xmm6
    movss xmm1, DWORD PTR f_4
    movss xmm2, DWORD PTR f_78
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect
@rs_ico:
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    test ebx, ebx
    jz @rs_c
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_text]
@rs_c:
    mov DWORD PTR [rsp + 80], eax
    mov ecx, ICO_REFRESH
    movss xmm1, xmm6
    addss xmm1, DWORD PTR f_8
    movss xmm2, DWORD PTR f_12
    movss xmm3, DWORD PTR f_14
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon
    mov eax, DWORD PTR [rsp + 80]
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_28
    movss DWORD PTR [rsp + 64 + 0], xmm0
    mov DWORD PTR [rsp + 64 + 4], 0
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_80
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm0, DWORD PTR f_40
    movss DWORD PTR [rsp + 64 + 12], xmm0
    lea rcx, s_rescan
    cmp DWORD PTR g_scanning, 0
    je @rs_t
    lea rcx, s_scanning
@rs_t:
    mov rdx, QWORD PTR g_tf_num_reg
    mov r8d, eax
    lea r9, [rsp + 64]
    call d2d_draw_text
    movss xmm0, xmm6
    movss xmm1, DWORD PTR f_4
    movss xmm2, DWORD PTR f_78
    movss xmm3, DWORD PTR f_32
    mov DWORD PTR [rsp + 32], HIT_BTN_RESCAN
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

    ; Identify button (if > 1 monitor)
    cmp DWORD PTR g_monitor_count, 1
    jbe @set_drag_max
    subss xmm6, DWORD PTR f_84
    mov ecx, HIT_BTN_IDENTIFY
    xor edx, edx
    xor r8d, r8d
    call ui_is_hovered
    mov ebx, eax
    test ebx, ebx
    jz @id_ico
    movss xmm0, xmm6
    movss xmm1, DWORD PTR f_4
    movss xmm2, DWORD PTR f_78
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect
@id_ico:
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    test ebx, ebx
    jz @id_c
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_text]
@id_c:
    mov DWORD PTR [rsp + 80], eax
    mov ecx, ICO_IDENTIFY
    movss xmm1, xmm6
    addss xmm1, DWORD PTR f_8
    movss xmm2, DWORD PTR f_12
    movss xmm3, DWORD PTR f_14
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon
    mov eax, DWORD PTR [rsp + 80]
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_28
    movss DWORD PTR [rsp + 64 + 0], xmm0
    mov DWORD PTR [rsp + 64 + 4], 0
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_80
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm0, DWORD PTR f_40
    movss DWORD PTR [rsp + 64 + 12], xmm0
    lea rcx, s_identify
    mov rdx, QWORD PTR g_tf_num_reg
    mov r8d, eax
    lea r9, [rsp + 64]
    call d2d_draw_text
    movss xmm0, xmm6
    movss xmm1, DWORD PTR f_4
    movss xmm2, DWORD PTR f_78
    movss xmm3, DWORD PTR f_32
    mov DWORD PTR [rsp + 32], HIT_BTN_IDENTIFY
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

@set_drag_max:
    movss DWORD PTR g_drag_x_max, xmm6

    movdqu xmm6, XMMWORD PTR [rsp + 96]
    movdqu xmm7, XMMWORD PTR [rsp + 112]
    add rsp, 144
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_render_titlebar ENDP

; =============================================================================
; Two-Zone Sidebar Renderer (208px width)
; =============================================================================
ui_render_sidebar PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 128        ; 4 pushes(32)+8+128 = 168 -> need 136 (32+8+136=176=16*11)
    add rsp, 128
    sub rsp, 136
    movdqu XMMWORD PTR [rsp + 96], xmm6

    call theme_get_palette
    mov rdi, rax

    ; Sidebar background (0, 40, 208, win_h - 40)
    xorps xmm0, xmm0
    movss xmm1, DWORD PTR f_40
    movss xmm2, DWORD PTR f_208
    movss xmm3, DWORD PTR g_win_h
    subss xmm3, DWORD PTR f_40
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_surface]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect

    ; Right 1px divider
    movss xmm0, DWORD PTR f_208
    subss xmm0, DWORD PTR f_1
    movss xmm1, DWORD PTR f_40
    movss xmm2, DWORD PTR f_1
    movss xmm3, DWORD PTR g_win_h
    subss xmm3, DWORD PTR f_40
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_subtle]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect

    ; ACTIVE MONITOR header
    movss xmm6, DWORD PTR f_48
    addss xmm6, DWORD PTR f_4       ; y = 52
    movss xmm0, DWORD PTR f_14
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss DWORD PTR [rsp + 64 + 4], xmm6
    movss xmm0, DWORD PTR f_200
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_16
    movss DWORD PTR [rsp + 64 + 12], xmm0
    lea rcx, s_active_mon
    mov rdx, QWORD PTR g_tf_section
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    lea r9, [rsp + 64]
    call d2d_draw_text
    addss xmm6, DWORD PTR f_18

    ; Active monitor model name
    call get_active_mon_ptr
    test rax, rax
    jz @mon_pages
    movss xmm0, DWORD PTR f_14
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss DWORD PTR [rsp + 64 + 4], xmm6
    movss xmm0, DWORD PTR f_200
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_16
    movss DWORD PTR [rsp + 64 + 12], xmm0
    lea rcx, [rax + MONITOR_REC.mon_model]
    mov rdx, QWORD PTR g_tf_meta
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    lea r9, [rsp + 64]
    call d2d_draw_text
    addss xmm6, DWORD PTR f_24

@mon_pages:
    ; Loop scope=0 (Monitor pages 0..8), then divider + APP + scope=1 (pages 9..12)
    xor r12d, r12d      ; scope = 0
@scope_lp:
    xor ebx, ebx        ; p = 0
@page_lp:
    cmp ebx, PAGE_COUNT
    jae @scope_end
    lea rax, g_page_scopes
    movzx eax, BYTE PTR [rax + rbx]
    cmp eax, r12d
    jne @page_nxt
    mov eax, DWORD PTR g_visible_pages
    bt eax, ebx
    jnc @page_nxt

    ; Draw nav item (x=10, y=xmm6, w=188, h=36, r=6)
    mov ecx, HIT_NAV_PAGE
    mov edx, ebx
    xor r8d, r8d
    call ui_is_hovered
    mov esi, eax
    cmp ebx, DWORD PTR g_active_page
    je @nav_act
    test esi, esi
    jz @nav_ico
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
    jmp @nav_bg
@nav_act:
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_overlay]
@nav_bg:
    movss xmm0, DWORD PTR f_10
    movss xmm1, xmm6
    movss xmm2, DWORD PTR f_188
    movss xmm3, DWORD PTR f_36
    mov edx, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], edx
    mov DWORD PTR [rsp + 40], ecx
    call d2d_fill_rrect

@nav_ico:
    ; Icon color: accent if active else muted
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_muted]
    cmp ebx, DWORD PTR g_active_page
    jne @ni_go
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
@ni_go:
    lea rcx, g_page_icons
    movzx ecx, BYTE PTR [rcx + rbx]
    movss xmm1, DWORD PTR f_22
    movss xmm2, xmm6
    addss xmm2, DWORD PTR f_10
    movss xmm3, DWORD PTR f_16
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon

    ; Page label (localized!)
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_lang]
    mov edx, ebx
    call theme_page_label
    mov rcx, rax

    movss xmm0, DWORD PTR f_48
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss DWORD PTR [rsp + 64 + 4], xmm6
    movss xmm0, DWORD PTR f_200
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_36
    movss DWORD PTR [rsp + 64 + 12], xmm0

    mov rdx, QWORD PTR g_tf_body_reg
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    cmp ebx, DWORD PTR g_active_page
    jne @nt_hov
    mov rdx, QWORD PTR g_tf_body_med
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    jmp @nt_go
@nt_hov:
    test esi, esi
    jz @nt_go
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
@nt_go:
    lea r9, [rsp + 64]
    call d2d_draw_text

    ; Hit region
    movss xmm0, DWORD PTR f_10
    movss xmm1, xmm6
    movss xmm2, DWORD PTR f_188
    movss xmm3, DWORD PTR f_36
    mov DWORD PTR [rsp + 32], HIT_NAV_PAGE
    mov DWORD PTR [rsp + 40], ebx
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

    addss xmm6, DWORD PTR f_36
    addss xmm6, DWORD PTR f_2
@page_nxt:
    inc ebx
    jmp @page_lp

@scope_end:
    test r12d, r12d
    jnz @done
    ; Divider + APP header
    addss xmm6, DWORD PTR f_8
    movss xmm0, DWORD PTR f_10
    movss xmm1, xmm6
    movss xmm2, DWORD PTR f_188
    movss xmm3, DWORD PTR f_1
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_subtle]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect
    addss xmm6, DWORD PTR f_12

    movss xmm0, DWORD PTR f_14
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss DWORD PTR [rsp + 64 + 4], xmm6
    movss xmm0, DWORD PTR f_200
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_16
    movss DWORD PTR [rsp + 64 + 12], xmm0
    lea rcx, s_app_hdr
    mov rdx, QWORD PTR g_tf_section
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    lea r9, [rsp + 64]
    call d2d_draw_text
    addss xmm6, DWORD PTR f_22

    mov r12d, 1
    jmp @scope_lp

@done:
    movdqu xmm6, XMMWORD PTR [rsp + 96]
    add rsp, 136
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_render_sidebar ENDP

; =============================================================================
; Generic Monitor Feature Row Drawer
; ui_draw_feature_row(xmm0=card_x, xmm1=row_y, xmm2=card_w, r9d=feat_idx, [rsp+40]=mon_ptr) -> xmm0=row_h
; =============================================================================
ui_draw_feature_row PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 240        ; 7 pushes(56)+8+240 = 304; arg5 at [rsp+40+56+240]=[rsp+336]
                        ; [rsp+96..159] = seg labels array (8 QWORDs)
    movdqu XMMWORD PTR [rsp + 160], xmm6
    movdqu XMMWORD PTR [rsp + 176], xmm7
    movdqu XMMWORD PTR [rsp + 192], xmm8
    movdqu XMMWORD PTR [rsp + 208], xmm9

    movss xmm6, xmm0                ; card_x
    movss xmm7, xmm1                ; row_y
    movss xmm8, xmm2                ; card_w
    mov r12d, r9d                   ; feat_idx
    mov r13, QWORD PTR [rsp + 336]  ; mon_ptr

    mov rax, r12
    shl rax, 7
    lea r14, [r13 + MONITOR_REC.mon_feats + rax] ; LIVE_FEAT*
    mov r15, QWORD PTR [r14 + LIVE_FEAT.lf_def]  ; FEATURE_DEF*

    call theme_get_palette
    mov rdi, rax

    ; Determine hint text & color (lock reason takes priority over note!)
    xor rsi, rsi        ; hint_ptr = 0
    mov ebx, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    movzx eax, BYTE PTR [r14 + LIVE_FEAT.lf_locked]
    test al, al
    jz @chk_note
    mov ebx, DWORD PTR [rdi + THEME_PALETTE.pal_gold]
    cmp al, LOCK_CT_NOT_USER
    jne @lk2
    lea rsi, s_lock_ct
    jmp @row_h_calc
@lk2:
    cmp al, LOCK_NO_HDR_SIGNAL
    jne @lk3
    lea rsi, s_hdr_nosig_h
    jmp @row_h_calc
@lk3:
    cmp al, LOCK_PROXIMITY_OFF
    jne @lk_gen
    lea rsi, s_lock_prox
    jmp @row_h_calc
@lk_gen:
    ; Format "Not available in <mode> mode" if mode label available
    cmp BYTE PTR g_mode_label_buf, 0
    je @lk_plain
    lea rcx, g_fmt_buf
    lea rdx, s_lock_mode_pfx
    mov r8d, 120
    call asm_strcpy
    lea rcx, g_fmt_buf
    lea rdx, g_mode_label_buf
    mov r8d, 120
    call asm_strcat
    lea rcx, g_fmt_buf
    lea rdx, s_lock_mode_sfx
    mov r8d, 120
    call asm_strcat
    lea rsi, g_fmt_buf
    jmp @row_h_calc
@lk_plain:
    lea rsi, s_lock_gen
    jmp @row_h_calc
@chk_note:
    mov rsi, QWORD PTR [r15 + FEATURE_DEF.fdef_note]

@row_h_calc:
    ; Row height: 58px normal, 64px with hint, 118px for GamePlus Position D-pad!
    movss xmm9, DWORD PTR f_58
    test rsi, rsi
    jz @chk_dpad_h
    movss xmm9, DWORD PTR f_64
@chk_dpad_h:
    cmp BYTE PTR [r15 + FEATURE_DEF.fdef_code], 0E8h
    jne @draw_lbl
    movss xmm9, DWORD PTR f_110
    addss xmm9, DWORD PTR f_8

@draw_lbl:
    ; Draw label + hint
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm9
    mov r9, QWORD PTR [r15 + FEATURE_DEF.fdef_label]
    mov QWORD PTR [rsp + 32], rsi
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    ; Compute control right_x = card_x + card_w - 16, row_cy = row_y + row_h * 0.5
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16      ; right_x
    movss xmm1, xmm9
    mulss xmm1, DWORD PTR f_0_5
    addss xmm1, xmm7                ; cy
    movss DWORD PTR [rsp + 80], xmm0 ; save right_x
    movss DWORD PTR [rsp + 84], xmm1 ; save cy

    ; Per-row undo button if changed (drawn to the left of main control — fixed slot!)
    cmp BYTE PTR [r14 + LIVE_FEAT.lf_changed], 0
    je @chk_ct_btn
    ; Draw undo icon button at (right_x - 340 or right_x - 244 depending on control width)
    movss xmm0, DWORD PTR [rsp + 80]
    cmp BYTE PTR [r15 + FEATURE_DEF.fdef_kind], KIND_CONTINUOUS
    jne @u_small
    subss xmm0, DWORD PTR f_320
    subss xmm0, DWORD PTR f_20
    jmp @u_draw
@u_small:
    subss xmm0, DWORD PTR f_232
    subss xmm0, DWORD PTR f_10
@u_draw:
    movss xmm1, DWORD PTR [rsp + 84]
    subss xmm1, DWORD PTR f_16
    movss DWORD PTR [rsp + 88], xmm0
    movss DWORD PTR [rsp + 92], xmm1
    movss xmm2, DWORD PTR f_32
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_overlay]
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect
    movss xmm0, DWORD PTR [rsp + 88]
    movss xmm1, DWORD PTR [rsp + 92]
    movss xmm2, DWORD PTR f_32
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_subtle]
    mov DWORD PTR [rsp + 40], eax
    mov eax, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], eax
    call d2d_stroke_rrect
    mov ecx, ICO_UNDO
    movss xmm1, DWORD PTR [rsp + 88]
    addss xmm1, DWORD PTR f_10
    movss xmm2, DWORD PTR [rsp + 92]
    addss xmm2, DWORD PTR f_10
    movss xmm3, DWORD PTR f_12
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon
    movss xmm0, DWORD PTR [rsp + 88]
    movss xmm1, DWORD PTR [rsp + 92]
    movss xmm2, DWORD PTR f_32
    movss xmm3, DWORD PTR f_32
    mov DWORD PTR [rsp + 32], HIT_UNDO_BTN
    mov DWORD PTR [rsp + 40], r12d
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

@chk_ct_btn:
    ; If locked because ColorTempNotUser, show "Switch to User" primary button next to slider!
    cmp BYTE PTR [r14 + LIVE_FEAT.lf_locked], LOCK_CT_NOT_USER
    jne @draw_ctrl
    movss xmm0, DWORD PTR [rsp + 80]
    subss xmm0, DWORD PTR f_300
    subss xmm0, DWORD PTR f_110
    subss xmm0, DWORD PTR f_10
    movss xmm1, DWORD PTR [rsp + 84]
    subss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_110
    movss xmm3, DWORD PTR f_32
    lea rax, s_sw_user
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 1     ; Primary
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_SWITCH_TO_USER
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

@draw_ctrl:
    movzx esi, BYTE PTR [r14 + LIVE_FEAT.lf_locked] ; non-zero = disabled
    cmp esi, 0
    setne sil
    movzx esi, sil

    ; Special: force toggle (Pixel Cleaning) -> Danger button!
    movzx eax, BYTE PTR [r15 + FEATURE_DEF.fdef_kind]
    cmp al, KIND_TOGGLE
    jne @c_gppos
    test BYTE PTR [r15 + FEATURE_DEF.fdef_flags], FF_FORCE
    jz @c_toggle
    movss xmm0, DWORD PTR [rsp + 80]
    subss xmm0, DWORD PTR f_188
    movss xmm1, DWORD PTR [rsp + 84]
    subss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_188
    movss xmm3, DWORD PTR f_32
    lea rax, s_run_pclean
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 2     ; Danger
    mov DWORD PTR [rsp + 48], esi
    mov DWORD PTR [rsp + 56], HIT_ACTION_BTN
    mov DWORD PTR [rsp + 64], r12d
    mov DWORD PTR [rsp + 72], 1     ; raw=1
    call ui_draw_button
    jmp @ret_h

@c_gppos:
    ; Special: GamePlus Position (0xE8) -> 4-way D-pad!
    cmp BYTE PTR [r15 + FEATURE_DEF.fdef_code], 0E8h
    jne @c_cont
    ; Up button at (right_x - 72, row_y + 10)
    movss xmm0, DWORD PTR [rsp + 80]
    subss xmm0, DWORD PTR f_68
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_8
    movss xmm2, DWORD PTR f_32
    movss xmm3, DWORD PTR f_32
    lea rax, s_up_arr
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], esi
    mov DWORD PTR [rsp + 56], HIT_ACTION_BTN
    mov DWORD PTR [rsp + 64], r12d
    mov DWORD PTR [rsp + 72], 1     ; up=1
    call ui_draw_button
    ; Left button
    movss xmm0, DWORD PTR [rsp + 80]
    subss xmm0, DWORD PTR f_110
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_44
    movss xmm2, DWORD PTR f_32
    movss xmm3, DWORD PTR f_32
    lea rax, s_lt_arr
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], esi
    mov DWORD PTR [rsp + 56], HIT_ACTION_BTN
    mov DWORD PTR [rsp + 64], r12d
    mov DWORD PTR [rsp + 72], 4     ; left=4
    call ui_draw_button
    ; Right button
    movss xmm0, DWORD PTR [rsp + 80]
    subss xmm0, DWORD PTR f_32
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_44
    movss xmm2, DWORD PTR f_32
    movss xmm3, DWORD PTR f_32
    lea rax, s_rt_arr
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], esi
    mov DWORD PTR [rsp + 56], HIT_ACTION_BTN
    mov DWORD PTR [rsp + 64], r12d
    mov DWORD PTR [rsp + 72], 3     ; right=3
    call ui_draw_button
    ; Down button
    movss xmm0, DWORD PTR [rsp + 80]
    subss xmm0, DWORD PTR f_68
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_80
    movss xmm2, DWORD PTR f_32
    movss xmm3, DWORD PTR f_32
    lea rax, s_dn_arr
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], esi
    mov DWORD PTR [rsp + 56], HIT_ACTION_BTN
    mov DWORD PTR [rsp + 64], r12d
    mov DWORD PTR [rsp + 72], 2     ; down=2
    call ui_draw_button
    jmp @ret_h

@c_cont:
    cmp al, KIND_CONTINUOUS
    jne @c_enum
    movss xmm0, DWORD PTR [rsp + 80]
    movss xmm1, DWORD PTR [rsp + 84]
    movzx r8d, WORD PTR [r14 + LIVE_FEAT.lf_current]
    movzx r9d, WORD PTR [r14 + LIVE_FEAT.lf_max]
    mov QWORD PTR [rsp + 32], 0
    mov DWORD PTR [rsp + 40], esi
    mov DWORD PTR [rsp + 48], HIT_SLIDER
    mov DWORD PTR [rsp + 56], r12d
    call ui_draw_slider
    jmp @ret_h

@c_toggle:
    movss xmm0, DWORD PTR [rsp + 80]
    movss xmm1, DWORD PTR [rsp + 84]
    movzx r8d, BYTE PTR [r14 + LIVE_FEAT.lf_on]
    mov r9d, esi
    mov DWORD PTR [rsp + 32], HIT_SWITCH
    mov DWORD PTR [rsp + 40], r12d
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    jmp @ret_h

@c_enum:
    cmp al, KIND_ENUM
    jne @c_action
    ; If 2 choices "Off" / "On" -> render as switch (matching features.rs is_off_on_enum!)
    movzx ecx, WORD PTR [r14 + LIVE_FEAT.lf_avail_cnt]
    cmp ecx, 2
    jne @enum_seg_or_dd
    mov r8, QWORD PTR [r15 + FEATURE_DEF.fdef_choices]
    movzx edx, BYTE PTR [r14 + LIVE_FEAT.lf_avail_idx + 0]
    imul rdx, rdx, SIZEOF CHOICE_DEF
    mov r9, QWORD PTR [r8 + rdx + CHOICE_DEF.ch_name]
    lea rcx, s_id_0
    ; Simple check: if fdef_choices == CH_OFF_ON or choice[0].name == "off" && choice[1].name == "on"
    movzx eax, WORD PTR [r15 + FEATURE_DEF.fdef_choice_cnt]
    cmp eax, 2
    jne @enum_seg_or_dd
    ; Render switch! on = (choice_idx == 1)
    xor r8d, r8d
    cmp BYTE PTR [r14 + LIVE_FEAT.lf_choice_idx], 1
    sete r8b
    movss xmm0, DWORD PTR [rsp + 80]
    movss xmm1, DWORD PTR [rsp + 84]
    mov r9d, esi
    mov DWORD PTR [rsp + 32], HIT_SWITCH
    mov DWORD PTR [rsp + 40], r12d
    mov DWORD PTR [rsp + 48], 1     ; sub=1 means enum off/on switch!
    call ui_draw_switch
    jmp @ret_h

@enum_seg_or_dd:
    ; If avail_cnt <= 4 and total char count <= 28 -> Segmented, else Dropdown!
    movzx ecx, WORD PTR [r14 + LIVE_FEAT.lf_avail_cnt]
    cmp ecx, 2
    jb @enum_dd
    cmp ecx, 4
    ja @enum_dd
    xor ebx, ebx        ; total chars
    xor r8d, r8d
    mov r10, QWORD PTR [r15 + FEATURE_DEF.fdef_choices]
@cnt_ch:
    cmp r8d, ecx
    jae @chk_ch_len
    movzx eax, BYTE PTR [r14 + LIVE_FEAT.lf_avail_idx + r8]
    imul rax, rax, SIZEOF CHOICE_DEF
    mov r11, QWORD PTR [r10 + rax + CHOICE_DEF.ch_label]
    mov QWORD PTR [rsp + 96 + r8 * 8], r11
    push rcx
    push r8
    push r10
    mov rcx, r11
    call asm_strlen
    pop r10
    pop r8
    pop rcx
    add ebx, eax
    inc r8d
    jmp @cnt_ch
@chk_ch_len:
    cmp ebx, 28
    ja @enum_dd
    ; Draw Segmented control!
    movss xmm0, DWORD PTR [rsp + 80]
    movss xmm1, DWORD PTR [rsp + 84]
    lea r8, [rsp + 96]
    movzx r9d, WORD PTR [r14 + LIVE_FEAT.lf_avail_cnt]
    movsx eax, BYTE PTR [r14 + LIVE_FEAT.lf_choice_idx]
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], esi
    mov DWORD PTR [rsp + 48], HIT_SEGMENT
    mov DWORD PTR [rsp + 56], r12d
    call ui_draw_segmented
    jmp @ret_h

@enum_dd:
    ; Draw Dropdown (200px wide)
    xor eax, eax
    cmp DWORD PTR g_open_dd_kind, HIT_DROPDOWN
    jne @dd_no
    cmp DWORD PTR g_open_dd_id, r12d
    sete al
@dd_no:
    lea r9, [r14 + LIVE_FEAT.lf_text]
    cmp BYTE PTR [r14 + LIVE_FEAT.lf_locked], LOCK_NO_HDR_SIGNAL
    jne @dd_lbl
    lea r9, s_no_hdr_sig
@dd_lbl:
    cmp BYTE PTR [r9], 0
    jne @dd_go
    lea r9, s_select
@dd_go:
    movss xmm0, DWORD PTR [rsp + 80]
    movss xmm1, DWORD PTR [rsp + 84]
    movss xmm2, DWORD PTR f_200
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], esi
    mov DWORD PTR [rsp + 48], HIT_DROPDOWN
    mov DWORD PTR [rsp + 56], r12d
    call ui_draw_dropdown
    jmp @ret_h

@c_action:
    cmp al, KIND_ACTION
    jne @c_info
    ; Render first choice as button (e.g. "Reset to defaults")
    mov r8, QWORD PTR [r15 + FEATURE_DEF.fdef_choices]
    test r8, r8
    jz @ret_h
    mov eax, 0
    test BYTE PTR [r15 + FEATURE_DEF.fdef_flags], FF_FORCE
    jz @act_v
    mov eax, 2          ; Danger
@act_v:
    movss xmm0, DWORD PTR [rsp + 80]
    subss xmm0, DWORD PTR f_138
    movss xmm1, DWORD PTR [rsp + 84]
    subss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_138
    movss xmm3, DWORD PTR f_32
    mov rcx, QWORD PTR [r8 + CHOICE_DEF.ch_label]
    mov QWORD PTR [rsp + 32], rcx
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], esi
    mov DWORD PTR [rsp + 56], HIT_ACTION_BTN
    mov DWORD PTR [rsp + 64], r12d
    mov ecx, DWORD PTR [r8 + CHOICE_DEF.ch_raw]
    mov DWORD PTR [rsp + 72], ecx
    call ui_draw_button
    jmp @ret_h

@c_info:
    ; Right-aligned text value
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_420
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss DWORD PTR [rsp + 64 + 4], xmm7
    movss xmm0, DWORD PTR [rsp + 80]
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm1, xmm7
    addss xmm1, xmm9
    movss DWORD PTR [rsp + 64 + 12], xmm1
    lea rcx, [r14 + LIVE_FEAT.lf_text]
    mov rdx, QWORD PTR g_tf_num_rgt
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    lea r9, [rsp + 64]
    call d2d_draw_text

@ret_h:
    movss xmm0, xmm9
    movdqu xmm6, XMMWORD PTR [rsp + 160]
    movdqu xmm7, XMMWORD PTR [rsp + 176]
    movdqu xmm8, XMMWORD PTR [rsp + 192]
    movdqu xmm9, XMMWORD PTR [rsp + 208]
    add rsp, 240
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_draw_feature_row ENDP

; =============================================================================
; Helper: Draw Card Frame + Section Header
; ui_draw_card_header(xmm0=x, xmm1=y, xmm2=w, r9=title_str) -> xmm0=new_y
; =============================================================================
ui_draw_card_header PROC
    sub rsp, 72         ; [rsp+32..47]=rect
    movss DWORD PTR [rsp + 32 + 0], xmm0
    addss xmm0, DWORD PTR f_4
    movss DWORD PTR [rsp + 32 + 0], xmm0
    movss DWORD PTR [rsp + 32 + 4], xmm1
    addss xmm0, xmm2
    movss DWORD PTR [rsp + 32 + 8], xmm0
    movss xmm3, xmm1
    addss xmm3, DWORD PTR f_18
    movss DWORD PTR [rsp + 32 + 12], xmm3
    movss DWORD PTR [rsp + 52], xmm1
    mov QWORD PTR [rsp + 56], r9
    call theme_get_palette
    mov rcx, QWORD PTR [rsp + 56]
    mov rdx, QWORD PTR g_tf_section
    mov r8d, DWORD PTR [rax + THEME_PALETTE.pal_subtle]
    lea r9, [rsp + 32]
    call d2d_draw_text
    movss xmm0, DWORD PTR [rsp + 52]
    addss xmm0, DWORD PTR f_24
    add rsp, 72
    ret
ui_draw_card_header ENDP

; ui_draw_card_box(xmm0=x, xmm1=y, xmm2=w, xmm3=h)
ui_draw_card_box PROC
    sub rsp, 88
    movss DWORD PTR [rsp + 72], xmm0
    movss DWORD PTR [rsp + 76], xmm1
    movss DWORD PTR [rsp + 80], xmm2
    movss DWORD PTR [rsp + 84], xmm3
    call theme_get_palette
    mov QWORD PTR [rsp + 56], rax
    mov r10, rax
    movss xmm0, DWORD PTR [rsp + 72]
    movss xmm1, DWORD PTR [rsp + 76]
    movss xmm2, DWORD PTR [rsp + 80]
    movss xmm3, DWORD PTR [rsp + 84]
    mov ecx, DWORD PTR f_10
    mov DWORD PTR [rsp + 32], ecx
    mov ecx, DWORD PTR [r10 + THEME_PALETTE.pal_surface]
    mov DWORD PTR [rsp + 40], ecx
    call d2d_fill_rrect
    mov r10, QWORD PTR [rsp + 56]
    movss xmm0, DWORD PTR [rsp + 72]
    movss xmm1, DWORD PTR [rsp + 76]
    movss xmm2, DWORD PTR [rsp + 80]
    movss xmm3, DWORD PTR [rsp + 84]
    mov ecx, DWORD PTR f_10
    mov DWORD PTR [rsp + 32], ecx
    mov ecx, DWORD PTR [r10 + THEME_PALETTE.pal_border_subtle]
    mov DWORD PTR [rsp + 40], ecx
    mov ecx, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], ecx
    call d2d_stroke_rrect
    add rsp, 88
    ret
ui_draw_card_box ENDP

; ui_draw_row_divider(xmm0=card_x, xmm1=y, xmm2=card_w)
ui_draw_row_divider PROC
    sub rsp, 72
    movss DWORD PTR [rsp + 48], xmm0
    movss DWORD PTR [rsp + 52], xmm1
    movss DWORD PTR [rsp + 56], xmm2
    call theme_get_palette
    movss xmm0, DWORD PTR [rsp + 48]
    addss xmm0, DWORD PTR f_1
    movss xmm1, DWORD PTR [rsp + 52]
    movss xmm2, DWORD PTR [rsp + 56]
    subss xmm2, DWORD PTR f_2
    movss xmm3, DWORD PTR f_1
    mov ecx, DWORD PTR [rax + THEME_PALETTE.pal_border_subtle]
    mov DWORD PTR [rsp + 32], ecx
    call d2d_fill_rect
    add rsp, 72
    ret
ui_draw_row_divider ENDP

; Helper: Measure a feature row's height without drawing
feat_row_height PROC
    ; rcx=LIVE_FEAT* -> xmm0=height
    mov rdx, QWORD PTR [rcx + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rdx + FEATURE_DEF.fdef_code], 0E8h
    jne @chk_h
    movss xmm0, DWORD PTR f_110
    addss xmm0, DWORD PTR f_8
    ret
@chk_h:
    cmp BYTE PTR [rcx + LIVE_FEAT.lf_locked], 0
    jne @h64
    cmp QWORD PTR [rdx + FEATURE_DEF.fdef_note], 0
    jne @h64
    movss xmm0, DWORD PTR f_58
    ret
@h64:
    movss xmm0, DWORD PTR f_64
    ret
feat_row_height ENDP

; Helper: Draw a card of feature indices in [r8d..r8d+r9d] (stored in stack array)
; ui_draw_feat_card(xmm0=cx, xmm1=cy, xmm2=cw, r9=header_or_0, [rsp+40]=mon_ptr, [rsp+48]=idx_arr, [rsp+56]=cnt) -> xmm0=new_y
ui_draw_feat_card PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    sub rsp, 128        ; 6 pushes(48)+8+128 = 184 -> 136 (48+8+136=192)
    add rsp, 128
    sub rsp, 136        ; caller arg5=[rsp+40+48+136]=[rsp+224], arg6=[rsp+232], arg7=[rsp+240]
    movdqu XMMWORD PTR [rsp + 80], xmm6
    movdqu XMMWORD PTR [rsp + 96], xmm7
    movdqu XMMWORD PTR [rsp + 112], xmm8

    movss xmm6, xmm0                ; cx
    movss xmm7, xmm1                ; cy
    movss xmm8, xmm2                ; cw
    mov r12, QWORD PTR [rsp + 224]  ; mon_ptr
    mov r13, QWORD PTR [rsp + 232]  ; idx_arr (DWORD[])
    mov r14d, DWORD PTR [rsp + 240] ; cnt
    test r14d, r14d
    jz @ret_y

    ; Optional section header
    test r9, r9
    jz @calc_h
    cmp BYTE PTR [r9], 0
    je @calc_h
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_card_header
    movss xmm7, xmm0

@calc_h:
    ; Compute total card height
    xorps xmm3, xmm3
    xor ebx, ebx
@h_lp:
    cmp ebx, r14d
    jae @draw_box
    mov eax, DWORD PTR [r13 + rbx * 4]
    shl rax, 7
    lea rcx, [r12 + MONITOR_REC.mon_feats + rax]
    call feat_row_height
    addss xmm3, xmm0
    inc ebx
    jmp @h_lp

@draw_box:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_card_box

    ; Draw each row + dividers
    xor ebx, ebx
@r_lp:
    cmp ebx, r14d
    jae @done_card
    test ebx, ebx
    jz @no_div
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
@no_div:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    mov r9d, DWORD PTR [r13 + rbx * 4]
    mov QWORD PTR [rsp + 32], r12
    call ui_draw_feature_row
    addss xmm7, xmm0
    inc ebx
    jmp @r_lp

@done_card:
    addss xmm7, DWORD PTR f_24
@ret_y:
    movss xmm0, xmm7
    movdqu xmm6, XMMWORD PTR [rsp + 80]
    movdqu xmm7, XMMWORD PTR [rsp + 96]
    movdqu xmm8, XMMWORD PTR [rsp + 112]
    add rsp, 136
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_draw_feat_card ENDP

; =============================================================================
; Page Renderers (Picture, Color, Gaming, OLED Care, Inputs, System, Profiles, HotKeys, Settings)
; All take (xmm0=cx, xmm1=cy, xmm2=cw) -> xmm0=end_y
; =============================================================================

; --- PICTURE PAGE ---
ui_page_picture PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 384        ; 5 pushes(40)+8+384 = 432 (16*27)
                        ; [rsp+64..191]=quick/tuning idx array(32 DWORDs), [rsp+200..263]=scratch
    movdqu XMMWORD PTR [rsp + 320], xmm6
    movdqu XMMWORD PTR [rsp + 336], xmm7
    movdqu XMMWORD PTR [rsp + 352], xmm8

    movss xmm6, xmm0
    movss xmm7, xmm1
    movss xmm8, xmm2

    call get_active_mon_ptr
    mov r12, rax
    test r12, r12
    jz @done

    ; Cache active mode label into g_mode_label_buf for "Not available in User mode" hints!
    mov BYTE PTR g_mode_label_buf, 0
    xor ebx, ebx
    mov esi, DWORD PTR [r12 + MONITOR_REC.mon_feat_cnt]
@find_mode:
    cmp ebx, esi
    jae @quick_card
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_code], VCP_MODE
    jne @fm_nxt
    cmp WORD PTR [rcx + FEATURE_DEF.fdef_mask], 00FFh
    jne @fm_nxt
    lea rcx, g_mode_label_buf
    lea rdx, [r13 + LIVE_FEAT.lf_text]
    mov r8d, 48
    call asm_strcpy
    jmp @quick_card
@fm_nxt:
    inc ebx
    jmp @find_mode

@quick_card:
    ; Collect Quick Picture: mode (0xDC lo), brightness (0x10), contrast (0x12)
    xor edi, edi
    xor ebx, ebx
    mov esi, DWORD PTR [r12 + MONITOR_REC.mon_feat_cnt]
@q_lp:
    cmp ebx, esi
    jae @q_draw
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @q_nxt
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_page], PAGE_PICTURE
    jne @q_nxt
    movzx eax, BYTE PTR [rcx + FEATURE_DEF.fdef_code]
    cmp al, VCP_MODE
    je @q_add
    cmp al, VCP_BRIGHTNESS
    je @q_add
    cmp al, VCP_CONTRAST
    jne @q_nxt
@q_add:
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@q_nxt:
    inc ebx
    jmp @q_lp
@q_draw:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_quick
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0

    ; Collect Image Tuning: PAGE_PICTURE && group != HDR && not mode/brightness/contrast
    xor edi, edi
    xor ebx, ebx
    mov esi, DWORD PTR [r12 + MONITOR_REC.mon_feat_cnt]
@t_lp:
    cmp ebx, esi
    jae @t_draw
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @t_nxt
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_page], PAGE_PICTURE
    jne @t_nxt
    cmp DWORD PTR [rcx + FEATURE_DEF.fdef_group], GRP_HDR
    je @t_nxt
    movzx eax, BYTE PTR [rcx + FEATURE_DEF.fdef_code]
    cmp al, VCP_MODE
    je @t_nxt
    cmp al, VCP_BRIGHTNESS
    je @t_nxt
    cmp al, VCP_CONTRAST
    je @t_nxt
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@t_nxt:
    inc ebx
    jmp @t_lp
@t_draw:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_tuning
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0

    ; HDR Card (OS HDR switch + monitor HDR Mode if present)
    ; Find HDR feature index
    mov edi, -1
    xor ebx, ebx
@fh_lp:
    cmp ebx, esi
    jae @hdr_card
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @fh_nxt
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp DWORD PTR [rcx + FEATURE_DEF.fdef_group], GRP_HDR
    jne @fh_nxt
    mov edi, ebx
    jmp @hdr_card
@fh_nxt:
    inc ebx
    jmp @fh_lp

@hdr_card:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_hdr
    call ui_draw_card_header
    movss xmm7, xmm0

    movss xmm3, DWORD PTR f_64
    cmp edi, -1
    je @hb_box
    addss xmm3, DWORD PTR f_64
@hb_box:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_card_box

    ; Row 1: OS HDR switch
    call theme_get_palette
    mov ebx, DWORD PTR [rax + THEME_PALETTE.pal_subtle]
    lea rcx, s_os_hdr_h
    cmp BYTE PTR [r12 + MONITOR_REC.mon_os_hdr_sup], 0
    jne @osh_txt
    lea rcx, s_os_hdr_no
@osh_txt:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_os_hdr
    mov QWORD PTR [rsp + 32], rcx
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [r12 + MONITOR_REC.mon_os_hdr_on]
    movzx r9d, BYTE PTR [r12 + MONITOR_REC.mon_os_hdr_sup]
    xor r9d, 1          ; disabled if !hdr_sup
    mov DWORD PTR [rsp + 32], HIT_OS_SW
    mov DWORD PTR [rsp + 40], 0     ; id=0: OS HDR
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64

    cmp edi, -1
    je @hdr_end
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    mov r9d, edi
    mov QWORD PTR [rsp + 32], r12
    call ui_draw_feature_row
    addss xmm7, xmm0
@hdr_end:
    addss xmm7, DWORD PTR f_24

    ; Compare & Sync Card
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_cmp
    call ui_draw_card_header
    movss xmm7, xmm0

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_64
    call ui_draw_card_box

    call theme_get_palette
    mov ebx, DWORD PTR [rax + THEME_PALETTE.pal_subtle]
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_cmp_lbl
    lea rax, s_cmp_hint
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    lea rax, s_cmp_prev
    xor ecx, ecx
    cmp BYTE PTR [r12 + MONITOR_REC.mon_comparing], 0
    je @cmp_b
    lea rax, s_cmp_rest
    mov ecx, 1
@cmp_b:
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_130
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_130
    movss xmm3, DWORD PTR f_32
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ecx
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_COMPARE_BTN
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

@done:
    movss xmm0, xmm7
    movdqu xmm6, XMMWORD PTR [rsp + 320]
    movdqu xmm7, XMMWORD PTR [rsp + 336]
    movdqu xmm8, XMMWORD PTR [rsp + 352]
    add rsp, 384
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_page_picture ENDP

; --- GENERIC MONITOR PAGE (Color, Gaming, Inputs) ---
ui_page_generic PROC
    ; xmm0=cx, xmm1=cy, xmm2=cw, r9d=page_id
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    sub rsp, 384        ; 6 pushes(48)+8+384 = 440 -> make 392 (48+8+392=448=16*28)
    add rsp, 384
    sub rsp, 392
    movdqu XMMWORD PTR [rsp + 336], xmm6
    movdqu XMMWORD PTR [rsp + 352], xmm7
    movdqu XMMWORD PTR [rsp + 368], xmm8

    movss xmm6, xmm0
    movss xmm7, xmm1
    movss xmm8, xmm2
    mov r14d, r9d       ; page_id

    call get_active_mon_ptr
    mov r12, rax
    test r12, r12
    jz @done

    ; Split Gaming into Gaming (GRP_GAMING) + GamePlus (GRP_GAMEPLUS); Inputs into Input (GRP_SYSTEM) + PIP (GRP_PIP)
    cmp r14d, PAGE_GAMING
    je @do_gaming
    cmp r14d, PAGE_INPUTS
    je @do_inputs

    ; Color (or other single-section page): collect all supported on this page
    xor edi, edi
    xor ebx, ebx
    mov esi, DWORD PTR [r12 + MONITOR_REC.mon_feat_cnt]
@g_lp:
    cmp ebx, esi
    jae @g_draw
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @g_nxt
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_page], r14b
    jne @g_nxt
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@g_nxt:
    inc ebx
    jmp @g_lp
@g_draw:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0
    jmp @done

@do_gaming:
    ; Card 1: GRP_GAMING (no header), Card 2: GRP_GAMEPLUS ("GAMEPLUS")
    xor edi, edi
    xor ebx, ebx
    mov esi, DWORD PTR [r12 + MONITOR_REC.mon_feat_cnt]
@gm1:
    cmp ebx, esi
    jae @gm1_d
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @gm1_n
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp DWORD PTR [rcx + FEATURE_DEF.fdef_group], GRP_GAMING
    jne @gm1_n
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@gm1_n:
    inc ebx
    jmp @gm1
@gm1_d:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0

    xor edi, edi
    xor ebx, ebx
@gm2:
    cmp ebx, esi
    jae @gm2_d
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @gm2_n
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp DWORD PTR [rcx + FEATURE_DEF.fdef_group], GRP_GAMEPLUS
    jne @gm2_n
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@gm2_n:
    inc ebx
    jmp @gm2
@gm2_d:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_gp
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0
    jmp @done

@do_inputs:
    xor edi, edi
    xor ebx, ebx
    mov esi, DWORD PTR [r12 + MONITOR_REC.mon_feat_cnt]
@in1:
    cmp ebx, esi
    jae @in1_d
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @in1_n
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_page], PAGE_INPUTS
    jne @in1_n
    cmp DWORD PTR [rcx + FEATURE_DEF.fdef_group], GRP_PIP
    je @in1_n
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@in1_n:
    inc ebx
    jmp @in1
@in1_d:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_input
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0

    xor edi, edi
    xor ebx, ebx
@in2:
    cmp ebx, esi
    jae @in2_d
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @in2_n
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp DWORD PTR [rcx + FEATURE_DEF.fdef_group], GRP_PIP
    jne @in2_n
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@in2_n:
    inc ebx
    jmp @in2
@in2_d:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_pip
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0

@done:
    movss xmm0, xmm7
    movdqu xmm6, XMMWORD PTR [rsp + 336]
    movdqu xmm7, XMMWORD PTR [rsp + 352]
    movdqu xmm8, XMMWORD PTR [rsp + 368]
    add rsp, 392
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_page_generic ENDP

; --- OLED CARE PAGE ---
ui_page_oled PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 384
    movdqu XMMWORD PTR [rsp + 320], xmm6
    movdqu XMMWORD PTR [rsp + 336], xmm7
    movdqu XMMWORD PTR [rsp + 352], xmm8

    movss xmm6, xmm0
    movss xmm7, xmm1
    movss xmm8, xmm2
    call get_active_mon_ptr
    mov r12, rax
    test r12, r12
    jz @done

    ; Card 1: PANEL USAGE & TARGET MODE
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_oled_top
    call ui_draw_card_header
    movss xmm7, xmm0

    ; Find usage-hours feature (0xC0)
    mov edi, -1
    xor ebx, ebx
    mov esi, DWORD PTR [r12 + MONITOR_REC.mon_feat_cnt]
@fu_lp:
    cmp ebx, esi
    jae @fu_done
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_code], VCP_USAGE_HOURS
    jne @fu_n
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @fu_n
    mov edi, ebx
    jmp @fu_done
@fu_n:
    inc ebx
    jmp @fu_lp
@fu_done:

    movss xmm3, DWORD PTR f_64
    cmp edi, -1
    je @ol_box
    addss xmm3, DWORD PTR f_64
@ol_box:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_card_box

    call theme_get_palette
    mov ebx, DWORD PTR [rax + THEME_PALETTE.pal_subtle]
    mov r13d, DWORD PTR [rax + THEME_PALETTE.pal_text]

    cmp edi, -1
    je @ol_tm
    ; Usage time row
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_usage_lbl
    lea rax, s_usage_hint
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    mov rax, rdi
    shl rax, 7
    lea rcx, [r12 + MONITOR_REC.mon_feats + rax + LIVE_FEAT.lf_text]
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_420
    movss DWORD PTR [rsp + 240 + 0], xmm0
    movss DWORD PTR [rsp + 240 + 4], xmm7
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss DWORD PTR [rsp + 240 + 8], xmm0
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_64
    movss DWORD PTR [rsp + 240 + 12], xmm1
    mov rdx, QWORD PTR g_tf_num_rgt
    mov r8d, r13d
    lea r9, [rsp + 240]
    call d2d_draw_text
    addss xmm7, DWORD PTR f_64
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider

@ol_tm:
    ; OLED Target Mode switch
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_tm_lbl
    lea rax, s_tm_hint
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_target_mode]
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_SETTING_SW
    mov DWORD PTR [rsp + 40], 10    ; target_mode
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    ; Card 2: PROTECTION (non-force OLED features)
    xor edi, edi
    xor ebx, ebx
@op_lp:
    cmp ebx, esi
    jae @op_draw
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @op_n
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_page], PAGE_OLED
    jne @op_n
    test BYTE PTR [rcx + FEATURE_DEF.fdef_flags], FF_FORCE
    jnz @op_n
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@op_n:
    inc ebx
    jmp @op_lp
@op_draw:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_prot
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0

    ; Card 3: PANEL MAINTENANCE (Pixel Cleaning)
    xor edi, edi
    xor ebx, ebx
@om_lp:
    cmp ebx, esi
    jae @om_draw
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @om_n
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_page], PAGE_OLED
    jne @om_n
    test BYTE PTR [rcx + FEATURE_DEF.fdef_flags], FF_FORCE
    jz @om_n
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@om_n:
    inc ebx
    jmp @om_lp
@om_draw:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_maint
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0

@done:
    movss xmm0, xmm7
    movdqu xmm6, XMMWORD PTR [rsp + 320]
    movdqu xmm7, XMMWORD PTR [rsp + 336]
    movdqu xmm8, XMMWORD PTR [rsp + 352]
    add rsp, 384
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_page_oled ENDP

; --- SYSTEM PAGE ---
ui_page_system PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 384
    movdqu XMMWORD PTR [rsp + 320], xmm6
    movdqu XMMWORD PTR [rsp + 336], xmm7
    movdqu XMMWORD PTR [rsp + 352], xmm8

    movss xmm6, xmm0
    movss xmm7, xmm1
    movss xmm8, xmm2
    call get_active_mon_ptr
    mov r12, rax
    test r12, r12
    jz @os_card

    ; System VCPs
    xor edi, edi
    xor ebx, ebx
    mov esi, DWORD PTR [r12 + MONITOR_REC.mon_feat_cnt]
@sy1:
    cmp ebx, esi
    jae @sy1_d
    mov rax, rbx
    shl rax, 7
    lea r13, [r12 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [r13 + LIVE_FEAT.lf_supported], 0
    je @sy1_n
    mov rcx, QWORD PTR [r13 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_page], PAGE_SYSTEM
    jne @sy1_n
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_code], VCP_TABLE_VERSION
    je @sy1_n
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_code], VCP_OSD_OPERATE
    je @sy1_n
    mov DWORD PTR [rsp + 64 + rdi * 4], ebx
    inc edi
@sy1_n:
    inc ebx
    jmp @sy1
@sy1_d:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], r12
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 40], rax
    mov DWORD PTR [rsp + 48], edi
    call ui_draw_feat_card
    movss xmm7, xmm0

    ; Device Info Card (Resolution & Refresh + Serial)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_dev_info
    call ui_draw_card_header
    movss xmm7, xmm0

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_64
    call ui_draw_card_box

    ; Format "Serial: <serial>" into [rsp+200]
    lea rcx, [rsp + 200]
    lea rdx, s_ser_pfx
    mov r8d, 96
    call asm_strcpy
    lea rcx, [rsp + 200]
    lea rdx, [r12 + MONITOR_REC.mon_serial]
    mov r8d, 96
    call asm_strcat

    call theme_get_palette
    mov ebx, DWORD PTR [rax + THEME_PALETTE.pal_subtle]
    mov r13d, DWORD PTR [rax + THEME_PALETTE.pal_text]

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_res_lbl
    lea rax, [rsp + 200]
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    ; Format "<W>x<H> @ <Hz>Hz (<rot>°)" into g_fmt_buf
    mov ecx, DWORD PTR [r12 + MONITOR_REC.mon_os_w]
    lea rdx, g_fmt_buf
    call asm_u32_to_str
    lea rcx, g_fmt_buf
    lea rdx, s_x_sep
    mov r8d, 120
    call asm_strcat
    lea rcx, g_fmt_buf
    call asm_strlen
    mov ecx, DWORD PTR [r12 + MONITOR_REC.mon_os_h]
    lea rdx, g_fmt_buf
    add rdx, rax
    call asm_u32_to_str
    lea rcx, g_fmt_buf
    lea rdx, s_at_sep
    mov r8d, 120
    call asm_strcat
    lea rcx, g_fmt_buf
    call asm_strlen
    mov ecx, DWORD PTR [r12 + MONITOR_REC.mon_os_hz]
    lea rdx, g_fmt_buf
    add rdx, rax
    call asm_u32_to_str
    lea rcx, g_fmt_buf
    lea rdx, s_hz_sep
    mov r8d, 120
    call asm_strcat
    lea rcx, g_fmt_buf
    call asm_strlen
    mov ecx, DWORD PTR [r12 + MONITOR_REC.mon_os_rot]
    lea rdx, g_fmt_buf
    add rdx, rax
    call asm_u32_to_str
    lea rcx, g_fmt_buf
    lea rdx, s_deg_end
    mov r8d, 120
    call asm_strcat

    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_420
    movss DWORD PTR [rsp + 280 + 0], xmm0
    movss DWORD PTR [rsp + 280 + 4], xmm7
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss DWORD PTR [rsp + 280 + 8], xmm0
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_64
    movss DWORD PTR [rsp + 280 + 12], xmm1
    lea rcx, g_fmt_buf
    mov rdx, QWORD PTR g_tf_num_rgt
    mov r8d, r13d
    lea r9, [rsp + 280]
    call d2d_draw_text
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

@os_card:
    ; OS Integration & Rotation Card (3 rows: Orientation, Taskbar Auto-Hide, OS Light/Dark Theme)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_os_int
    call ui_draw_card_header
    movss xmm7, xmm0

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_64
    addss xmm3, DWORD PTR f_64
    addss xmm3, DWORD PTR f_64      ; 192px
    call ui_draw_card_box

    call theme_get_palette
    mov ebx, DWORD PTR [rax + THEME_PALETTE.pal_subtle]

    ; Row 1: Display Orientation
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_orient_lbl
    lea rax, s_orient_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    xor eax, eax
    test r12, r12
    jz @rot_s
    mov eax, DWORD PTR [r12 + MONITOR_REC.mon_os_rot]
    mov ecx, 90
    xor edx, edx
    div ecx
@rot_s:
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    lea r8, g_rot_labels
    mov r9d, 4
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], HIT_OS_SEG
    mov DWORD PTR [rsp + 56], 0
    call ui_draw_segmented
    addss xmm7, DWORD PTR f_64

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider

    ; Row 2: Windows Taskbar Auto-Hide
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_tb_lbl
    lea rax, s_tb_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR g_os_taskbar_hide
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_OS_SW
    mov DWORD PTR [rsp + 40], 1     ; id=1: Taskbar Auto-Hide
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider

    ; Row 3: OS Light / Dark Theme
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_osth_lbl
    lea rax, s_osth_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text

    ; Apps button (rightmost 104px), System button (left of it 110px)
    lea rax, s_app_dk
    cmp BYTE PTR g_os_app_light, 0
    je @ap_b
    lea rax, s_app_lt
@ap_b:
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_110
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_110
    movss xmm3, DWORD PTR f_32
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_OS_BTN
    mov DWORD PTR [rsp + 64], 1     ; toggle app light
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    lea rax, s_sys_dk
    cmp BYTE PTR g_os_sys_light, 0
    je @sy_b
    lea rax, s_sys_lt
@sy_b:
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_110
    subss xmm0, DWORD PTR f_8
    subss xmm0, DWORD PTR f_110
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_110
    movss xmm3, DWORD PTR f_32
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_OS_BTN
    mov DWORD PTR [rsp + 64], 0     ; toggle sys light
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    movss xmm0, xmm7
    movdqu xmm6, XMMWORD PTR [rsp + 320]
    movdqu xmm7, XMMWORD PTR [rsp + 336]
    movdqu xmm8, XMMWORD PTR [rsp + 352]
    add rsp, 384
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_page_system ENDP

; --- PROFILES PAGE ---
ui_page_profiles PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 192        ; 4 pushes(32)+8+192 = 232 -> make 200 (32+8+200=240)
    add rsp, 192
    sub rsp, 200
    movdqu XMMWORD PTR [rsp + 144], xmm6
    movdqu XMMWORD PTR [rsp + 160], xmm7
    movdqu XMMWORD PTR [rsp + 176], xmm8

    movss xmm6, xmm0
    movss xmm7, xmm1
    movss xmm8, xmm2
    call theme_get_palette
    mov rdi, rax

    ; Card 1: SAVED PROFILES
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_prof
    call ui_draw_card_header
    movss xmm7, xmm0

    ; Height = 56 (input row) + profile_cnt*64 + 64 (DWC switch)
    mov eax, DWORD PTR g_profile_cnt
    inc eax
    cvtsi2ss xmm3, eax
    mulss xmm3, DWORD PTR f_64
    addss xmm3, DWORD PTR f_56
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_card_box

    ; Row 0: TextInput + Save current settings button
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss xmm2, xmm8
    subss xmm2, DWORD PTR f_208
    movss xmm3, DWORD PTR f_32
    mov eax, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_base]
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    cmp DWORD PTR g_input_focused, 0
    je @pi_br
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
@pi_br:
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss xmm2, xmm8
    subss xmm2, DWORD PTR f_208
    movss xmm3, DWORD PTR f_32
    mov ecx, DWORD PTR f_6
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    mov ecx, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], ecx
    call d2d_stroke_rrect

    ; Text or placeholder
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_26
    movss DWORD PTR [rsp + 96 + 0], xmm0
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss DWORD PTR [rsp + 96 + 4], xmm1
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_200
    movss DWORD PTR [rsp + 96 + 8], xmm0
    addss xmm1, DWORD PTR f_32
    movss DWORD PTR [rsp + 96 + 12], xmm1

    lea rcx, g_prof_input
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    cmp DWORD PTR g_prof_input_len, 0
    jne @pi_t
    lea rcx, s_prof_ph
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_muted]
@pi_t:
    mov rdx, QWORD PTR g_tf_num_reg
    lea r9, [rsp + 96]
    call d2d_draw_text

    ; Input hit region
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss xmm2, xmm8
    subss xmm2, DWORD PTR f_208
    movss xmm3, DWORD PTR f_32
    mov DWORD PTR [rsp + 32], HIT_PROFILE_INPUT
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    call ui_push_hit

    ; Save button (168px)
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_188
    addss xmm0, DWORD PTR f_4
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss xmm2, DWORD PTR f_16
    addss xmm2, DWORD PTR f_138
    addss xmm2, DWORD PTR f_14      ; 168px
    movss xmm3, DWORD PTR f_32
    lea rax, s_prof_save
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 1     ; Primary
    xor eax, eax
    cmp DWORD PTR g_monitor_count, 0
    sete al
    mov DWORD PTR [rsp + 48], eax
    mov DWORD PTR [rsp + 56], HIT_PROFILE_SAVE
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button
    addss xmm7, DWORD PTR f_56

    ; Saved profile rows
    xor ebx, ebx
@pr_lp:
    cmp ebx, DWORD PTR g_profile_cnt
    jae @pr_dwc
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider

    mov rax, rbx
    imul rax, rax, SIZEOF PROFILE_ENTRY
    lea r12, g_profiles
    add r12, rax

    lea rcx, g_fmt_buf
    lea rdx, s_prof_saved
    mov r8d, 120
    call asm_strcpy
    lea rcx, g_fmt_buf
    lea rdx, [r12 + PROFILE_ENTRY.prof_model]
    mov r8d, 120
    call asm_strcat

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, [r12 + PROFILE_ENTRY.prof_name]
    lea rax, g_fmt_buf
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text

    ; Delete (68px) + Apply (64px)
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_68
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_68
    movss xmm3, DWORD PTR f_32
    lea rax, s_prof_del
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 2     ; Danger
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_PROFILE_DEL
    mov DWORD PTR [rsp + 64], ebx
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_68
    subss xmm0, DWORD PTR f_6
    subss xmm0, DWORD PTR f_64
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_64
    movss xmm3, DWORD PTR f_32
    lea rax, s_prof_apply
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 1     ; Primary
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_PROFILE_APPLY
    mov DWORD PTR [rsp + 64], ebx
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    addss xmm7, DWORD PTR f_64
    inc ebx
    jmp @pr_lp

@pr_dwc:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_prof_dwc
    lea rax, s_prof_dwc_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_export_dwc]
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_SETTING_SW
    mov DWORD PTR [rsp + 40], 11
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    ; Card 2: DAY / NIGHT SCHEDULE
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_sched
    call ui_draw_card_header
    movss xmm7, xmm0
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_64
    call ui_draw_card_box
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_sched_on
    lea rax, s_sched_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_sched_enabled]
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_SCHED_SW
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    ; Card 3: AUTOMATIC PICTURE MODE (AppSync)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_appsync
    call ui_draw_card_header
    movss xmm7, xmm0
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_64
    addss xmm3, DWORD PTR f_64
    call ui_draw_card_box
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_appsync_on
    lea rax, s_appsync_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_appsync_enabled]
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_APPSYNC_SW
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_appsync_mon
    lea rax, s_appsync_mon_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_appsync_on_mon]
    movzx r9d, BYTE PTR [g_settings + GUI_SETTINGS.set_appsync_enabled]
    xor r9d, 1
    mov DWORD PTR [rsp + 32], HIT_APPSYNC_SW
    mov DWORD PTR [rsp + 40], 1
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    movss xmm0, xmm7
    movdqu xmm6, XMMWORD PTR [rsp + 144]
    movdqu xmm7, XMMWORD PTR [rsp + 160]
    movdqu xmm8, XMMWORD PTR [rsp + 176]
    add rsp, 200
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_page_profiles ENDP

; --- HOTKEYS PAGE ---
ui_page_hotkeys PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 192        ; 5 pushes(40)+8+192 = 240 (16*15)
    movdqu XMMWORD PTR [rsp + 128], xmm6
    movdqu XMMWORD PTR [rsp + 144], xmm7
    movdqu XMMWORD PTR [rsp + 160], xmm8

    movss xmm6, xmm0
    movss xmm7, xmm1
    movss xmm8, xmm2
    call theme_get_palette
    mov rdi, rax
    movzx r12d, BYTE PTR [g_settings + GUI_SETTINGS.set_hk_enabled]
    mov r13d, r12d
    xor r13d, 1         ; disabled = !hk_enabled

    ; Card 1: HOTKEYS & EZ OSD (5 rows x 64 = 320px)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_hk_gen
    call ui_draw_card_header
    movss xmm7, xmm0
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_320
    call ui_draw_card_box

    ; Row 1: Enable global hotkeys
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_hk_en
    lea rax, s_hk_en_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    mov r8d, r12d
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_HK_SW
    mov DWORD PTR [rsp + 40], 100
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64

    ; Row 2: Target under cursor
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_hk_cur
    lea rax, s_hk_cur_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_hk_cursor]
    mov r9d, r13d
    mov DWORD PTR [rsp + 32], HIT_HK_SW
    mov DWORD PTR [rsp + 40], 101
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64

    ; Row 3: EZ OSD keyboard navigation
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_hk_ez
    lea rax, s_hk_ez_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_hk_ez_nav]
    mov r9d, r13d
    mov DWORD PTR [rsp + 32], HIT_HK_SW
    mov DWORD PTR [rsp + 40], 102
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64

    ; Row 4: Gamepad EZ OSD
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_hk_gp
    lea rax, s_hk_gp_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_hk_gamepad]
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_HK_SW
    mov DWORD PTR [rsp + 40], 103
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64

    ; Row 5: Reset Defaults
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_hk_rst
    lea rax, s_hk_rst_h
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_130
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_130
    movss xmm3, DWORD PTR f_32
    lea rax, s_btn_rst_def
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_HK_RESET
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    ; Card 2: ACTION BINDINGS (21 rows x 58px)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_hk_bind
    call ui_draw_card_header
    movss xmm7, xmm0
    mov eax, MAX_HOTKEYS
    cvtsi2ss xmm3, eax
    mulss xmm3, DWORD PTR f_58
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_card_box

    xor ebx, ebx
@hk_lp:
    cmp ebx, MAX_HOTKEYS
    jae @hk_done
    test ebx, ebx
    jz @hk_nd
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
@hk_nd:
    mov rax, rbx
    imul rax, rax, SIZEOF HOTKEY_BINDING
    lea rsi, g_hotkeys
    add rsi, rax

    ; Label
    lea rax, g_hk_labels
    mov r9, QWORD PTR [rax + rbx * 8]
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_58
    mov QWORD PTR [rsp + 32], 0
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text

    ; Right-to-left controls: Switch(40), KeyBtn(84), Shift(54), Alt(44), Ctrl(48)
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_28
    movzx r8d, BYTE PTR [rsi + HOTKEY_BINDING.hk_enabled]
    mov r9d, r13d
    mov DWORD PTR [rsp + 32], HIT_HK_SW
    mov DWORD PTR [rsp + 40], ebx
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch

    ; Key button (cycles key on click)
    mov eax, DWORD PTR [rsi + HOTKEY_BINDING.hk_key_idx]
    lea rcx, g_hk_key_names
    mov rcx, QWORD PTR [rcx + rax * 8]
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_40
    subss xmm0, DWORD PTR f_8
    subss xmm0, DWORD PTR f_84
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss xmm2, DWORD PTR f_84
    movss xmm3, DWORD PTR f_32
    mov QWORD PTR [rsp + 32], rcx
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], r13d
    mov DWORD PTR [rsp + 56], HIT_HK_KEY_DD
    mov DWORD PTR [rsp + 64], ebx
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    ; Shift / Alt / Ctrl modifier toggles
    movzx eax, BYTE PTR [rsi + HOTKEY_BINDING.hk_shift]
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_208
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss xmm2, DWORD PTR f_56
    movss xmm3, DWORD PTR f_32
    lea rcx, s_shift
    mov QWORD PTR [rsp + 32], rcx
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], r13d
    mov DWORD PTR [rsp + 56], HIT_HK_MOD
    mov DWORD PTR [rsp + 64], ebx
    mov DWORD PTR [rsp + 72], 2
    call ui_draw_button

    movzx eax, BYTE PTR [rsi + HOTKEY_BINDING.hk_alt]
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_208
    subss xmm0, DWORD PTR f_56
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss xmm2, DWORD PTR f_48
    movss xmm3, DWORD PTR f_32
    lea rcx, s_alt
    mov QWORD PTR [rsp + 32], rcx
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], r13d
    mov DWORD PTR [rsp + 56], HIT_HK_MOD
    mov DWORD PTR [rsp + 64], ebx
    mov DWORD PTR [rsp + 72], 1
    call ui_draw_button

    movzx eax, BYTE PTR [rsi + HOTKEY_BINDING.hk_ctrl]
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_208
    subss xmm0, DWORD PTR f_110
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_12
    movss xmm2, DWORD PTR f_48
    movss xmm3, DWORD PTR f_32
    lea rcx, s_ctrl
    mov QWORD PTR [rsp + 32], rcx
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], r13d
    mov DWORD PTR [rsp + 56], HIT_HK_MOD
    mov DWORD PTR [rsp + 64], ebx
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    addss xmm7, DWORD PTR f_58
    inc ebx
    jmp @hk_lp

@hk_done:
    addss xmm7, DWORD PTR f_24
    movss xmm0, xmm7
    movdqu xmm6, XMMWORD PTR [rsp + 128]
    movdqu xmm7, XMMWORD PTR [rsp + 144]
    movdqu xmm8, XMMWORD PTR [rsp + 160]
    add rsp, 192
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_page_hotkeys ENDP

; --- SETTINGS PAGE ---
ui_page_settings PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 160        ; 3 pushes(24)+8+160 = 192 (16*12)
    movdqu XMMWORD PTR [rsp + 96], xmm6
    movdqu XMMWORD PTR [rsp + 112], xmm7
    movdqu XMMWORD PTR [rsp + 128], xmm8

    movss xmm6, xmm0
    movss xmm7, xmm1
    movss xmm8, xmm2
    call theme_get_palette
    mov rdi, rax
    mov ebx, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]

    ; Card 1: APPEARANCE & LANGUAGE (4 rows x 64 = 256px)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_set_app
    call ui_draw_card_header
    movss xmm7, xmm0

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_64
    addss xmm3, xmm3
    addss xmm3, xmm3                ; 256px
    call ui_draw_card_box

    ; Row 1: App Theme (6-way segmented)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_theme
    lea rax, s_set_theme_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    lea r8, g_theme_labels
    mov r9d, 6
    mov eax, DWORD PTR [g_settings + GUI_SETTINGS.set_theme]
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], HIT_SETTING_SEG
    mov DWORD PTR [rsp + 56], 0     ; id=0: Theme
    call ui_draw_segmented
    addss xmm7, DWORD PTR f_64

    ; Row 2: Text Rendering (3-way segmented)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_text
    lea rax, s_set_text_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    lea r8, g_text_labels
    mov r9d, 3
    mov eax, DWORD PTR [g_settings + GUI_SETTINGS.set_text_mode]
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], HIT_SETTING_SEG
    mov DWORD PTR [rsp + 56], 1     ; id=1: Text Rendering
    call ui_draw_segmented
    addss xmm7, DWORD PTR f_64

    ; Row 3: Language dropdown
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_lang
    lea rax, s_set_lang_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    xor eax, eax
    cmp DWORD PTR g_open_dd_kind, HIT_SETTING_DD
    sete al
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_lang]
    lea rdx, g_lang_labels
    mov r9, QWORD PTR [rdx + rcx * 8]
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movss xmm2, DWORD PTR f_200
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], HIT_SETTING_DD
    mov DWORD PTR [rsp + 56], 0     ; id=0: Language
    call ui_draw_dropdown
    addss xmm7, DWORD PTR f_64

    ; Row 4: Sync Monitor OSD Language
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_osdl
    lea rax, s_set_osdl_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_sync_osd_lang]
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_SETTING_SW
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    ; Card 2: BEHAVIOR & POWER (4 rows x 64 = 256px)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_set_beh
    call ui_draw_card_header
    movss xmm7, xmm0

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_64
    addss xmm3, xmm3
    addss xmm3, xmm3
    call ui_draw_card_box

    ; Row 1: Launch at login
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_auto
    lea rax, s_set_auto_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_autostart]
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_SETTING_SW
    mov DWORD PTR [rsp + 40], 1
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64

    ; Row 2: Sync brightness across monitors
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_syncb
    lea rax, s_set_syncb_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, BYTE PTR [g_settings + GUI_SETTINGS.set_sync_bright]
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], HIT_SETTING_SW
    mov DWORD PTR [rsp + 40], 2
    mov DWORD PTR [rsp + 48], 0
    call ui_draw_switch
    addss xmm7, DWORD PTR f_64

    ; Row 3: Idle dimming (OLED)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_idle
    lea rax, s_set_idle_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movzx ecx, WORD PTR [g_settings + GUI_SETTINGS.set_idle_mins]
    xor eax, eax
    cmp ecx, 5
    jne @id10
    mov eax, 1
    jmp @id_d
@id10:
    cmp ecx, 10
    jne @id15
    mov eax, 2
    jmp @id_d
@id15:
    cmp ecx, 15
    jne @id30
    mov eax, 3
    jmp @id_d
@id30:
    cmp ecx, 30
    jne @id_d
    mov eax, 4
@id_d:
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    lea r8, g_idle_labels
    mov r9d, 5
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], HIT_SETTING_SEG
    mov DWORD PTR [rsp + 56], 2     ; id=2: Idle dimming
    call ui_draw_segmented
    addss xmm7, DWORD PTR f_64

    ; Row 4: Idle dim target brightness slider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    xor esi, esi
    cmp WORD PTR [g_settings + GUI_SETTINGS.set_idle_mins], 0
    sete sil                        ; disabled if idle_mins == 0
    lea rax, s_set_idlel_on
    test esi, esi
    jz @il_h
    lea rax, s_set_idlel_off
@il_h:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_idlel
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movzx ecx, WORD PTR [g_settings + GUI_SETTINGS.set_idle_level]
    lea rdx, g_fmt_buf
    call asm_u32_to_str
    lea rcx, g_fmt_buf
    lea rdx, s_pct_sfx
    mov r8d, 32
    call asm_strcat
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    movzx r8d, WORD PTR [g_settings + GUI_SETTINGS.set_idle_level]
    mov r9d, 50
    lea rax, g_fmt_buf
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], esi
    mov DWORD PTR [rsp + 48], HIT_SETTING_SLIDER
    mov DWORD PTR [rsp + 56], 0
    call ui_draw_slider
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    ; Card 3: ADVANCED & DIAGNOSTICS (5 rows x 64 = 320px)
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    lea r9, s_sec_set_adv
    call ui_draw_card_header
    movss xmm7, xmm0

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_320
    call ui_draw_card_box

    ; Row 1: AppSync poll interval
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_poll
    lea rax, s_set_poll_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_appsync_poll_ms]
    mov eax, 1
    cmp ecx, 1000
    jne @p3
    xor eax, eax
    jmp @p_d
@p3:
    cmp ecx, 3000
    jne @p5
    mov eax, 2
    jmp @p_d
@p5:
    cmp ecx, 5000
    jne @p_d
    mov eax, 3
@p_d:
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    lea r8, g_poll_labels
    mov r9d, 4
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], HIT_SETTING_SEG
    mov DWORD PTR [rsp + 56], 3     ; id=3: Poll ms
    call ui_draw_segmented
    addss xmm7, DWORD PTR f_64

    ; Row 2: DDC/CI timing
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_mult
    lea rax, s_set_mult_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_sleep_mult_x10]
    xor eax, eax
    cmp ecx, 15
    jne @m20
    mov eax, 1
    jmp @m_d
@m20:
    cmp ecx, 20
    jne @m30
    mov eax, 2
    jmp @m_d
@m30:
    cmp ecx, 30
    jne @m_d
    mov eax, 3
@m_d:
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_32
    lea r8, g_mult_labels
    mov r9d, 4
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], HIT_SETTING_SEG
    mov DWORD PTR [rsp + 56], 4     ; id=4: Sleep mult
    call ui_draw_segmented
    addss xmm7, DWORD PTR f_64

    ; Row 3: Support report
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_rep
    lea rax, s_set_rep_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_110
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_110
    movss xmm3, DWORD PTR f_32
    lea rax, s_btn_report
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    xor eax, eax
    cmp DWORD PTR g_monitor_count, 0
    sete al
    mov DWORD PTR [rsp + 48], eax
    mov DWORD PTR [rsp + 56], HIT_SETTING_BTN
    mov DWORD PTR [rsp + 64], 0     ; Copy report
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button
    addss xmm7, DWORD PTR f_64

    ; Row 4: About / GitHub
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_ver
    lea rax, s_set_ver_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_110
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_110
    movss xmm3, DWORD PTR f_32
    lea rax, s_btn_github
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 1     ; Primary
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_SETTING_BTN
    mov DWORD PTR [rsp + 64], 1     ; Open GitHub
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button
    addss xmm7, DWORD PTR f_64

    ; Row 5: Quit AsusDisplay
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_draw_row_divider
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_64
    lea r9, s_set_quit
    lea rax, s_set_quit_h
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], ebx
    call ui_draw_row_text
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_68
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_16
    movss xmm2, DWORD PTR f_68
    movss xmm3, DWORD PTR f_32
    lea rax, s_btn_quit
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_SETTING_BTN
    mov DWORD PTR [rsp + 64], 2     ; Quit
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button
    addss xmm7, DWORD PTR f_64
    addss xmm7, DWORD PTR f_24

    movss xmm0, xmm7
    movdqu xmm6, XMMWORD PTR [rsp + 96]
    movdqu xmm7, XMMWORD PTR [rsp + 112]
    movdqu xmm8, XMMWORD PTR [rsp + 128]
    add rsp, 160
    pop rdi
    pop rsi
    pop rbx
    ret
ui_page_settings ENDP

; =============================================================================
; Overlay Layers: Open Dropdown Menu, Unsaved Changes Footer, Toast, Modals
; =============================================================================

ui_render_open_dropdown PROC
    cmp DWORD PTR g_open_dd_kind, 0
    je @ret
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    sub rsp, 168        ; 6 pushes(48)+8+168 = 224 (16*14)
    movdqu XMMWORD PTR [rsp + 96], xmm6
    movdqu XMMWORD PTR [rsp + 112], xmm7
    movdqu XMMWORD PTR [rsp + 128], xmm8
    movdqu XMMWORD PTR [rsp + 144], xmm9

    call theme_get_palette
    mov rdi, rax

    ; Determine options count & selected index
    xor r12d, r12d      ; count
    mov r13d, -1        ; selected idx
    xor r14, r14        ; LIVE_FEAT* (if HIT_DROPDOWN)

    cmp DWORD PTR g_open_dd_kind, HIT_SETTING_DD
    je @lang_opts
    cmp DWORD PTR g_open_dd_kind, HIT_DROPDOWN
    jne @done

    call get_active_mon_ptr
    test rax, rax
    jz @done
    mov ecx, DWORD PTR g_open_dd_id
    cmp ecx, DWORD PTR [rax + MONITOR_REC.mon_feat_cnt]
    jae @done
    shl rcx, 7
    lea r14, [rax + MONITOR_REC.mon_feats + rcx]
    movzx r12d, WORD PTR [r14 + LIVE_FEAT.lf_avail_cnt]
    movsx r13d, BYTE PTR [r14 + LIVE_FEAT.lf_choice_idx]
    jmp @draw_popup

@lang_opts:
    mov r12d, 12
    mov r13d, DWORD PTR [g_settings + GUI_SETTINGS.set_lang]

@draw_popup:
    test r12d, r12d
    jz @done
    cmp r12d, 12
    jbe @cnt_ok
    mov r12d, 12
@cnt_ok:
    movss xmm6, DWORD PTR [g_dd_rect + D2D1_RECT_F.rc_l] ; x
    movss xmm7, DWORD PTR [g_dd_rect + D2D1_RECT_F.rc_t] ; y
    movss xmm8, DWORD PTR [g_dd_rect + D2D1_RECT_F.rc_r] ; w

    ; Popup height = count * 30 + 8
    cvtsi2ss xmm9, r12d
    mulss xmm9, DWORD PTR f_30
    addss xmm9, DWORD PTR f_8

    ; Clamp inside window bottom!
    movss xmm0, xmm7
    addss xmm0, xmm9
    movss xmm1, DWORD PTR g_win_h
    subss xmm1, DWORD PTR f_12
    ucomiss xmm0, xmm1
    jbe @pos_ok
    movss xmm7, xmm1
    subss xmm7, xmm9
@pos_ok:

    ; Background + border
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, xmm9
    mov eax, DWORD PTR f_8
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_surface]
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, xmm9
    mov eax, DWORD PTR f_8
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    mov DWORD PTR [rsp + 40], eax
    mov eax, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], eax
    call d2d_stroke_rrect

    ; Draw each option row (30px tall)
    addss xmm7, DWORD PTR f_4
    xor ebx, ebx
@opt_lp:
    cmp ebx, r12d
    jae @done

    ; Get option label pointer in rsi
    test r14, r14
    jz @opt_lang
    mov rcx, QWORD PTR [r14 + LIVE_FEAT.lf_def]
    mov rdx, QWORD PTR [rcx + FEATURE_DEF.fdef_choices]
    movzx eax, BYTE PTR [r14 + LIVE_FEAT.lf_avail_idx + rbx]
    imul rax, rax, SIZEOF CHOICE_DEF
    mov rsi, QWORD PTR [rdx + rax + CHOICE_DEF.ch_label]
    jmp @opt_bg
@opt_lang:
    lea rcx, g_lang_labels
    mov rsi, QWORD PTR [rcx + rbx * 8]

@opt_bg:
    mov ecx, HIT_DROPDOWN_OPT
    mov edx, DWORD PTR g_open_dd_id
    mov r8d, ebx
    call ui_is_hovered
    cmp ebx, r13d
    je @o_act
    test eax, eax
    jz @o_txt
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_hover]
    jmp @o_fill
@o_act:
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_accent_soft]
@o_fill:
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_4
    movss xmm1, xmm7
    movss xmm2, xmm8
    subss xmm2, DWORD PTR f_8
    movss xmm3, DWORD PTR f_30
    mov ecx, DWORD PTR f_5
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

@o_txt:
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_14
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss DWORD PTR [rsp + 64 + 4], xmm7
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_26
    movss DWORD PTR [rsp + 64 + 8], xmm0
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_30
    movss DWORD PTR [rsp + 64 + 12], xmm1

    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    mov rdx, QWORD PTR g_tf_num_reg
    cmp ebx, r13d
    jne @o_dr
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
    mov rdx, QWORD PTR g_tf_num_med
@o_dr:
    mov rcx, rsi
    lea r9, [rsp + 64]
    call d2d_draw_text

    ; Checkmark if active
    cmp ebx, r13d
    jne @o_hit
    mov ecx, ICO_CHECK
    movss xmm1, xmm6
    addss xmm1, xmm8
    subss xmm1, DWORD PTR f_24
    movss xmm2, xmm7
    addss xmm2, DWORD PTR f_8
    movss xmm3, DWORD PTR f_12
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
    mov DWORD PTR [rsp + 32], eax
    call d2d_draw_icon

@o_hit:
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_4
    movss xmm1, xmm7
    movss xmm2, xmm8
    subss xmm2, DWORD PTR f_8
    movss xmm3, DWORD PTR f_30
    mov DWORD PTR [rsp + 32], HIT_DROPDOWN_OPT
    mov eax, DWORD PTR g_open_dd_id
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], ebx
    mov DWORD PTR [rsp + 56], 2     ; overlay flag
    call ui_push_hit

    addss xmm7, DWORD PTR f_30
    inc ebx
    jmp @opt_lp

@done:
    movdqu xmm6, XMMWORD PTR [rsp + 96]
    movdqu xmm7, XMMWORD PTR [rsp + 112]
    movdqu xmm8, XMMWORD PTR [rsp + 128]
    movdqu xmm9, XMMWORD PTR [rsp + 144]
    add rsp, 168
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
@ret:
    ret
ui_render_open_dropdown ENDP

ui_render_toast PROC
    cmp BYTE PTR g_toast_msg, 0
    je @ret
    push rbx
    push rdi
    sub rsp, 120        ; 2 pushes(16)+8+120 = 144 (16*9)
    call GetTickCount64
    cmp rax, QWORD PTR g_toast_until
    jb @show
    mov BYTE PTR g_toast_msg, 0
    jmp @done
@show:
    call theme_get_palette
    mov rdi, rax
    lea rcx, g_toast_msg
    mov rdx, QWORD PTR g_tf_num_reg
    call d2d_measure_text_w
    addss xmm0, DWORD PTR f_48
    movss xmm2, xmm0                ; w
    movss xmm0, DWORD PTR g_win_w
    subss xmm0, xmm2
    subss xmm0, DWORD PTR f_16      ; x
    movss xmm1, DWORD PTR g_win_h
    subss xmm1, DWORD PTR f_56      ; y
    movss DWORD PTR [rsp + 64], xmm0
    movss DWORD PTR [rsp + 68], xmm1
    movss DWORD PTR [rsp + 72], xmm2

    movss xmm3, DWORD PTR f_40
    mov eax, DWORD PTR f_8
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_overlay]
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    cmp DWORD PTR g_toast_err, 0
    je @t_br
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_love]
@t_br:
    movss xmm0, DWORD PTR [rsp + 64]
    movss xmm1, DWORD PTR [rsp + 68]
    movss xmm2, DWORD PTR [rsp + 72]
    movss xmm3, DWORD PTR f_40
    mov ecx, DWORD PTR f_8
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 40], eax
    mov ecx, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], ecx
    call d2d_stroke_rrect

    ; Dot
    mov r9d, DWORD PTR [rdi + THEME_PALETTE.pal_foam]
    cmp DWORD PTR g_toast_err, 0
    je @t_dot
    mov r9d, DWORD PTR [rdi + THEME_PALETTE.pal_love]
@t_dot:
    movss xmm0, DWORD PTR [rsp + 64]
    addss xmm0, DWORD PTR f_16
    movss xmm1, DWORD PTR [rsp + 68]
    addss xmm1, DWORD PTR f_20
    movss xmm2, DWORD PTR f_4
    call d2d_fill_circle

    ; Text
    movss xmm0, DWORD PTR [rsp + 64]
    addss xmm0, DWORD PTR f_28
    movss DWORD PTR [rsp + 80 + 0], xmm0
    movss xmm1, DWORD PTR [rsp + 68]
    movss DWORD PTR [rsp + 80 + 4], xmm1
    movss xmm0, DWORD PTR [rsp + 64]
    addss xmm0, DWORD PTR [rsp + 72]
    movss DWORD PTR [rsp + 80 + 8], xmm0
    addss xmm1, DWORD PTR f_40
    movss DWORD PTR [rsp + 80 + 12], xmm1
    lea rcx, g_toast_msg
    mov rdx, QWORD PTR g_tf_num_reg
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    lea r9, [rsp + 80]
    call d2d_draw_text
@done:
    add rsp, 120
    pop rdi
    pop rbx
@ret:
    ret
ui_render_toast ENDP

ui_render_modals PROC
    cmp DWORD PTR g_confirm_open, 0
    jne @draw_confirm
    cmp DWORD PTR g_quit_prompt, 0
    jne @draw_quit
    ret

@draw_confirm:
    push rdi
    sub rsp, 144        ; 1 push(8)+8+144 = 160
    call theme_get_palette
    mov rdi, rax

    ; Backdrop
    xorps xmm0, xmm0
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR g_win_w
    movss xmm3, DWORD PTR g_win_h
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_backdrop]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect
    xorps xmm0, xmm0
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR g_win_w
    movss xmm3, DWORD PTR g_win_h
    mov DWORD PTR [rsp + 32], HIT_MODAL_BACKDROP
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 2
    call ui_push_hit

    ; Centered card (420 x 176)
    movss xmm0, DWORD PTR g_win_w
    subss xmm0, DWORD PTR f_420
    mulss xmm0, DWORD PTR f_0_5
    movss xmm1, DWORD PTR g_win_h
    subss xmm1, DWORD PTR f_188
    mulss xmm1, DWORD PTR f_0_5
    movss DWORD PTR [rsp + 88], xmm0
    movss DWORD PTR [rsp + 92], xmm1
    movss xmm2, DWORD PTR f_420
    movss xmm3, DWORD PTR f_188
    mov eax, DWORD PTR f_12
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_surface]
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    movss xmm0, DWORD PTR [rsp + 88]
    movss xmm1, DWORD PTR [rsp + 92]
    movss xmm2, DWORD PTR f_420
    movss xmm3, DWORD PTR f_188
    mov eax, DWORD PTR f_12
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    mov DWORD PTR [rsp + 40], eax
    mov eax, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], eax
    call d2d_stroke_rrect

    ; Title
    movss xmm0, DWORD PTR [rsp + 88]
    addss xmm0, DWORD PTR f_20
    movss DWORD PTR [rsp + 104 + 0], xmm0
    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_20
    movss DWORD PTR [rsp + 104 + 4], xmm1
    addss xmm0, DWORD PTR f_320
    addss xmm0, DWORD PTR f_56
    movss DWORD PTR [rsp + 104 + 8], xmm0
    addss xmm1, DWORD PTR f_24
    movss DWORD PTR [rsp + 104 + 12], xmm1
    lea rcx, g_confirm_title
    mov rdx, QWORD PTR g_tf_modal_hdr
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    lea r9, [rsp + 104]
    call d2d_draw_text

    ; Body
    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_56
    movss DWORD PTR [rsp + 104 + 4], xmm1
    addss xmm1, DWORD PTR f_68
    movss DWORD PTR [rsp + 104 + 12], xmm1
    lea rcx, g_confirm_body
    mov rdx, QWORD PTR g_tf_modal_body
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    lea r9, [rsp + 104]
    call d2d_draw_text

    ; Danger confirm button + Primary cancel button
    movss xmm0, DWORD PTR [rsp + 88]
    addss xmm0, DWORD PTR f_420
    subss xmm0, DWORD PTR f_20
    subss xmm0, DWORD PTR f_138
    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_138
    movss xmm2, DWORD PTR f_138
    movss xmm3, DWORD PTR f_32
    lea rax, g_confirm_ok_lbl
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 2     ; Danger
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_MODAL_OK
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    movss xmm0, DWORD PTR [rsp + 88]
    addss xmm0, DWORD PTR f_420
    subss xmm0, DWORD PTR f_20
    subss xmm0, DWORD PTR f_138
    subss xmm0, DWORD PTR f_8
    subss xmm0, DWORD PTR f_78
    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_138
    movss xmm2, DWORD PTR f_78
    movss xmm3, DWORD PTR f_32
    lea rax, s_btn_cancel
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 1     ; Primary
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_MODAL_CANCEL
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    add rsp, 144
    pop rdi
    ret

@draw_quit:
    push rdi
    sub rsp, 144
    call theme_get_palette
    mov rdi, rax

    xorps xmm0, xmm0
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR g_win_w
    movss xmm3, DWORD PTR g_win_h
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_backdrop]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect
    xorps xmm0, xmm0
    xorps xmm1, xmm1
    movss xmm2, DWORD PTR g_win_w
    movss xmm3, DWORD PTR g_win_h
    mov DWORD PTR [rsp + 32], HIT_MODAL_BACKDROP
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 2
    call ui_push_hit

    movss xmm0, DWORD PTR g_win_w
    subss xmm0, DWORD PTR f_440
    mulss xmm0, DWORD PTR f_0_5
    movss xmm1, DWORD PTR g_win_h
    subss xmm1, DWORD PTR f_188
    mulss xmm1, DWORD PTR f_0_5
    movss DWORD PTR [rsp + 88], xmm0
    movss DWORD PTR [rsp + 92], xmm1
    movss xmm2, DWORD PTR f_440
    movss xmm3, DWORD PTR f_188
    mov eax, DWORD PTR f_12
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_surface]
    mov DWORD PTR [rsp + 40], eax
    call d2d_fill_rrect

    movss xmm0, DWORD PTR [rsp + 88]
    movss xmm1, DWORD PTR [rsp + 92]
    movss xmm2, DWORD PTR f_440
    movss xmm3, DWORD PTR f_188
    mov eax, DWORD PTR f_12
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_ctrl]
    mov DWORD PTR [rsp + 40], eax
    mov eax, DWORD PTR f_1
    mov DWORD PTR [rsp + 48], eax
    call d2d_stroke_rrect

    movss xmm0, DWORD PTR [rsp + 88]
    addss xmm0, DWORD PTR f_20
    movss DWORD PTR [rsp + 104 + 0], xmm0
    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_20
    movss DWORD PTR [rsp + 104 + 4], xmm1
    addss xmm0, DWORD PTR f_420
    subss xmm0, DWORD PTR f_20
    movss DWORD PTR [rsp + 104 + 8], xmm0
    addss xmm1, DWORD PTR f_24
    movss DWORD PTR [rsp + 104 + 12], xmm1
    lea rcx, s_quit_t
    mov rdx, QWORD PTR g_tf_modal_hdr
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    lea r9, [rsp + 104]
    call d2d_draw_text

    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_56
    movss DWORD PTR [rsp + 104 + 4], xmm1
    addss xmm1, DWORD PTR f_68
    movss DWORD PTR [rsp + 104 + 12], xmm1
    lea rcx, s_quit_b
    mov rdx, QWORD PTR g_tf_modal_body
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    lea r9, [rsp + 104]
    call d2d_draw_text

    ; Keep & Quit (Primary), Revert & Quit (Danger), Cancel (Normal)
    movss xmm0, DWORD PTR [rsp + 88]
    addss xmm0, DWORD PTR f_440
    subss xmm0, DWORD PTR f_20
    subss xmm0, DWORD PTR f_110
    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_138
    movss xmm2, DWORD PTR f_110
    movss xmm3, DWORD PTR f_32
    lea rax, s_quit_keep
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 1
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_MODAL_OK
    mov DWORD PTR [rsp + 64], 1
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    movss xmm0, DWORD PTR [rsp + 88]
    addss xmm0, DWORD PTR f_440
    subss xmm0, DWORD PTR f_20
    subss xmm0, DWORD PTR f_110
    subss xmm0, DWORD PTR f_8
    subss xmm0, DWORD PTR f_110
    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_138
    movss xmm2, DWORD PTR f_110
    movss xmm3, DWORD PTR f_32
    lea rax, s_quit_rev
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 2
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_MODAL_REVERT
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    movss xmm0, DWORD PTR [rsp + 88]
    addss xmm0, DWORD PTR f_440
    subss xmm0, DWORD PTR f_20
    subss xmm0, DWORD PTR f_220
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_78
    movss xmm1, DWORD PTR [rsp + 92]
    addss xmm1, DWORD PTR f_138
    movss xmm2, DWORD PTR f_78
    movss xmm3, DWORD PTR f_32
    lea rax, s_btn_cancel
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_MODAL_CANCEL
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    add rsp, 144
    pop rdi
    ret
ui_render_modals ENDP

; =============================================================================
; Master Frame Render Entrypoint (called from WM_PAINT)
; =============================================================================
PUBLIC ui_render_frame
ui_render_frame PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 168        ; 4 pushes(32)+8+168 = 208 (16*13)
    movdqu XMMWORD PTR [rsp + 112], xmm6
    movdqu XMMWORD PTR [rsp + 128], xmm7
    movdqu XMMWORD PTR [rsp + 144], xmm8

    call theme_get_palette
    mov rdi, rax

    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_base]
    call d2d_begin_frame
    test eax, eax
    jz @exit

    ; 1. Titlebar & Sidebar
    call ui_render_titlebar
    call ui_render_sidebar

    ; 2. Determine if unsaved changes footer is visible on monitor pages
    xor r12d, r12d      ; footer_h = 0
    xor esi, esi        ; changed_cnt = 0
    mov eax, DWORD PTR g_active_page
    lea rcx, g_page_scopes
    cmp BYTE PTR [rcx + rax], 0
    jne @no_footer
    call get_active_mon_ptr
    test rax, rax
    jz @no_footer
    mov rbx, rax
    mov rcx, rbx
    call monitor_count_changes
    mov esi, eax
    test esi, esi
    jnz @show_footer
    cmp BYTE PTR [rbx + MONITOR_REC.mon_comparing], 0
    je @no_footer
@show_footer:
    mov r12d, 1
@no_footer:

    ; Compute content viewport clip rect: (208, 40, win_w, win_h - footer_h)
    movss xmm0, DWORD PTR f_208
    movss DWORD PTR [rsp + 64 + 0], xmm0
    movss xmm1, DWORD PTR f_40
    movss DWORD PTR [rsp + 64 + 4], xmm1
    movss xmm2, DWORD PTR g_win_w
    movss DWORD PTR [rsp + 64 + 8], xmm2
    movss xmm3, DWORD PTR g_win_h
    test r12d, r12d
    jz @clip_go
    subss xmm3, DWORD PTR f_84
@clip_go:
    movss DWORD PTR [rsp + 64 + 12], xmm3
    movss DWORD PTR [rsp + 80], xmm3 ; viewport_bottom

    lea rcx, [rsp + 64]
    call d2d_push_clip

    ; Compute centered content column (max_w = 860, px = 32)
    movss xmm8, DWORD PTR g_win_w
    subss xmm8, DWORD PTR f_208     ; pane_w
    movss xmm0, DWORD PTR f_860
    ucomiss xmm8, xmm0
    jbe @use_pane
    movss xmm2, xmm0
    jmp @calc_cx
@use_pane:
    movss xmm2, xmm8
@calc_cx:
    ; cx = 208 + (pane_w - col_w)/2 + 32; cw = col_w - 64
    movss xmm6, xmm8
    subss xmm6, xmm2
    mulss xmm6, DWORD PTR f_0_5
    addss xmm6, DWORD PTR f_208
    addss xmm6, DWORD PTR f_32      ; cx
    movss xmm8, xmm2
    subss xmm8, DWORD PTR f_64      ; cw

    ; Clamp scroll_y >= 0
    movss xmm0, DWORD PTR g_scroll_y
    xorps xmm1, xmm1
    ucomiss xmm0, xmm1
    jae @sc_ok
    xorps xmm0, xmm0
    movss DWORD PTR g_scroll_y, xmm0
@sc_ok:
    movss xmm7, DWORD PTR f_40
    addss xmm7, DWORD PTR f_24
    subss xmm7, xmm0                ; start_y = 64 - scroll_y
    movss DWORD PTR [rsp + 84], xmm7 ; save start_y

    ; Page Title (20px SemiBold)
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_lang]
    mov edx, DWORD PTR g_active_page
    call theme_page_label
    mov rcx, rax

    movss DWORD PTR [rsp + 88 + 0], xmm6
    movss DWORD PTR [rsp + 88 + 4], xmm7
    movss xmm0, xmm6
    addss xmm0, xmm8
    movss DWORD PTR [rsp + 88 + 8], xmm0
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_28
    movss DWORD PTR [rsp + 88 + 12], xmm1
    mov rdx, QWORD PTR g_tf_title
    mov r8d, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    lea r9, [rsp + 88]
    call d2d_draw_text
    addss xmm7, DWORD PTR f_48

    ; Dispatch Active Page!
    mov eax, DWORD PTR g_active_page
    cmp eax, PAGE_SETTINGS
    je @pg_settings
    cmp eax, PAGE_PROFILES
    je @pg_profiles
    cmp eax, PAGE_HOTKEYS
    je @pg_hotkeys

    ; Monitor-scoped pages: check scanning / empty / loading / failed placeholder!
    call get_active_mon_ptr
    test rax, rax
    jz @pg_placeholder
    cmp BYTE PTR [rax + MONITOR_REC.mon_failed], 0
    jne @pg_placeholder
    cmp BYTE PTR [rax + MONITOR_REC.mon_loaded], 0
    je @pg_placeholder

    ; Monitor loaded! Dispatch specific monitor page
    mov eax, DWORD PTR g_active_page
    cmp eax, PAGE_PICTURE
    je @pg_picture
    cmp eax, PAGE_OLED
    je @pg_oled
    cmp eax, PAGE_SYSTEM
    je @pg_system
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    mov r9d, eax
    call ui_page_generic
    movss xmm7, xmm0
    jmp @pg_done

@pg_picture:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_page_picture
    movss xmm7, xmm0
    jmp @pg_done

@pg_oled:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_page_oled
    movss xmm7, xmm0
    jmp @pg_done

@pg_system:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_page_system
    movss xmm7, xmm0
    jmp @pg_done

@pg_profiles:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_page_profiles
    movss xmm7, xmm0
    jmp @pg_done

@pg_hotkeys:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_page_hotkeys
    movss xmm7, xmm0
    jmp @pg_done

@pg_settings:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    call ui_page_settings
    movss xmm7, xmm0
    jmp @pg_done

@pg_placeholder:
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_84
    call ui_draw_card_box
    lea r9, s_ph_scan_t
    lea rcx, s_ph_scan_b
    cmp DWORD PTR g_scanning, 0
    jne @ph_dr
    cmp DWORD PTR g_monitor_count, 0
    jne @ph_ld
    lea r9, s_ph_none_t
    lea rcx, s_ph_none_b
    jmp @ph_dr
@ph_ld:
    call get_active_mon_ptr
    test rax, rax
    jz @ph_dr
    cmp BYTE PTR [rax + MONITOR_REC.mon_failed], 0
    je @ph_rd
    lea r9, s_ph_fail_t
    lea rcx, s_ph_fail_b
    jmp @ph_dr
@ph_rd:
    lea r9, s_ph_load_t
    lea rcx, s_ph_load_b
@ph_dr:
    movss xmm0, xmm6
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_10
    movss xmm2, DWORD PTR f_64
    mov QWORD PTR [rsp + 32], rcx
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text
    addss xmm7, DWORD PTR f_96

@pg_done:
    ; Save total content height for scroll clamping
    subss xmm7, DWORD PTR [rsp + 84]
    addss xmm7, DWORD PTR f_40
    movss DWORD PTR g_content_h, xmm7

    call d2d_pop_clip

    ; 3. Docked Unsaved Changes Footer (if active!)
    test r12d, r12d
    jz @overlays
    movss xmm1, DWORD PTR [rsp + 80] ; footer_y = win_h - 84
    movss xmm0, DWORD PTR f_208
    movss xmm2, DWORD PTR g_win_w
    subss xmm2, DWORD PTR f_208
    movss xmm3, DWORD PTR f_84
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_base]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect

    ; Top hairline border
    movss xmm0, DWORD PTR f_208
    movss xmm1, DWORD PTR [rsp + 80]
    movss xmm2, DWORD PTR g_win_w
    subss xmm2, DWORD PTR f_208
    movss xmm3, DWORD PTR f_1
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_border_subtle]
    mov DWORD PTR [rsp + 32], eax
    call d2d_fill_rect

    ; Footer card (cx, footer_y + 12, cw, 60)
    movss xmm7, DWORD PTR [rsp + 80]
    addss xmm7, DWORD PTR f_12
    movss xmm0, xmm6
    movss xmm1, xmm7
    movss xmm2, xmm8
    movss xmm3, DWORD PTR f_58
    call ui_draw_card_box

    ; Border accent/control
    call get_active_mon_ptr
    mov rbx, rax
    cmp BYTE PTR [rbx + MONITOR_REC.mon_comparing], 0
    jne @ft_cmp

    ; Normal unsaved changes footer
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_20
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_28
    movss xmm2, DWORD PTR f_4
    mov r9d, DWORD PTR [rdi + THEME_PALETTE.pal_gold]
    call d2d_fill_circle

    cmp esi, 1
    jne @ft_pl
    lea r9, s_ft_1chg
    jmp @ft_txt
@ft_pl:
    mov ecx, esi
    lea rdx, g_fmt_buf
    call asm_u32_to_str
    lea rcx, g_fmt_buf
    lea rdx, s_ft_nchg
    mov r8d, 64
    call asm_strcat
    lea r9, g_fmt_buf
@ft_txt:
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_18
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_58
    lea rax, s_ft_sub
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text

    ; Keep (68px Primary) & Revert all (88px Normal)
    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_68
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_14
    movss xmm2, DWORD PTR f_68
    movss xmm3, DWORD PTR f_32
    lea rax, s_btn_keep
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 1
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_KEEP_BASELINE
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_68
    subss xmm0, DWORD PTR f_8
    subss xmm0, DWORD PTR f_96
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_14
    movss xmm2, DWORD PTR f_96
    movss xmm3, DWORD PTR f_32
    lea rax, s_btn_rev_all
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_REVERT_ALL
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button
    jmp @overlays

@ft_cmp:
    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_20
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_28
    movss xmm2, DWORD PTR f_4
    mov r9d, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
    call d2d_fill_circle

    movss xmm0, xmm6
    addss xmm0, DWORD PTR f_18
    movss xmm1, xmm7
    movss xmm2, DWORD PTR f_58
    lea r9, s_ft_cmp_t
    lea rax, s_ft_cmp_b
    mov QWORD PTR [rsp + 32], rax
    mov eax, DWORD PTR [rdi + THEME_PALETTE.pal_subtle]
    mov DWORD PTR [rsp + 40], eax
    call ui_draw_row_text

    movss xmm0, xmm6
    addss xmm0, xmm8
    subss xmm0, DWORD PTR f_16
    subss xmm0, DWORD PTR f_130
    movss xmm1, xmm7
    addss xmm1, DWORD PTR f_14
    movss xmm2, DWORD PTR f_130
    movss xmm3, DWORD PTR f_32
    lea rax, s_cmp_rest
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 1
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], HIT_COMPARE_BTN
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    call ui_draw_button

@overlays:
    ; 4. Top-level overlays: Open Dropdown, Toast, Modals
    call ui_render_open_dropdown
    call ui_render_toast
    call ui_render_modals

    call d2d_end_frame

@exit:
    movdqu xmm6, XMMWORD PTR [rsp + 112]
    movdqu xmm7, XMMWORD PTR [rsp + 128]
    movdqu xmm8, XMMWORD PTR [rsp + 144]
    add rsp, 168
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ui_render_frame ENDP

END
