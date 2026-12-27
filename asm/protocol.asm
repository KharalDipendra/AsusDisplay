; =============================================================================
; AssemblyDisplay - MCCS/ASUS DDC/CI Protocol Engine & Complete Feature Catalog
;   * EDID 1.3/1.4 parser (zero-alloc)
;   * MCCS capabilities parser (256-bit presence bitmask + inline value pool)
;   * ProductLine / OLED / Dock / Self-Cal classifier
;   * Complete ASUS VCP Feature Catalog (New/Legacy/Old-Layout) + O(1) lookup
;   * VCP lock detection, packed-byte decoding, display formatting
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

EXTERN g_hex_lut:BYTE
EXTERN asm_zero:PROC
EXTERN asm_strlen:PROC
EXTERN asm_strcpy:PROC
EXTERN asm_strcat:PROC
EXTERN asm_streq_ci:PROC
EXTERN asm_strneq_ci:PROC
EXTERN asm_contains_ci:PROC
EXTERN asm_fnv1a_ci:PROC
EXTERN asm_u32_to_str:PROC
EXTERN asm_u16_to_hex:PROC

; Helper macro to define a CHOICE_DEF entry cleanly
CH_STR MACRO id, slg, lbl
    cs_&id&_n DB slg, 0
    cs_&id&_l DB lbl, 0
ENDM

CH_ENT MACRO raw_v, id
    CHOICE_DEF <raw_v, 0, OFFSET cs_&id&_n, OFFSET cs_&id&_l>
ENDM

.const
    ; --- Choice Strings ---
    CH_STR off,         "off",              "Off"
    CH_STR on,          "on",               "On"
    CH_STR pwr_stby,    "standby",          "Standby"
    CH_STR rst_def,     "reset",            "Reset to defaults"

    ; Color spaces (0xDC high byte)
    CH_STR cs_wide,     "wide-gamut",       "Wide Gamut"
    CH_STR cs_srgb,     "srgb",             "sRGB"
    CH_STR cs_p3,       "dci-p3",           "DCI-P3"

    ; Gamma (0x72 high byte)
    CH_STR gm_18,       "1.8",              "1.8"
    CH_STR gm_20,       "2.0",              "2.0"
    CH_STR gm_22,       "2.2",              "2.2"
    CH_STR gm_24,       "2.4",              "2.4"
    CH_STR gm_25,       "2.5",              "2.5"
    CH_STR gm_26,       "2.6",              "2.6"

    ; Color Temp
    CH_STR ct_4000,     "4000k",            "4000K"
    CH_STR ct_5000,     "5000k",            "5000K"
    CH_STR ct_5500,     "5500k",            "5500K"
    CH_STR ct_6000,     "6000k",            "6000K"
    CH_STR ct_6500,     "6500k",            "6500K"
    CH_STR ct_7000,     "7000k",            "7000K"
    CH_STR ct_7500,     "7500k",            "7500K"
    CH_STR ct_8000,     "8000k",            "8000K"
    CH_STR ct_8200,     "8200k",            "8200K"
    CH_STR ct_9300,     "9300k",            "9300K"
    CH_STR ct_10000,    "10000k",           "10000K"
    CH_STR ct_user,     "user",             "User"
    CH_STR ct_warm,     "warm",             "Warm"
    CH_STR ct_norm,     "normal",           "Normal"
    CH_STR ct_cool,     "cool",             "Cool"

    ; Gaming GameVisual Modes
    CH_STR gm_cin,      "cinema",           "Cinema"
    CH_STR gm_sce,      "scenery",          "Scenery"
    CH_STR gm_srgb,     "srgb",             "sRGB"
    CH_STR gm_usr,      "user",             "User"
    CH_STR gm_rac,      "racing",           "Racing"
    CH_STR gm_rts,      "rts",              "RTS/RPG"
    CH_STR gm_fps,      "fps",              "FPS"
    CH_STR gm_moba,     "moba",             "MOBA"
    CH_STR gm_nv,       "night-vision",     "Night Vision"
    CH_STR gm_srgbc,    "srgb-cal",         "sRGB Cal"

    ; Splendid Modes
    CH_STR sp_thtr,     "theater",          "Theater"
    CH_STR sp_std,      "standard",         "Standard"
    CH_STR sp_game,     "game",             "Game"
    CH_STR sp_nght,     "night",            "Night View"
    CH_STR sp_read,     "reading",          "Reading"
    CH_STR sp_dark,     "darkroom",         "Darkroom"

    ; HDR Modes
    CH_STR hdr_off,     "off",              "Off / no HDR signal"
    CH_STR hdr_cin,     "cinema",           "Cinema HDR"
    CH_STR hdr_gam,     "gaming",           "Gaming HDR"
    CH_STR hdr_con,     "console",          "Console HDR"
    CH_STR hdr_400,     "hdr400",           "DisplayHDR 400 True Black"
    CH_STR hdr_500,     "hdr500",           "DisplayHDR 500 True Black"
    CH_STR hdr_dvb,     "dolby-bright",     "Dolby Vision Bright"
    CH_STR hdr_dvd,     "dolby-dark",       "Dolby Vision Dark"
    CH_STR hdr_dvg,     "dolby-gaming",     "Dolby Vision Gaming"
    CH_STR hdr_dvs,     "dolby-software",   "Dolby Vision Software"

    ; Inputs
    CH_STR in_vga1,     "vga1",             "VGA 1"
    CH_STR in_dvi1,     "dvi1",             "DVI 1"
    CH_STR in_dp1,      "dp1",              "DisplayPort 1"
    CH_STR in_dp2,      "dp2",              "DisplayPort 2"
    CH_STR in_hdmi1,    "hdmi1",            "HDMI 1"
    CH_STR in_hdmi2,    "hdmi2",            "HDMI 2"
    CH_STR in_hdmi3,    "hdmi3",            "HDMI 3"
    CH_STR in_hdmi4,    "hdmi4",            "HDMI 4"
    CH_STR in_tb1,      "tb1",              "Thunderbolt 1"
    CH_STR in_usbc1,    "usbc1",            "USB-C 1"
    CH_STR in_usbc2,    "usbc2",            "USB-C 2"
    CH_STR in_sdi1,     "sdi1",             "SDI 1"

    ; Crosshairs
    CH_STR xh_1,        "red-dot",          "Red Dot"
    CH_STR xh_2,        "green-dot",        "Green Dot"
    CH_STR xh_3,        "red-bullseye",     "Red Bullseye"
    CH_STR xh_4,        "green-bullseye",   "Green Bullseye"
    CH_STR xh_5,        "red-rangefinder",  "Red Rangefinder"
    CH_STR xh_6,        "green-rangefinder","Green Rangefinder"
    CH_STR xh_7,        "blue-dot",         "Blue Dot"
    CH_STR xh_8,        "green-dot-2",      "Green Dot (2)"
    CH_STR xh_9,        "blue-mini-duplex", "Blue Mini Duplex"
    CH_STR xh_10,       "green-mini-duplex","Green Mini Duplex"
    CH_STR xh_11,       "blue-heavy-duplex","Blue Heavy Duplex"
    CH_STR xh_12,       "green-heavy-duplex","Green Heavy Duplex"

    ; Timer
    CH_STR tm_30,       "30",               "30 min"
    CH_STR tm_40,       "40",               "40 min"
    CH_STR tm_50,       "50",               "50 min"
    CH_STR tm_60,       "60",               "60 min"
    CH_STR tm_90,       "90",               "90 min"

    ; Shadow Boost / Dynamic Dimming
    CH_STR lv_1,        "level1",           "Level 1"
    CH_STR lv_2,        "level2",           "Level 2"
    CH_STR lv_3,        "level3",           "Level 3"
    CH_STR lv_4,        "level4",           "Level 4"
    CH_STR lv_5,        "level5",           "Level 5"
    CH_STR sb_dyn,      "dynamic",          "Dynamic Adjustment"

    ; GamePlus Pos / OSD
    CH_STR dir_up,      "up",               "Up"
    CH_STR dir_dn,      "down",             "Down"
    CH_STR dir_rt,      "right",            "Right"
    CH_STR dir_lt,      "left",             "Left"
    CH_STR fps_num,     "number",           "Number"
    CH_STR fps_grp,     "graph",            "Bar Graph"
    CH_STR osd_show,    "show",             "Show"
    CH_STR osd_cls,     "close",            "Close"
    CH_STR osd_ent,     "enter",            "Enter"
    CH_STR osd_bck,     "back",             "Back"
    CH_STR osd_inp,     "input",            "Input"
    CH_STR osd_qf,      "quickfit",         "QuickFit"
    CH_STR osd_s1,      "shortcut1",        "Shortcut 1"
    CH_STR osd_s2,      "shortcut2",        "Shortcut 2"

    ; OLED Care
    CH_STR ol_2h,       "2h",               "Every 2 hours"
    CH_STR ol_4h,       "4h",               "Every 4 hours"
    CH_STR ol_8h,       "8h",               "Every 8 hours"
    CH_STR sm_lt,       "light",            "Light"
    CH_STR sm_md,       "middle",           "Middle"
    CH_STR sm_st,       "strong",           "Strong"
    CH_STR pr_120,      "120cm",            "Up to 120 cm"
    CH_STR pr_90,       "90cm",             "Up to 90 cm"
    CH_STR pr_60,       "60cm",             "Up to 60 cm"
    CH_STR pr_tail,     "tailored",         "Tailored"
    CH_STR pt_5,        "5min",             "5 minutes"
    CH_STR pt_10,       "10min",            "10 minutes"
    CH_STR pt_15,       "15min",            "15 minutes"

    ; KVM / PIP / Power Saving
    CH_STR kvm_sm,      "smart",            "Smart KVM"
    CH_STR kvm_b,       "usb-b",            "USB-B Upstream"
    CH_STR kvm_c,       "usb-c",            "USB-C Upstream"
    CH_STR kvm_au,      "auto",             "Auto KVM"
    CH_STR pip_tr,      "pip-tr",           "PIP top-right"
    CH_STR pip_tl,      "pip-tl",           "PIP top-left"
    CH_STR pip_br,      "pip-br",           "PIP bottom-right"
    CH_STR pip_bl,      "pip-bl",           "PIP bottom-left"
    CH_STR pip_pbp,     "pbp",              "PBP 50/50"
    CH_STR ps_std,      "standard",         "Standard"
    CH_STR ps_sav,      "power-saving",     "Power Saving"

    ; Shortcuts
    CH_STR sc_none,     "none",             "None"
    CH_STR sc_gp,       "gameplus",         "GamePlus"
    CH_STR sc_gv,       "gamevisual",       "GameVisual"
    CH_STR sc_br,       "brightness",       "Brightness"
    CH_STR sc_mt,       "mute",             "Mute"
    CH_STR sc_sb,       "shadow-boost",     "Shadow Boost"
    CH_STR sc_ct,       "contrast",         "Contrast"
    CH_STR sc_in,       "input",            "Input"
    CH_STR sc_hd,       "hdr",              "HDR"
    CH_STR sc_bl,       "blue-light",       "Blue Light Filter"
    CH_STR sc_kt,       "color-temp",       "Color Temp"
    CH_STR sc_vl,       "volume",           "Volume"
    CH_STR sc_kv,       "kvm",              "KVM"
    CH_STR sc_pc,       "pixel-cleaning",   "Pixel Cleaning"

    ; Languages (common subset + full MCCS IDs)
    CH_STR lg_zhtw,     "zh-tw",            "Chinese (traditional)"
    CH_STR lg_en,       "en",               "English"
    CH_STR lg_fr,       "fr",               "French"
    CH_STR lg_de,       "de",               "German"
    CH_STR lg_it,       "it",               "Italian"
    CH_STR lg_ja,       "ja",               "Japanese"
    CH_STR lg_ko,       "ko",               "Korean"
    CH_STR lg_pt,       "pt-pt",            "Portuguese (Portugal)"
    CH_STR lg_ru,       "ru",               "Russian"
    CH_STR lg_es,       "es",               "Spanish"
    CH_STR lg_sv,       "sv",               "Swedish"
    CH_STR lg_tr,       "tr",               "Turkish"
    CH_STR lg_zhcn,     "zh-cn",            "Chinese (simplified)"
    CH_STR lg_pl,       "pl",               "Polish"

    ; --- Choice Arrays ---
    ALIGN 8
    CH_OFF_ON LABEL CHOICE_DEF
        CH_ENT 0, off
        CH_ENT 1, on

    CH_MUTE LABEL CHOICE_DEF
        CH_ENT 2, off
        CH_ENT 1, on

    CH_POWER LABEL CHOICE_DEF
        CH_ENT 1, on
        CH_ENT 4, pwr_stby
        CH_ENT 5, off

    CH_RESET LABEL CHOICE_DEF
        CH_ENT 1, rst_def

    CH_COLOR_SPACES LABEL CHOICE_DEF
        CH_ENT 0000h, cs_wide
        CH_ENT 0100h, cs_srgb
        CH_ENT 0200h, cs_p3

    CH_GAMMA LABEL CHOICE_DEF
        CH_ENT 5000h, gm_18
        CH_ENT 6400h, gm_20
        CH_ENT 7800h, gm_22
        CH_ENT 8C00h, gm_24
        CH_ENT 9600h, gm_25
        CH_ENT 0A000h, gm_26

    CH_CT_GAMING LABEL CHOICE_DEF
        CH_ENT 03h, ct_4000
        CH_ENT 04h, ct_5000
        CH_ENT 05h, ct_6500
        CH_ENT 06h, ct_7500
        CH_ENT 07h, ct_8200
        CH_ENT 08h, ct_9300
        CH_ENT 09h, ct_10000
        CH_ENT 0Bh, ct_user
        CH_ENT 0Eh, ct_5500
        CH_ENT 0Fh, ct_6000
        CH_ENT 10h, ct_7000
        CH_ENT 11h, ct_8000

    CH_CT_WARM LABEL CHOICE_DEF
        CH_ENT 05h, ct_warm
        CH_ENT 06h, ct_norm
        CH_ENT 08h, ct_cool
        CH_ENT 0Bh, ct_user

    CH_GAMING_MODES LABEL CHOICE_DEF
        CH_ENT 1, gm_cin
        CH_ENT 2, gm_sce
        CH_ENT 3, gm_srgb
        CH_ENT 4, gm_usr
        CH_ENT 5, gm_rac
        CH_ENT 6, gm_rts
        CH_ENT 7, gm_fps
        CH_ENT 8, gm_moba
        CH_ENT 9, gm_nv
        CH_ENT 10, gm_srgbc

    CH_SPLENDID_MODES LABEL CHOICE_DEF
        CH_ENT 1, sp_thtr
        CH_ENT 2, gm_sce
        CH_ENT 3, gm_srgb
        CH_ENT 4, sp_std
        CH_ENT 5, sp_game
        CH_ENT 6, sp_nght
        CH_ENT 7, sp_read
        CH_ENT 8, sp_dark
        CH_ENT 9, gm_nv

    CH_HDR_MODES LABEL CHOICE_DEF
        CH_ENT 0000h, hdr_off
        CH_ENT 0101h, hdr_cin
        CH_ENT 0102h, hdr_gam
        CH_ENT 0103h, hdr_con
        CH_ENT 0104h, hdr_400
        CH_ENT 0108h, hdr_500
        CH_ENT 0205h, hdr_dvb
        CH_ENT 0206h, hdr_dvd
        CH_ENT 0207h, hdr_dvg
        CH_ENT 0208h, hdr_dvs

    CH_INPUTS_LO LABEL CHOICE_DEF
        CH_ENT 01h, in_vga1
        CH_ENT 03h, in_dvi1
        CH_ENT 0Fh, in_dp1
        CH_ENT 10h, in_dp2
        CH_ENT 11h, in_hdmi1
        CH_ENT 12h, in_hdmi2
        CH_ENT 13h, in_hdmi3
        CH_ENT 14h, in_hdmi4
        CH_ENT 15h, in_tb1
        CH_ENT 1Ah, in_usbc1
        CH_ENT 1Bh, in_usbc2
        CH_ENT 1Eh, in_sdi1

    CH_INPUTS_HI LABEL CHOICE_DEF
        CH_ENT 0100h, in_vga1
        CH_ENT 0300h, in_dvi1
        CH_ENT 0F00h, in_dp1
        CH_ENT 1000h, in_dp2
        CH_ENT 1100h, in_hdmi1
        CH_ENT 1200h, in_hdmi2
        CH_ENT 1300h, in_hdmi3
        CH_ENT 1400h, in_hdmi4
        CH_ENT 1500h, in_tb1
        CH_ENT 1A00h, in_usbc1
        CH_ENT 1B00h, in_usbc2
        CH_ENT 1E00h, in_sdi1

    CH_CROSSHAIRS LABEL CHOICE_DEF
        CH_ENT 0, off
        CH_ENT 1, xh_1
        CH_ENT 2, xh_2
        CH_ENT 3, xh_3
        CH_ENT 4, xh_4
        CH_ENT 5, xh_5
        CH_ENT 6, xh_6
        CH_ENT 7, xh_7
        CH_ENT 8, xh_8
        CH_ENT 9, xh_9
        CH_ENT 10, xh_10
        CH_ENT 11, xh_11
        CH_ENT 12, xh_12

    CH_TIMER LABEL CHOICE_DEF
        CH_ENT 0, off
        CH_ENT 1, tm_30
        CH_ENT 2, tm_40
        CH_ENT 3, tm_50
        CH_ENT 4, tm_60
        CH_ENT 5, tm_90

    CH_SHADOW_BOOST LABEL CHOICE_DEF
        CH_ENT 0, off
        CH_ENT 1, lv_1
        CH_ENT 2, lv_2
        CH_ENT 3, lv_3
        CH_ENT 4, sb_dyn

    CH_GAMEPLUS_POS LABEL CHOICE_DEF
        CH_ENT 1, dir_up
        CH_ENT 2, dir_dn
        CH_ENT 3, dir_rt
        CH_ENT 4, dir_lt

    CH_FPS_COUNTER LABEL CHOICE_DEF
        CH_ENT 0, off
        CH_ENT 1, fps_num
        CH_ENT 2, fps_grp

    CH_OSD_KEYS LABEL CHOICE_DEF
        CH_ENT 1, osd_show
        CH_ENT 0, osd_cls
        CH_ENT 2, dir_up
        CH_ENT 3, dir_dn
        CH_ENT 5, dir_lt
        CH_ENT 4, dir_rt
        CH_ENT 6, osd_ent
        CH_ENT 7, osd_bck
        CH_ENT 8, osd_inp
        CH_ENT 9, osd_qf
        CH_ENT 10, osd_s1
        CH_ENT 11, osd_s2

    CH_OLED_REMINDER LABEL CHOICE_DEF
        CH_ENT 0, off
        CH_ENT 2, ol_2h
        CH_ENT 4, ol_4h
        CH_ENT 8, ol_8h

    CH_SCREEN_MOVE LABEL CHOICE_DEF
        CH_ENT 0, off
        CH_ENT 1, sm_lt
        CH_ENT 2, sm_md
        CH_ENT 3, sm_st

    CH_PROX_DIST LABEL CHOICE_DEF
        CH_ENT 00h, off
        CH_ENT 01h, pr_120
        CH_ENT 02h, pr_90
        CH_ENT 03h, pr_60
        CH_ENT 0FFh, pr_tail

    CH_PROX_TIMER LABEL CHOICE_DEF
        CH_ENT 0500h, pt_5
        CH_ENT 0A00h, pt_10
        CH_ENT 0F00h, pt_15

    CH_KVM LABEL CHOICE_DEF
        CH_ENT 1, kvm_sm
        CH_ENT 2, kvm_b
        CH_ENT 3, kvm_c
        CH_ENT 4, kvm_au

    CH_PIP_MODES LABEL CHOICE_DEF
        CH_ENT 0, off
        CH_ENT 1, pip_tr
        CH_ENT 2, pip_tl
        CH_ENT 3, pip_br
        CH_ENT 4, pip_bl
        CH_ENT 5, pip_pbp

    CH_POWER_SAVING LABEL CHOICE_DEF
        CH_ENT 0, ps_std
        CH_ENT 1, ps_sav

    CH_SHORTCUTS_HI LABEL CHOICE_DEF
        CH_ENT 0000h, sc_none
        CH_ENT 0100h, sc_gp
        CH_ENT 0200h, sc_gv
        CH_ENT 0300h, sc_br
        CH_ENT 0400h, sc_mt
        CH_ENT 0500h, sc_sb
        CH_ENT 0600h, sc_ct
        CH_ENT 0700h, sc_in
        CH_ENT 0800h, sc_hd
        CH_ENT 0900h, sc_bl
        CH_ENT 0A00h, sc_kt
        CH_ENT 0B00h, sc_vl
        CH_ENT 0C00h, sc_kv
        CH_ENT 0F00h, sc_pc

    CH_SHORTCUTS_LO LABEL CHOICE_DEF
        CH_ENT 00h, sc_none
        CH_ENT 01h, sc_gp
        CH_ENT 02h, sc_gv
        CH_ENT 03h, sc_br
        CH_ENT 04h, sc_mt
        CH_ENT 05h, sc_sb
        CH_ENT 06h, sc_ct
        CH_ENT 07h, sc_in
        CH_ENT 08h, sc_hd
        CH_ENT 09h, sc_bl
        CH_ENT 0Ah, sc_kt
        CH_ENT 0Bh, sc_vl
        CH_ENT 0Ch, sc_kv
        CH_ENT 0Fh, sc_pc

    CH_LANGUAGES LABEL CHOICE_DEF
        CH_ENT 1, lg_zhtw
        CH_ENT 2, lg_en
        CH_ENT 3, lg_fr
        CH_ENT 4, lg_de
        CH_ENT 5, lg_it
        CH_ENT 6, lg_ja
        CH_ENT 7, lg_ko
        CH_ENT 8, lg_pt
        CH_ENT 9, lg_ru
        CH_ENT 10, lg_es
        CH_ENT 11, lg_sv
        CH_ENT 12, lg_tr
        CH_ENT 13, lg_zhcn
        CH_ENT 30, lg_pl

    ; --- Feature Keys, Labels & Notes ---
    fk_mode         DB "mode", 0
    fl_gamevisual   DB "GameVisual", 0
    fk_bright       DB "brightness", 0
    fl_bright       DB "Brightness", 0
    fk_contrast     DB "contrast", 0
    fl_contrast     DB "Contrast", 0
    fk_ct           DB "color-temp", 0
    fl_ct           DB "Color Temperature", 0
    fk_gamma        DB "gamma", 0
    fl_gamma        DB "Gamma", 0
    fk_sharp        DB "sharpness", 0
    fl_sharp        DB "Sharpness", 0
    fk_sat          DB "saturation", 0
    fl_sat          DB "Saturation", 0
    fk_hue          DB "hue", 0
    fl_hue          DB "Hue", 0
    fk_sb           DB "shadow-boost", 0
    fl_sb           DB "Shadow Boost", 0
    fk_blf          DB "blue-light", 0
    fl_blf          DB "Blue Light Filter", 0
    fk_ascr         DB "ascr", 0
    fl_ascr         DB "ASCR", 0
    fk_ucomp        DB "uniformity-compensation", 0
    fl_ucomp        DB "Uniformity Compensation", 0
    fk_cspace       DB "color-space", 0
    fl_cspace       DB "Display Color Space", 0
    fk_red          DB "red", 0
    fl_red          DB "Red Gain", 0
    fk_green        DB "green", 0
    fl_green        DB "Green Gain", 0
    fk_blue         DB "blue", 0
    fl_blue         DB "Blue Gain", 0
    fk_sred         DB "sat-red", 0
    fl_sred         DB "Saturation: Red", 0
    fk_syel         DB "sat-yellow", 0
    fl_syel         DB "Saturation: Yellow", 0
    fk_sgrn         DB "sat-green", 0
    fl_sgrn         DB "Saturation: Green", 0
    fk_scyn         DB "sat-cyan", 0
    fl_scyn         DB "Saturation: Cyan", 0
    fk_sblu         DB "sat-blue", 0
    fl_sblu         DB "Saturation: Blue", 0
    fk_smag         DB "sat-magenta", 0
    fl_smag         DB "Saturation: Magenta", 0
    fk_hdr          DB "hdr", 0
    fl_hdr          DB "HDR Mode", 0
    fn_hdr          DB "Only applies while the monitor receives an HDR signal.", 0
    fk_vrr          DB "vrr", 0
    fl_vrr          DB "Adaptive-Sync / VRR", 0
    fk_od           DB "od", 0
    fl_od           DB "Variable OD", 0
    fk_elmb         DB "elmb", 0
    fl_elmb         DB "ELMB", 0
    fn_elmb         DB "Extreme Low Motion Blur. Requires fixed refresh rate and HDR off.", 0
    fk_xhair        DB "crosshair", 0
    fl_xhair        DB "Crosshair", 0
    fk_timer        DB "timer", 0
    fl_timer        DB "Timer", 0
    fk_align        DB "display-alignment", 0
    fl_align        DB "Display Alignment", 0
    fk_gppos        DB "gameplus-position", 0
    fl_gppos        DB "GamePlus Position", 0
    fk_fps          DB "fps-counter", 0
    fl_fps          DB "FPS Counter", 0
    fk_sniper       DB "sniper", 0
    fl_sniper       DB "Sniper", 0
    fk_pcrem        DB "pixel-clean-reminder", 0
    fl_pcrem        DB "Pixel Cleaning Reminder", 0
    fk_scrmv        DB "screen-move", 0
    fl_scrmv        DB "Screen Move", 0
    fk_scrdim       DB "screen-saver", 0
    fl_scrdim       DB "Screen Dimming", 0
    fk_logo         DB "auto-logo-brightness", 0
    fl_logo         DB "Logo Detection", 0
    fk_unif         DB "uniform-brightness", 0
    fl_unif         DB "Uniform Brightness", 0
    fk_taskbar      DB "taskbar-detection", 0
    fl_taskbar      DB "Taskbar Detection", 0
    fk_bound        DB "boundary-detection", 0
    fl_bound        DB "Boundary Detection", 0
    fk_outer        DB "outer-dimming", 0
    fl_outer        DB "Outer Dimming Control", 0
    fk_global       DB "global-dimming", 0
    fl_global       DB "Global Dimming Control", 0
    fk_pdist        DB "proximity-distance", 0
    fl_pdist        DB "Proximity Sensor Distance", 0
    fn_pdist        DB "Neo Proximity Sensor: the screen goes black when you're away.", 0
    fk_ptim         DB "proximity-timer", 0
    fl_ptim         DB "Proximity Screen-off Time", 0
    fn_ptim         DB "Used while a detection distance is set.", 0
    fk_pclean       DB "pixel-cleaning", 0
    fl_pclean       DB "Pixel Cleaning", 0
    fn_pclean       DB "Starts the 6 minute pixel cleaning cycle. The screen goes dark.", 0
    fk_input        DB "input", 0
    fl_input        DB "Input Source", 0
    fk_kvm          DB "kvm", 0
    fl_kvm          DB "KVM", 0
    fk_pip          DB "pip-mode", 0
    fl_pip          DB "PIP/PBP Layout", 0
    fk_pipa         DB "pip-source-a", 0
    fl_pipa         DB "PIP Window A Source", 0
    fk_pipb         DB "pip-source-b", 0
    fl_pipb         DB "PIP Window B Source", 0
    fk_vol          DB "volume", 0
    fl_vol          DB "Volume", 0
    fk_mute         DB "mute", 0
    fl_mute         DB "Mute", 0
    fk_lang         DB "language", 0
    fl_lang         DB "OSD Language", 0
    fk_psav         DB "power-saving", 0
    fl_psav         DB "Power Saving", 0
    fk_pwr          DB "power", 0
    fl_pwr          DB "Power", 0
    fn_pwr          DB "The monitor may stop answering until you press its power button.", 0
    fk_reset        DB "reset", 0
    fl_reset        DB "Reset Mode", 0
    fn_reset        DB "Resets every setting of the current picture mode to factory defaults.", 0
    fk_pwrled       DB "power-indicator", 0
    fl_pwrled       DB "Power Indicator", 0
    fk_pwrlk        DB "power-key-lock", 0
    fl_pwrlk        DB "Power Key Lock", 0
    fn_pwrlk        DB "Stops the power button from turning the monitor off.", 0
    fk_keylk        DB "key-lock", 0
    fl_keylk        DB "Key Lock", 0
    fn_keylk        DB "Locks the monitor's joystick and buttons.", 0
    fk_autoin       DB "auto-input", 0
    fl_autoin       DB "Auto Input Detection", 0
    fk_osdtout      DB "osd-timeout", 0
    fl_osdtout      DB "OSD Timeout (seconds)", 0
    fk_osdtr        DB "osd-transparency", 0
    fl_osdtr        DB "OSD Transparency", 0
    fk_osds1        DB "osd-shortcut-1", 0
    fl_osds1        DB "OSD Shortcut 1", 0
    fk_osds2        DB "osd-shortcut-2", 0
    fl_osds2        DB "OSD Shortcut 2", 0
    fk_osd          DB "osd", 0
    fl_osd          DB "OSD Keys", 0
    fk_usage        DB "usage-hours", 0
    fl_usage        DB "Usage Time", 0
    fk_mcufw        DB "mcu-firmware", 0
    fl_mcufw        DB "MCU Firmware", 0
    fk_vcpver       DB "vcp-version", 0
    fl_vcpver       DB "ASUS VCP Table", 0
    fk_fw           DB "firmware", 0
    fl_fw           DB "Firmware", 0

    ; Helper strings
    s_asus_pfx      DB "ASUS", 0
    s_rog_pfx       DB "ROG", 0
    s_vcp_open      DB "vcp(", 0
    s_mq            DB "mq", 0
    s_d_dock        DB "_d", 0
    s_1hour         DB "1 hour", 0
    s_hours_sfx     DB " hours", 0
    s_min_sfx       DB " min", 0
    s_on            DB "on", 0
    s_off           DB "off", 0
    s_na            DB "n/a", 0
    s_na_mode       DB "n/a in current mode", 0
    s_mcm           DB "MCM", 0
    s_none_str      DB "none", 0
    s_deg0          DB "0", 0C2h, 0B0h, 0
    s_deg90         DB "90", 0C2h, 0B0h, 0
    s_deg180        DB "180", 0C2h, 0B0h, 0
    s_deg270        DB "270", 0C2h, 0B0h, 0
    s_slash         DB " / ", 0
    s_unknown_hex   DB "0x", 0

    ; Fallback caps strings (PG49WCD, PG34WCDM, PG32UCDM, XG27ACDNG)
    s_pa32qcv       DB "pa32qcv", 0
    s_pa32dc        DB "pa32dc", 0
    s_pa24us        DB "pa24us", 0
    s_pa32ucxr      DB "pa32ucxr", 0
    s_pa32uce       DB "pa32uce", 0
    s_pa27ucge      DB "pa27ucge", 0

.data
    ; =========================================================================
    ; Complete ASUS Feature Catalog (59 features, sorted in exact group order)
    ; =========================================================================
    ALIGN 8
    PUBLIC g_catalog
    PUBLIC g_catalog_count

    ; Feature macro:
    ; FDEF key, lbl, grp, code, kind, tbl, flags, mask, bit, ncnt, acnt, ccnt, chptr, note, n0,n1,n2,n3, a0,a1, lmask, page, sec
    FDEF MACRO k, l, g, c, kd, tb, fl, mk, bt, nc, ac, cc, cp, nt, n0, n1, n2, n3, a0, a1, lm, pg, sc
        FEATURE_DEF <OFFSET k, OFFSET l, g, c, kd, tb, fl, mk, bt, nc, ac, cc, cp, nt, <n0,n1,n2,n3>, <a0,a1>, lm, pg, sc, 0, 0, 0>
    ENDM

    g_catalog LABEL FEATURE_DEF
    ; --- PICTURE (Group 0) ---
    ; 0: GameVisual (New table gaming packed 0x00FF)
    FDEF fk_mode, fl_gamevisual, GRP_PICTURE, VCP_MODE, KIND_ENUM, TBL_NEW, (FF_PACKED OR FF_GAMING_ONLY), 00FFh, 0, 0, 0, 10, OFFSET CH_GAMING_MODES, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 1: GameVisual (Legacy table gaming mask 0x00FF)
    FDEF fk_mode, fl_gamevisual, GRP_PICTURE, VCP_MODE, KIND_ENUM, TBL_LEGACY, FF_GAMING_ONLY, 00FFh, 0, 0, 0, 10, OFFSET CH_GAMING_MODES, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 2: Brightness
    FDEF fk_bright, fl_bright, GRP_PICTURE, VCP_BRIGHTNESS, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 3: Contrast
    FDEF fk_contrast, fl_contrast, GRP_PICTURE, VCP_CONTRAST, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 4: Color Temperature (Gaming)
    FDEF fk_ct, fl_ct, GRP_PICTURE, VCP_COLOR_TEMP, KIND_ENUM, TBL_ANY, 0, 00FFh, 0, 0, 0, 12, OFFSET CH_CT_GAMING, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 5: Gamma
    FDEF fk_gamma, fl_gamma, GRP_PICTURE, VCP_GAMMA, KIND_ENUM, TBL_ANY, 0, 0FF00h, 0, 0, 0, 6, OFFSET CH_GAMMA, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 6: Sharpness
    FDEF fk_sharp, fl_sharp, GRP_PICTURE, VCP_SHARPNESS, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 7: Saturation
    FDEF fk_sat, fl_sat, GRP_PICTURE, VCP_SATURATION, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 8: Hue
    FDEF fk_hue, fl_hue, GRP_PICTURE, VCP_HUE, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 9: ASCR (Legacy 0xE1)
    FDEF fk_ascr, fl_ascr, GRP_PICTURE, 0E1h, KIND_ENUM, TBL_LEGACY, FF_HIDE_OLED, 0FFFFh, 0, 0, 0, 2, OFFSET CH_OFF_ON, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 10: ASCR (New 0xFD bit 0x0002)
    FDEF fk_ascr, fl_ascr, GRP_PICTURE, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, FF_HIDE_OLED, 0FFFFh, 0002h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 11: Shadow Boost
    FDEF fk_sb, fl_sb, GRP_PICTURE, 0E5h, KIND_ENUM, TBL_ANY, FF_NON_PROART, 0FFFFh, 0, 0, 0, 5, OFFSET CH_SHADOW_BOOST, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 12: Blue Light Filter
    FDEF fk_blf, fl_blf, GRP_PICTURE, VCP_BLUE_LIGHT, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0
    ; 13: Uniformity Compensation
    FDEF fk_ucomp, fl_ucomp, GRP_PICTURE, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, 0, 0FFFFh, 0100h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 0

    ; --- COLOR (Group 1) ---
    ; 14: Display Color Space (New table gaming, 0xDC high byte, need 0x0100 or 0x0200)
    FDEF fk_cspace, fl_cspace, GRP_COLOR, VCP_MODE, KIND_ENUM, TBL_NEW, (FF_PACKED OR FF_GAMING_ONLY), 0FF00h, 0, 2, 0, 3, OFFSET CH_COLOR_SPACES, 0, 0100h,0200h,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    ; 15-17: RGB Gain
    FDEF fk_red, fl_red, GRP_COLOR, VCP_RED_GAIN, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    FDEF fk_green, fl_green, GRP_COLOR, VCP_GREEN_GAIN, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    FDEF fk_blue, fl_blue, GRP_COLOR, VCP_BLUE_GAIN, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    ; 18-23: 6-Axis Saturation
    FDEF fk_sred, fl_sred, GRP_COLOR, 59h, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    FDEF fk_syel, fl_syel, GRP_COLOR, 5Ah, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    FDEF fk_sgrn, fl_sgrn, GRP_COLOR, 5Bh, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    FDEF fk_scyn, fl_scyn, GRP_COLOR, 5Ch, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    FDEF fk_sblu, fl_sblu, GRP_COLOR, 5Dh, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1
    FDEF fk_smag, fl_smag, GRP_COLOR, 5Eh, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_COLOR, 1

    ; --- HDR (Group 2) ---
    FDEF fk_hdr, fl_hdr, GRP_HDR, VCP_HDR, KIND_ENUM, TBL_NEW, 0, 0FFFFh, 0, 0, 0, 10, OFFSET CH_HDR_MODES, OFFSET fn_hdr, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 2
    FDEF fk_hdr, fl_hdr, GRP_HDR, VCP_HDR_LEGACY, KIND_ENUM, TBL_LEGACY, 0, 0FFFFh, 0, 0, 0, 10, OFFSET CH_HDR_MODES, OFFSET fn_hdr, 0,0,0,0, 0,0, 1Fh, PAGE_PICTURE, 2

    ; --- GAMING (Group 3) ---
    FDEF fk_vrr, fl_vrr, GRP_GAMING, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, FF_NON_PROART, 0FFFFh, 0001h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_GAMING, 3
    FDEF fk_od, fl_od, GRP_GAMING, 0E0h, KIND_CONTINUOUS, TBL_ANY, FF_HIDE_OLED, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_GAMING, 3
    FDEF fk_elmb, fl_elmb, GRP_GAMING, 0EEh, KIND_ENUM, TBL_NEW, FF_GAMING_ONLY, 0FFFFh, 0, 0, 1, 2, OFFSET CH_OFF_ON, OFFSET fn_elmb, 0,0,0,0, 1Eh,0, 1Fh, PAGE_GAMING, 3

    ; --- GAMEPLUS (Group 4) ---
    FDEF fk_xhair, fl_xhair, GRP_GAMEPLUS, 0E3h, KIND_ENUM, TBL_ANY, FF_NON_PROART, 0FFFFh, 0, 0, 0, 13, OFFSET CH_CROSSHAIRS, 0, 0,0,0,0, 0,0, 1Fh, PAGE_GAMING, 4
    FDEF fk_timer, fl_timer, GRP_GAMEPLUS, 0E4h, KIND_ENUM, TBL_ANY, FF_NON_PROART, 0FFFFh, 0, 0, 0, 6, OFFSET CH_TIMER, 0, 0,0,0,0, 0,0, 1Fh, PAGE_GAMING, 4
    FDEF fk_align, fl_align, GRP_GAMEPLUS, 0E7h, KIND_ENUM, TBL_ANY, FF_NON_PROART, 0FFFFh, 0, 0, 0, 2, OFFSET CH_OFF_ON, 0, 0,0,0,0, 0,0, 1Fh, PAGE_GAMING, 4
    FDEF fk_gppos, fl_gppos, GRP_GAMEPLUS, 0E8h, KIND_ACTION, TBL_ANY, FF_NON_PROART, 0FFFFh, 0, 0, 1, 4, OFFSET CH_GAMEPLUS_POS, 0, 0,0,0,0, 0FEh,0, 1Fh, PAGE_GAMING, 4
    FDEF fk_fps, fl_fps, GRP_GAMEPLUS, 0EAh, KIND_ENUM, TBL_ANY, FF_NON_PROART, 0FFFFh, 0, 0, 0, 3, OFFSET CH_FPS_COUNTER, 0, 0,0,0,0, 0,0, 1Fh, PAGE_GAMING, 4
    FDEF fk_sniper, fl_sniper, GRP_GAMEPLUS, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, FF_GAMING_ONLY, 0FFFFh, 0004h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_GAMING, 4

    ; --- OLED CARE (Group 5) ---
    FDEF fk_pcrem, fl_pcrem, GRP_OLED, 0F8h, KIND_ENUM, TBL_NEW, 0, 0FFFFh, 0, 0, 0, 4, OFFSET CH_OLED_REMINDER, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_scrmv, fl_scrmv, GRP_OLED, 0F9h, KIND_ENUM, TBL_NEW, 0, 0FFFFh, 0, 0, 0, 4, OFFSET CH_SCREEN_MOVE, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_pdist, fl_pdist, GRP_OLED, 0EDh, KIND_ENUM, TBL_ANY, FF_PACKED, 00FFh, 0, 3, 0, 5, OFFSET CH_PROX_DIST, OFFSET fn_pdist, 0500h,0A00h,0F00h,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_ptim, fl_ptim, GRP_OLED, 0EDh, KIND_ENUM, TBL_ANY, FF_PACKED, 0FF00h, 0, 3, 0, 3, OFFSET CH_PROX_TIMER, OFFSET fn_ptim, 0500h,0A00h,0F00h,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_scrdim, fl_scrdim, GRP_OLED, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, 0, 0FFFFh, 0008h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_logo, fl_logo, GRP_OLED, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, FF_NON_DOCK, 0FFFFh, 0020h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_unif, fl_unif, GRP_OLED, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, FF_NON_DOCK, 0FFFFh, 0040h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_taskbar, fl_taskbar, GRP_OLED, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, FF_NON_DOCK, 0FFFFh, 0800h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_bound, fl_bound, GRP_OLED, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, 0, 0FFFFh, 1000h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_outer, fl_outer, GRP_OLED, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, 0, 0FFFFh, 2000h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_global, fl_global, GRP_OLED, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, 0, 0FFFFh, 4000h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5
    FDEF fk_pclean, fl_pclean, GRP_OLED, VCP_TOGGLES, KIND_TOGGLE, TBL_NEW, FF_FORCE, 0FFFFh, 0010h, 0, 0, 0, 0, OFFSET fn_pclean, 0,0,0,0, 0,0, 1Fh, PAGE_OLED, 5

    ; --- INPUTS & PIP (Page Inputs, Groups 7/8) ---
    FDEF fk_input, fl_input, GRP_SYSTEM, VCP_INPUT_SOURCE, KIND_ENUM, TBL_ANY, 0, 00FFh, 0, 0, 0, 12, OFFSET CH_INPUTS_LO, 0, 0,0,0,0, 0,0, 1Fh, PAGE_INPUTS, 7
    FDEF fk_kvm, fl_kvm, GRP_SYSTEM, 0F3h, KIND_ENUM, TBL_ANY, 0, 0FFFFh, 0, 4, 0, 4, OFFSET CH_KVM, 0, 1,2,3,4, 0,0, 1Fh, PAGE_INPUTS, 7
    FDEF fk_pip, fl_pip, GRP_PIP, 0F4h, KIND_ENUM, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 6, OFFSET CH_PIP_MODES, 0, 0,0,0,0, 0,0, 1Fh, PAGE_INPUTS, 8
    FDEF fk_pipa, fl_pipa, GRP_PIP, 0F5h, KIND_ENUM, TBL_ANY, FF_PACKED, 00FFh, 0, 0, 0, 12, OFFSET CH_INPUTS_LO, 0, 0,0,0,0, 0,0, 1Fh, PAGE_INPUTS, 8
    FDEF fk_pipb, fl_pipb, GRP_PIP, 0F5h, KIND_ENUM, TBL_ANY, FF_PACKED, 0FF00h, 0, 0, 0, 12, OFFSET CH_INPUTS_HI, 0, 0,0,0,0, 0,0, 1Fh, PAGE_INPUTS, 8

    ; --- SYSTEM (Group 7) ---
    FDEF fk_vol, fl_vol, GRP_SYSTEM, VCP_VOLUME, KIND_CONTINUOUS, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_mute, fl_mute, GRP_SYSTEM, VCP_MUTE, KIND_ENUM, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 2, OFFSET CH_MUTE, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_lang, fl_lang, GRP_SYSTEM, VCP_OSD_LANGUAGE, KIND_ENUM, TBL_ANY, 0, 00FFh, 0, 0, 0, 14, OFFSET CH_LANGUAGES, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_psav, fl_psav, GRP_SYSTEM, 0E1h, KIND_ENUM, TBL_NEW, 0, 0FFFFh, 0, 0, 0, 2, OFFSET CH_POWER_SAVING, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_psav, fl_psav, GRP_SYSTEM, 0EEh, KIND_ENUM, TBL_LEGACY, 0, 0FFFFh, 0, 0, 0, 2, OFFSET CH_POWER_SAVING, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_pwrled, fl_pwrled, GRP_SYSTEM, VCP_SYSTEM_SWITCHES, KIND_TOGGLE, TBL_NEW, FF_GAMING_ONLY, 0FFFFh, 0001h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_pwrlk, fl_pwrlk, GRP_SYSTEM, VCP_SYSTEM_SWITCHES, KIND_TOGGLE, TBL_NEW, FF_GAMING_ONLY, 0FFFFh, 0002h, 0, 0, 0, 0, OFFSET fn_pwrlk, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_keylk, fl_keylk, GRP_SYSTEM, VCP_SYSTEM_SWITCHES, KIND_TOGGLE, TBL_NEW, FF_GAMING_ONLY, 0FFFFh, 0004h, 0, 0, 0, 0, OFFSET fn_keylk, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_autoin, fl_autoin, GRP_SYSTEM, VCP_SYSTEM_SWITCHES, KIND_TOGGLE, TBL_NEW, FF_GAMING_ONLY, 0FFFFh, 0010h, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_pwr, fl_pwr, GRP_SYSTEM, VCP_POWER_MODE, KIND_ENUM, TBL_ANY, FF_FORCE, 0FFFFh, 0, 0, 0, 3, OFFSET CH_POWER, OFFSET fn_pwr, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7
    FDEF fk_reset, fl_reset, GRP_SYSTEM, VCP_RESET_MODE, KIND_ACTION, TBL_ANY, FF_FORCE, 0FFFFh, 0, 0, 0, 1, OFFSET CH_RESET, OFFSET fn_reset, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 7

    ; --- OSD (Group 9) ---
    FDEF fk_osdtout, fl_osdtout, GRP_OSD, 0E9h, KIND_CONTINUOUS, TBL_NEW, (FF_PACKED OR FF_GAMING_ONLY), 00FFh, 0, 0, 1, 0, 0, 0, 0,0,0,0, 01h,0, 1Fh, PAGE_SYSTEM, 9
    FDEF fk_osdtr, fl_osdtr, GRP_OSD, 0E9h, KIND_CONTINUOUS, TBL_NEW, (FF_PACKED OR FF_GAMING_ONLY), 0FF00h, 0, 0, 1, 0, 0, 0, 0,0,0,0, 01h,0, 1Fh, PAGE_SYSTEM, 9
    FDEF fk_osds1, fl_osds1, GRP_OSD, 0FBh, KIND_ENUM, TBL_ANY, FF_PACKED, 0FF00h, 0, 0, 0, 14, OFFSET CH_SHORTCUTS_HI, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 9
    FDEF fk_osds2, fl_osds2, GRP_OSD, 0FBh, KIND_ENUM, TBL_ANY, FF_PACKED, 00FFh, 0, 0, 0, 14, OFFSET CH_SHORTCUTS_LO, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 9
    FDEF fk_osd, fl_osd, GRP_OSD, VCP_OSD_OPERATE, KIND_ACTION, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 12, OFFSET CH_OSD_KEYS, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 9

    ; --- INFO (Group 10) ---
    FDEF fk_usage, fl_usage, GRP_INFO, VCP_USAGE_HOURS, KIND_INFO, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 10
    FDEF fk_mcufw, fl_mcufw, GRP_INFO, VCP_MCU_FIRMWARE, KIND_INFO, TBL_ANY, FF_NON_DOCK, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 10
    FDEF fk_vcpver, fl_vcpver, GRP_INFO, VCP_TABLE_VERSION, KIND_INFO, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 10
    FDEF fk_fw, fl_fw, GRP_INFO, VCP_FIRMWARE, KIND_INFO, TBL_ANY, 0, 0FFFFh, 0, 0, 0, 0, 0, 0, 0,0,0,0, 0,0, 1Fh, PAGE_SYSTEM, 10

    CATALOG_TOTAL EQU ($ - g_catalog) / SIZEOF FEATURE_DEF
    g_catalog_count DWORD CATALOG_TOTAL

    g_hashes_ready  DWORD 0

.data?
    ; 256-slot open-addressed O(1) hash table for catalog lookup (stores catalog index + 1; 0 = empty)
    ALIGN 16
    g_cat_ht_key    QWORD 256 DUP(?)
    g_cat_ht_hash   DWORD 256 DUP(?)
    g_cat_ht_idx    WORD  256 DUP(?)

.code

; =============================================================================
; EDID 1.3/1.4 Zero-Alloc Parser
; =============================================================================
; edid_parse(rcx=data_ptr, rdx=len, r8=out_edid_ptr) -> eax=1 if valid else 0
; =============================================================================
PUBLIC edid_parse
edid_parse PROC
    cmp rdx, 128
    jb @invalid
    mov rax, 00FFFFFFFFFFFF00h
    cmp QWORD PTR [rcx], rax
    jne @invalid

    push rbx
    push rsi
    push rdi
    mov rsi, rcx
    mov rdi, r8

    ; Zero output struct (128 bytes = 8 XMMWORDs)
    pxor xmm0, xmm0
    movdqu XMMWORD PTR [rdi + 0], xmm0
    movdqu XMMWORD PTR [rdi + 16], xmm0
    movdqu XMMWORD PTR [rdi + 32], xmm0
    movdqu XMMWORD PTR [rdi + 48], xmm0
    movdqu XMMWORD PTR [rdi + 64], xmm0
    movdqu XMMWORD PTR [rdi + 80], xmm0
    movdqu XMMWORD PTR [rdi + 96], xmm0
    movdqu XMMWORD PTR [rdi + 112], xmm0

    mov DWORD PTR [rdi + EDID_DATA.edid_valid], 1

    ; Decode 3-letter PNP manufacturer ID from big-endian word at [rsi+8]
    movzx eax, WORD PTR [rsi + 8]
    xchg al, ah
    mov ecx, eax
    shr ecx, 10
    and ecx, 1Fh
    add cl, '@'
    mov BYTE PTR [rdi + EDID_DATA.edid_mfg + 0], cl
    mov ecx, eax
    shr ecx, 5
    and ecx, 1Fh
    add cl, '@'
    mov BYTE PTR [rdi + EDID_DATA.edid_mfg + 1], cl
    and eax, 1Fh
    add al, '@'
    mov BYTE PTR [rdi + EDID_DATA.edid_mfg + 2], al
    mov BYTE PTR [rdi + EDID_DATA.edid_mfg + 3], 0

    ; Parse 4 18-byte descriptors at offsets 54, 72, 90, 108
    lea rbx, [rsi + 54]
    mov r9d, 4
@desc_lp:
    cmp BYTE PTR [rbx + 0], 0
    jne @desc_next
    cmp BYTE PTR [rbx + 1], 0
    jne @desc_next
    cmp BYTE PTR [rbx + 2], 0
    jne @desc_next
    movzx eax, BYTE PTR [rbx + 3]
    cmp al, 0FCh
    je @is_name
    cmp al, 0FFh
    jne @desc_next
    lea r10, [rdi + EDID_DATA.edid_serial]
    jmp @copy_desc
@is_name:
    lea r10, [rdi + EDID_DATA.edid_name]
@copy_desc:
    ; Copy up to 13 bytes stopping at '\n' (0Ah) or NUL, then trim trailing spaces
    xor ecx, ecx
@cp_lp:
    cmp ecx, 13
    jae @trim_desc
    mov al, BYTE PTR [rbx + 5 + rcx]
    cmp al, 0Ah
    je @trim_desc
    test al, al
    jz @trim_desc
    mov BYTE PTR [r10 + rcx], al
    inc ecx
    jmp @cp_lp
@trim_desc:
    test ecx, ecx
    jz @nul_desc
    mov al, BYTE PTR [r10 + rcx - 1]
    cmp al, ' '
    je @tr_dec
    cmp al, 0Dh
    je @tr_dec
    cmp al, 09h
    je @tr_dec
    jmp @nul_desc
@tr_dec:
    dec ecx
    jmp @trim_desc
@nul_desc:
    mov BYTE PTR [r10 + rcx], 0
@desc_next:
    add rbx, 18
    dec r9d
    jnz @desc_lp

    pop rdi
    pop rsi
    pop rbx
    mov eax, 1
    ret
@invalid:
    xor eax, eax
    ret
edid_parse ENDP

; =============================================================================
; MCCS Capabilities Single-Pass Zero-Alloc Parser
; =============================================================================
; caps_parse(rcx=raw_str, rdx=raw_len, r8=out_caps_ptr) -> eax=count of VCP codes
; =============================================================================
PUBLIC caps_parse
caps_parse PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 48         ; 7 pushes(56)+8+48 = 112 (16-aligned)

    mov rsi, rcx        ; raw_str
    mov r12, rdx        ; raw_len
    mov rdi, r8         ; out_caps_ptr

    ; Zero presence mask (32 bytes), pool_len, valid
    pxor xmm0, xmm0
    movdqu XMMWORD PTR [rdi + 0], xmm0
    movdqu XMMWORD PTR [rdi + 16], xmm0
    mov DWORD PTR [rdi + CAPS_DATA.caps_pool_len], 0
    mov DWORD PTR [rdi + CAPS_DATA.caps_valid], 1

    ; Fast inline 32-bit scan for "vcp(" case-insensitively!
    cmp r12, 4
    jb @done_zero
    lea rcx, [r12 - 3]
    xor eax, eax
@find_vcp:
    mov edx, DWORD PTR [rsi + rax]
    or edx, 00202020h           ; lowercase bytes 0..2, keep byte 3 '(' intact
    cmp edx, 28706376h          ; 'v','c','p','(' in little-endian
    je @found_vcp
    inc rax
    cmp rax, rcx
    jb @find_vcp
    jmp @done_zero

@found_vcp:
    lea rsi, [rsi + rax + 4]
    sub r12, rax
    sub r12, 4
    mov r13, r12                ; remaining len after "vcp("

    ; Single-pass VCP section parser (stops at closing ')' of vcp(...)!)
    lea r14, g_hex_lut
    xor rbx, rbx                ; i = 0
    xor r15d, r15d              ; pool_len = 0

@tok_lp:
    cmp rbx, r13
    jae @parse_done
    movzx eax, BYTE PTR [rsi + rbx]
    cmp al, ')'
    je @parse_done              ; matching closing paren of vcp(...)!
    cmp al, ' '
    ja @chk_tok_open
    inc rbx
    jmp @tok_lp
@chk_tok_open:
    cmp al, '('
    jne @read_code
    inc rbx
    jmp @tok_lp

@read_code:
    ; Parse 1..2 hex digits for VCP code
    xor ecx, ecx                ; val = 0
    xor edx, edx                ; digits = 0
    mov r8d, 1                  ; valid_hex = 1
@rc_lp:
    cmp rbx, r13
    jae @rc_end
    movzx eax, BYTE PTR [rsi + rbx]
    movzx r9d, BYTE PTR [r14 + rax]
    cmp r9b, 0FFh
    je @rc_nonhex
    shl ecx, 4
    or ecx, r9d
    inc edx
    inc rbx
    jmp @rc_lp
@rc_nonhex:
    cmp al, ' '
    jbe @rc_end
    cmp al, '('
    je @rc_end
    cmp al, ')'
    je @rc_end
    xor r8d, r8d
    inc rbx
    jmp @rc_lp

@rc_end:
    test r8d, r8d
    jz @skip_bad_paren
    test edx, edx
    jz @skip_bad_paren
    cmp edx, 2
    ja @skip_bad_paren

    ; Valid VCP code in ecx (0..255)!
    mov r9d, ecx                ; r9d = vcp code
    mov r10d, r15d              ; r10d = val_start

    ; Skip spaces before optional '('
@sp_bp:
    cmp rbx, r13
    jae @store_code
    movzx eax, BYTE PTR [rsi + rbx]
    cmp al, ' '
    ja @chk_open
    inc rbx
    jmp @sp_bp
@chk_open:
    cmp al, '('
    jne @store_code
    inc rbx                     ; consume '('

    ; Read values until ')'
@val_lp:
    cmp rbx, r13
    jae @store_code
    movzx eax, BYTE PTR [rsi + rbx]
    cmp al, ' '
    jbe @v_sp
    cmp al, ')'
    jne @v_num
    inc rbx                     ; consume ')'
    jmp @store_code
@v_sp:
    inc rbx
    jmp @val_lp

@v_num:
    xor ecx, ecx                ; v = 0
    xor edx, edx                ; d = 0
    mov r8d, 1                  ; ok = 1
@vn_lp:
    cmp rbx, r13
    jae @vn_end
    movzx eax, BYTE PTR [rsi + rbx]
    movzx r11d, BYTE PTR [r14 + rax]
    cmp r11b, 0FFh
    je @vn_nonhex
    shl ecx, 4
    or ecx, r11d
    inc edx
    inc rbx
    jmp @vn_lp
@vn_nonhex:
    cmp al, ' '
    jbe @vn_end
    cmp al, ')'
    je @vn_end
    cmp al, '('
    je @vn_end
    xor r8d, r8d
    inc rbx
    jmp @vn_lp
@vn_end:
    cmp rbx, r13
    jae @vn_push
    cmp BYTE PTR [rsi + rbx], '('
    jne @vn_push
    inc rbx
@vn_push:
    test r8d, r8d
    jz @val_lp
    test edx, edx
    jz @val_lp
    cmp edx, 4
    ja @val_lp
    cmp r15d, 512
    jae @val_lp
    mov WORD PTR [rdi + CAPS_DATA.caps_pool + r15 * 2], cx
    inc r15d
    jmp @val_lp

@store_code:
    ; Fast register shift-and-OR (avoids slow microcoded memory BTS!)
    mov eax, r9d
    shr eax, 6
    mov ecx, r9d
    mov edx, 1
    shl rdx, cl
    or QWORD PTR [rdi + rax * 8], rdx
    ; Pack range: low16 = val_start (r10d), hi16 = (r15d - r10d)
    mov eax, r15d
    sub eax, r10d
    shl eax, 16
    or eax, r10d
    mov DWORD PTR [rdi + CAPS_DATA.caps_ranges + r9 * 4], eax
    jmp @tok_lp

@skip_bad_paren:
    cmp rbx, r13
    jae @parse_done
    cmp BYTE PTR [rsi + rbx], ' '
    ja @sbp_chk
    inc rbx
    jmp @skip_bad_paren
@sbp_chk:
    cmp BYTE PTR [rsi + rbx], '('
    jne @tok_lp
    inc rbx
@sbp_lp:
    cmp rbx, r13
    jae @parse_done
    cmp BYTE PTR [rsi + rbx], ')'
    je @sbp_end
    inc rbx
    jmp @sbp_lp
@sbp_end:
    inc rbx
    jmp @tok_lp

@parse_done:
    mov DWORD PTR [rdi + CAPS_DATA.caps_pool_len], r15d
    ; Popcount total VCP codes present
    popcnt rax, QWORD PTR [rdi + 0]
    popcnt rcx, QWORD PTR [rdi + 8]
    add rax, rcx
    popcnt rcx, QWORD PTR [rdi + 16]
    add rax, rcx
    popcnt rcx, QWORD PTR [rdi + 24]
    add rax, rcx
    jmp @ret
@done_zero:
    xor eax, eax
@ret:
    add rsp, 48
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
caps_parse ENDP

; -----------------------------------------------------------------------------
; caps_has(rcx=caps_ptr, edx=code_u8) -> eax=1 if present else 0
; -----------------------------------------------------------------------------
PUBLIC caps_has
caps_has PROC
    movzx edx, dl
    xor eax, eax
    bt QWORD PTR [rcx + CAPS_DATA.caps_present], rdx
    setc al
    ret
caps_has ENDP

; -----------------------------------------------------------------------------
; caps_values(rcx=caps_ptr, edx=code_u8, r8=out_len_ptr) -> rax=WORD* or 0 if not present
; -----------------------------------------------------------------------------
PUBLIC caps_values
caps_values PROC
    movzx edx, dl
    bt QWORD PTR [rcx + CAPS_DATA.caps_present], rdx
    jnc @not_pres
    mov eax, DWORD PTR [rcx + CAPS_DATA.caps_ranges + rdx * 4]
    mov r9d, eax
    shr r9d, 16         ; len
    and eax, 0FFFFh     ; start
    test r8, r8
    jz @no_len
    mov DWORD PTR [r8], r9d
@no_len:
    lea rax, [rcx + CAPS_DATA.caps_pool + rax * 2]
    ret
@not_pres:
    test r8, r8
    jz @ret0
    mov DWORD PTR [r8], 0
@ret0:
    xor eax, eax
    ret
caps_values ENDP

; -----------------------------------------------------------------------------
; caps_contains_val(rcx=caps_ptr, edx=code_u8, r8d=val_u16) -> eax=1/0
; -----------------------------------------------------------------------------
PUBLIC caps_contains_val
caps_contains_val PROC
    movzx edx, dl
    bt QWORD PTR [rcx + CAPS_DATA.caps_present], rdx
    jnc @no
    mov eax, DWORD PTR [rcx + CAPS_DATA.caps_ranges + rdx * 4]
    mov r9d, eax
    shr r9d, 16         ; len
    test r9d, r9d
    jz @no
    and eax, 0FFFFh
    lea r10, [rcx + CAPS_DATA.caps_pool + rax * 2]
    xor eax, eax
@lp:
    cmp WORD PTR [r10 + rax * 2], r8w
    je @yes
    inc eax
    cmp eax, r9d
    jb @lp
@no:
    xor eax, eax
    ret
@yes:
    mov eax, 1
    ret
caps_contains_val ENDP

; =============================================================================
; Model & Product Line Classification
; =============================================================================

; bare_model(rcx=str) -> rax=ptr after optional "ASUS " or "ROG " prefix
PUBLIC bare_model
bare_model PROC
@ltrim:
    movzx eax, BYTE PTR [rcx]
    cmp al, ' '
    je @lt_n
    cmp al, 9
    je @lt_n
    jmp @chk_asus
@lt_n:
    inc rcx
    jmp @ltrim
@chk_asus:
    ; Check "ASUS " (5 chars)
    mov eax, DWORD PTR [rcx]
    or eax, 20202020h
    cmp eax, 'susa'     ; little-endian "asus"
    jne @chk_rog
    cmp BYTE PTR [rcx + 4], ' '
    jne @chk_rog
    add rcx, 5
    jmp @skip_sp2
@chk_rog:
    ; Check "ROG " (4 chars)
    movzx eax, BYTE PTR [rcx]
    or al, 20h
    cmp al, 'r'
    jne @done
    movzx eax, BYTE PTR [rcx + 1]
    or al, 20h
    cmp al, 'o'
    jne @done
    movzx eax, BYTE PTR [rcx + 2]
    or al, 20h
    cmp al, 'g'
    jne @done
    cmp BYTE PTR [rcx + 3], ' '
    jne @done
    add rcx, 4
@skip_sp2:
    cmp BYTE PTR [rcx], ' '
    jne @done
    inc rcx
    jmp @skip_sp2
@done:
    mov rax, rcx
    ret
bare_model ENDP

; product_line_from_model(rcx=model_str) -> eax=PL_*
PUBLIC product_line_from_model
product_line_from_model PROC
    call bare_model
    mov rcx, rax
    ; Measure length (need >= 5)
    xor edx, edx
@len:
    cmp BYTE PTR [rcx + rdx], 0
    je @len_done
    inc edx
    jmp @len
@len_done:
    cmp edx, 5
    jb @unk
    ; Check "_d" (dock -> Gaming)
    xor r8d, r8d
    dec edx
@dk_lp:
    cmp r8d, edx
    jae @chk_pfx
    cmp BYTE PTR [rcx + r8], '_'
    jne @dk_n
    mov al, BYTE PTR [rcx + r8 + 1]
    or al, 20h
    cmp al, 'd'
    je @gaming
@dk_n:
    inc r8d
    jmp @dk_lp
@chk_pfx:
    movzx eax, BYTE PTR [rcx]
    or al, 20h
    movzx r8d, BYTE PTR [rcx + 1]
    or r8b, 20h
    cmp al, 'v'
    je @pfx_v
    cmp al, 'p'
    je @pfx_p
    cmp al, 'x'
    je @pfx_x
    cmp al, 'b'
    je @pfx_b
    cmp al, 'm'
    je @pfx_m
    jmp @unk
@pfx_v:
    cmp r8b, 'g'
    je @gaming
    cmp r8b, 'x'
    je @main
    cmp r8b, 'p'
    je @main
    cmp r8b, 'y'
    je @main
    cmp r8b, 'z'
    je @main
    cmp r8b, 'u'
    je @main
    cmp r8b, 'a'
    je @main
    cmp r8b, 't'
    je @main
    jmp @unk
@pfx_p:
    cmp r8b, 'g'
    je @gaming
    cmp r8b, 'a'
    je @proart
    cmp r8b, 'q'
    je @proart
    jmp @unk
@pfx_x:
    cmp r8b, 'g'
    je @gaming
    jmp @unk
@pfx_b:
    cmp r8b, 'e'
    je @main
    jmp @unk
@pfx_m:
    cmp r8b, 'b'
    je @port
    cmp r8b, 'q'
    je @port
    jmp @unk
@gaming:
    mov eax, PL_GAMING
    ret
@main:
    mov eax, PL_MAINSTREAM
    ret
@port:
    mov eax, PL_PORTABLE
    ret
@proart:
    mov eax, PL_PROART
    ret
@unk:
    mov eax, PL_UNKNOWN
    ret
product_line_from_model ENDP

; model_is_oled(rcx=model_str) -> eax=1/0
PUBLIC model_is_oled
model_is_oled PROC
    push rbx
    sub rsp, 32
    call bare_model
    mov rbx, rax
    mov rcx, rbx
    call asm_strlen
    mov rdx, rax
    push rdx
    mov rcx, rbx
    lea r8, s_mq
    mov r9d, 2
    call asm_contains_ci
    pop rdx
    cmp rax, -1
    jne @yes
    cmp rdx, 7
    jb @no
    movzx eax, BYTE PTR [rbx]
    or al, 20h
    movzx ecx, BYTE PTR [rbx + 1]
    or cl, 20h
    cmp cl, 'g'
    jne @no
    cmp al, 'v'
    je @chk6
    cmp al, 'p'
    je @chk6
    cmp al, 'x'
    jne @no
@chk6:
    movzx eax, BYTE PTR [rbx + 6]
    or al, 20h
    cmp al, 'd'
    je @yes
    cmp al, 'w'
    je @yes
@no:
    xor eax, eax
    add rsp, 32
    pop rbx
    ret
@yes:
    mov eax, 1
    add rsp, 32
    pop rbx
    ret
model_is_oled ENDP

; is_asus_vendor(ecx=vcp_ef_cur_u16) -> eax=1/0
PUBLIC is_asus_vendor
is_asus_vendor PROC
    cmp ecx, 1Ah
    je @yes
    cmp ecx, 55h
    jb @no
    cmp ecx, 58h
    jbe @yes
    cmp ecx, 66h
    jb @no
    cmp ecx, 69h
    jbe @yes
    cmp ecx, 77h
    jb @no
    cmp ecx, 7Ah
    jbe @yes
    cmp ecx, 88h
    jb @no
    cmp ecx, 8Bh
    jbe @yes
    cmp ecx, 99h
    jb @no
    cmp ecx, 9Ch
    jbe @yes
    cmp ecx, 0A0h
    jb @no
    cmp ecx, 0A3h
    jbe @yes
    cmp ecx, 0B1h
    jb @no
    cmp ecx, 0B4h
    jbe @yes
    cmp ecx, 0C2h
    jb @no
    cmp ecx, 0C5h
    jbe @yes
    cmp ecx, 0D3h
    jb @no
    cmp ecx, 0D6h
    jbe @yes
    cmp ecx, 0E4h
    jb @no
    cmp ecx, 0E7h
    jbe @yes
    cmp ecx, 0F5h
    jb @no
    cmp ecx, 0F8h
    jbe @yes
@no:
    xor eax, eax
    ret
@yes:
    mov eax, 1
    ret
is_asus_vendor ENDP

; is_private_vcp(ecx=code_u8) -> eax=1/0
PUBLIC is_private_vcp
is_private_vcp PROC
    movzx ecx, cl
    cmp ecx, VCP_MODE
    je @yes
    cmp ecx, 0E0h
    jb @no
    cmp ecx, 0FDh
    jbe @yes
@no:
    xor eax, eax
    ret
@yes:
    mov eax, 1
    ret
is_private_vcp ENDP

; =============================================================================
; Catalog Hash Table Init & O(1) Lookup
; =============================================================================
PUBLIC catalog_init
catalog_init PROC
    cmp DWORD PTR g_hashes_ready, 0
    jne @ret
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 32

    lea rcx, g_cat_ht_idx
    mov edx, 512
    call asm_zero

    xor ebx, ebx
    mov edi, DWORD PTR g_catalog_count
    lea rsi, g_catalog
    lea r13, g_cat_ht_idx
    lea r14, g_cat_ht_key
    lea r15, g_cat_ht_hash
@lp:
    cmp ebx, edi
    jae @done
    mov rax, rbx
    imul rax, rax, SIZEOF FEATURE_DEF
    lea r12, [rsi + rax]
    mov rcx, QWORD PTR [r12 + FEATURE_DEF.fdef_key]
    call asm_fnv1a_ci
    mov DWORD PTR [r12 + FEATURE_DEF.fdef_key_hash], eax
    ; Insert into 256-slot open-addressed table (first occurrence wins)
    mov r8d, eax
    and r8d, 0FFh
@probe:
    cmp WORD PTR [r13 + r8 * 2], 0
    je @insert
    mov r9, QWORD PTR [r14 + r8 * 8]
    cmp r9, QWORD PTR [r12 + FEATURE_DEF.fdef_key]
    je @next
    inc r8d
    and r8d, 0FFh
    jmp @probe
@insert:
    mov r9, QWORD PTR [r12 + FEATURE_DEF.fdef_key]
    mov QWORD PTR [r14 + r8 * 8], r9
    mov DWORD PTR [r15 + r8 * 4], eax
    lea edx, [ebx + 1]
    mov WORD PTR [r13 + r8 * 2], dx
@next:
    inc ebx
    jmp @lp
@done:
    mov DWORD PTR g_hashes_ready, 1
    add rsp, 32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
@ret:
    ret
catalog_init ENDP

; -----------------------------------------------------------------------------
; monitor_feature_lookup(rcx=mon_ptr, rdx=key_str) -> rax=LIVE_FEAT* or 0
; O(1)-hashed scan over monitor's live features!
; -----------------------------------------------------------------------------
PUBLIC monitor_feature_lookup
monitor_feature_lookup PROC
    push rbx
    push rsi
    push rdi
    sub rsp, 32
    mov rsi, rcx        ; mon
    mov rdi, rdx        ; key

    ; Inline FNV-1a ASCII case-insensitive hash (zero call overhead!)
    mov eax, 811C9DC5h
    mov rcx, rdi
    test rcx, rcx
    jz @not_found
@h_lp:
    movzx edx, BYTE PTR [rcx]
    test dl, dl
    jz @h_done
    lea r8d, [edx - 'A']
    cmp r8d, 26
    jae @h_lo
    or dl, 20h
@h_lo:
    xor eax, edx
    imul eax, eax, 01000193h
    inc rcx
    jmp @h_lp
@h_done:
    mov ebx, eax        ; target hash
    mov r8d, eax
    and r8d, 0FFh       ; slot

@probe:
    movzx r9d, BYTE PTR [rsi + MONITOR_REC.mon_feat_ht + r8]
    test r9d, r9d
    jz @not_found
    dec r9d
    shl r9, 7
    lea r10, [rsi + MONITOR_REC.mon_feats + r9]
    mov r11, QWORD PTR [r10 + LIVE_FEAT.lf_def]
    cmp DWORD PTR [r11 + FEATURE_DEF.fdef_key_hash], ebx
    jne @next_slot
    ; Verify exact CI string match
    mov rcx, QWORD PTR [r11 + FEATURE_DEF.fdef_key]
    mov rdx, rdi
@cmp_lp:
    movzx eax, BYTE PTR [rcx]
    movzx r9d, BYTE PTR [rdx]
    lea r11d, [eax - 'A']
    cmp r11d, 26
    jae @c1
    or al, 20h
@c1:
    lea r11d, [r9d - 'A']
    cmp r11d, 26
    jae @c2
    or r9b, 20h
@c2:
    cmp al, r9b
    jne @next_slot
    test al, al
    jz @found
    inc rcx
    inc rdx
    jmp @cmp_lp
@found:
    mov rax, r10
    add rsp, 32
    pop rdi
    pop rsi
    pop rbx
    ret
@next_slot:
    inc r8d
    and r8d, 0FFh
    jmp @probe
@not_found:
    xor eax, eax
    add rsp, 32
    pop rdi
    pop rsi
    pop rbx
    ret
monitor_feature_lookup ENDP

; -----------------------------------------------------------------------------
; choice_is_declared(rcx=fdef_ptr, edx=raw_u16, r8=vals_ptr, r9d=vals_len) -> eax=1/0
; -----------------------------------------------------------------------------
choice_is_declared PROC
    test r9d, r9d
    jz @yes             ; empty declared list => allow all
    ; Direct match
    xor eax, eax
@lp1:
    cmp WORD PTR [r8 + rax * 2], dx
    je @yes
    inc eax
    cmp eax, r9d
    jb @lp1
    ; Check HDR special group matching (code == 0xE2 or 0xF8)
    movzx eax, BYTE PTR [rcx + FEATURE_DEF.fdef_code]
    cmp al, VCP_HDR
    je @hdr_chk
    cmp al, VCP_HDR_LEGACY
    je @hdr_chk
    ; Check high byte mask 0xFF00
    cmp WORD PTR [rcx + FEATURE_DEF.fdef_mask], 0FF00h
    jne @chk_lo
    mov r10d, edx
    shr r10d, 8
    xor eax, eax
@lp_hi:
    cmp WORD PTR [r8 + rax * 2], r10w
    je @yes
    inc eax
    cmp eax, r9d
    jb @lp_hi
    jmp @no
@chk_lo:
    cmp WORD PTR [rcx + FEATURE_DEF.fdef_mask], 00FFh
    jne @no
    mov r10d, edx
    and r10d, 0FFh
    xor eax, eax
@lp_lo:
    cmp WORD PTR [r8 + rax * 2], r10w
    je @yes
    inc eax
    cmp eax, r9d
    jb @lp_lo
    jmp @no
@hdr_chk:
    ; Check if declared has group headers (>0xFF with lo==0)
    xor r10d, r10d      ; has_groups
    xor eax, eax
@hg_lp:
    movzx r11d, WORD PTR [r8 + rax * 2]
    cmp r11d, 0FFh
    jbe @hg_n
    test r11b, r11b
    jnz @hg_n
    mov r10d, 1
    jmp @hg_done
@hg_n:
    inc eax
    cmp eax, r9d
    jb @hg_lp
@hg_done:
    movzx r11d, dl      ; lo
    mov eax, edx
    and eax, 0FF00h     ; grp
    test r10d, r10d
    jz @hdr_lo_only
    test eax, eax
    jz @hdr_lo_only
    ; Need both grp and lo in declared
    xor r10d, r10d
@h_grp:
    cmp WORD PTR [r8 + r10 * 2], ax
    je @hdr_lo_only
    inc r10d
    cmp r10d, r9d
    jb @h_grp
    jmp @no
@hdr_lo_only:
    xor r10d, r10d
@h_lo:
    cmp WORD PTR [r8 + r10 * 2], r11w
    je @yes
    inc r10d
    cmp r10d, r9d
    jb @h_lo
@no:
    xor eax, eax
    ret
@yes:
    mov eax, 1
    ret
choice_is_declared ENDP

; =============================================================================
; Build Supported Features List for a Monitor (Zero Heap Allocations!)
; =============================================================================
; monitor_build_features(rcx=mon_ptr) -> eax=count of supported features
; =============================================================================
PUBLIC monitor_build_features
monitor_build_features PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 48         ; 7 pushes(56)+8+48 = 112 (16-aligned)

    mov rsi, rcx        ; mon
    cmp DWORD PTR g_hashes_ready, 0
    jne @h_ok
    call catalog_init
@h_ok:
    ; Zero 256-byte O(1) lookup table using 16 SSE stores!
    pxor xmm0, xmm0
    lea rdi, [rsi + MONITOR_REC.mon_feat_ht]
    xor eax, eax
@z_ht:
    movdqu XMMWORD PTR [rdi + rax], xmm0
    movdqu XMMWORD PTR [rdi + rax + 16], xmm0
    add eax, 32
    cmp eax, 256
    jb @z_ht

    ; Determine table: new_table vs legacy
    xor r12d, r12d      ; out_cnt = 0
    xor ebx, ebx        ; cat_idx = 0
    mov r13d, DWORD PTR g_catalog_count

@cat_lp:
    cmp ebx, r13d
    jae @done
    cmp r12d, MAX_MON_FEATS
    jae @done
    mov rax, rbx
    imul rax, rax, SIZEOF FEATURE_DEF
    lea r14, g_catalog
    add r14, rax        ; r14 = FEATURE_DEF*

    ; 1. Table check
    movzx eax, BYTE PTR [r14 + FEATURE_DEF.fdef_table]
    test al, al
    jz @tbl_ok
    cmp al, TBL_NEW
    jne @chk_leg
    cmp BYTE PTR [rsi + MONITOR_REC.mon_new_table], 0
    je @next_cat
    jmp @tbl_ok
@chk_leg:
    cmp al, TBL_LEGACY
    jne @next_cat
    cmp BYTE PTR [rsi + MONITOR_REC.mon_new_table], 0
    jne @next_cat
@tbl_ok:

    ; 2. Flags check (gaming_only, proart_only, non_proart, non_dock, hide_oled)
    movzx eax, BYTE PTR [r14 + FEATURE_DEF.fdef_flags]
    test al, al
    jz @flags_done
    test al, FF_HIDE_OLED
    jz @f1
    cmp BYTE PTR [rsi + MONITOR_REC.mon_is_oled], 0
    jne @next_cat
@f1:
    test al, FF_GAMING_ONLY
    jz @f2
    cmp DWORD PTR [rsi + MONITOR_REC.mon_line], PL_GAMING
    jne @next_cat
    cmp BYTE PTR [rsi + MONITOR_REC.mon_is_dock], 0
    jne @next_cat
@f2:
    test al, FF_PROART_ONLY
    jz @f3
    cmp DWORD PTR [rsi + MONITOR_REC.mon_line], PL_PROART
    jne @next_cat
@f3:
    test al, FF_NON_PROART
    jz @f4
    cmp DWORD PTR [rsi + MONITOR_REC.mon_line], PL_PROART
    je @next_cat
@f4:
    test al, FF_NON_DOCK
    jz @flags_done
    cmp BYTE PTR [rsi + MONITOR_REC.mon_is_dock], 0
    jne @next_cat
@flags_done:

    ; 3. Inline Private VCP check: requires ASUS monitor
    movzx ecx, BYTE PTR [r14 + FEATURE_DEF.fdef_code]
    cmp cl, VCP_MODE
    je @is_priv
    cmp cl, 0E0h
    jb @caps_chk
    cmp cl, 0FDh
    ja @caps_chk
@is_priv:
    cmp BYTE PTR [rsi + MONITOR_REC.mon_is_asus], 0
    je @next_cat

@caps_chk:
    ; 4. Inline Capabilities check (if caps_valid) using fast register BT!
    xor r15, r15
    xor edx, edx
    cmp DWORD PTR [rsi + MONITOR_REC.mon_caps + CAPS_DATA.caps_valid], 0
    je @add_feat
    mov eax, ecx
    shr eax, 6
    mov r8, QWORD PTR [rsi + MONITOR_REC.mon_caps + CAPS_DATA.caps_present + rax * 8]
    bt r8, rcx
    jnc @next_cat
    mov eax, DWORD PTR [rsi + MONITOR_REC.mon_caps + CAPS_DATA.caps_ranges + rcx * 4]
    mov edx, eax
    shr edx, 16                 ; edx = vals_len
    and eax, 0FFFFh             ; eax = start
    lea r15, [rsi + MONITOR_REC.mon_caps + CAPS_DATA.caps_pool + rax * 2]

    ; Toggle bit check when caps lists 1 bitmask value (e.g. FD(7879), FC(0C1F))
    cmp BYTE PTR [r14 + FEATURE_DEF.fdef_kind], KIND_TOGGLE
    jne @chk_need
    cmp edx, 1
    jne @chk_need
    movzx eax, WORD PTR [r15]
    test ax, WORD PTR [r14 + FEATURE_DEF.fdef_bit]
    jz @next_cat

@chk_need:
    movzx ecx, BYTE PTR [r14 + FEATURE_DEF.fdef_need_cnt]
    test ecx, ecx
    jz @chk_avoid
    xor r8d, r8d
@need_lp:
    movzx eax, WORD PTR [r14 + FEATURE_DEF.fdef_need + r8 * 2]
    xor r10d, r10d
@need_in:
    cmp r10d, edx
    jae @need_nxt
    cmp WORD PTR [r15 + r10 * 2], ax
    je @need_ok
    inc r10d
    jmp @need_in
@need_nxt:
    inc r8d
    cmp r8d, ecx
    jb @need_lp
    jmp @next_cat
@need_ok:

@chk_avoid:
    movzx ecx, BYTE PTR [r14 + FEATURE_DEF.fdef_avoid_cnt]
    test ecx, ecx
    jz @add_feat
    xor r8d, r8d
@av_lp:
    movzx eax, WORD PTR [r14 + FEATURE_DEF.fdef_avoid + r8 * 2]
    xor r10d, r10d
@av_in:
    cmp r10d, edx
    jae @av_nxt
    cmp WORD PTR [r15 + r10 * 2], ax
    je @next_cat
    inc r10d
    jmp @av_in
@av_nxt:
    inc r8d
    cmp r8d, ecx
    jb @av_lp

@add_feat:
    ; Populate mon_feats[r12d] (fast 32-byte header zero + NUL text!)
    mov rax, r12
    shl rax, 7                  ; * 128 (SIZEOF LIVE_FEAT)
    lea rdi, [rsi + MONITOR_REC.mon_feats + rax]
    pxor xmm0, xmm0
    movdqu XMMWORD PTR [rdi + 0], xmm0
    movdqu XMMWORD PTR [rdi + 16], xmm0
    mov BYTE PTR [rdi + LIVE_FEAT.lf_text], 0

    mov QWORD PTR [rdi + LIVE_FEAT.lf_def], r14
    mov BYTE PTR [rdi + LIVE_FEAT.lf_supported], 1
    mov BYTE PTR [rdi + LIVE_FEAT.lf_choice_idx], -1
    mov WORD PTR [rdi + LIVE_FEAT.lf_scale], 1

    ; Insert into O(1) mon_feat_ht!
    mov eax, DWORD PTR [r14 + FEATURE_DEF.fdef_key_hash]
    and eax, 0FFh
@ht_pr:
    cmp BYTE PTR [rsi + MONITOR_REC.mon_feat_ht + rax], 0
    je @ht_ins
    inc eax
    and eax, 0FFh
    jmp @ht_pr
@ht_ins:
    lea ecx, [r12d + 1]
    mov BYTE PTR [rsi + MONITOR_REC.mon_feat_ht + rax], cl

    ; Filter declared choices for Enum / Action (r15=vals_ptr, edx=vals_len already!)
    movzx ecx, WORD PTR [r14 + FEATURE_DEF.fdef_choice_cnt]
    test ecx, ecx
    jz @inc_cnt
    test edx, edx
    jnz @filter_ch
    ; Empty declared list => allow all choices directly in tight loop!
    cmp ecx, 40
    jbe @all_ok
    mov ecx, 40
@all_ok:
    xor eax, eax
@all_lp:
    mov BYTE PTR [rdi + LIVE_FEAT.lf_avail_idx + rax], al
    inc eax
    cmp eax, ecx
    jb @all_lp
    mov WORD PTR [rdi + LIVE_FEAT.lf_avail_cnt], cx
    jmp @inc_cnt

@filter_ch:
    mov DWORD PTR [rsp + 32], edx ; save vals_len
    xor r8d, r8d                  ; ci = 0
    xor r9d, r9d                  ; avail = 0
@ch_lp:
    cmp r8d, ecx
    jae @ch_done
    cmp r9d, 40
    jae @ch_done
    mov rax, r8
    imul rax, rax, SIZEOF CHOICE_DEF
    add rax, QWORD PTR [r14 + FEATURE_DEF.fdef_choices]
    mov edx, DWORD PTR [rax + CHOICE_DEF.ch_raw]
    ; Fast inline direct check before falling back to choice_is_declared!
    mov r10d, DWORD PTR [rsp + 32]
    xor eax, eax
@fast_ch:
    cmp WORD PTR [r15 + rax * 2], dx
    je @ch_keep
    inc eax
    cmp eax, r10d
    jb @fast_ch
    ; Slow path for masked / HDR group choices
    mov QWORD PTR [rsp + 40], rcx
    mov DWORD PTR [rsp + 24], r8d
    mov DWORD PTR [rsp + 28], r9d
    mov rcx, r14
    mov r8, r15
    mov r9d, r10d
    call choice_is_declared
    mov rcx, QWORD PTR [rsp + 40]
    mov r8d, DWORD PTR [rsp + 24]
    mov r9d, DWORD PTR [rsp + 28]
    test eax, eax
    jz @ch_nxt
@ch_keep:
    mov BYTE PTR [rdi + LIVE_FEAT.lf_avail_idx + r9], r8b
    inc r9d
@ch_nxt:
    inc r8d
    jmp @ch_lp
@ch_done:
    mov WORD PTR [rdi + LIVE_FEAT.lf_avail_cnt], r9w

@inc_cnt:
    inc r12d
@next_cat:
    inc ebx
    jmp @cat_lp

@done:
    mov DWORD PTR [rsi + MONITOR_REC.mon_feat_cnt], r12d
    mov eax, r12d
    add rsp, 48
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
monitor_build_features ENDP

; =============================================================================
; Feature Reading & Display Formatting (Exact Match to src/device/monitor.rs)
; =============================================================================
; feature_apply_vcp(rcx=mon_ptr, rdx=live_feat_ptr, r8d=raw_cur, r9d=raw_max)
; =============================================================================
PUBLIC feature_apply_vcp
feature_apply_vcp PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp, 48         ; 5 pushes(40)+8+48 = 96 (16-aligned)

    mov rsi, rcx        ; mon
    mov rdi, rdx        ; lf
    mov r12d, r8d       ; raw_cur
    mov r13d, r9d       ; raw_max
    mov rbx, QWORD PTR [rdi + LIVE_FEAT.lf_def]

    mov WORD PTR [rdi + LIVE_FEAT.lf_raw_cur], r12w
    mov WORD PTR [rdi + LIVE_FEAT.lf_raw_max], r13w
    mov WORD PTR [rdi + LIVE_FEAT.lf_current], r12w
    mov WORD PTR [rdi + LIVE_FEAT.lf_max], r13w
    mov BYTE PTR [rdi + LIVE_FEAT.lf_locked], LOCK_NONE
    mov BYTE PTR [rdi + LIVE_FEAT.lf_choice_idx], -1

    movzx eax, BYTE PTR [rbx + FEATURE_DEF.fdef_kind]
    cmp al, KIND_TOGGLE
    je @do_toggle
    cmp al, KIND_INFO
    je @do_info
    cmp al, KIND_ACTION
    je @done

    ; Lock detection (0xFE byte checks matching is_locked_vcp)
    movzx ecx, WORD PTR [rbx + FEATURE_DEF.fdef_mask]
    xor edx, edx        ; locked = 0
    ; Check packed continuous (e.g. 0xE9 OSD timeout/transparency)
    test BYTE PTR [rbx + FEATURE_DEF.fdef_flags], FF_PACKED
    jz @not_packed
    cmp al, KIND_CONTINUOUS
    jne @packed_enum
    ; Extract byte by mask (0x00FF or 0xFF00)
    cmp cx, 0FF00h
    jne @pk_lo
    shr r12d, 8
    shr r13d, 8
    jmp @pk_val
@pk_lo:
    and r12d, 0FFh
    and r13d, 0FFh
@pk_val:
    mov WORD PTR [rdi + LIVE_FEAT.lf_current], r12w
    mov WORD PTR [rdi + LIVE_FEAT.lf_max], r13w
    test r13d, r13d
    jz @set_locked
    cmp r13d, 0FEh
    je @set_locked
    cmp r12d, 0FEh
    je @set_locked
    jmp @fmt_cont
@packed_enum:
    cmp cx, 0FF00h
    jne @pke_lo
    mov eax, r12d
    shr eax, 8
    cmp eax, 0FEh
    je @set_locked
    jmp @do_enum
@pke_lo:
    cmp r12b, 0FEh
    je @set_locked
    jmp @do_enum

@not_packed:
    cmp al, KIND_CONTINUOUS
    jne @chk_enum_lock
    ; Continuous lock: max<=254 && (cur==0xFE || max==0xFE || (code!=HUE && max==0))
    cmp BYTE PTR [rbx + FEATURE_DEF.fdef_code], VCP_HUE
    jne @c_not_hue
    test r13d, r13d
    jnz @c_not_hue
    mov r13d, 100
    mov WORD PTR [rdi + LIVE_FEAT.lf_max], 100
@c_not_hue:
    cmp r13d, 254
    ja @fmt_cont
    cmp r12b, 0FEh
    je @set_locked
    cmp r13b, 0FEh
    je @set_locked
    test r13d, r13d
    jz @set_locked
    jmp @fmt_cont

@chk_enum_lock:
    ; Gamma special check
    cmp BYTE PTR [rbx + FEATURE_DEF.fdef_code], VCP_GAMMA
    jne @chk_hdr_lock
    test r13d, r13d
    jz @set_locked
    mov eax, r12d
    shr eax, 8
    cmp eax, 0FEh
    je @set_locked
    mov eax, r13d
    shr eax, 8
    cmp eax, 0FEh
    je @set_locked
    jmp @do_enum

@chk_hdr_lock:
    cmp BYTE PTR [rbx + FEATURE_DEF.fdef_code], VCP_HDR
    je @is_hdr_code
    cmp BYTE PTR [rbx + FEATURE_DEF.fdef_code], VCP_HDR_LEGACY
    jne @chk_gen_enum
@is_hdr_code:
    cmp r12b, 0FEh
    je @set_locked
    test r13d, r13d
    jz @set_locked
    test r12d, r12d
    jnz @do_enum
    ; HDR current == 0 -> NoHdrSignal
    mov BYTE PTR [rdi + LIVE_FEAT.lf_locked], LOCK_NO_HDR_SIGNAL
    jmp @do_enum

@chk_gen_enum:
    cmp r12b, 0FEh
    je @set_locked
    jmp @do_enum

@set_locked:
    mov BYTE PTR [rdi + LIVE_FEAT.lf_locked], LOCK_GENERIC
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    lea rdx, s_na_mode
    mov r8d, 56
    call asm_strcpy
    jmp @done

@fmt_cont:
    ; Check RGB Gain ColorTempNotUser lock
    movzx eax, BYTE PTR [rbx + FEATURE_DEF.fdef_code]
    cmp al, VCP_RED_GAIN
    je @chk_rgb_ct
    cmp al, VCP_GREEN_GAIN
    je @chk_rgb_ct
    cmp al, VCP_BLUE_GAIN
    jne @fmt_num
@chk_rgb_ct:
    cmp DWORD PTR [rsi + MONITOR_REC.mon_line], PL_PROART
    je @fmt_num
    cmp BYTE PTR [rsi + MONITOR_REC.mon_shadow_ok + VCP_COLOR_TEMP], 0
    je @fmt_num
    movzx eax, WORD PTR [rsi + MONITOR_REC.mon_shadow_cur + VCP_COLOR_TEMP * 2]
    cmp al, 0Bh         ; User color temp
    je @fmt_num
    mov BYTE PTR [rdi + LIVE_FEAT.lf_locked], LOCK_CT_NOT_USER
@fmt_num:
    mov ecx, r12d
    lea rdx, [rdi + LIVE_FEAT.lf_text]
    call asm_u32_to_str
    jmp @done

@do_toggle:
    movzx eax, WORD PTR [rbx + FEATURE_DEF.fdef_bit]
    test r12d, eax
    setnz cl
    mov BYTE PTR [rdi + LIVE_FEAT.lf_on], cl
    lea rdx, s_off
    test cl, cl
    jz @tg_cp
    lea rdx, s_on
@tg_cp:
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    mov r8d, 56
    call asm_strcpy
    jmp @done

@do_enum:
    ; Match choice in lf_avail_idx[] (fallback to full fdef_choices)
    movzx ecx, WORD PTR [rbx + FEATURE_DEF.fdef_mask]
    mov eax, r12d
    and eax, ecx        ; masked current
    movzx r8d, WORD PTR [rdi + LIVE_FEAT.lf_avail_cnt]
    xor r9d, r9d
@em_lp:
    cmp r9d, r8d
    jae @em_full
    movzx r10d, BYTE PTR [rdi + LIVE_FEAT.lf_avail_idx + r9]
    imul r10, r10, SIZEOF CHOICE_DEF
    add r10, QWORD PTR [rbx + FEATURE_DEF.fdef_choices]
    mov r11d, DWORD PTR [r10 + CHOICE_DEF.ch_raw]
    and r11d, ecx
    cmp r11d, eax
    jne @em_nxt
    mov BYTE PTR [rdi + LIVE_FEAT.lf_choice_idx], r9b
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    mov rdx, QWORD PTR [r10 + CHOICE_DEF.ch_label]
    mov r8d, 56
    call asm_strcpy
    jmp @chk_prox_lock
@em_nxt:
    inc r9d
    jmp @em_lp

@em_full:
    ; Fallback: search all fdef_choices for display label
    movzx r8d, WORD PTR [rbx + FEATURE_DEF.fdef_choice_cnt]
    xor r9d, r9d
@emf_lp:
    cmp r9d, r8d
    jae @em_unk
    mov r10, r9
    imul r10, r10, SIZEOF CHOICE_DEF
    add r10, QWORD PTR [rbx + FEATURE_DEF.fdef_choices]
    mov r11d, DWORD PTR [r10 + CHOICE_DEF.ch_raw]
    and r11d, ecx
    cmp r11d, eax
    jne @emf_nxt
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    mov rdx, QWORD PTR [r10 + CHOICE_DEF.ch_label]
    mov r8d, 56
    call asm_strcpy
    jmp @chk_prox_lock
@emf_nxt:
    inc r9d
    jmp @emf_lp

@em_unk:
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    lea rdx, s_unknown_hex
    mov r8d, 56
    call asm_strcpy
    mov ecx, r12d
    mov edx, 4
    lea r8, [rdi + LIVE_FEAT.lf_text + 2]
    call asm_u16_to_hex
@chk_prox_lock:
    ; If proximity-timer and low byte of 0xED == 0 -> LOCK_PROXIMITY_OFF
    cmp BYTE PTR [rbx + FEATURE_DEF.fdef_code], 0EDh
    jne @done
    cmp WORD PTR [rbx + FEATURE_DEF.fdef_mask], 0FF00h
    jne @done
    test r12b, r12b
    jnz @done
    mov BYTE PTR [rdi + LIVE_FEAT.lf_locked], LOCK_PROXIMITY_OFF
    jmp @done

@do_info:
    movzx eax, BYTE PTR [rbx + FEATURE_DEF.fdef_code]
    cmp al, VCP_USAGE_HOURS
    je @info_usage
    cmp al, VCP_FIRMWARE
    je @info_fw
    cmp al, VCP_MCU_FIRMWARE
    je @info_mcu
    mov ecx, r12d
    lea rdx, [rdi + LIVE_FEAT.lf_text]
    call asm_u32_to_str
    jmp @done

@info_usage:
    cmp r12d, 1
    jne @u_pl
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    lea rdx, s_1hour
    mov r8d, 56
    call asm_strcpy
    jmp @done
@u_pl:
    mov ecx, r12d
    lea rdx, [rdi + LIVE_FEAT.lf_text]
    call asm_u32_to_str
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    lea rdx, s_hours_sfx
    mov r8d, 56
    call asm_strcat
    jmp @done

@info_fw:
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    lea rdx, s_mcm
    mov r8d, 56
    call asm_strcpy
    mov ecx, r13d
    lea rdx, [rdi + LIVE_FEAT.lf_text + 3]
    call asm_u32_to_str
    jmp @done

@info_mcu:
    cmp r12d, 254
    jne @mcu_num
    lea rcx, [rdi + LIVE_FEAT.lf_text]
    lea rdx, s_none_str
    mov r8d, 56
    call asm_strcpy
    jmp @done
@mcu_num:
    mov ecx, r12d
    lea rdx, [rdi + LIVE_FEAT.lf_text]
    call asm_u32_to_str

@done:
    add rsp, 48
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
feature_apply_vcp ENDP

; -----------------------------------------------------------------------------
; monitor_compute_visible_pages(rcx=mon_ptr_or_0) -> eax=16-bit page mask
; Matches gui/src/state/page.rs compute_visible_mask!
; -----------------------------------------------------------------------------
PUBLIC monitor_compute_visible_pages
monitor_compute_visible_pages PROC
    ; Always visible: Picture(0), Profiles(9), HotKeys(10), Settings(12)
    mov eax, (1 SHL PAGE_PICTURE) OR (1 SHL PAGE_PROFILES) OR (1 SHL PAGE_HOTKEYS) OR (1 SHL PAGE_SETTINGS)
    test rcx, rcx
    jz @ret
    mov edx, DWORD PTR [rcx + MONITOR_REC.mon_feat_cnt]
    test edx, edx
    jz @ret
    lea r8, [rcx + MONITOR_REC.mon_feats]
    xor r9d, r9d
@lp:
    cmp r9d, edx
    jae @ret
    mov r10, QWORD PTR [r8 + LIVE_FEAT.lf_def]
    ; Skip hidden features (vcp-version, osd)
    movzx r11d, BYTE PTR [r10 + FEATURE_DEF.fdef_code]
    cmp r11b, VCP_TABLE_VERSION
    je @nxt
    cmp r11b, VCP_OSD_OPERATE
    je @nxt
    movzx ecx, BYTE PTR [r10 + FEATURE_DEF.fdef_page]
    bts eax, ecx
@nxt:
    add r8, SIZEOF LIVE_FEAT
    inc r9d
    jmp @lp
@ret:
    ret
monitor_compute_visible_pages ENDP

; -----------------------------------------------------------------------------
; monitor_count_changes(rcx=mon_ptr) -> eax=count of changed undoable features
; Also updates lf_changed on every LIVE_FEAT!
; -----------------------------------------------------------------------------
PUBLIC monitor_count_changes
monitor_count_changes PROC
    xor eax, eax
    test rcx, rcx
    jz @ret
    cmp BYTE PTR [rcx + MONITOR_REC.mon_comparing], 0
    jne @ret
    mov edx, DWORD PTR [rcx + MONITOR_REC.mon_feat_cnt]
    lea r8, [rcx + MONITOR_REC.mon_feats]
    xor r9d, r9d
@lp:
    cmp r9d, edx
    jae @ret
    mov BYTE PTR [r8 + LIVE_FEAT.lf_changed], 0
    cmp BYTE PTR [r8 + LIVE_FEAT.lf_has_base], 0
    je @nxt
    mov r10, QWORD PTR [r8 + LIVE_FEAT.lf_def]
    movzx r11d, BYTE PTR [r10 + FEATURE_DEF.fdef_kind]
    cmp r11b, KIND_CONTINUOUS
    je @chk_cur
    cmp r11b, KIND_TOGGLE
    je @chk_on
    cmp r11b, KIND_ENUM
    jne @nxt
    ; Compare masked raw value
    movzx r11d, WORD PTR [r10 + FEATURE_DEF.fdef_mask]
    movzx ecx, WORD PTR [r8 + LIVE_FEAT.lf_raw_cur]
    and ecx, r11d
    movzx r10d, WORD PTR [r8 + LIVE_FEAT.lf_base_raw]
    and r10d, r11d
    cmp ecx, r10d
    je @nxt
    jmp @is_chg
@chk_cur:
    mov cx, WORD PTR [r8 + LIVE_FEAT.lf_current]
    cmp cx, WORD PTR [r8 + LIVE_FEAT.lf_base_cur]
    je @nxt
    jmp @is_chg
@chk_on:
    mov cl, BYTE PTR [r8 + LIVE_FEAT.lf_on]
    cmp cl, BYTE PTR [r8 + LIVE_FEAT.lf_base_on]
    je @nxt
@is_chg:
    mov BYTE PTR [r8 + LIVE_FEAT.lf_changed], 1
    inc eax
@nxt:
    add r8, SIZEOF LIVE_FEAT
    inc r9d
    jmp @lp
@ret:
    ret
monitor_count_changes ENDP

END
