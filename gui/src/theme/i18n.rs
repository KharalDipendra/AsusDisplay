//! Table-driven O(1) 12-language localization synced optionally with monitor OSD language (VCP 0xCC).

use serde::{Deserialize, Serialize};

#[repr(usize)]
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum UiLanguage {
    #[default]
    En = 0, Fr = 1, De = 2, Es = 3, It = 4,
    #[serde(rename = "pt-pt", alias = "pt")]
    Pt = 5, Ru = 6, Pl = 7, Ja = 8, ZhCn = 9, ZhTw = 10, Ko = 11,
}

const META: [(&str, &str); 12] = [
    ("en", "English"), ("fr", "Français"), ("de", "Deutsch"), ("es", "Español"),
    ("it", "Italiano"), ("pt-pt", "Português"), ("ru", "Русский"), ("pl", "Polski"),
    ("ja", "日本語"), ("zh-cn", "简体中文"), ("zh-tw", "繁體中文"), ("ko", "한국어"),
];

#[cfg(test)]
pub const KEYS: [&str; 14] = [
    "picture", "color", "gaming", "oled", "spatial", "inputs", "multiscreen",
    "hotkeys", "system", "lightbar", "proart", "zenscreen", "profiles", "settings",
];

const TABLE: [[&str; 14]; 12] = [
    ["Picture", "Color", "Gaming", "OLED Care", "Spatial", "Inputs", "MultiScreen", "HotKeys", "System", "Light Bar", "ProArt & Dial", "ZenScreen", "Profiles", "Settings"],
    ["Image", "Couleur", "Jeu", "Soin OLED", "Spatial 3D", "Entrées", "Multi-écran", "Raccourcis", "Système", "Barre lumineuse", "ProArt et Dial", "ZenScreen", "Profils", "Paramètres"],
    ["Bild", "Farbe", "Spiele", "OLED-Schutz", "Räumlich", "Eingänge", "Mehrbildschirm", "Tastenkürzel", "System", "Lichtleiste", "ProArt & Rad", "ZenScreen", "Profile", "Einstellungen"],
    ["Imagen", "Color", "Juegos", "Cuidado OLED", "Espacial", "Entradas", "Multipantalla", "Atajos", "Sistema", "Barra de luz", "ProArt y Dial", "ZenScreen", "Perfiles", "Ajustes"],
    ["Immagine", "Colore", "Gioco", "Cura OLED", "Spaziale", "Ingressi", "Multischermo", "Scorciatoie", "Sistema", "Barra luminosa", "ProArt e Dial", "ZenScreen", "Profili", "Impostazioni"],
    ["Imagem", "Cor", "Jogos", "Cuidado OLED", "Espacial", "Entradas", "Multiecrã", "Atalhos", "Sistema", "Barra de luz", "ProArt e Dial", "ZenScreen", "Perfis", "Definições"],
    ["Изображение", "Цвет", "Игры", "Защита OLED", "Пространство", "Входы", "Мультиэкран", "Клавиши", "Система", "Подсветка", "ProArt и Dial", "ZenScreen", "Профили", "Настройки"],
    ["Obraz", "Kolor", "Granie", "Ochrona OLED", "Przestrzenny", "Wejścia", "Wiele ekranów", "Skróty", "System", "Listwa LED", "ProArt i Dial", "ZenScreen", "Profile", "Ustawienia"],
    ["映像", "カラー", "ゲーミング", "OLEDケア", "空間3D", "入力", "マルチ画面", "ホットキー", "システム", "ライトバー", "ProArt・ダイヤル", "ZenScreen", "プロファイル", "設定"],
    ["图像", "色彩", "游戏", "OLED 保护", "空间 3D", "输入源", "多屏分屏", "快捷键", "系统", "屏幕挂灯", "ProArt 与旋钮", "ZenScreen", "配置文件", "设置"],
    ["影像", "色彩", "遊戲", "OLED 護眼", "空間 3D", "輸入訊號", "多螢幕分割", "快捷鍵", "系統", "螢幕掛燈", "ProArt 與旋鈕", "ZenScreen", "設定檔", "設定"],
    ["화면", "색상", "게이밍", "OLED 관리", "공간 3D", "입력", "멀티 스크린", "단축키", "시스템", "라이트 바", "ProArt 및 다이얼", "ZenScreen", "프로필", "설정"],
];

impl UiLanguage {
    pub const ALL: [Self; 12] = [Self::En, Self::Fr, Self::De, Self::Es, Self::It, Self::Pt, Self::Ru, Self::Pl, Self::Ja, Self::ZhCn, Self::ZhTw, Self::Ko];
    pub fn id(self) -> &'static str { META[self as usize].0 }
    pub fn label(self) -> &'static str { META[self as usize].1 }
    pub fn osd_choice_name(self) -> &'static str { self.id() }

    pub fn parse(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "fr" => Self::Fr, "de" => Self::De, "es" => Self::Es, "it" => Self::It,
            "pt" | "pt-pt" | "pt-br" => Self::Pt, "ru" => Self::Ru, "pl" => Self::Pl,
            "ja" | "jp" => Self::Ja, "zh-cn" => Self::ZhCn, "zh-tw" => Self::ZhTw, "ko" => Self::Ko,
            _ => Self::En,
        }
    }

    pub fn from_osd_choice_name(name: &str) -> Option<Self> {
        match name.trim().to_ascii_lowercase().as_str() {
            "en" => Some(Self::En), "pt-br" => Some(Self::Pt),
            other => Self::ALL.into_iter().find(|l| l.id() == other),
        }
    }
}

#[inline]
pub fn tr_idx(lang: UiLanguage, idx: usize) -> &'static str { TABLE[lang as usize].get(idx).copied().unwrap_or("") }

#[cfg(test)]
pub fn tr(lang: UiLanguage, key: &'static str) -> &'static str {
    KEYS.iter().position(|&k| k == key).map_or(key, |i| TABLE[lang as usize][i])
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn all_12_languages_round_trip_and_translate_at_least_70_percent() {
        assert_eq!(UiLanguage::ALL.len(), 12);
        for lang in UiLanguage::ALL {
            assert_eq!(UiLanguage::parse(lang.id()), lang);
            assert_eq!(UiLanguage::from_osd_choice_name(lang.osd_choice_name()), Some(lang));
            assert!(!lang.label().is_empty());
            let j = serde_json::to_string(&lang).unwrap();
            assert_eq!(j, format!("\"{}\"", lang.id()));
            assert_eq!(serde_json::from_str::<UiLanguage>(&j).unwrap(), lang);
            if lang != UiLanguage::En {
                let n = KEYS.iter().enumerate().filter(|&(i, k)| {
                    let v = tr(lang, k);
                    assert_eq!(v, tr_idx(lang, i));
                    !v.is_empty() && v != tr(UiLanguage::En, k)
                }).count();
                assert!(n * 10 >= KEYS.len() * 7, "{lang:?} only translated {n}/{}", KEYS.len());
            }
        }
        assert_eq!((UiLanguage::parse("pt"), serde_json::from_str::<UiLanguage>("\"pt\"").unwrap(), UiLanguage::from_osd_choice_name("pt-br"), UiLanguage::from_osd_choice_name("unknown")), (UiLanguage::Pt, UiLanguage::Pt, Some(UiLanguage::Pt), None));
        assert_eq!((tr(UiLanguage::En, "picture"), tr(UiLanguage::Ja, "picture"), tr(UiLanguage::ZhCn, "settings")), ("Picture", "映像", "设置"));
    }
}
