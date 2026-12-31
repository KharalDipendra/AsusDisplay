#include "words.h"

// The texts themselves, because pointers to texts this short would take more room than they do.
static const char WORDS[LANGUAGE_COUNT][WORD_COUNT][25] = {
    [LANGUAGE_EN] = {"Picture", "Color", "Gaming", "OLED Care", "Spatial", "Inputs", "HotKeys",
                     "System", "Light Bar", "ProArt & Dial", "ZenScreen", "Profiles", "Settings"},
    [LANGUAGE_FR] = {"Image", "Couleur", "Jeu", "Soin OLED", "Spatial 3D", "Entrées", "Raccourcis",
                     "Système", "Barre lumineuse", "ProArt et Dial", "ZenScreen", "Profils",
                     "Paramètres"},
    [LANGUAGE_DE] = {"Bild", "Farbe", "Spiele", "OLED-Schutz", "Räumlich", "Eingänge",
                     "Tastenkürzel", "System", "Lichtleiste", "ProArt & Rad", "ZenScreen",
                     "Profile", "Einstellungen"},
    [LANGUAGE_ES] = {"Imagen", "Color", "Juegos", "Cuidado OLED", "Espacial", "Entradas", "Atajos",
                     "Sistema", "Barra de luz", "ProArt y Dial", "ZenScreen", "Perfiles",
                     "Ajustes"},
    [LANGUAGE_IT] = {"Immagine", "Colore", "Gioco", "Cura OLED", "Spaziale", "Ingressi",
                     "Scorciatoie", "Sistema", "Barra luminosa", "ProArt e Dial", "ZenScreen",
                     "Profili", "Impostazioni"},
    [LANGUAGE_PT] = {"Imagem", "Cor", "Jogos", "Cuidado OLED", "Espacial", "Entradas", "Atalhos",
                     "Sistema", "Barra de luz", "ProArt e Dial", "ZenScreen", "Perfis",
                     "Definições"},
    [LANGUAGE_RU] = {"Изображение", "Цвет", "Игры", "Защита OLED", "Пространство", "Входы",
                     "Клавиши", "Система", "Подсветка", "ProArt и Dial", "ZenScreen", "Профили",
                     "Настройки"},
    [LANGUAGE_PL] = {"Obraz", "Kolor", "Granie", "Ochrona OLED", "Przestrzenny", "Wejścia",
                     "Skróty", "System", "Listwa LED", "ProArt i Dial", "ZenScreen", "Profile",
                     "Ustawienia"},
    [LANGUAGE_JA] = {"映像", "カラー", "ゲーミング", "OLEDケア", "空間3D", "入力", "ホットキー",
                     "システム", "ライトバー", "ProArt・ダイヤル", "ZenScreen", "プロファイル",
                     "設定"},
    [LANGUAGE_ZH_CN] = {"图像", "色彩", "游戏", "OLED 保护", "空间 3D", "输入源", "快捷键", "系统",
                        "屏幕挂灯", "ProArt 与旋钮", "ZenScreen", "配置文件", "设置"},
    [LANGUAGE_ZH_TW] = {"影像", "色彩", "遊戲", "OLED 護眼", "空間 3D", "輸入訊號", "快捷鍵",
                        "系統", "螢幕掛燈", "ProArt 與旋鈕", "ZenScreen", "設定檔", "設定"},
    [LANGUAGE_KO] = {"화면", "색상", "게이밍", "OLED 관리", "공간 3D", "입력", "단축키", "시스템",
                     "라이트 바", "ProArt 및 다이얼", "ZenScreen", "프로필", "설정"},
};

const char *word_in(Language language, Word word) {
    return WORDS[language][word];
}
