//! Lightweight multi-language localization synced optionally with monitor OSD language (VCP 0xCC).

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum UiLanguage {
    #[default]
    En,
    Fr,
    De,
    Es,
    It,
    Ja,
    Ko,
    ZhCn,
    ZhTw,
    Pt,
    Ru,
    Pl,
}

impl UiLanguage {
    pub const ALL: [Self; 12] = [
        Self::En,
        Self::Fr,
        Self::De,
        Self::Es,
        Self::It,
        Self::Ja,
        Self::Ko,
        Self::ZhCn,
        Self::ZhTw,
        Self::Pt,
        Self::Ru,
        Self::Pl,
    ];

    pub fn id(self) -> &'static str {
        match self {
            Self::En => "en",
            Self::Fr => "fr",
            Self::De => "de",
            Self::Es => "es",
            Self::It => "it",
            Self::Ja => "ja",
            Self::Ko => "ko",
            Self::ZhCn => "zh-cn",
            Self::ZhTw => "zh-tw",
            Self::Pt => "pt-pt",
            Self::Ru => "ru",
            Self::Pl => "pl",
        }
    }

    pub fn parse(s: &str) -> Self {
        match s.trim().to_ascii_lowercase().as_str() {
            "fr" => Self::Fr,
            "de" => Self::De,
            "es" => Self::Es,
            "it" => Self::It,
            "ja" | "jp" => Self::Ja,
            "ko" => Self::Ko,
            "zh-cn" => Self::ZhCn,
            "zh-tw" => Self::ZhTw,
            "pt" | "pt-pt" | "pt-br" => Self::Pt,
            "ru" => Self::Ru,
            "pl" => Self::Pl,
            _ => Self::En,
        }
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::En => "English",
            Self::Fr => "Français",
            Self::De => "Deutsch",
            Self::Es => "Español",
            Self::It => "Italiano",
            Self::Ja => "日本語",
            Self::Ko => "한국어",
            Self::ZhCn => "简体中文",
            Self::ZhTw => "繁體中文",
            Self::Pt => "Português",
            Self::Ru => "Русский",
            Self::Pl => "Polski",
        }
    }

    /// MCCS VCP `0xCC` OSD language code.
    pub fn osd_choice_name(self) -> &'static str {
        self.id()
    }

    pub fn from_osd_choice_name(name: &str) -> Option<Self> {
        Some(match name {
            "en" => Self::En,
            "fr" => Self::Fr,
            "de" => Self::De,
            "es" => Self::Es,
            "it" => Self::It,
            "ja" => Self::Ja,
            "ko" => Self::Ko,
            "zh-cn" => Self::ZhCn,
            "zh-tw" => Self::ZhTw,
            "pt-pt" | "pt-br" => Self::Pt,
            "ru" => Self::Ru,
            "pl" => Self::Pl,
            _ => return None,
        })
    }
}

pub fn tr(lang: UiLanguage, key: &'static str) -> &'static str {
    match (lang, key) {
        (UiLanguage::Fr, "picture") => "Image",
        (UiLanguage::Fr, "color") => "Couleur",
        (UiLanguage::Fr, "gaming") => "Jeu",
        (UiLanguage::Fr, "oled") => "Soin OLED",
        (UiLanguage::Fr, "inputs") => "Entrées",
        (UiLanguage::Fr, "multiscreen") => "Multi-écran",
        (UiLanguage::Fr, "hotkeys") => "Raccourcis",
        (UiLanguage::Fr, "system") => "Système",
        (UiLanguage::Fr, "lightbar") => "Barre lumineuse",
        (UiLanguage::Fr, "profiles") => "Profils",
        (UiLanguage::Fr, "settings") => "Paramètres",

        (UiLanguage::De, "picture") => "Bild",
        (UiLanguage::De, "color") => "Farbe",
        (UiLanguage::De, "gaming") => "Gaming",
        (UiLanguage::De, "oled") => "OLED-Schutz",
        (UiLanguage::De, "inputs") => "Eingänge",
        (UiLanguage::De, "multiscreen") => "MultiScreen",
        (UiLanguage::De, "hotkeys") => "Tastenkürzel",
        (UiLanguage::De, "system") => "System",
        (UiLanguage::De, "lightbar") => "Light Bar",
        (UiLanguage::De, "profiles") => "Profile",
        (UiLanguage::De, "settings") => "Einstellungen",

        (UiLanguage::Ja, "picture") => "映像",
        (UiLanguage::Ja, "color") => "カラー",
        (UiLanguage::Ja, "gaming") => "ゲーミング",
        (UiLanguage::Ja, "oled") => "OLEDケア",
        (UiLanguage::Ja, "inputs") => "入力",
        (UiLanguage::Ja, "multiscreen") => "マルチ画面",
        (UiLanguage::Ja, "hotkeys") => "ホットキー",
        (UiLanguage::Ja, "system") => "システム",
        (UiLanguage::Ja, "lightbar") => "ライトバー",
        (UiLanguage::Ja, "profiles") => "プロファイル",
        (UiLanguage::Ja, "settings") => "設定",

        (UiLanguage::ZhCn, "picture") => "图像",
        (UiLanguage::ZhCn, "color") => "色彩",
        (UiLanguage::ZhCn, "gaming") => "游戏",
        (UiLanguage::ZhCn, "oled") => "OLED 保护",
        (UiLanguage::ZhCn, "inputs") => "输入源",
        (UiLanguage::ZhCn, "multiscreen") => "多屏分屏",
        (UiLanguage::ZhCn, "hotkeys") => "快捷键",
        (UiLanguage::ZhCn, "system") => "系统",
        (UiLanguage::ZhCn, "lightbar") => "屏幕挂灯",
        (UiLanguage::ZhCn, "profiles") => "配置文件",
        (UiLanguage::ZhCn, "settings") => "设置",

        (UiLanguage::ZhTw, "picture") => "影像",
        (UiLanguage::ZhTw, "color") => "色彩",
        (UiLanguage::ZhTw, "gaming") => "遊戲",
        (UiLanguage::ZhTw, "oled") => "OLED 護眼",
        (UiLanguage::ZhTw, "inputs") => "輸入訊號",
        (UiLanguage::ZhTw, "multiscreen") => "多螢幕分割",
        (UiLanguage::ZhTw, "hotkeys") => "快捷鍵",
        (UiLanguage::ZhTw, "system") => "系統",
        (UiLanguage::ZhTw, "lightbar") => "螢幕掛燈",
        (UiLanguage::ZhTw, "profiles") => "設定檔",
        (UiLanguage::ZhTw, "settings") => "設定",

        (UiLanguage::Ko, "picture") => "화면",
        (UiLanguage::Ko, "color") => "색상",
        (UiLanguage::Ko, "gaming") => "게이밍",
        (UiLanguage::Ko, "oled") => "OLED 관리",
        (UiLanguage::Ko, "inputs") => "입력",
        (UiLanguage::Ko, "multiscreen") => "멀티 스크린",
        (UiLanguage::Ko, "hotkeys") => "단축키",
        (UiLanguage::Ko, "system") => "시스템",
        (UiLanguage::Ko, "lightbar") => "라이트 바",
        (UiLanguage::Ko, "profiles") => "프로필",
        (UiLanguage::Ko, "settings") => "설정",

        (_, "picture") => "Picture",
        (_, "color") => "Color",
        (_, "gaming") => "Gaming",
        (_, "oled") => "OLED Care",
        (_, "spatial") => "Spatial",
        (_, "inputs") => "Inputs",
        (_, "multiscreen") => "MultiScreen",
        (_, "hotkeys") => "HotKeys",
        (_, "system") => "System",
        (_, "lightbar") => "Light Bar",
        (_, "proart") => "ProArt & Dial",
        (_, "zenscreen") => "ZenScreen",
        (_, "profiles") => "Profiles",
        (_, "settings") => "Settings",
        (_, other) => other,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn language_round_trip_and_translations() {
        assert_eq!(UiLanguage::ALL.len(), 12);
        for lang in UiLanguage::ALL {
            assert_eq!(UiLanguage::from_osd_choice_name(lang.osd_choice_name()), Some(lang));
            assert_eq!(UiLanguage::parse(lang.id()), lang);
            assert!(!lang.label().is_empty());
            assert!(!tr(lang, "picture").is_empty());
        }
        assert_eq!(UiLanguage::from_osd_choice_name("pt-br"), Some(UiLanguage::Pt));
        assert_eq!(UiLanguage::from_osd_choice_name("unknown"), None);
        assert_eq!(tr(UiLanguage::En, "picture"), "Picture");
        assert_eq!(tr(UiLanguage::Ja, "picture"), "映像");
        assert_eq!(tr(UiLanguage::ZhCn, "settings"), "设置");
    }
}
