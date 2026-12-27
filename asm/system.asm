; =============================================================================
; AssemblyDisplay - Windows System Integration
;   * System Tray icon & context menu (Shell_NotifyIconW)
;   * Monitor Identify layered badges (themed, 2s auto-dismiss)
;   * OLED Target Mode click-through dimmer veil (follows foreground window)
;   * Launch-at-login HKCU\...\Run autostart
;   * Clipboard copy (for Support Report)
;   * Global HotKeys (RegisterHotKey / UnregisterHotKey)
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN GetModuleHandleW:PROC
EXTERN GetModuleFileNameW:PROC
EXTERN LoadIconW:PROC
EXTERN RegisterClassExW:PROC
EXTERN CreateWindowExW:PROC
EXTERN DestroyWindow:PROC
EXTERN DefWindowProcW:PROC
EXTERN SetLayeredWindowAttributes:PROC
EXTERN SetWindowLongPtrW:PROC
EXTERN GetWindowLongPtrW:PROC
EXTERN SetWindowPos:PROC
EXTERN GetForegroundWindow:PROC
EXTERN InvalidateRect:PROC
EXTERN BeginPaint:PROC
EXTERN EndPaint:PROC
EXTERN GetClientRect:PROC
EXTERN FillRect:PROC
EXTERN FrameRect:PROC
EXTERN CreateSolidBrush:PROC
EXTERN DeleteObject:PROC
EXTERN GetStockObject:PROC
EXTERN SetBkMode:PROC
EXTERN SetTextColor:PROC
EXTERN CreateFontW:PROC
EXTERN SelectObject:PROC
EXTERN DrawTextW:PROC
EXTERN SetTimer:PROC
EXTERN KillTimer:PROC
EXTERN GetMessageW:PROC
EXTERN PeekMessageW:PROC
EXTERN TranslateMessage:PROC
EXTERN DispatchMessageW:PROC
EXTERN PostThreadMessageW:PROC
EXTERN CreateThread:PROC
EXTERN CloseHandle:PROC
EXTERN Sleep:PROC
EXTERN Shell_NotifyIconW:PROC
EXTERN CreatePopupMenu:PROC
EXTERN AppendMenuW:PROC
EXTERN TrackPopupMenu:PROC
EXTERN DestroyMenu:PROC
EXTERN SetForegroundWindow:PROC
EXTERN GetCursorPos:PROC
EXTERN RegOpenKeyExW:PROC
EXTERN RegGetValueW:PROC
EXTERN RegSetValueExW:PROC
EXTERN RegDeleteValueW:PROC
EXTERN RegCloseKey:PROC
EXTERN OpenClipboard:PROC
EXTERN EmptyClipboard:PROC
EXTERN SetClipboardData:PROC
EXTERN CloseClipboard:PROC
EXTERN GlobalAlloc:PROC
EXTERN GlobalLock:PROC
EXTERN GlobalUnlock:PROC
EXTERN RegisterHotKey:PROC
EXTERN UnregisterHotKey:PROC
EXTERN ShellExecuteW:PROC

EXTERN g_monitors:BYTE
EXTERN g_monitor_count:DWORD
EXTERN theme_get_palette:PROC
EXTERN asm_zero:PROC
EXTERN asm_strlen:PROC
EXTERN asm_memcpy:PROC
EXTERN asm_u32_to_str:PROC
EXTERN asm_utf8_to_wide:PROC

LWA_ALPHA           EQU 2
GWLP_USERDATA       EQU -21
BLACK_BRUSH         EQU 4
TRANSPARENT_BK      EQU 1
DT_CENTER_VC        EQU 00000025h   ; DT_CENTER|DT_VCENTER|DT_SINGLELINE
CF_UNICODETEXT      EQU 13
GMEM_MOVEABLE       EQU 2

; Tray menu command IDs
PUBLIC TRAY_CMD_SHOW
PUBLIC TRAY_CMD_RESCAN
PUBLIC TRAY_CMD_QUIT
TRAY_CMD_SHOW       EQU 5001
TRAY_CMD_RESCAN     EQU 5002
TRAY_CMD_QUIT       EQU 5003
TRAY_CMD_MON_BASE   EQU 5100

.const
    ws_tray_tip     DW 'A','s','u','s','D','i','s','p','l','a','y',0
    ws_badge_cls    DW 'A','s','u','s','D','i','s','p','l','a','y','A','s','m','B','a','d','g','e',0
    ws_veil_cls     DW 'A','s','u','s','D','i','s','p','l','a','y','A','s','m','V','e','i','l',0
    ws_segoe        DW 'S','e','g','o','e',' ','U','I',0
    ws_run_key      DW 'S','o','f','t','w','a','r','e','\','M','i','c','r','o','s','o','f','t','\'
                    DW 'W','i','n','d','o','w','s','\','C','u','r','r','e','n','t','V','e','r','s','i','o','n','\','R','u','n',0
    ws_run_val      DW 'A','s','u','s','D','i','s','p','l','a','y',0
    ws_tray_flag    DW ' ','-','-','t','r','a','y',0
    ws_open         DW 'o','p','e','n',0
    ws_github       DW 'h','t','t','p','s',':','/','/','g','i','t','h','u','b','.','c','o','m','/'
                    DW 'K','h','a','r','a','l','D','i','p','e','n','d','r','a','/','A','s','u','s','D','i','s','p','l','a','y',0
    ws_m_toggle     DW 'S','h','o','w',' ','/',' ','H','i','d','e',' ','A','s','u','s','D','i','s','p','l','a','y',0
    ws_m_rescan     DW 'R','e','s','c','a','n',' ','M','o','n','i','t','o','r','s',0
    ws_m_quit       DW 'Q','u','i','t',' ','A','s','u','s','D','i','s','p','l','a','y',0

.data?
    g_tray_added        DWORD ?
    g_tray_hwnd         QWORD ?
    g_veil_hwnd         QWORD ?
    g_veil_active       DWORD ?
    g_veil_x            SDWORD ?
    g_veil_y            SDWORD ?
    g_veil_w            SDWORD ?
    g_veil_h            SDWORD ?
    g_badge_cls_reg     DWORD ?
    g_veil_cls_reg      DWORD ?
    g_identify_hwnds    QWORD 8 DUP(?)
    g_identify_cnt      DWORD ?

.code

; Helper: 0x00RRGGBB -> COLORREF (0x00BBGGRR)
rgb_to_bgr PROC
    mov eax, ecx
    and eax, 0FFh
    shl eax, 16
    mov edx, ecx
    and edx, 0FF00h
    or eax, edx
    shr ecx, 16
    and ecx, 0FFh
    or eax, ecx
    ret
rgb_to_bgr ENDP

; =============================================================================
; System Tray Icon
; =============================================================================
PUBLIC sys_tray_init
sys_tray_init PROC
    push rbx
    sub rsp, 1024       ; NOTIFYICONDATAW (976 bytes) at [rsp+32]
    mov rbx, rcx        ; main hwnd
    mov QWORD PTR g_tray_hwnd, rbx

    lea rcx, [rsp + 32]
    mov edx, 976
    call asm_zero
    mov DWORD PTR [rsp + 32 + 0], 976
    mov QWORD PTR [rsp + 32 + 8], rbx
    mov DWORD PTR [rsp + 32 + 16], 1    ; uID
    mov DWORD PTR [rsp + 32 + 20], (NIF_MESSAGE OR NIF_ICON OR NIF_TIP)
    mov DWORD PTR [rsp + 32 + 24], WM_APP_TRAY

    ; Load embedded app icon resource #1 (fallback to IDI_APPLICATION)
    xor ecx, ecx
    call GetModuleHandleW
    mov rcx, rax
    mov edx, 1
    call LoadIconW
    test rax, rax
    jnz @got_ico
    xor ecx, ecx
    mov edx, 32512
    call LoadIconW
@got_ico:
    mov QWORD PTR [rsp + 32 + 32], rax

    ; Copy tooltip "AsusDisplay"
    lea rcx, [rsp + 32 + 40]
    lea rdx, ws_tray_tip
    mov r8d, 24
    call asm_memcpy

    mov ecx, NIM_ADD
    lea rdx, [rsp + 32]
    call Shell_NotifyIconW
    mov DWORD PTR g_tray_added, eax

    add rsp, 1024
    pop rbx
    ret
sys_tray_init ENDP

PUBLIC sys_tray_remove
sys_tray_remove PROC
    cmp DWORD PTR g_tray_added, 0
    je @ret
    sub rsp, 1016
    lea rcx, [rsp + 32]
    mov edx, 976
    call asm_zero
    mov DWORD PTR [rsp + 32 + 0], 976
    mov rax, QWORD PTR g_tray_hwnd
    mov QWORD PTR [rsp + 32 + 8], rax
    mov DWORD PTR [rsp + 32 + 16], 1
    mov ecx, NIM_DELETE
    lea rdx, [rsp + 32]
    call Shell_NotifyIconW
    mov DWORD PTR g_tray_added, 0
    add rsp, 1016
@ret:
    ret
sys_tray_remove ENDP

; sys_tray_show_menu(rcx=hwnd, edx=active_mon) -> eax=chosen cmd ID or 0
PUBLIC sys_tray_show_menu
sys_tray_show_menu PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 200        ; 3 pushes(24)+8+200 = 232 -> make 208 (24+8+208=240=16*15)
    add rsp, 200
    sub rsp, 208        ; [rsp+64]=POINT, [rsp+80]=wide label buf(128)
    mov rbx, rcx
    mov edi, edx

    call CreatePopupMenu
    test rax, rax
    jz @ret0
    mov rsi, rax        ; hMenu

    mov rcx, rsi
    mov edx, MF_STRING
    mov r8d, TRAY_CMD_SHOW
    lea r9, ws_m_toggle
    call AppendMenuW

    mov rcx, rsi
    mov edx, MF_SEPARATOR
    xor r8d, r8d
    xor r9d, r9d
    call AppendMenuW

    ; Append each monitor
    mov DWORD PTR [rsp + 72], 0
@ml:
    mov eax, DWORD PTR [rsp + 72]
    cmp eax, DWORD PTR g_monitor_count
    jae @m_done
    mov rcx, rax
    imul rcx, rcx, SIZEOF MONITOR_REC
    lea rdx, g_monitors
    lea rcx, [rdx + rcx + MONITOR_REC.mon_model]
    mov edx, -1
    lea r8, [rsp + 80]
    mov r9d, 60
    call asm_utf8_to_wide
    mov eax, DWORD PTR [rsp + 72]
    mov edx, MF_STRING
    cmp eax, edi
    jne @m_unchk
    or edx, MF_CHECKED
@m_unchk:
    mov rcx, rsi
    lea r8d, [eax + TRAY_CMD_MON_BASE]
    lea r9, [rsp + 80]
    call AppendMenuW
    inc DWORD PTR [rsp + 72]
    jmp @ml
@m_done:

    mov rcx, rsi
    mov edx, MF_SEPARATOR
    xor r8d, r8d
    xor r9d, r9d
    call AppendMenuW

    mov rcx, rsi
    mov edx, MF_STRING
    mov r8d, TRAY_CMD_RESCAN
    lea r9, ws_m_rescan
    call AppendMenuW

    mov rcx, rsi
    mov edx, MF_STRING
    mov r8d, TRAY_CMD_QUIT
    lea r9, ws_m_quit
    call AppendMenuW

    mov rcx, rbx
    call SetForegroundWindow

    lea rcx, [rsp + 64]
    call GetCursorPos

    mov rcx, rsi
    mov edx, (TPM_RIGHTBUTTON OR TPM_RETURNCMD)
    mov r8d, DWORD PTR [rsp + 64]
    mov r9d, DWORD PTR [rsp + 68]
    mov DWORD PTR [rsp + 32], 0
    mov QWORD PTR [rsp + 40], rbx
    mov QWORD PTR [rsp + 48], 0
    call TrackPopupMenu
    mov edi, eax

    mov rcx, rsi
    call DestroyMenu
    mov eax, edi
    add rsp, 208
    pop rdi
    pop rsi
    pop rbx
    ret
@ret0:
    xor eax, eax
    add rsp, 208
    pop rdi
    pop rsi
    pop rbx
    ret
sys_tray_show_menu ENDP

; =============================================================================
; Monitor Identify Layered Badges (2-second themed overlay on each monitor)
; =============================================================================
badge_wndproc PROC
    cmp edx, WM_PAINT
    jne @def
    push rbx
    push rsi
    push rdi
    sub rsp, 192        ; PAINTSTRUCT(72) at [rsp+64], RECT(16) at [rsp+144], label[16] at [rsp+160]
    mov rbx, rcx        ; hwnd

    lea rdx, [rsp + 64]
    call BeginPaint
    mov rsi, rax        ; hdc

    mov rcx, rbx
    lea rdx, [rsp + 144]
    call GetClientRect

    call theme_get_palette
    mov rdi, rax
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_surface]
    call rgb_to_bgr
    mov ecx, eax
    call CreateSolidBrush
    mov QWORD PTR [rsp + 176], rax
    mov rcx, rsi
    lea rdx, [rsp + 144]
    mov r8, rax
    call FillRect
    mov rcx, QWORD PTR [rsp + 176]
    call DeleteObject

    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_accent]
    call rgb_to_bgr
    mov ecx, eax
    call CreateSolidBrush
    mov QWORD PTR [rsp + 176], rax
    mov rcx, rsi
    lea rdx, [rsp + 144]
    mov r8, rax
    call FrameRect
    mov rcx, QWORD PTR [rsp + 176]
    call DeleteObject

    mov rcx, rsi
    mov edx, TRANSPARENT_BK
    call SetBkMode
    mov ecx, DWORD PTR [rdi + THEME_PALETTE.pal_text]
    call rgb_to_bgr
    mov rcx, rsi
    mov edx, eax
    call SetTextColor

    ; CreateFontW(72, 0, 0, 0, 700, 0, 0, 0, 0, 0, 0, 0, 0, L"Segoe UI")
    sub rsp, 128
    mov ecx, 72
    xor edx, edx
    xor r8d, r8d
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], 700
    mov DWORD PTR [rsp + 40], 0
    mov DWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 56], 0
    mov DWORD PTR [rsp + 64], 0
    mov DWORD PTR [rsp + 72], 0
    mov DWORD PTR [rsp + 80], 0
    mov DWORD PTR [rsp + 88], 0
    mov DWORD PTR [rsp + 96], 0
    lea rax, ws_segoe
    mov QWORD PTR [rsp + 104], rax
    call CreateFontW
    add rsp, 128
    mov rdi, rax        ; hFont

    mov rcx, rsi
    mov rdx, rdi
    call SelectObject
    mov QWORD PTR [rsp + 176], rax ; old font

    mov rcx, rbx
    mov edx, GWLP_USERDATA
    call GetWindowLongPtrW
    add eax, '1'
    mov WORD PTR [rsp + 160], ax
    mov WORD PTR [rsp + 162], 0

    mov rcx, rsi
    lea rdx, [rsp + 160]
    mov r8d, 1
    lea r9, [rsp + 144]
    mov DWORD PTR [rsp + 32], DT_CENTER_VC
    call DrawTextW

    mov rdx, QWORD PTR [rsp + 176]
    mov rcx, rsi
    call SelectObject
    mov rcx, rdi
    call DeleteObject

    mov rcx, rbx
    lea rdx, [rsp + 64]
    call EndPaint

    xor eax, eax
    add rsp, 192
    pop rdi
    pop rsi
    pop rbx
    ret
@def:
    jmp DefWindowProcW
badge_wndproc ENDP

PUBLIC sys_identify_show
sys_identify_show PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 176        ; 3 pushes(24)+8+176 = 208 (16-aligned); WNDCLASSEXW(80) at [rsp+96]

    call sys_identify_hide

    cmp DWORD PTR g_badge_cls_reg, 0
    jne @cls_ok
    lea rcx, [rsp + 96]
    mov edx, 80
    call asm_zero
    mov DWORD PTR [rsp + 96 + 0], 80
    lea rax, badge_wndproc
    mov QWORD PTR [rsp + 96 + 8], rax
    xor ecx, ecx
    call GetModuleHandleW
    mov QWORD PTR [rsp + 96 + 24], rax
    lea rax, ws_badge_cls
    mov QWORD PTR [rsp + 96 + 64], rax
    lea rcx, [rsp + 96]
    call RegisterClassExW
    mov DWORD PTR g_badge_cls_reg, 1
@cls_ok:

    xor ebx, ebx
    mov esi, DWORD PTR g_monitor_count
@lp:
    cmp ebx, esi
    jae @done
    cmp ebx, 8
    jae @done
    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea rdi, g_monitors
    add rdi, rax
    ; Position: work_x + 28, work_y + work_h - 138, 180x110
    mov r10d, DWORD PTR [rdi + MONITOR_REC.mon_work_x]
    add r10d, 28
    mov r11d, DWORD PTR [rdi + MONITOR_REC.mon_work_y]
    add r11d, DWORD PTR [rdi + MONITOR_REC.mon_work_h]
    sub r11d, 138

    mov ecx, (WS_EX_TOPMOST OR WS_EX_LAYERED OR WS_EX_TRANSPARENT OR WS_EX_TOOLWINDOW OR WS_EX_NOACTIVATE)
    lea rdx, ws_badge_cls
    xor r8d, r8d
    mov r9d, (WS_POPUP OR WS_VISIBLE)
    mov DWORD PTR [rsp + 32], r10d
    mov DWORD PTR [rsp + 40], r11d
    mov DWORD PTR [rsp + 48], 180
    mov DWORD PTR [rsp + 56], 110
    mov QWORD PTR [rsp + 64], 0
    mov QWORD PTR [rsp + 72], 0
    mov QWORD PTR [rsp + 80], 0
    mov QWORD PTR [rsp + 88], 0
    call CreateWindowExW
    test rax, rax
    jz @nxt
    mov rdi, rax
    lea rcx, g_identify_hwnds
    mov QWORD PTR [rcx + rbx * 8], rdi
    mov rcx, rdi
    xor edx, edx
    mov r8d, 224
    mov r9d, LWA_ALPHA
    call SetLayeredWindowAttributes
    mov rcx, rdi
    mov edx, GWLP_USERDATA
    mov r8, rbx
    call SetWindowLongPtrW
    mov rcx, rdi
    xor edx, edx
    mov r8d, 1
    call InvalidateRect
@nxt:
    inc ebx
    jmp @lp
@done:
    mov DWORD PTR g_identify_cnt, ebx
    add rsp, 176
    pop rdi
    pop rsi
    pop rbx
    ret
sys_identify_show ENDP

PUBLIC sys_identify_hide
sys_identify_hide PROC
    push rbx
    sub rsp, 32
    xor ebx, ebx
@lp:
    cmp ebx, DWORD PTR g_identify_cnt
    jae @done
    lea rax, g_identify_hwnds
    mov rcx, QWORD PTR [rax + rbx * 8]
    test rcx, rcx
    jz @nxt
    mov QWORD PTR [rax + rbx * 8], 0
    call DestroyWindow
@nxt:
    inc ebx
    jmp @lp
@done:
    mov DWORD PTR g_identify_cnt, 0
    add rsp, 32
    pop rbx
    ret
sys_identify_hide ENDP

; =============================================================================
; OLED Target Mode Dimmer Veil (Click-through black overlay behind foreground)
; =============================================================================
PUBLIC sys_target_veil_sync
sys_target_veil_sync PROC
    ; ecx=enable (0/1), edx=mon_idx
    push rbx
    push rsi
    sub rsp, 184        ; 2 pushes(16)+8+184 = 208 (16-aligned)
    mov ebx, ecx
    mov esi, edx

    test ebx, ebx
    jz @turn_off
    cmp esi, DWORD PTR g_monitor_count
    jae @turn_off

    mov rax, rsi
    imul rax, rax, SIZEOF MONITOR_REC
    lea r8, g_monitors
    add r8, rax
    cmp BYTE PTR [r8 + MONITOR_REC.mon_is_oled], 0
    je @turn_off

    mov eax, DWORD PTR [r8 + MONITOR_REC.mon_work_x]
    mov DWORD PTR g_veil_x, eax
    mov eax, DWORD PTR [r8 + MONITOR_REC.mon_work_y]
    mov DWORD PTR g_veil_y, eax
    mov eax, DWORD PTR [r8 + MONITOR_REC.mon_work_w]
    mov DWORD PTR g_veil_w, eax
    mov eax, DWORD PTR [r8 + MONITOR_REC.mon_work_h]
    mov DWORD PTR g_veil_h, eax

    cmp QWORD PTR g_veil_hwnd, 0
    jne @update_pos

    cmp DWORD PTR g_veil_cls_reg, 0
    jne @vcls_ok
    lea rcx, [rsp + 96]
    mov edx, 80
    call asm_zero
    mov DWORD PTR [rsp + 96 + 0], 80
    lea rax, DefWindowProcW
    mov QWORD PTR [rsp + 96 + 8], rax
    mov ecx, BLACK_BRUSH
    call GetStockObject
    mov QWORD PTR [rsp + 96 + 48], rax
    lea rax, ws_veil_cls
    mov QWORD PTR [rsp + 96 + 64], rax
    lea rcx, [rsp + 96]
    call RegisterClassExW
    mov DWORD PTR g_veil_cls_reg, 1
@vcls_ok:
    mov ecx, (WS_EX_LAYERED OR WS_EX_TRANSPARENT OR WS_EX_TOOLWINDOW OR WS_EX_NOACTIVATE)
    lea rdx, ws_veil_cls
    xor r8d, r8d
    mov r9d, (WS_POPUP OR WS_VISIBLE)
    mov eax, DWORD PTR g_veil_x
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR g_veil_y
    mov DWORD PTR [rsp + 40], eax
    mov eax, DWORD PTR g_veil_w
    mov DWORD PTR [rsp + 48], eax
    mov eax, DWORD PTR g_veil_h
    mov DWORD PTR [rsp + 56], eax
    mov QWORD PTR [rsp + 64], 0
    mov QWORD PTR [rsp + 72], 0
    mov QWORD PTR [rsp + 80], 0
    mov QWORD PTR [rsp + 88], 0
    call CreateWindowExW
    mov QWORD PTR g_veil_hwnd, rax
    test rax, rax
    jz @done
    mov rcx, rax
    xor edx, edx
    mov r8d, 112
    mov r9d, LWA_ALPHA
    call SetLayeredWindowAttributes
    mov DWORD PTR g_veil_active, 1
@update_pos:
    call sys_target_veil_tick
    jmp @done

@turn_off:
    mov rcx, QWORD PTR g_veil_hwnd
    test rcx, rcx
    jz @done
    call DestroyWindow
    mov QWORD PTR g_veil_hwnd, 0
    mov DWORD PTR g_veil_active, 0
@done:
    add rsp, 184
    pop rsi
    pop rbx
    ret
sys_target_veil_sync ENDP

PUBLIC sys_target_veil_tick
sys_target_veil_tick PROC
    mov rax, QWORD PTR g_veil_hwnd
    test rax, rax
    jz @ret
    sub rsp, 72
    call GetForegroundWindow
    test rax, rax
    jz @done
    cmp rax, QWORD PTR g_veil_hwnd
    je @done
    mov rcx, QWORD PTR g_veil_hwnd
    mov rdx, rax
    mov r8d, DWORD PTR g_veil_x
    mov r9d, DWORD PTR g_veil_y
    mov eax, DWORD PTR g_veil_w
    mov DWORD PTR [rsp + 32], eax
    mov eax, DWORD PTR g_veil_h
    mov DWORD PTR [rsp + 40], eax
    mov DWORD PTR [rsp + 48], (SWP_NOACTIVATE OR SWP_SHOWWINDOW)
    call SetWindowPos
@done:
    add rsp, 72
@ret:
    ret
sys_target_veil_tick ENDP

; =============================================================================
; Launch at Login (HKCU\Software\Microsoft\Windows\CurrentVersion\Run)
; =============================================================================
PUBLIC sys_autostart_get
sys_autostart_get PROC
    sub rsp, 104
    mov DWORD PTR [rsp + 64], 24
    mov rcx, HKEY_CURRENT_USER
    lea rdx, ws_run_key
    lea r8, ws_run_val
    mov r9d, RRF_RT_REG_SZ
    mov QWORD PTR [rsp + 32], 0
    lea rax, [rsp + 72]
    mov QWORD PTR [rsp + 40], rax
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 48], rax
    call RegGetValueW
    test eax, eax
    sete al
    movzx eax, al
    add rsp, 104
    ret
sys_autostart_get ENDP

PUBLIC sys_autostart_set
sys_autostart_set PROC
    ; ecx = enable (0/1)
    push rbx
    sub rsp, 656        ; 1 push(8)+8+656 = 672 (16-aligned); [rsp+64]=hkey, [rsp+80]=cmd wide(560)
    mov ebx, ecx
    mov rcx, HKEY_CURRENT_USER
    lea rdx, ws_run_key
    xor r8d, r8d
    mov r9d, KEY_SET_VALUE
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 32], rax
    call RegOpenKeyExW
    test eax, eax
    jnz @done

    test ebx, ebx
    jz @del
    ; Build "\"<exe>\" --tray"
    mov WORD PTR [rsp + 80], '"'
    xor ecx, ecx
    lea rdx, [rsp + 82]
    mov r8d, 260
    call GetModuleFileNameW
    lea rdx, [rsp + 82 + rax * 2]
    mov WORD PTR [rdx], '"'
    add rdx, 2
    ; Append " --tray" (8 wchars incl NUL = 16 bytes)
    mov rcx, rdx
    lea rdx, ws_tray_flag
    mov r8d, 16
    call asm_memcpy
    ; Compute byte length
    lea r8, [rsp + 80]
    xor ecx, ecx
@wlen:
    cmp WORD PTR [r8 + rcx * 2], 0
    je @wlen_done
    inc ecx
    jmp @wlen
@wlen_done:
    inc ecx
    shl ecx, 1          ; bytes incl NUL

    mov r9d, ecx        ; save bytes
    mov rcx, QWORD PTR [rsp + 64]
    lea rdx, ws_run_val
    xor r8d, r8d
    mov DWORD PTR [rsp + 40], r9d
    mov r9d, REG_SZ
    lea rax, [rsp + 80]
    mov QWORD PTR [rsp + 32], rax
    call RegSetValueExW
    jmp @close
@del:
    mov rcx, QWORD PTR [rsp + 64]
    lea rdx, ws_run_val
    call RegDeleteValueW
@close:
    mov rcx, QWORD PTR [rsp + 64]
    call RegCloseKey
@done:
    add rsp, 656
    pop rbx
    ret
sys_autostart_set ENDP

; =============================================================================
; Clipboard UTF-8 Copy (for Support Report) & URL Open
; =============================================================================
PUBLIC sys_clipboard_copy_utf8
sys_clipboard_copy_utf8 PROC
    ; rcx = utf8_str
    push rbx
    push rsi
    push rdi
    sub rsp, 48
    mov rbx, rcx
    call asm_strlen
    lea edi, [eax + 2]  ; worst-case wchars
    mov ecx, GMEM_MOVEABLE
    mov edx, edi
    shl edx, 1
    call GlobalAlloc
    test rax, rax
    jz @done
    mov rsi, rax
    mov rcx, rsi
    call GlobalLock
    test rax, rax
    jz @done
    mov rcx, rbx
    mov edx, -1
    mov r8, rax
    mov r9d, edi
    call asm_utf8_to_wide
    mov rcx, rsi
    call GlobalUnlock

    xor ecx, ecx
    call OpenClipboard
    test eax, eax
    jz @done
    call EmptyClipboard
    mov ecx, CF_UNICODETEXT
    mov rdx, rsi
    call SetClipboardData
    call CloseClipboard
@done:
    add rsp, 48
    pop rdi
    pop rsi
    pop rbx
    ret
sys_clipboard_copy_utf8 ENDP

PUBLIC sys_open_github
sys_open_github PROC
    sub rsp, 56
    xor ecx, ecx
    lea rdx, ws_open
    lea r8, ws_github
    xor r9d, r9d
    mov QWORD PTR [rsp + 32], 0
    mov DWORD PTR [rsp + 40], SW_SHOWNORMAL
    call ShellExecuteW
    add rsp, 56
    ret
sys_open_github ENDP

END
