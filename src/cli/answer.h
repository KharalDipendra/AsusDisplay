// Showing the answer to a query, whether the monitors gave it here or the app did.
#pragma once
#include "remote/query.h"

// All rows as text, with the monitor's name in front of each when there are several.
void print_answer(const Answer *answer);
// One row for --json. There is more in it than in what the app sends, which leaves out what it has
// nothing to say about.
Json *answer_row_json(Arena *a, const Answer *answer, size_t row);
Json *all_rows_json(Arena *a, const Answer *answer);
