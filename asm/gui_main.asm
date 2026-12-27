; =============================================================================
; AssemblyDisplay - Zero-CRT Win32 GUI Entrypoint, Frameless Window & Events
; Pure x86-64 MASM - WinMainCRTStartup -> D2D1/DWrite + DXVA2 + Tray + HotKeys
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN ExitProcess:PROC
EXTERN GetModuleHandleW:PROC
EXTERN GetCommandLineA:PROC
EXTERN LoadIconW:PROC
EXTERN LoadCursorW:PROC
EXTERN SetCursor:PROC
EXTERN RegisterClassExW:PROC
EXTERN CreateWindowExW:PROC
EXTERN ShowWindow:PROC
EXTERN UpdateWindow:PROC
EXTERN DestroyWindow:PROC
EXTERN PostQuitMessage:PROC
EXTERN DefWindowProcW:PROC
EXTERN GetMessageW:PROC
EXTERN TranslateMessage:PROC
EXTERN DispatchMessageW:PROC
EXTERN InvalidateRect:PROC
EXTERN ValidateRect:PROC
EXTERN GetClientRect:PROC
EXTERN GetWindowRect:PROC
EXTERN ScreenToClient:PROC
EXTERN SetCapture:PROC
EXTERN ReleaseCapture:PROC
EXTERN SetTimer:PROC
EXTERN KillTimer:PROC
EXTERN IsZoomed:PROC
EXTERN IsWindowVisible:PROC
EXTERN SetForegroundWindow:PROC
EXTERN GetSystemMetrics:PROC
EXTERN GetKeyState:PROC
EXTERN RegisterHotKey:PROC
EXTERN UnregisterHotKey:PROC
EXTERN DwmSetWindowAttribute:PROC
EXTERN DwmExtendFrameIntoClientArea:PROC
EXTERN SetProcessDpiAwarenessContext:PROC
EXTERN CreateCompatibleDC:PROC
EXTERN CreateDIBSection:PROC
EXTERN SelectObject:PROC
EXTERN DeleteDC:PROC
EXTERN DeleteObject:PROC
EXTERN CreateFileA:PROC
EXTERN WriteFile:PROC
EXTERN CloseHandle:PROC
EXTERN g_scanning:DWORD

EXTERN g_last_frame_us:QWORD
EXTERN g_frame_count:QWORD
EXTERN g_frame_total_us:QWORD
EXTERN g_last_end_hr:DWORD
EXTERN asm_u16_to_hex:PROC
EXTERN d2d_init:PROC
EXTERN d2d_render_to_dc:PROC
EXTERN d2d_resize:PROC
EXTERN d2d_shutdown:PROC
EXTERN d2d_apply_text_mode:PROC
EXTERN ui_render_frame:PROC
EXTERN ui_hit_test:PROC
EXTERN g_hover_kind:DWORD
EXTERN g_hover_id:DWORD
EXTERN g_hover_sub:DWORD
EXTERN g_win_w:REAL4
EXTERN g_win_h:REAL4
EXTERN g_scroll_y:REAL4
EXTERN g_content_h:REAL4
EXTERN g_drag_x_min:REAL4
EXTERN g_drag_x_max:REAL4
EXTERN g_open_dd_kind:DWORD
EXTERN g_open_dd_id:DWORD
EXTERN g_confirm_open:DWORD
EXTERN g_confirm_feat:DWORD
EXTERN g_confirm_val:DWORD
EXTERN g_confirm_title:BYTE
EXTERN g_confirm_body:BYTE
EXTERN g_confirm_ok_lbl:BYTE
EXTERN g_quit_prompt:DWORD
EXTERN g_prof_input:BYTE
EXTERN g_prof_input_len:DWORD
EXTERN g_input_focused:DWORD

EXTERN g_monitors:BYTE
EXTERN g_monitor_count:DWORD
EXTERN g_active_mon:DWORD
EXTERN g_active_page:DWORD
EXTERN g_visible_pages:DWORD
EXTERN g_settings:GUI_SETTINGS
EXTERN g_profiles:BYTE
EXTERN g_profile_cnt:DWORD
EXTERN g_hotkeys:BYTE
EXTERN g_hk_key_vks:DWORD
EXTERN g_os_sys_light:BYTE
EXTERN g_os_app_light:BYTE
EXTERN g_os_taskbar_hide:BYTE
EXTERN g_ready_to_quit:DWORD
EXTERN g_main_hwnd:QWORD
EXTERN g_sleep_mult_x10:DWORD
EXTERN g_toast_msg:BYTE
EXTERN g_toast_until:QWORD

EXTERN settings_load:PROC
EXTERN settings_save:PROC
EXTERN hotkeys_reset_defaults:PROC
EXTERN worker_start:PROC
EXTERN worker_stop:PROC
EXTERN worker_push_cmd:PROC
EXTERN app_set_toast:PROC
EXTERN theme_set_active:PROC
EXTERN monitor_compute_visible_pages:PROC
EXTERN monitor_count_changes:PROC
EXTERN monitor_feature_lookup:PROC
EXTERN sys_tray_init:PROC
EXTERN sys_tray_remove:PROC
EXTERN sys_tray_show_menu:PROC
EXTERN sys_identify_show:PROC
EXTERN sys_identify_hide:PROC
EXTERN sys_target_veil_sync:PROC
EXTERN sys_target_veil_tick:PROC
EXTERN sys_autostart_set:PROC
EXTERN sys_open_github:PROC
EXTERN TRAY_CMD_SHOW:ABS
EXTERN TRAY_CMD_RESCAN:ABS
EXTERN TRAY_CMD_QUIT:ABS
EXTERN asm_zero:PROC
EXTERN asm_strcpy:PROC
EXTERN asm_strcat:PROC
EXTERN asm_u32_to_str:PROC
EXTERN asm_contains_ci:PROC
EXTERN asm_strlen:PROC
EXTERN asm_print_stdout:PROC
EXTERN ddc_init_timer:PROC
EXTERN GetTickCount64:PROC

SM_CXSCREEN         EQU 0
SM_CYSCREEN         EQU 1
TIMER_TICK_ID       EQU 1
TIMER_IDENTIFY_ID   EQU 2
DPI_AWARE_PM_V2     EQU -4

.const
    ws_wnd_cls      DW 'A','s','u','s','D','i','s','p','l','a','y','A','s','m','M','a','i','n',0
    ws_wnd_title    DW 'A','s','u','s','D','i','s','p','l','a','y',0

    s_flag_tray     DB "--tray", 0
    s_flag_ver      DB "--version", 0
    s_flag_pg_col   DB "--page=color", 0
    s_flag_pg_gam   DB "--page=gaming", 0
    s_flag_pg_oled  DB "--page=oled", 0
    s_flag_pg_inp   DB "--page=inputs", 0
    s_flag_pg_sys   DB "--page=system", 0
    s_flag_pg_prof  DB "--page=profiles", 0
    s_flag_pg_hk    DB "--page=hotkeys", 0
    s_flag_pg_set   DB "--page=settings", 0
    s_flag_bframes  DB "--bench-frames", 0
    s_flag_shot     DB "--screenshot", 0
    s_shot_path     DB "build\shot.bmp", 0
    s_bf_pfx        DB "D2D_FRAME_AVG_US=", 0
    s_bf_hr         DB " END_DRAW_HR=0x", 0
    s_bf_nl         DB 13, 10, 0
    s_ver_line      DB "asusdisplay-gui 1.2.1 (x86-64 Assembly)", 13, 10, 0
    s_pclean_ok     DB "Start 6-min Cleaning", 0
    s_reset_ok      DB "Reset Mode", 0
    s_pwr_ok        DB "Apply Power Mode", 0
    s_generic_ok    DB "Confirm", 0
    s_qmark         DB "?", 0
    s_conf_def_b    DB "This can interrupt what's on screen.", 0
    s_key_ct        DB "color-temp", 0
    s_toast_prof_em DB "Type a name for the profile first", 0
    s_toast_hk_rst  DB "Reset hotkeys to defaults", 0
    s_toast_pdel    DB "Deleted profile", 0

    ALIGN 4
    f_0             REAL4 0.0
    f_8             REAL4 8.0
    f_40            REAL4 40.0
    f_48            REAL4 48.0
    f_120           REAL4 120.0
    f_204           REAL4 204.0
    f_208           REAL4 208.0

    g_idle_vals     WORD 0, 5, 10, 15, 30
    g_poll_vals     DWORD 1000, 2000, 3000, 5000
    g_mult_vals     DWORD 10, 15, 20, 30

.data?
    g_hinst             QWORD ?
    g_dragging_slider   DWORD ?     ; 1 if dragging feature slider, 2 if setting slider
    g_drag_feat_idx     DWORD ?
    g_drag_max_val      DWORD ?
    g_drag_track_x      REAL4 ?
    g_drag_track_w      REAL4 ?
    g_start_in_tray     DWORD ?
    g_bench_frames      DWORD ?
    g_take_screenshot   DWORD ?
    g_bf_buf            BYTE 64 DUP(?)

.code

; Helper: invalidate main window to trigger immediate Direct2D repaint
repaint_now PROC
    mov rcx, QWORD PTR g_main_hwnd
    test rcx, rcx
    jz @ret
    sub rsp, 40
    xor edx, edx
    xor r8d, r8d
    call InvalidateRect
    add rsp, 40
@ret:
    ret
repaint_now ENDP

; Helper: active MONITOR_REC*
active_mon_ptr PROC
    mov eax, DWORD PTR g_active_mon
    cmp eax, DWORD PTR g_monitor_count
    jae @z
    imul rax, rax, SIZEOF MONITOR_REC
    lea rcx, g_monitors
    add rax, rcx
    ret
@z:
    xor eax, eax
    ret
active_mon_ptr ENDP

; Helper: sync global Windows hotkeys with g_hotkeys[]
sync_hotkeys PROC
    push rbx
    push rsi
    sub rsp, 40
    ; Unregister all 21 first
    xor ebx, ebx
@unreg:
    cmp ebx, MAX_HOTKEYS
    jae @do_reg
    mov rcx, QWORD PTR g_main_hwnd
    lea edx, [ebx + 100]
    call UnregisterHotKey
    inc ebx
    jmp @unreg
@do_reg:
    cmp BYTE PTR [g_settings + GUI_SETTINGS.set_hk_enabled], 0
    je @done
    xor ebx, ebx
@reg_lp:
    cmp ebx, MAX_HOTKEYS
    jae @done
    mov rax, rbx
    imul rax, rax, SIZEOF HOTKEY_BINDING
    lea rsi, g_hotkeys
    add rsi, rax
    cmp BYTE PTR [rsi + HOTKEY_BINDING.hk_enabled], 0
    je @rnxt
    mov r8d, MOD_NOREPEAT
    cmp BYTE PTR [rsi + HOTKEY_BINDING.hk_ctrl], 0
    je @m1
    or r8d, MOD_CONTROL
@m1:
    cmp BYTE PTR [rsi + HOTKEY_BINDING.hk_alt], 0
    je @m2
    or r8d, MOD_ALT
@m2:
    cmp BYTE PTR [rsi + HOTKEY_BINDING.hk_shift], 0
    je @m3
    or r8d, MOD_SHIFT
@m3:
    mov rcx, QWORD PTR g_main_hwnd
    lea edx, [ebx + 100]
    mov r9d, DWORD PTR [rsi + HOTKEY_BINDING.hk_vk]
    call RegisterHotKey
@rnxt:
    inc ebx
    jmp @reg_lp
@done:
    add rsp, 40
    pop rsi
    pop rbx
    ret
sync_hotkeys ENDP

; Helper: compute slider value from mouse X
; slider_val_from_x(xmm0=mx) -> eax=clamped value (0..g_drag_max_val)
slider_val_from_x PROC
    subss xmm0, DWORD PTR g_drag_track_x
    subss xmm0, DWORD PTR f_8
    divss xmm0, DWORD PTR f_204
    xorps xmm1, xmm1
    maxss xmm0, xmm1
    mov eax, 3F800000h  ; 1.0
    movd xmm2, eax
    minss xmm0, xmm2
    cvtsi2ss xmm3, DWORD PTR g_drag_max_val
    mulss xmm0, xmm3
    cvtss2si eax, xmm0  ; round-to-nearest!
    ret
slider_val_from_x ENDP

; Helper: apply optimistic feature write + queue DDC write
; trigger_feature_write(ecx=feat_idx, edx=val_or_raw, r8d=bypass_confirm)
trigger_feature_write PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 56
    mov ebx, ecx        ; feat_idx
    mov esi, edx        ; val_or_raw
    mov r12d, r8d       ; bypass_confirm

    call active_mon_ptr
    test rax, rax
    jz @done
    mov rdi, rax
    cmp ebx, DWORD PTR [rdi + MONITOR_REC.mon_feat_cnt]
    jae @done
    mov rax, rbx
    shl rax, 7
    lea rcx, [rdi + MONITOR_REC.mon_feats + rax] ; LIVE_FEAT*
    mov rdx, QWORD PTR [rcx + LIVE_FEAT.lf_def]  ; FEATURE_DEF*

    ; Check FF_FORCE -> show Confirm modal unless bypassed!
    test r12d, r12d
    jnz @apply_now
    test BYTE PTR [rdx + FEATURE_DEF.fdef_flags], FF_FORCE
    jz @apply_now
    ; Open Confirm Modal! (keep FEATURE_DEF* in r12 since r12d was 0)
    mov r12, rdx
    mov DWORD PTR g_confirm_open, 1
    mov DWORD PTR g_confirm_feat, ebx
    mov DWORD PTR g_confirm_val, esi
    lea rcx, g_confirm_title
    mov rdx, QWORD PTR [r12 + FEATURE_DEF.fdef_label]
    mov r8d, 90
    call asm_strcpy
    lea rcx, g_confirm_title
    lea rdx, s_qmark
    mov r8d, 95
    call asm_strcat
    mov rax, QWORD PTR [r12 + FEATURE_DEF.fdef_note]
    test rax, rax
    jnz @has_b
    lea rax, s_conf_def_b
@has_b:
    lea rcx, g_confirm_body
    mov rdx, rax
    mov r8d, 190
    call asm_strcpy
    ; Action-specific confirm label
    lea rax, s_generic_ok
    cmp BYTE PTR [r12 + FEATURE_DEF.fdef_code], VCP_TOGGLES
    jne @ck_rst
    lea rax, s_pclean_ok
    jmp @cp_ok
@ck_rst:
    cmp BYTE PTR [r12 + FEATURE_DEF.fdef_code], VCP_RESET_MODE
    jne @ck_pwr
    lea rax, s_reset_ok
    jmp @cp_ok
@ck_pwr:
    cmp BYTE PTR [r12 + FEATURE_DEF.fdef_code], VCP_POWER_MODE
    jne @cp_ok
    lea rax, s_pwr_ok
@cp_ok:
    lea rcx, g_confirm_ok_lbl
    mov rdx, rax
    mov r8d, 46
    call asm_strcpy
    call repaint_now
    jmp @done

@apply_now:
    ; Optimistic UI update on LIVE_FEAT (rcx=LIVE_FEAT*, rdx=FEATURE_DEF*)
    mov BYTE PTR [rcx + LIVE_FEAT.lf_pending], 1
    movzx eax, BYTE PTR [rdx + FEATURE_DEF.fdef_kind]
    cmp al, KIND_CONTINUOUS
    jne @opt_tg
    mov WORD PTR [rcx + LIVE_FEAT.lf_current], si
    mov WORD PTR [rcx + LIVE_FEAT.lf_raw_cur], si
    lea rdx, [rcx + LIVE_FEAT.lf_text]
    mov ecx, esi
    call asm_u32_to_str
    jmp @queue_w
@opt_tg:
    cmp al, KIND_TOGGLE
    jne @opt_en
    mov BYTE PTR [rcx + LIVE_FEAT.lf_on], sil
    jmp @queue_w
@opt_en:
    cmp al, KIND_ENUM
    jne @queue_w
    mov WORD PTR [rcx + LIVE_FEAT.lf_raw_cur], si
    ; Update lf_choice_idx & lf_text by matching raw in lf_avail_idx
    movzx r8d, WORD PTR [rcx + LIVE_FEAT.lf_avail_cnt]
    mov r9, QWORD PTR [rdx + FEATURE_DEF.fdef_choices]
    movzx r10d, WORD PTR [rdx + FEATURE_DEF.fdef_mask]
    mov edx, esi
    and edx, r10d
    xor eax, eax
@me_lp:
    cmp eax, r8d
    jae @queue_w
    movzx r11d, BYTE PTR [rcx + LIVE_FEAT.lf_avail_idx + rax]
    imul r11, r11, SIZEOF CHOICE_DEF
    mov r12d, DWORD PTR [r9 + r11 + CHOICE_DEF.ch_raw]
    and r12d, r10d
    cmp r12d, edx
    jne @me_n
    mov BYTE PTR [rcx + LIVE_FEAT.lf_choice_idx], al
    lea rcx, [rcx + LIVE_FEAT.lf_text]
    mov rdx, QWORD PTR [r9 + r11 + CHOICE_DEF.ch_label]
    mov r8d, 56
    call asm_strcpy
    jmp @queue_w
@me_n:
    inc eax
    jmp @me_lp

@queue_w:
    mov rcx, rdi
    call monitor_count_changes

    mov ecx, WCMD_WRITE
    mov edx, DWORD PTR g_active_mon
    mov r8d, ebx
    mov r9d, esi
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    call repaint_now

@done:
    add rsp, 56
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
trigger_feature_write ENDP

; Helper: total unsaved changes across all monitors
total_changes_all PROC
    push rbx
    push rsi
    sub rsp, 40
    xor esi, esi
    xor ebx, ebx
@lp:
    cmp ebx, DWORD PTR g_monitor_count
    jae @done
    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rcx, g_monitors
    add rcx, rax
    call monitor_count_changes
    add esi, eax
    inc ebx
    jmp @lp
@done:
    mov eax, esi
    add rsp, 40
    pop rsi
    pop rbx
    ret
total_changes_all ENDP

; Helper: request full app quit (prompts if unsaved changes!)
request_app_quit PROC
    sub rsp, 40
    call total_changes_all
    test eax, eax
    jz @quit_now
    mov DWORD PTR g_quit_prompt, 1
    mov rcx, QWORD PTR g_main_hwnd
    mov edx, SW_RESTORE
    call ShowWindow
    mov rcx, QWORD PTR g_main_hwnd
    call SetForegroundWindow
    call repaint_now
    add rsp, 40
    ret
@quit_now:
    call sys_identify_hide
    xor ecx, ecx
    xor edx, edx
    call sys_target_veil_sync
    call sys_tray_remove
    call worker_stop
    mov rcx, QWORD PTR g_main_hwnd
    call DestroyWindow
    add rsp, 40
    ret
request_app_quit ENDP

; =============================================================================
; Left-Click Dispatcher (handles all HIT_* interactive controls!)
; handle_click(rcx=HIT_REGION*, xmm1=mx, xmm2=my)
; =============================================================================
handle_click PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 72         ; 4 pushes(32)+8+72 = 112 (16*7)
    movss DWORD PTR [rsp + 48], xmm1
    movss DWORD PTR [rsp + 52], xmm2

    test rcx, rcx
    jnz @have_hit
    ; Clicked empty space: close open dropdown & unfocus input
    mov DWORD PTR g_open_dd_kind, 0
    mov DWORD PTR g_input_focused, 0
    call repaint_now
    jmp @done

@have_hit:
    mov rbx, rcx
    mov esi, DWORD PTR [rbx + HIT_REGION.hr_kind]
    mov edi, DWORD PTR [rbx + HIT_REGION.hr_id]
    mov r12d, DWORD PTR [rbx + HIT_REGION.hr_sub]

    ; Ignore disabled controls (flag bit 0)
    test DWORD PTR [rbx + HIT_REGION.hr_flags], 1
    jnz @done

    ; If clicking outside dropdown option, close dropdown unless clicking dropdown trigger
    cmp esi, HIT_DROPDOWN_OPT
    je @disp
    cmp esi, HIT_DROPDOWN
    je @disp
    cmp esi, HIT_SETTING_DD
    je @disp
    mov DWORD PTR g_open_dd_kind, 0

@disp:
    ; Unfocus text input unless clicking input box
    cmp esi, HIT_PROFILE_INPUT
    je @h_prof_in
    mov DWORD PTR g_input_focused, 0

    cmp esi, HIT_MONITOR_TAB
    je @h_mon_tab
    cmp esi, HIT_NAV_PAGE
    je @h_nav_page
    cmp esi, HIT_BTN_IDENTIFY
    je @h_identify
    cmp esi, HIT_BTN_RESCAN
    je @h_rescan
    cmp esi, HIT_WIN_MIN
    je @h_min
    cmp esi, HIT_WIN_MAX
    je @h_max
    cmp esi, HIT_WIN_CLOSE
    je @h_close
    cmp esi, HIT_SLIDER
    je @h_slider
    cmp esi, HIT_SWITCH
    je @h_switch
    cmp esi, HIT_SEGMENT
    je @h_segment
    cmp esi, HIT_DROPDOWN
    je @h_dd
    cmp esi, HIT_DROPDOWN_OPT
    je @h_dd_opt
    cmp esi, HIT_ACTION_BTN
    je @h_action
    cmp esi, HIT_UNDO_BTN
    je @h_undo
    cmp esi, HIT_SWITCH_TO_USER
    je @h_sw_user
    cmp esi, HIT_COMPARE_BTN
    je @h_compare
    cmp esi, HIT_REVERT_ALL
    je @h_rev_all
    cmp esi, HIT_KEEP_BASELINE
    je @h_keep
    cmp esi, HIT_MODAL_CANCEL
    je @h_modal_cancel
    cmp esi, HIT_MODAL_BACKDROP
    je @h_modal_cancel
    cmp esi, HIT_MODAL_OK
    je @h_modal_ok
    cmp esi, HIT_MODAL_REVERT
    je @h_modal_rev
    cmp esi, HIT_SETTING_SEG
    je @h_set_seg
    cmp esi, HIT_SETTING_SW
    je @h_set_sw
    cmp esi, HIT_SETTING_SLIDER
    je @h_set_slider
    cmp esi, HIT_SETTING_BTN
    je @h_set_btn
    cmp esi, HIT_SETTING_DD
    je @h_set_dd
    cmp esi, HIT_OS_SW
    je @h_os_sw
    cmp esi, HIT_OS_SEG
    je @h_os_seg
    cmp esi, HIT_OS_BTN
    je @h_os_btn
    cmp esi, HIT_PROFILE_SAVE
    je @h_prof_save
    cmp esi, HIT_PROFILE_APPLY
    je @h_prof_apply
    cmp esi, HIT_PROFILE_DEL
    je @h_prof_del
    cmp esi, HIT_SCHED_SW
    je @h_sched_sw
    cmp esi, HIT_APPSYNC_SW
    je @h_appsync_sw
    cmp esi, HIT_HK_SW
    je @h_hk_sw
    cmp esi, HIT_HK_MOD
    je @h_hk_mod
    cmp esi, HIT_HK_KEY_DD
    je @h_hk_key
    cmp esi, HIT_HK_RESET
    je @h_hk_reset
    jmp @done

@h_mon_tab:
    mov DWORD PTR g_active_mon, edi
    mov DWORD PTR g_scroll_y, 0
    call active_mon_ptr
    test rax, rax
    jz @mt_ntf
    mov rbx, rax
    mov rcx, rbx
    call monitor_compute_visible_pages
    mov DWORD PTR g_visible_pages, eax
    mov edx, DWORD PTR [rbx + MONITOR_REC.mon_line]
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_theme]
    call theme_set_active
    movzx ecx, BYTE PTR [g_settings + GUI_SETTINGS.set_target_mode]
    mov edx, edi
    call sys_target_veil_sync
    mov ecx, WCMD_LOAD
    mov edx, edi
    xor r8d, r8d
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
@mt_ntf:
    call repaint_now
    jmp @done

@h_nav_page:
    mov DWORD PTR g_active_page, edi
    mov DWORD PTR g_scroll_y, 0
    call repaint_now
    jmp @done

@h_identify:
    call sys_identify_show
    mov rcx, QWORD PTR g_main_hwnd
    mov edx, TIMER_IDENTIFY_ID
    mov r8d, 2000
    xor r9d, r9d
    call SetTimer
    jmp @done

@h_rescan:
    mov ecx, WCMD_DISCOVER
    xor edx, edx
    mov r8d, 1          ; fresh=1
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    call repaint_now
    jmp @done

@h_min:
    mov rcx, QWORD PTR g_main_hwnd
    mov edx, SW_MINIMIZE
    call ShowWindow
    jmp @done

@h_max:
    mov rcx, QWORD PTR g_main_hwnd
    call IsZoomed
    mov edx, SW_SHOWMAXIMIZED
    test eax, eax
    jz @do_mx
    mov edx, SW_RESTORE
@do_mx:
    mov rcx, QWORD PTR g_main_hwnd
    call ShowWindow
    jmp @done

@h_close:
    ; Close hides to system tray (exact parity with Rust app!)
    mov rcx, QWORD PTR g_main_hwnd
    mov edx, SW_HIDE
    call ShowWindow
    jmp @done

@h_slider:
    mov DWORD PTR g_dragging_slider, 1
    mov DWORD PTR g_drag_feat_idx, edi
    mov DWORD PTR g_drag_max_val, r12d
    mov eax, DWORD PTR [rbx + HIT_REGION.hr_x]
    mov DWORD PTR g_drag_track_x, eax
    mov eax, DWORD PTR [rbx + HIT_REGION.hr_w]
    mov DWORD PTR g_drag_track_w, eax
    mov rcx, QWORD PTR g_main_hwnd
    call SetCapture
    movss xmm0, DWORD PTR [rsp + 48]
    call slider_val_from_x
    mov ecx, edi
    mov edx, eax
    xor r8d, r8d
    call trigger_feature_write
    jmp @done

@h_set_slider:
    mov DWORD PTR g_dragging_slider, 2
    mov DWORD PTR g_drag_feat_idx, edi
    mov DWORD PTR g_drag_max_val, r12d
    mov eax, DWORD PTR [rbx + HIT_REGION.hr_x]
    mov DWORD PTR g_drag_track_x, eax
    mov rcx, QWORD PTR g_main_hwnd
    call SetCapture
    movss xmm0, DWORD PTR [rsp + 48]
    call slider_val_from_x
    mov WORD PTR [g_settings + GUI_SETTINGS.set_idle_level], ax
    call settings_save
    call repaint_now
    jmp @done

@h_switch:
    call active_mon_ptr
    test rax, rax
    jz @done
    mov rcx, rdi
    shl rcx, 7
    lea rsi, [rax + MONITOR_REC.mon_feats + rcx]
    test r12d, r12d
    jnz @sw_enum
    ; Toggle switch
    movzx edx, BYTE PTR [rsi + LIVE_FEAT.lf_on]
    xor edx, 1
    mov ecx, edi
    xor r8d, r8d
    call trigger_feature_write
    jmp @done
@sw_enum:
    ; 2-choice Off/On enum switch (e.g. Display Alignment, Mute, ELMB)
    mov rcx, QWORD PTR [rsi + LIVE_FEAT.lf_def]
    mov r8, QWORD PTR [rcx + FEATURE_DEF.fdef_choices]
    xor eax, eax
    cmp BYTE PTR [rsi + LIVE_FEAT.lf_choice_idx], 0
    sete al             ; flip 0<->1
    movzx eax, BYTE PTR [rsi + LIVE_FEAT.lf_avail_idx + rax]
    imul rax, rax, SIZEOF CHOICE_DEF
    mov edx, DWORD PTR [r8 + rax + CHOICE_DEF.ch_raw]
    mov ecx, edi
    xor r8d, r8d
    call trigger_feature_write
    jmp @done

@h_segment:
    call active_mon_ptr
    test rax, rax
    jz @done
    mov rcx, rdi
    shl rcx, 7
    lea rsi, [rax + MONITOR_REC.mon_feats + rcx]
    mov rcx, QWORD PTR [rsi + LIVE_FEAT.lf_def]
    mov r8, QWORD PTR [rcx + FEATURE_DEF.fdef_choices]
    movzx eax, BYTE PTR [rsi + LIVE_FEAT.lf_avail_idx + r12]
    imul rax, rax, SIZEOF CHOICE_DEF
    mov edx, DWORD PTR [r8 + rax + CHOICE_DEF.ch_raw]
    mov ecx, edi
    xor r8d, r8d
    call trigger_feature_write
    jmp @done

@h_dd:
    cmp DWORD PTR g_open_dd_kind, HIT_DROPDOWN
    jne @dd_open
    cmp DWORD PTR g_open_dd_id, edi
    jne @dd_open
    mov DWORD PTR g_open_dd_kind, 0
    call repaint_now
    jmp @done
@dd_open:
    mov DWORD PTR g_open_dd_kind, HIT_DROPDOWN
    mov DWORD PTR g_open_dd_id, edi
    call repaint_now
    jmp @done

@h_set_dd:
    cmp DWORD PTR g_open_dd_kind, HIT_SETTING_DD
    jne @sdd_open
    mov DWORD PTR g_open_dd_kind, 0
    call repaint_now
    jmp @done
@sdd_open:
    mov DWORD PTR g_open_dd_kind, HIT_SETTING_DD
    mov DWORD PTR g_open_dd_id, edi
    call repaint_now
    jmp @done

@h_dd_opt:
    mov eax, DWORD PTR g_open_dd_kind
    mov DWORD PTR g_open_dd_kind, 0
    cmp eax, HIT_SETTING_DD
    je @dd_opt_lang
    ; Feature dropdown choice r12d selected for feature edi!
    call active_mon_ptr
    test rax, rax
    jz @done
    mov rcx, rdi
    shl rcx, 7
    lea rsi, [rax + MONITOR_REC.mon_feats + rcx]
    mov rcx, QWORD PTR [rsi + LIVE_FEAT.lf_def]
    mov r8, QWORD PTR [rcx + FEATURE_DEF.fdef_choices]
    movzx eax, BYTE PTR [rsi + LIVE_FEAT.lf_avail_idx + r12]
    imul rax, rax, SIZEOF CHOICE_DEF
    mov edx, DWORD PTR [r8 + rax + CHOICE_DEF.ch_raw]
    mov ecx, edi
    xor r8d, r8d
    call trigger_feature_write
    jmp @done
@dd_opt_lang:
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_lang], r12d
    call settings_save
    call repaint_now
    jmp @done

@h_action:
    mov ecx, edi
    mov edx, r12d
    xor r8d, r8d
    call trigger_feature_write
    jmp @done

@h_undo:
    call active_mon_ptr
    test rax, rax
    jz @done
    mov rcx, rdi
    shl rcx, 7
    lea rsi, [rax + MONITOR_REC.mon_feats + rcx]
    mov rcx, QWORD PTR [rsi + LIVE_FEAT.lf_def]
    movzx eax, BYTE PTR [rcx + FEATURE_DEF.fdef_kind]
    cmp al, KIND_TOGGLE
    jne @u_nc
    movzx edx, BYTE PTR [rsi + LIVE_FEAT.lf_base_on]
    jmp @u_send
@u_nc:
    cmp al, KIND_CONTINUOUS
    jne @u_en
    movzx edx, WORD PTR [rsi + LIVE_FEAT.lf_base_cur]
    jmp @u_send
@u_en:
    movzx edx, WORD PTR [rsi + LIVE_FEAT.lf_base_raw]
@u_send:
    mov ecx, edi
    mov r8d, 1
    call trigger_feature_write
    jmp @done

@h_sw_user:
    ; Find color-temp feature and set to User (0x0B)
    call active_mon_ptr
    test rax, rax
    jz @done
    mov rbx, rax
    mov rcx, rbx
    lea rdx, s_key_ct
    call monitor_feature_lookup
    test rax, rax
    jz @done
    sub rax, rbx
    sub rax, MONITOR_REC.mon_feats
    shr rax, 7          ; feat_idx
    mov ecx, eax
    mov edx, 0Bh        ; User
    mov r8d, 1
    call trigger_feature_write
    jmp @done

@h_compare:
    call active_mon_ptr
    test rax, rax
    jz @done
    movzx r8d, BYTE PTR [rax + MONITOR_REC.mon_comparing]
    xor r8d, 1
    mov ecx, WCMD_COMPARE_HOLD
    mov edx, DWORD PTR g_active_mon
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    call repaint_now
    jmp @done

@h_rev_all:
    mov ecx, WCMD_REVERT_BASE
    mov edx, DWORD PTR g_active_mon
    xor r8d, r8d
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @done

@h_keep:
    mov ecx, WCMD_COMMIT_BASE
    mov edx, DWORD PTR g_active_mon
    xor r8d, r8d
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @done

@h_modal_cancel:
    mov DWORD PTR g_confirm_open, 0
    mov DWORD PTR g_quit_prompt, 0
    call repaint_now
    jmp @done

@h_modal_ok:
    cmp DWORD PTR g_quit_prompt, 0
    jne @mq_keep
    mov DWORD PTR g_confirm_open, 0
    mov ecx, DWORD PTR g_confirm_feat
    mov edx, DWORD PTR g_confirm_val
    mov r8d, 1          ; bypass confirm
    call trigger_feature_write
    jmp @done
@mq_keep:
    mov DWORD PTR g_quit_prompt, 0
    call sys_identify_hide
    xor ecx, ecx
    xor edx, edx
    call sys_target_veil_sync
    call sys_tray_remove
    call worker_stop
    mov rcx, QWORD PTR g_main_hwnd
    call DestroyWindow
    jmp @done

@h_modal_rev:
    mov DWORD PTR g_quit_prompt, 0
    mov ecx, WCMD_REVERT_QUIT
    xor edx, edx
    xor r8d, r8d
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    call repaint_now
    jmp @done

@h_set_seg:
    cmp edi, 0
    je @ss_theme
    cmp edi, 1
    je @ss_text
    cmp edi, 2
    je @ss_idle
    cmp edi, 3
    je @ss_poll
    cmp edi, 4
    je @ss_mult
    jmp @done
@ss_theme:
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_theme], r12d
    mov edx, PL_UNKNOWN
    call active_mon_ptr
    test rax, rax
    jz @st_apply
    mov edx, DWORD PTR [rax + MONITOR_REC.mon_line]
@st_apply:
    mov ecx, r12d
    call theme_set_active
    call settings_save
    call repaint_now
    jmp @done
@ss_text:
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_text_mode], r12d
    mov ecx, r12d
    call d2d_apply_text_mode
    call settings_save
    call repaint_now
    jmp @done
@ss_idle:
    lea rax, g_idle_vals
    movzx eax, WORD PTR [rax + r12 * 2]
    mov WORD PTR [g_settings + GUI_SETTINGS.set_idle_mins], ax
    call settings_save
    call repaint_now
    jmp @done
@ss_poll:
    lea rax, g_poll_vals
    mov eax, DWORD PTR [rax + r12 * 4]
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_appsync_poll_ms], eax
    call settings_save
    call repaint_now
    jmp @done
@ss_mult:
    lea rax, g_mult_vals
    mov eax, DWORD PTR [rax + r12 * 4]
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_sleep_mult_x10], eax
    mov DWORD PTR g_sleep_mult_x10, eax
    call settings_save
    call repaint_now
    jmp @done

@h_set_sw:
    cmp edi, 0
    je @sw_osdl
    cmp edi, 1
    je @sw_auto
    cmp edi, 2
    je @sw_syncb
    cmp edi, 10
    je @sw_tm
    cmp edi, 11
    je @sw_dwc
    jmp @done
@sw_osdl:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_sync_osd_lang], 1
    call settings_save
    call repaint_now
    jmp @done
@sw_auto:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_autostart], 1
    movzx ecx, BYTE PTR [g_settings + GUI_SETTINGS.set_autostart]
    call sys_autostart_set
    call settings_save
    call repaint_now
    jmp @done
@sw_syncb:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_sync_bright], 1
    call settings_save
    call repaint_now
    jmp @done
@sw_tm:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_target_mode], 1
    movzx ecx, BYTE PTR [g_settings + GUI_SETTINGS.set_target_mode]
    mov edx, DWORD PTR g_active_mon
    call sys_target_veil_sync
    call settings_save
    call repaint_now
    jmp @done
@sw_dwc:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_export_dwc], 1
    call settings_save
    call repaint_now
    jmp @done

@h_set_btn:
    cmp edi, 0
    je @sb_rep
    cmp edi, 1
    je @sb_gh
    cmp edi, 2
    je @sb_quit
    jmp @done
@sb_rep:
    mov ecx, WCMD_REPORT
    mov edx, DWORD PTR g_active_mon
    xor r8d, r8d
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @done
@sb_gh:
    call sys_open_github
    jmp @done
@sb_quit:
    call request_app_quit
    jmp @done

@h_os_sw:
    cmp edi, 0
    je @os_hdr_tog
    ; Taskbar auto-hide
    movzx r8d, BYTE PTR g_os_taskbar_hide
    xor r8d, 1
    mov ecx, WCMD_OS_TASKBAR
    xor edx, edx
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @done
@os_hdr_tog:
    call active_mon_ptr
    test rax, rax
    jz @done
    movzx r8d, BYTE PTR [rax + MONITOR_REC.mon_os_hdr_on]
    xor r8d, 1
    mov ecx, WCMD_OS_HDR
    mov edx, DWORD PTR g_active_mon
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @done

@h_os_seg:
    imul r8d, r12d, 90
    mov ecx, WCMD_OS_ROTATE
    mov edx, DWORD PTR g_active_mon
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @done

@h_os_btn:
    movzx r8d, BYTE PTR g_os_sys_light
    movzx r9d, BYTE PTR g_os_app_light
    test edi, edi
    jnz @os_app_t
    xor r8d, 1
    jmp @os_t_send
@os_app_t:
    xor r9d, 1
@os_t_send:
    mov ecx, WCMD_OS_THEME
    xor edx, edx
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @done

@h_prof_in:
    mov DWORD PTR g_input_focused, 1
    call repaint_now
    jmp @done

@h_prof_save:
    cmp DWORD PTR g_prof_input_len, 0
    jne @ps_go
    lea rcx, s_toast_prof_em
    mov edx, 1
    call app_set_toast
    call repaint_now
    jmp @done
@ps_go:
    mov ecx, WCMD_PROF_SAVE
    mov edx, DWORD PTR g_active_mon
    xor r8d, r8d
    xor r9d, r9d
    lea rax, g_prof_input
    mov QWORD PTR [rsp + 32], rax
    call worker_push_cmd
    mov BYTE PTR g_prof_input, 0
    mov DWORD PTR g_prof_input_len, 0
    call repaint_now
    jmp @done

@h_prof_apply:
    mov ecx, WCMD_PROF_APPLY
    mov edx, DWORD PTR g_active_mon
    mov r8d, edi
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @done

@h_prof_del:
    cmp edi, DWORD PTR g_profile_cnt
    jae @done
    ; Shift remaining profiles left
    mov ecx, edi
    inc ecx
@pd_lp:
    cmp ecx, DWORD PTR g_profile_cnt
    jae @pd_fin
    mov rax, rcx
    imul rax, rax, SIZEOF PROFILE_ENTRY
    lea rdx, g_profiles
    add rdx, rax
    lea r8, [rdx - SIZEOF PROFILE_ENTRY]
    ; Copy SIZEOF PROFILE_ENTRY (preserve index in r12d)
    mov r12d, ecx
    mov rcx, r8
    mov r8d, SIZEOF PROFILE_ENTRY
    extern asm_memcpy:PROC
    call asm_memcpy
    mov ecx, r12d
    inc ecx
    jmp @pd_lp
@pd_fin:
    dec DWORD PTR g_profile_cnt
    lea rcx, s_toast_pdel
    xor edx, edx
    call app_set_toast
    call repaint_now
    jmp @done

@h_sched_sw:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_sched_enabled], 1
    call settings_save
    call repaint_now
    jmp @done

@h_appsync_sw:
    test edi, edi
    jnz @as_mon
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_appsync_enabled], 1
    jmp @as_sv
@as_mon:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_appsync_on_mon], 1
@as_sv:
    call settings_save
    call repaint_now
    jmp @done

@h_hk_sw:
    cmp edi, 100
    je @hks_en
    cmp edi, 101
    je @hks_cur
    cmp edi, 102
    je @hks_ez
    cmp edi, 103
    je @hks_gp
    cmp edi, MAX_HOTKEYS
    jae @done
    mov rax, rdi
    imul rax, rax, SIZEOF HOTKEY_BINDING
    lea rcx, g_hotkeys
    xor BYTE PTR [rcx + rax + HOTKEY_BINDING.hk_enabled], 1
    call sync_hotkeys
    call repaint_now
    jmp @done
@hks_en:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_hk_enabled], 1
    call sync_hotkeys
    call settings_save
    call repaint_now
    jmp @done
@hks_cur:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_hk_cursor], 1
    call settings_save
    call repaint_now
    jmp @done
@hks_ez:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_hk_ez_nav], 1
    call settings_save
    call repaint_now
    jmp @done
@hks_gp:
    xor BYTE PTR [g_settings + GUI_SETTINGS.set_hk_gamepad], 1
    call settings_save
    call repaint_now
    jmp @done

@h_hk_mod:
    cmp edi, MAX_HOTKEYS
    jae @done
    mov rax, rdi
    imul rax, rax, SIZEOF HOTKEY_BINDING
    lea rcx, g_hotkeys
    add rcx, rax
    cmp r12d, 0
    jne @hm1
    xor BYTE PTR [rcx + HOTKEY_BINDING.hk_ctrl], 1
    jmp @hm_sync
@hm1:
    cmp r12d, 1
    jne @hm2
    xor BYTE PTR [rcx + HOTKEY_BINDING.hk_alt], 1
    jmp @hm_sync
@hm2:
    xor BYTE PTR [rcx + HOTKEY_BINDING.hk_shift], 1
@hm_sync:
    call sync_hotkeys
    call repaint_now
    jmp @done

@h_hk_key:
    cmp edi, MAX_HOTKEYS
    jae @done
    mov rax, rdi
    imul rax, rax, SIZEOF HOTKEY_BINDING
    lea rcx, g_hotkeys
    add rcx, rax
    mov eax, DWORD PTR [rcx + HOTKEY_BINDING.hk_key_idx]
    inc eax
    cmp eax, 26
    jb @hkk_ok
    xor eax, eax
@hkk_ok:
    mov DWORD PTR [rcx + HOTKEY_BINDING.hk_key_idx], eax
    lea rdx, g_hk_key_vks
    mov eax, DWORD PTR [rdx + rax * 4]
    mov DWORD PTR [rcx + HOTKEY_BINDING.hk_vk], eax
    call sync_hotkeys
    call repaint_now
    jmp @done

@h_hk_reset:
    call hotkeys_reset_defaults
    call sync_hotkeys
    lea rcx, s_toast_hk_rst
    xor edx, edx
    call app_set_toast
    call repaint_now

@done:
    add rsp, 72
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
handle_click ENDP

; =============================================================================
; Main Window Procedure (Frameless DWM Rounded + Direct2D Paint + Full Input)
; =============================================================================
main_wndproc PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 80         ; 3 pushes(24)+8+80 = 112 (16*7)
    mov rbx, rcx        ; hwnd
    mov esi, edx        ; msg
    mov rdi, r8         ; wParam
    mov QWORD PTR [rsp + 64], r9 ; lParam

    cmp esi, WM_PAINT
    je @on_paint
    cmp esi, WM_PRINT
    je @on_printclient
    cmp esi, WM_PRINTCLIENT
    je @on_printclient
    cmp esi, WM_ERASEBKGND
    je @ret_one
    cmp esi, WM_SIZE
    je @on_size
    cmp esi, WM_NCCALCSIZE
    je @on_nccalc
    cmp esi, WM_NCHITTEST
    je @on_nchittest
    cmp esi, WM_GETMINMAXINFO
    je @on_minmax
    cmp esi, WM_MOUSEMOVE
    je @on_mousemove
    cmp esi, WM_LBUTTONDOWN
    je @on_lbuttondown
    cmp esi, WM_LBUTTONUP
    je @on_lbuttonup
    cmp esi, WM_MOUSEWHEEL
    je @on_wheel
    cmp esi, WM_KEYDOWN
    je @on_keydown
    cmp esi, WM_CHAR
    je @on_char
    cmp esi, WM_APP_WORKER_DONE
    je @on_worker_done
    cmp esi, WM_APP_TRAY
    je @on_tray
    cmp esi, WM_TIMER
    je @on_timer
    cmp esi, WM_SETCURSOR
    je @on_cursor
    cmp esi, WM_CLOSE
    je @on_close
    cmp esi, WM_DESTROY
    je @on_destroy

@def:
    mov rcx, rbx
    mov edx, esi
    mov r8, rdi
    mov r9, QWORD PTR [rsp + 64]
    call DefWindowProcW
    add rsp, 80
    pop rdi
    pop rsi
    pop rbx
    ret

@ret_one:
    mov eax, 1
    add rsp, 80
    pop rdi
    pop rsi
    pop rbx
    ret

@on_paint:
    call ui_render_frame
    mov rcx, rbx
    xor edx, edx
    call ValidateRect
    xor eax, eax
    add rsp, 80
    pop rdi
    pop rsi
    pop rbx
    ret

@on_printclient:
    mov rcx, rbx
    mov rdx, rdi
    call d2d_render_to_dc
    xor eax, eax
    add rsp, 80
    pop rdi
    pop rsi
    pop rbx
    ret

@on_size:
    mov r9, QWORD PTR [rsp + 64]
    mov ecx, r9d
    and ecx, 0FFFFh
    mov edx, r9d
    shr edx, 16
    call d2d_resize
    call repaint_now
    xor eax, eax
    add rsp, 80
    pop rdi
    pop rsi
    pop rbx
    ret

@on_nccalc:
    ; Frameless client area covers entire window (with maximized bezel inset!)
    test rdi, rdi
    jz @ret_zero
    mov rcx, rbx
    call IsZoomed
    test eax, eax
    jz @ret_zero
    ; Inset 8px when maximized so content never bleeds off-screen
    mov r9, QWORD PTR [rsp + 64]
    add DWORD PTR [r9 + 0], 8
    add DWORD PTR [r9 + 4], 8
    sub DWORD PTR [r9 + 8], 8
    sub DWORD PTR [r9 + 12], 8
    jmp @ret_zero

@on_nchittest:
    ; Convert screen coords (lParam) to client coords
    mov r9, QWORD PTR [rsp + 64]
    movsx eax, r9w
    mov DWORD PTR [rsp + 48], eax   ; pt.x
    sar r9d, 16
    mov DWORD PTR [rsp + 52], r9d   ; pt.y
    mov rcx, rbx
    lea rdx, [rsp + 48]
    call ScreenToClient

    mov rcx, rbx
    lea rdx, [rsp + 32] ; RECT
    call GetClientRect

    ; Query IsZoomed BEFORE loading x/y/w/h into volatile registers!
    mov rcx, rbx
    call IsZoomed

    mov r8d, DWORD PTR [rsp + 32 + 8]  ; w
    mov r9d, DWORD PTR [rsp + 32 + 12] ; h
    mov ecx, DWORD PTR [rsp + 48]      ; x
    mov edx, DWORD PTR [rsp + 52]      ; y

    test eax, eax
    jnz @chk_cap

    mov r10d, 6
    mov r11d, r8d
    sub r11d, 6
    mov eax, r9d
    sub eax, 6

    cmp edx, r10d
    jge @nc_bot
    cmp ecx, r10d
    jl @ht_tl
    cmp ecx, r11d
    jg @ht_tr
    mov eax, HTTOP
    jmp @ret_ax
@ht_tl:
    mov eax, HTTOPLEFT
    jmp @ret_ax
@ht_tr:
    mov eax, HTTOPRIGHT
    jmp @ret_ax
@nc_bot:
    cmp edx, eax
    jle @nc_lr
    cmp ecx, r10d
    jl @ht_bl
    cmp ecx, r11d
    jg @ht_br
    mov eax, HTBOTTOM
    jmp @ret_ax
@ht_bl:
    mov eax, HTBOTTOMLEFT
    jmp @ret_ax
@ht_br:
    mov eax, HTBOTTOMRIGHT
    jmp @ret_ax
@nc_lr:
    cmp ecx, r10d
    jge @nc_r
    mov eax, HTLEFT
    jmp @ret_ax
@nc_r:
    cmp ecx, r11d
    jle @chk_cap
    mov eax, HTRIGHT
    jmp @ret_ax

@chk_cap:
    ; Titlebar drag area: y < 40 && (x < 128 || (x >= g_drag_x_min && x < g_drag_x_max))
    cmp edx, 40
    jge @ht_client
    cmp ecx, 128
    jl @ht_cap
    cvtsi2ss xmm0, ecx
    ucomiss xmm0, DWORD PTR g_drag_x_min
    jb @ht_client
    ucomiss xmm0, DWORD PTR g_drag_x_max
    jae @ht_client
@ht_cap:
    mov eax, HTCAPTION
    jmp @ret_ax
@ht_client:
    mov eax, HTCLIENT
@ret_ax:
    add rsp, 80
    pop rdi
    pop rsi
    pop rbx
    ret

@on_minmax:
    ; Enforce minimum window size 820x540 (MINMAXINFO.ptMinTrackSize at +24)
    mov r9, QWORD PTR [rsp + 64]
    mov DWORD PTR [r9 + 24], 820
    mov DWORD PTR [r9 + 28], 540
    jmp @ret_zero

@on_mousemove:
    mov r9, QWORD PTR [rsp + 64]
    movsx eax, r9w
    cvtsi2ss xmm0, eax
    sar r9d, 16
    cvtsi2ss xmm1, r9d

    ; Active slider drag?
    cmp DWORD PTR g_dragging_slider, 0
    je @mm_hover
    call slider_val_from_x
    cmp DWORD PTR g_dragging_slider, 2
    je @drag_set
    mov ecx, DWORD PTR g_drag_feat_idx
    mov edx, eax
    xor r8d, r8d
    call trigger_feature_write
    jmp @ret_zero
@drag_set:
    mov WORD PTR [g_settings + GUI_SETTINGS.set_idle_level], ax
    call repaint_now
    jmp @ret_zero

@mm_hover:
    call ui_hit_test
    xor ecx, ecx
    xor edx, edx
    xor r8d, r8d
    test rax, rax
    jz @upd_hov
    mov ecx, DWORD PTR [rax + HIT_REGION.hr_kind]
    mov edx, DWORD PTR [rax + HIT_REGION.hr_id]
    mov r8d, DWORD PTR [rax + HIT_REGION.hr_sub]
@upd_hov:
    cmp ecx, DWORD PTR g_hover_kind
    jne @hov_chg
    cmp edx, DWORD PTR g_hover_id
    jne @hov_chg
    cmp r8d, DWORD PTR g_hover_sub
    je @ret_zero
@hov_chg:
    mov DWORD PTR g_hover_kind, ecx
    mov DWORD PTR g_hover_id, edx
    mov DWORD PTR g_hover_sub, r8d
    call repaint_now
    jmp @ret_zero

@on_lbuttondown:
    mov r9, QWORD PTR [rsp + 64]
    movsx eax, r9w
    cvtsi2ss xmm0, eax
    sar r9d, 16
    cvtsi2ss xmm1, r9d
    movss DWORD PTR [rsp + 48], xmm0
    movss DWORD PTR [rsp + 52], xmm1
    call ui_hit_test
    mov rcx, rax
    movss xmm1, DWORD PTR [rsp + 48]
    movss xmm2, DWORD PTR [rsp + 52]
    call handle_click
    jmp @ret_zero

@on_lbuttonup:
    cmp DWORD PTR g_dragging_slider, 0
    je @ret_zero
    cmp DWORD PTR g_dragging_slider, 2
    jne @lu_rel
    call settings_save
@lu_rel:
    mov DWORD PTR g_dragging_slider, 0
    call ReleaseCapture
    call repaint_now
    jmp @ret_zero

@on_wheel:
    ; High word of wParam is signed wheel delta (120 per notch)
    mov eax, edi
    sar eax, 16
    cvtsi2ss xmm0, eax
    divss xmm0, DWORD PTR f_120
    mulss xmm0, DWORD PTR f_48
    movss xmm1, DWORD PTR g_scroll_y
    subss xmm1, xmm0
    xorps xmm2, xmm2
    maxss xmm1, xmm2
    ; Clamp max scroll = max(0, g_content_h - (g_win_h - 40))
    movss xmm3, DWORD PTR g_win_h
    subss xmm3, DWORD PTR f_40
    movss xmm0, DWORD PTR g_content_h
    subss xmm0, xmm3
    maxss xmm0, xmm2
    minss xmm1, xmm0
    movss DWORD PTR g_scroll_y, xmm1
    call repaint_now
    jmp @ret_zero

@on_keydown:
    cmp edi, VK_ESCAPE
    jne @kd_enter
    mov DWORD PTR g_open_dd_kind, 0
    mov DWORD PTR g_confirm_open, 0
    mov DWORD PTR g_quit_prompt, 0
    mov DWORD PTR g_input_focused, 0
    call repaint_now
    jmp @ret_zero
@kd_enter:
    cmp edi, VK_RETURN
    jne @kd_bs
    cmp DWORD PTR g_input_focused, 0
    je @ret_zero
    cmp DWORD PTR g_prof_input_len, 0
    je @ret_zero
    mov ecx, WCMD_PROF_SAVE
    mov edx, DWORD PTR g_active_mon
    xor r8d, r8d
    xor r9d, r9d
    lea rax, g_prof_input
    mov QWORD PTR [rsp + 32], rax
    call worker_push_cmd
    mov BYTE PTR g_prof_input, 0
    mov DWORD PTR g_prof_input_len, 0
    call repaint_now
    jmp @ret_zero
@kd_bs:
    cmp edi, VK_BACK
    jne @kd_ctrl
    cmp DWORD PTR g_input_focused, 0
    je @ret_zero
    mov eax, DWORD PTR g_prof_input_len
    test eax, eax
    jz @ret_zero
    dec eax
    mov DWORD PTR g_prof_input_len, eax
    lea rcx, g_prof_input
    mov BYTE PTR [rcx + rax], 0
    call repaint_now
    jmp @ret_zero
@kd_ctrl:
    ; Ctrl+1..9 switches monitor tab!
    cmp edi, '1'
    jb @ret_zero
    cmp edi, '9'
    ja @ret_zero
    mov ecx, VK_CONTROL
    call GetKeyState
    test ax, 8000h
    jz @ret_zero
    lea eax, [edi - '1']
    cmp eax, DWORD PTR g_monitor_count
    jae @ret_zero
    mov DWORD PTR g_active_mon, eax
    mov ecx, WCMD_LOAD
    mov edx, eax
    xor r8d, r8d
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    call repaint_now
    jmp @ret_zero

@on_char:
    cmp DWORD PTR g_input_focused, 0
    je @ret_zero
    cmp edi, 20h
    jb @ret_zero
    cmp edi, 7Eh
    ja @ret_zero
    mov eax, DWORD PTR g_prof_input_len
    cmp eax, 60
    jae @ret_zero
    lea rcx, g_prof_input
    mov BYTE PTR [rcx + rax], dil
    inc eax
    mov BYTE PTR [rcx + rax], 0
    mov DWORD PTR g_prof_input_len, eax
    call repaint_now
    jmp @ret_zero

@on_worker_done:
    cmp DWORD PTR g_ready_to_quit, 0
    je @wd_paint
    call sys_identify_hide
    xor ecx, ecx
    xor edx, edx
    call sys_target_veil_sync
    call sys_tray_remove
    call worker_stop
    mov rcx, rbx
    call DestroyWindow
    jmp @ret_zero
@wd_paint:
    call repaint_now
    cmp DWORD PTR g_take_screenshot, 0
    je @ret_zero
    cmp DWORD PTR g_scanning, 0
    jne @ret_zero
    call active_mon_ptr
    test rax, rax
    jz @do_shot
    cmp BYTE PTR [rax + MONITOR_REC.mon_loaded], 0
    je @ret_zero
@do_shot:
    mov DWORD PTR g_take_screenshot, 0
    mov rcx, rbx
    call save_screenshot_bmp
    mov rcx, rbx
    call DestroyWindow
    jmp @ret_zero

@on_tray:
    mov r9, QWORD PTR [rsp + 64]
    cmp r9d, WM_LBUTTONUP
    je @tray_toggle
    cmp r9d, WM_RBUTTONUP
    jne @ret_zero
    mov rcx, rbx
    mov edx, DWORD PTR g_active_mon
    call sys_tray_show_menu
    cmp eax, TRAY_CMD_SHOW
    je @tray_toggle
    cmp eax, TRAY_CMD_RESCAN
    je @tray_rescan
    cmp eax, TRAY_CMD_QUIT
    je @tray_quit
    cmp eax, 5100
    jb @ret_zero
    sub eax, 5100
    cmp eax, DWORD PTR g_monitor_count
    jae @ret_zero
    mov DWORD PTR g_active_mon, eax
    mov rcx, rbx
    mov edx, SW_RESTORE
    call ShowWindow
    mov rcx, rbx
    call SetForegroundWindow
    call repaint_now
    jmp @ret_zero
@tray_toggle:
    mov rcx, rbx
    call IsWindowVisible
    test eax, eax
    jz @tray_show
    mov rcx, rbx
    mov edx, SW_HIDE
    call ShowWindow
    jmp @ret_zero
@tray_show:
    mov rcx, rbx
    mov edx, SW_SHOWNORMAL
    call ShowWindow
    mov rcx, rbx
    call SetForegroundWindow
    call repaint_now
    jmp @ret_zero
@tray_rescan:
    mov ecx, WCMD_DISCOVER
    xor edx, edx
    mov r8d, 1
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    jmp @ret_zero
@tray_quit:
    call request_app_quit
    jmp @ret_zero

@on_timer:
    cmp edi, TIMER_IDENTIFY_ID
    jne @t_main
    mov rcx, rbx
    mov edx, TIMER_IDENTIFY_ID
    call KillTimer
    call sys_identify_hide
    jmp @ret_zero
@t_main:
    call sys_target_veil_tick
    ; Auto-dismiss expired toast
    cmp BYTE PTR g_toast_msg, 0
    je @ret_zero
    call GetTickCount64
    cmp rax, QWORD PTR g_toast_until
    jb @ret_zero
    mov BYTE PTR g_toast_msg, 0
    call repaint_now
    jmp @ret_zero

@on_cursor:
    mov r9, QWORD PTR [rsp + 64]
    cmp r9w, HTCLIENT
    jne @def
    mov edx, IDC_ARROW
    cmp DWORD PTR g_hover_kind, 0
    je @set_cur
    mov edx, IDC_HAND
    cmp DWORD PTR g_hover_kind, HIT_PROFILE_INPUT
    jne @set_cur
    mov edx, IDC_IBEAM
@set_cur:
    xor ecx, ecx
    call LoadCursorW
    mov rcx, rax
    call SetCursor
    jmp @ret_one

@on_close:
    ; Closing window hides to system tray (matching Rust app behavior!)
    mov rcx, rbx
    mov edx, SW_HIDE
    call ShowWindow
    jmp @ret_zero

@on_destroy:
    call sys_identify_hide
    xor ecx, ecx
    xor edx, edx
    call sys_target_veil_sync
    call sys_tray_remove
    call d2d_shutdown
    xor ecx, ecx
    call PostQuitMessage
@ret_zero:
    xor eax, eax
    add rsp, 80
    pop rdi
    pop rsi
    pop rbx
    ret
main_wndproc ENDP

; Helper: save_screenshot_bmp(rcx=hwnd) -> renders Direct2D into 32-bit DIB and writes build\shot.bmp
save_screenshot_bmp PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    sub rsp, 168        ; 6 pushes(48)+8+168 = 224 (16-aligned)
                        ; [rsp+64..79]=RECT, [rsp+80..119]=BITMAPINFOHEADER(40), [rsp+120..135]=BMPFILEHDR(14), [rsp+144]=bits, [rsp+152]=written
    mov rbx, rcx
    mov rcx, rbx
    lea rdx, [rsp + 64]
    call GetClientRect
    mov r12d, DWORD PTR [rsp + 64 + 8]  ; w
    mov r13d, DWORD PTR [rsp + 64 + 12] ; h
    test r12d, r12d
    jle @done
    test r13d, r13d
    jle @done

    xor ecx, ecx
    call CreateCompatibleDC
    mov rsi, rax
    test rsi, rsi
    jz @done

    ; Setup bottom-up 32bpp BITMAPINFOHEADER (so BMP file is standard!)
    lea rcx, [rsp + 80]
    mov edx, 40
    call asm_zero
    mov DWORD PTR [rsp + 80 + 0], 40    ; biSize
    mov DWORD PTR [rsp + 80 + 4], r12d  ; biWidth
    mov DWORD PTR [rsp + 80 + 8], r13d  ; biHeight (positive = bottom-up standard BMP)
    mov WORD  PTR [rsp + 80 + 12], 1    ; biPlanes
    mov WORD  PTR [rsp + 80 + 14], 32   ; biBitCount
    mov eax, r12d
    imul eax, r13d
    shl eax, 2                          ; img_bytes = w * h * 4
    mov r14d, eax
    mov DWORD PTR [rsp + 80 + 20], r14d ; biSizeImage

    mov QWORD PTR [rsp + 144], 0
    mov rcx, rsi
    lea rdx, [rsp + 80]
    xor r8d, r8d
    lea r9, [rsp + 144]
    mov QWORD PTR [rsp + 32], 0
    mov DWORD PTR [rsp + 40], 0
    call CreateDIBSection
    mov rdi, rax
    test rdi, rdi
    jz @del_dc

    mov rcx, rsi
    mov rdx, rdi
    call SelectObject

    ; Render full Direct2D + DirectWrite frame into memDC!
    mov rcx, rbx
    mov rdx, rsi
    call d2d_render_to_dc

    ; Write 14-byte BITMAPFILEHEADER + 40-byte BITMAPINFOHEADER + pixel data
    lea rcx, s_shot_path
    mov edx, GENERIC_WRITE
    xor r8d, r8d
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], CREATE_ALWAYS
    mov DWORD PTR [rsp + 40], FILE_ATTRIBUTE_NORM
    mov QWORD PTR [rsp + 48], 0
    call CreateFileA
    cmp rax, INVALID_HANDLE_VAL
    je @del_bmp
    mov rbx, rax        ; hFile

    mov WORD PTR [rsp + 120 + 0], 4D42h ; "BM"
    lea eax, [r14d + 54]
    mov DWORD PTR [rsp + 120 + 2], eax  ; bfSize
    mov DWORD PTR [rsp + 120 + 6], 0
    mov DWORD PTR [rsp + 120 + 10], 54  ; bfOffBits

    mov rcx, rbx
    lea rdx, [rsp + 120]
    mov r8d, 14
    lea r9, [rsp + 152]
    mov QWORD PTR [rsp + 32], 0
    call WriteFile

    mov rcx, rbx
    lea rdx, [rsp + 80]
    mov r8d, 40
    lea r9, [rsp + 152]
    mov QWORD PTR [rsp + 32], 0
    call WriteFile

    mov rcx, rbx
    mov rdx, QWORD PTR [rsp + 144]
    mov r8d, r14d
    lea r9, [rsp + 152]
    mov QWORD PTR [rsp + 32], 0
    call WriteFile

    mov rcx, rbx
    call CloseHandle

@del_bmp:
    mov rcx, rdi
    call DeleteObject
@del_dc:
    mov rcx, rsi
    call DeleteDC
@done:
    add rsp, 168
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
save_screenshot_bmp ENDP

; =============================================================================
; Zero-CRT Windows GUI Entrypoint (WinMainCRTStartup)
; =============================================================================
PUBLIC WinMainCRTStartup
WinMainCRTStartup PROC
    sub rsp, 248        ; 8+248 = 256 (16-aligned)
                        ; [rsp+96..175]=WNDCLASSEXW(80), [rsp+176..223]=MSG(48), [rsp+224..239]=MARGINS(16)

    ; Per-Monitor V2 DPI Awareness
    mov rcx, DPI_AWARE_PM_V2
    call SetProcessDpiAwarenessContext

    call ddc_init_timer

    ; Quick CLI flag scan (--version, --tray)
    call GetCommandLineA
    mov rbx, rax
    mov rcx, rbx
    call asm_strlen
    mov rsi, rax
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_ver
    mov r9d, 9
    call asm_contains_ci
    cmp rax, -1
    je @chk_tray
    lea rcx, s_ver_line
    xor edx, edx
    call asm_print_stdout
    xor ecx, ecx
    call ExitProcess
@chk_tray:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_tray
    mov r9d, 6
    call asm_contains_ci
    cmp rax, -1
    je @chk_bf
    mov DWORD PTR g_start_in_tray, 1
@chk_bf:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_bframes
    mov r9d, 14
    call asm_contains_ci
    cmp rax, -1
    je @chk_shot
    mov DWORD PTR g_bench_frames, 1
@chk_shot:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_shot
    mov r9d, 12
    call asm_contains_ci
    cmp rax, -1
    je @chk_pg
    mov DWORD PTR g_take_screenshot, 1
@chk_pg:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_pg_col
    mov r9d, 12
    call asm_contains_ci
    cmp rax, -1
    je @p_gam
    mov DWORD PTR g_active_page, PAGE_COLOR
    jmp @no_tray
@p_gam:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_pg_gam
    mov r9d, 13
    call asm_contains_ci
    cmp rax, -1
    je @p_oled
    mov DWORD PTR g_active_page, PAGE_GAMING
    jmp @no_tray
@p_oled:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_pg_oled
    mov r9d, 11
    call asm_contains_ci
    cmp rax, -1
    je @p_inp
    mov DWORD PTR g_active_page, PAGE_OLED
    jmp @no_tray
@p_inp:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_pg_inp
    mov r9d, 13
    call asm_contains_ci
    cmp rax, -1
    je @p_sys
    mov DWORD PTR g_active_page, PAGE_INPUTS
    jmp @no_tray
@p_sys:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_pg_sys
    mov r9d, 13
    call asm_contains_ci
    cmp rax, -1
    je @p_prof
    mov DWORD PTR g_active_page, PAGE_SYSTEM
    jmp @no_tray
@p_prof:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_pg_prof
    mov r9d, 15
    call asm_contains_ci
    cmp rax, -1
    je @p_hk
    mov DWORD PTR g_active_page, PAGE_PROFILES
    jmp @no_tray
@p_hk:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_pg_hk
    mov r9d, 14
    call asm_contains_ci
    cmp rax, -1
    je @p_set
    mov DWORD PTR g_active_page, PAGE_HOTKEYS
    jmp @no_tray
@p_set:
    mov rcx, rbx
    mov rdx, rsi
    lea r8, s_flag_pg_set
    mov r9d, 15
    call asm_contains_ci
    cmp rax, -1
    je @no_tray
    mov DWORD PTR g_active_page, PAGE_SETTINGS
@no_tray:

    call settings_load

    xor ecx, ecx
    call GetModuleHandleW
    mov QWORD PTR g_hinst, rax

    ; Register Main Window Class
    lea rcx, [rsp + 96]
    mov edx, 80
    call asm_zero
    mov DWORD PTR [rsp + 96 + 0], 80
    mov DWORD PTR [rsp + 96 + 4], (CS_HREDRAW OR CS_VREDRAW OR CS_DBLCLKS)
    lea rax, main_wndproc
    mov QWORD PTR [rsp + 96 + 8], rax
    mov rax, QWORD PTR g_hinst
    mov QWORD PTR [rsp + 96 + 24], rax
    ; App Icon #1
    mov rcx, rax
    mov edx, 1
    call LoadIconW
    mov QWORD PTR [rsp + 96 + 32], rax
    mov QWORD PTR [rsp + 96 + 72], rax
    xor ecx, ecx
    mov edx, IDC_ARROW
    call LoadCursorW
    mov QWORD PTR [rsp + 96 + 40], rax
    lea rax, ws_wnd_cls
    mov QWORD PTR [rsp + 96 + 64], rax
    lea rcx, [rsp + 96]
    call RegisterClassExW

    ; Center 1060 x 740 window on primary display (exact match to gui/src/main.rs!)
    mov ecx, SM_CXSCREEN
    call GetSystemMetrics
    sub eax, 1060
    sar eax, 1
    mov ebx, eax
    mov ecx, SM_CYSCREEN
    call GetSystemMetrics
    sub eax, 740
    sar eax, 1
    mov esi, eax

    mov ecx, WS_EX_APPWINDOW
    lea rdx, ws_wnd_cls
    lea r8, ws_wnd_title
    mov r9d, (WS_POPUP OR WS_THICKFRAME OR WS_MINIMIZEBOX OR WS_MAXIMIZEBOX OR WS_SYSMENU OR WS_CLIPCHILDREN)
    mov DWORD PTR [rsp + 32], ebx
    mov DWORD PTR [rsp + 40], esi
    mov DWORD PTR [rsp + 48], 1060
    mov DWORD PTR [rsp + 56], 740
    mov QWORD PTR [rsp + 64], 0
    mov QWORD PTR [rsp + 72], 0
    mov rax, QWORD PTR g_hinst
    mov QWORD PTR [rsp + 80], rax
    mov QWORD PTR [rsp + 88], 0
    call CreateWindowExW
    test rax, rax
    jz @fail
    mov rdi, rax
    mov QWORD PTR g_main_hwnd, rdi

    ; Enable Win11 Rounded Corners + Dark Mode + 1px DWM drop shadow frame!
    mov DWORD PTR [rsp + 224], DWMWCP_ROUND
    mov rcx, rdi
    mov edx, DWMWA_WINDOW_CORNER_PREFERENCE
    lea r8, [rsp + 224]
    mov r9d, 4
    call DwmSetWindowAttribute

    mov DWORD PTR [rsp + 224], 1
    mov rcx, rdi
    mov edx, DWMWA_USE_IMMERSIVE_DARK_MODE
    lea r8, [rsp + 224]
    mov r9d, 4
    call DwmSetWindowAttribute

    mov DWORD PTR [rsp + 224 + 0], 0
    mov DWORD PTR [rsp + 224 + 4], 0
    mov DWORD PTR [rsp + 224 + 8], 1
    mov DWORD PTR [rsp + 224 + 12], 0
    mov rcx, rdi
    lea rdx, [rsp + 224]
    call DwmExtendFrameIntoClientArea

    ; Init Direct2D + DirectWrite!
    mov rcx, rdi
    call d2d_init
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_text_mode]
    call d2d_apply_text_mode

    ; Init System Tray & HotKeys & Background Worker Thread
    mov rcx, rdi
    call sys_tray_init
    call sync_hotkeys
    mov rcx, rdi
    call worker_start

    ; 250ms UI tick timer (Target Mode veil z-order + toast expiry)
    mov rcx, rdi
    mov edx, TIMER_TICK_ID
    mov r8d, 250
    xor r9d, r9d
    call SetTimer

    ; Show Window immediately (first frame paints instantaneously while DDC discovers async!)
    cmp DWORD PTR g_start_in_tray, 0
    jne @msg_lp
    mov rcx, rdi
    mov edx, SW_SHOWNORMAL
    call ShowWindow
    mov rcx, rdi
    call UpdateWindow

    ; Optional --bench-frames mode: render 120 full Direct2D frames and report avg us/frame
    cmp DWORD PTR g_bench_frames, 0
    je @msg_lp
    ; Warmup 5 frames
    mov ebx, 5
@bf_w:
    call ui_render_frame
    dec ebx
    jnz @bf_w
    mov QWORD PTR g_frame_count, 0
    mov QWORD PTR g_frame_total_us, 0
    mov ebx, 120
@bf_lp:
    call ui_render_frame
    dec ebx
    jnz @bf_lp
    mov rax, QWORD PTR g_frame_total_us
    xor edx, edx
    mov rcx, QWORD PTR g_frame_count
    test rcx, rcx
    jz @done
    div rcx
    mov rbx, rax
    lea rcx, s_bf_pfx
    xor edx, edx
    call asm_print_stdout
    mov rcx, rbx
    lea rdx, g_bf_buf
    call asm_u32_to_str
    lea rcx, g_bf_buf
    xor edx, edx
    call asm_print_stdout
    lea rcx, s_bf_hr
    xor edx, edx
    call asm_print_stdout
    mov ecx, DWORD PTR g_last_end_hr
    shr ecx, 16
    mov edx, 4
    lea r8, g_bf_buf
    call asm_u16_to_hex
    lea rcx, g_bf_buf
    xor edx, edx
    call asm_print_stdout
    mov ecx, DWORD PTR g_last_end_hr
    and ecx, 0FFFFh
    mov edx, 4
    lea r8, g_bf_buf
    call asm_u16_to_hex
    lea rcx, g_bf_buf
    xor edx, edx
    call asm_print_stdout
    lea rcx, s_bf_nl
    xor edx, edx
    call asm_print_stdout
    jmp @done

@msg_lp:
    lea rcx, [rsp + 176]
    xor edx, edx
    xor r8d, r8d
    xor r9d, r9d
    call GetMessageW
    cmp eax, 0
    jle @done
    lea rcx, [rsp + 176]
    call TranslateMessage
    lea rcx, [rsp + 176]
    call DispatchMessageW
    jmp @msg_lp

@done:
    call worker_stop
    xor ecx, ecx
    call ExitProcess
@fail:
    mov ecx, 1
    call ExitProcess
WinMainCRTStartup ENDP

END
