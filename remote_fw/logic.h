/* Button logic, no hardware access: also built on the PC by test_logic.c */
#ifndef LOGIC_H_
#define LOGIC_H_

#include <stdbool.h>
#include <stdint.h>
#include "../common/commands.h"

#define BTN_PLUS  0x08 /* P1.3 */
#define BTN_MINUS 0x10 /* P1.4 */
#define BTN_MOD   0x20 /* P1.5 */
#define BTN_ALL   (BTN_PLUS | BTN_MINUS | BTN_MOD)

struct buttons {
	uint8_t last, stable;
	uint8_t combo; /* all buttons seen since the last time none was pressed */
	uint16_t held; /* ticks since the last change, for the long presses */
};

/* Debounce and decode, called once per tick. Acts when all buttons are released, to tell a
 * combination from single presses. The long presses, - alone or + and -, act while holding. */
static inline enum action poll_buttons(struct buttons *b, uint8_t raw, uint16_t hold_ticks)
{
	uint8_t old = b->stable;
	uint8_t combo;

	if (raw == b->last) { /* same on two ticks */
		b->stable = raw;
	}
	b->last = raw;

	if (b->stable) {
		b->combo |= b->stable;
		if (b->stable != old) {
			b->held = 0;
		}
		if (b->combo != b->stable ||
		    (b->stable != BTN_MINUS && b->stable != (BTN_PLUS | BTN_MINUS))) {
			return ACT_NONE;
		}
		if (++b->held < hold_ticks) {
			return ACT_NONE;
		}
		b->combo = BTN_ALL; /* no other action until all buttons are released */
		return b->stable == BTN_MINUS ? ACT_POWER_OFF : ACT_RADIO_OFF;
	}

	combo = b->combo;
	b->combo = 0;
	switch (combo) {
	case BTN_PLUS:
		return ACT_PLUS;
	case BTN_MINUS:
		return ACT_MINUS;
	case BTN_MOD:
		return ACT_NEXT;
	case BTN_MOD | BTN_MINUS:
		return ACT_PREV;
	default: /* nothing, or a combination without meaning */
		return ACT_NONE;
	}
}

/* Turn the remote off and on, return what to send. While off, only + is seen: it turns the
 * remote on and is not sent. */
static inline enum action handle_power(bool *off, enum action a)
{
	if (*off) {
		*off = a != ACT_PLUS;
		return ACT_NONE;
	}
	*off = a == ACT_POWER_OFF;
	return *off ? ACT_NONE : a;
}

#endif
