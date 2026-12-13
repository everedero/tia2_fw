/* Radio packets shared by the two firmwares: 01 cmd A5 00 00 00 00 00 seq */
#ifndef COMMANDS_H_
#define COMMANDS_H_

#include <stdint.h>

#define PKT_LEN 9

/* Values above ACT_NONE, up to ACT_RADIO_OFF, are also the command byte on air */
enum action {
	ACT_NONE = 0,
	ACT_NEXT = 0x10,
	ACT_PREV,
	ACT_PLUS,
	ACT_MINUS,
	ACT_RADIO_OFF,
	ACT_POWER_OFF, /* never sent: each board turns only itself off */
};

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

#endif
