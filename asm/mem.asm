; =============================================================================
; AssemblyDisplay - Core Zero-CRT Memory, String, Formatting & Path Primitives
; Pure x86-64 MASM (ml64.exe) - Zero C Runtime Dependency
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN GetEnvironmentVariableA:PROC
EXTERN CreateDirectoryA:PROC
EXTERN MultiByteToWideChar:PROC
EXTERN WideCharToMultiByte:PROC
EXTERN GetStdHandle:PROC
EXTERN WriteFile:PROC
EXTERN CreateFileA:PROC
EXTERN ReadFile:PROC
EXTERN CloseHandle:PROC
EXTERN GetFileSizeEx:PROC
EXTERN DeleteFileA:PROC
EXTERN FindFirstFileA:PROC
EXTERN FindNextFileA:PROC
EXTERN FindClose:PROC

CP_UTF8 EQU 65001

.const
    s_env_appdata   DB "APPDATA", 0
    s_env_userprof  DB "USERPROFILE", 0
    s_asus_sub      DB "\asusdisplay", 0
    s_cfg_sub       DB "\.config\asusdisplay", 0
    s_fallback_cfg  DB "C:\Windows\Temp\asusdisplay", 0
    s_hex_digits    DB "0123456789abcdef"
    s_hex_upper     DB "0123456789ABCDEF"

    ; 256-byte ASCII hex lookup table (0xFF = invalid)
    PUBLIC g_hex_lut
    g_hex_lut LABEL BYTE
    DB 48 DUP(0FFh)                                     ; 0..47
    DB 0, 1, 2, 3, 4, 5, 6, 7, 8, 9                     ; '0'..'9' (48..57)
    DB 7 DUP(0FFh)                                      ; 58..64
    DB 10, 11, 12, 13, 14, 15                           ; 'A'..'F' (65..70)
    DB 26 DUP(0FFh)                                     ; 71..96
    DB 10, 11, 12, 13, 14, 15                           ; 'a'..'f' (97..102)
    DB 153 DUP(0FFh)                                    ; 103..255

.data?
    ALIGN 16
    g_cfg_dir_cached    BYTE 320 DUP(?)
    g_cfg_dir_ready     DWORD ?

.code

; -----------------------------------------------------------------------------
; asm_memset(rcx=dst, edx=byte_val, r8=count) -> rax=dst
; -----------------------------------------------------------------------------
PUBLIC asm_memset
asm_memset PROC
    push rdi
    mov rdi, rcx
    mov rax, rcx
    mov rcx, r8
    test rcx, rcx
    jz @done
    mov eax, edx
    rep stosb
    mov rax, rdi
    sub rax, r8
@done:
    pop rdi
    ret
asm_memset ENDP

; -----------------------------------------------------------------------------
; asm_zero(rcx=dst, rdx=count)
; Fast qword-aligned zeroing
; -----------------------------------------------------------------------------
PUBLIC asm_zero
asm_zero PROC
    push rdi
    mov rdi, rcx
    xor eax, eax
    mov rcx, rdx
    shr rcx, 3
    rep stosq
    mov rcx, rdx
    and rcx, 7
    rep stosb
    pop rdi
    ret
asm_zero ENDP

; -----------------------------------------------------------------------------
; asm_memcpy(rcx=dst, rdx=src, r8=count) -> rax=dst
; -----------------------------------------------------------------------------
PUBLIC asm_memcpy
asm_memcpy PROC
    push rdi
    push rsi
    mov rdi, rcx
    mov rsi, rdx
    mov rax, rcx
    mov rcx, r8
    shr rcx, 3
    rep movsq
    mov rcx, r8
    and rcx, 7
    rep movsb
    pop rsi
    pop rdi
    ret
asm_memcpy ENDP

; -----------------------------------------------------------------------------
; asm_strlen(rcx=str) -> rax=len
; -----------------------------------------------------------------------------
PUBLIC asm_strlen
asm_strlen PROC
    xor eax, eax
    test rcx, rcx
    jz @done
@lp:
    cmp BYTE PTR [rcx + rax], 0
    je @done
    inc rax
    jmp @lp
@done:
    ret
asm_strlen ENDP

; -----------------------------------------------------------------------------
; asm_strcpy(rcx=dst, rdx=src, r8=max_cap) -> rax=chars_copied (excl NUL)
; -----------------------------------------------------------------------------
PUBLIC asm_strcpy
asm_strcpy PROC
    xor eax, eax
    test r8, r8
    jz @ret0
    dec r8
    test rdx, rdx
    jz @nul
@lp:
    cmp rax, r8
    jae @nul
    mov r9b, BYTE PTR [rdx + rax]
    test r9b, r9b
    jz @nul
    mov BYTE PTR [rcx + rax], r9b
    inc rax
    jmp @lp
@nul:
    mov BYTE PTR [rcx + rax], 0
@ret0:
    ret
asm_strcpy ENDP

; -----------------------------------------------------------------------------
; asm_strcat(rcx=dst, rdx=src, r8=max_cap) -> rax=new_len
; -----------------------------------------------------------------------------
PUBLIC asm_strcat
asm_strcat PROC
    push rbx
    mov rbx, rcx
    call asm_strlen
    cmp rax, r8
    jae @done
    mov r9, r8
    sub r9, rax
    lea rcx, [rbx + rax]
    push rax
    mov r8, r9
    call asm_strcpy
    pop r9
    add rax, r9
@done:
    pop rbx
    ret
asm_strcat ENDP

; -----------------------------------------------------------------------------
; asm_streq(rcx=a, rdx=b) -> eax=1 if equal else 0
; -----------------------------------------------------------------------------
PUBLIC asm_streq
asm_streq PROC
    test rcx, rcx
    jz @no
    test rdx, rdx
    jz @no
@lp:
    mov al, BYTE PTR [rcx]
    cmp al, BYTE PTR [rdx]
    jne @no
    test al, al
    jz @yes
    inc rcx
    inc rdx
    jmp @lp
@yes:
    mov eax, 1
    ret
@no:
    xor eax, eax
    ret
asm_streq ENDP

; -----------------------------------------------------------------------------
; asm_streq_ci(rcx=a, rdx=b) -> eax=1 if ASCII case-insensitive equal else 0
; -----------------------------------------------------------------------------
PUBLIC asm_streq_ci
asm_streq_ci PROC
    test rcx, rcx
    jz @no
    test rdx, rdx
    jz @no
@lp:
    movzx eax, BYTE PTR [rcx]
    movzx r8d, BYTE PTR [rdx]
    cmp al, 'A'
    jb @n1
    cmp al, 'Z'
    ja @n1
    or al, 20h
@n1:
    cmp r8b, 'A'
    jb @n2
    cmp r8b, 'Z'
    ja @n2
    or r8b, 20h
@n2:
    cmp al, r8b
    jne @no
    test al, al
    jz @yes
    inc rcx
    inc rdx
    jmp @lp
@yes:
    mov eax, 1
    ret
@no:
    xor eax, eax
    ret
asm_streq_ci ENDP

; -----------------------------------------------------------------------------
; asm_strneq_ci(rcx=a, rdx=b, r8=len) -> eax=1 if equal for len bytes else 0
; -----------------------------------------------------------------------------
PUBLIC asm_strneq_ci
asm_strneq_ci PROC
    test r8, r8
    jz @yes
@lp:
    movzx eax, BYTE PTR [rcx]
    movzx r9d, BYTE PTR [rdx]
    cmp al, 'A'
    jb @n1
    cmp al, 'Z'
    ja @n1
    or al, 20h
@n1:
    cmp r9b, 'A'
    jb @n2
    cmp r9b, 'Z'
    ja @n2
    or r9b, 20h
@n2:
    cmp al, r9b
    jne @no
    inc rcx
    inc rdx
    dec r8
    jnz @lp
@yes:
    mov eax, 1
    ret
@no:
    xor eax, eax
    ret
asm_strneq_ci ENDP

; -----------------------------------------------------------------------------
; asm_contains_ci(rcx=hay, rdx=hay_len, r8=needle, r9=needle_len) -> rax=offset or -1
; -----------------------------------------------------------------------------
PUBLIC asm_contains_ci
asm_contains_ci PROC
    test r9, r9
    jz @no
    cmp r9, rdx
    ja @no
    push rbx
    push rsi
    push rdi
    mov rsi, rcx
    mov rdi, r8
    sub rdx, r9
    ; First char lower/upper
    movzx r10d, BYTE PTR [rdi]
    cmp r10b, 'A'
    jb @fc_ok
    cmp r10b, 'Z'
    ja @fc_ok
    or r10b, 20h
@fc_ok:
    xor ebx, ebx        ; i = 0
@outer:
    cmp rbx, rdx
    ja @not_found
    movzx eax, BYTE PTR [rsi + rbx]
    cmp al, 'A'
    jb @c0
    cmp al, 'Z'
    ja @c0
    or al, 20h
@c0:
    cmp al, r10b
    jne @next_i
    ; Match remaining bytes
    lea r8, [rsi + rbx]
    mov r11, 1
@inner:
    cmp r11, r9
    jae @found
    movzx ecx, BYTE PTR [r8 + r11]
    movzx eax, BYTE PTR [rdi + r11]
    cmp cl, 'A'
    jb @i1
    cmp cl, 'Z'
    ja @i1
    or cl, 20h
@i1:
    cmp al, 'A'
    jb @i2
    cmp al, 'Z'
    ja @i2
    or al, 20h
@i2:
    cmp cl, al
    jne @next_i
    inc r11
    jmp @inner
@next_i:
    inc rbx
    jmp @outer
@found:
    mov rax, rbx
    pop rdi
    pop rsi
    pop rbx
    ret
@not_found:
    pop rdi
    pop rsi
    pop rbx
@no:
    mov rax, -1
    ret
asm_contains_ci ENDP

; -----------------------------------------------------------------------------
; asm_fnv1a_ci(rcx=str) -> eax=FNV-1a 32-bit hash (ASCII lowercased)
; -----------------------------------------------------------------------------
PUBLIC asm_fnv1a_ci
asm_fnv1a_ci PROC
    mov eax, 811C9DC5h
    test rcx, rcx
    jz @done
@lp:
    movzx edx, BYTE PTR [rcx]
    test dl, dl
    jz @done
    cmp dl, 'A'
    jb @n
    cmp dl, 'Z'
    ja @n
    or dl, 20h
@n:
    xor eax, edx
    imul eax, eax, 01000193h
    inc rcx
    jmp @lp
@done:
    ret
asm_fnv1a_ci ENDP

; -----------------------------------------------------------------------------
; asm_u32_to_str(ecx=val, rdx=buf) -> eax=len (writes NUL-terminated decimal)
; -----------------------------------------------------------------------------
PUBLIC asm_u32_to_str
asm_u32_to_str PROC
    sub rsp, 32
    mov r10, rdx        ; save dst buf
    mov eax, ecx
    lea r8, [rsp + 24]
    mov r11, r8
    mov r9d, 10
    test eax, eax
    jnz @lp
    dec r8
    mov BYTE PTR [r8], '0'
    jmp @copy
@lp:
    test eax, eax
    jz @copy
    xor edx, edx
    div r9d
    add dl, '0'
    dec r8
    mov BYTE PTR [r8], dl
    jmp @lp
@copy:
    mov rcx, r11
    sub rcx, r8         ; len
    xor eax, eax
@clp:
    cmp rax, rcx
    jae @nul
    mov dl, BYTE PTR [r8 + rax]
    mov BYTE PTR [r10 + rax], dl
    inc rax
    jmp @clp
@nul:
    mov BYTE PTR [r10 + rax], 0
    add rsp, 32
    ret
asm_u32_to_str ENDP

; -----------------------------------------------------------------------------
; asm_u16_to_hex(ecx=val, edx=digits (2 or 4), r8=buf) -> writes uppercase hex + NUL
; -----------------------------------------------------------------------------
PUBLIC asm_u16_to_hex
asm_u16_to_hex PROC
    lea r9, s_hex_upper
    mov r10d, edx
    xor eax, eax
@lp:
    dec edx
    js @done
    mov r11d, edx
    shl r11d, 2         ; shift = (digits-1-i)*4
    push rcx
    mov ecx, r11d
    mov r11d, DWORD PTR [rsp]
    shr r11d, cl
    pop rcx
    and r11d, 0Fh
    mov r11b, BYTE PTR [r9 + r11]
    mov BYTE PTR [r8 + rax], r11b
    inc eax
    jmp @lp
@done:
    mov BYTE PTR [r8 + rax], 0
    ret
asm_u16_to_hex ENDP

; -----------------------------------------------------------------------------
; asm_parse_u32(rcx=str, rdx=out_val_ptr) -> eax=1 if valid decimal/0x hex else 0
; -----------------------------------------------------------------------------
PUBLIC asm_parse_u32
asm_parse_u32 PROC
    test rcx, rcx
    jz @fail
@skip_sp:
    movzx eax, BYTE PTR [rcx]
    cmp al, ' '
    je @sp_next
    cmp al, 9
    je @sp_next
    jmp @chk
@sp_next:
    inc rcx
    jmp @skip_sp
@chk:
    test al, al
    jz @fail
    cmp al, '0'
    jne @dec
    movzx r8d, BYTE PTR [rcx + 1]
    cmp r8b, 'x'
    je @hex
    cmp r8b, 'X'
    je @hex
@dec:
    xor r9d, r9d
    xor r10d, r10d
@dec_lp:
    movzx eax, BYTE PTR [rcx]
    sub al, '0'
    cmp al, 9
    ja @dec_end
    imul r9d, r9d, 10
    movzx eax, al
    add r9d, eax
    inc r10d
    inc rcx
    jmp @dec_lp
@dec_end:
    test r10d, r10d
    jz @fail
    mov DWORD PTR [rdx], r9d
    mov eax, 1
    ret
@hex:
    add rcx, 2
    xor r9d, r9d
    xor r10d, r10d
    lea r11, g_hex_lut
@hex_lp:
    movzx eax, BYTE PTR [rcx]
    movzx eax, BYTE PTR [r11 + rax]
    cmp al, 0FFh
    je @hex_end
    shl r9d, 4
    or r9d, eax
    inc r10d
    inc rcx
    jmp @hex_lp
@hex_end:
    test r10d, r10d
    jz @fail
    mov DWORD PTR [rdx], r9d
    mov eax, 1
    ret
@fail:
    xor eax, eax
    ret
asm_parse_u32 ENDP

; -----------------------------------------------------------------------------
; asm_utf8_to_wide(rcx=utf8_ptr, edx=utf8_len_or_neg1, r8=wbuf, r9d=wcap) -> eax=wchars (excl NUL)
; Fast ASCII path + full MultiByteToWideChar fallback for non-ASCII UTF-8 (i18n!)
; -----------------------------------------------------------------------------
PUBLIC asm_utf8_to_wide
asm_utf8_to_wide PROC
    test rcx, rcx
    jz @empty
    test r9d, r9d
    jz @empty
    ; Fast pure-ASCII scan if edx == -1
    cmp edx, -1
    jne @slow
    xor eax, eax
    mov r10d, r9d
    dec r10d
@fast_lp:
    cmp eax, r10d
    jae @fast_end
    movzx r11d, BYTE PTR [rcx + rax]
    test r11b, r11b
    jz @fast_end
    test r11b, 80h
    jnz @slow
    mov WORD PTR [r8 + rax * 2], r11w
    inc eax
    jmp @fast_lp
@fast_end:
    mov WORD PTR [r8 + rax * 2], 0
    ret
@slow:
    sub rsp, 56
    ; MultiByteToWideChar(CP_UTF8, 0, src, srcLen, dst, dstCap)
    mov DWORD PTR [rsp + 40], r9d
    mov QWORD PTR [rsp + 32], r8
    mov r9d, edx
    mov r8, rcx
    xor edx, edx
    mov ecx, CP_UTF8
    call MultiByteToWideChar
    test eax, eax
    jz @slow_fail
    ; If input was NUL-terminated (-1), eax includes NUL; subtract 1
    dec eax
    add rsp, 56
    ret
@slow_fail:
    add rsp, 56
@empty:
    test r8, r8
    jz @r0
    mov WORD PTR [r8], 0
@r0:
    xor eax, eax
    ret
asm_utf8_to_wide ENDP

; -----------------------------------------------------------------------------
; asm_wide_to_utf8(rcx=wptr, rdx=dst, r8d=cap) -> eax=bytes_written (excl NUL)
; -----------------------------------------------------------------------------
PUBLIC asm_wide_to_utf8
asm_wide_to_utf8 PROC
    sub rsp, 72
    mov QWORD PTR [rsp + 56], 0
    mov QWORD PTR [rsp + 48], 0
    mov DWORD PTR [rsp + 40], r8d
    mov QWORD PTR [rsp + 32], rdx
    mov r9d, -1
    mov r8, rcx
    xor edx, edx
    mov ecx, CP_UTF8
    call WideCharToMultiByte
    test eax, eax
    jz @z
    dec eax
@z:
    add rsp, 72
    ret
asm_wide_to_utf8 ENDP

; -----------------------------------------------------------------------------
; asm_config_dir(rcx=out_buf, rdx=cap) -> rax=ptr to cached config dir string
; Cached %APPDATA%\asusdisplay (zero alloc, matches Rust platform::config_dir!)
; -----------------------------------------------------------------------------
PUBLIC asm_config_dir
asm_config_dir PROC
    push rbx
    push rsi
    sub rsp, 40
    mov rbx, rcx
    mov rsi, rdx
    cmp DWORD PTR g_cfg_dir_ready, 0
    jne @copy_out
    lea rcx, s_env_appdata
    lea rdx, g_cfg_dir_cached
    mov r8d, 260
    call GetEnvironmentVariableA
    test eax, eax
    jz @try_prof
    lea rcx, g_cfg_dir_cached
    lea rdx, s_asus_sub
    mov r8d, 310
    call asm_strcat
    jmp @mkdir
@try_prof:
    lea rcx, s_env_userprof
    lea rdx, g_cfg_dir_cached
    mov r8d, 260
    call GetEnvironmentVariableA
    test eax, eax
    jz @use_fb
    lea rcx, g_cfg_dir_cached
    lea rdx, s_cfg_sub
    mov r8d, 310
    call asm_strcat
    jmp @mkdir
@use_fb:
    lea rcx, g_cfg_dir_cached
    lea rdx, s_fallback_cfg
    mov r8d, 310
    call asm_strcpy
@mkdir:
    lea rcx, g_cfg_dir_cached
    xor edx, edx
    call CreateDirectoryA
    mov DWORD PTR g_cfg_dir_ready, 1
@copy_out:
    test rbx, rbx
    jz @ret_cached
    mov rcx, rbx
    lea rdx, g_cfg_dir_cached
    mov r8, rsi
    call asm_strcpy
    mov rax, rbx
    jmp @done
@ret_cached:
    lea rax, g_cfg_dir_cached
@done:
    add rsp, 40
    pop rsi
    pop rbx
    ret
asm_config_dir ENDP

; -----------------------------------------------------------------------------
; asm_print_stdout(rcx=str, rdx=len_or_0_for_strlen)
; -----------------------------------------------------------------------------
PUBLIC asm_print_stdout
asm_print_stdout PROC
    push rbx
    push rsi
    sub rsp, 56
    mov rbx, rcx
    mov rsi, rdx
    test rsi, rsi
    jnz @have_len
    call asm_strlen
    mov rsi, rax
@have_len:
    test rsi, rsi
    jz @done
    mov ecx, STD_OUTPUT_HANDLE
    call GetStdHandle
    mov rcx, rax
    mov rdx, rbx
    mov r8d, esi
    lea r9, [rsp + 40]
    mov QWORD PTR [rsp + 32], 0
    call WriteFile
@done:
    add rsp, 56
    pop rsi
    pop rbx
    ret
asm_print_stdout ENDP

; -----------------------------------------------------------------------------
; asm_read_file_all(rcx=path, rdx=buf, r8d=max_bytes) -> eax=bytes_read or -1
; -----------------------------------------------------------------------------
PUBLIC asm_read_file_all
asm_read_file_all PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 64
    mov rsi, rdx
    mov edi, r8d
    mov edx, GENERIC_READ
    mov r8d, FILE_SHARE_READ
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], OPEN_EXISTING
    mov DWORD PTR [rsp + 40], FILE_ATTRIBUTE_NORM
    mov QWORD PTR [rsp + 48], 0
    call CreateFileA
    cmp rax, INVALID_HANDLE_VAL
    je @fail
    mov rbx, rax
    mov rcx, rbx
    mov rdx, rsi
    mov r8d, edi
    dec r8d
    lea r9, [rsp + 56]
    mov QWORD PTR [rsp + 32], 0
    call ReadFile
    test eax, eax
    jz @close_fail
    mov edi, DWORD PTR [rsp + 56]
    mov BYTE PTR [rsi + rdi], 0
    mov rcx, rbx
    call CloseHandle
    mov eax, edi
    add rsp, 64
    pop rdi
    pop rsi
    pop rbx
    ret
@close_fail:
    mov rcx, rbx
    call CloseHandle
@fail:
    mov eax, -1
    add rsp, 64
    pop rdi
    pop rsi
    pop rbx
    ret
asm_read_file_all ENDP

; -----------------------------------------------------------------------------
; asm_write_file_all(rcx=path, rdx=data, r8d=len) -> eax=1 if ok else 0
; -----------------------------------------------------------------------------
PUBLIC asm_write_file_all
asm_write_file_all PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 64
    mov rsi, rdx
    mov edi, r8d
    mov edx, GENERIC_WRITE
    xor r8d, r8d
    xor r9d, r9d
    mov DWORD PTR [rsp + 32], CREATE_ALWAYS
    mov DWORD PTR [rsp + 40], FILE_ATTRIBUTE_NORM
    mov QWORD PTR [rsp + 48], 0
    call CreateFileA
    cmp rax, INVALID_HANDLE_VAL
    je @fail
    mov rbx, rax
    mov rcx, rbx
    mov rdx, rsi
    mov r8d, edi
    lea r9, [rsp + 56]
    mov QWORD PTR [rsp + 32], 0
    call WriteFile
    mov esi, eax
    mov rcx, rbx
    call CloseHandle
    mov eax, esi
    add rsp, 64
    pop rdi
    pop rsi
    pop rbx
    ret
@fail:
    xor eax, eax
    add rsp, 64
    pop rdi
    pop rsi
    pop rbx
    ret
asm_write_file_all ENDP

END
