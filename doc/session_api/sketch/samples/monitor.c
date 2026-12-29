/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* What an operator wants to know. One line for a person, the diary of what happened, and
 * all numbers in the text format of Prometheus. No counter has its name in this program:
 * one that a later MTL adds appears by itself.
 */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mtl_session.h"

/* 0 or 1, as a health check of a container wants it. DOWN is no reason to start the
 * program again: it goes on by itself when the signal is back. */
int health(mtl_handle mt) {
  char text[256];
  enum mtl_state state = mtl_health(mt, NULL, text, sizeof(text));
  puts(text); /* Receiver "cam1" is down. Nothing arrives. Check that the sender runs ...
               */
  return state == MTL_STATE_FAILED;
}

/* *next starts at 0 and is kept between the calls. */
void diary(mtl_handle mt, uint64_t* next) {
  struct mtl_event event;
  while (mtl_get_event(mt, next, &event, sizeof(event)) == 0)
    printf("%" PRIu64 " %s: %s (look at: %s)\n", event.time, event.object, event.text,
           mtl_cause_text(event.cause)->where);
}

int metrics(mtl_handle mt, FILE* page) {
  int num = mtl_get_values(mt, NULL, NULL, 0, sizeof(struct mtl_value));
  if (num < 0) return num;
  uint32_t max = num + 64; /* another thread may create a session meanwhile */
  struct mtl_value* v = calloc(max, sizeof(*v));
  if (!v) return -ENOMEM;

  num = mtl_get_values(mt, NULL, v, max, sizeof(*v));
  for (int i = 0; i < num && i < (int)max; i++) {
    if (!i || strcmp(v[i].name, v[i - 1].name))
      fprintf(page, "# HELP mtl_%s %s\n# TYPE mtl_%s %s\n", v[i].name, v[i].help,
              v[i].name, v[i].kind == MTL_VALUE_COUNTER ? "counter" : "gauge");
    fprintf(page, "mtl_%s{object=\"%s\"", v[i].name, v[i].object);
    if (v[i].leg >= 0) fprintf(page, ",leg=\"%d\"", v[i].leg);
    if (v[i].cause) fprintf(page, ",cause=\"%s\"", mtl_cause_text(v[i].cause)->name);
    fprintf(page, "} %" PRId64 "\n", v[i].value);
  }
  free(v);
  return num < 0 ? num : 0;
}
