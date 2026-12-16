//! Design tokens enforcing a strict 4px spatial grid, 4-tier typographic scale, and Fitts's Law hit targets.

pub const SPACE_1: f32 = 4.0;
pub const SPACE_2: f32 = 8.0;
pub const SPACE_3: f32 = 12.0;
pub const SPACE_4: f32 = 16.0;
pub const SPACE_6: f32 = 24.0;
pub const SPACE_8: f32 = 32.0;

pub const R_SM: f32 = 6.0;
pub const R_MD: f32 = 8.0;
pub const R_LG: f32 = 10.0;
pub const R_XL: f32 = 12.0;

pub const TYPE_SECTION: f32 = 11.5;
pub const TYPE_META: f32 = 12.0;
pub const TYPE_NUM: f32 = 13.0;
pub const TYPE_BODY: f32 = 14.0;
pub const TYPE_TITLE: f32 = 20.0;

pub const SLIDER_HIT_HEIGHT: f32 = 32.0;
pub const BUTTON_MIN_HEIGHT: f32 = 32.0;
pub const ROW_MIN_HEIGHT: f32 = 44.0;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn spacing_and_fitts_adhere_to_4px_grid() {
        for v in [SPACE_1, SPACE_2, SPACE_3, SPACE_4, SPACE_6, SPACE_8, SLIDER_HIT_HEIGHT, BUTTON_MIN_HEIGHT, ROW_MIN_HEIGHT] {
            assert_eq!(v % 4.0, 0.0, "token {v} must be divisible by 4px");
        }
        const {
            assert!(SPACE_1 < SPACE_2 && SPACE_2 < SPACE_3 && SPACE_3 < SPACE_4 && SPACE_4 < SPACE_6 && SPACE_6 < SPACE_8);
            assert!(R_SM < R_MD && R_MD < R_LG && R_LG < R_XL);
        }
    }

    #[test]
    fn fitts_minimums_and_type_scale_monotonicity() {
        const {
            assert!(SLIDER_HIT_HEIGHT >= 32.0 && BUTTON_MIN_HEIGHT >= 32.0 && ROW_MIN_HEIGHT >= 44.0);
            assert!(TYPE_SECTION < TYPE_META && TYPE_META < TYPE_NUM && TYPE_NUM < TYPE_BODY && TYPE_BODY < TYPE_TITLE);
        }
    }
}
