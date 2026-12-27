; =============================================================================
; AssemblyDisplay - Hardware-Accelerated Direct2D + DirectWrite Rendering Engine
; Pure x86-64 MASM - Direct COM Vtable Calls, Zero Per-Frame Allocations
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN D2D1CreateFactory:PROC
EXTERN DWriteCreateFactory:PROC
EXTERN GetClientRect:PROC
EXTERN QueryPerformanceCounter:PROC

EXTERN theme_get_palette:PROC
EXTERN theme_u32_to_colorf:PROC
EXTERN asm_utf8_to_wide:PROC
EXTERN asm_zero:PROC
EXTERN ui_render_frame:PROC
EXTERN g_qpc_freq:QWORD

.const
    ALIGN 16
    IID_ID2D1Factory    DD 06152247h
                        DW 6F50h, 465Ah
                        DB 92h, 45h, 11h, 8Bh, 0FDh, 3Bh, 60h, 07h

    IID_IDWriteFactory  DD 0B859EE5Ah
                        DW 0D838h, 4B5Bh
                        DB 0A2h, 0E8h, 1Ah, 0DCh, 7Dh, 93h, 0DBh, 48h

    ws_font_segoe       DW 'S','e','g','o','e',' ','U','I',0
    ws_locale_en        DW 'e','n','-','u','s',0

    ALIGN 4
    f_0_0               REAL4 0.0
    f_0_5               REAL4 0.5
    f_1_0               REAL4 1.0
    f_1_2               REAL4 1.2
    f_1_4               REAL4 1.4
    f_1_5               REAL4 1.5
    f_1_6               REAL4 1.6
    f_2_0               REAL4 2.0
    f_2_5               REAL4 2.5
    f_11_5              REAL4 11.5
    f_12_0              REAL4 12.0
    f_13_0              REAL4 13.0
    f_14_0              REAL4 14.0
    f_16_0              REAL4 16.0
    f_20_0              REAL4 20.0
    f_96_0              REAL4 96.0
    f_1000_0            REAL4 1000.0
    f_10000_0           REAL4 10000.0
    f_div16             REAL4 0.0625          ; 1/16

    ; Float scale helpers for 16x16 icon coordinates
    f_i_0_125           REAL4 0.125           ; 2/16
    f_i_0_1875          REAL4 0.1875          ; 3/16
    f_i_0_25            REAL4 0.25            ; 4/16
    f_i_0_3125          REAL4 0.3125          ; 5/16
    f_i_0_375           REAL4 0.375           ; 6/16
    f_i_0_4375          REAL4 0.4375          ; 7/16
    f_i_0_50            REAL4 0.50            ; 8/16
    f_i_0_5625          REAL4 0.5625          ; 9/16
    f_i_0_625           REAL4 0.625           ; 10/16
    f_i_0_6875          REAL4 0.6875          ; 11/16
    f_i_0_75            REAL4 0.75            ; 12/16
    f_i_0_8125          REAL4 0.8125          ; 13/16
    f_i_0_875           REAL4 0.875           ; 14/16
    f_i_0_9375          REAL4 0.9375          ; 15/16

.data?
    ALIGN 16
    PUBLIC g_d2d_factory
    PUBLIC g_dw_factory
    PUBLIC g_d2d_rt
    PUBLIC g_d2d_brush
    PUBLIC g_tf_title
    PUBLIC g_tf_body_med
    PUBLIC g_tf_body_reg
    PUBLIC g_tf_num_med
    PUBLIC g_tf_num_reg
    PUBLIC g_tf_num_ctr
    PUBLIC g_tf_num_rgt
    PUBLIC g_tf_meta
    PUBLIC g_tf_section
    PUBLIC g_tf_modal_hdr
    PUBLIC g_tf_modal_body
    PUBLIC g_hits
    PUBLIC g_hit_cnt
    PUBLIC g_hover_kind
    PUBLIC g_hover_id
    PUBLIC g_hover_sub
    PUBLIC g_win_w
    PUBLIC g_win_h
    PUBLIC g_dpi_scale
    PUBLIC g_frame_start_qpc
    PUBLIC g_last_frame_us
    PUBLIC g_frame_count
    PUBLIC g_frame_total_us
    PUBLIC g_last_end_hr

    g_d2d_factory       QWORD ?
    g_dw_factory        QWORD ?
    g_d2d_rt            QWORD ?
    g_d2d_brush         QWORD ?
    g_d2d_hwnd          QWORD ?

    g_tf_title          QWORD ?
    g_tf_body_med       QWORD ?
    g_tf_body_reg       QWORD ?
    g_tf_num_med        QWORD ?
    g_tf_num_reg        QWORD ?
    g_tf_num_ctr        QWORD ?
    g_tf_num_rgt        QWORD ?
    g_tf_meta           QWORD ?
    g_tf_section        QWORD ?
    g_tf_modal_hdr      QWORD ?
    g_tf_modal_body     QWORD ?

    g_hits              BYTE (MAX_HIT_REGIONS * SIZEOF HIT_REGION) DUP(?)
    g_hit_cnt           DWORD ?
    g_hover_kind        DWORD ?
    g_hover_id          DWORD ?
    g_hover_sub         DWORD ?

    g_win_w             REAL4 ?
    g_win_h             REAL4 ?
    g_dpi_scale         REAL4 ?

    g_frame_start_qpc   QWORD ?
    g_last_frame_us     QWORD ?
    g_frame_count       QWORD ?
    g_frame_total_us    QWORD ?
    g_last_end_hr       DWORD ?

.code

; Helper: safely release a COM pointer at [rcx]
com_safe_release PROC
    mov rax, QWORD PTR [rcx]
    test rax, rax
    jz @ret
    push rcx
    sub rsp, 32
    mov QWORD PTR [rcx], 0
    mov rcx, rax
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RELEASE]
    add rsp, 32
    pop rcx
@ret:
    ret
com_safe_release ENDP

; Helper: create one IDWriteTextFormat
; make_tf(ecx=weight, xmm1=fontSize, r8d=textAlign, r9d=paraAlign, [rsp+40]=noWrap, [rsp+48]=outPtr)
make_tf PROC
    push rbx
    push rsi
    push rdi
    push r12
    sub rsp, 88         ; 4 pushes(32)+8+88 = 128 (16-aligned)
                        ; original [rsp+40] -> [rsp+40+32+88] = [rsp+160]
                        ; original [rsp+48] -> [rsp+168]
    mov ebx, r8d        ; textAlign
    mov esi, r9d        ; paraAlign
    mov edi, DWORD PTR [rsp + 160]  ; noWrap
    mov r12, QWORD PTR [rsp + 168]  ; outPtr

    ; IDWriteFactory::CreateTextFormat(this, L"Segoe UI", NULL, weight, style=0, stretch=5, fontSize, L"en-us", outPtr)
    mov r9d, ecx        ; arg4 = weight
    mov rcx, QWORD PTR g_dw_factory
    lea rdx, ws_font_segoe
    xor r8d, r8d        ; fontCollection = NULL
    mov DWORD PTR [rsp + 32], DWRITE_FONT_STYLE_NORMAL
    mov DWORD PTR [rsp + 40], DWRITE_FONT_STRETCH_NORMAL
    movss DWORD PTR [rsp + 48], xmm1
    lea rax, ws_locale_en
    mov QWORD PTR [rsp + 56], rax
    mov QWORD PTR [rsp + 64], r12
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_DWFAC_CREATE_TEXT_FMT]
    test eax, eax
    js @done

    mov rcx, QWORD PTR [r12]
    test rcx, rcx
    jz @done
    mov edx, ebx
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_TF_SET_TEXT_ALIGN]

    mov rcx, QWORD PTR [r12]
    mov edx, esi
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_TF_SET_PARA_ALIGN]

    mov rcx, QWORD PTR [r12]
    mov edx, edi
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_TF_SET_WORD_WRAP]

@done:
    add rsp, 88
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
make_tf ENDP

; -----------------------------------------------------------------------------
; d2d_create_rt(rcx=hwnd) -> eax=1/0
; -----------------------------------------------------------------------------
d2d_create_rt PROC
    push rbx
    sub rsp, 128        ; 1 push(8)+8+128 = 144 (16-aligned)
                        ; [rsp+48..63]=RECT(16), [rsp+64..91]=RT_PROPS(28), [rsp+96..119]=HWND_RT_PROPS(24)
    mov rbx, rcx
    mov QWORD PTR g_d2d_hwnd, rbx

    cmp QWORD PTR g_d2d_rt, 0
    jne @ok

    mov rcx, rbx
    lea rdx, [rsp + 48]
    call GetClientRect

    mov eax, DWORD PTR [rsp + 48 + 8]
    sub eax, DWORD PTR [rsp + 48 + 0]
    cmp eax, 1
    jge @w_ok
    mov eax, 1
@w_ok:
    mov ecx, DWORD PTR [rsp + 48 + 12]
    sub ecx, DWORD PTR [rsp + 48 + 4]
    cmp ecx, 1
    jge @h_ok
    mov ecx, 1
@h_ok:
    ; Save width/height
    push rax
    push rcx

    lea rcx, [rsp + 64 + 16]
    mov edx, 28
    call asm_zero
    ; Set DPI = 96.0 so coordinates are exact DIPs (or physical pixels cleanly)
    movss xmm0, DWORD PTR f_96_0
    movss DWORD PTR [rsp + 64 + 16 + 12], xmm0
    movss DWORD PTR [rsp + 64 + 16 + 16], xmm0

    pop rcx             ; h
    pop rax             ; w
    cvtsi2ss xmm0, eax
    movss DWORD PTR g_win_w, xmm0
    cvtsi2ss xmm0, ecx
    movss DWORD PTR g_win_h, xmm0

    mov QWORD PTR [rsp + 96 + 0], rbx   ; hwnd
    mov DWORD PTR [rsp + 96 + 8], eax   ; pixelSize.width
    mov DWORD PTR [rsp + 96 + 12], ecx  ; pixelSize.height
    mov DWORD PTR [rsp + 96 + 16], 0    ; presentOptions = D2D1_PRESENT_OPTIONS_NONE (VSync)

    mov rcx, QWORD PTR g_d2d_factory
    lea rdx, [rsp + 64]
    lea r8, [rsp + 96]
    lea r9, g_d2d_rt
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_D2DFAC_CREATE_HWND_RT]
    test eax, eax
    js @fail

    ; Create single reusable solid brush
    lea rdx, [rsp + 48] ; D2D1_COLOR_F
    mov DWORD PTR [rdx + 0], 3F800000h
    mov DWORD PTR [rdx + 4], 3F800000h
    mov DWORD PTR [rdx + 8], 3F800000h
    mov DWORD PTR [rdx + 12], 3F800000h
    mov rcx, QWORD PTR g_d2d_rt
    xor r8d, r8d
    lea r9, g_d2d_brush
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_CREATE_SOLID_BRUSH]
    test eax, eax
    js @fail

    ; Enable per-primitive AA & Smooth Grayscale text AA by default
    mov rcx, QWORD PTR g_d2d_rt
    mov edx, D2D1_AA_PER_PRIMITIVE
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_SET_AA_MODE]

    mov rcx, QWORD PTR g_d2d_rt
    mov edx, D2D1_TEXT_AA_GRAYSCALE
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_SET_TEXT_AA_MODE]

@ok:
    mov eax, 1
    add rsp, 128
    pop rbx
    ret
@fail:
    xor eax, eax
    add rsp, 128
    pop rbx
    ret
d2d_create_rt ENDP

; -----------------------------------------------------------------------------
; d2d_init(rcx=hwnd) -> eax=1/0
; -----------------------------------------------------------------------------
PUBLIC d2d_init
d2d_init PROC
    push rbx
    sub rsp, 64         ; 1 push(8)+8+64 = 80 (16-aligned)
    mov rbx, rcx
    movss xmm0, DWORD PTR f_1_0
    movss DWORD PTR g_dpi_scale, xmm0

    ; D2D1CreateFactory
    mov ecx, D2D1_FACTORY_TYPE_SINGLE
    lea rdx, IID_ID2D1Factory
    xor r8d, r8d
    lea r9, g_d2d_factory
    call D2D1CreateFactory
    test eax, eax
    js @fail

    ; DWriteCreateFactory
    mov ecx, DWRITE_FACTORY_TYPE_SHARED
    lea rdx, IID_IDWriteFactory
    lea r8, g_dw_factory
    call DWriteCreateFactory
    test eax, eax
    js @fail

    ; Create all 11 cached Segoe UI TextFormats
    ; Title: 20px SemiBold Left VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_SEMIBOLD
    movss xmm1, DWORD PTR f_20_0
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_title
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Body Medium: 14px Medium Left VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_MEDIUM
    movss xmm1, DWORD PTR f_14_0
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_body_med
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Body Regular: 14px Regular Left VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_REGULAR
    movss xmm1, DWORD PTR f_14_0
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_body_reg
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Num Medium: 13px Medium Left VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_MEDIUM
    movss xmm1, DWORD PTR f_13_0
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_num_med
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Num Regular: 13px Regular Left VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_REGULAR
    movss xmm1, DWORD PTR f_13_0
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_num_reg
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Num Centered: 13px Medium Center VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_MEDIUM
    movss xmm1, DWORD PTR f_13_0
    mov r8d, DWRITE_TEXT_ALIGN_CENTER
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_num_ctr
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Num Right: 13px Regular Trailing VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_REGULAR
    movss xmm1, DWORD PTR f_13_0
    mov r8d, DWRITE_TEXT_ALIGN_TRAILING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_num_rgt
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Meta: 12px Regular Left VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_REGULAR
    movss xmm1, DWORD PTR f_12_0
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_meta
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Section: 11.5px SemiBold Left VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_SEMIBOLD
    movss xmm1, DWORD PTR f_11_5
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_section
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Modal Header: 16px SemiBold Left VCenter NoWrap
    mov ecx, DWRITE_FONT_WEIGHT_SEMIBOLD
    movss xmm1, DWORD PTR f_16_0
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_CENTER
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_NO_WRAP
    lea rax, g_tf_modal_hdr
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    ; Modal Body: 13px Regular Left Top Wrap
    mov ecx, DWRITE_FONT_WEIGHT_REGULAR
    movss xmm1, DWORD PTR f_13_0
    mov r8d, DWRITE_TEXT_ALIGN_LEADING
    mov r9d, DWRITE_PARA_ALIGN_NEAR
    mov DWORD PTR [rsp + 32], DWRITE_WORD_WRAP_WRAP
    lea rax, g_tf_modal_body
    mov QWORD PTR [rsp + 40], rax
    call make_tf

    mov rcx, rbx
    call d2d_create_rt
    add rsp, 64
    pop rbx
    ret
@fail:
    xor eax, eax
    add rsp, 64
    pop rbx
    ret
d2d_init ENDP

PUBLIC d2d_resize
d2d_resize PROC
    ; ecx=w, edx=h
    sub rsp, 56
    cmp ecx, 1
    jge @w_ok
    mov ecx, 1
@w_ok:
    cmp edx, 1
    jge @h_ok
    mov edx, 1
@h_ok:
    cvtsi2ss xmm0, ecx
    movss DWORD PTR g_win_w, xmm0
    cvtsi2ss xmm0, edx
    movss DWORD PTR g_win_h, xmm0

    mov rax, QWORD PTR g_d2d_rt
    test rax, rax
    jz @done
    mov DWORD PTR [rsp + 32], ecx
    mov DWORD PTR [rsp + 36], edx
    mov rcx, rax
    lea rdx, [rsp + 32]
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_RESIZE]
@done:
    add rsp, 56
    ret
d2d_resize ENDP

PUBLIC d2d_apply_text_mode
d2d_apply_text_mode PROC
    ; ecx = TEXT_SMOOTH(0) / TEXT_CLEARTYPE(1) / TEXT_SYSTEM(2)
    mov r8, QWORD PTR g_d2d_rt
    test r8, r8
    jz @ret
    sub rsp, 40
    mov edx, D2D1_TEXT_AA_GRAYSCALE
    cmp ecx, TEXT_CLEARTYPE
    jne @c_sys
    mov edx, D2D1_TEXT_AA_CLEARTYPE
    jmp @set
@c_sys:
    cmp ecx, TEXT_SYSTEM
    jne @set
    mov edx, D2D1_TEXT_AA_DEFAULT
@set:
    mov rcx, r8
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_SET_TEXT_AA_MODE]
    add rsp, 40
@ret:
    ret
d2d_apply_text_mode ENDP

; -----------------------------------------------------------------------------
; d2d_render_to_dc(rcx=hwnd, rdx=hdc)
; Handles WM_PRINTCLIENT via ID2D1DCRenderTarget so PrintWindow / taskbar thumbnails
; render with full Direct2D + DirectWrite precision even when occluded or locked!
; -----------------------------------------------------------------------------
PUBLIC d2d_render_to_dc
d2d_render_to_dc PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 144        ; 5 pushes(40)+8+144 = 192 (16-aligned)
                        ; [rsp+32..47]=RECT/COLOR_F, [rsp+48..75]=RT_PROPS(28), [rsp+80]=dc_rt, [rsp+88]=dc_brush
    mov rbx, rcx        ; hwnd
    mov rsi, rdx        ; hdc
    cmp QWORD PTR g_d2d_factory, 0
    je @exit
    test rsi, rsi
    jz @exit

    mov QWORD PTR [rsp + 80], 0
    mov QWORD PTR [rsp + 88], 0

    lea rcx, [rsp + 48]
    mov edx, 28
    call asm_zero
    mov DWORD PTR [rsp + 48 + 4], 87        ; DXGI_FORMAT_B8G8R8A8_UNORM
    mov DWORD PTR [rsp + 48 + 8], 3         ; D2D1_ALPHA_MODE_IGNORE
    movss xmm0, DWORD PTR f_96_0
    movss DWORD PTR [rsp + 48 + 12], xmm0
    movss DWORD PTR [rsp + 48 + 16], xmm0

    mov rcx, QWORD PTR g_d2d_factory
    lea rdx, [rsp + 48]
    lea r8, [rsp + 80]
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_D2DFAC_CREATE_DC_RT]
    test eax, eax
    js @exit
    mov rdi, QWORD PTR [rsp + 80]
    test rdi, rdi
    jz @exit

    mov rcx, rbx
    lea rdx, [rsp + 32]
    call GetClientRect

    mov rcx, rdi
    mov rdx, rsi
    lea r8, [rsp + 32]
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_DCRT_BIND_DC]
    test eax, eax
    js @cleanup

    ; Create brush on DC RT
    mov DWORD PTR [rsp + 32 + 0], 3F800000h
    mov DWORD PTR [rsp + 32 + 4], 3F800000h
    mov DWORD PTR [rsp + 32 + 8], 3F800000h
    mov DWORD PTR [rsp + 32 + 12], 3F800000h
    mov rcx, rdi
    lea rdx, [rsp + 32]
    xor r8d, r8d
    lea r9, [rsp + 88]
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_CREATE_SOLID_BRUSH]
    test eax, eax
    js @cleanup

    mov rcx, rdi
    mov edx, D2D1_AA_PER_PRIMITIVE
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_SET_AA_MODE]

    mov rcx, rdi
    mov edx, D2D1_TEXT_AA_GRAYSCALE
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_SET_TEXT_AA_MODE]

    ; Swap global RT & brush temporarily, render full frame, restore!
    mov r12, QWORD PTR g_d2d_rt
    mov r13, QWORD PTR g_d2d_brush
    mov QWORD PTR g_d2d_rt, rdi
    mov rax, QWORD PTR [rsp + 88]
    mov QWORD PTR g_d2d_brush, rax

    call ui_render_frame

    mov QWORD PTR g_d2d_rt, r12
    mov QWORD PTR g_d2d_brush, r13

@cleanup:
    lea rcx, [rsp + 88]
    call com_safe_release
    lea rcx, [rsp + 80]
    call com_safe_release
@exit:
    add rsp, 144
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
d2d_render_to_dc ENDP

PUBLIC d2d_shutdown
d2d_shutdown PROC
    sub rsp, 40
    lea rcx, g_d2d_brush
    call com_safe_release
    lea rcx, g_d2d_rt
    call com_safe_release
    lea rcx, g_tf_title
    call com_safe_release
    lea rcx, g_tf_body_med
    call com_safe_release
    lea rcx, g_tf_body_reg
    call com_safe_release
    lea rcx, g_tf_num_med
    call com_safe_release
    lea rcx, g_tf_num_reg
    call com_safe_release
    lea rcx, g_tf_num_ctr
    call com_safe_release
    lea rcx, g_tf_num_rgt
    call com_safe_release
    lea rcx, g_tf_meta
    call com_safe_release
    lea rcx, g_tf_section
    call com_safe_release
    lea rcx, g_tf_modal_hdr
    call com_safe_release
    lea rcx, g_tf_modal_body
    call com_safe_release
    lea rcx, g_dw_factory
    call com_safe_release
    lea rcx, g_d2d_factory
    call com_safe_release
    add rsp, 40
    ret
d2d_shutdown ENDP

; =============================================================================
; Frame Begin / End & Drawing Primitives
; =============================================================================

PUBLIC d2d_begin_frame
d2d_begin_frame PROC
    ; ecx = clear_color_u32
    push rbx
    sub rsp, 64         ; 1 push(8)+8+64 = 80 (16-aligned); [rsp+32]=D2D1_COLOR_F
    mov ebx, ecx

    lea rcx, g_frame_start_qpc
    call QueryPerformanceCounter

    mov DWORD PTR g_hit_cnt, 0

    cmp QWORD PTR g_d2d_rt, 0
    jne @have_rt
    mov rcx, QWORD PTR g_d2d_hwnd
    call d2d_create_rt
    test eax, eax
    jz @fail
@have_rt:
    mov rcx, QWORD PTR g_d2d_rt
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_BEGIN_DRAW]

    mov ecx, ebx
    lea rdx, [rsp + 32]
    call theme_u32_to_colorf
    mov rcx, QWORD PTR g_d2d_rt
    lea rdx, [rsp + 32]
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_CLEAR]

    mov eax, 1
    add rsp, 64
    pop rbx
    ret
@fail:
    xor eax, eax
    add rsp, 64
    pop rbx
    ret
d2d_begin_frame ENDP

PUBLIC d2d_end_frame
d2d_end_frame PROC
    sub rsp, 56
    mov rcx, QWORD PTR g_d2d_rt
    test rcx, rcx
    jz @done
    xor edx, edx
    xor r8d, r8d
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_END_DRAW]
    mov DWORD PTR g_last_end_hr, eax
    cmp eax, 8899000Ch  ; D2DERR_RECREATE_TARGET
    jne @timing
    lea rcx, g_d2d_brush
    call com_safe_release
    lea rcx, g_d2d_rt
    call com_safe_release
@timing:
    lea rcx, [rsp + 32]
    call QueryPerformanceCounter
    mov rax, QWORD PTR [rsp + 32]
    sub rax, QWORD PTR g_frame_start_qpc
    imul rax, rax, 1000000
    xor edx, edx
    mov rcx, QWORD PTR g_qpc_freq
    test rcx, rcx
    jz @done
    div rcx
    mov QWORD PTR g_last_frame_us, rax
    add QWORD PTR g_frame_total_us, rax
    inc QWORD PTR g_frame_count
@done:
    add rsp, 56
    ret
d2d_end_frame ENDP

; d2d_set_color(ecx=argb_u32)
PUBLIC d2d_set_color
d2d_set_color PROC
    sub rsp, 56         ; [rsp+32..47] = D2D1_COLOR_F
    lea rdx, [rsp + 32]
    call theme_u32_to_colorf
    mov rcx, QWORD PTR g_d2d_brush
    lea rdx, [rsp + 32]
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_BRUSH_SET_COLOR]
    add rsp, 56
    ret
d2d_set_color ENDP

; d2d_fill_rect(xmm0=x, xmm1=y, xmm2=w, xmm3=h, [rsp+40]=color)
PUBLIC d2d_fill_rect
d2d_fill_rect PROC
    sub rsp, 56         ; [rsp+32..47]=D2D1_RECT_F; caller arg5 at [rsp+40+56]=[rsp+96]
    movss DWORD PTR [rsp + 32], xmm0
    movss DWORD PTR [rsp + 36], xmm1
    addss xmm2, xmm0
    addss xmm3, xmm1
    movss DWORD PTR [rsp + 40], xmm2
    movss DWORD PTR [rsp + 44], xmm3

    mov ecx, DWORD PTR [rsp + 96]
    call d2d_set_color

    mov rcx, QWORD PTR g_d2d_rt
    lea rdx, [rsp + 32]
    mov r8, QWORD PTR g_d2d_brush
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_FILL_RECT]
    add rsp, 56
    ret
d2d_fill_rect ENDP

; d2d_fill_rrect(xmm0=x, xmm1=y, xmm2=w, xmm3=h, [rsp+40]=r_f32, [rsp+48]=color)
PUBLIC d2d_fill_rrect
d2d_fill_rrect PROC
    sub rsp, 72         ; [rsp+32..55]=D2D1_ROUNDED_RECT(24); arg5=[rsp+112], arg6=[rsp+120]
    movss DWORD PTR [rsp + 32], xmm0
    movss DWORD PTR [rsp + 36], xmm1
    addss xmm2, xmm0
    addss xmm3, xmm1
    movss DWORD PTR [rsp + 40], xmm2
    movss DWORD PTR [rsp + 44], xmm3
    mov eax, DWORD PTR [rsp + 112]
    mov DWORD PTR [rsp + 48], eax
    mov DWORD PTR [rsp + 52], eax

    mov ecx, DWORD PTR [rsp + 120]
    call d2d_set_color

    mov rcx, QWORD PTR g_d2d_rt
    lea rdx, [rsp + 32]
    mov r8, QWORD PTR g_d2d_brush
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_FILL_RRECT]
    add rsp, 72
    ret
d2d_fill_rrect ENDP

; d2d_stroke_rrect(xmm0=x, xmm1=y, xmm2=w, xmm3=h, [rsp+40]=r_f32, [rsp+48]=color, [rsp+56]=stroke_f32)
PUBLIC d2d_stroke_rrect
d2d_stroke_rrect PROC
    sub rsp, 88         ; [rsp+48..71]=D2D1_ROUNDED_RECT(24); arg5=[rsp+128], arg6=[rsp+136], arg7=[rsp+144]
    ; Inset by 0.5px for crisp 1px hairlines
    movss xmm4, DWORD PTR f_0_5
    addss xmm0, xmm4
    addss xmm1, xmm4
    subss xmm2, DWORD PTR f_1_0
    subss xmm3, DWORD PTR f_1_0
    movss DWORD PTR [rsp + 48], xmm0
    movss DWORD PTR [rsp + 52], xmm1
    addss xmm2, xmm0
    addss xmm3, xmm1
    movss DWORD PTR [rsp + 56], xmm2
    movss DWORD PTR [rsp + 60], xmm3
    mov eax, DWORD PTR [rsp + 128]
    mov DWORD PTR [rsp + 64], eax
    mov DWORD PTR [rsp + 68], eax

    mov ecx, DWORD PTR [rsp + 136]
    call d2d_set_color

    mov rcx, QWORD PTR g_d2d_rt
    lea rdx, [rsp + 48]
    mov r8, QWORD PTR g_d2d_brush
    movss xmm3, DWORD PTR [rsp + 144]
    mov QWORD PTR [rsp + 32], 0
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_DRAW_RRECT]
    add rsp, 88
    ret
d2d_stroke_rrect ENDP

; d2d_fill_circle(xmm0=cx, xmm1=cy, xmm2=r, r9d=color)
PUBLIC d2d_fill_circle
d2d_fill_circle PROC
    sub rsp, 56
    movss DWORD PTR [rsp + 32], xmm0
    movss DWORD PTR [rsp + 36], xmm1
    movss DWORD PTR [rsp + 40], xmm2
    movss DWORD PTR [rsp + 44], xmm2

    mov ecx, r9d
    call d2d_set_color

    mov rcx, QWORD PTR g_d2d_rt
    lea rdx, [rsp + 32]
    mov r8, QWORD PTR g_d2d_brush
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_FILL_ELLIPSE]
    add rsp, 56
    ret
d2d_fill_circle ENDP

; d2d_stroke_circle(xmm0=cx, xmm1=cy, xmm2=r, r9d=color, [rsp+40]=stroke_f32)
PUBLIC d2d_stroke_circle
d2d_stroke_circle PROC
    sub rsp, 72         ; [rsp+48..63]=D2D1_ELLIPSE; arg5=[rsp+112]
    movss DWORD PTR [rsp + 48], xmm0
    movss DWORD PTR [rsp + 52], xmm1
    movss DWORD PTR [rsp + 56], xmm2
    movss DWORD PTR [rsp + 60], xmm2

    mov ecx, r9d
    call d2d_set_color

    mov rcx, QWORD PTR g_d2d_rt
    lea rdx, [rsp + 48]
    mov r8, QWORD PTR g_d2d_brush
    movss xmm3, DWORD PTR [rsp + 112]
    mov QWORD PTR [rsp + 32], 0
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_DRAW_ELLIPSE]
    add rsp, 72
    ret
d2d_stroke_circle ENDP

; d2d_draw_line(xmm0=x1, xmm1=y1, xmm2=x2, xmm3=y2, [rsp+40]=color, [rsp+48]=stroke_f32)
PUBLIC d2d_draw_line
d2d_draw_line PROC
    sub rsp, 72         ; [rsp+48]=pt0(u64), [rsp+56]=pt1(u64); arg5=[rsp+112], arg6=[rsp+120]
    movss DWORD PTR [rsp + 48], xmm0
    movss DWORD PTR [rsp + 52], xmm1
    movss DWORD PTR [rsp + 56], xmm2
    movss DWORD PTR [rsp + 60], xmm3

    mov ecx, DWORD PTR [rsp + 112]
    call d2d_set_color

    mov rcx, QWORD PTR g_d2d_rt
    mov rdx, QWORD PTR [rsp + 48]   ; D2D1_POINT_2F pt0 packed in RDX!
    mov r8,  QWORD PTR [rsp + 56]   ; D2D1_POINT_2F pt1 packed in R8!
    mov r9,  QWORD PTR g_d2d_brush
    mov eax, DWORD PTR [rsp + 120]
    mov DWORD PTR [rsp + 32], eax   ; float strokeWidth
    mov QWORD PTR [rsp + 40], 0     ; strokeStyle = NULL
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_DRAW_LINE]
    add rsp, 72
    ret
d2d_draw_line ENDP

; d2d_draw_text(rcx=utf8_str, rdx=tf_ptr, r8d=color, r9=ptr_to_D2D1_RECT_F)
PUBLIC d2d_draw_text
d2d_draw_text PROC
    test rcx, rcx
    jz @ret0
    cmp BYTE PTR [rcx], 0
    je @ret0
    push rbx
    push rsi
    push rdi
    sub rsp, 608        ; 3 pushes(24)+8+608 = 640 (16-aligned); [rsp+80..591] = WCHAR[256]
    mov rsi, rdx        ; tf
    mov edi, r8d        ; color
    mov rbx, r9         ; rect_ptr

    mov edx, -1
    lea r8, [rsp + 80]
    mov r9d, 255
    call asm_utf8_to_wide
    test eax, eax
    jz @done
    mov DWORD PTR [rsp + 64], eax   ; wlen (keeps 16-byte stack alignment!)

    mov ecx, edi
    call d2d_set_color

    mov r8d, DWORD PTR [rsp + 64]   ; stringLength
    mov rcx, QWORD PTR g_d2d_rt
    lea rdx, [rsp + 80] ; string
    mov r9, rsi         ; textFormat
    mov QWORD PTR [rsp + 32], rbx   ; layoutRect*
    mov rax, QWORD PTR g_d2d_brush
    mov QWORD PTR [rsp + 40], rax   ; brush
    mov DWORD PTR [rsp + 48], 0     ; options = D2D1_DRAW_TEXT_OPTIONS_NONE
    mov DWORD PTR [rsp + 56], 0     ; measuringMode = NATURAL
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_DRAW_TEXT]

@done:
    add rsp, 608
    pop rdi
    pop rsi
    pop rbx
@ret0:
    ret
d2d_draw_text ENDP

; d2d_measure_text_w(rcx=utf8_str, rdx=tf_ptr) -> xmm0=width_f32
PUBLIC d2d_measure_text_w
d2d_measure_text_w PROC
    xorps xmm0, xmm0
    test rcx, rcx
    jz @ret0
    cmp BYTE PTR [rcx], 0
    je @ret0
    push rbx
    push rsi
    sub rsp, 648        ; 2 pushes(16)+8+648 = 672 (16-aligned)
                        ; [rsp+64]=layout_ptr, [rsp+72..107]=DWRITE_TEXT_METRICS(36), [rsp+112..623]=WCHAR[256]
    mov rsi, rdx        ; tf
    mov edx, -1
    lea r8, [rsp + 112]
    mov r9d, 255
    call asm_utf8_to_wide
    test eax, eax
    jz @z

    mov QWORD PTR [rsp + 64], 0
    mov rcx, QWORD PTR g_dw_factory
    lea rdx, [rsp + 112]
    mov r8d, eax
    mov r9, rsi
    mov eax, DWORD PTR f_10000_0
    mov DWORD PTR [rsp + 32], eax   ; maxWidth
    mov DWORD PTR [rsp + 40], eax   ; maxHeight
    lea rax, [rsp + 64]
    mov QWORD PTR [rsp + 48], rax
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_DWFAC_CREATE_TEXT_LAYOUT]
    test eax, eax
    js @z

    mov rcx, QWORD PTR [rsp + 64]
    test rcx, rcx
    jz @z
    lea rdx, [rsp + 72]
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_TL_GET_METRICS]

    movss xmm0, DWORD PTR [rsp + 72 + 12] ; widthIncludingTrailingWhitespace
    movss DWORD PTR [rsp + 108], xmm0

    lea rcx, [rsp + 64]
    call com_safe_release
    movss xmm0, DWORD PTR [rsp + 108]
    add rsp, 648
    pop rsi
    pop rbx
    ret
@z:
    xorps xmm0, xmm0
    add rsp, 648
    pop rsi
    pop rbx
@ret0:
    ret
d2d_measure_text_w ENDP

PUBLIC d2d_push_clip
d2d_push_clip PROC
    ; rcx = D2D1_RECT_F*
    sub rsp, 40
    mov rdx, rcx
    mov rcx, QWORD PTR g_d2d_rt
    mov r8d, D2D1_AA_ALIASED
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_PUSH_CLIP]
    add rsp, 40
    ret
d2d_push_clip ENDP

PUBLIC d2d_pop_clip
d2d_pop_clip PROC
    sub rsp, 40
    mov rcx, QWORD PTR g_d2d_rt
    mov rax, QWORD PTR [rcx]
    call QWORD PTR [rax + VT_RT_POP_CLIP]
    add rsp, 40
    ret
d2d_pop_clip ENDP

; =============================================================================
; Crisp Direct2D Vector Icon Renderer (All 23 AsusDisplay Icons!)
; d2d_draw_icon(ecx=ico_id, xmm1=x, xmm2=y, xmm3=size, [rsp+40]=color)
; =============================================================================
PUBLIC d2d_draw_icon
d2d_draw_icon PROC
    push rbx
    push rsi
    sub rsp, 120        ; 2 pushes(16)+8+120 = 144 (16-aligned); caller arg5 at [rsp+40+16+120]=[rsp+176]
    movdqu XMMWORD PTR [rsp + 64], xmm6
    movdqu XMMWORD PTR [rsp + 80], xmm7
    movdqu XMMWORD PTR [rsp + 96], xmm8

    mov ebx, ecx                ; ico_id
    mov esi, DWORD PTR [rsp + 176] ; color
    movss xmm6, xmm1            ; ox
    movss xmm7, xmm2            ; oy
    movss xmm8, xmm3            ; sz

    ; Helper macro: map normalized [0..1] coords to (ox + u*sz, oy + v*sz)
    ; Draw line from (u1,v1) to (u2,v2) with stroke st
    ILINE MACRO u1, v1, u2, v2, st
        movss xmm0, DWORD PTR u1
        mulss xmm0, xmm8
        addss xmm0, xmm6
        movss xmm1, DWORD PTR v1
        mulss xmm1, xmm8
        addss xmm1, xmm7
        movss xmm2, DWORD PTR u2
        mulss xmm2, xmm8
        addss xmm2, xmm6
        movss xmm3, DWORD PTR v2
        mulss xmm3, xmm8
        addss xmm3, xmm7
        mov DWORD PTR [rsp + 32], esi
        mov eax, DWORD PTR st
        mov DWORD PTR [rsp + 40], eax
        call d2d_draw_line
    ENDM

    ICIRC MACRO uc, vc, ur, st
        movss xmm0, DWORD PTR uc
        mulss xmm0, xmm8
        addss xmm0, xmm6
        movss xmm1, DWORD PTR vc
        mulss xmm1, xmm8
        addss xmm1, xmm7
        movss xmm2, DWORD PTR ur
        mulss xmm2, xmm8
        mov r9d, esi
        mov eax, DWORD PTR st
        mov DWORD PTR [rsp + 32], eax
        call d2d_stroke_circle
    ENDM

    IFCIRC MACRO uc, vc, ur
        movss xmm0, DWORD PTR uc
        mulss xmm0, xmm8
        addss xmm0, xmm6
        movss xmm1, DWORD PTR vc
        mulss xmm1, xmm8
        addss xmm1, xmm7
        movss xmm2, DWORD PTR ur
        mulss xmm2, xmm8
        mov r9d, esi
        call d2d_fill_circle
    ENDM

    IRECT MACRO ux, uy, uw, uh, rad, st
        movss xmm0, DWORD PTR ux
        mulss xmm0, xmm8
        addss xmm0, xmm6
        movss xmm1, DWORD PTR uy
        mulss xmm1, xmm8
        addss xmm1, xmm7
        movss xmm2, DWORD PTR uw
        mulss xmm2, xmm8
        movss xmm3, DWORD PTR uh
        mulss xmm3, xmm8
        mov eax, DWORD PTR rad
        mov DWORD PTR [rsp + 32], eax
        mov DWORD PTR [rsp + 40], esi
        mov eax, DWORD PTR st
        mov DWORD PTR [rsp + 48], eax
        call d2d_stroke_rrect
    ENDM

    cmp ebx, ICO_LOGO
    je @ico_logo
    cmp ebx, ICO_SUN
    je @ico_sun
    cmp ebx, ICO_DROP
    je @ico_drop
    cmp ebx, ICO_CROSSHAIR
    je @ico_crosshair
    cmp ebx, ICO_SHIELD
    je @ico_shield
    cmp ebx, ICO_PIP
    je @ico_pip
    cmp ebx, ICO_KEYBOARD
    je @ico_keyboard
    cmp ebx, ICO_MONITOR
    je @ico_monitor
    cmp ebx, ICO_LAYERS
    je @ico_layers
    cmp ebx, ICO_GEAR
    je @ico_gear
    cmp ebx, ICO_REFRESH
    je @ico_refresh
    cmp ebx, ICO_UNDO
    je @ico_undo
    cmp ebx, ICO_CHEVRON
    je @ico_chevron
    cmp ebx, ICO_CHECK
    je @ico_check
    cmp ebx, ICO_IDENTIFY
    je @ico_identify
    cmp ebx, ICO_WIN_MIN
    je @ico_min
    cmp ebx, ICO_WIN_MAX
    je @ico_max
    cmp ebx, ICO_WIN_RESTORE
    je @ico_restore
    cmp ebx, ICO_WIN_CLOSE
    je @ico_close
    jmp @ico_monitor

@ico_logo:
    ; Monitor outline + stand + stylized 'A'
    IRECT f_i_0_125, f_i_0_125, f_i_0_75, f_i_0_625, f_2_0, f_1_5
    ILINE f_i_0_50, f_i_0_75, f_i_0_50, f_i_0_875, f_1_5
    ILINE f_i_0_3125, f_i_0_875, f_i_0_6875, f_i_0_875, f_1_5
    ILINE f_i_0_50, f_i_0_25, f_i_0_3125, f_i_0_625, f_1_5
    ILINE f_i_0_50, f_i_0_25, f_i_0_6875, f_i_0_625, f_1_5
    ILINE f_i_0_375, f_i_0_50, f_i_0_625, f_i_0_50, f_1_2
    jmp @done

@ico_sun:
    ; Center circle + 8 rays
    ICIRC f_i_0_50, f_i_0_50, f_i_0_1875, f_1_4
    ILINE f_i_0_50, f_i_0_125, f_i_0_50, f_i_0_25, f_1_4
    ILINE f_i_0_50, f_i_0_75, f_i_0_50, f_i_0_875, f_1_4
    ILINE f_i_0_125, f_i_0_50, f_i_0_25, f_i_0_50, f_1_4
    ILINE f_i_0_75, f_i_0_50, f_i_0_875, f_i_0_50, f_1_4
    ILINE f_i_0_25, f_i_0_25, f_i_0_3125, f_i_0_3125, f_1_4
    ILINE f_i_0_6875, f_i_0_6875, f_i_0_75, f_i_0_75, f_1_4
    ILINE f_i_0_75, f_i_0_25, f_i_0_6875, f_i_0_3125, f_1_4
    ILINE f_i_0_3125, f_i_0_6875, f_i_0_25, f_i_0_75, f_1_4
    jmp @done

@ico_drop:
    ; Water / color droplet
    ICIRC f_i_0_50, f_i_0_625, f_i_0_25, f_1_4
    ILINE f_i_0_50, f_i_0_125, f_i_0_25, f_i_0_5625, f_1_4
    ILINE f_i_0_50, f_i_0_125, f_i_0_75, f_i_0_5625, f_1_4
    jmp @done

@ico_crosshair:
    ICIRC f_i_0_50, f_i_0_50, f_i_0_3125, f_1_4
    IFCIRC f_i_0_50, f_i_0_50, f_i_0_125
    ILINE f_i_0_50, f_i_0_125, f_i_0_50, f_i_0_25, f_1_4
    ILINE f_i_0_50, f_i_0_75, f_i_0_50, f_i_0_875, f_1_4
    ILINE f_i_0_125, f_i_0_50, f_i_0_25, f_i_0_50, f_1_4
    ILINE f_i_0_75, f_i_0_50, f_i_0_875, f_i_0_50, f_1_4
    jmp @done

@ico_shield:
    ILINE f_i_0_50, f_i_0_125, f_i_0_8125, f_i_0_25, f_1_4
    ILINE f_i_0_50, f_i_0_125, f_i_0_1875, f_i_0_25, f_1_4
    ILINE f_i_0_1875, f_i_0_25, f_i_0_1875, f_i_0_5625, f_1_4
    ILINE f_i_0_8125, f_i_0_25, f_i_0_8125, f_i_0_5625, f_1_4
    ILINE f_i_0_1875, f_i_0_5625, f_i_0_50, f_i_0_875, f_1_4
    ILINE f_i_0_8125, f_i_0_5625, f_i_0_50, f_i_0_875, f_1_4
    jmp @done

@ico_pip:
    IRECT f_i_0_125, f_i_0_1875, f_i_0_75, f_i_0_625, f_2_0, f_1_4
    movss xmm0, DWORD PTR f_i_0_50
    mulss xmm0, xmm8
    addss xmm0, xmm6
    movss xmm1, DWORD PTR f_i_0_50
    mulss xmm1, xmm8
    addss xmm1, xmm7
    movss xmm2, DWORD PTR f_i_0_25
    mulss xmm2, xmm8
    movss xmm3, DWORD PTR f_i_0_1875
    mulss xmm3, xmm8
    mov eax, DWORD PTR f_1_0
    mov DWORD PTR [rsp + 32], eax
    mov DWORD PTR [rsp + 40], esi
    call d2d_fill_rrect
    jmp @done

@ico_keyboard:
    IRECT f_i_0_125, f_i_0_25, f_i_0_75, f_i_0_5625, f_2_0, f_1_4
    ILINE f_i_0_25, f_i_0_4375, f_i_0_375, f_i_0_4375, f_1_4
    ILINE f_i_0_4375, f_i_0_4375, f_i_0_5625, f_i_0_4375, f_1_4
    ILINE f_i_0_625, f_i_0_4375, f_i_0_75, f_i_0_4375, f_1_4
    ILINE f_i_0_3125, f_i_0_625, f_i_0_6875, f_i_0_625, f_1_4
    jmp @done

@ico_monitor:
    IRECT f_i_0_125, f_i_0_1875, f_i_0_75, f_i_0_5625, f_2_0, f_1_4
    ILINE f_i_0_50, f_i_0_75, f_i_0_50, f_i_0_875, f_1_4
    ILINE f_i_0_3125, f_i_0_875, f_i_0_6875, f_i_0_875, f_1_4
    jmp @done

@ico_layers:
    ; Stacked diamond layers
    ILINE f_i_0_50, f_i_0_125, f_i_0_875, f_i_0_375, f_1_4
    ILINE f_i_0_875, f_i_0_375, f_i_0_50, f_i_0_5625, f_1_4
    ILINE f_i_0_50, f_i_0_5625, f_i_0_125, f_i_0_375, f_1_4
    ILINE f_i_0_125, f_i_0_375, f_i_0_50, f_i_0_125, f_1_4
    ILINE f_i_0_125, f_i_0_5625, f_i_0_50, f_i_0_75, f_1_4
    ILINE f_i_0_875, f_i_0_5625, f_i_0_50, f_i_0_75, f_1_4
    ILINE f_i_0_125, f_i_0_75, f_i_0_50, f_i_0_9375, f_1_4
    ILINE f_i_0_875, f_i_0_75, f_i_0_50, f_i_0_9375, f_1_4
    jmp @done

@ico_gear:
    ICIRC f_i_0_50, f_i_0_50, f_i_0_25, f_1_6
    IFCIRC f_i_0_50, f_i_0_50, f_i_0_125
    ILINE f_i_0_50, f_i_0_125, f_i_0_50, f_i_0_25, f_2_0
    ILINE f_i_0_50, f_i_0_75, f_i_0_50, f_i_0_875, f_2_0
    ILINE f_i_0_125, f_i_0_50, f_i_0_25, f_i_0_50, f_2_0
    ILINE f_i_0_75, f_i_0_50, f_i_0_875, f_i_0_50, f_2_0
    ILINE f_i_0_25, f_i_0_25, f_i_0_3125, f_i_0_3125, f_2_0
    ILINE f_i_0_75, f_i_0_25, f_i_0_6875, f_i_0_3125, f_2_0
    ILINE f_i_0_25, f_i_0_75, f_i_0_3125, f_i_0_6875, f_2_0
    ILINE f_i_0_75, f_i_0_75, f_i_0_6875, f_i_0_6875, f_2_0
    jmp @done

@ico_refresh:
    ICIRC f_i_0_50, f_i_0_50, f_i_0_3125, f_1_4
    ILINE f_i_0_6875, f_i_0_1875, f_i_0_8125, f_i_0_3125, f_1_4
    ILINE f_i_0_8125, f_i_0_125, f_i_0_8125, f_i_0_3125, f_1_4
    jmp @done

@ico_undo:
    ILINE f_i_0_25, f_i_0_375, f_i_0_6875, f_i_0_375, f_1_4
    ILINE f_i_0_25, f_i_0_375, f_i_0_4375, f_i_0_1875, f_1_4
    ILINE f_i_0_25, f_i_0_375, f_i_0_4375, f_i_0_5625, f_1_4
    ILINE f_i_0_6875, f_i_0_375, f_i_0_8125, f_i_0_5625, f_1_4
    ILINE f_i_0_8125, f_i_0_5625, f_i_0_6875, f_i_0_75, f_1_4
    ILINE f_i_0_375, f_i_0_75, f_i_0_6875, f_i_0_75, f_1_4
    jmp @done

@ico_chevron:
    ILINE f_i_0_25, f_i_0_375, f_i_0_50, f_i_0_625, f_1_4
    ILINE f_i_0_50, f_i_0_625, f_i_0_75, f_i_0_375, f_1_4
    jmp @done

@ico_check:
    ILINE f_i_0_1875, f_i_0_50, f_i_0_4375, f_i_0_75, f_1_6
    ILINE f_i_0_4375, f_i_0_75, f_i_0_8125, f_i_0_25, f_1_6
    jmp @done

@ico_identify:
    IRECT f_i_0_125, f_i_0_1875, f_i_0_75, f_i_0_5625, f_2_0, f_1_4
    ILINE f_i_0_50, f_i_0_75, f_i_0_50, f_i_0_875, f_1_4
    ILINE f_i_0_3125, f_i_0_875, f_i_0_6875, f_i_0_875, f_1_4
    ILINE f_i_0_50, f_i_0_3125, f_i_0_50, f_i_0_625, f_1_4
    jmp @done

@ico_min:
    ILINE f_i_0_1875, f_i_0_50, f_i_0_8125, f_i_0_50, f_1_2
    jmp @done

@ico_max:
    IRECT f_i_0_1875, f_i_0_1875, f_i_0_625, f_i_0_625, f_0_0, f_1_2
    jmp @done

@ico_restore:
    IRECT f_i_0_1875, f_i_0_3125, f_i_0_50, f_i_0_50, f_0_0, f_1_2
    ILINE f_i_0_3125, f_i_0_1875, f_i_0_8125, f_i_0_1875, f_1_2
    ILINE f_i_0_8125, f_i_0_1875, f_i_0_8125, f_i_0_6875, f_1_2
    jmp @done

@ico_close:
    ILINE f_i_0_1875, f_i_0_1875, f_i_0_8125, f_i_0_8125, f_1_4
    ILINE f_i_0_8125, f_i_0_1875, f_i_0_1875, f_i_0_8125, f_1_4

@done:
    movdqu xmm6, XMMWORD PTR [rsp + 64]
    movdqu xmm7, XMMWORD PTR [rsp + 80]
    movdqu xmm8, XMMWORD PTR [rsp + 96]
    add rsp, 120
    pop rsi
    pop rbx
    ret
d2d_draw_icon ENDP

; =============================================================================
; Hit-Test Registry & Hover Queries
; =============================================================================

; ui_push_hit(xmm0=x, xmm1=y, xmm2=w, xmm3=h, [rsp+40]=kind, [rsp+48]=id, [rsp+56]=sub, [rsp+64]=flags)
PUBLIC ui_push_hit
ui_push_hit PROC
    mov eax, DWORD PTR g_hit_cnt
    cmp eax, MAX_HIT_REGIONS
    jae @ret
    mov ecx, eax
    inc eax
    mov DWORD PTR g_hit_cnt, eax
    shl rcx, 5          ; * 32 (SIZEOF HIT_REGION)
    lea r8, g_hits
    add r8, rcx
    movss DWORD PTR [r8 + HIT_REGION.hr_x], xmm0
    movss DWORD PTR [r8 + HIT_REGION.hr_y], xmm1
    movss DWORD PTR [r8 + HIT_REGION.hr_w], xmm2
    movss DWORD PTR [r8 + HIT_REGION.hr_h], xmm3
    mov eax, DWORD PTR [rsp + 40]
    mov DWORD PTR [r8 + HIT_REGION.hr_kind], eax
    mov eax, DWORD PTR [rsp + 48]
    mov DWORD PTR [r8 + HIT_REGION.hr_id], eax
    mov eax, DWORD PTR [rsp + 56]
    mov DWORD PTR [r8 + HIT_REGION.hr_sub], eax
    mov eax, DWORD PTR [rsp + 64]
    mov DWORD PTR [r8 + HIT_REGION.hr_flags], eax
@ret:
    ret
ui_push_hit ENDP

; ui_hit_test(xmm0=mx, xmm1=my) -> rax = HIT_REGION* or 0 (top-most wins!)
PUBLIC ui_hit_test
ui_hit_test PROC
    mov ecx, DWORD PTR g_hit_cnt
    test ecx, ecx
    jz @none
    lea r8, g_hits
@lp:
    dec ecx
    mov rax, rcx
    shl rax, 5
    lea r9, [r8 + rax]
    movss xmm2, DWORD PTR [r9 + HIT_REGION.hr_x]
    ucomiss xmm0, xmm2
    jb @nxt
    addss xmm2, DWORD PTR [r9 + HIT_REGION.hr_w]
    ucomiss xmm0, xmm2
    ja @nxt
    movss xmm3, DWORD PTR [r9 + HIT_REGION.hr_y]
    ucomiss xmm1, xmm3
    jb @nxt
    addss xmm3, DWORD PTR [r9 + HIT_REGION.hr_h]
    ucomiss xmm1, xmm3
    ja @nxt
    mov rax, r9
    ret
@nxt:
    test ecx, ecx
    jnz @lp
@none:
    xor eax, eax
    ret
ui_hit_test ENDP

; ui_is_hovered(ecx=kind, edx=id, r8d=sub) -> eax=1/0
PUBLIC ui_is_hovered
ui_is_hovered PROC
    cmp DWORD PTR g_hover_kind, ecx
    jne @no
    cmp DWORD PTR g_hover_id, edx
    jne @no
    cmp DWORD PTR g_hover_sub, r8d
    jne @no
    mov eax, 1
    ret
@no:
    xor eax, eax
    ret
ui_is_hovered ENDP

END
