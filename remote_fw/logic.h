/* Button-to-state and packet logic, no hardware access: also built on the PC by test_logic.c */
#ifndef LOGIC_H_
#define LOGIC_H_

#include <stdbool.h>
#include <stdint.h>

#define PKT_LEN   9
#define M_MIN     2 /* patterns 1-6 of the manual; 0 and 1 (SenseMotion) are dropped */
#define M_MAX     7
#define S_MIN     5
#define S_MAX     16
#define CMD_STATE 0x00
#define CMD_STOP  0x5A

enum event { EV_NONE, EV_PLUS, EV_MINUS, EV_MOD, EV_STOP };
enum send { SEND_NONE, SEND_STATE, SEND_STOP };

struct state {
	bool on;
	uint8_t m, s;
};

/* Update the state, return what to transmit. A press at a limit sends the state again. */
static inline enum send handle_event(struct state *st, enum event ev)
{
	if (ev == EV_STOP) { /* also when off: a remote that has reset can still stop the device */
		st->on = false;
		return SEND_STOP;
	}
	if (!st->on) {
		if (ev != EV_PLUS) {
			return SEND_NONE;
		}
		st->on = true;
		st->m = M_MIN;
		st->s = S_MIN;
		return SEND_STATE;
	}
	switch (ev) {
	case EV_PLUS:
		st->s += st->s < S_MAX;
		return SEND_STATE;
	case EV_MINUS:
		st->s -= st->s > S_MIN;
		return SEND_STATE;
	case EV_MOD:
		st->m = st->m < M_MAX ? st->m + 1 : M_MIN;
		return SEND_STATE;
	default:
		return SEND_NONE;
	}
}

static inline void build_packet(uint8_t p[PKT_LEN], const struct state *st, enum send what)
{
	bool stop = what == SEND_STOP;
	uint8_t level = stop ? 0 : st->s * 8;

	p[0] = 0x01; /* device address */
	p[1] = stop ? CMD_STOP : CMD_STATE;
	p[2] = 0xA5;
	p[3] = level;
	p[4] = level;
	p[5] = 0;
	p[6] = 0;
	p[7] = stop ? 0 : st->m;
	p[8] = stop ? 0 : st->s;
}

/* Button debounce and hold detection, called once per tick */
#define BTN_PLUS  0x08 /* P1.3 */
#define BTN_MINUS 0x10 /* P1.4 */
#define BTN_MOD   0x20 /* P1.5 */
#define BTN_ALL   (BTN_PLUS | BTN_MINUS | BTN_MOD)

struct buttons {
	uint8_t last, stable;
	uint16_t held; /* ticks since - was pressed */
};

static inline enum event poll_buttons(struct buttons *b, uint8_t raw, uint16_t hold_ticks)
{
	uint8_t old = b->stable;
	uint8_t pressed, released;

	if (raw == b->last) { /* same on two ticks */
		b->stable = raw;
	}
	b->last = raw;
	pressed = b->stable & ~old;
	released = old & ~b->stable;

	if (pressed & BTN_MINUS) {
		b->held = 0;
	}
	if ((b->stable & BTN_MINUS) && b->held < hold_ticks && ++b->held == hold_ticks) {
		return EV_STOP;
	}
	if ((released & BTN_MINUS) && b->held < hold_ticks) {
		return EV_MINUS;
	}
	if (pressed & BTN_PLUS) {
		return EV_PLUS;
	}
	return pressed & BTN_MOD ? EV_MOD : EV_NONE;
}

#endif
