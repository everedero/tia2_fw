/* PC test: make test */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "logic.h"

/* Hold the button at one level, return the single action seen */
static enum action hold(struct button *b, bool raw, uint32_t ticks)
{
	enum action a = ACT_NONE;

	while (ticks--) {
		enum action e = poll_button(b, raw);

		if (e != ACT_NONE) {
			assert(a == ACT_NONE);
			a = e;
		}
	}
	return a;
}

static enum action click(struct button *b)
{
	enum action a = hold(b, 1, TICKS(100));

	assert(a == ACT_NONE);
	return hold(b, 0, TICKS(120));
}

static void test_button(void)
{
	struct button b = BUTTON_INIT;

	/* the power-on press gives nothing, however long */
	assert(hold(&b, 1, 70000) == ACT_NONE && hold(&b, 0, 1000) == ACT_NONE);
	assert(hold(&b, 1, 1) == ACT_NONE && hold(&b, 0, 1000) == ACT_NONE); /* glitch */

	assert(click(&b) == ACT_NONE && hold(&b, 0, 1000) == ACT_NEXT);
	assert(click(&b) == ACT_NONE && click(&b) == ACT_NONE && hold(&b, 0, 1000) == ACT_PLUS);
	assert(click(&b) == ACT_NONE && click(&b) == ACT_NONE && click(&b) == ACT_RADIO_OFF);
	assert(hold(&b, 0, 1000) == ACT_NONE);

	assert(hold(&b, 1, TICKS(700)) == ACT_MINUS && hold(&b, 0, 1000) == ACT_NONE);
	assert(hold(&b, 1, TICKS(2900)) == ACT_MINUS);
	assert(hold(&b, 1, TICKS(200)) == ACT_POWER_OFF);
	assert(hold(&b, 1, 70000) == ACT_NONE && hold(&b, 0, 1000) == ACT_NONE);
	/* a click just before a hold is dropped */
	assert(click(&b) == ACT_NONE && hold(&b, 1, TICKS(700)) == ACT_MINUS);
	assert(hold(&b, 0, 1000) == ACT_NONE);
}

static void test_state(void)
{
	struct state st = {0, S_MIN};

	apply(&st, ACT_MINUS);
	apply(&st, ACT_RADIO_OFF);
	assert(st.m == 0);
	apply(&st, ACT_PREV);
	assert(st.m == M_MAX && st.s == S_MIN);
	st.m = 0;
	apply(&st, ACT_PLUS);
	assert(st.m == 1 && st.s == S_MIN);
	for (int i = 0; i < 20; i++) {
		apply(&st, ACT_PLUS);
	}
	assert(st.s == S_MAX);
	for (int i = 0; i < 20; i++) {
		apply(&st, ACT_MINUS);
	}
	assert(st.s == S_MIN && st.m == 1);
	for (int i = 2; i <= M_MAX + 1; i++) {
		apply(&st, ACT_NEXT);
		assert(st.m == (i > M_MAX ? 1 : i));
	}
	apply(&st, ACT_PREV);
	assert(st.m == M_MAX);
}

/* Ticks from one top to the next, at full strength */
static int cycle(uint8_t m)
{
	struct state st = {m, S_MAX};
	struct pattern p = {0};
	int n = 0;

	for (int edge = 0, last = 0; edge < 2;) {
		int l = pattern_tick(&p, &st);

		edge += l == S_MAX && last != S_MAX;
		last = l;
		n += edge == 1;
	}
	return n;
}

static void test_patterns(void)
{
	assert(cycle(2) > (int)TICKS(6500) && cycle(2) < (int)TICKS(7500));
	assert(cycle(2) > cycle(3) && cycle(3) > cycle(4));
	assert(cycle(4) > cycle(5) && cycle(5) > cycle(6));

	for (uint8_t s = S_MIN; s <= S_MAX; s++) {
		struct pattern p = {0};

		for (uint8_t m = 0; m <= M_MAX; m++) {
			struct state st = {m, s};
			uint8_t lo = 255, hi = 0, first = pattern_tick(&p, &st);

			assert(m == 0 ? first == 0 : first >= S_MIN); /* felt at once */
			for (int i = 0; i < 5000; i++) {
				uint8_t l = pattern_tick(&p, &st);

				assert(l == 0 || (l >= S_MIN && l <= s));
				lo = l < lo ? l : lo;
				hi = l > hi ? l : hi;
			}
			assert(hi == (m ? s : 0));
			assert(lo == (m == 1 ? s : m && m < M_ONOFF ? S_MIN : 0));
		}
	}

	/* decreasing while up/down is at the top takes effect at once */
	struct state st = {2, S_MAX};
	struct pattern p = {0};

	while (pattern_tick(&p, &st) < S_MAX) {
	}
	st.s = 8;
	assert(pattern_tick(&p, &st) == 8);
}

static void test_radio(void)
{
	struct rx r = {0};
	uint8_t p[PKT_LEN];

	build_command(p, ACT_PLUS, 0);
	assert(parse_command(&r, p) == ACT_PLUS); /* even if seq is 0 at first */
	for (int i = 0; i < 100; i++) { /* burst longer than SEQ_FORGET */
		rx_tick(&r);
		assert(parse_command(&r, p) == ACT_NONE);
	}
	build_command(p, ACT_PLUS, 1);
	assert(parse_command(&r, p) == ACT_PLUS && parse_command(&r, p) == ACT_NONE);
	for (uint32_t i = 0; i < SEQ_FORGET; i++) {
		rx_tick(&r);
	}
	assert(parse_command(&r, p) == ACT_PLUS); /* the remote restarted its counter */

	for (int cmd = 0; cmd < 256; cmd++) {
		build_command(p, cmd, cmd + 100);
		assert(parse_command(&r, p) ==
		       (enum action)(cmd >= ACT_NEXT && cmd <= ACT_RADIO_OFF ? cmd : ACT_NONE));
	}
	build_command(p, ACT_PLUS, 50);
	p[2] = 0;
	assert(parse_command(&r, p) == ACT_NONE);
}

int main(void)
{
	test_button();
	test_state();
	test_patterns();
	test_radio();
	puts("logic OK");
	return 0;
}
