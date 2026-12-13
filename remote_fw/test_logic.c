/* PC test: make test */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "logic.h"

static struct buttons b;

/* Hold a set of buttons, return the single action seen */
static enum action hold(uint8_t raw, int ticks)
{
	enum action a = ACT_NONE;

	while (ticks--) {
		enum action e = poll_buttons(&b, raw, 100);

		if (e != ACT_NONE) {
			assert(a == ACT_NONE);
			a = e;
		}
	}
	return a;
}

int main(void)
{
	static const uint8_t want[] = {1, 0x11, 0xA5, 0, 0, 0, 0, 0, 7};
	uint8_t p[PKT_LEN];

	build_command(p, ACT_PREV, 7);
	assert(!memcmp(p, want, sizeof(want)));

	assert(hold(BTN_PLUS, 1) == ACT_NONE && hold(0, 5) == ACT_NONE); /* glitch */
	assert(hold(BTN_PLUS, 5) == ACT_NONE && hold(0, 5) == ACT_PLUS);
	assert(hold(BTN_MINUS, 90) == ACT_NONE && hold(0, 5) == ACT_MINUS);
	assert(hold(BTN_MOD, 5) == ACT_NONE && hold(0, 5) == ACT_NEXT);

	assert(hold(BTN_PLUS, 500) == ACT_NONE && hold(0, 5) == ACT_PLUS);

	/* - long press: turns off once, nothing on release or if + joins later */
	assert(hold(BTN_MINUS, 5000) == ACT_POWER_OFF && hold(0, 5) == ACT_NONE);
	assert(hold(BTN_MINUS, 110) == ACT_POWER_OFF);
	assert(hold(BTN_PLUS | BTN_MINUS, 500) == ACT_NONE && hold(0, 5) == ACT_NONE);
	/* + joins just before the end: that is + and -, from the start */
	assert(hold(BTN_MINUS, 90) == ACT_NONE);
	assert(hold(BTN_PLUS | BTN_MINUS, 90) == ACT_NONE && hold(0, 5) == ACT_NONE);

	/* MODE and -: one action, whichever comes first or leaves first */
	for (int i = 0; i < 4; i++) {
		assert(hold(i & 1 ? BTN_MOD : BTN_MINUS, 20) == ACT_NONE);
		assert(hold(BTN_MOD | BTN_MINUS, 20) == ACT_NONE);
		assert(hold(i & 2 ? BTN_MOD : BTN_MINUS, 20) == ACT_NONE);
		assert(hold(0, 5) == ACT_PREV);
	}

	/* + and -: long press only, once, nothing on release */
	assert(hold(BTN_PLUS | BTN_MINUS, 50) == ACT_NONE && hold(0, 5) == ACT_NONE);
	assert(hold(BTN_PLUS, 20) == ACT_NONE);
	assert(hold(BTN_PLUS | BTN_MINUS, 5000) == ACT_RADIO_OFF);
	assert(hold(BTN_MINUS, 20) == ACT_NONE && hold(0, 5) == ACT_NONE);
	/* letting go of one restarts the delay */
	assert(hold(BTN_PLUS | BTN_MINUS, 90) == ACT_NONE && hold(BTN_PLUS, 10) == ACT_NONE);
	assert(hold(BTN_PLUS | BTN_MINUS, 90) == ACT_NONE && hold(0, 5) == ACT_NONE);

	assert(hold(BTN_ALL, 500) == ACT_NONE && hold(0, 5) == ACT_NONE);

	bool off = false;

	assert(handle_power(&off, ACT_MINUS) == ACT_MINUS && !off);
	assert(handle_power(&off, ACT_POWER_OFF) == ACT_NONE && off);
	assert(handle_power(&off, ACT_NONE) == ACT_NONE && off);
	assert(handle_power(&off, ACT_NEXT) == ACT_NONE && off);
	assert(handle_power(&off, ACT_RADIO_OFF) == ACT_NONE && off);
	assert(handle_power(&off, ACT_POWER_OFF) == ACT_NONE && off);
	assert(handle_power(&off, ACT_PLUS) == ACT_NONE && !off);
	assert(handle_power(&off, ACT_PLUS) == ACT_PLUS && !off);
	puts("logic OK");
	return 0;
}
