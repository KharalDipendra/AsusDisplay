// The OLED Care page: how long the panel was used, what protects it, and cleaning it.
#include "setting_rows.h"
#include "pages.h"
#include "this_system.h"

static void usage_card(Ui *ui, App *a) {
    const Row *usage = monitors_row(&a->monitors, SETTING_USAGE_TIME);
    Preferences new = a->preferences;
    ui_card(ui, "Panel Usage & Target Mode");
    if (row_is_usable(usage))
        ui_value_row(ui, "Panel usage time", hint("Reported directly by the monitor."),
                     setting_text(ui, usage), ui_colors(ui)->text);
    if (ui_switch_row(ui, "oled-target-mode", "OLED Target Mode", hint(THIS_SYSTEM.target_mode),
                      &new.target_mode, !THIS_SYSTEM.has_target_mode))
        app_set_preferences(a, &new);
    ui_end(ui);
}

void oled_page(Ui *ui, App *a) {
    RowList list = rows_on_page(monitors_active(&a->monitors), PAGE_OLED);
    const Row *cleaning = row_in(&list, SETTING_PIXEL_CLEANING);
    size_t others = list.count - (cleaning ? 1 : 0);
    usage_card(ui, a);
    if (others) {
        ui_card(ui, "Protection");
        for (size_t i = 0; i < list.count; i++)
            if (list.at[i] != cleaning) setting_row(ui, a, list.at[i]);
        ui_end(ui);
    }
    if (cleaning) {
        ui_card(ui, "Panel Maintenance");
        setting_row(ui, a, cleaning);
        ui_end(ui);
    }
}
