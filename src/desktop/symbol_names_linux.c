// The names of keyboard symbols, as the text form of a keyboard layout uses them.
#include "desktop/wayland/wayland.h"

enum { UNICODE = 0x01000000 };                                        // added to the code of characters that came late

// Runs of consecutive codes; "-3" skips three of them. The common ones come first. What types nothing we know of is left out.
static const struct { u32 first; const char *names; } NAMES[] = {
    {0x0020, "space exclam quotedbl numbersign dollar percent ampersand apostrophe parenleft parenright asterisk plus "
             "comma minus period slash"},
    {0x003A, "colon semicolon less equal greater question at"},
    {0x005B, "bracketleft backslash bracketright asciicircum underscore grave"},
    {0x007B, "braceleft bar braceright asciitilde"},
    {0xFFE1, "Shift_L Shift_R Control_L Control_R Caps_Lock Shift_Lock Meta_L Meta_R Alt_L Alt_R Super_L Super_R Hyper_L "
             "Hyper_R"},
    {0xFF08, "BackSpace Tab Linefeed Clear -1 Return -5 Pause Scroll_Lock Sys_Req -5 Escape"},
    {0xFF20, "Multi_key"},
    {0xFF50, "Home Left Up Right Down Prior Next End Begin"},
    {0xFF60, "Select Print Execute Insert -1 Undo Redo Menu Find Cancel Help Break"},
    {0xFF7E, "Mode_switch Num_Lock"},
    {0xFF80, "KP_Space -8 KP_Tab -3 KP_Enter -3 KP_F1 KP_F2 KP_F3 KP_F4 KP_Home KP_Left KP_Up KP_Right KP_Down KP_Prior "
             "KP_Next KP_End KP_Begin KP_Insert KP_Delete -10 KP_Multiply KP_Add KP_Separator KP_Subtract KP_Decimal "
             "KP_Divide KP_0 KP_1 KP_2 KP_3 KP_4 KP_5 KP_6 KP_7 KP_8 KP_9 -3 KP_Equal F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 "
             "F12"},
    {0xFFFF, "Delete"},
    {0xFE01, "ISO_Lock ISO_Level2_Latch ISO_Level3_Shift ISO_Level3_Latch ISO_Level3_Lock ISO_Group_Latch ISO_Group_Lock "
             "ISO_Next_Group ISO_Next_Group_Lock ISO_Prev_Group ISO_Prev_Group_Lock ISO_First_Group ISO_First_Group_Lock "
             "ISO_Last_Group ISO_Last_Group_Lock"},
    {0xFE11, "ISO_Level5_Shift ISO_Level5_Latch ISO_Level5_Lock"},
    {0xFE20, "ISO_Left_Tab"},
    {0xFE50, "dead_grave dead_acute dead_circumflex dead_tilde dead_macron dead_breve dead_abovedot dead_diaeresis "
             "dead_abovering dead_doubleacute dead_caron dead_cedilla dead_ogonek dead_iota dead_voiced_sound "
             "dead_semivoiced_sound dead_belowdot dead_hook dead_horn dead_stroke"},
    {0x00A0, "nobreakspace exclamdown cent sterling currency yen brokenbar section diaeresis copyright ordfeminine "
             "guillemetleft notsign hyphen registered macron degree plusminus twosuperior threesuperior acute mu paragraph "
             "periodcentered cedilla onesuperior ordmasculine guillemetright onequarter onehalf threequarters questiondown "
             "Agrave Aacute Acircumflex Atilde Adiaeresis Aring AE Ccedilla Egrave Eacute Ecircumflex Ediaeresis Igrave "
             "Iacute Icircumflex Idiaeresis ETH Ntilde Ograve Oacute Ocircumflex Otilde Odiaeresis multiply Oslash Ugrave "
             "Uacute Ucircumflex Udiaeresis Yacute THORN ssharp agrave aacute acircumflex atilde adiaeresis aring ae "
             "ccedilla egrave eacute ecircumflex ediaeresis igrave iacute icircumflex idiaeresis eth ntilde ograve oacute "
             "ocircumflex otilde odiaeresis division oslash ugrave uacute ucircumflex udiaeresis yacute thorn ydiaeresis"},
    {0x01A1, "Aogonek breve Lstroke -1 Lcaron Sacute -2 Scaron Scedilla Tcaron Zacute -1 Zcaron Zabovedot -1 aogonek "
             "ogonek lstroke -1 lcaron sacute caron -1 scaron scedilla tcaron zacute doubleacute zcaron zabovedot Racute "
             "-2 Abreve -1 Lacute Cacute -1 Ccaron -1 Eogonek -1 Ecaron -2 Dcaron Dstroke Nacute Ncaron -2 Odoubleacute -2 "
             "Rcaron Uring -1 Udoubleacute -2 Tcedilla -1 racute -2 abreve -1 lacute cacute -1 ccaron -1 eogonek -1 ecaron "
             "-2 dcaron dstroke nacute ncaron -2 odoubleacute -2 rcaron uring -1 udoubleacute -2 tcedilla abovedot"},
    {0x02A1, "Hstroke -4 Hcircumflex -2 Iabovedot -1 Gbreve Jcircumflex -4 hstroke -4 hcircumflex -2 idotless -1 gbreve "
             "jcircumflex -8 Cabovedot Ccircumflex -14 Gabovedot -2 Gcircumflex -4 Ubreve Scircumflex -6 cabovedot "
             "ccircumflex -14 gabovedot -2 gcircumflex -4 ubreve scircumflex"},
    {0x03A2, "kra Rcedilla -1 Itilde Lcedilla -3 Emacron Gcedilla Tslash -6 rcedilla -1 itilde lcedilla -3 emacron "
             "gcedilla tslash ENG -1 eng Amacron -6 Iogonek -4 Eabovedot -2 Imacron -1 Ncedilla Omacron Kcedilla -5 "
             "Uogonek -3 Utilde Umacron -1 amacron -6 iogonek -4 eabovedot -2 imacron -1 ncedilla omacron kcedilla -5 "
             "uogonek -3 utilde umacron"},
    {0x047E, "overline -34 kana_fullstop kana_openingbracket kana_closingbracket kana_comma kana_conjunctive kana_WO "
             "kana_a kana_i kana_u kana_e kana_o kana_ya kana_yu kana_yo kana_tsu prolongedsound kana_A kana_I kana_U "
             "kana_E kana_O kana_KA kana_KI kana_KU kana_KE kana_KO kana_SA kana_SHI kana_SU kana_SE kana_SO kana_TA "
             "kana_CHI kana_TSU kana_TE kana_TO kana_NA kana_NI kana_NU kana_NE kana_NO kana_HA kana_HI kana_FU kana_HE "
             "kana_HO kana_MA kana_MI kana_MU kana_ME kana_MO kana_YA kana_YU kana_YO kana_RA kana_RI kana_RU kana_RE "
             "kana_RO kana_WA kana_N voicedsound semivoicedsound"},
    {0x05AC, "Arabic_comma -14 Arabic_semicolon -3 Arabic_question_mark -1 Arabic_hamza Arabic_maddaonalef "
             "Arabic_hamzaonalef Arabic_hamzaonwaw Arabic_hamzaunderalef Arabic_hamzaonyeh Arabic_alef Arabic_beh "
             "Arabic_tehmarbuta Arabic_teh Arabic_theh Arabic_jeem Arabic_hah Arabic_khah Arabic_dal Arabic_thal Arabic_ra "
             "Arabic_zain Arabic_seen Arabic_sheen Arabic_sad Arabic_dad Arabic_tah Arabic_zah Arabic_ain Arabic_ghain -5 "
             "Arabic_tatweel Arabic_feh Arabic_qaf Arabic_kaf Arabic_lam Arabic_meem Arabic_noon Arabic_ha Arabic_waw "
             "Arabic_alefmaksura Arabic_yeh Arabic_fathatan Arabic_dammatan Arabic_kasratan Arabic_fatha Arabic_damma "
             "Arabic_kasra Arabic_shadda Arabic_sukun"},
    {0x06A1, "Serbian_dje Macedonia_gje Cyrillic_io Ukrainian_ie Macedonia_dse Ukrainian_i Ukrainian_yi Cyrillic_je "
             "Cyrillic_lje Cyrillic_nje Serbian_tshe Macedonia_kje Ukrainian_ghe_with_upturn Byelorussian_shortu "
             "Cyrillic_dzhe numerosign Serbian_DJE Macedonia_GJE Cyrillic_IO Ukrainian_IE Macedonia_DSE Ukrainian_I "
             "Ukrainian_YI Cyrillic_JE Cyrillic_LJE Cyrillic_NJE Serbian_TSHE Macedonia_KJE Ukrainian_GHE_WITH_UPTURN "
             "Byelorussian_SHORTU Cyrillic_DZHE Cyrillic_yu Cyrillic_a Cyrillic_be Cyrillic_tse Cyrillic_de Cyrillic_ie "
             "Cyrillic_ef Cyrillic_ghe Cyrillic_ha Cyrillic_i Cyrillic_shorti Cyrillic_ka Cyrillic_el Cyrillic_em "
             "Cyrillic_en Cyrillic_o Cyrillic_pe Cyrillic_ya Cyrillic_er Cyrillic_es Cyrillic_te Cyrillic_u Cyrillic_zhe "
             "Cyrillic_ve Cyrillic_softsign Cyrillic_yeru Cyrillic_ze Cyrillic_sha Cyrillic_e Cyrillic_shcha Cyrillic_che "
             "Cyrillic_hardsign Cyrillic_YU Cyrillic_A Cyrillic_BE Cyrillic_TSE Cyrillic_DE Cyrillic_IE Cyrillic_EF "
             "Cyrillic_GHE Cyrillic_HA Cyrillic_I Cyrillic_SHORTI Cyrillic_KA Cyrillic_EL Cyrillic_EM Cyrillic_EN "
             "Cyrillic_O Cyrillic_PE Cyrillic_YA Cyrillic_ER Cyrillic_ES Cyrillic_TE Cyrillic_U Cyrillic_ZHE Cyrillic_VE "
             "Cyrillic_SOFTSIGN Cyrillic_YERU Cyrillic_ZE Cyrillic_SHA Cyrillic_E Cyrillic_SHCHA Cyrillic_CHE "
             "Cyrillic_HARDSIGN"},
    {0x07A1, "Greek_ALPHAaccent Greek_EPSILONaccent Greek_ETAaccent Greek_IOTAaccent Greek_IOTAdieresis -1 "
             "Greek_OMICRONaccent Greek_UPSILONaccent Greek_UPSILONdieresis -1 Greek_OMEGAaccent -2 Greek_accentdieresis "
             "Greek_horizbar -1 Greek_alphaaccent Greek_epsilonaccent Greek_etaaccent Greek_iotaaccent Greek_iotadieresis "
             "Greek_iotaaccentdieresis Greek_omicronaccent Greek_upsilonaccent Greek_upsilondieresis "
             "Greek_upsilonaccentdieresis Greek_omegaaccent -5 Greek_ALPHA Greek_BETA Greek_GAMMA Greek_DELTA "
             "Greek_EPSILON Greek_ZETA Greek_ETA Greek_THETA Greek_IOTA Greek_KAPPA Greek_LAMDA Greek_MU Greek_NU Greek_XI "
             "Greek_OMICRON Greek_PI Greek_RHO Greek_SIGMA -1 Greek_TAU Greek_UPSILON Greek_PHI Greek_CHI Greek_PSI "
             "Greek_OMEGA -7 Greek_alpha Greek_beta Greek_gamma Greek_delta Greek_epsilon Greek_zeta Greek_eta Greek_theta "
             "Greek_iota Greek_kappa Greek_lamda Greek_mu Greek_nu Greek_xi Greek_omicron Greek_pi Greek_rho Greek_sigma "
             "Greek_finalsmallsigma Greek_tau Greek_upsilon Greek_phi Greek_chi Greek_psi Greek_omega"},
    {0x08BC, "lessthanequal notequal greaterthanequal integral therefore variation infinity -2 nabla -2 approximate "
             "similarequal -3 ifonlyif implies identical -6 radical -3 includedin includes intersection union logicaland "
             "logicalor -15 partialderivative -6 function -4 leftarrow uparrow rightarrow downarrow"},
    {0x0AA1, "emspace enspace em3space em4space digitspace punctspace thinspace hairspace emdash endash -1 signifblank -1 "
             "ellipsis doubbaselinedot onethird twothirds onefifth twofifths threefifths fourfifths onesixth fivesixths "
             "careof -2 figdash leftanglebracket decimalpoint rightanglebracket -4 oneeighth threeeighths fiveeighths "
             "seveneighths -2 trademark signaturemark -1 leftopentriangle rightopentriangle emopencircle emopenrectangle "
             "leftsinglequotemark rightsinglequotemark leftdoublequotemark rightdoublequotemark prescription permille "
             "minutes seconds -1 latincross -1 filledrectbullet filledlefttribullet filledrighttribullet emfilledcircle "
             "emfilledrect enopencircbullet enopensquarebullet openrectbullet opentribulletup opentribulletdown openstar "
             "enfilledcircbullet enfilledsqbullet filledtribulletup filledtribulletdown leftpointer rightpointer club "
             "diamond heart -1 maltesecross dagger doubledagger checkmark ballotcross musicalsharp musicalflat malesymbol "
             "femalesymbol telephone telephonerecorder phonographcopyright caret singlelowquotemark doublelowquotemark"},
    {0x0CDF, "hebrew_doublelowline hebrew_aleph hebrew_bet hebrew_gimel hebrew_dalet hebrew_he hebrew_waw hebrew_zain "
             "hebrew_chet hebrew_tet hebrew_yod hebrew_finalkaph hebrew_kaph hebrew_lamed hebrew_finalmem hebrew_mem "
             "hebrew_finalnun hebrew_nun hebrew_samech hebrew_ayin hebrew_finalpe hebrew_pe hebrew_finalzade hebrew_zade "
             "hebrew_qoph hebrew_resh hebrew_shin hebrew_taw"},
    {0x0DA1, "Thai_kokai Thai_khokhai Thai_khokhuat Thai_khokhwai Thai_khokhon Thai_khorakhang Thai_ngongu Thai_chochan "
             "Thai_choching Thai_chochang Thai_soso Thai_chochoe Thai_yoying Thai_dochada Thai_topatak Thai_thothan "
             "Thai_thonangmontho Thai_thophuthao Thai_nonen Thai_dodek Thai_totao Thai_thothung Thai_thothahan "
             "Thai_thothong Thai_nonu Thai_bobaimai Thai_popla Thai_phophung Thai_fofa Thai_phophan Thai_fofan "
             "Thai_phosamphao Thai_moma Thai_yoyak Thai_rorua Thai_ru Thai_loling Thai_lu Thai_wowaen Thai_sosala "
             "Thai_sorusi Thai_sosua Thai_hohip Thai_lochula Thai_oang Thai_honokhuk Thai_paiyannoi Thai_saraa "
             "Thai_maihanakat Thai_saraaa Thai_saraam Thai_sarai Thai_saraii Thai_saraue Thai_sarauee Thai_sarau "
             "Thai_sarauu Thai_phinthu -4 Thai_baht Thai_sarae Thai_saraae Thai_sarao Thai_saraaimaimuan "
             "Thai_saraaimaimalai Thai_lakkhangyao Thai_maiyamok Thai_maitaikhu Thai_maiek Thai_maitho Thai_maitri "
             "Thai_maichattawa Thai_thanthakhat Thai_nikhahit -2 Thai_leksun Thai_leknung Thai_leksong Thai_leksam "
             "Thai_leksi Thai_lekha Thai_lekhok Thai_lekchet Thai_lekpaet Thai_lekkao"},
    {0x0EA1, "Hangul_Kiyeog Hangul_SsangKiyeog Hangul_KiyeogSios Hangul_Nieun Hangul_NieunJieuj Hangul_NieunHieuh "
             "Hangul_Dikeud Hangul_SsangDikeud Hangul_Rieul Hangul_RieulKiyeog Hangul_RieulMieum Hangul_RieulPieub "
             "Hangul_RieulSios Hangul_RieulTieut Hangul_RieulPhieuf Hangul_RieulHieuh Hangul_Mieum Hangul_Pieub "
             "Hangul_SsangPieub Hangul_PieubSios Hangul_Sios Hangul_SsangSios Hangul_Ieung Hangul_Jieuj Hangul_SsangJieuj "
             "Hangul_Cieuc Hangul_Khieuq Hangul_Tieut Hangul_Phieuf Hangul_Hieuh Hangul_A Hangul_AE Hangul_YA Hangul_YAE "
             "Hangul_EO Hangul_E Hangul_YEO Hangul_YE Hangul_O Hangul_WA Hangul_WAE Hangul_OE Hangul_YO Hangul_U "
             "Hangul_WEO Hangul_WE Hangul_WI Hangul_YU Hangul_EU Hangul_YI Hangul_I"},
    {0x13BC, "OE oe Ydiaeresis"},
    {0x20AC, "EuroSign"},
    {UNICODE + 0x012C, "Ibreve ibreve"},
    {UNICODE + 0x0174, "Wcircumflex wcircumflex Ycircumflex ycircumflex"},
    {UNICODE + 0x018F, "SCHWA"},
    {UNICODE + 0x019F, "Obarred Ohorn ohorn"},
    {UNICODE + 0x01AF, "Uhorn uhorn -4 Zstroke zstroke EZH"},
    {UNICODE + 0x01D1, "Ocaron ocaron"},
    {UNICODE + 0x01E6, "Gcaron gcaron"},
    {UNICODE + 0x0259, "schwa"},
    {UNICODE + 0x0275, "obarred"},
    {UNICODE + 0x0292, "ezh"},
    {UNICODE + 0x0300, "combining_grave combining_acute -1 combining_tilde -5 combining_hook"},
    {UNICODE + 0x0323, "combining_belowdot"},
    {UNICODE + 0x0492, "Cyrillic_GHE_bar Cyrillic_ghe_bar -2 Cyrillic_ZHE_descender Cyrillic_zhe_descender -2 "
                       "Cyrillic_KA_descender Cyrillic_ka_descender Cyrillic_KA_vertstroke Cyrillic_ka_vertstroke -4 "
                       "Cyrillic_EN_descender Cyrillic_en_descender -10 Cyrillic_U_straight Cyrillic_u_straight "
                       "Cyrillic_U_straight_bar Cyrillic_u_straight_bar Cyrillic_HA_descender Cyrillic_ha_descender -2 "
                       "Cyrillic_CHE_descender Cyrillic_che_descender Cyrillic_CHE_vertstroke Cyrillic_che_vertstroke "
                       "Cyrillic_SHHA Cyrillic_shha"},
    {UNICODE + 0x04D8, "Cyrillic_SCHWA Cyrillic_schwa -8 Cyrillic_I_macron Cyrillic_i_macron -4 Cyrillic_O_bar "
                       "Cyrillic_o_bar -4 Cyrillic_U_macron Cyrillic_u_macron"},
    {UNICODE + 0x0531, "Armenian_AYB Armenian_BEN Armenian_GIM Armenian_DA Armenian_YECH Armenian_ZA Armenian_E "
                       "Armenian_AT Armenian_TO Armenian_ZHE Armenian_INI Armenian_LYUN Armenian_KHE Armenian_TSA "
                       "Armenian_KEN Armenian_HO Armenian_DZA Armenian_GHAT Armenian_TCHE Armenian_MEN Armenian_HI "
                       "Armenian_NU Armenian_SHA Armenian_VO Armenian_CHA Armenian_PE Armenian_JE Armenian_RA Armenian_SE "
                       "Armenian_VEV Armenian_TYUN Armenian_RE Armenian_TSO Armenian_VYUN Armenian_PYUR Armenian_KE "
                       "Armenian_O Armenian_FE -3 Armenian_apostrophe Armenian_accent Armenian_exclam "
                       "Armenian_separation_mark Armenian_question -2 Armenian_ayb Armenian_ben Armenian_gim Armenian_da "
                       "Armenian_yech Armenian_za Armenian_e Armenian_at Armenian_to Armenian_zhe Armenian_ini "
                       "Armenian_lyun Armenian_khe Armenian_tsa Armenian_ken Armenian_ho Armenian_dza Armenian_ghat "
                       "Armenian_tche Armenian_men Armenian_hi Armenian_nu Armenian_sha Armenian_vo Armenian_cha "
                       "Armenian_pe Armenian_je Armenian_ra Armenian_se Armenian_vev Armenian_tyun Armenian_re "
                       "Armenian_tso Armenian_vyun Armenian_pyur Armenian_ke Armenian_o Armenian_fe Armenian_ligature_ew "
                       "-1 Armenian_full_stop Armenian_hyphen"},
    {UNICODE + 0x0653, "Arabic_madda_above Arabic_hamza_above Arabic_hamza_below -10 Arabic_0 Arabic_1 Arabic_2 Arabic_3 "
                       "Arabic_4 Arabic_5 Arabic_6 Arabic_7 Arabic_8 Arabic_9 Arabic_percent -5 Arabic_superscript_alef -8 "
                       "Arabic_tteh -4 Arabic_peh -7 Arabic_tcheh -1 Arabic_ddal -8 Arabic_rreh -6 Arabic_jeh -11 "
                       "Arabic_veh -4 Arabic_keheh -5 Arabic_gaf -10 Arabic_noon_ghunna -3 Arabic_heh_doachashmee -2 "
                       "Arabic_heh_goal -10 Farsi_yeh -5 Arabic_yeh_baree -1 Arabic_fullstop"},
    {UNICODE + 0x06F0, "Farsi_0 Farsi_1 Farsi_2 Farsi_3 Farsi_4 Farsi_5 Farsi_6 Farsi_7 Farsi_8 Farsi_9"},
    {UNICODE + 0x10D0, "Georgian_an Georgian_ban Georgian_gan Georgian_don Georgian_en Georgian_vin Georgian_zen "
                       "Georgian_tan Georgian_in Georgian_kan Georgian_las Georgian_man Georgian_nar Georgian_on "
                       "Georgian_par Georgian_zhar Georgian_rae Georgian_san Georgian_tar Georgian_un Georgian_phar "
                       "Georgian_khar Georgian_ghan Georgian_qar Georgian_shin Georgian_chin Georgian_can Georgian_jil "
                       "Georgian_cil Georgian_char Georgian_xan Georgian_jhan Georgian_hae Georgian_he Georgian_hie "
                       "Georgian_we Georgian_har Georgian_hoe Georgian_fi"},
    {UNICODE + 0x1E02, "Babovedot babovedot -6 Dabovedot dabovedot"},
    {UNICODE + 0x1E1E, "Fabovedot fabovedot"},
    {UNICODE + 0x1E36, "Lbelowdot lbelowdot -8 Mabovedot mabovedot"},
    {UNICODE + 0x1E56, "Pabovedot pabovedot -8 Sabovedot sabovedot -8 Tabovedot tabovedot"},
    {UNICODE + 0x1E80, "Wgrave wgrave Wacute wacute Wdiaeresis wdiaeresis -4 Xabovedot xabovedot"},
    {UNICODE + 0x1EA0, "Abelowdot abelowdot Ahook ahook Acircumflexacute acircumflexacute Acircumflexgrave "
                       "acircumflexgrave Acircumflexhook acircumflexhook Acircumflextilde acircumflextilde "
                       "Acircumflexbelowdot acircumflexbelowdot Abreveacute abreveacute Abrevegrave abrevegrave Abrevehook "
                       "abrevehook Abrevetilde abrevetilde Abrevebelowdot abrevebelowdot Ebelowdot ebelowdot Ehook ehook "
                       "Etilde etilde Ecircumflexacute ecircumflexacute Ecircumflexgrave ecircumflexgrave Ecircumflexhook "
                       "ecircumflexhook Ecircumflextilde ecircumflextilde Ecircumflexbelowdot ecircumflexbelowdot Ihook "
                       "ihook Ibelowdot ibelowdot Obelowdot obelowdot Ohook ohook Ocircumflexacute ocircumflexacute "
                       "Ocircumflexgrave ocircumflexgrave Ocircumflexhook ocircumflexhook Ocircumflextilde "
                       "ocircumflextilde Ocircumflexbelowdot ocircumflexbelowdot Ohornacute ohornacute Ohorngrave "
                       "ohorngrave Ohornhook ohornhook Ohorntilde ohorntilde Ohornbelowdot ohornbelowdot Ubelowdot "
                       "ubelowdot Uhook uhook Uhornacute uhornacute Uhorngrave uhorngrave Uhornhook uhornhook Uhorntilde "
                       "uhorntilde Uhornbelowdot uhornbelowdot Ygrave ygrave Ybelowdot ybelowdot Yhook yhook Ytilde ytilde"},
    {UNICODE + 0x2070, "zerosuperior -3 foursuperior fivesuperior sixsuperior sevensuperior eightsuperior ninesuperior -6 "
                       "zerosubscript onesubscript twosubscript threesubscript foursubscript fivesubscript sixsubscript "
                       "sevensubscript eightsubscript ninesubscript"},
    {UNICODE + 0x20A0, "EcuSign ColonSign CruzeiroSign FFrancSign LiraSign MillSign NairaSign PesetaSign RupeeSign WonSign "
                       "NewSheqelSign DongSign"},
    {UNICODE + 0x2202, "partdifferential -2 emptyset -2 elementof notelementof -1 containsas"},
    {UNICODE + 0x221A, "squareroot cuberoot fourthroot"},
    {UNICODE + 0x222C, "dintegral tintegral -7 because"},
    {UNICODE + 0x2247, "notapproxeq approxeq"},
    {UNICODE + 0x2262, "notidentical stricteq"},
};
// Second names for the same symbols.
static const struct { u16 symbol; const char *name; } OTHER_NAMES[] = {
    {0xFF55, "Page_Up"}, {0xFF56, "Page_Down"}, {0xFF9A, "KP_Page_Up"}, {0xFF9B, "KP_Page_Down"}, {0x00AB, "guillemotleft"},
    {0x00BB, "guillemotright"}, {0x00BA, "masculine"}, {0x0027, "quoteright"}, {0x0060, "quoteleft"}, {0x00D0, "Eth"},
    {0x00DE, "Thorn"}, {0xFF7E, "ISO_Group_Shift"}, {0xFF7E, "script_switch"}, {0xFE53, "dead_perispomeni"},
    {0x03A2, "kappa"}, {0x06A8, "Serbian_je"}, {0x06B8, "Serbian_JE"}, {0x05E7, "Arabic_heh"}, {0x07CB, "Greek_LAMBDA"},
    {0x07EB, "Greek_lambda"},
};

static u32 parse_digits(const char *s, size_t len, u32 base) {
    u32 value = 0;
    if (!len || len > 8) return 0;
    for (size_t i = 0; i < len; i++) {
        int digit = is_digit(s[i]) ? s[i] - '0' : to_upper(s[i]) - 'A' + 10;
        if (digit < 0 || digit >= (int)base) return 0;
        value = value * base + (u32)digit;
    }
    return value;
}

static u32 find_in_run(u32 symbol, const char *names, const char *name, size_t len) {
    for (const char *p = names; *p; symbol++) {
        size_t n = strcspn(p, " ");
        if (*p == '-') symbol += parse_digits(p + 1, n - 1, 10) - 1;
        else if (n == len && !memcmp(p, name, n)) return symbol;
        p += n;
        p += *p == ' ';
    }
    return 0;
}

u32 symbol_from_name(const char *name, size_t len) {
    if (len == 1) return (u8)name[0];                                 // letters and digits
    if (len == 8 && !memcmp(name, "NoSymbol", 8)) return 0;
    if (len > 2 && name[0] == '0' && name[1] == 'x') return parse_digits(name + 2, len - 2, 16);
    if (len > 3 && !memcmp(name, "XF86", MIN(len, 4))) return 0;      // media keys
    for (size_t i = 0; i < COUNT(NAMES); i++) {
        u32 symbol = find_in_run(NAMES[i].first, NAMES[i].names, name, len);
        if (symbol) return symbol;
    }
    for (size_t i = 0; i < COUNT(OTHER_NAMES); i++)
        if (strlen(OTHER_NAMES[i].name) == len && !memcmp(OTHER_NAMES[i].name, name, len)) return OTHER_NAMES[i].symbol;
    u32 code = name[0] == 'U' ? parse_digits(name + 1, len - 1, 16) : 0;  // U20AC
    return code >= 0x100 && code <= 0x10FFFF ? UNICODE + code : code <= 0xFF ? code : 0;
}
