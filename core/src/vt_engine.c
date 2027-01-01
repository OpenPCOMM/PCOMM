/* SPDX-License-Identifier: AGPL-3.0-only */
#include "vt_engine.h"

#include <stdio.h>

#include "vtint.h"

struct vt_key_modes vt_engine_key_modes(const dmc_vt* vt) {
  struct vt_key_modes out;
  out.vt52 = vt->vt52_keys;
  out.application_cursor = vt->app_cursor;
  out.application_keypad = vt->app_keypad;
  out.new_line = vt->newline_mode;
  out.eight_bit = vt->eight_bit_replies;
  return out;
}

void vt_engine_set_answerback(dmc_vt* vt, const char* text) {
  snprintf(vt->answerback, sizeof vt->answerback, "%s", text);
}

int vt_engine_is_loaded(const dmc_vt* vt, uint32_t character) {
  return vt->soft_glyphs != NULL && font_index(vt->soft_glyphs, character) >= 0;
}

int vt_engine_charset(const dmc_vt* vt) { return vt->charset; }

int vt_engine_is_inserting(const dmc_vt* vt) { return vt->insert_mode; }
