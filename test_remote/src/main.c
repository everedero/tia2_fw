/*
 * Copyright (c) 2026 Eve Redero
 * SPDX-License-Identifier: Apache-2.0
 *
 * Test remote for ../tia2_fw (nRF52DK + CC2500 module): sends the radio commands, and shows
 * the status transmitted by the ECHO=1 builds. "tia test" checks all commands by itself.
 * It also shows the commands sent by ../remote_fw, filtered like in the tia2.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include "logic.h"
LOG_MODULE_REGISTER(tia_remote, LOG_LEVEL_INF);

#define READ      0x80
#define BURST     0x40
#define PKTLEN    0x06
#define PKTCTRL1  0x07
#define CHANNR    0x0A
#define SRES      0x30
#define SRX       0x34
#define STX       0x35
#define SIDLE     0x36
#define SFRX      0x3A
#define SFTX      0x3B
#define MARCSTATE 0x35
#define RXBYTES   0x3B
#define PATABLE   0x3E
#define FIFO      0x3F

/* Calibration knobs */
#define CHANNEL   3 /* this module's channel 3 is the board's channel 4 */
#define BURST_MS  300
#define PERIOD_MS 8

static const struct spi_dt_spec spi = SPI_DT_SPEC_GET(DT_NODELABEL(cc2500), SPI_WORD_SET(8));

/* Same radio settings as ../common/cc2500.h */
static const uint8_t radio_init[][2] = {
	{0x0B, 0x0A}, {0x0C, 0x00}, {0x0D, 0x5D}, {0x0E, 0x13}, {0x0F, 0xB1},
	{0x10, 0x2D}, {0x11, 0x3B}, {0x12, 0x73}, {0x13, 0x22}, {0x14, 0xF8},
	{CHANNR, CHANNEL}, {0x15, 0x00}, {0x21, 0xB6}, {0x22, 0x10}, {0x18, 0x18},
	{0x19, 0x1D}, {0x1A, 0x1C}, {0x1B, 0xC7}, {0x1C, 0x00}, {0x1D, 0xB0},
	{0x23, 0xEA}, {0x24, 0x0A}, {0x25, 0x00}, {0x26, 0x11}, {0x29, 0x59},
	{0x2C, 0x88}, {0x2D, 0x31}, {0x2E, 0x0B},
	{PKTCTRL1, 0x0A}, {0x08, 0x04}, {0x09, 0x01}, {PKTLEN, PKT_LEN},
};

struct echo {
	uint8_t level, m, s, flags, seq, count;
};

static K_MUTEX_DEFINE(radio_lock);
K_MSGQ_DEFINE(echoes, sizeof(struct echo), 16, 1);
static bool watching = true;
static uint8_t seq;
static struct rx rx;
static uint32_t burst;
static int64_t last_command;

static int xfer(uint8_t *buf, size_t len)
{
	const struct spi_buf b = {.buf = buf, .len = len};
	const struct spi_buf_set s = {.buffers = &b, .count = 1};

	return spi_transceive_dt(&spi, &s, &s);
}

static void strobe(uint8_t cmd)
{
	xfer(&cmd, 1);
}

static void wr(uint8_t a, uint8_t v)
{
	uint8_t b[2] = {a, v};

	xfer(b, 2);
}

static uint8_t rd(uint8_t a)
{
	uint8_t b[2] = {a | READ, 0};

	xfer(b, 2);
	return b[1];
}

static bool is_idle(void)
{
	return (rd(MARCSTATE | BURST) & 0x1F) == 0x01;
}

static void rx_restart(void)
{
	strobe(SIDLE);
	strobe(SFRX);
	strobe(SRX);
}

static void send_burst(const uint8_t p[PKT_LEN])
{
	k_mutex_lock(&radio_lock, K_FOREVER);
	for (int i = 0; i < BURST_MS / PERIOD_MS; i++) {
		uint8_t b[1 + PKT_LEN] = {FIFO | BURST};
		int64_t next = k_uptime_get() + PERIOD_MS;

		memcpy(&b[1], p, PKT_LEN);
		strobe(SIDLE);
		strobe(SFTX);
		xfer(b, sizeof(b));
		strobe(STX);
		k_msleep(2); /* calibration 0.8 ms + packet 0.6 ms */
		for (int j = 0; j < 20 && !is_idle(); j++) {
		}
		k_sleep(K_TIMEOUT_ABS_MS(next));
	}
	rx_restart();
	k_mutex_unlock(&radio_lock);
}

static void send_action(uint8_t cmd)
{
	uint8_t p[PKT_LEN];

	build_command(p, cmd, ++seq);
	send_burst(p);
}

/* First echo sent after everything queued so far */
static bool fresh_echo(struct echo *e)
{
	k_msgq_purge(&echoes);
	return k_msgq_get(&echoes, e, K_MSEC(1500)) == 0;
}

static int cmd_send(const struct shell *sh, size_t argc, char **argv, void *data)
{
	send_action((uint8_t)(uintptr_t)data);
	return 0;
}

static int cmd_watch(const struct shell *sh, size_t argc, char **argv)
{
	watching = !watching;
	shell_print(sh, "watch %s", watching ? "on" : "off");
	return 0;
}

/* Send a command, compare the state of the board with the same logic run here */
static int step(const struct shell *sh, struct state *st, uint8_t cmd, uint8_t *count)
{
	struct echo e;
	bool valid = cmd >= ACT_NEXT && cmd <= ACT_RADIO_OFF;

	if (valid) {
		apply(st, cmd);
		(*count)++;
	}
	send_action(cmd);
	if (!fresh_echo(&e)) {
		shell_error(sh, "cmd %02x: no echo", cmd);
		return -EIO;
	}
	if (e.m != st->m || e.s != st->s || e.count != *count || (valid && e.seq != seq)) {
		shell_error(sh, "cmd %02x: got m%u s%u count %u seq %u, want m%u s%u %u %u", cmd,
			    e.m, e.s, e.count, e.seq, st->m, st->s, *count, seq);
		return -EIO;
	}
	return 0;
}

#define STEP(cmd) do { if (step(sh, &st, cmd, &count)) { return -EIO; } } while (0)

static int check_levels(const struct shell *sh, const struct state *st)
{
	int64_t end = k_uptime_get() + 9000; /* longest cycle: 7 s */
	uint8_t lo = 255, hi = 0;
	struct echo e;

	k_msgq_purge(&echoes);
	while (k_uptime_get() < end) {
		if (k_msgq_get(&echoes, &e, K_MSEC(1500))) {
			shell_error(sh, "no echo");
			return -EIO;
		}
		lo = MIN(lo, e.level);
		hi = MAX(hi, e.level);
	}
	shell_print(sh, "mode %u: level %u to %u", st->m, lo, hi);
	if (hi != st->s * 8 || lo != (st->m == 1 ? st->s * 8 : st->m < M_ONOFF ? S_MIN * 8 : 0)) {
		return -EIO;
	}
	return 0;
}

static int run_test(const struct shell *sh)
{
	struct state st;
	struct echo e;
	uint8_t count;

	if (!fresh_echo(&e)) {
		shell_error(sh, "no echo: is the board on, with an ECHO=1 build?");
		return -EIO;
	}
	if (e.m != 0 || !(e.flags & ECHO_LISTENING)) {
		shell_error(sh, "turn the board off and on again first");
		return -EIO;
	}
	st = (struct state){e.m, e.s};
	count = e.count;

	STEP(ACT_MINUS); /* must not start the motor */
	STEP(ACT_PREV);
	STEP(ACT_NEXT);
	STEP(ACT_PREV);
	STEP(ACT_NEXT);
	for (int i = 0; i < S_MAX - S_MIN + 2; i++) {
		STEP(ACT_PLUS);
	}
	shell_print(sh, "start, wrap and upper limit OK");
	for (int i = 0; i < M_MAX; i++) {
		if (check_levels(sh, &st)) {
			shell_error(sh, "wrong levels");
			return -EIO;
		}
		STEP(ACT_NEXT);
	}
	for (int i = 0; i < S_MAX - S_MIN + 2; i++) {
		STEP(ACT_MINUS);
	}
	shell_print(sh, "lower limit OK");
	STEP(0x00); /* state command of the former protocol */
	STEP(0x5A);
	STEP(0x15);
	for (int i = 0; i < 50; i++) {
		STEP(ACT_NEXT + i * 7 % 4);
	}
	shell_print(sh, "50 bursts counted once each");

	STEP(ACT_RADIO_OFF);
	if (!fresh_echo(&e) || (e.flags & ECHO_LISTENING)) {
		shell_error(sh, "still listening");
		return -EIO;
	}
	send_action(ACT_NEXT);
	if (!fresh_echo(&e) || e.count != count || e.m != st.m) {
		shell_error(sh, "reacts with the radio off");
		return -EIO;
	}
	return 0;
}

static int cmd_test(const struct shell *sh, size_t argc, char **argv)
{
	bool was_watching = watching;
	int err;

	watching = false;
	err = run_test(sh);
	watching = was_watching;
	shell_print(sh, err ? "FAIL" : "PASS");
	return err;
}

SHELL_SUBCMD_DICT_SET_CREATE(send_cmds, cmd_send,
	(next, ACT_NEXT, "Next mode"),
	(prev, ACT_PREV, "Previous mode"),
	(plus, ACT_PLUS, "Intensity +"),
	(minus, ACT_MINUS, "Intensity -"),
	(radio_off, ACT_RADIO_OFF, "Board stops listening"));

SHELL_STATIC_SUBCMD_SET_CREATE(tia_cmds,
	SHELL_CMD(send, &send_cmds, "Send one command", NULL),
	SHELL_CMD(watch, NULL, "Toggle the display of the board's status changes", cmd_watch),
	SHELL_CMD(test, NULL, "Automatic test, right after turning the board on", cmd_test),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(tia, &tia_cmds, "Tia2 test remote", NULL);

static void show(const struct echo *e)
{
	static struct echo last;
	static int64_t heard;

	/* the level changes all the time in the patterns */
	if (e->m != last.m || e->s != last.s || e->flags != last.flags ||
	    e->count != last.count || k_uptime_get() - heard > 2000) {
		LOG_INF("mode %u strength %u radio %s%s, %u actions", e->m, e->s,
			e->flags & ECHO_LISTENING ? "on" : "off",
			e->flags & ECHO_LOW_BATT ? " LOW BATTERY" : "", e->count);
	}
	last = *e;
	heard = k_uptime_get();
}

/* Commands of the remote: one line per press, then the size of the burst */
static void show_command(const uint8_t *p)
{
	static const char *const names[] = {"next", "prev", "plus", "minus", "radio_off"};
	enum action a = parse_command(&rx, p);

	if (a != ACT_NONE) {
		LOG_INF("remote: %s, seq %u", names[a - ACT_NEXT], p[8]);
		burst = 0;
	}
	burst++;
	last_command = k_uptime_get();
}

static void command_timeout(void)
{
	if (burst && k_uptime_get() - last_command > SEQ_FORGET * 8192 / 1000) {
		LOG_INF("remote: %u packets received", burst);
		burst = 0;
		rx.age = 0;
	}
}

static void poll_radio(void)
{
	uint8_t b[1 + PKT_LEN] = {FIFO | READ | BURST};

	if (is_idle() && is_idle()) { /* packet complete, CRC checked */
		if (rd(RXBYTES | BURST) == PKT_LEN) {
			xfer(b, sizeof(b));
			if (b[2] >= ACT_NEXT && b[2] <= ACT_RADIO_OFF && b[3] == 0xA5) {
				show_command(&b[1]);
			} else if (b[2] == CMD_ECHO && b[3] == 0xA5) {
				struct echo e = {b[4], b[5], b[6], b[7], b[8], b[9]};

				if (k_msgq_put(&echoes, &e, K_NO_WAIT)) {
					k_msgq_purge(&echoes);
					k_msgq_put(&echoes, &e, K_NO_WAIT);
				}
				if (watching) {
					show(&e);
				}
			}
		}
		rx_restart();
	}
}

int main(void)
{
	uint8_t pa[9] = {PATABLE | BURST, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

	if (!spi_is_ready_dt(&spi)) {
		LOG_ERR("SPI not ready");
		return -ENODEV;
	}
	strobe(SRES);
	k_msleep(1);
	for (size_t i = 0; i < ARRAY_SIZE(radio_init); i++) {
		wr(radio_init[i][0], radio_init[i][1]);
	}
	xfer(pa, sizeof(pa));
	if (rd(0x0D) != 0x5D) {
		LOG_ERR("CC2500 not responding");
		return -EIO;
	}
	LOG_INF("CC2500 ready");
	rx_restart();

	for (;;) {
		k_mutex_lock(&radio_lock, K_FOREVER);
		poll_radio();
		command_timeout();
		k_mutex_unlock(&radio_lock);
		k_msleep(1);
	}
}
