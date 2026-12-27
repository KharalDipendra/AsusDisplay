; =============================================================================
; AssemblyDisplay - Zero-CRT Command-Line Utility (asusdisplay.exe)
; Pure x86-64 MASM - Supports list, status, features, get, set, caps, os, --json, -V, -h
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN ExitProcess:PROC
EXTERN GetCommandLineA:PROC

EXTERN g_monitors:BYTE
EXTERN g_monitor_count:DWORD
EXTERN g_os_sys_light:BYTE
EXTERN g_os_app_light:BYTE
EXTERN g_os_taskbar_hide:BYTE

EXTERN ddc_discover:PROC
EXTERN ddc_load_monitor:PROC
EXTERN ddc_get_vcp:PROC
EXTERN ddc_set_vcp:PROC
EXTERN ddc_close_all:PROC
EXTERN ddc_init_timer:PROC
EXTERN monitor_feature_lookup:PROC
EXTERN asm_strlen:PROC
EXTERN asm_strcpy:PROC
EXTERN asm_strcat:PROC
EXTERN asm_streq_ci:PROC
EXTERN asm_u32_to_str:PROC
EXTERN asm_u16_to_hex:PROC
EXTERN asm_parse_u32:PROC
EXTERN asm_print_stdout:PROC

.const
    s_version   DB "asusdisplay 1.2.1 (x86-64 Assembly)", 13, 10, 0
    s_help      DB "AsusDisplay 1.2.1 (Pure x86-64 MASM Assembly)", 13, 10
                DB 13, 10
                DB "Usage: asusdisplay [OPTIONS] <COMMAND>", 13, 10
                DB 13, 10
                DB "Commands:", 13, 10
                DB "  list                 List connected DDC/CI monitors", 13, 10
                DB "  status               Show every supported setting and value", 13, 10
                DB "  features             List supported feature keys and VCP codes", 13, 10
                DB "  get <feature>        Read a setting", 13, 10
                DB "  set <feature> <val>  Change a setting", 13, 10
                DB "  caps                 Print monitor capabilities string", 13, 10
                DB "  os                   Show OS displays, HDR, rotation, theme", 13, 10
                DB 13, 10
                DB "Options:", 13, 10
                DB "  -d, --display <IDX>  Monitor index (default 0)", 13, 10
                DB "  --json               Output JSON", 13, 10
                DB "  --no-cache           Re-read capabilities over DDC/CI", 13, 10
                DB "  -V, --version        Print version", 13, 10
                DB "  -h, --help           Print help", 13, 10, 0

    s_cmd_list  DB "list", 0
    s_cmd_stat  DB "status", 0
    s_cmd_feat  DB "features", 0
    s_cmd_get   DB "get", 0
    s_cmd_set   DB "set", 0
    s_cmd_caps  DB "caps", 0
    s_cmd_os    DB "os", 0
    s_opt_v1    DB "-V", 0
    s_opt_v2    DB "--version", 0
    s_opt_h1    DB "-h", 0
    s_opt_h2    DB "--help", 0
    s_opt_json  DB "--json", 0
    s_opt_nc    DB "--no-cache", 0
    s_opt_d1    DB "-d", 0
    s_opt_d2    DB "--display", 0

    s_colon_sp  DB ": ", 0
    s_space     DB " ", 0
    s_serial    DB "  serial ", 0
    s_nl        DB 13, 10, 0
    s_0x        DB "0x", 0
    s_eq        DB "  ", 0
    s_err_nomon DB "error: no DDC/CI monitors found", 13, 10, 0
    s_err_unkf  DB "error: unknown feature", 13, 10, 0
    s_err_write DB "error: failed to write feature", 13, 10, 0
    s_json_open DB "[", 13, 10, 0
    s_json_cls  DB "]", 13, 10, 0
    s_json_sep  DB ",", 13, 10, 0
    s_j_mon1    DB '  {"index":', 0
    s_j_mon2    DB ',"model":"', 0
    s_j_mon3    DB '","id":"', 0
    s_j_mon4    DB '","serial":"', 0
    s_j_mon5    DB '"}', 0
    s_os_hdr    DB "OS Displays:", 13, 10, 0
    s_x         DB "x", 0
    s_at        DB "@", 0
    s_hz        DB "Hz hdr=", 0
    s_on        DB "on", 0
    s_off       DB "off", 0

.data?
    g_argv_ptrs QWORD 16 DUP(?)
    g_argc      DWORD ?
    g_cmd_buf   BYTE  512 DUP(?)
    g_out_line  BYTE  512 DUP(?)
    g_opt_disp  DWORD ?
    g_opt_json  DWORD ?
    g_opt_nc    DWORD ?

.code

; Tokenize Windows command line into g_argv_ptrs[] / g_argc
parse_args PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 32
    call GetCommandLineA
    lea rcx, g_cmd_buf
    mov rdx, rax
    mov r8d, 511
    call asm_strcpy

    lea rsi, g_cmd_buf
    xor ebx, ebx        ; argc = 0
@lp:
    cmp ebx, 16
    jae @done
@skip:
    mov al, BYTE PTR [rsi]
    test al, al
    jz @done
    cmp al, ' '
    je @sp
    cmp al, 9
    je @sp
    jmp @tok
@sp:
    inc rsi
    jmp @skip
@tok:
    cmp al, '"'
    je @quoted
    lea rdx, g_argv_ptrs
    mov QWORD PTR [rdx + rbx * 8], rsi
    inc ebx
@unq:
    mov al, BYTE PTR [rsi]
    test al, al
    jz @done
    cmp al, ' '
    je @end_t
    cmp al, 9
    je @end_t
    inc rsi
    jmp @unq
@quoted:
    inc rsi
    lea rdx, g_argv_ptrs
    mov QWORD PTR [rdx + rbx * 8], rsi
    inc ebx
@qlp:
    mov al, BYTE PTR [rsi]
    test al, al
    jz @done
    cmp al, '"'
    je @end_t
    inc rsi
    jmp @qlp
@end_t:
    mov BYTE PTR [rsi], 0
    inc rsi
    jmp @lp
@done:
    mov DWORD PTR g_argc, ebx
    add rsp, 32
    pop rdi
    pop rsi
    pop rbx
    ret
parse_args ENDP

PUBLIC mainCRTStartup
mainCRTStartup PROC
    sub rsp, 72
    call ddc_init_timer
    call parse_args

    ; Parse flags and collect positional args [pos0, pos1, pos2] at [rsp+32, 40, 48]
    mov QWORD PTR [rsp + 32], 0
    mov QWORD PTR [rsp + 40], 0
    mov QWORD PTR [rsp + 48], 0
    xor r12d, r12d      ; pos_cnt = 0
    mov ebx, 1          ; i = 1 (skip exe name)
@arg_lp:
    cmp ebx, DWORD PTR g_argc
    jae @arg_done
    lea rax, g_argv_ptrs
    mov rsi, QWORD PTR [rax + rbx * 8]

    mov rcx, rsi
    lea rdx, s_opt_v1
    call asm_streq_ci
    test eax, eax
    jnz @do_ver
    mov rcx, rsi
    lea rdx, s_opt_v2
    call asm_streq_ci
    test eax, eax
    jnz @do_ver

    mov rcx, rsi
    lea rdx, s_opt_h1
    call asm_streq_ci
    test eax, eax
    jnz @do_help
    mov rcx, rsi
    lea rdx, s_opt_h2
    call asm_streq_ci
    test eax, eax
    jnz @do_help

    mov rcx, rsi
    lea rdx, s_opt_json
    call asm_streq_ci
    test eax, eax
    jz @chk_nc
    mov DWORD PTR g_opt_json, 1
    jmp @arg_nxt
@chk_nc:
    mov rcx, rsi
    lea rdx, s_opt_nc
    call asm_streq_ci
    test eax, eax
    jz @chk_d
    mov DWORD PTR g_opt_nc, 1
    jmp @arg_nxt
@chk_d:
    mov rcx, rsi
    lea rdx, s_opt_d1
    call asm_streq_ci
    test eax, eax
    jnz @take_d
    mov rcx, rsi
    lea rdx, s_opt_d2
    call asm_streq_ci
    test eax, eax
    jz @pos_arg
@take_d:
    inc ebx
    cmp ebx, DWORD PTR g_argc
    jae @arg_done
    lea rax, g_argv_ptrs
    mov rcx, QWORD PTR [rax + rbx * 8]
    lea rdx, g_opt_disp
    call asm_parse_u32
    jmp @arg_nxt
@pos_arg:
    cmp r12d, 3
    jae @arg_nxt
    mov QWORD PTR [rsp + 32 + r12 * 8], rsi
    inc r12d
@arg_nxt:
    inc ebx
    jmp @arg_lp

@do_ver:
    lea rcx, s_version
    xor edx, edx
    call asm_print_stdout
    xor ecx, ecx
    call ExitProcess

@do_help:
    lea rcx, s_help
    xor edx, edx
    call asm_print_stdout
    xor ecx, ecx
    call ExitProcess

@arg_done:
    mov rdi, QWORD PTR [rsp + 32] ; command
    test rdi, rdi
    jz @do_help

    ; Discover monitors
    call ddc_discover
    test eax, eax
    jnz @have_mons
    lea rcx, s_err_nomon
    xor edx, edx
    call asm_print_stdout
    mov ecx, 1
    call ExitProcess

@have_mons:
    mov rcx, rdi
    lea rdx, s_cmd_list
    call asm_streq_ci
    test eax, eax
    jnz @cmd_list

    mov rcx, rdi
    lea rdx, s_cmd_os
    call asm_streq_ci
    test eax, eax
    jnz @cmd_os

    ; Validate display index
    mov ebx, DWORD PTR g_opt_disp
    cmp ebx, DWORD PTR g_monitor_count
    jb @disp_ok
    xor ebx, ebx
@disp_ok:
    mov ecx, ebx
    mov edx, DWORD PTR g_opt_nc
    call ddc_load_monitor

    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea r13, g_monitors
    add r13, rax        ; r13 = active MONITOR_REC*

    mov rcx, rdi
    lea rdx, s_cmd_stat
    call asm_streq_ci
    test eax, eax
    jnz @cmd_status

    mov rcx, rdi
    lea rdx, s_cmd_feat
    call asm_streq_ci
    test eax, eax
    jnz @cmd_features

    mov rcx, rdi
    lea rdx, s_cmd_get
    call asm_streq_ci
    test eax, eax
    jnz @cmd_get

    mov rcx, rdi
    lea rdx, s_cmd_set
    call asm_streq_ci
    test eax, eax
    jnz @cmd_set

    mov rcx, rdi
    lea rdx, s_cmd_caps
    call asm_streq_ci
    test eax, eax
    jnz @cmd_caps

    jmp @do_help

@cmd_list:
    cmp DWORD PTR g_opt_json, 0
    je @list_txt
    lea rcx, s_json_open
    xor edx, edx
    call asm_print_stdout
    xor ebx, ebx
@lj_lp:
    cmp ebx, DWORD PTR g_monitor_count
    jae @lj_end
    test ebx, ebx
    jz @lj_ns
    lea rcx, s_json_sep
    xor edx, edx
    call asm_print_stdout
@lj_ns:
    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea r13, g_monitors
    add r13, rax
    lea rcx, g_out_line
    lea rdx, s_j_mon1
    mov r8d, 500
    call asm_strcpy
    lea rcx, g_out_line
    call asm_strlen
    mov ecx, ebx
    lea rdx, g_out_line
    add rdx, rax
    call asm_u32_to_str
    lea rcx, g_out_line
    lea rdx, s_j_mon2
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, [r13 + MONITOR_REC.mon_model]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_j_mon3
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, [r13 + MONITOR_REC.mon_id]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_j_mon4
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, [r13 + MONITOR_REC.mon_serial]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_j_mon5
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    xor edx, edx
    call asm_print_stdout
    inc ebx
    jmp @lj_lp
@lj_end:
    lea rcx, s_nl
    xor edx, edx
    call asm_print_stdout
    lea rcx, s_json_cls
    xor edx, edx
    call asm_print_stdout
    jmp @exit_ok

@list_txt:
    xor ebx, ebx
@lt_lp:
    cmp ebx, DWORD PTR g_monitor_count
    jae @exit_ok
    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea r13, g_monitors
    add r13, rax
    mov ecx, ebx
    lea rdx, g_out_line
    call asm_u32_to_str
    lea rcx, g_out_line
    lea rdx, s_colon_sp
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, [r13 + MONITOR_REC.mon_model]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_eq
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, [r13 + MONITOR_REC.mon_id]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_serial
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, [r13 + MONITOR_REC.mon_serial]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_nl
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    xor edx, edx
    call asm_print_stdout
    inc ebx
    jmp @lt_lp

@cmd_os:
    lea rcx, s_os_hdr
    xor edx, edx
    call asm_print_stdout
    xor ebx, ebx
@os_lp:
    cmp ebx, DWORD PTR g_monitor_count
    jae @exit_ok
    mov rax, rbx
    imul rax, rax, SIZEOF MONITOR_REC
    lea r13, g_monitors
    add r13, rax
    mov ecx, ebx
    lea rdx, g_out_line
    call asm_u32_to_str
    lea rcx, g_out_line
    lea rdx, s_colon_sp
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, [r13 + MONITOR_REC.mon_model]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_space
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    call asm_strlen
    mov ecx, DWORD PTR [r13 + MONITOR_REC.mon_os_w]
    lea rdx, g_out_line
    add rdx, rax
    call asm_u32_to_str
    lea rcx, g_out_line
    lea rdx, s_x
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    call asm_strlen
    mov ecx, DWORD PTR [r13 + MONITOR_REC.mon_os_h]
    lea rdx, g_out_line
    add rdx, rax
    call asm_u32_to_str
    lea rcx, g_out_line
    lea rdx, s_at
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    call asm_strlen
    mov ecx, DWORD PTR [r13 + MONITOR_REC.mon_os_hz]
    lea rdx, g_out_line
    add rdx, rax
    call asm_u32_to_str
    lea rcx, g_out_line
    lea rdx, s_hz
    mov r8d, 500
    call asm_strcat
    lea rdx, s_off
    cmp BYTE PTR [r13 + MONITOR_REC.mon_os_hdr_on], 0
    je @oh_s
    lea rdx, s_on
@oh_s:
    lea rcx, g_out_line
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_nl
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    xor edx, edx
    call asm_print_stdout
    inc ebx
    jmp @os_lp

@cmd_status:
    xor ebx, ebx
@st_lp:
    cmp ebx, DWORD PTR [r13 + MONITOR_REC.mon_feat_cnt]
    jae @exit_ok
    mov rax, rbx
    shl rax, 7
    lea rsi, [r13 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [rsi + LIVE_FEAT.lf_supported], 0
    je @st_nxt
    mov r14, QWORD PTR [rsi + LIVE_FEAT.lf_def]
    lea rcx, g_out_line
    mov rdx, QWORD PTR [r14 + FEATURE_DEF.fdef_key]
    mov r8d, 500
    call asm_strcpy
    lea rcx, g_out_line
    lea rdx, s_eq
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, [rsi + LIVE_FEAT.lf_text]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_nl
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    xor edx, edx
    call asm_print_stdout
@st_nxt:
    inc ebx
    jmp @st_lp

@cmd_features:
    xor ebx, ebx
@ft_lp:
    cmp ebx, DWORD PTR [r13 + MONITOR_REC.mon_feat_cnt]
    jae @exit_ok
    mov rax, rbx
    shl rax, 7
    lea rsi, [r13 + MONITOR_REC.mon_feats + rax]
    cmp BYTE PTR [rsi + LIVE_FEAT.lf_supported], 0
    je @ft_nxt
    mov r14, QWORD PTR [rsi + LIVE_FEAT.lf_def]
    lea rcx, g_out_line
    mov rdx, QWORD PTR [r14 + FEATURE_DEF.fdef_key]
    mov r8d, 500
    call asm_strcpy
    lea rcx, g_out_line
    lea rdx, s_eq
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_0x
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    call asm_strlen
    movzx ecx, BYTE PTR [r14 + FEATURE_DEF.fdef_code]
    mov edx, 2
    lea r8, g_out_line
    add r8, rax
    call asm_u16_to_hex
    lea rcx, g_out_line
    lea rdx, s_eq
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    mov rdx, QWORD PTR [r14 + FEATURE_DEF.fdef_label]
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    lea rdx, s_nl
    mov r8d, 500
    call asm_strcat
    lea rcx, g_out_line
    xor edx, edx
    call asm_print_stdout
@ft_nxt:
    inc ebx
    jmp @ft_lp

@cmd_get:
    mov rdx, QWORD PTR [rsp + 40]
    test rdx, rdx
    jz @err_feat
    mov rcx, r13
    call monitor_feature_lookup
    test rax, rax
    jz @err_feat
    lea rcx, [rax + LIVE_FEAT.lf_text]
    xor edx, edx
    call asm_print_stdout
    lea rcx, s_nl
    xor edx, edx
    call asm_print_stdout
    jmp @exit_ok

@cmd_set:
    mov rdx, QWORD PTR [rsp + 40]
    test rdx, rdx
    jz @err_feat
    mov rcx, r13
    call monitor_feature_lookup
    test rax, rax
    jz @err_feat
    mov rsi, rax
    mov r14, QWORD PTR [rsi + LIVE_FEAT.lf_def]
    mov rcx, QWORD PTR [rsp + 48]
    test rcx, rcx
    jz @err_feat
    lea rdx, [rsp + 56]
    call asm_parse_u32
    test eax, eax
    jz @err_feat
    mov rcx, r13
    movzx edx, BYTE PTR [r14 + FEATURE_DEF.fdef_code]
    mov r8d, DWORD PTR [rsp + 56]
    call ddc_set_vcp
    test eax, eax
    jnz @exit_ok
    lea rcx, s_err_write
    xor edx, edx
    call asm_print_stdout
    jmp @exit_err

@cmd_caps:
    lea rcx, [r13 + MONITOR_REC.mon_caps + CAPS_DATA.caps_raw]
    xor edx, edx
    call asm_print_stdout
    lea rcx, s_nl
    xor edx, edx
    call asm_print_stdout
    jmp @exit_ok

@err_feat:
    lea rcx, s_err_unkf
    xor edx, edx
    call asm_print_stdout
@exit_err:
    call ddc_close_all
    mov ecx, 1
    call ExitProcess

@exit_ok:
    call ddc_close_all
    xor ecx, ecx
    call ExitProcess
mainCRTStartup ENDP

END
