; =============================================================================
; AssemblyDisplay - WCAG 2.1 AA Themes (6 Modes), 12-Language i18n, Page Meta
; Exact color & localization parity with gui/src/theme/mod.rs & i18n.rs
; =============================================================================
OPTION CASEMAP:NONE

INCLUDE common.inc

.const
    ALIGN 4
    f_inv255    REAL4 0.00392156862745098   ; 1.0 / 255.0
    f_one       REAL4 1.0

    ; 5 Concrete Palettes (exact 0x00RRGGBB / 0xAARRGGBB from gui/src/theme/mod.rs)
    ; Note: accent_soft / accent_hover / love_soft / love_hover / backdrop store alpha in top byte 0xAARRGGBB!
    ALIGN 4
    PUBLIC g_palettes
    g_palettes LABEL THEME_PALETTE
    ; 0: Rosé Pine (Dark)
    THEME_PALETTE <00161420h, 001F1D2Eh, 0028253Dh, 00312E4Ah, 00343148h, 00726E8Ch, \
                   00EAE8F8h, 00A8A4C2h, 00908CAEh, 00C4A7E7h, 24C4A7E7h, 38C4A7E7h, \
                   009CCFD8h, 00F6C177h, 00F488A8h, 24F488A8h, 38F488A8h, 0B30E0D16h>
    ; 1: ROG
    THEME_PALETTE <00101014h, 00191920h, 0023222Dh, 002C2633h, 0035252Dh, 00806671h, \
                   00EEEDF6h, 00A7B0C2h, 008E95A8h, 00FF6B84h, 24FF3B5Ch, 38FF3B5Ch, \
                   009CCFD8h, 00F6C177h, 00F488A8h, 24F488A8h, 38F488A8h, 0B30E0D16h>
    ; 2: Standard
    THEME_PALETTE <0012161Dh, 001B212Bh, 00242C39h, 002C3647h, 00313C4Fh, 006A7992h, \
                   00EBEFF7h, 00A4AFC2h, 008B97ABh, 006BB8FFh, 2452A8FFh, 3852A8FFh, \
                   009CCFD8h, 00F6C177h, 00F68FABh, 24F68FABh, 38F68FABh, 0B30E0D16h>
    ; 3: ProArt
    THEME_PALETTE <00121212h, 001C1C1Ch, 00262626h, 00303030h, 00333333h, 00707070h, \
                   00F2F2F2h, 00B0B0B0h, 00949494h, 00DCB848h, 24D4AF37h, 38D4AF37h, \
                   009CCFD8h, 00F6C177h, 00F48BA9h, 24F48BA9h, 38F48BA9h, 0B30E0D16h>
    ; 4: Rosé Pine Light (Dawn)
    THEME_PALETTE <00FAF4EDh, 00FFFAF3h, 00F2E9E1h, 00EBE0D6h, 00DFDAD9h, 008B849Eh, \
                   00332E4Ah, 00575279h, 00625C82h, 006B4F91h, 1C6B4F91h, 2C6B4F91h, \
                   00286983h, 00945B0Bh, 00A52B50h, 18A52B50h, 26A52B50h, 52332E4Ah>

    ; Theme Labels (UTF-8)
    s_th_rp     DB "Ros", 0C3h, 0A9h, " Pine", 0
    s_th_rpl    DB "Ros", 0C3h, 0A9h, " Light", 0
    s_th_rog    DB "ROG", 0
    s_th_std    DB "Standard", 0
    s_th_pa     DB "ProArt", 0
    s_th_auto   DB "Auto", 0

    PUBLIC g_theme_labels
    g_theme_labels LABEL QWORD
    DQ OFFSET s_th_rp, OFFSET s_th_rpl, OFFSET s_th_rog, OFFSET s_th_std, OFFSET s_th_pa, OFFSET s_th_auto

    ; Text rendering labels
    s_txt_sm    DB "Smooth", 0
    s_txt_ct    DB "ClearType", 0
    s_txt_sys   DB "System", 0
    PUBLIC g_text_labels
    g_text_labels LABEL QWORD
    DQ OFFSET s_txt_sm, OFFSET s_txt_ct, OFFSET s_txt_sys

    ; Language Names (12 languages)
    s_ln_en     DB "English", 0
    s_ln_fr     DB "Fran", 0C3h, 0A7h, "ais", 0
    s_ln_de     DB "Deutsch", 0
    s_ln_es     DB "Espa", 0C3h, 0B1h, "ol", 0
    s_ln_it     DB "Italiano", 0
    s_ln_pt     DB "Portugu", 0C3h, 0AAh, "s", 0
    s_ln_ru     DB 0D0h, 0A0h, 0D1h, 083h, 0D1h, 081h, 0D1h, 081h, 0D0h, 0BAh, 0D0h, 0B8h, 0D0h, 0B9h, 0
    s_ln_pl     DB "Polski", 0
    s_ln_ja     DB 0E6h, 097h, 0A5h, 0E6h, 09Ch, 0ACh, 0E8h, 0AAh, 09Eh, 0
    s_ln_zhcn   DB 0E7h, 0AEh, 080h, 0E4h, 0BDh, 093h, 0E4h, 0B8h, 0ADh, 0E6h, 096h, 087h, 0
    s_ln_zhtw   DB 0E7h, 0B9h, 081h, 0E9h, 0ABh, 094h, 0E4h, 0B8h, 0ADh, 0E6h, 096h, 087h, 0
    s_ln_ko     DB 0EDh, 095h, 09Ch, 0EAh, 0B5h, 0ADh, 0ECh, 096h, 0B4h, 0

    PUBLIC g_lang_labels
    g_lang_labels LABEL QWORD
    DQ OFFSET s_ln_en, OFFSET s_ln_fr, OFFSET s_ln_de, OFFSET s_ln_es
    DQ OFFSET s_ln_it, OFFSET s_ln_pt, OFFSET s_ln_ru, OFFSET s_ln_pl
    DQ OFFSET s_ln_ja, OFFSET s_ln_zhcn, OFFSET s_ln_zhtw, OFFSET s_ln_ko

    ; Language OSD choice IDs
    s_lid_en    DB "en", 0
    s_lid_fr    DB "fr", 0
    s_lid_de    DB "de", 0
    s_lid_es    DB "es", 0
    s_lid_it    DB "it", 0
    s_lid_pt    DB "pt-pt", 0
    s_lid_ru    DB "ru", 0
    s_lid_pl    DB "pl", 0
    s_lid_ja    DB "ja", 0
    s_lid_zhcn  DB "zh-cn", 0
    s_lid_zhtw  DB "zh-tw", 0
    s_lid_ko    DB "ko", 0

    PUBLIC g_lang_ids
    g_lang_ids LABEL QWORD
    DQ OFFSET s_lid_en, OFFSET s_lid_fr, OFFSET s_lid_de, OFFSET s_lid_es
    DQ OFFSET s_lid_it, OFFSET s_lid_pt, OFFSET s_lid_ru, OFFSET s_lid_pl
    DQ OFFSET s_lid_ja, OFFSET s_lid_zhcn, OFFSET s_lid_zhtw, OFFSET s_lid_ko

    ; English Page Labels (13 pages in Page enum order!)
    p_en_0  DB "Picture", 0
    p_en_1  DB "Color", 0
    p_en_2  DB "Gaming", 0
    p_en_3  DB "OLED Care", 0
    p_en_4  DB "Spatial", 0
    p_en_5  DB "Inputs", 0
    p_en_6  DB "ProArt & Dial", 0
    p_en_7  DB "ZenScreen", 0
    p_en_8  DB "System", 0
    p_en_9  DB "Profiles", 0
    p_en_10 DB "HotKeys", 0
    p_en_11 DB "Light Bar", 0
    p_en_12 DB "Settings", 0

    ; French
    p_fr_0  DB "Image", 0
    p_fr_1  DB "Couleur", 0
    p_fr_2  DB "Jeu", 0
    p_fr_3  DB "Soin OLED", 0
    p_fr_4  DB "Spatial 3D", 0
    p_fr_5  DB "Entr", 0C3h, 0A9h, "es", 0
    p_fr_6  DB "ProArt et Dial", 0
    p_fr_7  DB "ZenScreen", 0
    p_fr_8  DB "Syst", 0C3h, 0A8h, "me", 0
    p_fr_9  DB "Profils", 0
    p_fr_10 DB "Raccourcis", 0
    p_fr_11 DB "Barre lumineuse", 0
    p_fr_12 DB "Param", 0C3h, 0A8h, "tres", 0

    ; German
    p_de_0  DB "Bild", 0
    p_de_1  DB "Farbe", 0
    p_de_2  DB "Spiele", 0
    p_de_3  DB "OLED-Schutz", 0
    p_de_4  DB "R", 0C3h, 0A4h, "umlich", 0
    p_de_5  DB "Eing", 0C3h, 0A4h, "nge", 0
    p_de_6  DB "ProArt & Rad", 0
    p_de_7  DB "ZenScreen", 0
    p_de_8  DB "System", 0
    p_de_9  DB "Profile", 0
    p_de_10 DB "Tastenk", 0C3h, 0BCh, "rzel", 0
    p_de_11 DB "Lichtleiste", 0
    p_de_12 DB "Einstellungen", 0

    ; Spanish
    p_es_0  DB "Imagen", 0
    p_es_1  DB "Color", 0
    p_es_2  DB "Juegos", 0
    p_es_3  DB "Cuidado OLED", 0
    p_es_4  DB "Espacial", 0
    p_es_5  DB "Entradas", 0
    p_es_6  DB "ProArt y Dial", 0
    p_es_7  DB "ZenScreen", 0
    p_es_8  DB "Sistema", 0
    p_es_9  DB "Perfiles", 0
    p_es_10 DB "Atajos", 0
    p_es_11 DB "Barra de luz", 0
    p_es_12 DB "Ajustes", 0

    ; Italian
    p_it_0  DB "Immagine", 0
    p_it_1  DB "Colore", 0
    p_it_2  DB "Gioco", 0
    p_it_3  DB "Cura OLED", 0
    p_it_4  DB "Spaziale", 0
    p_it_5  DB "Ingressi", 0
    p_it_6  DB "ProArt e Dial", 0
    p_it_7  DB "ZenScreen", 0
    p_it_8  DB "Sistema", 0
    p_it_9  DB "Profili", 0
    p_it_10 DB "Scorciatoie", 0
    p_it_11 DB "Barra luminosa", 0
    p_it_12 DB "Impostazioni", 0

    ; Portuguese
    p_pt_0  DB "Imagem", 0
    p_pt_1  DB "Cor", 0
    p_pt_2  DB "Jogos", 0
    p_pt_3  DB "Cuidado OLED", 0
    p_pt_4  DB "Espacial", 0
    p_pt_5  DB "Entradas", 0
    p_pt_6  DB "ProArt e Dial", 0
    p_pt_7  DB "ZenScreen", 0
    p_pt_8  DB "Sistema", 0
    p_pt_9  DB "Perfis", 0
    p_pt_10 DB "Atalhos", 0
    p_pt_11 DB "Barra de luz", 0
    p_pt_12 DB "Defini", 0C3h, 0A7h, 0C3h, 0B5h, "es", 0

    ; Polish
    p_pl_0  DB "Obraz", 0
    p_pl_1  DB "Kolor", 0
    p_pl_2  DB "Granie", 0
    p_pl_3  DB "Ochrona OLED", 0
    p_pl_4  DB "Przestrzenny", 0
    p_pl_5  DB "Wej", 0C5h, 09Bh, "cia", 0
    p_pl_6  DB "ProArt i Dial", 0
    p_pl_7  DB "ZenScreen", 0
    p_pl_8  DB "System", 0
    p_pl_9  DB "Profile", 0
    p_pl_10 DB "Skr", 0C3h, 0B3h, "ty", 0
    p_pl_11 DB "Listwa LED", 0
    p_pl_12 DB "Ustawienia", 0

    ; Russian (UTF-8)
    p_ru_0  DB 0D0h,98h,0D0h,0B7h,0D0h,0BEh,0D0h,0B1h,0D1h,80h,0D0h,0B0h,0D0h,0B6h,0D0h,0B5h,0D0h,0BDh,0D0h,0B8h,0D0h,0B5h,0
    p_ru_1  DB 0D0h,0A6h,0D0h,0B2h,0D0h,0B5h,0D1h,82h,0
    p_ru_2  DB 0D0h,98h,0D0h,0B3h,0D1h,80h,0D1h,8Bh,0
    p_ru_3  DB 0D0h,97h,0D0h,0B0h,0D1h,89h,0D0h,0B8h,0D1h,82h,0D0h,0B0h," OLED",0
    p_ru_4  DB "Spatial 3D",0
    p_ru_5  DB 0D0h,92h,0D1h,85h,0D0h,0BEh,0D0h,0B4h,0D1h,8Bh,0
    p_ru_6  DB "ProArt & Dial",0
    p_ru_7  DB "ZenScreen",0
    p_ru_8  DB 0D0h,0A1h,0D0h,0B8h,0D1h,81h,0D1h,82h,0D0h,0B5h,0D0h,0BCh,0D0h,0B0h,0
    p_ru_9  DB 0D0h,9Fh,0D1h,80h,0D0h,0BEh,0D1h,84h,0D0h,0B8h,0D0h,0BBh,0D0h,0B8h,0
    p_ru_10 DB 0D0h,9Ah,0D0h,0BBh,0D0h,0B0h,0D0h,0B2h,0D0h,0B8h,0D1h,88h,0D0h,0B8h,0
    p_ru_11 DB "Light Bar",0
    p_ru_12 DB 0D0h,9Dh,0D0h,0B0h,0D1h,81h,0D1h,82h,0D1h,80h,0D0h,0BEh,0D0h,0B9h,0D0h,0BAh,0D0h,0B8h,0

    ; Japanese (UTF-8)
    p_ja_0  DB 0E6h,98h,0A0h,0E5h,83h,08Fh,0
    p_ja_1  DB 0E3h,82h,0ABh,0E3h,83h,0A9h,0E3h,83h,0BCh,0
    p_ja_2  DB 0E3h,82h,0B2h,0E3h,83h,0BCh,0E3h,83h,9Fh,0E3h,83h,0B3h,0E3h,82h,0B0h,0
    p_ja_3  DB "OLED",0E3h,82h,0B1h,0E3h,82h,0A2h,0
    p_ja_4  DB 0E7h,0A9h,0BAh,0E9h,96h,93h,"3D",0
    p_ja_5  DB 0E5h,85h,0A5h,0E5h,8Ah,9Bh,0
    p_ja_6  DB "ProArt",0
    p_ja_7  DB "ZenScreen",0
    p_ja_8  DB 0E3h,82h,0B7h,0E3h,82h,0B9h,0E3h,83h,86h,0E3h,83h,0A0h,0
    p_ja_9  DB 0E3h,83h,97h,0E3h,83h,0ADh,0E3h,83h,95h,0E3h,82h,0A1h,0E3h,82h,0A4h,0E3h,83h,0ABh,0
    p_ja_10 DB 0E3h,83h,9Bh,0E3h,83h,83h,0E3h,83h,88h,0E3h,82h,0ADh,0E3h,83h,0BCh,0
    p_ja_11 DB 0E3h,83h,0A9h,0E3h,82h,0A4h,0E3h,83h,88h,0E3h,83h,90h,0E3h,83h,0BCh,0
    p_ja_12 DB 0E8h,0A8h,0ADh,0E5h,0AEh,9Ah,0

    ; Chinese Simplified (UTF-8)
    p_zhcn_0  DB 0E5h,9Bh,0BEh,0E5h,83h,08Fh,0
    p_zhcn_1  DB 0E8h,89h,0B2h,0E5h,0BDh,0A9h,0
    p_zhcn_2  DB 0E6h,0B8h,0B8h,0E6h,88h,8Fh,0
    p_zhcn_3  DB "OLED ",0E4h,0BFh,9Dh,0E6h,8Ah,0A4h,0
    p_zhcn_4  DB 0E7h,0A9h,0BAh,0E9h,97h,0B4h," 3D",0
    p_zhcn_5  DB 0E8h,0BEh,93h,0E5h,85h,0A5h,0E6h,0BAh,90h,0
    p_zhcn_6  DB "ProArt",0
    p_zhcn_7  DB "ZenScreen",0
    p_zhcn_8  DB 0E7h,0B3h,0BBh,0E7h,0BBh,9Fh,0
    p_zhcn_9  DB 0E9h,85h,8Dh,0E7h,0BDh,0AEh,0E6h,96h,87h,0E4h,0BBh,0B6h,0
    p_zhcn_10 DB 0E5h,0BFh,0ABh,0E6h,8Dh,0B7h,0E9h,94h,0AEh,0
    p_zhcn_11 DB 0E5h,0B1h,8Fh,0E5h,0B9h,95h,0E6h,8Ch,82h,0E7h,81h,0AFh,0
    p_zhcn_12 DB 0E8h,0AEh,0BEh,0E7h,0BDh,0AEh,0

    ; Chinese Traditional (UTF-8)
    p_zhtw_0  DB 0E5h,0BDh,0B1h,0E5h,83h,08Fh,0
    p_zhtw_1  DB 0E8h,89h,0B2h,0E5h,0BDh,0A9h,0
    p_zhtw_2  DB 0E9h,81h,8Ah,0E6h,88h,0B2h,0
    p_zhtw_3  DB "OLED ",0E8h,0ADh,0B7h,0E7h,9Ch,0BCh,0
    p_zhtw_4  DB 0E7h,0A9h,0BAh,0E9h,96h,93h," 3D",0
    p_zhtw_5  DB 0E8h,0BCh,0B8h,0E5h,85h,0A5h,0E8h,0A8h,8Ah,0E8h,99h,9Fh,0
    p_zhtw_6  DB "ProArt",0
    p_zhtw_7  DB "ZenScreen",0
    p_zhtw_8  DB 0E7h,0B3h,0BBh,0E7h,0B5h,0B1h,0
    p_zhtw_9  DB 0E8h,0A8h,0ADh,0E5h,0AEh,9Ah,0E6h,0AAh,94h,0
    p_zhtw_10 DB 0E5h,0BFh,0ABh,0E6h,8Dh,0B7h,0E9h,8Dh,0B5h,0
    p_zhtw_11 DB 0E8h,9Eh,0A2h,0E5h,0B9h,95h,0E6h,8Eh,9Bh,0E7h,87h,88h,0
    p_zhtw_12 DB 0E8h,0A8h,0ADh,0E5h,0AEh,9Ah,0

    ; Korean (UTF-8)
    p_ko_0  DB 0EDh,99h,94h,0EBh,0A9h,0B4h,0
    p_ko_1  DB 0ECh,83h,89h,0ECh,83h,81h,0
    p_ko_2  DB 0EAh,0B2h,8Ch,0ECh,9Dh,0B4h,0EBh,0B0h,8Dh,0
    p_ko_3  DB "OLED ",0EAh,0B4h,80h,0EBh,0A6h,0ACh,0
    p_ko_4  DB 0EAh,0B3h,0B5h,0EAh,0B0h,84h," 3D",0
    p_ko_5  DB 0ECh,9Eh,85h,0EBh,0A0h,0A5h,0
    p_ko_6  DB "ProArt",0
    p_ko_7  DB "ZenScreen",0
    p_ko_8  DB 0ECh,8Bh,9Ch,0ECh,8Ah,0A4h,0EDh,85h,9Ch,0
    p_ko_9  DB 0EDh,94h,84h,0EBh,0A1h,9Ch,0EDh,95h,84h,0
    p_ko_10 DB 0EBh,08Bh,0A8h,0ECh,0B6h,95h,0EDh,82h,0A4h,0
    p_ko_11 DB 0EBh,09Dh,0BCh,0ECh,9Dh,0B4h,0EDh,8Ah,0B8h," ",0EBh,0B0h,94h,0
    p_ko_12 DB 0ECh,84h,0A4h,0ECh,0A0h,95h,0

    ; 12 x 13 pointer table indexed by (lang * 13 + page)
    ALIGN 8
    PUBLIC g_page_i18n
    g_page_i18n LABEL QWORD
    ; 0: En
    DQ p_en_0, p_en_1, p_en_2, p_en_3, p_en_4, p_en_5, p_en_6, p_en_7, p_en_8, p_en_9, p_en_10, p_en_11, p_en_12
    ; 1: Fr
    DQ p_fr_0, p_fr_1, p_fr_2, p_fr_3, p_fr_4, p_fr_5, p_fr_6, p_fr_7, p_fr_8, p_fr_9, p_fr_10, p_fr_11, p_fr_12
    ; 2: De
    DQ p_de_0, p_de_1, p_de_2, p_de_3, p_de_4, p_de_5, p_de_6, p_de_7, p_de_8, p_de_9, p_de_10, p_de_11, p_de_12
    ; 3: Es
    DQ p_es_0, p_es_1, p_es_2, p_es_3, p_es_4, p_es_5, p_es_6, p_es_7, p_es_8, p_es_9, p_es_10, p_es_11, p_es_12
    ; 4: It
    DQ p_it_0, p_it_1, p_it_2, p_it_3, p_it_4, p_it_5, p_it_6, p_it_7, p_it_8, p_it_9, p_it_10, p_it_11, p_it_12
    ; 5: Pt
    DQ p_pt_0, p_pt_1, p_pt_2, p_pt_3, p_pt_4, p_pt_5, p_pt_6, p_pt_7, p_pt_8, p_pt_9, p_pt_10, p_pt_11, p_pt_12
    ; 6: Ru
    DQ p_ru_0, p_ru_1, p_ru_2, p_ru_3, p_ru_4, p_ru_5, p_ru_6, p_ru_7, p_ru_8, p_ru_9, p_ru_10, p_ru_11, p_ru_12
    ; 7: Pl
    DQ p_pl_0, p_pl_1, p_pl_2, p_pl_3, p_pl_4, p_pl_5, p_pl_6, p_pl_7, p_pl_8, p_pl_9, p_pl_10, p_pl_11, p_pl_12
    ; 8: Ja
    DQ p_ja_0, p_ja_1, p_ja_2, p_ja_3, p_ja_4, p_ja_5, p_ja_6, p_ja_7, p_ja_8, p_ja_9, p_ja_10, p_ja_11, p_ja_12
    ; 9: ZhCn
    DQ p_zhcn_0, p_zhcn_1, p_zhcn_2, p_zhcn_3, p_zhcn_4, p_zhcn_5, p_zhcn_6, p_zhcn_7, p_zhcn_8, p_zhcn_9, p_zhcn_10, p_zhcn_11, p_zhcn_12
    ; 10: ZhTw
    DQ p_zhtw_0, p_zhtw_1, p_zhtw_2, p_zhtw_3, p_zhtw_4, p_zhtw_5, p_zhtw_6, p_zhtw_7, p_zhtw_8, p_zhtw_9, p_zhtw_10, p_zhtw_11, p_zhtw_12
    ; 11: Ko
    DQ p_ko_0, p_ko_1, p_ko_2, p_ko_3, p_ko_4, p_ko_5, p_ko_6, p_ko_7, p_ko_8, p_ko_9, p_ko_10, p_ko_11, p_ko_12

    ; Page Icon IDs (13 pages)
    PUBLIC g_page_icons
    g_page_icons DB ICO_SUN, ICO_DROP, ICO_CROSSHAIR, ICO_SHIELD, ICO_GLASSES, ICO_PIP, \
                    ICO_DIAL, ICO_BATTERY, ICO_MONITOR, ICO_LAYERS, ICO_KEYBOARD, ICO_LIGHTBAR, ICO_GEAR

    ; Page Scope: 0=Monitor (pages 0..8), 1=App (pages 9..12)
    PUBLIC g_page_scopes
    g_page_scopes DB 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1

.data
    PUBLIC g_active_palette_idx
    g_active_palette_idx DWORD 0

.code

; -----------------------------------------------------------------------------
; theme_set_active(ecx=app_theme (0..5), edx=product_line (0..4))
; -----------------------------------------------------------------------------
PUBLIC theme_set_active
theme_set_active PROC
    cmp ecx, THEME_ROSEPINE
    je @p0
    cmp ecx, THEME_ROSEPINE_LT
    je @p4
    cmp ecx, THEME_ROG
    je @p1
    cmp ecx, THEME_STANDARD
    je @p2
    cmp ecx, THEME_PROART
    je @p3
    ; Auto: Gaming->1, ProArt->3, else->2
    cmp edx, PL_GAMING
    je @p1
    cmp edx, PL_PROART
    je @p3
    jmp @p2
@p0:
    mov eax, 0
    jmp @store
@p1:
    mov eax, 1
    jmp @store
@p2:
    mov eax, 2
    jmp @store
@p3:
    mov eax, 3
    jmp @store
@p4:
    mov eax, 4
@store:
    mov DWORD PTR g_active_palette_idx, eax
    ret
theme_set_active ENDP

; -----------------------------------------------------------------------------
; theme_get_palette() -> rax = ptr to active THEME_PALETTE
; -----------------------------------------------------------------------------
PUBLIC theme_get_palette
theme_get_palette PROC
    mov eax, DWORD PTR g_active_palette_idx
    cmp eax, 4
    jbe @ok
    xor eax, eax
@ok:
    imul eax, eax, SIZEOF THEME_PALETTE
    lea rcx, g_palettes
    add rax, rcx
    ret
theme_get_palette ENDP

; -----------------------------------------------------------------------------
; theme_u32_to_colorf(ecx=argb_or_rgb, rdx=ptr to D2D1_COLOR_F, xmm2=alpha_scale_or_0)
; If top byte (alpha) of ecx is 0, treats as opaque (alpha=1.0), else alpha = (ecx>>24)/255.0.
; -----------------------------------------------------------------------------
PUBLIC theme_u32_to_colorf
theme_u32_to_colorf PROC
    movss xmm3, DWORD PTR f_inv255
    ; R = (ecx >> 16) & 0xFF
    mov eax, ecx
    shr eax, 16
    and eax, 0FFh
    cvtsi2ss xmm0, eax
    mulss xmm0, xmm3
    movss DWORD PTR [rdx], xmm0
    ; G = (ecx >> 8) & 0xFF
    mov eax, ecx
    shr eax, 8
    and eax, 0FFh
    cvtsi2ss xmm0, eax
    mulss xmm0, xmm3
    movss DWORD PTR [rdx + 4], xmm0
    ; B = ecx & 0xFF
    mov eax, ecx
    and eax, 0FFh
    cvtsi2ss xmm0, eax
    mulss xmm0, xmm3
    movss DWORD PTR [rdx + 8], xmm0
    ; A
    mov eax, ecx
    shr eax, 24
    test eax, eax
    jnz @has_a
    movss xmm0, DWORD PTR f_one
    jmp @store_a
@has_a:
    cvtsi2ss xmm0, eax
    mulss xmm0, xmm3
@store_a:
    movss DWORD PTR [rdx + 12], xmm0
    ret
theme_u32_to_colorf ENDP

; -----------------------------------------------------------------------------
; theme_page_label(ecx=lang (0..11), edx=page (0..12)) -> rax=UTF-8 ptr
; -----------------------------------------------------------------------------
PUBLIC theme_page_label
theme_page_label PROC
    cmp ecx, 11
    jbe @l_ok
    xor ecx, ecx
@l_ok:
    cmp edx, 12
    jbe @p_ok
    xor edx, edx
@p_ok:
    imul eax, ecx, 13
    add eax, edx
    lea r8, g_page_i18n
    mov rax, QWORD PTR [r8 + rax * 8]
    ret
theme_page_label ENDP

END
