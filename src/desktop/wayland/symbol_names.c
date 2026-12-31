// The names of keyboard symbols, as the text form of a keyboard layout uses them.
#include "wayland.h"
#include "base/text.h"
#include <string.h>

// Added to the code of characters that came late.
enum { UNICODE = 0x01000000 };

// Runs of consecutive codes; "-3" skips three of them. Each name begins with the run's prefix. The
// common ones come first. What types nothing we know of is left out.
static const struct {
    u32 first;
    char prefix[12];
    const char *names;
} NAMES[] = {
    {0x0020, "",
     "space exclam quotedbl numbersign dollar percent ampersand apostrophe parenleft parenright "
     "asterisk plus comma minus period slash"},
    {0x003A, "", "colon semicolon less equal greater question at"},
    {0x005B, "", "bracketleft backslash bracketright asciicircum underscore grave"},
    {0x007B, "", "braceleft bar braceright asciitilde"},
    {0xFFE1, "",
     "Shift_L Shift_R Control_L Control_R Caps_Lock Shift_Lock Meta_L Meta_R Alt_L Alt_R Super_L "
     "Super_R Hyper_L Hyper_R"},
    {0xFF08, "", "BackSpace Tab Linefeed Clear -1 Return -5 Pause Scroll_Lock Sys_Req -5 Escape"},
    {0xFF20, "", "Multi_key"},
    {0xFF50, "", "Home Left Up Right Down Prior Next End Begin"},
    {0xFF60, "", "Select Print Execute Insert -1 Undo Redo Menu Find Cancel Help Break"},
    {0xFF7E, "", "Mode_switch Num_Lock"},
    {0xFF80, "KP_",
     "Space -8 Tab -3 Enter -3 F1 F2 F3 F4 Home Left Up Right Down Prior Next End Begin Insert "
     "Delete -10 Multiply Add Separator Subtract Decimal Divide 0 1 2 3 4 5 6 7 8 9 -3 Equal"},
    {0xFFBE, "", "F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 F12"},
    {0xFFFF, "", "Delete"},
    {0xFE01, "ISO_",
     "Lock Level2_Latch Level3_Shift Level3_Latch Level3_Lock Group_Latch Group_Lock Next_Group "
     "Next_Group_Lock Prev_Group Prev_Group_Lock First_Group First_Group_Lock Last_Group "
     "Last_Group_Lock"},
    {0xFE11, "", "ISO_Level5_Shift ISO_Level5_Latch ISO_Level5_Lock"},
    {0xFE20, "", "ISO_Left_Tab"},
    {0xFE50, "dead_",
     "grave acute circumflex tilde macron breve abovedot diaeresis abovering doubleacute caron "
     "cedilla ogonek iota voiced_sound semivoiced_sound belowdot hook horn stroke"},
    {0x00A0, "",
     "nobreakspace exclamdown cent sterling currency yen brokenbar section diaeresis copyright "
     "ordfeminine guillemetleft notsign hyphen registered macron degree plusminus twosuperior "
     "threesuperior acute mu paragraph periodcentered cedilla onesuperior ordmasculine "
     "guillemetright onequarter onehalf threequarters questiondown Agrave Aacute Acircumflex "
     "Atilde Adiaeresis Aring AE Ccedilla Egrave Eacute Ecircumflex Ediaeresis Igrave Iacute "
     "Icircumflex Idiaeresis ETH Ntilde Ograve Oacute Ocircumflex Otilde Odiaeresis multiply "
     "Oslash Ugrave Uacute Ucircumflex Udiaeresis Yacute THORN ssharp agrave aacute acircumflex "
     "atilde adiaeresis aring ae ccedilla egrave eacute ecircumflex ediaeresis igrave iacute "
     "icircumflex idiaeresis eth ntilde ograve oacute ocircumflex otilde odiaeresis division "
     "oslash ugrave uacute ucircumflex udiaeresis yacute thorn ydiaeresis"},
    {0x01A1, "",
     "Aogonek breve Lstroke -1 Lcaron Sacute -2 Scaron Scedilla Tcaron Zacute -1 Zcaron "
     "Zabovedot -1 aogonek ogonek lstroke -1 lcaron sacute caron -1 scaron scedilla tcaron "
     "zacute doubleacute zcaron zabovedot Racute -2 Abreve -1 Lacute Cacute -1 Ccaron -1 Eogonek "
     "-1 Ecaron -2 Dcaron Dstroke Nacute Ncaron -2 Odoubleacute -2 Rcaron Uring -1 Udoubleacute "
     "-2 Tcedilla -1 racute -2 abreve -1 lacute cacute -1 ccaron -1 eogonek -1 ecaron -2 dcaron "
     "dstroke nacute ncaron -2 odoubleacute -2 rcaron uring -1 udoubleacute -2 tcedilla abovedot"},
    {0x02A1, "",
     "Hstroke -4 Hcircumflex -2 Iabovedot -1 Gbreve Jcircumflex -4 hstroke -4 hcircumflex -2 "
     "idotless -1 gbreve jcircumflex -8 Cabovedot Ccircumflex -14 Gabovedot -2 Gcircumflex -4 "
     "Ubreve Scircumflex -6 cabovedot ccircumflex -14 gabovedot -2 gcircumflex -4 ubreve "
     "scircumflex"},
    {0x03A2, "",
     "kra Rcedilla -1 Itilde Lcedilla -3 Emacron Gcedilla Tslash -6 rcedilla -1 itilde lcedilla "
     "-3 emacron gcedilla tslash ENG -1 eng Amacron -6 Iogonek -4 Eabovedot -2 Imacron -1 "
     "Ncedilla Omacron Kcedilla -5 Uogonek -3 Utilde Umacron -1 amacron -6 iogonek -4 eabovedot "
     "-2 imacron -1 ncedilla omacron kcedilla -5 uogonek -3 utilde umacron"},
    {0x047E, "", "overline"},
    {0x04A1, "kana_",
     "fullstop openingbracket closingbracket comma conjunctive WO a i u e o ya yu yo tsu"},
    {0x04B0, "", "prolongedsound"},
    {0x04B1, "kana_",
     "A I U E O KA KI KU KE KO SA SHI SU SE SO TA CHI TSU TE TO NA NI NU NE NO HA HI FU HE HO MA "
     "MI MU ME MO YA YU YO RA RI RU RE RO WA N"},
    {0x04DE, "", "voicedsound semivoicedsound"},
    {0x05AC, "Arabic_",
     "comma -14 semicolon -3 question_mark -1 hamza maddaonalef hamzaonalef hamzaonwaw "
     "hamzaunderalef hamzaonyeh alef beh tehmarbuta teh theh jeem hah khah dal thal ra zain seen "
     "sheen sad dad tah zah ain ghain -5 tatweel feh qaf kaf lam meem noon ha waw alefmaksura "
     "yeh fathatan dammatan kasratan fatha damma kasra shadda sukun"},
    {0x06A1, "",
     "Serbian_dje Macedonia_gje Cyrillic_io Ukrainian_ie Macedonia_dse Ukrainian_i Ukrainian_yi "
     "Cyrillic_je Cyrillic_lje Cyrillic_nje Serbian_tshe Macedonia_kje Ukrainian_ghe_with_upturn "
     "Byelorussian_shortu Cyrillic_dzhe numerosign Serbian_DJE Macedonia_GJE Cyrillic_IO "
     "Ukrainian_IE Macedonia_DSE Ukrainian_I Ukrainian_YI Cyrillic_JE Cyrillic_LJE Cyrillic_NJE "
     "Serbian_TSHE Macedonia_KJE Ukrainian_GHE_WITH_UPTURN Byelorussian_SHORTU"},
    {0x06BF, "Cyrillic_",
     "DZHE yu a be tse de ie ef ghe ha i shorti ka el em en o pe ya er es te u zhe ve softsign "
     "yeru ze sha e shcha che hardsign YU A BE TSE DE IE EF GHE HA I SHORTI KA EL EM EN O PE YA "
     "ER ES TE U ZHE VE SOFTSIGN YERU ZE SHA E SHCHA CHE HARDSIGN"},
    {0x07A1, "Greek_",
     "ALPHAaccent EPSILONaccent ETAaccent IOTAaccent IOTAdieresis -1 OMICRONaccent UPSILONaccent "
     "UPSILONdieresis -1 OMEGAaccent -2 accentdieresis horizbar -1 alphaaccent epsilonaccent "
     "etaaccent iotaaccent iotadieresis iotaaccentdieresis omicronaccent upsilonaccent "
     "upsilondieresis upsilonaccentdieresis omegaaccent -5 ALPHA BETA GAMMA DELTA EPSILON ZETA "
     "ETA THETA IOTA KAPPA LAMDA MU NU XI OMICRON PI RHO SIGMA -1 TAU UPSILON PHI CHI PSI OMEGA "
     "-7 alpha beta gamma delta epsilon zeta eta theta iota kappa lamda mu nu xi omicron pi rho "
     "sigma finalsmallsigma tau upsilon phi chi psi omega"},
    {0x08BC, "",
     "lessthanequal notequal greaterthanequal integral therefore variation infinity -2 nabla -2 "
     "approximate similarequal -3 ifonlyif implies identical -6 radical -3 includedin includes "
     "intersection union logicaland logicalor -15 partialderivative -6 function -4 leftarrow "
     "uparrow rightarrow downarrow"},
    {0x0AA1, "",
     "emspace enspace em3space em4space digitspace punctspace thinspace hairspace emdash endash "
     "-1 signifblank -1 ellipsis doubbaselinedot onethird twothirds onefifth twofifths "
     "threefifths fourfifths onesixth fivesixths careof -2 figdash leftanglebracket decimalpoint "
     "rightanglebracket -4 oneeighth threeeighths fiveeighths seveneighths -2 trademark "
     "signaturemark -1 leftopentriangle rightopentriangle emopencircle emopenrectangle "
     "leftsinglequotemark rightsinglequotemark leftdoublequotemark rightdoublequotemark "
     "prescription permille minutes seconds -1 latincross -1 filledrectbullet "
     "filledlefttribullet filledrighttribullet emfilledcircle emfilledrect enopencircbullet "
     "enopensquarebullet openrectbullet opentribulletup opentribulletdown openstar "
     "enfilledcircbullet enfilledsqbullet filledtribulletup filledtribulletdown leftpointer "
     "rightpointer club diamond heart -1 maltesecross dagger doubledagger checkmark ballotcross "
     "musicalsharp musicalflat malesymbol femalesymbol telephone telephonerecorder "
     "phonographcopyright caret singlelowquotemark doublelowquotemark"},
    {0x0CDF, "hebrew_",
     "doublelowline aleph bet gimel dalet he waw zain chet tet yod finalkaph kaph lamed finalmem "
     "mem finalnun nun samech ayin finalpe pe finalzade zade qoph resh shin taw"},
    {0x0DA1, "Thai_",
     "kokai khokhai khokhuat khokhwai khokhon khorakhang ngongu chochan choching chochang soso "
     "chochoe yoying dochada topatak thothan thonangmontho thophuthao nonen dodek totao thothung "
     "thothahan thothong nonu bobaimai popla phophung fofa phophan fofan phosamphao moma yoyak "
     "rorua ru loling lu wowaen sosala sorusi sosua hohip lochula oang honokhuk paiyannoi saraa "
     "maihanakat saraaa saraam sarai saraii saraue sarauee sarau sarauu phinthu -4 baht sarae "
     "saraae sarao saraaimaimuan saraaimaimalai lakkhangyao maiyamok maitaikhu maiek maitho "
     "maitri maichattawa thanthakhat nikhahit -2 leksun leknung leksong leksam leksi lekha "
     "lekhok lekchet lekpaet lekkao"},
    {0x0EA1, "Hangul_",
     "Kiyeog SsangKiyeog KiyeogSios Nieun NieunJieuj NieunHieuh Dikeud SsangDikeud Rieul "
     "RieulKiyeog RieulMieum RieulPieub RieulSios RieulTieut RieulPhieuf RieulHieuh Mieum Pieub "
     "SsangPieub PieubSios Sios SsangSios Ieung Jieuj SsangJieuj Cieuc Khieuq Tieut Phieuf Hieuh "
     "A AE YA YAE EO E YEO YE O WA WAE OE YO U WEO WE WI YU EU YI I"},
    {0x13BC, "", "OE oe Ydiaeresis"},
    {0x20AC, "", "EuroSign"},
    {UNICODE + 0x012C, "", "Ibreve ibreve"},
    {UNICODE + 0x0174, "", "Wcircumflex wcircumflex Ycircumflex ycircumflex"},
    {UNICODE + 0x018F, "", "SCHWA"},
    {UNICODE + 0x019F, "", "Obarred Ohorn ohorn"},
    {UNICODE + 0x01AF, "", "Uhorn uhorn -4 Zstroke zstroke EZH"},
    {UNICODE + 0x01D1, "", "Ocaron ocaron"},
    {UNICODE + 0x01E6, "", "Gcaron gcaron"},
    {UNICODE + 0x0259, "", "schwa"},
    {UNICODE + 0x0275, "", "obarred"},
    {UNICODE + 0x0292, "", "ezh"},
    {UNICODE + 0x0300, "combining_", "grave acute -1 tilde -5 hook"},
    {UNICODE + 0x0323, "", "combining_belowdot"},
    {UNICODE + 0x0492, "Cyrillic_",
     "GHE_bar ghe_bar -2 ZHE_descender zhe_descender -2 KA_descender ka_descender KA_vertstroke "
     "ka_vertstroke -4 EN_descender en_descender -10 U_straight u_straight U_straight_bar "
     "u_straight_bar HA_descender ha_descender -2 CHE_descender che_descender CHE_vertstroke "
     "che_vertstroke SHHA shha"},
    {UNICODE + 0x04D8, "Cyrillic_",
     "SCHWA schwa -8 I_macron i_macron -4 O_bar o_bar -4 U_macron u_macron"},
    {UNICODE + 0x0531, "Armenian_",
     "AYB BEN GIM DA YECH ZA E AT TO ZHE INI LYUN KHE TSA KEN HO DZA GHAT TCHE MEN HI NU SHA VO "
     "CHA PE JE RA SE VEV TYUN RE TSO VYUN PYUR KE O FE -3 apostrophe accent exclam "
     "separation_mark question -2 ayb ben gim da yech za e at to zhe ini lyun khe tsa ken ho dza "
     "ghat tche men hi nu sha vo cha pe je ra se vev tyun re tso vyun pyur ke o fe ligature_ew "
     "-1 full_stop hyphen"},
    {UNICODE + 0x0653, "Arabic_",
     "madda_above hamza_above hamza_below -10 0 1 2 3 4 5 6 7 8 9 percent -5 superscript_alef -8 "
     "tteh -4 peh -7 tcheh -1 ddal -8 rreh -6 jeh -11 veh -4 keheh -5 gaf -10 noon_ghunna -3 "
     "heh_doachashmee -2 heh_goal"},
    {UNICODE + 0x06CC, "", "Farsi_yeh -5 Arabic_yeh_baree -1 Arabic_fullstop"},
    {UNICODE + 0x06F0, "Farsi_", "0 1 2 3 4 5 6 7 8 9"},
    {UNICODE + 0x10D0, "Georgian_",
     "an ban gan don en vin zen tan in kan las man nar on par zhar rae san tar un phar khar ghan "
     "qar shin chin can jil cil char xan jhan hae he hie we har hoe fi"},
    {UNICODE + 0x1E02, "", "Babovedot babovedot -6 Dabovedot dabovedot"},
    {UNICODE + 0x1E1E, "", "Fabovedot fabovedot"},
    {UNICODE + 0x1E36, "", "Lbelowdot lbelowdot -8 Mabovedot mabovedot"},
    {UNICODE + 0x1E56, "", "Pabovedot pabovedot -8 Sabovedot sabovedot -8 Tabovedot tabovedot"},
    {UNICODE + 0x1E80, "",
     "Wgrave wgrave Wacute wacute Wdiaeresis wdiaeresis -4 Xabovedot xabovedot"},
    {UNICODE + 0x1EA0, "",
     "Abelowdot abelowdot Ahook ahook Acircumflexacute acircumflexacute Acircumflexgrave "
     "acircumflexgrave Acircumflexhook acircumflexhook Acircumflextilde acircumflextilde "
     "Acircumflexbelowdot acircumflexbelowdot Abreveacute abreveacute Abrevegrave abrevegrave "
     "Abrevehook abrevehook Abrevetilde abrevetilde Abrevebelowdot abrevebelowdot Ebelowdot "
     "ebelowdot Ehook ehook Etilde etilde Ecircumflexacute ecircumflexacute Ecircumflexgrave "
     "ecircumflexgrave Ecircumflexhook ecircumflexhook Ecircumflextilde ecircumflextilde "
     "Ecircumflexbelowdot ecircumflexbelowdot Ihook ihook Ibelowdot ibelowdot Obelowdot "
     "obelowdot Ohook ohook Ocircumflexacute ocircumflexacute Ocircumflexgrave ocircumflexgrave "
     "Ocircumflexhook ocircumflexhook Ocircumflextilde ocircumflextilde Ocircumflexbelowdot "
     "ocircumflexbelowdot Ohornacute ohornacute Ohorngrave ohorngrave Ohornhook ohornhook "
     "Ohorntilde ohorntilde Ohornbelowdot ohornbelowdot Ubelowdot ubelowdot Uhook uhook "
     "Uhornacute uhornacute Uhorngrave uhorngrave Uhornhook uhornhook Uhorntilde uhorntilde "
     "Uhornbelowdot uhornbelowdot Ygrave ygrave Ybelowdot ybelowdot Yhook yhook Ytilde ytilde"},
    {UNICODE + 0x2070, "",
     "zerosuperior -3 foursuperior fivesuperior sixsuperior sevensuperior eightsuperior "
     "ninesuperior -6 zerosubscript onesubscript twosubscript threesubscript foursubscript "
     "fivesubscript sixsubscript sevensubscript eightsubscript ninesubscript"},
    {UNICODE + 0x20A0, "",
     "EcuSign ColonSign CruzeiroSign FFrancSign LiraSign MillSign NairaSign PesetaSign RupeeSign "
     "WonSign NewSheqelSign DongSign"},
    {UNICODE + 0x2202, "", "partdifferential -2 emptyset -2 elementof notelementof -1 containsas"},
    {UNICODE + 0x221A, "", "squareroot cuberoot fourthroot"},
    {UNICODE + 0x222C, "", "dintegral tintegral -7 because"},
    {UNICODE + 0x2247, "", "notapproxeq approxeq"},
    {UNICODE + 0x2262, "", "notidentical stricteq"},
};
// Second names for the same symbols.
static const struct {
    u16 symbol;
    const char *name;
} OTHER_NAMES[] = {
    {0xFF55, "Page_Up"},       {0xFF56, "Page_Down"},
    {0xFF9A, "KP_Page_Up"},    {0xFF9B, "KP_Page_Down"},
    {0x00AB, "guillemotleft"}, {0x00BB, "guillemotright"},
    {0x00BA, "masculine"},     {0x0027, "quoteright"},
    {0x0060, "quoteleft"},     {0x00D0, "Eth"},
    {0x00DE, "Thorn"},         {0xFF7E, "ISO_Group_Shift"},
    {0xFF7E, "script_switch"}, {0xFE53, "dead_perispomeni"},
    {0x03A2, "kappa"},         {0x06A8, "Serbian_je"},
    {0x06B8, "Serbian_JE"},    {0x05E7, "Arabic_heh"},
    {0x07CB, "Greek_LAMBDA"},  {0x07EB, "Greek_lambda"},
};

// 0 when it isn't a number of this base.
static u32 parse_digits(const char *s, size_t len, u32 base) {
    enum { MOST = 8 };
    u32 value = 0;
    if (!len || len > MOST) return 0;
    for (size_t i = 0; i < len; i++) {
        int digit = is_digit(s[i]) ? s[i] - '0' : to_upper(s[i]) - 'A' + 10;
        if (digit < 0 || digit >= (int)base) return 0;
        value = value * base + (u32)digit;
    }
    return value;
}

// `symbol` is what the first of the names stands for.
static u32 find_in_run(u32 symbol, const char *names, const char *name, size_t len) {
    for (const char *p = names; *p; symbol++) {
        size_t n = strcspn(p, " ");
        if (*p == '-')
            symbol += parse_digits(p + 1, n - 1, 10) - 1;
        else if (n == len && !memcmp(p, name, n))
            return symbol;
        p += n;
        p += *p == ' ';
    }
    return 0;
}

static u32 find_name(const char *name, size_t len) {
    for (size_t i = 0; i < COUNT(NAMES); i++) {
        size_t prefix = strlen(NAMES[i].prefix);
        if (len < prefix || memcmp(name, NAMES[i].prefix, prefix)) continue;
        u32 symbol = find_in_run(NAMES[i].first, NAMES[i].names, name + prefix, len - prefix);
        if (symbol) return symbol;
    }
    for (size_t i = 0; i < COUNT(OTHER_NAMES); i++)
        if (strlen(OTHER_NAMES[i].name) == len && !memcmp(OTHER_NAMES[i].name, name, len))
            return OTHER_NAMES[i].symbol;
    return 0;
}

static bool starts_with(const char *name, size_t len, const char *start) {
    return len > strlen(start) && !memcmp(name, start, strlen(start));
}

// U20AC, the character's number.
static u32 unicode_symbol(const char *name, size_t len) {
    enum { LAST_LATIN_1 = 0xFF, LAST = 0x10FFFF };
    if (name[0] != 'U') return 0;
    u32 code = parse_digits(name + 1, len - 1, 16);
    if (code <= LAST_LATIN_1) return code;
    return code <= LAST ? UNICODE + code : 0;
}

u32 symbol_from_name(const char *name, size_t len) {
    // Letters and digits.
    if (len == 1) return (u8)name[0];
    if (starts_with(name, len, "0x")) return parse_digits(name + 2, len - 2, 16);
    // Media keys, which type nothing; and there are many.
    if (starts_with(name, len, "XF86")) return 0;
    u32 symbol = find_name(name, len);
    return symbol ? symbol : unicode_symbol(name, len);
}
