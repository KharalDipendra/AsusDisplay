// Rows for the settings of the active monitor. The catalog says which settings there are, and each
// row has whichever control suits its kind of setting.
#pragma once
#include "app/app.h"
#include "app/monitor_rows.h"
#include "ui/ui.h"

// A row with everything that every setting has: label, explanation or lock, control and "Undo".
void setting_row(Ui *ui, App *a, const Row *r);

// Only the left side of such a row, for a control of one's own. Opens.
void setting_row_open(Ui *ui, const Row *r, Hint hint);
// Why the setting is locked, or else what there is to know about it.
Hint setting_hint(Ui *ui, const App *a, const Row *r);
// "50 / 100", "Racing", "1234 hours". Lasts for this frame. Empty when the monitor lacks it.
const char *setting_text(Ui *ui, const Row *r);
// What to show beside a slider instead of the plain number, or NULL. Of "62 nits (step 60 / 198)"
// there is only room for the first part.
const char *setting_readout(Ui *ui, const Row *r);

typedef struct {
    const Row *at[SETTING_COUNT];
    size_t count;
} RowList;
// In the order of the catalog. Those that the monitor lacks come last (--all-vcp).
RowList rows_on_page(const MonitorView *m, Page page);
// NULL when it is not in the list.
const Row *row_in(const RowList *list, SettingId id);
