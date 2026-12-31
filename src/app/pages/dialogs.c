// What lies over the page: the short message in the corner and the two questions.
#include "pages.h"
#include "app/monitor_rows.h"

static void toast(Ui *ui, App *a, bool above_footer) {
    const Notice *n = &a->toast.notice;
    if (!n->kind) return;
    if (ui_toast(ui, "toast", n->text, n->kind == NOTICE_ERROR, n->undo ? "Undo" : NULL,
                 above_footer ? FOOTER_HEIGHT : 0))
        app_undo(a);
}

// Before a setting that interrupts the picture.
static void question(Ui *ui, App *a) {
    const Question *q = &a->question;
    if (!q->is_shown) return;
    bool cancel = ui_dialog(ui, "confirm", 420, q->title, q->body);
    ui_dialog_buttons(ui);
    cancel |= ui_button(ui, "confirm-cancel", "Cancel", BUTTON_PRIMARY, false);
    bool go_ahead = ui_button(ui, "confirm-go", q->button, BUTTON_DANGER, false);
    ui_end(ui);
    ui_end(ui);
    if (cancel)
        app_dismiss(a);
    else if (go_ahead)
        app_go_ahead(a);
}

static void leaving_question(Ui *ui, App *a) {
    const char *changes = monitors_changes_text(ui_arena(ui), &a->monitors);
    const char *text =
        *changes ? ui_fmt(ui,
                          "Changed on %s. Your monitor already has these applied — keep them or "
                          "revert before quitting?",
                          changes)
                 : "Your monitor already has these changes applied. Keep them or revert before "
                   "quitting?";
    bool cancel = ui_dialog(ui, "quit", 440, "Keep monitor changes?", text);
    ui_dialog_buttons(ui);
    cancel |= ui_button(ui, "quit-cancel", "Cancel", BUTTON_NORMAL, false);
    bool revert = ui_button(ui, "quit-revert", "Revert & Quit", BUTTON_DANGER, false);
    bool keep = ui_button(ui, "quit-keep", "Keep & Quit", BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_end(ui);
    if (cancel)
        app_dismiss(a);
    else if (revert)
        app_leave_and_revert(a);
    else if (keep)
        app_leave_and_keep(a);
}

static void leaving(Ui *ui, App *a) {
    switch (a->leaving) {
    case LEAVING_NOT: break;
    case LEAVING_ASKED: leaving_question(ui, a); break;
    case LEAVING_REVERTING:
        ui_dialog(ui, "quit", 440, "Reverting changes…",
                  "Restoring your saved monitor baseline before quitting…");
        ui_end(ui);
        break;
    }
}

void draw_dialogs(Ui *ui, App *a, bool above_footer) {
    toast(ui, a, above_footer);
    question(ui, a);
    leaving(ui, a);
}
