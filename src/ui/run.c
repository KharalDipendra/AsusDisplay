// The life of a Ui and of a frame: events come in, the pages run and build a tree, and the end of
// the frame turns that into a picture.
#include "run.h"
#include "paint.h"
#include "ui_state.h"
#include <stdlib.h>

Ui *ui_new(Err *err) {
    TextEngine *text = text_engine_new(err);
    if (!text) return NULL;
    Ui *ui = calloc(1, sizeof *ui);
    if (!ui) abort();
    ui->text = text;
    ui->canvas = canvas_new(text);
    ui->palette = palette_named(PALETTE_ROSE_PINE);
    ui->scale = 1;
    input_start(&ui->input);
    ui_repaint(ui);
    return ui;
}

void ui_free(Ui *ui) {
    if (!ui) return;
    tree_release(&ui->tree);
    hits_release(&ui->hits);
    input_release(&ui->input);
    canvas_free(ui->canvas);
    text_engine_free(ui->text);
    free(ui);
}

// ---- before a frame

bool ui_needs_frame(const Ui *ui) {
    return ui->needs_frame || input_waiting(&ui->input);
}

void ui_refresh(Ui *ui) {
    ui->needs_frame = true;
}

void ui_repaint(Ui *ui) {
    ui->needs_frame = ui->repaint = true;
}

void ui_set_palette(Ui *ui, PaletteName name) {
    ui->palette = palette_named(name);
}

const Palette *ui_colors(const Ui *ui) {
    return ui->palette;
}

void ui_set_text_style(Ui *ui, HanStyle han, bool subpixel) {
    text_set_han_style(ui->text, han);
    text_set_subpixel(ui->text, subpixel);
}

// ---- a frame

void ui_frame_begin(Ui *ui, int width, int height, float scale) {
    if (scale != ui->scale || width != ui->width || height != ui->height) ui->repaint = true;
    ui->width = width;
    ui->height = height;
    ui->scale = scale > 0 ? scale : 1;
    ui->needs_frame = false;
    // After a widget has reported something, a frame shows the result before more events come in.
    bool take_event = !ui->settling;
    ui->settling = false;
    ui->window.drawn = false;
    menu_next_frame(&ui->menu, take_event);
    input_next(ui, take_event);
    tree_start(ui);
}

static Cursor cursor_under_mouse(const Ui *ui) {
    const Input *input = &ui->input;
    const Hit *hit = hits_find(&ui->hits, input->held ? input->held : input->hovered);
    return hit ? hit->cursor : CURSOR_ARROW;
}

RectList ui_frame_end(Ui *ui, u32 *pixels, int stride) {
    const FrameInput *now = &ui->input.now;
    if (now->key && !now->mods) scroll_by_key(ui, now->key); // no widget wanted it
    if (now->acted) { // the pages have not seen the result: this picture would be out of date
        ui->needs_frame = ui->settling = true;
        return (RectList){0};
    }
    paint_frame(ui);
    RectList changed = canvas_finish(ui->canvas, (Picture){pixels, stride}, ui->repaint);
    ui->repaint = false;
    if (text_end_frame(ui->text)) ui_refresh(ui);
    menu_match_picture(ui);
    if (input_match_picture(ui)) ui_refresh(ui);
    ui->cursor = cursor_under_mouse(ui);
    return changed;
}

Cursor ui_cursor(const Ui *ui) {
    return ui->cursor;
}
