; =============================================================================
; AssemblyDisplay - Async DDC/CI Worker Thread, State Store & Automation
; Pure x86-64 MASM - SRWLock + ConditionVariable Queue, Slider Coalescing
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN InitializeSRWLock:PROC
EXTERN AcquireSRWLockExclusive:PROC
EXTERN ReleaseSRWLockExclusive:PROC
EXTERN InitializeConditionVariable:PROC
EXTERN SleepConditionVariableSRW:PROC
EXTERN WakeConditionVariable:PROC
EXTERN CreateThread:PROC
EXTERN PostMessageW:PROC
EXTERN CloseHandle:PROC
EXTERN WaitForSingleObject:PROC
EXTERN GetTickCount64:PROC
EXTERN Sleep:PROC

EXTERN g_monitors:BYTE
EXTERN g_monitor_count:DWORD
EXTERN g_sleep_mult_x10:DWORD
EXTERN g_os_sys_light:BYTE
EXTERN g_os_app_light:BYTE
EXTERN g_os_taskbar_hide:BYTE

EXTERN ddc_discover:PROC
EXTERN ddc_load_monitor:PROC
EXTERN ddc_get_vcp:PROC
EXTERN ddc_set_vcp:PROC
EXTERN ddc_close_all:PROC
EXTERN os_set_hdr:PROC
EXTERN os_rotate_display:PROC
EXTERN os_set_taskbar_autohide:PROC
EXTERN os_set_themes:PROC
EXTERN os_refresh_globals:PROC
EXTERN os_monitor_idx_under_cursor:PROC
EXTERN feature_apply_vcp:PROC
EXTERN monitor_feature_lookup:PROC
EXTERN monitor_compute_visible_pages:PROC
EXTERN monitor_count_changes:PROC
EXTERN theme_set_active:PROC
EXTERN sys_clipboard_copy_utf8:PROC
EXTERN sys_autostart_get:PROC
EXTERN asm_zero:PROC
EXTERN asm_strlen:PROC
EXTERN asm_strcpy:PROC
EXTERN asm_strcat:PROC
EXTERN asm_memcpy:PROC
EXTERN asm_u32_to_str:PROC
EXTERN asm_u16_to_hex:PROC
EXTERN asm_config_dir:PROC
EXTERN asm_read_file_all:PROC
EXTERN asm_write_file_all:PROC

.const
    ; 21 HotKey Action Labels (exact match to src/automation/hotkeys.rs)
    hk_l0   DB "EZ OSD Menu (Open / Cycle)", 0
    hk_l1   DB "Brightness +5", 0
    hk_l2   DB "Brightness -5", 0
    hk_l3   DB "Toggle Crosshair", 0
    hk_l4   DB "Cycle FPS Counter", 0
    hk_l5   DB "Cycle Input Source", 0
    hk_l6   DB "Contrast +5", 0
    hk_l7   DB "Contrast -5", 0
    hk_l8   DB "Saturation +5", 0
    hk_l9   DB "Saturation -5", 0
    hk_l10  DB "OverDrive +1", 0
    hk_l11  DB "OverDrive -1", 0
    hk_l12  DB "Blue Light Filter +1", 0
    hk_l13  DB "Blue Light Filter -1", 0
    hk_l14  DB "Shadow Boost +1", 0
    hk_l15  DB "Shadow Boost -1", 0
    hk_l16  DB "Toggle ASCR", 0
    hk_l17  DB "Toggle PIP / PBP", 0
    hk_l18  DB "Toggle Smart KVM", 0
    hk_l19  DB "Switch KVM USB-B / USB-C", 0
    hk_l20  DB "Toggle Power Saving", 0

    PUBLIC g_hk_labels
    g_hk_labels LABEL QWORD
    DQ hk_l0, hk_l1, hk_l2, hk_l3, hk_l4, hk_l5, hk_l6, hk_l7, hk_l8, hk_l9, hk_l10
    DQ hk_l11, hk_l12, hk_l13, hk_l14, hk_l15, hk_l16, hk_l17, hk_l18, hk_l19, hk_l20

    ; 26 HotKey Key Choices (matching gui/src/pages/hotkeys.rs)
    hkk_0   DB "Up", 0
    hkk_1   DB "Down", 0
    hkk_2   DB "Left", 0
    hkk_3   DB "Right", 0
    hkk_4   DB "0", 0
    hkk_5   DB "1", 0
    hkk_6   DB "2", 0
    hkk_7   DB "3", 0
    hkk_8   DB "4", 0
    hkk_9   DB "A", 0
    hkk_10  DB "B", 0
    hkk_11  DB "C", 0
    hkk_12  DB "E", 0
    hkk_13  DB "F", 0
    hkk_14  DB "H", 0
    hkk_15  DB "K", 0
    hkk_16  DB "M", 0
    hkk_17  DB "O", 0
    hkk_18  DB "P", 0
    hkk_19  DB "S", 0
    hkk_20  DB "U", 0
    hkk_21  DB "PageUp", 0
    hkk_22  DB "PageDown", 0
    hkk_23  DB "Space", 0
    hkk_24  DB "Tab", 0
    hkk_25  DB "Enter", 0

    PUBLIC g_hk_key_names
    g_hk_key_names LABEL QWORD
    DQ hkk_0, hkk_1, hkk_2, hkk_3, hkk_4, hkk_5, hkk_6, hkk_7, hkk_8, hkk_9, hkk_10, hkk_11, hkk_12
    DQ hkk_13, hkk_14, hkk_15, hkk_16, hkk_17, hkk_18, hkk_19, hkk_20, hkk_21, hkk_22, hkk_23, hkk_24, hkk_25

    PUBLIC g_hk_key_vks
    g_hk_key_vks DWORD VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, '0', '1', '2', '3', '4'
                 DWORD 'A', 'B', 'C', 'E', 'F', 'H', 'K', 'M', 'O', 'P', 'S', 'U'
                 DWORD VK_PRIOR, VK_NEXT, VK_SPACE, VK_TAB, VK_RETURN

    ; Default hotkey bindings: (enabled, ctrl, alt, shift, key_idx)
    g_hk_defaults LABEL BYTE
    DB 1, 1, 1, 0, 4    ; 0: EzOsdToggle Ctrl+Alt+0
    DB 1, 1, 1, 0, 0    ; 1: BrightnessUp Ctrl+Alt+Up
    DB 1, 1, 1, 0, 1    ; 2: BrightnessDown Ctrl+Alt+Down
    DB 1, 1, 1, 0, 11   ; 3: ToggleCrosshair Ctrl+Alt+C
    DB 1, 1, 1, 0, 13   ; 4: CycleFpsCounter Ctrl+Alt+F
    DB 1, 1, 1, 0, 15   ; 5: CycleInput Ctrl+Alt+K
    DB 0, 1, 1, 0, 21   ; 6: ContrastUp Ctrl+Alt+PageUp
    DB 0, 1, 1, 0, 22   ; 7: ContrastDown Ctrl+Alt+PageDown
    DB 0, 1, 1, 0, 19   ; 8: SaturationUp Ctrl+Alt+S
    DB 0, 1, 1, 1, 19   ; 9: SaturationDown Ctrl+Alt+Shift+S
    DB 0, 1, 1, 0, 17   ; 10: OverdriveUp Ctrl+Alt+O
    DB 0, 1, 1, 1, 17   ; 11: OverdriveDown Ctrl+Alt+Shift+O
    DB 0, 1, 1, 0, 10   ; 12: BlueLightUp Ctrl+Alt+B
    DB 0, 1, 1, 1, 10   ; 13: BlueLightDown Ctrl+Alt+Shift+B
    DB 0, 1, 1, 0, 14   ; 14: ShadowBoostUp Ctrl+Alt+H
    DB 0, 1, 1, 1, 14   ; 15: ShadowBoostDown Ctrl+Alt+Shift+H
    DB 0, 1, 1, 0, 9    ; 16: ToggleAscr Ctrl+Alt+A
    DB 0, 1, 1, 0, 18   ; 17: TogglePipPbp Ctrl+Alt+P
    DB 0, 1, 1, 0, 16   ; 18: ToggleKvm Ctrl+Alt+M
    DB 0, 1, 1, 0, 20   ; 19: SwitchKvmUsb Ctrl+Alt+U
    DB 0, 1, 1, 0, 12   ; 20: TogglePowerSaving Ctrl+Alt+E

    s_settings_file DB "\asm_settings.bin", 0
    s_toast_kept    DB "Kept current settings as baseline", 0
    s_toast_rev     DB "Reverted monitor settings", 0
    s_toast_rep     DB "Support report copied to the clipboard", 0
    s_toast_psave   DB "Saved profile", 0
    s_toast_papp    DB "Applied profile", 0
    s_toast_pdel    DB "Deleted profile", 0
    s_toast_werr    DB "Monitor did not accept that setting", 0
    s_rep_hdr       DB "# AsusDisplay (AssemblyDisplay) Support Report", 13, 10, 13, 10, "Model: ", 0
    s_rep_id        DB 13, 10, "ID: ", 0
    s_rep_ser       DB 13, 10, "Serial: ", 0
    s_rep_caps      DB 13, 10, "Capabilities: ", 0
    s_rep_feats     DB 13, 10, 13, 10, "Features:", 13, 10, 0
    s_rep_nl        DB 13, 10, 0
    s_rep_sep       DB " = ", 0
    s_key_bright    DB "brightness", 0
    s_key_contrast  DB "contrast", 0
    s_key_sat       DB "saturation", 0
    s_key_blf       DB "blue-light", 0
    s_key_red       DB "red", 0
    s_key_green     DB "green", 0
    s_key_blue      DB "blue", 0

.data?
    ALIGN 16
    PUBLIC g_state_lock
    PUBLIC g_main_hwnd
    PUBLIC g_active_mon
    PUBLIC g_active_page
    PUBLIC g_visible_pages
    PUBLIC g_scanning
    PUBLIC g_settings
    PUBLIC g_profiles
    PUBLIC g_profile_cnt
    PUBLIC g_sched_entries
    PUBLIC g_sched_cnt
    PUBLIC g_appsync_rules
    PUBLIC g_appsync_cnt
    PUBLIC g_hotkeys
    PUBLIC g_toast_msg
    PUBLIC g_toast_err
    PUBLIC g_toast_until
    PUBLIC g_ready_to_quit

    g_state_lock        QWORD ?         ; SRWLOCK
    g_queue_lock        QWORD ?         ; SRWLOCK
    g_queue_cv          QWORD ?         ; CONDITION_VARIABLE
    g_worker_thread     QWORD ?
    g_worker_stop       DWORD ?
    g_main_hwnd         QWORD ?

    g_active_mon        DWORD ?
    g_active_page       DWORD ?
    g_visible_pages     DWORD ?
    g_scanning          DWORD ?
    g_ready_to_quit     DWORD ?

    g_settings          GUI_SETTINGS <>
    g_profiles          BYTE (MAX_PROFILES * SIZEOF PROFILE_ENTRY) DUP(?)
    g_profile_cnt       DWORD ?
    g_sched_entries     BYTE (MAX_SCHED_ENTRIES * SIZEOF SCHED_ENTRY) DUP(?)
    g_sched_cnt         DWORD ?
    g_appsync_rules     BYTE (MAX_APPSYNC_RULES * SIZEOF APPSYNC_RULE) DUP(?)
    g_appsync_cnt       DWORD ?
    g_hotkeys           BYTE (MAX_HOTKEYS * SIZEOF HOTKEY_BINDING) DUP(?)

    g_toast_msg         BYTE 128 DUP(?)
    g_toast_err         DWORD ?
    g_toast_until       QWORD ?

    ; Command Ring Buffer
    g_wcmds             BYTE (MAX_WCMDS * SIZEOF WORKER_CMD) DUP(?)
    g_wcmd_head         DWORD ?
    g_wcmd_tail         DWORD ?
    g_wcmd_cnt          DWORD ?

    g_report_buf        BYTE 8192 DUP(?)

.code

; -----------------------------------------------------------------------------
; app_set_toast(rcx=msg_utf8, edx=is_error)
; -----------------------------------------------------------------------------
PUBLIC app_set_toast
app_set_toast PROC
    push rbx
    push rsi
    sub rsp, 40
    mov rbx, rcx
    mov esi, edx
    lea rcx, g_toast_msg
    mov rdx, rbx
    mov r8d, 127
    call asm_strcpy
    mov DWORD PTR g_toast_err, esi
    call GetTickCount64
    mov rcx, 4000
    test esi, esi
    jz @t4
    mov rcx, 8000
@t4:
    add rax, rcx
    mov QWORD PTR g_toast_until, rax
    add rsp, 40
    pop rsi
    pop rbx
    ret
app_set_toast ENDP

; -----------------------------------------------------------------------------
; hotkeys_reset_defaults()
; -----------------------------------------------------------------------------
PUBLIC hotkeys_reset_defaults
hotkeys_reset_defaults PROC
    xor ecx, ecx
    lea r8, g_hotkeys
    lea r9, g_hk_defaults
    lea r10, g_hk_key_vks
@lp:
    cmp ecx, MAX_HOTKEYS
    jae @done
    mov rax, rcx
    imul rax, rax, SIZEOF HOTKEY_BINDING
    lea rdx, [r8 + rax]
    mov DWORD PTR [rdx + HOTKEY_BINDING.hk_action], ecx
    mov rax, rcx
    imul rax, rax, 5
    mov r11b, BYTE PTR [r9 + rax + 0]
    mov BYTE PTR [rdx + HOTKEY_BINDING.hk_enabled], r11b
    mov r11b, BYTE PTR [r9 + rax + 1]
    mov BYTE PTR [rdx + HOTKEY_BINDING.hk_ctrl], r11b
    mov r11b, BYTE PTR [r9 + rax + 2]
    mov BYTE PTR [rdx + HOTKEY_BINDING.hk_alt], r11b
    mov r11b, BYTE PTR [r9 + rax + 3]
    mov BYTE PTR [rdx + HOTKEY_BINDING.hk_shift], r11b
    movzx r11d, BYTE PTR [r9 + rax + 4]
    mov DWORD PTR [rdx + HOTKEY_BINDING.hk_key_idx], r11d
    mov r11d, DWORD PTR [r10 + r11 * 4]
    mov DWORD PTR [rdx + HOTKEY_BINDING.hk_vk], r11d
    inc ecx
    jmp @lp
@done:
    ret
hotkeys_reset_defaults ENDP

; -----------------------------------------------------------------------------
; settings_init_defaults() & settings_load() / settings_save()
; -----------------------------------------------------------------------------
PUBLIC settings_load
settings_load PROC
    sub rsp, 376        ; [rsp+32..351]=path(320)
    ; Defaults first
    lea rcx, g_settings
    mov edx, SIZEOF GUI_SETTINGS
    call asm_zero
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_theme], THEME_ROSEPINE
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_text_mode], TEXT_SMOOTH
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_lang], 0
    mov WORD PTR [g_settings + GUI_SETTINGS.set_idle_level], 5
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_appsync_poll_ms], 2000
    mov DWORD PTR [g_settings + GUI_SETTINGS.set_sleep_mult_x10], 10
    mov BYTE PTR [g_settings + GUI_SETTINGS.set_hk_cursor], 1
    mov BYTE PTR [g_settings + GUI_SETTINGS.set_hk_ez_nav], 1
    mov BYTE PTR [g_settings + GUI_SETTINGS.set_auto_updates], 1

    call hotkeys_reset_defaults

    ; Try reading saved binary settings
    lea rcx, [rsp + 32]
    mov edx, 310
    call asm_config_dir
    lea rcx, [rsp + 32]
    lea rdx, s_settings_file
    mov r8d, 310
    call asm_strcat
    lea rcx, [rsp + 32]
    lea rdx, g_settings
    mov r8d, SIZEOF GUI_SETTINGS + 1
    call asm_read_file_all

    ; Sync autostart live state & sleep mult
    call sys_autostart_get
    mov BYTE PTR [g_settings + GUI_SETTINGS.set_autostart], al
    mov eax, DWORD PTR [g_settings + GUI_SETTINGS.set_sleep_mult_x10]
    cmp eax, 10
    jae @sm_ok
    mov eax, 10
@sm_ok:
    mov DWORD PTR g_sleep_mult_x10, eax

    ; Set initial theme
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_theme]
    mov edx, PL_UNKNOWN
    call theme_set_active

    add rsp, 376
    ret
settings_load ENDP

PUBLIC settings_save
settings_save PROC
    sub rsp, 376
    lea rcx, [rsp + 32]
    mov edx, 310
    call asm_config_dir
    lea rcx, [rsp + 32]
    lea rdx, s_settings_file
    mov r8d, 310
    call asm_strcat
    lea rcx, [rsp + 32]
    lea rdx, g_settings
    mov r8d, SIZEOF GUI_SETTINGS
    call asm_write_file_all
    add rsp, 376
    ret
settings_save ENDP

; -----------------------------------------------------------------------------
; worker_notify_ui() - posts WM_APP_WORKER_DONE to main window
; -----------------------------------------------------------------------------
worker_notify_ui PROC
    mov rcx, QWORD PTR g_main_hwnd
    test rcx, rcx
    jz @ret
    sub rsp, 40
    mov edx, WM_APP_WORKER_DONE
    xor r8d, r8d
    xor r9d, r9d
    call PostMessageW
    add rsp, 40
@ret:
    ret
worker_notify_ui ENDP

; -----------------------------------------------------------------------------
; worker_push_cmd(ecx=kind, edx=mon, r8d=param1, r9d=param2, [rsp+40]=text_or_0)
; Thread-safe push with automatic WCMD_WRITE coalescing!
; -----------------------------------------------------------------------------
PUBLIC worker_push_cmd
worker_push_cmd PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 48         ; 5 pushes(40)+8+48 = 96 (16-aligned); 5th arg was at [rsp+40+40+48] = [rsp+128]
    mov ebx, ecx        ; kind
    mov esi, edx        ; mon
    mov edi, r8d        ; param1
    mov r12d, r9d       ; param2
    mov r13, QWORD PTR [rsp + 128] ; text_or_0

    lea rcx, g_queue_lock
    call AcquireSRWLockExclusive

    ; Coalesce WCMD_WRITE for same (mon, feat_idx=param1)
    cmp ebx, WCMD_WRITE
    jne @enqueue
    mov ecx, DWORD PTR g_wcmd_cnt
    test ecx, ecx
    jz @enqueue
    mov edx, DWORD PTR g_wcmd_head
    lea r8, g_wcmds
@coal_lp:
    mov rax, rdx
    imul rax, rax, SIZEOF WORKER_CMD
    lea r9, [r8 + rax]
    cmp DWORD PTR [r9 + WORKER_CMD.wc_kind], WCMD_WRITE
    jne @coal_nxt
    cmp DWORD PTR [r9 + WORKER_CMD.wc_mon], esi
    jne @coal_nxt
    cmp DWORD PTR [r9 + WORKER_CMD.wc_param1], edi
    jne @coal_nxt
    ; Replace in place!
    mov DWORD PTR [r9 + WORKER_CMD.wc_param2], r12d
    jmp @wake
@coal_nxt:
    inc edx
    and edx, (MAX_WCMDS - 1)
    dec ecx
    jnz @coal_lp

@enqueue:
    cmp DWORD PTR g_wcmd_cnt, MAX_WCMDS
    jae @wake
    mov edx, DWORD PTR g_wcmd_tail
    mov rax, rdx
    imul rax, rax, SIZEOF WORKER_CMD
    lea r9, g_wcmds
    add r9, rax
    mov DWORD PTR [r9 + WORKER_CMD.wc_kind], ebx
    mov DWORD PTR [r9 + WORKER_CMD.wc_mon], esi
    mov DWORD PTR [r9 + WORKER_CMD.wc_param1], edi
    mov DWORD PTR [r9 + WORKER_CMD.wc_param2], r12d
    mov BYTE PTR [r9 + WORKER_CMD.wc_text], 0
    test r13, r13
    jz @no_txt
    lea rcx, [r9 + WORKER_CMD.wc_text]
    mov rdx, r13
    mov r8d, 64
    call asm_strcpy
@no_txt:
    mov eax, DWORD PTR g_wcmd_tail
    inc eax
    and eax, (MAX_WCMDS - 1)
    mov DWORD PTR g_wcmd_tail, eax
    inc DWORD PTR g_wcmd_cnt

@wake:
    lea rcx, g_queue_lock
    call ReleaseSRWLockExclusive
    lea rcx, g_queue_cv
    call WakeConditionVariable

    add rsp, 48
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
worker_push_cmd ENDP

; =============================================================================
; Execute Single Feature Write (handles Continuous, Packed, Toggle, Enum, Action)
; =============================================================================
; exec_feature_write(ecx=mon_idx, edx=feat_idx, r8d=new_val_or_choice_raw)
; =============================================================================
exec_feature_write PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 56         ; 5 pushes(40)+8+56 = 104 -> need 48! Let's use 48: 40+8+48=96
    add rsp, 56
    sub rsp, 48

    cmp ecx, DWORD PTR g_monitor_count
    jae @done
    mov r12d, ecx       ; mon_idx
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax        ; rbx = MONITOR_REC*

    cmp edx, DWORD PTR [rbx + MONITOR_REC.mon_feat_cnt]
    jae @done
    mov rax, rdx
    shl rax, 7
    lea rsi, [rbx + MONITOR_REC.mon_feats + rax] ; rsi = LIVE_FEAT*
    mov rdi, QWORD PTR [rsi + LIVE_FEAT.lf_def]  ; rdi = FEATURE_DEF*
    mov r13d, r8d       ; target val (slider val / 0-1 toggle / raw enum choice / action raw)

    movzx edx, BYTE PTR [rdi + FEATURE_DEF.fdef_code]
    movzx eax, BYTE PTR [rdi + FEATURE_DEF.fdef_kind]

    cmp al, KIND_TOGGLE
    je @w_toggle
    cmp al, KIND_CONTINUOUS
    je @w_cont
    ; Enum or Action
    test BYTE PTR [rdi + FEATURE_DEF.fdef_flags], FF_PACKED
    jz @w_direct
    ; Packed Enum: read-modify-write preserving other byte!
    mov rcx, rbx
    lea r8, [rsp + 32]
    lea r9, [rsp + 36]
    call ddc_get_vcp
    test eax, eax
    jz @w_err
    movzx eax, WORD PTR [rsp + 32]
    movzx ecx, WORD PTR [rdi + FEATURE_DEF.fdef_mask]
    mov r8d, ecx
    not r8d
    and eax, r8d
    and r13d, ecx
    or r13d, eax
    movzx edx, BYTE PTR [rdi + FEATURE_DEF.fdef_code]
    jmp @w_direct

@w_cont:
    test BYTE PTR [rdi + FEATURE_DEF.fdef_flags], FF_PACKED
    jz @w_direct
    ; Packed continuous (0xE9 OSD timeout/transparency)
    mov rcx, rbx
    lea r8, [rsp + 32]
    lea r9, [rsp + 36]
    call ddc_get_vcp
    test eax, eax
    jz @w_err
    movzx eax, WORD PTR [rsp + 32]
    movzx ecx, WORD PTR [rdi + FEATURE_DEF.fdef_mask]
    cmp cx, 0FF00h
    jne @pc_lo
    shl r13d, 8
@pc_lo:
    mov r8d, ecx
    not r8d
    and eax, r8d
    and r13d, ecx
    or r13d, eax
    movzx edx, BYTE PTR [rdi + FEATURE_DEF.fdef_code]
    jmp @w_direct

@w_toggle:
    mov rcx, rbx
    lea r8, [rsp + 32]
    lea r9, [rsp + 36]
    call ddc_get_vcp
    test eax, eax
    jz @w_err
    movzx eax, WORD PTR [rsp + 32]
    movzx ecx, WORD PTR [rdi + FEATURE_DEF.fdef_bit]
    test r13d, r13d
    jz @tg_off
    or eax, ecx
    jmp @tg_send
@tg_off:
    not ecx
    and eax, ecx
@tg_send:
    mov r13d, eax
    movzx edx, BYTE PTR [rdi + FEATURE_DEF.fdef_code]

@w_direct:
    mov rcx, rbx
    mov r8d, r13d
    call ddc_set_vcp
    test eax, eax
    jz @w_err

    ; Clear pending flag
    mov BYTE PTR [rsi + LIVE_FEAT.lf_pending], 0

    ; Post-write delays & dependent feature reloads matching Rust worker/monitor_ops.rs!
    movzx eax, BYTE PTR [rdi + FEATURE_DEF.fdef_code]
    cmp al, VCP_MODE
    je @reload_full
    cmp al, VCP_RESET_MODE
    je @reload_reset
    cmp al, VCP_COLOR_TEMP
    je @reload_rgb
    cmp al, VCP_BLUE_LIGHT
    je @reload_blf
    jmp @recount

@reload_reset:
    mov ecx, 300
    call Sleep
    mov ecx, r12d
    xor edx, edx
    call ddc_load_monitor
    jmp @recount

@reload_full:
    mov BYTE PTR [rbx + MONITOR_REC.mon_reloading_mode], 1
    call worker_notify_ui
    mov ecx, 250
    call Sleep
    mov ecx, r12d
    xor edx, edx
    call ddc_load_monitor
    mov BYTE PTR [rbx + MONITOR_REC.mon_reloading_mode], 0
    jmp @recount

@reload_blf:
    mov ecx, 100
    call Sleep
    mov ecx, r12d
    lea rdx, s_key_bright
    call reload_one_key
    mov ecx, r12d
    lea rdx, s_key_blue
    call reload_one_key
    jmp @recount

@reload_rgb:
    ; Re-read color-temp then red/green/blue
    mov rcx, rbx
    mov edx, VCP_COLOR_TEMP
    lea r8, [rsp + 32]
    lea r9, [rsp + 36]
    call ddc_get_vcp
    mov ecx, r12d
    lea rdx, s_key_red
    call reload_one_key
    mov ecx, r12d
    lea rdx, s_key_green
    call reload_one_key
    mov ecx, r12d
    lea rdx, s_key_blue
    call reload_one_key
    jmp @recount

@w_err:
    mov BYTE PTR [rsi + LIVE_FEAT.lf_pending], 0
    lea rcx, s_toast_werr
    mov edx, 1
    call app_set_toast

@recount:
    mov rcx, rbx
    call monitor_count_changes
@done:
    add rsp, 48
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
exec_feature_write ENDP

; Helper: reload_one_key(ecx=mon_idx, rdx=key_str)
reload_one_key PROC
    push rbx
    push rsi
    sub rsp, 40
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax
    mov rcx, rbx
    call monitor_feature_lookup
    test rax, rax
    jz @done
    mov rsi, rax
    mov rcx, QWORD PTR [rsi + LIVE_FEAT.lf_def]
    movzx edx, BYTE PTR [rcx + FEATURE_DEF.fdef_code]
    mov rcx, rbx
    lea r8, [rsp + 32]
    lea r9, [rsp + 36]
    call ddc_get_vcp
    test eax, eax
    jz @done
    mov rcx, rbx
    mov rdx, rsi
    movzx r8d, WORD PTR [rsp + 32]
    movzx r9d, WORD PTR [rsp + 36]
    call feature_apply_vcp
@done:
    add rsp, 40
    pop rsi
    pop rbx
    ret
reload_one_key ENDP

; =============================================================================
; Baseline Commit / Revert / Compare Hold
; =============================================================================
exec_commit_base PROC
    ; ecx=mon_idx, edx=show_toast
    push rbx
    push rsi
    sub rsp, 40
    cmp ecx, DWORD PTR g_monitor_count
    jae @done
    mov esi, edx
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax
    mov BYTE PTR [rbx + MONITOR_REC.mon_comparing], 0

    xor ecx, ecx
    mov r8d, DWORD PTR [rbx + MONITOR_REC.mon_feat_cnt]
    lea r9, [rbx + MONITOR_REC.mon_feats]
@lp:
    cmp ecx, r8d
    jae @fin
    cmp BYTE PTR [r9 + LIVE_FEAT.lf_has_base], 0
    je @nxt
    mov ax, WORD PTR [r9 + LIVE_FEAT.lf_current]
    mov WORD PTR [r9 + LIVE_FEAT.lf_base_cur], ax
    mov ax, WORD PTR [r9 + LIVE_FEAT.lf_raw_cur]
    mov WORD PTR [r9 + LIVE_FEAT.lf_base_raw], ax
    mov al, BYTE PTR [r9 + LIVE_FEAT.lf_on]
    mov BYTE PTR [r9 + LIVE_FEAT.lf_base_on], al
    mov BYTE PTR [r9 + LIVE_FEAT.lf_changed], 0
    mov r10, QWORD PTR [r9 + LIVE_FEAT.lf_def]
    movzx eax, BYTE PTR [r10 + FEATURE_DEF.fdef_code]
    movzx edx, WORD PTR [r9 + LIVE_FEAT.lf_raw_cur]
    cmp al, VCP_TOGGLES
    jne @st
    and edx, (NOT PIXEL_CLEANING_BIT) AND 0FFFFh
@st:
    mov BYTE PTR [rbx + MONITOR_REC.mon_base_ok + rax], 1
    mov WORD PTR [rbx + MONITOR_REC.mon_base_val + rax * 2], dx
@nxt:
    add r9, SIZEOF LIVE_FEAT
    inc ecx
    jmp @lp
@fin:
    test esi, esi
    jz @done
    lea rcx, s_toast_kept
    xor edx, edx
    call app_set_toast
@done:
    add rsp, 40
    pop rsi
    pop rbx
    ret
exec_commit_base ENDP

exec_revert_base PROC
    ; ecx=mon_idx, edx=show_toast
    push rbx
    push rsi
    push rdi
    sub rsp, 48
    cmp ecx, DWORD PTR g_monitor_count
    jae @done
    mov edi, ecx
    mov esi, edx
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax
    mov BYTE PTR [rbx + MONITOR_REC.mon_comparing], 0

    ; Restore every baseline VCP whose shadow differs (skipping PIXEL_CLEANING_BIT)
    xor ecx, ecx
@lp:
    cmp ecx, 256
    jae @reload
    cmp BYTE PTR [rbx + MONITOR_REC.mon_base_ok + rcx], 0
    je @nxt
    movzx r8d, WORD PTR [rbx + MONITOR_REC.mon_base_val + rcx * 2]
    cmp BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + rcx], 0
    je @send
    cmp WORD PTR [rbx + MONITOR_REC.mon_shadow_cur + rcx * 2], r8w
    je @nxt
@send:
    cmp cl, VCP_TOGGLES
    jne @do_s
    and r8d, (NOT PIXEL_CLEANING_BIT) AND 0FFFFh
@do_s:
    push rcx
    mov edx, ecx
    mov rcx, rbx
    call ddc_set_vcp
    pop rcx
@nxt:
    inc ecx
    jmp @lp
@reload:
    mov ecx, edi
    xor edx, edx
    call ddc_load_monitor
    mov rcx, rbx
    call monitor_count_changes
    test esi, esi
    jz @done
    lea rcx, s_toast_rev
    xor edx, edx
    call app_set_toast
@done:
    add rsp, 48
    pop rdi
    pop rsi
    pop rbx
    ret
exec_revert_base ENDP

exec_compare_hold PROC
    ; ecx=mon_idx, edx=active (1=preview saved, 0=restore edited)
    push rbx
    push rsi
    push rdi
    sub rsp, 48
    cmp ecx, DWORD PTR g_monitor_count
    jae @done
    mov edi, ecx
    mov esi, edx
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax

    test esi, esi
    jz @restore_live
    ; Save current shadow -> mon_cmp_val, apply mon_base_val
    xor ecx, ecx
@sv_lp:
    cmp ecx, 256
    jae @apply_b
    mov al, BYTE PTR [rbx + MONITOR_REC.mon_base_ok + rcx]
    mov BYTE PTR [rbx + MONITOR_REC.mon_cmp_ok + rcx], al
    mov ax, WORD PTR [rbx + MONITOR_REC.mon_shadow_cur + rcx * 2]
    mov WORD PTR [rbx + MONITOR_REC.mon_cmp_val + rcx * 2], ax
    inc ecx
    jmp @sv_lp
@apply_b:
    mov ecx, edi
    xor edx, edx
    call exec_revert_base
    mov BYTE PTR [rbx + MONITOR_REC.mon_comparing], 1
    jmp @done

@restore_live:
    xor ecx, ecx
@rl_lp:
    cmp ecx, 256
    jae @rl_fin
    cmp BYTE PTR [rbx + MONITOR_REC.mon_cmp_ok + rcx], 0
    je @rl_nxt
    movzx r8d, WORD PTR [rbx + MONITOR_REC.mon_cmp_val + rcx * 2]
    cmp cl, VCP_TOGGLES
    jne @rl_s
    and r8d, (NOT PIXEL_CLEANING_BIT) AND 0FFFFh
@rl_s:
    push rcx
    mov edx, ecx
    mov rcx, rbx
    call ddc_set_vcp
    pop rcx
@rl_nxt:
    inc ecx
    jmp @rl_lp
@rl_fin:
    mov BYTE PTR [rbx + MONITOR_REC.mon_comparing], 0
    mov ecx, edi
    xor edx, edx
    call ddc_load_monitor
    mov rcx, rbx
    call monitor_count_changes
@done:
    add rsp, 48
    pop rdi
    pop rsi
    pop rbx
    ret
exec_compare_hold ENDP

; =============================================================================
; Profiles Save / Apply / Delete & Support Report
; =============================================================================
exec_profile_save PROC
    ; ecx=mon_idx, rdx=name_str
    push rbx
    push rsi
    push rdi
    sub rsp, 48
    cmp ecx, DWORD PTR g_monitor_count
    jae @done
    mov esi, DWORD PTR g_profile_cnt
    cmp esi, MAX_PROFILES
    jae @done
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax

    mov rax, rsi
    imul rax, rax, SIZEOF PROFILE_ENTRY
    lea rdi, g_profiles
    add rdi, rax
    push rdx
    mov rcx, rdi
    mov edx, SIZEOF PROFILE_ENTRY
    call asm_zero
    pop rdx

    lea rcx, [rdi + PROFILE_ENTRY.prof_name]
    mov r8d, 64
    call asm_strcpy
    lea rcx, [rdi + PROFILE_ENTRY.prof_model]
    lea rdx, [rbx + MONITOR_REC.mon_model]
    mov r8d, 64
    call asm_strcpy

    ; Capture up to 48 readable undoable VCP values from shadow
    xor ecx, ecx
    xor r8d, r8d
@lp:
    cmp ecx, 256
    jae @fin
    cmp r8d, 48
    jae @fin
    cmp BYTE PTR [rbx + MONITOR_REC.mon_base_ok + rcx], 0
    je @nxt
    mov BYTE PTR [rdi + PROFILE_ENTRY.prof_codes + r8], cl
    movzx eax, WORD PTR [rbx + MONITOR_REC.mon_shadow_cur + rcx * 2]
    cmp cl, VCP_TOGGLES
    jne @st
    and eax, (NOT PIXEL_CLEANING_BIT) AND 0FFFFh
@st:
    mov WORD PTR [rdi + PROFILE_ENTRY.prof_vals + r8 * 2], ax
    inc r8d
@nxt:
    inc ecx
    jmp @lp
@fin:
    mov DWORD PTR [rdi + PROFILE_ENTRY.prof_cnt], r8d
    inc DWORD PTR g_profile_cnt
    lea rcx, s_toast_psave
    xor edx, edx
    call app_set_toast
@done:
    add rsp, 48
    pop rdi
    pop rsi
    pop rbx
    ret
exec_profile_save ENDP

exec_profile_apply PROC
    ; ecx=mon_idx, edx=prof_idx
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 48
    cmp ecx, DWORD PTR g_monitor_count
    jae @done
    cmp edx, DWORD PTR g_profile_cnt
    jae @done
    mov r12d, ecx
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax
    mov rax, rdx
    imul rax, rax, SIZEOF PROFILE_ENTRY
    lea rsi, g_profiles
    add rsi, rax

    xor edi, edi
@lp:
    cmp edi, DWORD PTR [rsi + PROFILE_ENTRY.prof_cnt]
    jae @fin
    movzx edx, BYTE PTR [rsi + PROFILE_ENTRY.prof_codes + rdi]
    movzx r8d, WORD PTR [rsi + PROFILE_ENTRY.prof_vals + rdi * 2]
    cmp dl, VCP_TOGGLES
    jne @st
    and r8d, (NOT PIXEL_CLEANING_BIT) AND 0FFFFh
@st:
    mov rcx, rbx
    call ddc_set_vcp
    inc edi
    jmp @lp
@fin:
    mov ecx, r12d
    xor edx, edx
    call ddc_load_monitor
    mov rcx, rbx
    call monitor_count_changes
    lea rcx, s_toast_papp
    xor edx, edx
    call app_set_toast
@done:
    add rsp, 48
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
exec_profile_apply ENDP

exec_generate_report PROC
    ; ecx=mon_idx
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 48
    cmp ecx, DWORD PTR g_monitor_count
    jae @done
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax

    lea rdi, g_report_buf
    mov BYTE PTR [rdi], 0
    mov rcx, rdi
    lea rdx, s_rep_hdr
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, [rbx + MONITOR_REC.mon_model]
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, s_rep_id
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, [rbx + MONITOR_REC.mon_id]
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, s_rep_ser
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, [rbx + MONITOR_REC.mon_serial]
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, s_rep_caps
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, [rbx + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw]
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, s_rep_feats
    mov r8d, 8190
    call asm_strcat

    xor esi, esi
@lp:
    cmp esi, DWORD PTR [rbx + MONITOR_REC.mon_feat_cnt]
    jae @copy
    mov rax, rsi
    shl rax, 7
    lea r12, [rbx + MONITOR_REC.mon_feats + rax]
    mov r13, QWORD PTR [r12 + LIVE_FEAT.lf_def]
    mov rcx, rdi
    mov rdx, QWORD PTR [r13 + FEATURE_DEF.fdef_key]
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, s_rep_sep
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, [r12 + LIVE_FEAT.lf_text]
    mov r8d, 8190
    call asm_strcat
    mov rcx, rdi
    lea rdx, s_rep_nl
    mov r8d, 8190
    call asm_strcat
    inc esi
    jmp @lp
@copy:
    mov rcx, rdi
    call sys_clipboard_copy_utf8
    lea rcx, s_toast_rep
    xor edx, edx
    call app_set_toast
@done:
    add rsp, 48
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
exec_generate_report ENDP

; =============================================================================
; Background Worker Thread Main Loop
; =============================================================================
worker_thread_proc PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 128        ; local WORKER_CMD copy (80 bytes) at [rsp+32]

@loop:
    lea rcx, g_queue_lock
    call AcquireSRWLockExclusive

    ; Wait while queue empty and not stopping
@wait_chk:
    cmp DWORD PTR g_worker_stop, 0
    jne @unlock_exit
    cmp DWORD PTR g_wcmd_cnt, 0
    jne @pop_cmd
    ; Wait up to 500ms so we can prewarm any unloaded monitors cleanly
    lea rcx, g_queue_cv
    lea rdx, g_queue_lock
    mov r8d, 500
    xor r9d, r9d
    call SleepConditionVariableSRW
    cmp DWORD PTR g_wcmd_cnt, 0
    jne @pop_cmd
    cmp DWORD PTR g_worker_stop, 0
    jne @unlock_exit
    ; Release lock and check if any monitor still needs background prewarm
    lea rcx, g_queue_lock
    call ReleaseSRWLockExclusive
    xor ebx, ebx
@pw_lp:
    cmp ebx, DWORD PTR g_monitor_count
    jae @loop
    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rcx, g_monitors
    cmp BYTE PTR [rcx + rax + MONITOR_REC.mon_loaded], 0
    jne @pw_nxt
    cmp BYTE PTR [rcx + rax + MONITOR_REC.mon_failed], 0
    jne @pw_nxt
    mov ecx, ebx
    xor edx, edx
    call ddc_load_monitor
    call worker_notify_ui
    jmp @loop
@pw_nxt:
    inc ebx
    jmp @pw_lp

@pop_cmd:
    mov eax, DWORD PTR g_wcmd_head
    mov rdx, rax
    imul rdx, rdx, SIZEOF WORKER_CMD
    lea rcx, [rsp + 32]
    lea r8, g_wcmds
    add rdx, r8
    mov r8d, SIZEOF WORKER_CMD
    call asm_memcpy
    mov eax, DWORD PTR g_wcmd_head
    inc eax
    and eax, (MAX_WCMDS - 1)
    mov DWORD PTR g_wcmd_head, eax
    dec DWORD PTR g_wcmd_cnt

    lea rcx, g_queue_lock
    call ReleaseSRWLockExclusive

    ; Dispatch command from [rsp+32]
    mov eax, DWORD PTR [rsp + 32 + WORKER_CMD.wc_kind]
    cmp eax, WCMD_SHUTDOWN
    je @exit
    cmp eax, WCMD_DISCOVER
    je @do_disc
    cmp eax, WCMD_LOAD
    je @do_load
    cmp eax, WCMD_WRITE
    je @do_write
    cmp eax, WCMD_COMPARE_HOLD
    je @do_cmp
    cmp eax, WCMD_COMMIT_BASE
    je @do_commit
    cmp eax, WCMD_REVERT_BASE
    je @do_revert
    cmp eax, WCMD_REVERT_QUIT
    je @do_rev_quit
    cmp eax, WCMD_OS_HDR
    je @do_hdr
    cmp eax, WCMD_OS_ROTATE
    je @do_rot
    cmp eax, WCMD_OS_TASKBAR
    je @do_tb
    cmp eax, WCMD_OS_THEME
    je @do_theme
    cmp eax, WCMD_OS_REFRESH
    je @do_osref
    cmp eax, WCMD_PROF_SAVE
    je @do_psave
    cmp eax, WCMD_PROF_APPLY
    je @do_papp
    cmp eax, WCMD_REPORT
    je @do_rep
    jmp @loop

@do_disc:
    mov DWORD PTR g_scanning, 1
    call worker_notify_ui
    call ddc_discover
    mov DWORD PTR g_scanning, 0
    ; Clamp active monitor
    mov ecx, DWORD PTR g_active_mon
    cmp ecx, eax
    jb @act_ok
    xor ecx, ecx
    mov DWORD PTR g_active_mon, 0
@act_ok:
    call worker_notify_ui
    ; Immediately load active monitor!
    cmp DWORD PTR g_monitor_count, 0
    je @disc_fin
    mov ecx, DWORD PTR g_active_mon
    mov edx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param1] ; fresh/skip_cache
    call ddc_load_monitor
    ; Recompute visible pages & auto theme
    mov ecx, DWORD PTR g_active_mon
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rcx, g_monitors
    add rcx, rax
    push rcx
    call monitor_compute_visible_pages
    mov DWORD PTR g_visible_pages, eax
    pop rcx
    mov edx, DWORD PTR [rcx + MONITOR_REC.mon_line]
    mov ecx, DWORD PTR [g_settings + GUI_SETTINGS.set_theme]
    call theme_set_active
@disc_fin:
    call worker_notify_ui
    jmp @loop

@do_load:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    cmp ecx, DWORD PTR g_monitor_count
    jae @loop
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea r8, g_monitors
    cmp BYTE PTR [r8 + rax + MONITOR_REC.mon_loaded], 0
    jne @ld_vis
    xor edx, edx
    call ddc_load_monitor
@ld_vis:
    mov ecx, DWORD PTR g_active_mon
    cmp ecx, DWORD PTR g_monitor_count
    jae @ld_ntf
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rcx, g_monitors
    add rcx, rax
    call monitor_compute_visible_pages
    mov DWORD PTR g_visible_pages, eax
@ld_ntf:
    call worker_notify_ui
    jmp @loop

@do_write:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    mov edx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param1]
    mov r8d, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param2]
    call exec_feature_write
    call worker_notify_ui
    jmp @loop

@do_cmp:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    mov edx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param1]
    call exec_compare_hold
    call worker_notify_ui
    jmp @loop

@do_commit:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    mov edx, 1
    call exec_commit_base
    call worker_notify_ui
    jmp @loop

@do_revert:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    mov edx, 1
    call exec_revert_base
    call worker_notify_ui
    jmp @loop

@do_rev_quit:
    xor ebx, ebx
@rq_lp:
    cmp ebx, DWORD PTR g_monitor_count
    jae @rq_done
    mov ecx, ebx
    xor edx, edx
    call exec_revert_base
    inc ebx
    jmp @rq_lp
@rq_done:
    mov DWORD PTR g_ready_to_quit, 1
    call worker_notify_ui
    jmp @exit

@do_hdr:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    mov edx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param1]
    call os_set_hdr
    call worker_notify_ui
    jmp @loop

@do_rot:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    mov edx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param1]
    call os_rotate_display
    call worker_notify_ui
    jmp @loop

@do_tb:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param1]
    call os_set_taskbar_autohide
    call worker_notify_ui
    jmp @loop

@do_theme:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param1]
    mov edx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param2]
    call os_set_themes
    call worker_notify_ui
    jmp @loop

@do_osref:
    call os_refresh_globals
    call worker_notify_ui
    jmp @loop

@do_psave:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    lea rdx, [rsp + 32 + WORKER_CMD.wc_text]
    call exec_profile_save
    call worker_notify_ui
    jmp @loop

@do_papp:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    mov edx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_param1]
    call exec_profile_apply
    call worker_notify_ui
    jmp @loop

@do_rep:
    mov ecx, DWORD PTR [rsp + 32 + WORKER_CMD.wc_mon]
    call exec_generate_report
    call worker_notify_ui
    jmp @loop

@unlock_exit:
    lea rcx, g_queue_lock
    call ReleaseSRWLockExclusive
@exit:
    call ddc_close_all
    xor eax, eax
    add rsp, 128
    pop rdi
    pop rsi
    pop rbx
    ret
worker_thread_proc ENDP

; -----------------------------------------------------------------------------
; worker_start(rcx=main_hwnd) / worker_stop()
; -----------------------------------------------------------------------------
PUBLIC worker_start
worker_start PROC
    sub rsp, 56
    mov QWORD PTR g_main_hwnd, rcx
    mov DWORD PTR g_worker_stop, 0
    mov DWORD PTR g_visible_pages, (1 SHL PAGE_PICTURE) OR (1 SHL PAGE_PROFILES) OR (1 SHL PAGE_HOTKEYS) OR (1 SHL PAGE_SETTINGS)
    mov DWORD PTR g_scanning, 1

    lea rcx, g_state_lock
    call InitializeSRWLock
    lea rcx, g_queue_lock
    call InitializeSRWLock
    lea rcx, g_queue_cv
    call InitializeConditionVariable

    ; Spawn background DDC worker thread
    xor ecx, ecx
    xor edx, edx
    lea r8, worker_thread_proc
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], 0
    mov QWORD PTR [rsp + 40], 0
    call CreateThread
    mov QWORD PTR g_worker_thread, rax

    ; Queue initial discovery!
    mov ecx, WCMD_DISCOVER
    xor edx, edx
    xor r8d, r8d
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd

    add rsp, 56
    ret
worker_start ENDP

PUBLIC worker_stop
worker_stop PROC
    sub rsp, 56
    mov DWORD PTR g_worker_stop, 1
    mov ecx, WCMD_SHUTDOWN
    xor edx, edx
    xor r8d, r8d
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    call worker_push_cmd
    mov rcx, QWORD PTR g_worker_thread
    test rcx, rcx
    jz @done
    mov edx, 3000
    call WaitForSingleObject
    mov rcx, QWORD PTR g_worker_thread
    call CloseHandle
    mov QWORD PTR g_worker_thread, 0
@done:
    add rsp, 56
    ret
worker_stop ENDP

END
