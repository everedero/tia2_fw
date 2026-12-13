/* PC test: make test */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "logic.h"

static void check_packet(const struct state *st, enum send what)
{
	uint8_t p[PKT_LEN];

	build_packet(p, st, what);
	assert(p[1] == CMD_STATE || p[1] == CMD_STOP); /* never 0xAA (pairing) */
	if (what == SEND_STATE) {
		assert(p[7] >= M_MIN && p[7] <= M_MAX && p[8] >= S_MIN && p[8] <= S_MAX);
		assert(p[3] == 8 * p[8] && p[4] == p[3]);
	}
}

static enum event hold(struct buttons *b, uint8_t raw, int ticks)
{
	enum event ev = EV_NONE;

	while (ticks--) {
		enum event e = poll_buttons(b, raw, 100);

		if (e != EV_NONE) {
			assert(ev == EV_NONE); /* one event per press */
			ev = e;
		}
	}
	return ev;
}

int main(void)
{
	static const uint8_t first[] = {1, 0, 0xA5, 0x28, 0x28, 0, 0, 2, 5};
	static const uint8_t stop[] = {1, 0x5A, 0xA5, 0, 0, 0, 0, 0, 0};
	struct state st = {0};
	struct buttons b = {0};
	uint8_t p[PKT_LEN];

	/* off: only + and stop send */
	assert(handle_event(&st, EV_MOD) == SEND_NONE && handle_event(&st, EV_MINUS) == SEND_NONE);
	assert(handle_event(&st, EV_STOP) == SEND_STOP && !st.on);
	assert(handle_event(&st, EV_PLUS) == SEND_STATE && st.on);
	build_packet(p, &st, SEND_STATE);
	assert(!memcmp(p, first, sizeof(first)));

	for (int i = 0; i < 20; i++) {
		check_packet(&st, handle_event(&st, EV_PLUS));
	}
	assert(st.s == S_MAX);
	for (int i = 0; i < 20; i++) {
		check_packet(&st, handle_event(&st, EV_MINUS));
	}
	assert(st.s == S_MIN);
	for (int m = 3; m <= 8; m++) {
		check_packet(&st, handle_event(&st, EV_MOD));
		assert(st.m == (m == 8 ? 2 : m));
	}
	build_packet(p, &st, handle_event(&st, EV_STOP));
	assert(!memcmp(p, stop, sizeof(stop)) && !st.on);

	/* buttons: one-tick glitch ignored, - on release, hold gives stop and no - after it */
	assert(hold(&b, BTN_PLUS, 1) == EV_NONE && hold(&b, 0, 5) == EV_NONE);
	assert(hold(&b, BTN_PLUS, 500) == EV_PLUS && hold(&b, 0, 5) == EV_NONE);
	assert(hold(&b, BTN_MOD, 5) == EV_MOD && hold(&b, 0, 5) == EV_NONE);
	assert(hold(&b, BTN_MINUS, 50) == EV_NONE && hold(&b, 0, 5) == EV_MINUS);
	assert(hold(&b, BTN_MINUS, 500) == EV_STOP && hold(&b, 0, 5) == EV_NONE);
	puts("logic OK");
	return 0;
}
