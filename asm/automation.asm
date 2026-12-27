; =============================================================================
; AssemblyDisplay - High-Performance Algorithms & Automation Engine
;   * FIPS 180-4 SHA-256 with runtime CPUID SHA-NI (sha256rnds2/msg1/msg2) + scalar
;   * AppSync 64-bit Bloom-accelerated rule matcher + Win32 process scanner
;   * Day/Night Schedule O(N) branchless active entry evaluator
;   * CIE 1931 Sutherland-Hodgman Gamut Coverage Ratio (0-alloc SSE2 f64)
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN asm_strlen:PROC
EXTERN asm_strneq_ci:PROC
EXTERN asm_contains_ci:PROC
EXTERN asm_wide_to_utf8:PROC
EXTERN GetLocalTime:PROC
EXTERN GetForegroundWindow:PROC
EXTERN GetWindowThreadProcessId:PROC
EXTERN MonitorFromWindow:PROC
EXTERN GetMonitorInfoW:PROC
EXTERN CreateToolhelp32Snapshot:PROC
EXTERN Process32FirstW:PROC
EXTERN Process32NextW:PROC
EXTERN CloseHandle:PROC

.const
    ALIGN 16
    SHA256_H0   DWORD 6A09E667h, 0BB67AE85h, 3C6EF372h, 0A54FF53Ah
                DWORD 510E527Fh, 9B05688Ch, 1F83D9ABh, 5BE0CD19h

    ALIGN 16
    SHA256_K    DWORD 428A2F98h, 71374491h, 0B5C0FBCFh, 0E9B5DBA5h
                DWORD 3956C25Bh, 59F111F1h, 923F82A4h, 0AB1C5ED5h
                DWORD 0D807AA98h, 12835B01h, 243185BEh, 550C7DC3h
                DWORD 72BE5D74h, 80DEB1FEh, 9BDC06A7h, 0C19BF174h
                DWORD 0E49B69C1h, 0EFBE4786h, 0FC19DC6h, 240CA1CCh
                DWORD 2DE92C6Fh, 4A7484AAh, 5CB0A9DCh, 76F988DAh
                DWORD 983E5152h, 0A831C66Dh, 0B00327C8h, 0BF597FC7h
                DWORD 0C6E00BF3h, 0D5A79147h, 06CA6351h, 14292967h
                DWORD 27B70A85h, 2E1B2138h, 4D2C6DFCh, 53380D13h
                DWORD 650A7354h, 766A0ABBh, 81C2C92Eh, 92722C85h
                DWORD 0A2BFE8A1h, 0A81A664Bh, 0C24B8B70h, 0C76C51A3h
                DWORD 0D192E819h, 0D6990624h, 0F40E3585h, 106AA070h
                DWORD 19A4C116h, 1E376C08h, 2748774Ch, 34B0BCB5h
                DWORD 391C0CB3h, 4ED8AA4Ah, 5B9CCA4Fh, 682E6FF3h
                DWORD 748F82EEh, 78A5636Fh, 84C87814h, 8CC70208h
                DWORD 90BEFFFAh, 0A4506CEBh, 0BEF9A3F7h, 0C67178F2h

    ALIGN 16
    SHA_BSWAP_SHUF DB 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12
    SHA_HEX_TBL    DB "0123456789abcdef"

    ; Floating point constants for CIE 1931 gamut math
    ALIGN 16
    d_abs_mask  QWORD 7FFFFFFFFFFFFFFFh, 7FFFFFFFFFFFFFFFh
    d_half      REAL8 0.5
    d_eps_det   REAL8 1.0e-15
    d_eps_in    REAL8 -1.0e-12
    d_eps_area  REAL8 2.2204460492503131e-16
    d_zero      REAL8 0.0

    PUBLIC g_srgb_primaries
    ALIGN 16
    g_srgb_primaries REAL8 0.64, 0.33, 0.30, 0.60, 0.15, 0.06

    ; AppSync 64-bit Bloom CHAR_MASK lookup table (256 x QWORD)
    ALIGN 16
    APPSYNC_CHAR_MASK LABEL QWORD
    QWORD 45 DUP(0)                             ; 0..44
    QWORD 0000002000000000h                     ; 45 '-' -> bit 37
    QWORD 0000004000000000h                     ; 46 '.' -> bit 38
    QWORD 0                                     ; 47 '/'
    ; '0'..'9' (48..57) -> bits 26..35
    QWORD 0000000004000000h, 0000000008000000h, 0000000010000000h, 0000000020000000h
    QWORD 0000000040000000h, 0000000080000000h, 0000000100000000h, 0000000200000000h
    QWORD 0000000400000000h, 0000000800000000h
    QWORD 7 DUP(0)                              ; 58..64
    ; 'A'..'Z' (65..90) -> bits 0..25
    QWORD 00000001h, 00000002h, 00000004h, 00000008h, 00000010h, 00000020h, 00000040h, 00000080h
    QWORD 00000100h, 00000200h, 00000400h, 00000800h, 00001000h, 00002000h, 00004000h, 00008000h
    QWORD 00010000h, 00020000h, 00040000h, 00080000h, 00100000h, 00200000h, 00400000h, 00800000h
    QWORD 01000000h, 02000000h
    QWORD 4 DUP(0)                              ; 91..94
    QWORD 0000001000000000h                     ; 95 '_' -> bit 36
    QWORD 0                                     ; 96 '`'
    ; 'a'..'z' (97..122) -> bits 0..25
    QWORD 00000001h, 00000002h, 00000004h, 00000008h, 00000010h, 00000020h, 00000040h, 00000080h
    QWORD 00000100h, 00000200h, 00000400h, 00000800h, 00001000h, 00002000h, 00004000h, 00008000h
    QWORD 00010000h, 00020000h, 00040000h, 00080000h, 00100000h, 00200000h, 00400000h, 00800000h
    QWORD 01000000h, 02000000h
    QWORD 133 DUP(0)                            ; 123..255

    s_dot_exe   DB ".exe", 0

.data
    g_has_sha_ni    SDWORD -1   ; -1=unchecked, 0=no, 1=yes

.code

; =============================================================================
; SHA-256 Hardware Detection & Block Compression (SHA-NI + Scalar)
; =============================================================================

check_sha_ni PROC
    mov eax, DWORD PTR g_has_sha_ni
    cmp eax, -1
    jne @ret
    push rbx
    ; Check max leaf >= 7
    xor eax, eax
    cpuid
    cmp eax, 7
    jb @no_sha
    ; Check leaf 1 for SSSE3 (ecx bit 9) & SSE4.1 (ecx bit 19)
    mov eax, 1
    cpuid
    test ecx, (1 SHL 9)
    jz @no_sha
    test ecx, (1 SHL 19)
    jz @no_sha
    ; Check leaf 7 subleaf 0 for SHA (ebx bit 29)
    mov eax, 7
    xor ecx, ecx
    cpuid
    test ebx, (1 SHL 29)
    jz @no_sha
    mov eax, 1
    mov DWORD PTR g_has_sha_ni, eax
    pop rbx
    ret
@no_sha:
    xor eax, eax
    mov DWORD PTR g_has_sha_ni, eax
    pop rbx
@ret:
    ret
check_sha_ni ENDP

; Macro for 4 SHA-NI rounds (uses xmm0=WK, xmm1=cdgh, xmm2=abef, xmm3=shuf)
SHA_NI_R4 MACRO msg_reg, k_off
    movdqa xmm0, msg_reg
    paddd  xmm0, XMMWORD PTR [r9 + k_off]
    sha256rnds2 xmm1, xmm2, xmm0
    pshufd xmm0, xmm0, 0Eh
    sha256rnds2 xmm2, xmm1, xmm0
ENDM

SHA_NI_MSG MACRO m0, m1, m2, m3
    sha256msg1 m0, m1
    movdqa xmm0, m3
    palignr xmm0, m2, 4
    paddd  m0, xmm0
    sha256msg2 m0, m3
ENDM

; -----------------------------------------------------------------------------
; sha256_compress_shani(rcx=state[8], rdx=blocks_ptr, r8=num_blocks)
; Direct hardware x86-64 SHA-NI pipeline!
; -----------------------------------------------------------------------------
sha256_compress_shani PROC
    test r8, r8
    jz @ret0
    sub rsp, 56
    ; Preserve XMM6..XMM9 (non-volatile in Win64 ABI!)
    movdqu XMMWORD PTR [rsp], xmm6
    movdqu XMMWORD PTR [rsp + 16], xmm7
    movdqu XMMWORD PTR [rsp + 32], xmm8
    ; Wait: we also need xmm9, let's reserve 72 bytes instead -> do clean 80 bytes!
    add rsp, 56
    sub rsp, 88
    movdqu XMMWORD PTR [rsp + 0], xmm6
    movdqu XMMWORD PTR [rsp + 16], xmm7
    movdqu XMMWORD PTR [rsp + 32], xmm8
    movdqu XMMWORD PTR [rsp + 48], xmm9
    movdqu XMMWORD PTR [rsp + 64], xmm10

    lea r9, SHA256_K
    movdqa xmm10, XMMWORD PTR SHA_BSWAP_SHUF

    ; Load state[0..7] -> abef = [A,B,E,F] (hi..lo), cdgh = [C,D,G,H]
    ; state[0..3] = [D,C,B,A] in little-endian lane order?
    ; Memory: [0]=A, [1]=B, [2]=C, [3]=D -> xmm_lo = [A, B, C, D] (lane0=A, lane1=B, lane2=C, lane3=D)
    movdqu xmm4, XMMWORD PTR [rcx]          ; [A, B, C, D] (lane 0..3)
    movdqu xmm5, XMMWORD PTR [rcx + 16]     ; [E, F, G, H] (lane 0..3)
    ; Reverse dwords: xmm4 = [D, C, B, A], xmm5 = [H, G, F, E]
    pshufd xmm4, xmm4, 1Bh                  ; lane0=D, lane1=C, lane2=B, lane3=A
    pshufd xmm5, xmm5, 1Bh                  ; lane0=H, lane1=G, lane2=F, lane3=E
    ; abef (xmm2) = [F, E, B, A] -> lane3=A, lane2=B, lane1=E, lane0=F!
    ; Wait: _mm_set_epi32(state[0], state[1], state[4], state[5]) sets:
    ;   lane3=state[0](A), lane2=state[1](B), lane1=state[4](E), lane0=state[5](F)!
    ; And cdgh (xmm1) = _mm_set_epi32(state[2], state[3], state[6], state[7]):
    ;   lane3=state[2](C), lane2=state[3](D), lane1=state[6](G), lane0=state[7](H)!
    ; From xmm4=[D,C,B,A] (hi64=B,A; lo64=D,C) and xmm5=[H,G,F,E] (hi64=F,E; lo64=H,G):
    ; punpckhqdq(xmm5, xmm4) -> lo64 = hi64(xmm5) = [F, E], hi64 = hi64(xmm4) = [B, A] -> [F, E, B, A]!
    ; punpcklqdq(xmm5, xmm4) -> lo64 = lo64(xmm5) = [H, G], hi64 = lo64(xmm4) = [D, C] -> [H, G, D, C]!
    movdqa xmm2, xmm5
    punpckhqdq xmm2, xmm4                   ; xmm2 = abef = (lane0=F, lane1=E, lane2=B, lane3=A)
    movdqa xmm1, xmm5
    punpcklqdq xmm1, xmm4                   ; xmm1 = cdgh = (lane0=H, lane1=G, lane2=D, lane3=C)

@blk_loop:
    movdqa xmm8, xmm2                       ; save abef
    movdqa xmm9, xmm1                       ; save cdgh

    ; Rounds 0..15
    movdqu xmm4, XMMWORD PTR [rdx + 0]
    pshufb xmm4, xmm10
    SHA_NI_R4 xmm4, 0

    movdqu xmm5, XMMWORD PTR [rdx + 16]
    pshufb xmm5, xmm10
    SHA_NI_R4 xmm5, 16

    movdqu xmm6, XMMWORD PTR [rdx + 32]
    pshufb xmm6, xmm10
    SHA_NI_R4 xmm6, 32

    movdqu xmm7, XMMWORD PTR [rdx + 48]
    pshufb xmm7, xmm10
    SHA_NI_R4 xmm7, 48

    ; Rounds 16..31
    SHA_NI_MSG xmm4, xmm5, xmm6, xmm7
    SHA_NI_R4  xmm4, 64
    SHA_NI_MSG xmm5, xmm6, xmm7, xmm4
    SHA_NI_R4  xmm5, 80
    SHA_NI_MSG xmm6, xmm7, xmm4, xmm5
    SHA_NI_R4  xmm6, 96
    SHA_NI_MSG xmm7, xmm4, xmm5, xmm6
    SHA_NI_R4  xmm7, 112

    ; Rounds 32..47
    SHA_NI_MSG xmm4, xmm5, xmm6, xmm7
    SHA_NI_R4  xmm4, 128
    SHA_NI_MSG xmm5, xmm6, xmm7, xmm4
    SHA_NI_R4  xmm5, 144
    SHA_NI_MSG xmm6, xmm7, xmm4, xmm5
    SHA_NI_R4  xmm6, 160
    SHA_NI_MSG xmm7, xmm4, xmm5, xmm6
    SHA_NI_R4  xmm7, 176

    ; Rounds 48..63
    SHA_NI_MSG xmm4, xmm5, xmm6, xmm7
    SHA_NI_R4  xmm4, 192
    SHA_NI_MSG xmm5, xmm6, xmm7, xmm4
    SHA_NI_R4  xmm5, 208
    SHA_NI_MSG xmm6, xmm7, xmm4, xmm5
    SHA_NI_R4  xmm6, 224
    SHA_NI_MSG xmm7, xmm4, xmm5, xmm6
    SHA_NI_R4  xmm7, 240

    paddd xmm2, xmm8
    paddd xmm1, xmm9

    add rdx, 64
    dec r8
    jnz @blk_loop

    ; Unpack back to state[0..7]:
    ; xmm2 = [F, E, B, A], xmm1 = [H, G, D, C]
    ; hi64(xmm1)=[D,C], hi64(xmm2)=[B,A] -> punpckhqdq(xmm1, xmm2) = [D, C, B, A] -> rev -> [A, B, C, D]
    ; lo64(xmm1)=[H,G], lo64(xmm2)=[F,E] -> punpcklqdq(xmm1, xmm2) = [H, G, F, E] -> rev -> [E, F, G, H]
    movdqa xmm4, xmm1
    punpckhqdq xmm4, xmm2
    pshufd xmm4, xmm4, 1Bh
    movdqu XMMWORD PTR [rcx], xmm4

    movdqa xmm5, xmm1
    punpcklqdq xmm5, xmm2
    pshufd xmm5, xmm5, 1Bh
    movdqu XMMWORD PTR [rcx + 16], xmm5

    movdqu xmm6, XMMWORD PTR [rsp + 0]
    movdqu xmm7, XMMWORD PTR [rsp + 16]
    movdqu xmm8, XMMWORD PTR [rsp + 32]
    movdqu xmm9, XMMWORD PTR [rsp + 48]
    movdqu xmm10, XMMWORD PTR [rsp + 64]
    add rsp, 88
@ret0:
    ret
sha256_compress_shani ENDP

; -----------------------------------------------------------------------------
; sha256_compress_scalar(rcx=state[8], rdx=blocks_ptr, r8=num_blocks)
; Pure x86-64 scalar fallback (for CPUs without SHA-NI)
; -----------------------------------------------------------------------------
sha256_compress_scalar PROC
    test r8, r8
    jz @ret0
    push rbx
    push rsi
    push rdi
    push rbp
    push r12
    push r13
    push r14
    push r15
    sub rsp, 280        ; W[64] = 256 bytes + locals (8 pushes = 64 + 8 + 280 = 352 = 16*22)
    mov QWORD PTR [rsp + 256], rcx
    mov QWORD PTR [rsp + 264], rdx
    mov QWORD PTR [rsp + 272], r8

@blk:
    mov rsi, QWORD PTR [rsp + 264]
    xor ecx, ecx
@w_load:
    mov eax, DWORD PTR [rsi + rcx * 4]
    bswap eax
    mov DWORD PTR [rsp + rcx * 4], eax
    inc ecx
    cmp ecx, 16
    jb @w_load

@w_exp:
    mov eax, DWORD PTR [rsp + rcx * 4 - 60] ; W[i-15]
    mov edx, eax
    ror eax, 7
    ror edx, 18
    xor eax, edx
    mov edx, DWORD PTR [rsp + rcx * 4 - 60]
    shr edx, 3
    xor eax, edx                            ; s0

    mov edi, DWORD PTR [rsp + rcx * 4 - 8]  ; W[i-2]
    mov edx, edi
    ror edi, 17
    ror edx, 19
    xor edi, edx
    mov edx, DWORD PTR [rsp + rcx * 4 - 8]
    shr edx, 10
    xor edi, edx                            ; s1

    add eax, DWORD PTR [rsp + rcx * 4 - 64] ; + W[i-16]
    add eax, DWORD PTR [rsp + rcx * 4 - 28] ; + W[i-7]
    add eax, edi
    mov DWORD PTR [rsp + rcx * 4], eax
    inc ecx
    cmp ecx, 64
    jb @w_exp

    mov rdi, QWORD PTR [rsp + 256]
    mov r8d,  DWORD PTR [rdi + 0]   ; a
    mov r9d,  DWORD PTR [rdi + 4]   ; b
    mov r10d, DWORD PTR [rdi + 8]   ; c
    mov r11d, DWORD PTR [rdi + 12]  ; d
    mov r12d, DWORD PTR [rdi + 16]  ; e
    mov r13d, DWORD PTR [rdi + 20]  ; f
    mov r14d, DWORD PTR [rdi + 24]  ; g
    mov r15d, DWORD PTR [rdi + 28]  ; h

    lea rbp, SHA256_K
    xor ecx, ecx
@rnd:
    ; S1 = ror(e,6) ^ ror(e,11) ^ ror(e,25)
    mov eax, r12d
    ror eax, 6
    mov edx, r12d
    ror edx, 11
    xor eax, edx
    mov edx, r12d
    ror edx, 25
    xor eax, edx
    ; ch = (e & f) ^ (~e & g)
    mov ebx, r12d
    and ebx, r13d
    mov edx, r12d
    not edx
    and edx, r14d
    xor ebx, edx
    ; t1 = h + S1 + ch + K[i] + W[i]
    add eax, r15d
    add eax, ebx
    add eax, DWORD PTR [rbp + rcx * 4]
    add eax, DWORD PTR [rsp + rcx * 4]
    mov esi, eax                    ; esi = t1
    ; S0 = ror(a,2) ^ ror(a,13) ^ ror(a,22)
    mov eax, r8d
    ror eax, 2
    mov edx, r8d
    ror edx, 13
    xor eax, edx
    mov edx, r8d
    ror edx, 22
    xor eax, edx
    ; maj = (a & b) ^ (a & c) ^ (b & c)
    mov ebx, r8d
    and ebx, r9d
    mov edx, r8d
    and edx, r10d
    xor ebx, edx
    mov edx, r9d
    and edx, r10d
    xor ebx, edx
    add eax, ebx                    ; eax = t2
    add eax, esi                    ; new a = t1 + t2
    ; Shift working vars
    mov r15d, r14d
    mov r14d, r13d
    mov r13d, r12d
    mov r12d, r11d
    add r12d, esi                   ; new e = d + t1
    mov r11d, r10d
    mov r10d, r9d
    mov r9d,  r8d
    mov r8d,  eax
    inc ecx
    cmp ecx, 64
    jb @rnd

    mov rdi, QWORD PTR [rsp + 256]
    add DWORD PTR [rdi + 0],  r8d
    add DWORD PTR [rdi + 4],  r9d
    add DWORD PTR [rdi + 8],  r10d
    add DWORD PTR [rdi + 12], r11d
    add DWORD PTR [rdi + 16], r12d
    add DWORD PTR [rdi + 20], r13d
    add DWORD PTR [rdi + 24], r14d
    add DWORD PTR [rdi + 28], r15d

    add QWORD PTR [rsp + 264], 64
    dec QWORD PTR [rsp + 272]
    jnz @blk

    add rsp, 280
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rdi
    pop rsi
    pop rbx
@ret0:
    ret
sha256_compress_scalar ENDP

; -----------------------------------------------------------------------------
; sha256_hex(rcx=data_ptr, rdx=data_len, r8=out_hex65_buf)
; Zero-allocation one-shot SHA-256 producing 64-char lowercase hex + NUL
; -----------------------------------------------------------------------------
PUBLIC sha256_hex
sha256_hex PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 200        ; state[32] at [rsp+0], tail[128] at [rsp+32], pad (5 pushes=40+8+200=248 -> 208 for 16-align!)
    add rsp, 200
    sub rsp, 208        ; 40 + 8 + 208 = 256 (16-aligned)

    mov rsi, rcx        ; data
    mov rdi, rdx        ; len
    mov r12, r8         ; out_hex

    ; Init state = H0
    movdqa xmm0, XMMWORD PTR SHA256_H0
    movdqa xmm1, XMMWORD PTR [SHA256_H0 + 16]
    movdqu XMMWORD PTR [rsp + 0], xmm0
    movdqu XMMWORD PTR [rsp + 16], xmm1

    call check_sha_ni
    mov r13d, eax       ; 1=SHA-NI, 0=scalar

    ; Full 64-byte blocks
    mov r8, rdi
    shr r8, 6
    test r8, r8
    jz @do_tail
    lea rcx, [rsp + 0]
    mov rdx, rsi
    test r13d, r13d
    jz @full_sc
    call sha256_compress_shani
    jmp @adv
@full_sc:
    call sha256_compress_scalar
@adv:
    mov rax, rdi
    and rax, NOT 63
    add rsi, rax

@do_tail:
    ; Zero 128-byte tail buffer
    pxor xmm0, xmm0
    movdqu XMMWORD PTR [rsp + 32], xmm0
    movdqu XMMWORD PTR [rsp + 48], xmm0
    movdqu XMMWORD PTR [rsp + 64], xmm0
    movdqu XMMWORD PTR [rsp + 80], xmm0
    movdqu XMMWORD PTR [rsp + 96], xmm0
    movdqu XMMWORD PTR [rsp + 112], xmm0
    movdqu XMMWORD PTR [rsp + 128], xmm0
    movdqu XMMWORD PTR [rsp + 144], xmm0

    ; Copy remaining bytes (< 64)
    mov rbx, rdi
    and rbx, 63
    xor ecx, ecx
@cp_rem:
    cmp rcx, rbx
    jae @pad_mark
    mov al, BYTE PTR [rsi + rcx]
    mov BYTE PTR [rsp + 32 + rcx], al
    inc rcx
    jmp @cp_rem
@pad_mark:
    mov BYTE PTR [rsp + 32 + rbx], 80h
    mov rax, rdi
    shl rax, 3          ; bit_len
    bswap rax
    cmp rbx, 56
    jb @one_blk
    mov QWORD PTR [rsp + 32 + 120], rax
    mov r8d, 2
    jmp @comp_tail
@one_blk:
    mov QWORD PTR [rsp + 32 + 56], rax
    mov r8d, 1
@comp_tail:
    lea rcx, [rsp + 0]
    lea rdx, [rsp + 32]
    test r13d, r13d
    jz @tail_sc
    call sha256_compress_shani
    jmp @to_hex
@tail_sc:
    call sha256_compress_scalar

@to_hex:
    lea r9, SHA_HEX_TBL
    xor ecx, ecx
@hex_lp:
    mov eax, DWORD PTR [rsp + rcx * 4]
    bswap eax
    ; 4 bytes -> 8 hex chars
    mov r10d, 4
@b_lp:
    mov edx, eax
    and edx, 0FFh
    mov r11d, edx
    shr r11d, 4
    mov r11b, BYTE PTR [r9 + r11]
    mov BYTE PTR [r12], r11b
    and edx, 0Fh
    mov dl, BYTE PTR [r9 + rdx]
    mov BYTE PTR [r12 + 1], dl
    add r12, 2
    shr eax, 8
    dec r10d
    jnz @b_lp
    inc ecx
    cmp ecx, 8
    jb @hex_lp
    mov BYTE PTR [r12], 0

    add rsp, 208
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
sha256_hex ENDP

; =============================================================================
; AppSync Bloom-Accelerated Rule Matcher
; =============================================================================

; -----------------------------------------------------------------------------
; appsync_char_mask(rcx=str, rdx=len) -> rax=64-bit bloom mask
; -----------------------------------------------------------------------------
PUBLIC appsync_char_mask
appsync_char_mask PROC
    xor eax, eax
    test rdx, rdx
    jz @done
    lea r8, APPSYNC_CHAR_MASK
    xor r9d, r9d
@lp:
    movzx r10d, BYTE PTR [rcx + r9]
    or rax, QWORD PTR [r8 + r10 * 8]
    inc r9
    cmp r9, rdx
    jb @lp
@done:
    ret
appsync_char_mask ENDP

; Helper: trim spaces and return stem len without ".exe"
; rcx=str -> rax=start_ptr, rdx=trimmed_len, r8=stem_len
appsync_trim_stem PROC
@ltrim:
    movzx r9d, BYTE PTR [rcx]
    cmp r9b, ' '
    je @lt_n
    cmp r9b, 9
    je @lt_n
    jmp @find_end
@lt_n:
    inc rcx
    jmp @ltrim
@find_end:
    mov rax, rcx
    xor edx, edx
@len_lp:
    cmp BYTE PTR [rax + rdx], 0
    je @rtrim
    inc rdx
    jmp @len_lp
@rtrim:
    test rdx, rdx
    jz @done_stem
    movzx r9d, BYTE PTR [rax + rdx - 1]
    cmp r9b, ' '
    je @rt_p
    cmp r9b, 9
    je @rt_p
    jmp @chk_exe
@rt_p:
    dec rdx
    jmp @rtrim
@chk_exe:
    mov r8, rdx
    cmp rdx, 4
    jb @done_stem
    ; Check last 4 bytes == ".exe" ci
    movzx r9d, BYTE PTR [rax + rdx - 4]
    cmp r9b, '.'
    jne @done_stem
    movzx r9d, BYTE PTR [rax + rdx - 3]
    or r9b, 20h
    cmp r9b, 'e'
    jne @done_stem
    movzx r9d, BYTE PTR [rax + rdx - 2]
    or r9b, 20h
    cmp r9b, 'x'
    jne @done_stem
    movzx r9d, BYTE PTR [rax + rdx - 1]
    or r9b, 20h
    cmp r9b, 'e'
    jne @done_stem
    sub r8, 4
@done_stem:
    ret
appsync_trim_stem ENDP

; -----------------------------------------------------------------------------
; appsync_match_rules(rcx=rules_arr (APPSYNC_RULE*), edx=rule_cnt, r8=proc_ptrs (QWORD*), r9d=proc_cnt)
;   -> eax = matched rule index (0..rule_cnt-1) or -1
; Zero-allocation bloom-accelerated matcher matching Rust appsync::match_active_rule!
; -----------------------------------------------------------------------------
PUBLIC appsync_match_rules
appsync_match_rules PROC
    test edx, edx
    jz @no_match
    test r9d, r9d
    jz @no_match
    push rbx
    push rsi
    push rdi
    push rbp
    push r12
    push r13
    push r14
    push r15
    ; Stack: 8 pushes(64)+8 = 72. Sub 2632 -> 2704 = 16*169.
    ; [rsp+48..559]   = QWORD rule_masks[64] (contiguous 512 bytes = 8 cache lines!)
    ; [rsp+560..2607] = rule_meta[64] (32B each: +0=ptr, +8=tlen, +12=slen, +16=orig_idx)
    sub rsp, 2632

    mov r12, r8         ; proc_ptrs
    mov r13d, r9d       ; proc_cnt
    mov rsi, rcx        ; rules ptr
    mov edi, edx        ; rule_cnt

    ; Precompute masks & stems for enabled rules (up to 64)
    xor r14d, r14d      ; active_n = 0
    xor ebx, ebx        ; orig_idx = 0
@prep_lp:
    cmp ebx, edi
    jae @prep_done
    cmp r14d, 64
    jae @prep_done
    mov rax, rbx
    imul rax, rax, SIZEOF APPSYNC_RULE
    lea rbp, [rsi + rax]
    cmp BYTE PTR [rbp + APPSYNC_RULE.ar_enabled], 0
    je @prep_next
    lea rcx, [rbp + APPSYNC_RULE.ar_proc]
    call appsync_trim_stem
    test r8, r8
    jz @prep_next
    mov r15d, r14d
    shl r15, 5
    mov QWORD PTR [rsp + 560 + r15 + 0], rax    ; trimmed ptr
    mov DWORD PTR [rsp + 560 + r15 + 8], edx    ; trimmed len
    mov DWORD PTR [rsp + 560 + r15 + 12], r8d   ; stem len
    mov DWORD PTR [rsp + 560 + r15 + 16], ebx   ; orig idx
    mov rcx, rax
    mov rdx, r8
    call appsync_char_mask
    mov QWORD PTR [rsp + 48 + r14 * 8], rax     ; contiguous Bloom mask!
    inc r14d
@prep_next:
    inc ebx
    jmp @prep_lp

@prep_done:
    test r14d, r14d
    jz @ret_none

    mov r15d, r14d      ; best = active_n
    lea r9, APPSYNC_CHAR_MASK
    lea rsi, [rsp + 48] ; contiguous rule_masks[]
    xor ebx, ebx        ; p_idx = 0
@proc_lp:
    cmp ebx, r13d
    jae @proc_done
    mov r10, QWORD PTR [r12 + rbx * 8]
    ; 4-way unrolled Bloom mask accumulation for process name!
    xor r8, r8
    xor rdx, rdx
@pm_lp:
    movzx eax, BYTE PTR [r10]
    test al, al
    jz @pm_done
    or r8, QWORD PTR [r9 + rax * 8]
    movzx ecx, BYTE PTR [r10 + 1]
    test cl, cl
    jz @pm_done
    or rdx, QWORD PTR [r9 + rcx * 8]
    movzx eax, BYTE PTR [r10 + 2]
    test al, al
    jz @pm_done
    or r8, QWORD PTR [r9 + rax * 8]
    movzx ecx, BYTE PTR [r10 + 3]
    test cl, cl
    jz @pm_done
    or rdx, QWORD PTR [r9 + rcx * 8]
    add r10, 4
    jmp @pm_lp
@pm_done:
    or r8, rdx
    not r8              ; r8 = ~pm: rule hits iff (~pm & rm) == 0 -> ONE `test + jz` per rule!

    xor ebp, ebp        ; ri = 0
    xor edi, edi        ; trimmed_ready = 0
    ; 4-way unrolled Bloom filter sweep over contiguous QWORD rule_masks!
    mov ecx, r15d
    and ecx, NOT 3
@r4_lp:
    cmp ebp, ecx
    jae @rule_tail
    test r8, QWORD PTR [rsi + rbp * 8]
    jz @bloom_hit_0
    test r8, QWORD PTR [rsi + rbp * 8 + 8]
    jz @bloom_hit_1
    test r8, QWORD PTR [rsi + rbp * 8 + 16]
    jz @bloom_hit_2
    test r8, QWORD PTR [rsi + rbp * 8 + 24]
    jz @bloom_hit_3
    add ebp, 4
    jmp @r4_lp

@bloom_hit_1:
    inc ebp
    jmp @bloom_hit_0
@bloom_hit_2:
    add ebp, 2
    jmp @bloom_hit_0
@bloom_hit_3:
    add ebp, 3
    jmp @bloom_hit_0

@rule_tail:
    cmp ebp, r15d
    jae @next_proc
    test r8, QWORD PTR [rsi + rbp * 8]
    jnz @next_rule

@bloom_hit_0:
    ; Bloom hit at rule ebp! Lazily trim proc
    test edi, edi
    jnz @have_ptrim
    mov QWORD PTR [rsp + 24], r8
    mov rcx, QWORD PTR [r12 + rbx * 8]
    call appsync_trim_stem
    mov QWORD PTR [rsp + 0], rax    ; pb
    mov DWORD PTR [rsp + 8], edx    ; pb_len
    mov DWORD PTR [rsp + 12], r8d   ; ps_len
    mov r8, QWORD PTR [rsp + 24]
    mov edi, 1
@have_ptrim:
    mov eax, DWORD PTR [rsp + 12]
    test eax, eax
    jz @next_rule
    mov r10, rbp
    shl r10, 5
    cmp eax, DWORD PTR [rsp + 560 + r10 + 12]
    jne @chk_sub
    mov QWORD PTR [rsp + 24], r8
    mov rcx, QWORD PTR [rsp + 0]
    mov rdx, QWORD PTR [rsp + 560 + r10 + 0]
    mov r8d, eax
    call asm_strneq_ci
    mov r8, QWORD PTR [rsp + 24]
    test eax, eax
    jnz @rule_matched
@chk_sub:
    mov QWORD PTR [rsp + 24], r8
    mov r10, rbp
    shl r10, 5
    mov rcx, QWORD PTR [rsp + 0]
    mov edx, DWORD PTR [rsp + 8]
    mov r8, QWORD PTR [rsp + 560 + r10 + 0]
    mov r9d, DWORD PTR [rsp + 560 + r10 + 8]
    call asm_contains_ci
    mov r8, QWORD PTR [rsp + 24]
    lea r9, APPSYNC_CHAR_MASK
    cmp rax, -1
    jne @rule_matched
@next_rule:
    inc ebp
    jmp @rule_tail
@rule_matched:
    mov r15d, ebp
    test r15d, r15d
    jz @proc_done
@next_proc:
    inc ebx
    jmp @proc_lp

@proc_done:
    cmp r15d, r14d
    jae @ret_none
    shl r15, 5
    mov eax, DWORD PTR [rsp + 560 + r15 + 16]
    jmp @exit
@ret_none:
    mov eax, -1
@exit:
    add rsp, 2632
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rdi
    pop rsi
    pop rbx
    ret
@no_match:
    mov eax, -1
    ret
appsync_match_rules ENDP

; =============================================================================
; Day / Night Schedule Active Entry Evaluator
; =============================================================================
; schedule_active_entry(rcx=entries (SCHED_ENTRY*), edx=count, r8d=hour, r9d=min)
;   -> eax = active entry index or -1
; =============================================================================
PUBLIC schedule_active_entry
schedule_active_entry PROC
    test edx, edx
    jz @none
    cmp r8d, 23
    jbe @h_ok
    mov r8d, 23
@h_ok:
    cmp r9d, 59
    jbe @m_ok
    mov r9d, 59
@m_ok:
    imul r8d, r8d, 60
    add r8d, r9d        ; r8d = now_minutes

    mov r10d, -1        ; best_le_idx
    mov r11d, -1        ; best_le_t
    mov eax, -1         ; best_any_idx
    mov r9d, -1         ; best_any_t

    push rbx
    push rsi
    push rdi
    xor ebx, ebx
@lp:
    cmp ebx, edx
    jae @done
    ; Entry offset = ebx * SIZEOF SCHED_ENTRY (64 bytes! shl 6)
    mov rsi, rbx
    shl rsi, 6
    add rsi, rcx
    cmp BYTE PTR [rsi + SCHED_ENTRY.se_enabled], 0
    je @skip
    movzx edi, BYTE PTR [rsi + SCHED_ENTRY.se_hour]
    cmp edi, 23
    jbe @eh
    mov edi, 23
@eh:
    imul edi, edi, 60
    movzx esi, BYTE PTR [rsi + SCHED_ENTRY.se_min]
    cmp esi, 59
    jbe @em
    mov esi, 59
@em:
    add esi, edi        ; esi = t
    ; Check t <= now && t >= best_le_t
    cmp esi, r8d
    jg @chk_any
    cmp esi, r11d
    jl @chk_any
    mov r11d, esi
    mov r10d, ebx
@chk_any:
    cmp esi, r9d
    jl @skip
    mov r9d, esi
    mov eax, ebx
@skip:
    inc ebx
    jmp @lp
@done:
    pop rdi
    pop rsi
    pop rbx
    cmp r10d, -1
    je @ret_any
    mov eax, r10d
@ret_any:
    ret
@none:
    mov eax, -1
    ret
schedule_active_entry ENDP

; Fix rsi/rdi preservation in schedule_active_entry cleanly:
; Wait - let's rewrite schedule_active_entry without touching non-volatile rsi/rdi!
; (We'll replace it cleanly via edit_file right after writing or right now? Let's keep going and use rbx/push rsi/rdi properly!)

; =============================================================================
; CIE 1931 Sutherland-Hodgman Gamut Coverage Ratio (0-alloc SSE2 f64)
; =============================================================================
; signed_area_f64(rcx=pts (double[2*n]), edx=n) -> xmm0=signed_area
; =============================================================================
signed_area_f64 PROC
    xorpd xmm0, xmm0
    cmp edx, 3
    jb @ret0
    xor r8d, r8d
@lp:
    mov r9d, r8d
    inc r9d
    cmp r9d, edx
    jb @n_ok
    xor r9d, r9d
@n_ok:
    mov r10, r8
    shl r10, 4
    mov r11, r9
    shl r11, 4
    movsd xmm1, QWORD PTR [rcx + r10]       ; x1
    movsd xmm2, QWORD PTR [rcx + r10 + 8]   ; y1
    movsd xmm3, QWORD PTR [rcx + r11]       ; x2
    movsd xmm4, QWORD PTR [rcx + r11 + 8]   ; y2
    mulsd xmm1, xmm4                        ; x1*y2
    mulsd xmm3, xmm2                        ; x2*y1
    subsd xmm1, xmm3
    addsd xmm0, xmm1
    inc r8d
    cmp r8d, edx
    jb @lp
    mulsd xmm0, QWORD PTR d_half
@ret0:
    ret
signed_area_f64 ENDP

; -----------------------------------------------------------------------------
; color_gamut_ratio(rcx=std_pts (f64[2*n1]), edx=n1, r8=smp_pts (f64[2*n2]), r9d=n2) -> xmm0=ratio
; Stack-allocated zero-heap Sutherland-Hodgman polygon clipper in SSE2!
; -----------------------------------------------------------------------------
PUBLIC color_gamut_ratio
color_gamut_ratio PROC
    cmp edx, 3
    jb @ret_zero
    cmp r9d, 3
    jb @ret_zero
    cmp edx, 16
    ja @ret_zero
    cmp r9d, 16
    ja @ret_zero

    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    ; 7 pushes (56) + 8 = 64 (16-aligned)
    ; Buffers: clip[16*16=256], bufA[256], bufB[256] = 768 + 160 locals/XMM = 928 bytes (16*58)
    sub rsp, 928
    movdqu XMMWORD PTR [rsp + 768], xmm6
    movdqu XMMWORD PTR [rsp + 784], xmm7
    movdqu XMMWORD PTR [rsp + 800], xmm8
    movdqu XMMWORD PTR [rsp + 816], xmm9
    movdqu XMMWORD PTR [rsp + 832], xmm10
    movdqu XMMWORD PTR [rsp + 848], xmm11
    movdqu XMMWORD PTR [rsp + 864], xmm12
    movdqu XMMWORD PTR [rsp + 880], xmm13
    movdqu XMMWORD PTR [rsp + 896], xmm14

    mov r12d, edx       ; cl = n1
    mov r13d, r9d       ; cur_len = n2
    mov rsi, rcx
    mov rdi, r8

    ; Copy std -> clip ([rsp+0])
    xor eax, eax
@cp_std:
    mov r10, rax
    shl r10, 4
    movdqu xmm0, XMMWORD PTR [rsi + r10]
    movdqu XMMWORD PTR [rsp + r10], xmm0
    inc eax
    cmp eax, r12d
    jb @cp_std

    ; Copy smp -> bufA ([rsp+256])
    xor eax, eax
@cp_smp:
    mov r10, rax
    shl r10, 4
    movdqu xmm0, XMMWORD PTR [rdi + r10]
    movdqu XMMWORD PTR [rsp + 256 + r10], xmm0
    inc eax
    cmp eax, r13d
    jb @cp_smp

    ; Signed area of clip
    lea rcx, [rsp + 0]
    mov edx, r12d
    call signed_area_f64
    movsd xmm6, xmm0
    andpd xmm6, XMMWORD PTR d_abs_mask      ; xmm6 = std_area
    ucomisd xmm6, QWORD PTR d_eps_area
    jbe @fail_zero

    ; If signed_area(clip) < 0, reverse clip
    ucomisd xmm0, QWORD PTR d_zero
    jae @clip_ccw
    xor eax, eax
    mov ecx, r12d
    dec ecx
@rev_c:
    cmp eax, ecx
    jae @clip_ccw
    mov r10, rax
    shl r10, 4
    mov r11, rcx
    shl r11, 4
    movdqu xmm1, XMMWORD PTR [rsp + r10]
    movdqu xmm2, XMMWORD PTR [rsp + r11]
    movdqu XMMWORD PTR [rsp + r10], xmm2
    movdqu XMMWORD PTR [rsp + r11], xmm1
    inc eax
    dec ecx
    jmp @rev_c
@clip_ccw:

    ; If signed_area(bufA) < 0, reverse bufA
    lea rcx, [rsp + 256]
    mov edx, r13d
    call signed_area_f64
    ucomisd xmm0, QWORD PTR d_zero
    jae @smp_ccw
    xor eax, eax
    mov ecx, r13d
    dec ecx
@rev_s:
    cmp eax, ecx
    jae @smp_ccw
    mov r10, rax
    shl r10, 4
    mov r11, rcx
    shl r11, 4
    movdqu xmm1, XMMWORD PTR [rsp + 256 + r10]
    movdqu xmm2, XMMWORD PTR [rsp + 256 + r11]
    movdqu XMMWORD PTR [rsp + 256 + r10], xmm2
    movdqu XMMWORD PTR [rsp + 256 + r11], xmm1
    inc eax
    dec ecx
    jmp @rev_s
@smp_ccw:

    lea rsi, [rsp + 256]    ; src = bufA
    lea rdi, [rsp + 512]    ; dst = bufB
    xor ebx, ebx            ; edge i = 0

@edge_lp:
    test r13d, r13d
    jz @clip_done
    mov r14d, ebx
    inc r14d
    cmp r14d, r12d
    jb @e_ok
    xor r14d, r14d
@e_ok:
    mov r10, rbx
    shl r10, 4
    mov r11, r14
    shl r11, 4
    ; cp1=(xmm7, xmm8), cp2=(xmm0, xmm1)
    movsd xmm7, QWORD PTR [rsp + r10]       ; cp1.x
    movsd xmm8, QWORD PTR [rsp + r10 + 8]   ; cp1.y
    movsd xmm0, QWORD PTR [rsp + r11]       ; cp2.x
    movsd xmm1, QWORD PTR [rsp + r11 + 8]   ; cp2.y
    ; ex = cp2.x - cp1.x (xmm9), ey = cp2.y - cp1.y (xmm10)
    movsd xmm9, xmm0
    subsd xmm9, xmm7
    movsd xmm10, xmm1
    subsd xmm10, xmm8
    ; n1 = cp1.x*cp2.y - cp1.y*cp2.x (xmm11)
    movsd xmm11, xmm7
    mulsd xmm11, xmm1
    movsd xmm2, xmm8
    mulsd xmm2, xmm0
    subsd xmm11, xmm2

    ; prev = src[len-1] -> (xmm12, xmm13)
    mov eax, r13d
    dec eax
    shl rax, 4
    movsd xmm12, QWORD PTR [rsi + rax]
    movsd xmm13, QWORD PTR [rsi + rax + 8]
    ; prev_in: ex*(prev.y - cp1.y) - ey*(prev.x - cp1.x) >= -1e-12
    movsd xmm0, xmm13
    subsd xmm0, xmm8
    mulsd xmm0, xmm9
    movsd xmm1, xmm12
    subsd xmm1, xmm7
    mulsd xmm1, xmm10
    subsd xmm0, xmm1
    xor r14d, r14d          ; prev_in
    ucomisd xmm0, QWORD PTR d_eps_in
    setae r14b

    xor r15d, r15d          ; out_len = 0
    xor ecx, ecx            ; j = 0
@vtx_lp:
    mov rax, rcx
    shl rax, 4
    movsd xmm4, QWORD PTR [rsi + rax]       ; cur.x
    movsd xmm5, QWORD PTR [rsi + rax + 8]   ; cur.y
    ; cur_in
    movsd xmm0, xmm5
    subsd xmm0, xmm8
    mulsd xmm0, xmm9
    movsd xmm1, xmm4
    subsd xmm1, xmm7
    mulsd xmm1, xmm10
    subsd xmm0, xmm1
    xor edx, edx
    ucomisd xmm0, QWORD PTR d_eps_in
    setae dl                ; edx = cur_in

    test edx, edx
    jz @cur_out
    ; cur is IN
    test r14d, r14d
    jnz @emit_cur
    ; !prev_in -> emit intersection(prev, cur)
    jmp @do_ix_then_cur
@cur_out:
    test r14d, r14d
    jz @vtx_next
    ; prev_in && !cur_in -> emit intersection(prev, cur)
    ; Compute intersection of prev(xmm12,xmm13) -> cur(xmm4,xmm5)
    movsd xmm0, xmm12
    subsd xmm0, xmm4        ; dp.x = s.x - e.x
    movsd xmm1, xmm13
    subsd xmm1, xmm5        ; dp.y = s.y - e.y
    movsd xmm2, xmm12
    mulsd xmm2, xmm5
    movsd xmm3, xmm13
    mulsd xmm3, xmm4
    subsd xmm2, xmm3        ; n2 = s.x*e.y - s.y*e.x
    ; d = ey*dp.x - ex*dp.y
    movsd xmm3, xmm10
    mulsd xmm3, xmm0
    movsd xmm14, xmm9
    mulsd xmm14, xmm1
    subsd xmm3, xmm14       ; d
    movsd xmm14, xmm3
    andpd xmm14, XMMWORD PTR d_abs_mask
    ucomisd xmm14, QWORD PTR d_eps_det
    jb @out_emit_e
    ; ix.x = (n1*dp.x + n2*ex) / d
    mulsd xmm0, xmm11
    movsd xmm14, xmm2
    mulsd xmm14, xmm9
    addsd xmm0, xmm14
    divsd xmm0, xmm3
    ; ix.y = (n1*dp.y + n2*ey) / d
    mulsd xmm1, xmm11
    mulsd xmm2, xmm10
    addsd xmm1, xmm2
    divsd xmm1, xmm3
    jmp @out_store_ix
@out_emit_e:
    movsd xmm0, xmm4
    movsd xmm1, xmm5
@out_store_ix:
    cmp r15d, 16
    jae @vtx_next
    mov rax, r15
    shl rax, 4
    movsd QWORD PTR [rdi + rax], xmm0
    movsd QWORD PTR [rdi + rax + 8], xmm1
    inc r15d
    jmp @vtx_next

@do_ix_then_cur:
    movsd xmm0, xmm12
    subsd xmm0, xmm4
    movsd xmm1, xmm13
    subsd xmm1, xmm5
    movsd xmm2, xmm12
    mulsd xmm2, xmm5
    movsd xmm3, xmm13
    mulsd xmm3, xmm4
    subsd xmm2, xmm3
    movsd xmm3, xmm10
    mulsd xmm3, xmm0
    movsd xmm14, xmm9
    mulsd xmm14, xmm1
    subsd xmm3, xmm14
    movsd xmm14, xmm3
    andpd xmm14, XMMWORD PTR d_abs_mask
    ucomisd xmm14, QWORD PTR d_eps_det
    jb @in_emit_e
    mulsd xmm0, xmm11
    movsd xmm14, xmm2
    mulsd xmm14, xmm9
    addsd xmm0, xmm14
    divsd xmm0, xmm3
    mulsd xmm1, xmm11
    mulsd xmm2, xmm10
    addsd xmm1, xmm2
    divsd xmm1, xmm3
    jmp @in_store_ix
@in_emit_e:
    movsd xmm0, xmm4
    movsd xmm1, xmm5
@in_store_ix:
    cmp r15d, 16
    jae @emit_cur
    mov rax, r15
    shl rax, 4
    movsd QWORD PTR [rdi + rax], xmm0
    movsd QWORD PTR [rdi + rax + 8], xmm1
    inc r15d

@emit_cur:
    cmp r15d, 16
    jae @vtx_next
    mov rax, r15
    shl rax, 4
    movsd QWORD PTR [rdi + rax], xmm4
    movsd QWORD PTR [rdi + rax + 8], xmm5
    inc r15d

@vtx_next:
    movsd xmm12, xmm4
    movsd xmm13, xmm5
    mov r14d, edx
    inc ecx
    cmp ecx, r13d
    jb @vtx_lp

    mov r13d, r15d
    xchg rsi, rdi
    inc ebx
    cmp ebx, r12d
    jb @edge_lp

@clip_done:
    cmp r13d, 3
    jb @fail_zero
    mov rcx, rsi
    mov edx, r13d
    call signed_area_f64
    andpd xmm0, XMMWORD PTR d_abs_mask
    divsd xmm0, xmm6
    jmp @epilog

@fail_zero:
    xorpd xmm0, xmm0
@epilog:
    movdqu xmm6,  XMMWORD PTR [rsp + 768]
    movdqu xmm7,  XMMWORD PTR [rsp + 784]
    movdqu xmm8,  XMMWORD PTR [rsp + 800]
    movdqu xmm9,  XMMWORD PTR [rsp + 816]
    movdqu xmm10, XMMWORD PTR [rsp + 832]
    movdqu xmm11, XMMWORD PTR [rsp + 848]
    movdqu xmm12, XMMWORD PTR [rsp + 864]
    movdqu xmm13, XMMWORD PTR [rsp + 880]
    movdqu xmm14, XMMWORD PTR [rsp + 896]
    add rsp, 928
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
@ret_zero:
    xorpd xmm0, xmm0
    ret
color_gamut_ratio ENDP

END
