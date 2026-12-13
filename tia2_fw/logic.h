/* Button, state, pattern and packet logic, no hardware access: also built on the PC by
 * test_logic.c and by ../test_remote. All times are in ticks. */
#ifndef LOGIC_H_
#define LOGIC_H_

#include <stdbool.h>
#include <stdint.h>

#define TICKS(ms) ((uint32_t)(ms) * 1000 / 8192) /* one tick = 8.192 ms */

/* Calibration knobs */
#define CLICK_GAP TICKS(300)  /* silence that ends a series of clicks */
#define LONG_HOLD TICKS(600)  /* decrease */
#define OFF_HOLD  TICKS(3000) /* turn off */
#define SEQ_FORGET TICKS(500) /* longer than the gaps inside a burst */

#define M_MAX   5 /* steady, slow pulse, fast pulse, sawtooth, triangle */
#define S_MIN   5
#define S_MAX   16
#define PKT_LEN 9

/* Values above ACT_NONE, up to ACT_RADIO_OFF, are also the command byte on air */
enum action {
	ACT_NONE = 0,
	ACT_NEXT = 0x10,
	ACT_PREV,
	ACT_PLUS,
	ACT_MINUS,
	ACT_RADIO_OFF,
	ACT_POWER_OFF, /* local button only */
};

/* --- State --- */

struct state {
	uint8_t m; /* 0: motor stopped, 1 to M_MAX: pattern */
	uint8_t s;
};

static inline void apply(struct state *st, enum action a)
{
	if (st->m == 0) { /* minus does not start the motor */
		if (a == ACT_NEXT || a == ACT_PLUS) {
			st->m = 1;
		} else if (a == ACT_PREV) {
			st->m = M_MAX;
		}
		return;
	}
	switch (a) {
	case ACT_NEXT:
		st->m = st->m < M_MAX ? st->m + 1 : 1;
		break;
	case ACT_PREV:
		st->m = st->m > 1 ? st->m - 1 : M_MAX;
		break;
	case ACT_PLUS:
		st->s += st->s < S_MAX;
		break;
	case ACT_MINUS:
		st->s -= st->s > S_MIN;
		break;
	default:
		break;
	}
}

/* --- Button: 1 click = next, 2 = plus, 3 = radio off, hold = minus, hold longer = off --- */

struct button {
	bool last, stable;
	uint8_t clicks;
	uint16_t t; /* ticks since the last edge, saturates */
};

/* Start with the button held from the power-on press: that press gives no action */
#define BUTTON_INIT {.last = true, .stable = true, .t = UINT16_MAX}

static inline enum action poll_button(struct button *b, bool raw)
{
	bool old = b->stable;

	if (raw == b->last) { /* same on two ticks */
		b->stable = raw;
	}
	b->last = raw;

	if (b->stable != old) {
		uint16_t held = b->t;

		b->t = 0;
		if (!b->stable && held < LONG_HOLD && ++b->clicks == 3) {
			b->clicks = 0;
			return ACT_RADIO_OFF;
		}
		return ACT_NONE;
	}
	if (b->t < UINT16_MAX) {
		b->t++;
	}
	if (b->stable) {
		if (b->t == LONG_HOLD) {
			b->clicks = 0;
			return ACT_MINUS;
		}
		return b->t == OFF_HOLD ? ACT_POWER_OFF : ACT_NONE;
	}
	if (b->clicks && b->t == CLICK_GAP) {
		uint8_t n = b->clicks;

		b->clicks = 0;
		return n == 1 ? ACT_NEXT : ACT_PLUS;
	}
	return ACT_NONE;
}

/* --- Patterns, with the timings of the original device firmware --- */

struct pattern {
	uint8_t m; /* pattern being played */
	uint8_t t, level, hold;
	bool flag; /* pulses: motor on, triangle: going down */
};

/* Call once per tick, returns the motor strength: 0 or S_MIN to S_MAX */
static inline uint8_t pattern_tick(struct pattern *p, const struct state *st)
{
	static const uint8_t period[M_MAX + 1] = {
		1, 1, TICKS(414), TICKS(212), TICKS(111), TICKS(162),
	};

	if (p->m != st->m) {
		*p = (struct pattern){.m = st->m, .level = S_MIN, .flag = st->m == 2 || st->m == 3};
	} else if (++p->t >= period[p->m]) {
		p->t = 0;
		if (p->m == 2 || p->m == 3) {
			p->flag = !p->flag;
		} else if (p->m == 4) {
			if (p->level < st->s) {
				p->level++;
			} else if (++p->hold >= 5) {
				p->hold = 0;
				p->level = S_MIN;
			}
		} else if (p->m == 5) {
			if (p->level >= st->s) {
				p->flag = true;
			} else if (p->level <= S_MIN) {
				p->flag = false;
			}
			if (p->flag) {
				p->level -= p->level > S_MIN;
			} else {
				p->level++;
			}
		}
	}
	if (p->level > st->s) { /* the strength was decreased */
		p->level = st->s;
	}

	switch (p->m) {
	case 0:
		return 0;
	case 1:
		return st->s;
	case 2:
	case 3:
		return p->flag ? st->s : 0;
	default:
		return p->level;
	}
}

/* --- Radio packets: 01 cmd A5 00 00 00 00 00 seq --- */

static inline void build_command(uint8_t p[PKT_LEN], enum action a, uint8_t seq)
{
	for (uint8_t i = 0; i < PKT_LEN; i++) {
		p[i] = 0;
	}
	p[0] = 0x01; /* device address */
	p[1] = a;
	p[2] = 0xA5;
	p[8] = seq; /* one value per button press */
}

struct rx {
	uint8_t seq;
	uint8_t age; /* ticks before seq is forgotten */
};

static inline void rx_tick(struct rx *r)
{
	r->age -= r->age > 0;
}

/* One press is sent as a burst of identical packets: act on the first one only */
static inline enum action parse_command(struct rx *r, const uint8_t p[PKT_LEN])
{
	bool repeat = r->age && r->seq == p[8];

	if (p[0] != 0x01 || p[2] != 0xA5 || p[1] < ACT_NEXT || p[1] > ACT_RADIO_OFF) {
		return ACT_NONE;
	}
	r->seq = p[8];
	r->age = SEQ_FORGET;
	return repeat ? ACT_NONE : (enum action)p[1];
}

/* --- Status sent by the test builds (ECHO=1): 01 E0 A5 level m s flags seq count --- */

#define CMD_ECHO       0xE0
#define ECHO_LISTENING 0x01
#define ECHO_LOW_BATT  0x02

#endif
