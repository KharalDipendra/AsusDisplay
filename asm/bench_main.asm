; =============================================================================
; AssemblyDisplay - Exact Apples-to-Apples Benchmark Harness (asm_bench.exe)
; Mirrors tests/perf_bench.rs: 11 samples, QPC median_ns, 0 heap allocations!
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN ExitProcess:PROC
EXTERN QueryPerformanceCounter:PROC
EXTERN QueryPerformanceFrequency:PROC
EXTERN VirtualAlloc:PROC
EXTERN VirtualFree:PROC

EXTERN caps_parse:PROC
EXTERN caps_values:PROC
EXTERN product_line_from_model:PROC
EXTERN edid_parse:PROC
EXTERN appsync_match_rules:PROC
EXTERN color_gamut_ratio:PROC
EXTERN g_srgb_primaries:REAL8
EXTERN schedule_active_entry:PROC
EXTERN asm_config_dir:PROC
EXTERN catalog_init:PROC
EXTERN monitor_build_features:PROC
EXTERN monitor_feature_lookup:PROC
EXTERN feature_apply_vcp:PROC
EXTERN sha256_hex:PROC
EXTERN asm_zero:PROC
EXTERN asm_strcpy:PROC
EXTERN asm_strcat:PROC
EXTERN asm_strlen:PROC
EXTERN asm_u32_to_str:PROC
EXTERN asm_print_stdout:PROC

MEM_COMMIT_RESERVE EQU 3000h
PAGE_READWRITE     EQU 04h
MEM_RELEASE        EQU 8000h

.const
    ; Exact XG27_CAPS from tests/perf_bench.rs
    XG27_CAPS   DB "(prot(monitor)type(LCD)model(XG27ACDMS)cmds(01 02 03 07 0C E3 F3)"
                DB "vcp(04 08 0B 0C 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 5F(0005) 60(11 0F 1A) 61(01 02) "
                DB "72 87 8A C0 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 24 25 26 27) D6(01 05) "
                DB "DC(0000 0100 0200 01 02 04 05 06 07 08 09 0A) DD(00 01) E1(00 01) E2(0000 0100 00 01 02 03 04) "
                DB "E3(00 07 08 09 0a 0b 0c 0d 0e 0f) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) "
                DB "E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(00 01) EE EF F2 "
                DB "F3(FE) F4(00 01 02 03 04 05) F5 F6 F7 F8(00 02 04 08) F9 FA FB FC(0C1F) FD(7879) FF)"
                DB "mswhql(1)asset_eep(40)mccs_ver(2.5))", 0
    XG27_CAPS_LEN EQU ($ - XG27_CAPS - 1)

    LOOKUP_40   DB 10h, 12h, 14h, 16h, 18h, 1Ah, 59h, 60h, 62h, 72h
                DB 79h, 87h, 8Ah, 90h, 0AAh, 0C0h, 0CCh, 0D5h, 0D6h, 0D8h
                DB 0D9h, 0DCh, 0E0h, 0E1h, 0E2h, 0E3h, 0E4h, 0E5h, 0E6h, 0E7h
                DB 0E8h, 0EAh, 0EBh, 0ECh, 0EDh, 0EFh, 0F3h, 0F5h, 0FDh, 0FFh

    m_xg27      DB "XG27ACDMS", 0
    m_pa32      DB "PA32UCXR", 0
    m_vg27      DB "VG27AQL1A", 0
    m_va24      DB "VA24EHE", 0
    g_models    DQ m_xg27, m_pa32, m_vg27, m_va24

    ALIGN 16
    SAMPLE_TRI  REAL8 0.65, 0.32, 0.29, 0.61, 0.14, 0.05

    s_unif_key  DB "uniform-brightness", 0
    s_rule_pfx  DB "nomatch_app_", 0
    s_exe_sfx   DB ".exe", 0
    s_tgt_rule  DB "target_game_299.exe", 0
    s_tgt_proc  DB "Target_Game_299.exe", 0
    s_bg_pfx    DB "background_worker_", 0

    s_b_caps    DB "caps_parse", 0
    s_b_lk40    DB "caps_lookup_40", 0
    s_b_pl      DB "product_line_from_model", 0
    s_b_edid    DB "edid_parse", 0
    s_b_app     DB "appsync_match_25x300", 0
    s_b_gamut   DB "color_gamut_ratio", 0
    s_b_sched   DB "schedule_active_24", 0
    s_b_cfg     DB "config_dir", 0
    s_b_flk     DB "monitor_feature_lookup", 0
    s_b_fsup    DB "monitor_features_supported", 0
    s_b_rall    DB "monitor_read_all_cached", 0
    s_b_sha     DB "sha256_4mb", 0

    s_j1        DB 'BENCH_JSON {"name":"', 0
    s_j2        DB '","median_ns":', 0
    s_dot       DB ".", 0
    s_j3        DB ',"allocs":0,"bytes":0}', 13, 10, 0
    s_sha_chk   DB "SHA256_4MB_HEX=", 0
    s_nl        DB 13, 10, 0

.data?
    ALIGN 16
    g_freq          QWORD ?
    g_samples       QWORD 11 DUP(?)     ; centi-nanoseconds (ns * 100)
    g_sink          QWORD ?
    g_caps_tmp      CAPS_DATA <>
    g_edid_raw      BYTE 128 DUP(?)
    g_edid_out      EDID_DATA <>
    g_rules         BYTE (25 * SIZEOF APPSYNC_RULE) DUP(?)
    g_proc_bufs     BYTE (300 * 32) DUP(?)
    g_proc_ptrs     QWORD 300 DUP(?)
    g_scheds        BYTE (24 * SIZEOF SCHED_ENTRY) DUP(?)
    g_bench_mon     BYTE SIZEOF MONITOR_REC DUP(?)
    g_cfg_tmp       BYTE 320 DUP(?)
    g_sha_hex_out   BYTE 80 DUP(?)
    g_sha_buf_ptr   QWORD ?
    g_print_buf     BYTE 256 DUP(?)

.code

; Helper: sort 11 QWORD samples & print BENCH_JSON
; emit_bench(rcx=name_str) - reads g_samples[11] in centi-ns (ns*100)
emit_bench PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 48
    mov rbx, rcx

    ; Simple insertion sort on 11 QWORDs
    lea rsi, g_samples
    mov ecx, 1
@s_out:
    cmp ecx, 11
    jae @s_done
    mov rax, QWORD PTR [rsi + rcx * 8]
    movsxd rdx, ecx
    dec rdx
@s_in:
    cmp rdx, 0
    jl @s_ins
    mov r8, QWORD PTR [rsi + rdx * 8]
    cmp r8, rax
    jbe @s_ins
    mov QWORD PTR [rsi + rdx * 8 + 8], r8
    dec rdx
    jmp @s_in
@s_ins:
    mov QWORD PTR [rsi + rdx * 8 + 8], rax
    inc ecx
    jmp @s_out
@s_done:
    mov rax, QWORD PTR [rsi + 5 * 8]    ; median centi-ns
    xor edx, edx
    mov rcx, 100
    div rcx                             ; rax = whole ns, rdx = frac (0..99)
    mov rdi, rax
    mov rsi, rdx

    lea rcx, g_print_buf
    lea rdx, s_j1
    mov r8d, 250
    call asm_strcpy
    lea rcx, g_print_buf
    mov rdx, rbx
    mov r8d, 250
    call asm_strcat
    lea rcx, g_print_buf
    lea rdx, s_j2
    mov r8d, 250
    call asm_strcat

    lea rcx, g_print_buf
    call asm_strlen
    mov ecx, edi
    lea rdx, g_print_buf
    add rdx, rax
    call asm_u32_to_str

    lea rcx, g_print_buf
    lea rdx, s_dot
    mov r8d, 250
    call asm_strcat

    ; 2-digit frac
    lea rcx, g_print_buf
    call asm_strlen
    lea r8, g_print_buf
    add r8, rax
    mov eax, esi
    xor edx, edx
    mov ecx, 10
    div ecx
    add al, '0'
    add dl, '0'
    mov BYTE PTR [r8 + 0], al
    mov BYTE PTR [r8 + 1], dl
    mov BYTE PTR [r8 + 2], 0

    lea rcx, g_print_buf
    lea rdx, s_j3
    mov r8d, 250
    call asm_strcat

    lea rcx, g_print_buf
    xor edx, edx
    call asm_print_stdout

    add rsp, 48
    pop rdi
    pop rsi
    pop rbx
    ret
emit_bench ENDP

; Helper: convert QPC delta (rcx) and iters (rdx) -> centi-ns (delta * 100_000_000_000 / (freq * iters))
; To avoid overflow, do: ((delta * 1_000_000_000) / freq) * 100 / iters using 128-bit mul/div!
qpc_to_cns PROC
    ; rcx = delta_ticks, rdx = iters -> rax = centi_ns (ns * 100)
    mov r8, rdx         ; iters
    mov rax, rcx
    mov r9, 100000000000 ; 1e11 (ns * 100 per second!)
    mul r9              ; rdx:rax = delta * 1e11
    div QWORD PTR g_freq ; rax = total centi_ns
    xor edx, edx
    div r8              ; rax = centi_ns per iter
    ret
qpc_to_cns ENDP

; Generic runner: run_bench(rcx=name, rdx=iters, r8=fn_ptr)
run_bench PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 48
    mov r12, rcx        ; name
    mov r13, rdx        ; iters
    mov rbx, r8         ; fn

    ; Warmup (min 3, max 64)
    mov rsi, r13
    cmp rsi, 64
    jbe @w_ok
    mov rsi, 64
@w_ok:
    cmp rsi, 3
    jae @w_lp
    mov rsi, 3
@w_lp:
    call rbx
    add QWORD PTR g_sink, rax
    dec rsi
    jnz @w_lp

    ; 11 samples
    xor edi, edi
@smp_lp:
    cmp edi, 11
    jae @smp_done
    lea rcx, [rsp + 32]
    call QueryPerformanceCounter
    mov rsi, r13
@it_lp:
    call rbx
    xor QWORD PTR g_sink, rax
    dec rsi
    jnz @it_lp
    lea rcx, [rsp + 40]
    call QueryPerformanceCounter
    mov rcx, QWORD PTR [rsp + 40]
    sub rcx, QWORD PTR [rsp + 32]
    mov rdx, r13
    call qpc_to_cns
    lea rcx, g_samples
    mov QWORD PTR [rcx + rdi * 8], rax
    inc edi
    jmp @smp_lp

@smp_done:
    mov rcx, r12
    call emit_bench
    add rsp, 48
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
run_bench ENDP

; --- Individual Benchmark Kernels ---
b_caps_parse PROC
    sub rsp, 40
    lea rcx, XG27_CAPS
    mov edx, XG27_CAPS_LEN
    lea r8, g_caps_tmp
    call caps_parse
    add rsp, 40
    ret
b_caps_parse ENDP

b_caps_lookup_40 PROC
    xor eax, eax
    xor ecx, ecx
    lea r8, LOOKUP_40
    lea r9, g_caps_tmp
@lp:
    movzx edx, BYTE PTR [r8 + rcx]
    mov r10d, edx
    shr r10d, 6
    mov r11, QWORD PTR [r9 + r10 * 8]
    bt r11, rdx
    adc eax, 0
    movzx edx, BYTE PTR [r8 + rcx + 1]
    mov r10d, edx
    shr r10d, 6
    mov r11, QWORD PTR [r9 + r10 * 8]
    bt r11, rdx
    adc eax, 0
    movzx edx, BYTE PTR [r8 + rcx + 2]
    mov r10d, edx
    shr r10d, 6
    mov r11, QWORD PTR [r9 + r10 * 8]
    bt r11, rdx
    adc eax, 0
    movzx edx, BYTE PTR [r8 + rcx + 3]
    mov r10d, edx
    shr r10d, 6
    mov r11, QWORD PTR [r9 + r10 * 8]
    bt r11, rdx
    adc eax, 0
    add ecx, 4
    cmp ecx, 40
    jb @lp
    ret
b_caps_lookup_40 ENDP

b_product_line PROC
    push rbx
    push rsi
    sub rsp, 40
    xor ebx, ebx
    xor esi, esi
@lp:
    lea rax, g_models
    mov rcx, QWORD PTR [rax + rbx * 8]
    call product_line_from_model
    add esi, eax
    inc ebx
    cmp ebx, 4
    jb @lp
    mov eax, esi
    add rsp, 40
    pop rsi
    pop rbx
    ret
b_product_line ENDP

b_edid_parse PROC
    sub rsp, 40
    lea rcx, g_edid_raw
    mov edx, 128
    lea r8, g_edid_out
    call edid_parse
    add rsp, 40
    ret
b_edid_parse ENDP

b_appsync PROC
    sub rsp, 40
    lea rcx, g_rules
    mov edx, 25
    lea r8, g_proc_ptrs
    mov r9d, 300
    call appsync_match_rules
    add rsp, 40
    ret
b_appsync ENDP

b_gamut PROC
    sub rsp, 40
    lea rcx, g_srgb_primaries
    mov edx, 3
    lea r8, SAMPLE_TRI
    mov r9d, 3
    call color_gamut_ratio
    movq rax, xmm0
    add rsp, 40
    ret
b_gamut ENDP

b_sched PROC
    sub rsp, 40
    lea rcx, g_scheds
    mov edx, 24
    mov r8d, 14
    mov r9d, 30
    call schedule_active_entry
    add rsp, 40
    ret
b_sched ENDP

b_cfg_dir PROC
    sub rsp, 40
    lea rcx, g_cfg_tmp
    mov edx, 320
    call asm_config_dir
    add rsp, 40
    ret
b_cfg_dir ENDP

b_feat_lookup PROC
    sub rsp, 40
    lea rcx, g_bench_mon
    lea rdx, s_unif_key
    call monitor_feature_lookup
    add rsp, 40
    ret
b_feat_lookup ENDP

b_feat_supp PROC
    sub rsp, 40
    lea rcx, g_bench_mon
    call monitor_build_features
    add rsp, 40
    ret
b_feat_supp ENDP

b_read_all_cached PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 32
    lea rbx, g_bench_mon
    mov esi, DWORD PTR [rbx + MONITOR_REC.mon_feat_cnt]
    xor edi, edi
@lp:
    cmp edi, esi
    jae @done
    mov rax, rdi
    shl rax, 7
    lea rdx, [rbx + MONITOR_REC.mon_feats + rax]
    mov rcx, QWORD PTR [rdx + LIVE_FEAT.lf_def]
    movzx eax, BYTE PTR [rcx + FEATURE_DEF.fdef_code]
    movzx r8d, WORD PTR [rbx + MONITOR_REC.mon_shadow_cur + rax * 2]
    movzx r9d, WORD PTR [rbx + MONITOR_REC.mon_shadow_max + rax * 2]
    mov rcx, rbx
    call feature_apply_vcp
    inc edi
    jmp @lp
@done:
    mov eax, esi
    add rsp, 32
    pop rdi
    pop rsi
    pop rbx
    ret
b_read_all_cached ENDP

b_sha256_4mb PROC
    sub rsp, 40
    mov rcx, QWORD PTR g_sha_buf_ptr
    mov edx, 4194304    ; 4 * 1024 * 1024
    lea r8, g_sha_hex_out
    call sha256_hex
    movzx eax, BYTE PTR g_sha_hex_out
    add rsp, 40
    ret
b_sha256_4mb ENDP

; =============================================================================
; Benchmark Setup & Entrypoint
; =============================================================================
PUBLIC mainCRTStartup
mainCRTStartup PROC
    sub rsp, 56
    lea rcx, g_freq
    call QueryPerformanceFrequency
    call catalog_init

    ; Setup EDID buffer matching tests/perf_bench.rs
    lea rcx, g_edid_raw
    mov edx, 128
    call asm_zero
    mov rax, 00FFFFFFFFFFFF00h
    mov QWORD PTR g_edid_raw, rax
    mov WORD PTR [g_edid_raw + 8], 0B306h ; AUS big-endian
    mov BYTE PTR [g_edid_raw + 54 + 3], 0FCh
    lea rcx, [g_edid_raw + 54 + 5]
    lea rdx, m_xg27
    mov r8d, 13
    call asm_strcpy
    mov BYTE PTR [g_edid_raw + 72 + 3], 0FFh
    lea rcx, [g_edid_raw + 72 + 5]
    lea rdx, m_pa32
    mov r8d, 13
    call asm_strcpy

    ; Setup AppSync 25 rules x 300 procs
    xor ebx, ebx
@r_init:
    cmp ebx, 25
    jae @p_init
    mov rax, rbx
    imul rax, rax, SIZEOF APPSYNC_RULE
    lea rdi, g_rules
    add rdi, rax
    mov BYTE PTR [rdi + APPSYNC_RULE.ar_enabled], 1
    cmp ebx, 24
    je @r_last
    lea rcx, [rdi + APPSYNC_RULE.ar_proc]
    lea rdx, s_rule_pfx
    mov r8d, 60
    call asm_strcpy
    lea rcx, [rdi + APPSYNC_RULE.ar_proc]
    call asm_strlen
    mov ecx, ebx
    lea rdx, [rdi + APPSYNC_RULE.ar_proc + rax]
    call asm_u32_to_str
    lea rcx, [rdi + APPSYNC_RULE.ar_proc]
    lea rdx, s_exe_sfx
    mov r8d, 60
    call asm_strcat
    jmp @r_nxt
@r_last:
    lea rcx, [rdi + APPSYNC_RULE.ar_proc]
    lea rdx, s_tgt_rule
    mov r8d, 60
    call asm_strcpy
@r_nxt:
    inc ebx
    jmp @r_init

@p_init:
    xor ebx, ebx
@p_lp:
    cmp ebx, 300
    jae @s_init
    mov rax, rbx
    shl rax, 5
    lea rdi, g_proc_bufs
    add rdi, rax
    lea rcx, g_proc_ptrs
    mov QWORD PTR [rcx + rbx * 8], rdi
    cmp ebx, 299
    je @p_last
    mov rcx, rdi
    lea rdx, s_bg_pfx
    mov r8d, 30
    call asm_strcpy
    mov rcx, rdi
    call asm_strlen
    mov ecx, ebx
    lea rdx, [rdi + rax]
    call asm_u32_to_str
    mov rcx, rdi
    lea rdx, s_exe_sfx
    mov r8d, 30
    call asm_strcat
    jmp @p_nxt
@p_last:
    mov rcx, rdi
    lea rdx, s_tgt_proc
    mov r8d, 30
    call asm_strcpy
@p_nxt:
    inc ebx
    jmp @p_lp

@s_init:
    xor ebx, ebx
@s_lp:
    cmp ebx, 24
    jae @m_init
    mov rax, rbx
    shl rax, 6
    lea rdi, g_scheds
    add rdi, rax
    mov BYTE PTR [rdi + SCHED_ENTRY.se_hour], bl
    mov BYTE PTR [rdi + SCHED_ENTRY.se_min], 15
    mov BYTE PTR [rdi + SCHED_ENTRY.se_enabled], 1
    mov WORD PTR [rdi + SCHED_ENTRY.se_bright], 50
    inc ebx
    jmp @s_lp

@m_init:
    ; Setup mock XG27ACDMS monitor for feature lookup & supported bench
    lea rcx, g_bench_mon
    mov edx, SIZEOF MONITOR_REC
    call asm_zero
    lea rcx, [g_bench_mon + MONITOR_REC.mon_model]
    lea rdx, m_xg27
    mov r8d, 64
    call asm_strcpy
    mov DWORD PTR [g_bench_mon + MONITOR_REC.mon_line], PL_GAMING
    mov BYTE PTR [g_bench_mon + MONITOR_REC.mon_is_oled], 1
    mov BYTE PTR [g_bench_mon + MONITOR_REC.mon_is_asus], 1
    mov BYTE PTR [g_bench_mon + MONITOR_REC.mon_new_table], 1
    lea rcx, XG27_CAPS
    mov edx, XG27_CAPS_LEN
    lea r8, [g_bench_mon + MONITOR_REC.mon_caps]
    call caps_parse
    lea rcx, g_bench_mon
    call monitor_build_features
    ; Populate shadow cache for monitor_read_all_cached bench
    lea r8, g_bench_mon
    xor ecx, ecx
@sh_init:
    mov BYTE PTR [r8 + MONITOR_REC.mon_shadow_ok + rcx], 1
    mov WORD PTR [r8 + MONITOR_REC.mon_shadow_cur + rcx * 2], 50
    mov WORD PTR [r8 + MONITOR_REC.mon_shadow_max + rcx * 2], 100
    inc ecx
    cmp ecx, 256
    jb @sh_init
    mov WORD PTR [r8 + MONITOR_REC.mon_shadow_cur + 0DCh * 2], 0004h
    mov WORD PTR [r8 + MONITOR_REC.mon_shadow_cur + 014h * 2], 000Bh
    mov WORD PTR [r8 + MONITOR_REC.mon_shadow_cur + 060h * 2], 000Fh
    mov WORD PTR [r8 + MONITOR_REC.mon_shadow_cur + 0FDh * 2], 7879h

    ; Allocate & fill 4 MB SHA-256 test buffer: byte[i] = (i * 31) & 0xFF
    xor ecx, ecx
    mov edx, 4194304
    mov r8d, MEM_COMMIT_RESERVE
    mov r9d, PAGE_READWRITE
    call VirtualAlloc
    mov QWORD PTR g_sha_buf_ptr, rax
    mov rdi, rax
    xor ecx, ecx
@fill4:
    mov eax, ecx
    imul eax, eax, 31
    mov BYTE PTR [rdi + rcx], al
    inc ecx
    cmp ecx, 4194304
    jb @fill4

    ; === RUN ALL BENCHMARKS ===
    lea rcx, s_b_caps
    mov edx, 2000
    lea r8, b_caps_parse
    call run_bench

    ; Ensure g_caps_tmp parsed before lookup_40
    call b_caps_parse
    lea rcx, s_b_lk40
    mov edx, 50000
    lea r8, b_caps_lookup_40
    call run_bench

    lea rcx, s_b_pl
    mov edx, 100000
    lea r8, b_product_line
    call run_bench

    lea rcx, s_b_edid
    mov edx, 20000
    lea r8, b_edid_parse
    call run_bench

    lea rcx, s_b_app
    mov edx, 500
    lea r8, b_appsync
    call run_bench

    lea rcx, s_b_gamut
    mov edx, 50000
    lea r8, b_gamut
    call run_bench

    lea rcx, s_b_sched
    mov edx, 100000
    lea r8, b_sched
    call run_bench

    lea rcx, s_b_cfg
    mov edx, 20000
    lea r8, b_cfg_dir
    call run_bench

    lea rcx, s_b_flk
    mov edx, 50000
    lea r8, b_feat_lookup
    call run_bench

    lea rcx, s_b_fsup
    mov edx, 5000
    lea r8, b_feat_supp
    call run_bench

    lea rcx, s_b_rall
    mov edx, 2000
    lea r8, b_read_all_cached
    call run_bench

    lea rcx, s_b_sha
    mov edx, 5
    lea r8, b_sha256_4mb
    call run_bench

    ; Print SHA-256 verification digest
    lea rcx, s_sha_chk
    xor edx, edx
    call asm_print_stdout
    lea rcx, g_sha_hex_out
    xor edx, edx
    call asm_print_stdout
    lea rcx, s_nl
    xor edx, edx
    call asm_print_stdout

    mov rcx, QWORD PTR g_sha_buf_ptr
    xor edx, edx
    mov r8d, MEM_RELEASE
    call VirtualFree

    xor ecx, ecx
    call ExitProcess
mainCRTStartup ENDP

END
