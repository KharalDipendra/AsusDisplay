// The ZenScreen page: battery and power over USB-C of portable monitors.
#include "setting_rows.h"
#include "pages.h"

// ---- what flows where

static const char *text_or_dash(Ui *ui, const Row *r) {
    return r ? setting_text(ui, r) : "–";
}

static void power_input_row(Ui *ui, App *a) {
    const char *label = "USB-C Power Delivery Input";
    const Hint about = hint("Live negotiated charging wattage (0 = paused).");
    const Row *r = monitors_row(&a->monitors, SETTING_PD_IN);
    if (!row_is_usable(r) || !r->state.now.max) {
        ui_value_row(ui, label, about, text_or_dash(ui, r), ui_colors(ui)->subtle);
        return;
    }
    int value = r->state.now.value;
    if (ui_slider_row(ui, "zs-pdin", label, about, &value, r->state.now.max, setting_readout(ui, r),
                      false))
        app_edit(a, SETTING_PD_IN, (u16)value);
}

static void power_card(Ui *ui, App *a) {
    const Palette *palette = ui_colors(ui);
    ui_card(ui, "ZenScreen Power Status");
    ui_value_row(ui, "Monitor Battery Level", hint("Reported directly by ZenScreen."),
                 text_or_dash(ui, monitors_row(&a->monitors, SETTING_BATTERY)), palette->foam);
    power_input_row(ui, a);
    ui_value_row(ui, "USB-C Power Delivery Output", NO_HINT,
                 text_or_dash(ui, monitors_row(&a->monitors, SETTING_PD_OUT)), palette->subtle);
    ui_end(ui);
}

// ---- what is done by itself

static bool threshold_row(Ui *ui, const char *id, const char *label, u8 *percent, bool disabled) {
    static const Option PERCENTS[] = {
        {10, "10%"}, {20, "20%"}, {30, "30%"}, {40, "40%"}, {60, "60%"}};
    int value = *percent;
    bool picked = ui_segmented_row(ui, id, label, NO_HINT, OPTIONS(PERCENTS), &value, disabled);
    *percent = (u8)value;
    return picked;
}

static void battery_card(Ui *ui, BatteryView *v) {
    BatteryOptions new = v->options;
    bool changed = false;
    ui_card(ui, "Portable Power Automation");
    changed |= ui_switch_row(
        ui, "zs-batt-mode", "Battery Saving Mode",
        hint("Caps monitor brightness at 50% while discharging below the threshold."),
        &new.dim_when_low, false);
    changed |= threshold_row(ui, "zs-batt-thresh", "Battery Saving Threshold", &new.dim_threshold,
                             !new.dim_when_low);
    changed |= ui_switch_row(
        ui, "zs-opt-charge", "Optimized Battery Charging",
        hint("Automatically pauses USB-PD charging at >= 81% and resumes at <= 70%."),
        &new.pause_when_full, false);
    changed |= ui_switch_row(ui, "zs-balanced", "Balanced Laptop Battery",
                             hint("Scales monitor USB-PD power draw automatically based on host "
                                  "laptop battery state."),
                             &new.spare_laptop, false);
    changed |= ui_switch_row(ui, "zs-stop-pd", "Stop Power Delivery Output",
                             hint("Turns off reverse USB-PD charging when monitor battery drops "
                                  "below the threshold."),
                             &new.stop_power_out, false);
    changed |= threshold_row(ui, "zs-pd-thresh", "Stop PD-Out Threshold", &new.power_out_threshold,
                             !new.stop_power_out);
    ui_end(ui);
    if (changed) battery_set(v, &new);
}

void zenscreen_page(Ui *ui, App *a) {
    power_card(ui, a);
    battery_card(ui, &a->battery);
}
