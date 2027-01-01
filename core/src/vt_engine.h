/*
 * SPDX-License-Identifier: AGPL-3.0-only
 * The state of the VT code of D-Modem that its interface does not give.
 */
#pragma once

#include "dmodemctl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The modes that change the codes of the keys. */
struct vt_key_modes {
  int vt52;               /* The terminal acts as a VT52. */
  int application_cursor; /* DECCKM */
  int application_keypad; /* DECKPAM */
  int new_line;           /* LNM */
  int eight_bit;          /* S8C1T */
};

/* Return the modes that change the codes of the keys.
   vt: the terminal */
struct vt_key_modes vt_engine_key_modes(const dmc_vt* vt);

/* Return the set that the host uses now: DMC_CHARSET_UTF8 or another one.
   The host can change it with ESC % G and ESC % @.
   vt: the terminal */
int vt_engine_charset(const dmc_vt* vt);

/* Return 1 if typed characters move the others to the right (IRM).
   vt: the terminal */
int vt_engine_is_inserting(const dmc_vt* vt);

/* Set the text that answers ENQ. The function cuts it if it is too long.
   vt: the terminal
   text: the text, in ASCII */
void vt_engine_set_answerback(dmc_vt* vt, const char* text);

/* Return 1 if the host loaded a bitmap for a character.
   vt: the terminal
   character: the character */
int vt_engine_is_loaded(const dmc_vt* vt, uint32_t character);

#ifdef __cplusplus
}
#endif
