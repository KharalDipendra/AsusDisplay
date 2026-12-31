#include "i18n.h"

static const char *const IDS[LANGUAGE_COUNT] = {"en", "fr", "de", "es", "it", "pt-pt", "ru", "pl", "ja", "zh-cn", "zh-tw", "ko"};
static const char *const LABELS[LANGUAGE_COUNT] = {
    "English", "Français", "Deutsch", "Español", "Italiano", "Português", "Русский", "Polski", "日本語", "简体中文", "繁體中文", "한국어",
};

static const char *const TEXTS[LANGUAGE_COUNT][TR_COUNT] = {
    [LANGUAGE_EN] = {"Picture", "Color", "Gaming", "OLED Care", "Spatial", "Inputs", "HotKeys", "System", "Light Bar", "ProArt & Dial",
                     "ZenScreen", "Profiles", "Settings"},
    [LANGUAGE_FR] = {"Image", "Couleur", "Jeu", "Soin OLED", "Spatial 3D", "Entrées", "Raccourcis", "Système", "Barre lumineuse",
                     "ProArt et Dial", "ZenScreen", "Profils", "Paramètres"},
    [LANGUAGE_DE] = {"Bild", "Farbe", "Spiele", "OLED-Schutz", "Räumlich", "Eingänge", "Tastenkürzel", "System", "Lichtleiste",
                     "ProArt & Rad", "ZenScreen", "Profile", "Einstellungen"},
    [LANGUAGE_ES] = {"Imagen", "Color", "Juegos", "Cuidado OLED", "Espacial", "Entradas", "Atajos", "Sistema", "Barra de luz",
                     "ProArt y Dial", "ZenScreen", "Perfiles", "Ajustes"},
    [LANGUAGE_IT] = {"Immagine", "Colore", "Gioco", "Cura OLED", "Spaziale", "Ingressi", "Scorciatoie", "Sistema", "Barra luminosa",
                     "ProArt e Dial", "ZenScreen", "Profili", "Impostazioni"},
    [LANGUAGE_PT] = {"Imagem", "Cor", "Jogos", "Cuidado OLED", "Espacial", "Entradas", "Atalhos", "Sistema", "Barra de luz",
                     "ProArt e Dial", "ZenScreen", "Perfis", "Definições"},
    [LANGUAGE_RU] = {"Изображение", "Цвет", "Игры", "Защита OLED", "Пространство", "Входы", "Клавиши", "Система", "Подсветка",
                     "ProArt и Dial", "ZenScreen", "Профили", "Настройки"},
    [LANGUAGE_PL] = {"Obraz", "Kolor", "Granie", "Ochrona OLED", "Przestrzenny", "Wejścia", "Skróty", "System", "Listwa LED",
                     "ProArt i Dial", "ZenScreen", "Profile", "Ustawienia"},
    [LANGUAGE_JA] = {"映像", "カラー", "ゲーミング", "OLEDケア", "空間3D", "入力", "ホットキー", "システム", "ライトバー", "ProArt・ダイヤル",
                     "ZenScreen", "プロファイル", "設定"},
    [LANGUAGE_ZH_CN] = {"图像", "色彩", "游戏", "OLED 保护", "空间 3D", "输入源", "快捷键", "系统", "屏幕挂灯", "ProArt 与旋钮", "ZenScreen",
                        "配置文件", "设置"},
    [LANGUAGE_ZH_TW] = {"影像", "色彩", "遊戲", "OLED 護眼", "空間 3D", "輸入訊號", "快捷鍵", "系統", "螢幕掛燈", "ProArt 與旋鈕", "ZenScreen",
                        "設定檔", "設定"},
    [LANGUAGE_KO] = {"화면", "색상", "게이밍", "OLED 관리", "공간 3D", "입력", "단축키", "시스템", "라이트 바", "ProArt 및 다이얼", "ZenScreen",
                     "프로필", "설정"},
};

const char *tr(Language l, TextKey key) { return TEXTS[l][key]; }
const char *language_id(Language l) { return IDS[l]; }
const char *language_label(Language l) { return LABELS[l]; }

// Copies the code in lower case without white space around it, so that it can be compared.
static void clean_code(const char *s, char out[8]) {
    if (!s) s = "";
    while (is_space((u8)*s)) s++;
    size_t n = strlen(s);
    while (n && is_space((u8)s[n - 1])) n--;
    if (n > 7) n = 0;                                       // longer than any code
    for (size_t i = 0; i < n; i++) out[i] = (char)to_lower((u8)s[i]);
    out[n] = 0;
}

bool language_from_osd(const char *choice, Language *out) {
    char code[8];
    clean_code(choice, code);
    if (str_eq(code, "pt-br")) { *out = LANGUAGE_PT; return true; }
    for (int i = 0; i < LANGUAGE_COUNT; i++) {
        if (str_eq(code, IDS[i])) { *out = (Language)i; return true; }
    }
    return false;
}

Language language_parse(const char *s) {
    char code[8];
    Language found;
    if (language_from_osd(s, &found)) return found;
    clean_code(s, code);
    if (str_eq(code, "pt")) return LANGUAGE_PT;
    if (str_eq(code, "jp")) return LANGUAGE_JA;
    return LANGUAGE_EN;
}
