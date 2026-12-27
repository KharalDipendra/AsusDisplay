; =============================================================================
; AssemblyDisplay - Native Windows DXVA2 DDC/CI Transport & OS Display Controls
; Pure x86-64 MASM - Direct dxva2.dll / user32.dll / advapi32.dll / shell32.dll
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN EnumDisplayMonitors:PROC
EXTERN GetMonitorInfoW:PROC
EXTERN EnumDisplaySettingsW:PROC
EXTERN ChangeDisplaySettingsExW:PROC
EXTERN GetDisplayConfigBufferSizes:PROC
EXTERN QueryDisplayConfig:PROC
EXTERN DisplayConfigGetDeviceInfo:PROC
EXTERN DisplayConfigSetDeviceInfo:PROC
EXTERN GetNumberOfPhysicalMonitorsFromHMONITOR:PROC
EXTERN GetPhysicalMonitorsFromHMONITOR:PROC
EXTERN DestroyPhysicalMonitor:PROC
EXTERN GetVCPFeatureAndVCPFeatureReply:PROC
EXTERN SetVCPFeature:PROC
EXTERN GetCapabilitiesStringLength:PROC
EXTERN CapabilitiesRequestAndCapabilitiesReply:PROC
EXTERN GetLastError:PROC
EXTERN Sleep:PROC
EXTERN QueryPerformanceCounter:PROC
EXTERN QueryPerformanceFrequency:PROC
EXTERN RegGetValueW:PROC
EXTERN RegOpenKeyExW:PROC
EXTERN RegSetValueExW:PROC
EXTERN RegCloseKey:PROC
EXTERN SendMessageTimeoutW:PROC
EXTERN SHAppBarMessage:PROC
EXTERN GetCursorPos:PROC
EXTERN MonitorFromPoint:PROC

EXTERN asm_zero:PROC
EXTERN asm_strlen:PROC
EXTERN asm_strcpy:PROC
EXTERN asm_strcat:PROC
EXTERN asm_streq_ci:PROC
EXTERN asm_utf8_to_wide:PROC
EXTERN asm_wide_to_utf8:PROC
EXTERN asm_config_dir:PROC
EXTERN asm_read_file_all:PROC
EXTERN asm_write_file_all:PROC
EXTERN edid_parse:PROC
EXTERN caps_parse:PROC
EXTERN product_line_from_model:PROC
EXTERN model_is_oled:PROC
EXTERN is_asus_vendor:PROC
EXTERN monitor_build_features:PROC
EXTERN feature_apply_vcp:PROC

ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPP EQU 0C0262584h

.const
    ws_edid         DW 'E','D','I','D',0
    ws_personalize  DW 'S','O','F','T','W','A','R','E','\','M','i','c','r','o','s','o','f','t','\'
                    DW 'W','i','n','d','o','w','s','\','C','u','r','r','e','n','t','V','e','r','s','i','o','n','\'
                    DW 'T','h','e','m','e','s','\','P','e','r','s','o','n','a','l','i','z','e',0
    ws_sys_light    DW 'S','y','s','t','e','m','U','s','e','s','L','i','g','h','t','T','h','e','m','e',0
    ws_app_light    DW 'A','p','p','s','U','s','e','L','i','g','h','t','T','h','e','m','e',0
    ws_imm_color    DW 'I','m','m','e','r','s','i','v','e','C','o','l','o','r','S','e','t',0

    s_enum_pfx      DB "SYSTEM\CurrentControlSet\Enum\DISPLAY\", 0
    s_dev_params    DB "\Device Parameters", 0
    s_unknown_mon   DB "Unknown", 0
    s_caps_cache    DB "\caps_", 0
    s_caps_ext      DB ".txt", 0
    s_aus_mfg       DB "AUS", 0

.data?
    ALIGN 16
    PUBLIC g_monitors
    PUBLIC g_monitor_count
    PUBLIC g_qpc_freq
    PUBLIC g_sleep_mult_x10
    PUBLIC g_os_sys_light
    PUBLIC g_os_app_light
    PUBLIC g_os_taskbar_hide

    g_monitors          BYTE (MAX_MONITORS * SIZEOF MONITOR_REC) DUP(?)
    g_monitor_count     DWORD ?
    g_sleep_mult_x10    DWORD ?     ; 10 = 1.0x (50ms), 20 = 2.0x (100ms)
    g_qpc_freq          QWORD ?
    g_os_sys_light      BYTE ?
    g_os_app_light      BYTE ?
    g_os_taskbar_hide   BYTE ?
    g_os_pad            BYTE ?

    ; Temporary enum buffers (used on worker thread only)
    g_enum_hmons        QWORD 16 DUP(?)
    g_enum_hmon_cnt     DWORD ?
    g_dc_paths          BYTE  (32 * 72) DUP(?)
    g_dc_modes          BYTE  (64 * 64) DUP(?)
    g_phys_buf          BYTE  (8 * 264) DUP(?)

.code

; -----------------------------------------------------------------------------
; ddc_init_timer() - initializes QPC frequency & default sleep multiplier
; -----------------------------------------------------------------------------
PUBLIC ddc_init_timer
ddc_init_timer PROC
    sub rsp, 40
    cmp QWORD PTR g_qpc_freq, 0
    jne @ok
    lea rcx, g_qpc_freq
    call QueryPerformanceFrequency
    cmp DWORD PTR g_sleep_mult_x10, 0
    jne @ok
    mov DWORD PTR g_sleep_mult_x10, 10
@ok:
    add rsp, 40
    ret
ddc_init_timer ENDP

; -----------------------------------------------------------------------------
; ddc_pace(rcx=mon_ptr) - enforces >= 50ms * (sleep_mult_x10/10) between DDC calls
; -----------------------------------------------------------------------------
ddc_pace PROC
    push rbx
    sub rsp, 48
    mov rbx, rcx
    mov rax, QWORD PTR [rbx + MONITOR_REC.mon_last_qpc]
    test rax, rax
    jz @done
    lea rcx, [rsp + 32]
    call QueryPerformanceCounter
    mov rax, QWORD PTR [rsp + 32]
    sub rax, QWORD PTR [rbx + MONITOR_REC.mon_last_qpc]
    ; elapsed_ms = (delta * 1000) / g_qpc_freq
    imul rax, rax, 1000
    xor edx, edx
    mov rcx, QWORD PTR g_qpc_freq
    test rcx, rcx
    jz @done
    div rcx
    ; target_ms = 5 * g_sleep_mult_x10 (10 -> 50ms)
    mov ecx, DWORD PTR g_sleep_mult_x10
    test ecx, ecx
    jnz @have_m
    mov ecx, 10
@have_m:
    imul ecx, ecx, 5
    cmp rax, rcx
    jae @done
    sub ecx, eax
    call Sleep
@done:
    add rsp, 48
    pop rbx
    ret
ddc_pace ENDP

ddc_stamp PROC
    push rbx
    sub rsp, 32
    mov rbx, rcx
    lea rcx, [rbx + MONITOR_REC.mon_last_qpc]
    call QueryPerformanceCounter
    add rsp, 32
    pop rbx
    ret
ddc_stamp ENDP

; -----------------------------------------------------------------------------
; ddc_get_vcp(rcx=mon_ptr, edx=code_u8, r8=out_cur_u16, r9=out_max_u16) -> eax=1/0
; 3x retry, fast-fail on ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPP, updates shadow cache!
; -----------------------------------------------------------------------------
PUBLIC ddc_get_vcp
ddc_get_vcp PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 64         ; 5 pushes(40)+8+64 = 112 (16-aligned)
                        ; locals: [rsp+40]=vcpType, [rsp+44]=cur32, [rsp+48]=max32
    mov rbx, rcx        ; mon
    movzx esi, dl       ; code
    mov r12, r8         ; out_cur
    mov r13, r9         ; out_max

    cmp QWORD PTR [rbx + MONITOR_REC.mon_hphys], 0
    je @fail

    mov edi, 3          ; 3 retries
@try_lp:
    mov rcx, rbx
    call ddc_pace

    mov rcx, QWORD PTR [rbx + MONITOR_REC.mon_hphys]
    mov edx, esi
    lea r8, [rsp + 40]  ; pvct
    lea r9, [rsp + 44]  ; pdwCurrentValue
    lea rax, [rsp + 48] ; pdwMaximumValue
    mov QWORD PTR [rsp + 32], rax
    call GetVCPFeatureAndVCPFeatureReply
    push rax
    mov rcx, rbx
    call ddc_stamp
    pop rax
    test eax, eax
    jnz @ok

    call GetLastError
    cmp eax, ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPP
    je @fail
    dec edi
    jnz @try_lp

@fail:
    xor eax, eax
    add rsp, 64
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

@ok:
    mov eax, DWORD PTR [rsp + 44]
    mov ecx, DWORD PTR [rsp + 48]
    ; Store in shadow cache
    mov BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + rsi], 1
    mov WORD PTR [rbx + MONITOR_REC.mon_shadow_cur + rsi * 2], ax
    mov WORD PTR [rbx + MONITOR_REC.mon_shadow_max + rsi * 2], cx
    test r12, r12
    jz @no_cur
    mov WORD PTR [r12], ax
@no_cur:
    test r13, r13
    jz @no_max
    mov WORD PTR [r13], cx
@no_max:
    mov eax, 1
    add rsp, 64
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ddc_get_vcp ENDP

; -----------------------------------------------------------------------------
; ddc_set_vcp(rcx=mon_ptr, edx=code_u8, r8d=val_u16) -> eax=1/0
; Updates/invalidates shadow cache matching src/device/monitor.rs!
; -----------------------------------------------------------------------------
PUBLIC ddc_set_vcp
ddc_set_vcp PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 48         ; 3 pushes(24)+8+48 = 80 (16-aligned)

    mov rbx, rcx
    movzx esi, dl
    movzx edi, r8w

    cmp QWORD PTR [rbx + MONITOR_REC.mon_hphys], 0
    je @fail

    mov rcx, rbx
    call ddc_pace

    mov rcx, QWORD PTR [rbx + MONITOR_REC.mon_hphys]
    mov edx, esi
    mov r8d, edi
    call SetVCPFeature
    push rax
    mov rcx, rbx
    call ddc_stamp
    pop rax
    test eax, eax
    jz @fail

    ; Shadow invalidation: mode change or reset clears all shadow entries
    cmp esi, VCP_MODE
    je @clear_shadow
    cmp esi, VCP_RESET_MODE
    je @clear_shadow
    mov BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + rsi], 1
    mov WORD PTR [rbx + MONITOR_REC.mon_shadow_cur + rsi * 2], di
    ; Cross-code invalidations
    cmp esi, VCP_COLOR_TEMP
    jne @chk_blf
    mov BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + VCP_RED_GAIN], 0
    mov BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + VCP_GREEN_GAIN], 0
    mov BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + VCP_BLUE_GAIN], 0
    jmp @ok
@chk_blf:
    cmp esi, VCP_BLUE_LIGHT
    jne @ok
    mov BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + VCP_BRIGHTNESS], 0
    mov BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + VCP_BLUE_GAIN], 0
    jmp @ok

@clear_shadow:
    lea rcx, [rbx + MONITOR_REC.mon_shadow_ok]
    mov edx, 256
    call asm_zero
    cmp esi, VCP_MODE
    jne @ok
    mov BYTE PTR [rbx + MONITOR_REC.mon_shadow_ok + rsi], 1
    mov WORD PTR [rbx + MONITOR_REC.mon_shadow_cur + rsi * 2], di

@ok:
    mov eax, 1
    add rsp, 48
    pop rdi
    pop rsi
    pop rbx
    ret
@fail:
    xor eax, eax
    add rsp, 48
    pop rdi
    pop rsi
    pop rbx
    ret
ddc_set_vcp ENDP

; -----------------------------------------------------------------------------
; ddc_fetch_caps(rcx=mon_ptr, edx=skip_cache) -> eax=1/0
; Uses fast disk cache (%APPDATA%\asusdisplay\caps_<model>_<serial>.txt) unless skip_cache!=0
; -----------------------------------------------------------------------------
PUBLIC ddc_fetch_caps
ddc_fetch_caps PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 440        ; 4 pushes(32)+8+440 = 480 (16-aligned)
                        ; [rsp+32..351]=cache path (320), [rsp+352]=caps_len
    mov rbx, rcx
    mov r12d, edx

    ; Build cache path: <config_dir>\caps_<model>_<serial>.txt
    lea rcx, [rsp + 32]
    mov edx, 310
    call asm_config_dir
    lea rcx, [rsp + 32]
    lea rdx, s_caps_cache
    mov r8d, 310
    call asm_strcat
    lea rcx, [rsp + 32]
    lea rdx, [rbx + MONITOR_REC.mon_model]
    mov r8d, 310
    call asm_strcat
    lea rcx, [rsp + 32]
    lea rdx, s_caps_ext
    mov r8d, 310
    call asm_strcat

    ; Try reading disk cache first if !skip_cache
    test r12d, r12d
    jnz @read_hw
    lea rcx, [rsp + 32]
    lea rdx, [rbx + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw]
    mov r8d, 4050
    call asm_read_file_all
    cmp eax, 16
    jl @read_hw
    ; Parse cached caps!
    lea rcx, [rbx + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw]
    mov edx, eax
    lea r8, [rbx + MONITOR_REC.mon_caps]
    call caps_parse
    test eax, eax
    jnz @ok

@read_hw:
    cmp QWORD PTR [rbx + MONITOR_REC.mon_hphys], 0
    je @fail
    mov rcx, rbx
    call ddc_pace
    mov rcx, QWORD PTR [rbx + MONITOR_REC.mon_hphys]
    lea rdx, [rsp + 352]
    call GetCapabilitiesStringLength
    push rax
    mov rcx, rbx
    call ddc_stamp
    pop rax
    test eax, eax
    jz @fail

    mov esi, DWORD PTR [rsp + 352]
    test esi, esi
    jz @fail
    cmp esi, 4050
    jbe @len_ok
    mov esi, 4050
@len_ok:
    mov rcx, rbx
    call ddc_pace
    mov rcx, QWORD PTR [rbx + MONITOR_REC.mon_hphys]
    lea rdx, [rbx + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw]
    mov r8d, esi
    call CapabilitiesRequestAndCapabilitiesReply
    push rax
    mov rcx, rbx
    call ddc_stamp
    pop rax
    test eax, eax
    jz @fail

    mov BYTE PTR [rbx + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw + rsi], 0
    ; Save to disk cache
    lea rcx, [rsp + 32]
    lea rdx, [rbx + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw]
    lea rax, [rbx + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw]
    push rcx
    push rdx
    mov rcx, rax
    call asm_strlen
    mov r8d, eax
    pop rdx
    pop rcx
    mov esi, r8d
    call asm_write_file_all

    ; Parse capabilities!
    lea rcx, [rbx + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw]
    mov edx, esi
    lea r8, [rbx + MONITOR_REC.mon_caps]
    call caps_parse

@ok:
    mov eax, 1
    add rsp, 440
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
@fail:
    xor eax, eax
    add rsp, 440
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ddc_fetch_caps ENDP

; =============================================================================
; Display Discovery (EnumDisplayMonitors + QueryDisplayConfig + Registry EDID + DXVA2)
; =============================================================================

; EnumDisplayMonitors callback: (rcx=hMon, rdx=hdc, r8=lprc, r9=lParam) -> eax=1
enum_mon_cb PROC
    mov eax, DWORD PTR g_enum_hmon_cnt
    cmp eax, 16
    jae @done
    lea r10, g_enum_hmons
    mov QWORD PTR [r10 + rax * 8], rcx
    inc eax
    mov DWORD PTR g_enum_hmon_cnt, eax
@done:
    mov eax, 1
    ret
enum_mon_cb ENDP

; Helper: read registry EDID from monitorDevicePath (UTF-8) -> fills EDID_DATA
; rcx=devpath_utf8, rdx=out_edid_ptr -> eax=1/0
read_registry_edid PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 1280       ; 3 pushes(24)+8+1280 = 1312 (16-aligned)
                        ; [rsp+64..319] = ascii reg path (256)
                        ; [rsp+320..831] = wide reg path (512 bytes = 256 wchars)
                        ; [rsp+832..1247] = edid raw bytes (416 bytes)
                        ; [rsp+1248] = cbData (DWORD)
    mov rsi, rcx        ; devpath e.g. \\?\DISPLAY#AUS271B#7&3a4269f&0&UID512#{...}
    mov rdi, rdx        ; out_edid

    ; Find first '#'
@f1:
    mov al, BYTE PTR [rsi]
    test al, al
    jz @fail
    inc rsi
    cmp al, '#'
    jne @f1
    ; rsi now points to part1 (e.g. AUS271B)
    mov rbx, rsi
@f2:
    mov al, BYTE PTR [rsi]
    test al, al
    jz @fail
    cmp al, '#'
    je @got_p1
    inc rsi
    jmp @f2
@got_p1:
    mov r8, rsi
    sub r8, rbx         ; len1
    inc rsi             ; part2 start
    mov r9, rsi
@f3:
    mov al, BYTE PTR [rsi]
    test al, al
    jz @got_p2
    cmp al, '#'
    je @got_p2
    inc rsi
    jmp @f3
@got_p2:
    mov r10, rsi
    sub r10, r9         ; len2
    test r8, r8
    jz @fail
    test r10, r10
    jz @fail

    ; Build key: SYSTEM\CurrentControlSet\Enum\DISPLAY\<p1>\<p2>\Device Parameters
    lea rcx, [rsp + 64]
    lea rdx, s_enum_pfx
    push r8
    push r9
    push r10
    mov r8d, 250
    call asm_strcpy
    pop r10
    pop r9
    pop r8
    ; Append p1
    lea rdx, [rsp + 64 + rax]
    xor ecx, ecx
@cp1:
    cmp rcx, r8
    jae @sep1
    mov r11b, BYTE PTR [rbx + rcx]
    mov BYTE PTR [rdx + rcx], r11b
    inc rcx
    jmp @cp1
@sep1:
    mov BYTE PTR [rdx + rcx], '\'
    inc rcx
    add rdx, rcx
    ; Append p2
    xor ecx, ecx
@cp2:
    cmp rcx, r10
    jae @end_p2
    mov r11b, BYTE PTR [r9 + rcx]
    mov BYTE PTR [rdx + rcx], r11b
    inc rcx
    jmp @cp2
@end_p2:
    mov BYTE PTR [rdx + rcx], 0
    lea rcx, [rsp + 64]
    lea rdx, s_dev_params
    mov r8d, 250
    call asm_strcat

    ; Convert to wide
    lea rcx, [rsp + 64]
    mov edx, -1
    lea r8, [rsp + 320]
    mov r9d, 256
    call asm_utf8_to_wide

    ; RegGetValueW(HKLM, wideKey, L"EDID", RRF_RT_REG_BINARY, NULL, buf, &cbData)
    mov DWORD PTR [rsp + 1248], 400
    mov rcx, HKEY_LOCAL_MACHINE
    lea rdx, [rsp + 320]
    lea r8, ws_edid
    mov r9d, RRF_RT_REG_BINARY
    mov QWORD PTR [rsp + 32], 0
    lea rax, [rsp + 832]
    mov QWORD PTR [rsp + 40], rax
    lea rax, [rsp + 1248]
    mov QWORD PTR [rsp + 48], rax
    call RegGetValueW
    test eax, eax
    jnz @fail

    lea rcx, [rsp + 832]
    mov edx, DWORD PTR [rsp + 1248]
    mov r8, rdi
    call edid_parse
    add rsp, 1280
    pop rdi
    pop rsi
    pop rbx
    ret
@fail:
    xor eax, eax
    add rsp, 1280
    pop rdi
    pop rsi
    pop rbx
    ret
read_registry_edid ENDP

; -----------------------------------------------------------------------------
; ddc_close_all() - destroys physical monitor handles cleanly
; -----------------------------------------------------------------------------
PUBLIC ddc_close_all
ddc_close_all PROC
    push rbx
    push rsi
    sub rsp, 40
    xor ebx, ebx
    mov esi, DWORD PTR g_monitor_count
@lp:
    cmp ebx, esi
    jae @done
    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rcx, g_monitors
    add rcx, rax
    mov rcx, QWORD PTR [rcx + MONITOR_REC.mon_hphys]
    test rcx, rcx
    jz @nxt
    call DestroyPhysicalMonitor
@nxt:
    inc ebx
    jmp @lp
@done:
    mov DWORD PTR g_monitor_count, 0
    add rsp, 40
    pop rsi
    pop rbx
    ret
ddc_close_all ENDP

; -----------------------------------------------------------------------------
; ddc_discover() -> eax=number of discovered physical monitors
; Enumerates HMONITORs, QueryDisplayConfig (friendly names, EDID, HDR), DevMode, DXVA2!
; -----------------------------------------------------------------------------
PUBLIC ddc_discover
ddc_discover PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    ; Stack: 7 pushes(56)+8 = 64. Need locals:
    ; MONITORINFOEXW (104), DEVMODEW (220), SOURCE_NAME (84), TARGET_NAME (420), ADV_COLOR (32), utf8 tmp (256), path_cnt/mode_cnt/phys_cnt
    sub rsp, 1280       ; 64 + 1280 = 1344 (16-aligned)

    call ddc_init_timer
    call ddc_close_all

    ; Query DisplayConfig active paths once
    mov DWORD PTR [rsp + 1200], 0       ; path_cnt
    mov DWORD PTR [rsp + 1204], 0       ; mode_cnt
    mov ecx, QDC_ONLY_ACTIVE_PATHS
    lea rdx, [rsp + 1200]
    lea r8, [rsp + 1204]
    call GetDisplayConfigBufferSizes
    test eax, eax
    jnz @no_dc
    cmp DWORD PTR [rsp + 1200], 32
    jbe @dc_p_ok
    mov DWORD PTR [rsp + 1200], 32
@dc_p_ok:
    cmp DWORD PTR [rsp + 1204], 64
    jbe @dc_m_ok
    mov DWORD PTR [rsp + 1204], 64
@dc_m_ok:
    mov ecx, QDC_ONLY_ACTIVE_PATHS
    lea rdx, [rsp + 1200]
    lea r8, g_dc_paths
    lea r9, [rsp + 1204]
    lea rax, g_dc_modes
    mov QWORD PTR [rsp + 32], rax
    mov QWORD PTR [rsp + 40], 0
    call QueryDisplayConfig
    test eax, eax
    jz @dc_ready
@no_dc:
    mov DWORD PTR [rsp + 1200], 0
@dc_ready:

    ; EnumDisplayMonitors
    mov DWORD PTR g_enum_hmon_cnt, 0
    xor ecx, ecx
    xor edx, edx
    lea r8, enum_mon_cb
    xor r9d, r9d
    call EnumDisplayMonitors

    xor r12d, r12d      ; hmon_idx = 0
    xor r13d, r13d      ; out_mon_cnt = 0

@hmon_lp:
    cmp r12d, DWORD PTR g_enum_hmon_cnt
    jae @disc_done
    cmp r13d, MAX_MONITORS
    jae @disc_done

    lea rax, g_enum_hmons
    mov r14, QWORD PTR [rax + r12 * 8]  ; r14 = HMONITOR

    ; GetMonitorInfoW -> [rsp+64] (MONITORINFOEXW, 104 bytes)
    lea rcx, [rsp + 64]
    mov edx, 104
    call asm_zero
    mov DWORD PTR [rsp + 64], 104
    mov rcx, r14
    lea rdx, [rsp + 64]
    call GetMonitorInfoW
    test eax, eax
    jz @next_hmon

    ; GetNumberOfPhysicalMonitorsFromHMONITOR
    mov rcx, r14
    lea rdx, [rsp + 1208]               ; phys_cnt
    call GetNumberOfPhysicalMonitorsFromHMONITOR
    test eax, eax
    jz @next_hmon
    mov eax, DWORD PTR [rsp + 1208]
    test eax, eax
    jz @next_hmon
    cmp eax, 8
    jbe @pc_ok
    mov eax, 8
@pc_ok:
    mov DWORD PTR [rsp + 1208], eax
    mov rcx, r14
    mov edx, eax
    lea r8, g_phys_buf
    call GetPhysicalMonitorsFromHMONITOR
    test eax, eax
    jz @next_hmon

    ; Get current DEVMODEW -> [rsp+176] (220 bytes)
    lea rcx, [rsp + 176]
    mov edx, 220
    call asm_zero
    mov WORD PTR [rsp + 176 + 44h], 220
    lea rcx, [rsp + 64 + 28h]           ; szDevice
    mov edx, ENUM_CURRENT_SETTINGS
    lea r8, [rsp + 176]
    call EnumDisplaySettingsW

    ; Convert GDI device name to UTF-8 at [rsp+960]
    lea rcx, [rsp + 64 + 28h]
    lea rdx, [rsp + 960]
    mov r8d, 64
    call asm_wide_to_utf8

    ; Populate first physical monitor slot (g_monitors[r13d])
    mov rax, r13
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax
    mov rcx, rbx
    mov edx, SIZEOF MONITOR_REC
    call asm_zero

    mov rax, QWORD PTR g_phys_buf       ; hPhysicalMonitor
    mov QWORD PTR [rbx + MONITOR_REC.mon_hphys], rax
    mov QWORD PTR [rbx + MONITOR_REC.mon_hmon], r14

    ; Destroy any extra physical handles if count > 1
    mov DWORD PTR [rsp + 1212], 1
@dest_ex:
    mov ecx, DWORD PTR [rsp + 1212]
    cmp ecx, DWORD PTR [rsp + 1208]
    jae @ex_done
    mov rax, rcx
    imul rax, rax, 264
    lea rdx, g_phys_buf
    mov rcx, QWORD PTR [rdx + rax]
    call DestroyPhysicalMonitor
    inc DWORD PTR [rsp + 1212]
    jmp @dest_ex
@ex_done:

    ; Copy mon_id
    lea rcx, [rbx + MONITOR_REC.mon_id]
    lea rdx, [rsp + 960]
    mov r8d, 64
    call asm_strcpy

    ; OS geometry & refresh & rotation
    mov eax, DWORD PTR [rsp + 64 + 4]   ; rcMonitor.left
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_x], eax
    mov ecx, DWORD PTR [rsp + 64 + 12]  ; right
    sub ecx, eax
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_w], ecx
    mov eax, DWORD PTR [rsp + 64 + 8]   ; top
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_y], eax
    mov ecx, DWORD PTR [rsp + 64 + 16]  ; bottom
    sub ecx, eax
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_h], ecx

    mov eax, DWORD PTR [rsp + 64 + 20]  ; rcWork.left
    mov DWORD PTR [rbx + MONITOR_REC.mon_work_x], eax
    mov ecx, DWORD PTR [rsp + 64 + 28]
    sub ecx, eax
    mov DWORD PTR [rbx + MONITOR_REC.mon_work_w], ecx
    mov eax, DWORD PTR [rsp + 64 + 24]  ; rcWork.top
    mov DWORD PTR [rbx + MONITOR_REC.mon_work_y], eax
    mov ecx, DWORD PTR [rsp + 64 + 32]
    sub ecx, eax
    mov DWORD PTR [rbx + MONITOR_REC.mon_work_h], ecx

    mov eax, DWORD PTR [rsp + 64 + 36]
    and eax, 1
    mov BYTE PTR [rbx + MONITOR_REC.mon_os_primary], al
    mov BYTE PTR [rbx + MONITOR_REC.mon_os_valid], 1

    mov eax, DWORD PTR [rsp + 176 + 0ACh] ; dmPelsWidth
    test eax, eax
    jz @no_dm
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_w], eax
    mov eax, DWORD PTR [rsp + 176 + 0B0h] ; dmPelsHeight
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_h], eax
    mov eax, DWORD PTR [rsp + 176 + 0B8h] ; dmDisplayFrequency
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_hz], eax
    mov eax, DWORD PTR [rsp + 176 + 54h]  ; dmDisplayOrientation (0..3 -> *90)
    imul eax, eax, 90
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_rot], eax
@no_dm:

    ; Match active DisplayConfig path by viewGdiDeviceName -> get friendly name, EDID, HDR!
    xor r15d, r15d
@dc_lp:
    cmp r15d, DWORD PTR [rsp + 1200]
    jae @dc_match_done
    mov rax, r15
    imul rax, rax, 72
    lea rsi, g_dc_paths
    add rsi, rax                        ; DISPLAYCONFIG_PATH_INFO*

    ; Source name ([rsp+400], size 84)
    lea rcx, [rsp + 400]
    mov edx, 84
    call asm_zero
    mov DWORD PTR [rsp + 400 + 0], DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE
    mov DWORD PTR [rsp + 400 + 4], 84
    mov rax, QWORD PTR [rsi + 0]        ; sourceInfo.adapterId
    mov QWORD PTR [rsp + 400 + 8], rax
    mov eax, DWORD PTR [rsi + 8]        ; sourceInfo.id
    mov DWORD PTR [rsp + 400 + 16], eax
    lea rcx, [rsp + 400]
    call DisplayConfigGetDeviceInfo
    test eax, eax
    jnz @dc_nxt

    ; Convert viewGdiDeviceName to utf8 at [rsp+1024]
    lea rcx, [rsp + 400 + 20]
    lea rdx, [rsp + 1024]
    mov r8d, 64
    call asm_wide_to_utf8

    lea rcx, [rsp + 1024]
    lea rdx, [rbx + MONITOR_REC.mon_id]
    call asm_streq_ci
    test eax, eax
    jz @dc_nxt

    ; Matched! Save target adapterId & id for OS HDR toggling!
    mov eax, DWORD PTR [rsi + 20]
    mov DWORD PTR [rbx + MONITOR_REC.mon_adapter_lo], eax
    mov eax, DWORD PTR [rsi + 24]
    mov DWORD PTR [rbx + MONITOR_REC.mon_adapter_hi], eax
    mov eax, DWORD PTR [rsi + 28]
    mov DWORD PTR [rbx + MONITOR_REC.mon_target_id], eax

    ; Target device name ([rsp+496], size 420)
    lea rcx, [rsp + 496]
    mov edx, 420
    call asm_zero
    mov DWORD PTR [rsp + 496 + 0], DISPLAYCONFIG_DEVICE_INFO_GET_TARGET
    mov DWORD PTR [rsp + 496 + 4], 420
    mov rax, QWORD PTR [rsi + 20]       ; targetInfo.adapterId
    mov QWORD PTR [rsp + 496 + 8], rax
    mov eax, DWORD PTR [rsi + 28]       ; targetInfo.id
    mov DWORD PTR [rsp + 496 + 16], eax
    lea rcx, [rsp + 496]
    call DisplayConfigGetDeviceInfo
    test eax, eax
    jnz @dc_hdr

    ; Friendly name -> mon_model (fallback if EDID doesn't override)
    lea rcx, [rsp + 496 + 36]
    lea rdx, [rbx + MONITOR_REC.mon_model]
    mov r8d, 64
    call asm_wide_to_utf8

    ; monitorDevicePath -> registry EDID
    lea rcx, [rsp + 496 + 164]
    lea rdx, [rsp + 1024]
    mov r8d, 170
    call asm_wide_to_utf8
    lea rcx, [rsp + 1024]
    lea rdx, [rbx + MONITOR_REC.mon_edid]
    call read_registry_edid
    test eax, eax
    jz @dc_hdr
    ; Prefer EDID name & serial
    cmp BYTE PTR [rbx + MONITOR_REC.mon_edid + EDID_DATA.edid_name], 0
    je @ed_ser
    lea rcx, [rbx + MONITOR_REC.mon_model]
    lea rdx, [rbx + MONITOR_REC.mon_edid + EDID_DATA.edid_name]
    mov r8d, 64
    call asm_strcpy
@ed_ser:
    cmp BYTE PTR [rbx + MONITOR_REC.mon_edid + EDID_DATA.edid_serial], 0
    je @dc_hdr
    lea rcx, [rbx + MONITOR_REC.mon_serial]
    lea rdx, [rbx + MONITOR_REC.mon_edid + EDID_DATA.edid_serial]
    mov r8d, 64
    call asm_strcpy

@dc_hdr:
    ; Query Windows Advanced Color (HDR) Info ([rsp+920], size 32)
    lea rcx, [rsp + 920]
    mov edx, 32
    call asm_zero
    mov DWORD PTR [rsp + 920 + 0], DISPLAYCONFIG_DEVICE_INFO_GET_ADV_COLOR
    mov DWORD PTR [rsp + 920 + 4], 32
    mov rax, QWORD PTR [rsi + 20]
    mov QWORD PTR [rsp + 920 + 8], rax
    mov eax, DWORD PTR [rsi + 28]
    mov DWORD PTR [rsp + 920 + 16], eax
    lea rcx, [rsp + 920]
    call DisplayConfigGetDeviceInfo
    test eax, eax
    jnz @dc_match_done
    mov eax, DWORD PTR [rsp + 920 + 20]
    mov ecx, eax
    and ecx, 1
    mov BYTE PTR [rbx + MONITOR_REC.mon_os_hdr_sup], cl
    shr eax, 1
    and eax, 1
    mov BYTE PTR [rbx + MONITOR_REC.mon_os_hdr_on], al
    jmp @dc_match_done

@dc_nxt:
    inc r15d
    jmp @dc_lp

@dc_match_done:
    ; Fallback model name if empty
    cmp BYTE PTR [rbx + MONITOR_REC.mon_model], 0
    jne @have_model
    lea rcx, [rbx + MONITOR_REC.mon_model]
    lea rdx, s_unknown_mon
    mov r8d, 64
    call asm_strcpy
@have_model:

    ; Classify product line, OLED, ASUS
    lea rcx, [rbx + MONITOR_REC.mon_model]
    call product_line_from_model
    mov DWORD PTR [rbx + MONITOR_REC.mon_line], eax
    cmp eax, PL_UNKNOWN
    jne @mark_asus
    lea rcx, [rbx + MONITOR_REC.mon_edid + EDID_DATA.edid_mfg]
    lea rdx, s_aus_mfg
    call asm_streq_ci
    test eax, eax
    jz @not_asus
@mark_asus:
    mov BYTE PTR [rbx + MONITOR_REC.mon_is_asus], 1
@not_asus:
    lea rcx, [rbx + MONITOR_REC.mon_model]
    call model_is_oled
    mov BYTE PTR [rbx + MONITOR_REC.mon_is_oled], al

    inc r13d
@next_hmon:
    inc r12d
    jmp @hmon_lp

@disc_done:
    mov DWORD PTR g_monitor_count, r13d
    ; Sort discovered monitors by mon_id ascending (\\.\DISPLAY1, \\.\DISPLAY2, ...) matching Rust
    cmp r13d, 1
    jbe @sort_done
    xor r14d, r14d
@so_i:
    lea eax, [r13d - 1]
    cmp r14d, eax
    jae @sort_done
    lea r15d, [r14d + 1]
@so_j:
    cmp r15d, r13d
    jae @so_next_i
    mov rax, r14
    imul rax, rax, SIZEOF MONITOR_REC
    lea rsi, g_monitors
    add rsi, rax
    mov rax, r15
    imul rax, rax, SIZEOF MONITOR_REC
    lea rdi, g_monitors
    add rdi, rax
    ; Lexicographic compare rsi.mon_id vs rdi.mon_id
    xor ecx, ecx
@cmp_id:
    movzx eax, BYTE PTR [rsi + MONITOR_REC.mon_id + rcx]
    movzx edx, BYTE PTR [rdi + MONITOR_REC.mon_id + rcx]
    cmp eax, edx
    jb @so_next_j
    ja @do_swap
    test eax, eax
    jz @so_next_j
    inc ecx
    jmp @cmp_id
@do_swap:
    ; Swap MONITOR_REC structs in-place (QWORD loop + remainder bytes)
    xor ecx, ecx
@sw_q:
    cmp ecx, (SIZEOF MONITOR_REC AND (NOT 7))
    jae @sw_b
    mov rax, QWORD PTR [rsi + rcx]
    mov rdx, QWORD PTR [rdi + rcx]
    mov QWORD PTR [rsi + rcx], rdx
    mov QWORD PTR [rdi + rcx], rax
    add ecx, 8
    jmp @sw_q
@sw_b:
    cmp ecx, SIZEOF MONITOR_REC
    jae @so_next_j
    mov al, BYTE PTR [rsi + rcx]
    mov dl, BYTE PTR [rdi + rcx]
    mov BYTE PTR [rsi + rcx], dl
    mov BYTE PTR [rdi + rcx], al
    inc ecx
    jmp @sw_b
@so_next_j:
    inc r15d
    jmp @so_j
@so_next_i:
    inc r14d
    jmp @so_i
@sort_done:
    ; Also refresh OS themes & taskbar autohide state
    call os_refresh_globals
    mov eax, r13d
    add rsp, 1280
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ddc_discover ENDP

; =============================================================================
; Load Monitor Features & Read All Supported VCPs (with VCP deduplication cache!)
; =============================================================================
; ddc_load_monitor(ecx=mon_idx, edx=skip_caps_cache) -> eax=1/0
; =============================================================================
PUBLIC ddc_load_monitor
ddc_load_monitor PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    sub rsp, 840        ; 6 pushes(48)+8+840 = 896 (16-aligned)
                        ; Local VCP cache for this load:
                        ; [rsp+64..319] = read_state (BYTE[256]: 0=unread, 1=ok, 2=err)
                        ; [rsp+320..831] = read_cur/max (WORD[256] or DWORD[256] -> wait 256*4 = 1024!)
    add rsp, 840
    sub rsp, 1368       ; 48+8+1368 = 1424 (16*89)
                        ; [rsp+64..319] = state[256]
                        ; [rsp+320..1343] = packed (cur:16 | max:16) * 256
    cmp ecx, DWORD PTR g_monitor_count
    jae @fail

    mov r12d, edx       ; skip_cache
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax        ; rbx = MONITOR_REC*

    ; Zero local VCP read cache
    lea rcx, [rsp + 64]
    mov edx, 256
    call asm_zero

    ; 1. Read VCP 0xEF (ASUS VCP table version & vendor check)
    mov rcx, rbx
    mov edx, VCP_TABLE_VERSION
    lea r8, [rbx + MONITOR_REC.mon_ver_cur]
    lea r9, [rbx + MONITOR_REC.mon_ver_max]
    call ddc_get_vcp
    test eax, eax
    jz @no_ver
    mov BYTE PTR [rsp + 64 + VCP_TABLE_VERSION], 1
    movzx eax, WORD PTR [rbx + MONITOR_REC.mon_ver_cur]
    movzx ecx, WORD PTR [rbx + MONITOR_REC.mon_ver_max]
    mov edx, ecx
    shl edx, 16
    or edx, eax
    mov DWORD PTR [rsp + 320 + VCP_TABLE_VERSION * 4], edx
    ; Check new_table (max >> 8 == 2)
    shr ecx, 8
    cmp ecx, 2
    sete cl
    mov BYTE PTR [rbx + MONITOR_REC.mon_new_table], cl
    ; Check is_asus_vendor
    mov ecx, eax
    call is_asus_vendor
    test eax, eax
    jz @no_ver
    mov BYTE PTR [rbx + MONITOR_REC.mon_is_asus], 1
@no_ver:

    ; 2. Fetch & parse capabilities string
    mov rcx, rbx
    mov edx, r12d
    call ddc_fetch_caps

    ; 3. Build supported features list from catalog + caps
    mov rcx, rbx
    call monitor_build_features

    ; 4. Read every readable feature (deduplicated per VCP code!)
    xor esi, esi        ; i = 0
    xor r13d, r13d      ; answered_cnt = 0
    mov edi, DWORD PTR [rbx + MONITOR_REC.mon_feat_cnt]

    ; Read Color Temp (0x14) early so RGB Gain lock check sees it!
    mov rcx, rbx
    mov edx, VCP_COLOR_TEMP
    lea r8, [rsp + 40]
    lea r9, [rsp + 44]
    call ddc_get_vcp
    test eax, eax
    jz @feat_lp
    mov BYTE PTR [rsp + 64 + VCP_COLOR_TEMP], 1
    movzx eax, WORD PTR [rsp + 40]
    movzx ecx, WORD PTR [rsp + 44]
    shl ecx, 16
    or eax, ecx
    mov DWORD PTR [rsp + 320 + VCP_COLOR_TEMP * 4], eax

@feat_lp:
    cmp esi, edi
    jae @load_done
    mov rax, rsi
    shl rax, 7
    lea r14, [rbx + MONITOR_REC.mon_feats + rax] ; LIVE_FEAT*
    mov rcx, QWORD PTR [r14 + LIVE_FEAT.lf_def]
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_kind], KIND_ACTION
    je @feat_nxt

    movzx edx, BYTE PTR [rcx + FEATURE_DEF.fdef_code]
    movzx eax, BYTE PTR [rsp + 64 + rdx]
    cmp al, 1
    je @use_cached
    cmp al, 2
    je @feat_unsupp

    ; Query live monitor VCP!
    push rdx
    mov rcx, rbx
    lea r8, [rsp + 48]  ; cur (note +8 for push rdx -> 40+8)
    lea r9, [rsp + 52]  ; max
    call ddc_get_vcp
    pop rdx
    test eax, eax
    jz @mark_err
    mov BYTE PTR [rsp + 64 + rdx], 1
    movzx eax, WORD PTR [rsp + 40]
    movzx ecx, WORD PTR [rsp + 44]
    shl ecx, 16
    or eax, ecx
    mov DWORD PTR [rsp + 320 + rdx * 4], eax
    jmp @use_cached
@mark_err:
    mov BYTE PTR [rsp + 64 + rdx], 2
@feat_unsupp:
    mov BYTE PTR [r14 + LIVE_FEAT.lf_supported], 0
    jmp @feat_nxt

@use_cached:
    mov eax, DWORD PTR [rsp + 320 + rdx * 4]
    mov r8d, eax
    and r8d, 0FFFFh     ; cur
    mov r9d, eax
    shr r9d, 16         ; max
    mov rcx, rbx
    mov rdx, r14
    call feature_apply_vcp
    inc r13d

    ; Capture initial baseline if not yet set & undoable
    cmp BYTE PTR [r14 + LIVE_FEAT.lf_has_base], 0
    jne @feat_nxt
    mov rcx, QWORD PTR [r14 + LIVE_FEAT.lf_def]
    test BYTE PTR [rcx + FEATURE_DEF.fdef_flags], FF_FORCE
    jnz @feat_nxt
    cmp BYTE PTR [rcx + FEATURE_DEF.fdef_kind], KIND_INFO
    je @feat_nxt
    cmp BYTE PTR [r14 + LIVE_FEAT.lf_locked], LOCK_NONE
    jne @feat_nxt
    ; Exclude input/kvm/power/hdr/volume/language/mute/system/pip/osd/oled-reminder
    movzx eax, BYTE PTR [rcx + FEATURE_DEF.fdef_code]
    cmp al, VCP_INPUT_SOURCE
    je @feat_nxt
    cmp al, VCP_VOLUME
    je @feat_nxt
    cmp al, VCP_MUTE
    je @feat_nxt
    cmp al, VCP_OSD_LANGUAGE
    je @feat_nxt
    cmp al, VCP_POWER_MODE
    je @feat_nxt
    cmp al, VCP_HDR
    je @feat_nxt
    cmp al, VCP_HDR_LEGACY
    je @feat_nxt
    cmp al, VCP_SYSTEM_SWITCHES
    je @feat_nxt
    cmp al, 0F3h
    je @feat_nxt
    cmp al, 0F4h
    je @feat_nxt
    cmp al, 0F5h
    je @feat_nxt
    cmp al, 0F8h
    je @feat_nxt
    cmp al, 0F9h
    je @feat_nxt
    cmp al, 0FBh
    je @feat_nxt
    cmp al, 0E9h
    je @feat_nxt
    cmp al, 0EDh
    je @feat_nxt
    ; Store baseline on LIVE_FEAT and mon_base_val[code]
    mov BYTE PTR [r14 + LIVE_FEAT.lf_has_base], 1
    mov dx, WORD PTR [r14 + LIVE_FEAT.lf_current]
    mov WORD PTR [r14 + LIVE_FEAT.lf_base_cur], dx
    mov dx, WORD PTR [r14 + LIVE_FEAT.lf_raw_cur]
    mov WORD PTR [r14 + LIVE_FEAT.lf_base_raw], dx
    mov dl, BYTE PTR [r14 + LIVE_FEAT.lf_on]
    mov BYTE PTR [r14 + LIVE_FEAT.lf_base_on], dl
    movzx edx, WORD PTR [r14 + LIVE_FEAT.lf_raw_cur]
    cmp al, VCP_TOGGLES
    jne @st_b
    and edx, (NOT PIXEL_CLEANING_BIT) AND 0FFFFh
@st_b:
    mov BYTE PTR [rbx + MONITOR_REC.mon_base_ok + rax], 1
    mov WORD PTR [rbx + MONITOR_REC.mon_base_val + rax * 2], dx

@feat_nxt:
    inc esi
    jmp @feat_lp

@load_done:
    test r13d, r13d
    jz @mark_failed
    mov BYTE PTR [rbx + MONITOR_REC.mon_loaded], 1
    mov BYTE PTR [rbx + MONITOR_REC.mon_failed], 0
    mov eax, 1
    add rsp, 1368
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
@mark_failed:
    mov BYTE PTR [rbx + MONITOR_REC.mon_failed], 1
@fail:
    xor eax, eax
    add rsp, 1368
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
ddc_load_monitor ENDP

; =============================================================================
; Windows OS Controls (HDR, Rotate, Taskbar Auto-Hide, Light/Dark Theme, Cursor)
; =============================================================================

PUBLIC os_refresh_globals
os_refresh_globals PROC
    sub rsp, 120        ; [rsp+64]=APPBARDATA(48), [rsp+112]=dword out, [rsp+116]=size
    ; Taskbar Auto-Hide
    lea rcx, [rsp + 64]
    mov edx, 48
    call asm_zero
    mov DWORD PTR [rsp + 64], 48
    mov ecx, ABM_GETSTATE
    lea rdx, [rsp + 64]
    call SHAppBarMessage
    and eax, ABS_AUTOHIDE
    setnz al
    mov BYTE PTR g_os_taskbar_hide, al

    ; SystemUsesLightTheme
    mov DWORD PTR [rsp + 112], 0
    mov DWORD PTR [rsp + 116], 4
    mov rcx, HKEY_CURRENT_USER
    lea rdx, ws_personalize
    lea r8, ws_sys_light
    mov r9d, RRF_RT_REG_DWORD
    mov QWORD PTR [rsp + 32], 0
    lea rax, [rsp + 112]
    mov QWORD PTR [rsp + 40], rax
    lea rax, [rsp + 116]
    mov QWORD PTR [rsp + 48], rax
    call RegGetValueW
    cmp DWORD PTR [rsp + 112], 0
    setnz al
    mov BYTE PTR g_os_sys_light, al

    ; AppsUseLightTheme
    mov DWORD PTR [rsp + 112], 0
    mov DWORD PTR [rsp + 116], 4
    mov rcx, HKEY_CURRENT_USER
    lea rdx, ws_personalize
    lea r8, ws_app_light
    mov r9d, RRF_RT_REG_DWORD
    mov QWORD PTR [rsp + 32], 0
    lea rax, [rsp + 112]
    mov QWORD PTR [rsp + 40], rax
    lea rax, [rsp + 116]
    mov QWORD PTR [rsp + 48], rax
    call RegGetValueW
    cmp DWORD PTR [rsp + 112], 0
    setnz al
    mov BYTE PTR g_os_app_light, al

    add rsp, 120
    ret
os_refresh_globals ENDP

; os_set_hdr(ecx=mon_idx, edx=enable_0_or_1) -> eax=1/0
PUBLIC os_set_hdr
os_set_hdr PROC
    sub rsp, 72         ; [rsp+32..55] = DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE (24 bytes)
    cmp ecx, DWORD PTR g_monitor_count
    jae @fail
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea r8, g_monitors
    add r8, rax
    cmp BYTE PTR [r8 + MONITOR_REC.mon_os_hdr_sup], 0
    je @fail
    mov DWORD PTR [rsp + 32 + 0], DISPLAYCONFIG_DEVICE_INFO_SET_ADV_COLOR
    mov DWORD PTR [rsp + 32 + 4], 24
    mov eax, DWORD PTR [r8 + MONITOR_REC.mon_adapter_lo]
    mov DWORD PTR [rsp + 32 + 8], eax
    mov eax, DWORD PTR [r8 + MONITOR_REC.mon_adapter_hi]
    mov DWORD PTR [rsp + 32 + 12], eax
    mov eax, DWORD PTR [r8 + MONITOR_REC.mon_target_id]
    mov DWORD PTR [rsp + 32 + 16], eax
    mov DWORD PTR [rsp + 32 + 20], edx
    mov QWORD PTR [rsp + 56], r8
    mov DWORD PTR [rsp + 64], edx
    lea rcx, [rsp + 32]
    call DisplayConfigSetDeviceInfo
    mov edx, DWORD PTR [rsp + 64]
    mov r8, QWORD PTR [rsp + 56]
    test eax, eax
    jnz @fail
    mov BYTE PTR [r8 + MONITOR_REC.mon_os_hdr_on], dl
    mov eax, 1
    add rsp, 72
    ret
@fail:
    xor eax, eax
    add rsp, 72
    ret
os_set_hdr ENDP

; os_rotate_display(ecx=mon_idx, edx=degrees (0,90,180,270)) -> eax=1/0
PUBLIC os_rotate_display
os_rotate_display PROC
    push rbx
    push rsi
    sub rsp, 392        ; 2 pushes(16)+8+392 = 416 (16-aligned)
                        ; [rsp+64..191]=wide device name(128), [rsp+192..411]=DEVMODEW(220)
    cmp ecx, DWORD PTR g_monitor_count
    jae @fail
    mov rax, rcx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rbx, g_monitors
    add rbx, rax
    mov esi, edx        ; target degrees

    ; Target orientation enum: 0,1,2,3
    xor edx, edx
    cmp esi, 90
    jne @c180
    mov edx, 1
    jmp @have_o
@c180:
    cmp esi, 180
    jne @c270
    mov edx, 2
    jmp @have_o
@c270:
    cmp esi, 270
    jne @have_o
    mov edx, 3
@have_o:
    mov DWORD PTR [rsp + 56], edx

    lea rcx, [rbx + MONITOR_REC.mon_id]
    mov edx, -1
    lea r8, [rsp + 64]
    mov r9d, 64
    call asm_utf8_to_wide

    lea rcx, [rsp + 192]
    mov edx, 220
    call asm_zero
    mov WORD PTR [rsp + 192 + 44h], 220
    lea rcx, [rsp + 64]
    mov edx, ENUM_CURRENT_SETTINGS
    lea r8, [rsp + 192]
    call EnumDisplaySettingsW
    mov edx, DWORD PTR [rsp + 56]
    test eax, eax
    jz @fail

    ; Swap width/height if parity (portrait vs landscape) changes!
    mov eax, DWORD PTR [rsp + 192 + 54h]
    and eax, 1
    mov ecx, edx
    and ecx, 1
    cmp eax, ecx
    je @no_swap
    mov eax, DWORD PTR [rsp + 192 + 0ACh]
    mov ecx, DWORD PTR [rsp + 192 + 0B0h]
    mov DWORD PTR [rsp + 192 + 0ACh], ecx
    mov DWORD PTR [rsp + 192 + 0B0h], eax
@no_swap:
    mov DWORD PTR [rsp + 192 + 54h], edx
    or DWORD PTR [rsp + 192 + 48h], (DM_DISPLAYORIENTATION OR DM_PELSWIDTH OR DM_PELSHEIGHT)

    lea rcx, [rsp + 64]
    lea rdx, [rsp + 192]
    xor r8d, r8d
    mov r9d, CDS_UPDATEREGISTRY
    mov QWORD PTR [rsp + 32], 0
    call ChangeDisplaySettingsExW
    test eax, eax
    jnz @fail
    mov DWORD PTR [rbx + MONITOR_REC.mon_os_rot], esi
    mov eax, 1
    add rsp, 392
    pop rsi
    pop rbx
    ret
@fail:
    xor eax, eax
    add rsp, 392
    pop rsi
    pop rbx
    ret
os_rotate_display ENDP

; os_set_taskbar_autohide(ecx=enable_0_or_1)
PUBLIC os_set_taskbar_autohide
os_set_taskbar_autohide PROC
    push rbx
    sub rsp, 80
    mov ebx, ecx
    lea rcx, [rsp + 32]
    mov edx, 48
    call asm_zero
    mov DWORD PTR [rsp + 32], 48
    xor eax, eax
    test ebx, ebx
    jz @st
    mov eax, ABS_AUTOHIDE
@st:
    mov QWORD PTR [rsp + 32 + 40], rax
    mov ecx, ABM_SETSTATE
    lea rdx, [rsp + 32]
    call SHAppBarMessage
    mov BYTE PTR g_os_taskbar_hide, bl
    add rsp, 80
    pop rbx
    ret
os_set_taskbar_autohide ENDP

; os_set_themes(ecx=sys_light, edx=app_light)
PUBLIC os_set_themes
os_set_themes PROC
    push rbx
    push rsi
    sub rsp, 88         ; 2 pushes(16)+8+88 = 112 (16-aligned)
                        ; [rsp+64]=hkey, [rsp+72]=val, [rsp+80]=res
    mov ebx, ecx
    mov esi, edx
    mov rcx, HKEY_CURRENT_USER
    lea rdx, ws_personalize
    xor r8d, r8d
    mov r9d, KEY_SET_VALUE
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 32], rax
    call RegOpenKeyExW
    test eax, eax
    jnz @done

    mov DWORD PTR [rsp + 72], ebx
    mov rcx, QWORD PTR [rsp + 64]
    lea rdx, ws_sys_light
    xor r8d, r8d
    mov r9d, REG_DWORD
    lea rax, [rsp + 72]
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 4
    call RegSetValueExW

    mov DWORD PTR [rsp + 72], esi
    mov rcx, QWORD PTR [rsp + 64]
    lea rdx, ws_app_light
    xor r8d, r8d
    mov r9d, REG_DWORD
    lea rax, [rsp + 72]
    mov QWORD PTR [rsp + 32], rax
    mov DWORD PTR [rsp + 40], 4
    call RegSetValueExW

    mov rcx, QWORD PTR [rsp + 64]
    call RegCloseKey

    mov BYTE PTR g_os_sys_light, bl
    mov BYTE PTR g_os_app_light, sil

    ; Broadcast WM_SETTINGCHANGE ("ImmersiveColorSet")
    mov rcx, 0FFFFh     ; HWND_BROADCAST
    mov edx, WM_SETTINGCHANGE
    xor r8d, r8d
    lea r9, ws_imm_color
    mov DWORD PTR [rsp + 32], 2     ; SMTO_ABORTIFHUNG
    mov DWORD PTR [rsp + 40], 500
    lea rax, [rsp + 80]
    mov QWORD PTR [rsp + 48], rax
    call SendMessageTimeoutW
@done:
    add rsp, 88
    pop rsi
    pop rbx
    ret
os_set_themes ENDP

; os_monitor_idx_under_cursor() -> eax=monitor index or -1
PUBLIC os_monitor_idx_under_cursor
os_monitor_idx_under_cursor PROC
    sub rsp, 56
    lea rcx, [rsp + 32] ; POINT
    call GetCursorPos
    test eax, eax
    jz @none
    mov rcx, QWORD PTR [rsp + 32]
    mov edx, MONITOR_DEFAULTTONEAREST
    call MonitorFromPoint
    test rax, rax
    jz @none
    xor ecx, ecx
    mov edx, DWORD PTR g_monitor_count
@lp:
    cmp ecx, edx
    jae @none
    mov r8, rcx
    imul r8, r8, SIZEOF MONITOR_REC
    lea r9, g_monitors
    cmp QWORD PTR [r9 + r8 + MONITOR_REC.mon_hmon], rax
    je @found
    inc ecx
    jmp @lp
@found:
    mov eax, ecx
    add rsp, 56
    ret
@none:
    mov eax, -1
    add rsp, 56
    ret
os_monitor_idx_under_cursor ENDP

END
