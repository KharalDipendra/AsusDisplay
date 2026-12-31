#include "color_report.h"
#include "base/config.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/number.h"
#include "base/text.h"
#include "http.h"
#include <math.h>
#include <string.h>

// ---- values

// The server is loose about types: numbers may come as text, text as numbers, and anything may be
// null or missing.

// A decimal number with white space around it, up to `end` or the end of the text. False for "nan",
// "inf", hexadecimal and anything too large.
static bool parse_decimal(const char *s, char end, double *out) {
    while (is_space((u8)*s))
        s++;
    char *rest;
    *out = read_double(s, &rest);
    for (const char *c = s; c < rest; c++)
        if (*c > '9' && *c != 'e' && *c != 'E') return false;
    if (rest == s || !isfinite(*out)) return false;
    while (is_space((u8)*rest))
        rest++;
    return !*rest || *rest == end;
}

// With the fewest decimals that still mean the same number.
static char *number_text(Arena *a, double number) {
    for (int decimals = 0;; decimals++) {
        char *text = str_fmt(a, "%.*f", decimals, number);
        double back;
        if (parse_double(text, &back) && back == number) return text;
    }
}

static bool read_text_value(Arena *a, const Json *j, const char **out) {
    switch (j->kind) {
    case JSON_NULL: *out = ""; return true;
    case JSON_STRING: *out = j->s; return true;
    case JSON_DOUBLE: *out = number_text(a, j->d); return true;
    case JSON_BOOL:
    case JSON_INT: *out = json_text(a, j, false); return true;
    case JSON_ARRAY:
    case JSON_OBJECT: break;
    }
    return false;
}

static bool read_number_value(const Json *j, double *out) {
    *out = 0.0;
    switch (j->kind) {
    case JSON_NULL: return true;
    case JSON_INT: *out = (double)j->i; return true;
    case JSON_DOUBLE: *out = j->d; return true;
    case JSON_STRING:
        if (!parse_decimal(j->s, 0, out)) *out = 0.0;
        return true;
    case JSON_BOOL:
    case JSON_ARRAY:
    case JSON_OBJECT: break;
    }
    return false;
}

// "0.4,0.8,x,1.2": the values that are numbers and not negative.
static double *read_list(Arena *a, const char *text, size_t *count) {
    // Each needs a digit and a comma at least.
    double *values = NEW_ARRAY(a, double, strlen(text) / 2 + 1);
    *count = 0;
    while (text) {
        double value;
        if (parse_decimal(text, ',', &value) && value >= 0) values[(*count)++] = value;
        text = strchr(text, ',');
        if (text) text++;
    }
    return values;
}

// ---- reading the server's answer

// Text first, then numbers.
typedef enum {
    MODEL,
    SERIAL,
    DATE,
    METER,
    GRAY_CCT,
    DELTA_E,
    SRGB_GAMMA,
    SDR_GAMMA,
    RED_X,
    RED_Y,
    RED_Z,
    GREEN_X,
    GREEN_Y,
    GREEN_Z,
    BLUE_X,
    BLUE_Y,
    BLUE_Z,
    FIELD_COUNT,
    TEXT_COUNT = DELTA_E + 1
} Field;

static const char *const FIELD_KEYS[FIELD_COUNT] = {
    [MODEL] = "model",
    [SERIAL] = "ssn_color_calibration",
    [DATE] = "start_time",
    [METER] = "color_meter_model",
    [GRAY_CCT] = "srgb_cct",
    [DELTA_E] = "srgb_delta_e",
    [SRGB_GAMMA] = "srgb_calibrated_gamma",
    [SDR_GAMMA] = "sdr_gamma",
    [RED_X] = "srgb_color_11_x",
    [RED_Y] = "srgb_color_11_y",
    [RED_Z] = "srgb_color_11_z",
    [GREEN_X] = "srgb_color_15_x",
    [GREEN_Y] = "srgb_color_15_y",
    [GREEN_Z] = "srgb_color_15_z",
    [BLUE_X] = "srgb_color_19_x",
    [BLUE_Y] = "srgb_color_19_y",
    [BLUE_Z] = "srgb_color_19_z",
};

typedef struct {
    const char *text[TEXT_COUNT];
    double number[FIELD_COUNT]; // those of the text fields stay unused
} ServerRecord;

// Starts looking at `likely`, since the colours come in the order of the table. FIELD_COUNT when
// the key is not one of ours.
static Field find_field(const char *key, Field likely) {
    for (Field tried = 0; tried < FIELD_COUNT; tried++) {
        Field field = (likely + tried) % FIELD_COUNT;
        if (strcmp(key, FIELD_KEYS[field]) == 0) return field;
    }
    return FIELD_COUNT;
}

static bool read_record(Arena *a, const Json *j, ServerRecord *out) {
    *out = (ServerRecord){{"", "", "", "", "", ""}, {0}};
    if (!json_is(j, JSON_OBJECT)) return false;
    Field likely = MODEL;
    JSON_EACH (member, j) {
        Field field = find_field(member->key, likely);
        if (field == FIELD_COUNT) continue;
        bool ok = field < TEXT_COUNT ? read_text_value(a, member, &out->text[field])
                                     : read_number_value(member, &out->number[field]);
        if (!ok) return false;
        likely = field + 1;
    }
    return true;
}

// The answer is one record, or a list of them of which the first counts.
static bool read_answer(Arena *a, const char *answer, ServerRecord *out, Err *err) {
    static const char WRONG_TYPE[] = "invalid color report JSON: unexpected type of value";
    while (is_space((u8)*answer))
        answer++;
    if (*answer != '[' && *answer != '{') return fail(err, "unexpected color report format");
    const Json *j = json_parse(a, answer, err);
    if (!j) return fail_context(err, "invalid color report JSON");
    if (j->kind == JSON_OBJECT) return read_record(a, j, out) || fail(err, WRONG_TYPE);
    if (!j->count) return fail(err, "empty calibration report response");
    if (!read_record(a, j->child, out)) return fail(err, WRONG_TYPE);
    for (const Json *item = j->child->next; item; item = item->next) {
        ServerRecord ignored;
        if (!read_record(a, item, &ignored)) return fail(err, WRONG_TYPE);
    }
    return true;
}

// ---- judging it

static void judge_gamut(ColorReport *r, const double number[]) {
    r->primaries[0] = xyz_to_xy(number[RED_X], number[RED_Y], number[RED_Z]);
    r->primaries[1] = xyz_to_xy(number[GREEN_X], number[GREEN_Y], number[GREEN_Z]);
    r->primaries[2] = xyz_to_xy(number[BLUE_X], number[BLUE_Y], number[BLUE_Z]);
    double coverage = gamut_coverage(SRGB_PRIMARIES, r->primaries);
    r->srgb_coverage = CLAMP(coverage * 100.0, 0.0, 100.0);
    r->gamut_pass = coverage > 0.99;
}

static void judge_delta_e(Arena *a, ColorReport *r, const char *list) {
    r->delta_e = read_list(a, list, &r->delta_e_count);
    if (!r->delta_e_count) return;
    double sum = 0;
    for (size_t i = 0; i < r->delta_e_count; i++) {
        sum += r->delta_e[i];
        r->delta_e_max = MAX(r->delta_e_max, r->delta_e[i]);
    }
    r->delta_e_avg = finite_or_zero(sum / (double)r->delta_e_count);
}

static void judge_grays(Arena *a, ColorReport *r, const char *list) {
    double *cct = read_list(a, list, &r->gray_cct_count);
    r->gray_cct = NEW_ARRAY(a, u32, r->gray_cct_count);
    for (size_t i = 0; i < r->gray_cct_count; i++)
        r->gray_cct[i] = nearest_u32(cct[i]);
    // The last step is white.
    if (r->gray_cct_count) r->srgb_cct = r->gray_cct[r->gray_cct_count - 1];
    r->cct_pass = r->srgb_cct >= 6000 && r->srgb_cct <= 7000;
}

bool color_report_parse(Arena *a, const char *answer, ColorReport *out, Err *err) {
    ServerRecord record;
    *out = (ColorReport){0};
    if (!read_answer(a, answer, &record, err)) return false;
    out->model = record.text[MODEL];
    out->serial = record.text[SERIAL];
    out->date = record.text[DATE];
    out->color_meter = record.text[METER];
    out->srgb_gamma = record.number[SRGB_GAMMA];
    out->sdr_gamma = record.number[SDR_GAMMA];
    out->gamma_pass = out->sdr_gamma >= 2.0 && out->sdr_gamma <= 2.4;
    judge_gamut(out, record.number);
    judge_delta_e(a, out, record.text[DELTA_E]);
    judge_grays(a, out, record.text[GRAY_CCT]);
    return true;
}

// ---- fetching

static const char REPORT_URL[] = "https://proart-record.azurewebsites.net/api/factory_color_report";
enum { FETCH_TIMEOUT_S = 15 };

static const char *report_key(Arena *a) {
    const char *key = env_get(a, "ASUS_PROART_REPORT_KEY");
    if (!key) key = read_text(a, config_path(a, "proart_report_key.txt"));
    return is_blank(key) ? NULL : str_trim(a, key);
}

bool color_report_fetch(Arena *a, const char *serial, ColorReport *out, Err *err) {
    if (is_blank(serial)) return fail(err, "monitor serial number is unavailable");
    const char *key = report_key(a);
    if (!key)
        return fail(err,
                    "ASUS factory color report API key not configured; set ASUS_PROART_REPORT_KEY "
                    "or save the key to proart_report_key.txt in the config folder");
    Json *serials = json_array(a);
    json_add(serials, json_new_str(a, str_trim(a, serial)));
    Json *question = json_object(a);
    json_set(question, "ssn", serials);
    HttpHeader header = {"x-functions-key", key};
    const HttpRequest request = {
        .text = REPORT_URL,
        .headers = &header,
        .header_count = 1,
        .body = json_text(a, question, false),
        .timeout_s = FETCH_TIMEOUT_S,
    };
    const char *answer = http_post_json(a, &request, err);
    return answer && color_report_parse(a, answer, out, err);
}

// ---- JSON

static Json *primaries_json(Arena *a, const Point primaries[3]) {
    Json *list = json_array(a);
    for (size_t i = 0; i < 3; i++) {
        Json *point = json_array(a);
        json_add(point, json_new_double(a, primaries[i].x));
        json_add(point, json_new_double(a, primaries[i].y));
        json_add(list, point);
    }
    return list;
}

static Json *delta_e_json(Arena *a, const ColorReport *r) {
    Json *list = json_array(a);
    for (size_t i = 0; i < r->delta_e_count; i++)
        json_add(list, json_new_double(a, r->delta_e[i]));
    return list;
}

static Json *gray_cct_json(Arena *a, const ColorReport *r) {
    Json *list = json_array(a);
    for (size_t i = 0; i < r->gray_cct_count; i++)
        json_add(list, json_new_int(a, r->gray_cct[i]));
    return list;
}

Json *color_report_json(Arena *a, const ColorReport *r) {
    Json *j = json_object(a);
    json_set(j, "model", json_new_str(a, r->model));
    json_set(j, "serial", json_new_str(a, r->serial));
    json_set(j, "date", json_new_str(a, r->date));
    json_set(j, "color_meter", json_new_str(a, r->color_meter));
    json_set(j, "srgb_gamma", json_new_double(a, r->srgb_gamma));
    json_set(j, "sdr_gamma", json_new_double(a, r->sdr_gamma));
    json_set(j, "srgb_cct", json_new_int(a, r->srgb_cct));
    json_set(j, "srgb_coverage_pct", json_new_double(a, r->srgb_coverage));
    json_set(j, "srgb_primaries", primaries_json(a, r->primaries));
    json_set(j, "delta_e_values", delta_e_json(a, r));
    json_set(j, "delta_e_avg", json_new_double(a, r->delta_e_avg));
    json_set(j, "delta_e_max", json_new_double(a, r->delta_e_max));
    json_set(j, "gray_cct", gray_cct_json(a, r));
    json_set(j, "gamut_pass", json_new_bool(a, r->gamut_pass));
    json_set(j, "cct_pass", json_new_bool(a, r->cct_pass));
    json_set(j, "gamma_pass", json_new_bool(a, r->gamma_pass));
    return j;
}
