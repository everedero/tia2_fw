/*
 * Tiani remote firmware (MSP430G2452 + CC2500 + CC2591): transmits only when a button changes
 * the state, as a burst of identical packets, and sleeps in between.
 * Pinout: ../pinout_tia2_remote.md, protocol: driver_nrf24l01/spi_cc2500_protocol.md
 */
#include <msp430.h>
#include "logic.h"

/* Calibration knobs */
#define CHANNEL      4
#define TICK_MS      8    /* one packet per tick */
#define BURST_MS     1500 /* must outlast a full channel scan of the device: tune on it */
#define STOP_MS      3000
#define HOLD_MS      3000 /* hold - to stop */
#define ERROR_MS     1000 /* LED steady: the radio does not answer */

#define TICKS(ms)    ((ms) / TICK_MS)
#define AWAKE_TICKS  10 /* stay awake after the last button activity, for the debounce */

#define MOTOR BIT2 /* P1 */
#define HGM   BIT6 /* P1, CC2591 high gain */
#define SCLK  BIT0 /* P2 */
#define SI    BIT1
#define SO    BIT2
#define CSN   BIT5
#define LED   BIT6 /* active low */

#define IOCFG2    0x00
#define IOCFG0    0x02
#define MARCSTATE 0xF5 /* status register, read + burst bits included */
#define TXFIFO    0x7F /* burst write */
#define PATABLE   0x7E
#define SRES      0x30
#define STX       0x35
#define SIDLE     0x36
#define SPWD      0x39
#define SFTX      0x3B
#define READ      0x80
#define GDO_LOW   0x2F

/* OEM remote values. GDO0 (0x5B) drives CC2591 PAEN, GDO2 (0x5C) drives EN. */
static const uint8_t radio_init[][2] = {
	{0x0B, 0x0A}, {0x0C, 0x00}, {0x0D, 0x5D}, {0x0E, 0x13}, {0x0F, 0xB1},
	{0x10, 0x2D}, {0x11, 0x3B}, {0x12, 0x73}, {0x13, 0x22}, {0x14, 0xF8},
	{0x0A, CHANNEL}, {0x15, 0x00}, {0x21, 0xB6}, {0x22, 0x10}, {0x18, 0x18},
	{0x19, 0x1D}, {0x1A, 0x1C}, {0x1B, 0xC7}, {0x1C, 0x00}, {0x1D, 0xB0},
	{0x23, 0xEA}, {0x24, 0x0A}, {0x25, 0x00}, {0x26, 0x11}, {0x29, 0x59},
	{0x2C, 0x88}, {0x2D, 0x31}, {0x2E, 0x0B}, {IOCFG2, 0x5C}, {IOCFG0, 0x5B},
	{0x07, 0x0A}, {0x08, 0x04}, {0x09, 0x01}, {0x06, PKT_LEN},
};

static uint8_t spi_byte(uint8_t out)
{
	uint8_t in = 0;

	for (uint8_t i = 8; i; i--) {
		if (out & 0x80) {
			P2OUT |= SI;
		} else {
			P2OUT &= ~SI;
		}
		out <<= 1;
		P2OUT |= SCLK;
		in = (in << 1) | ((P2IN & SO) != 0);
		P2OUT &= ~SCLK;
	}
	return in;
}

/* SO goes low when the crystal runs. On timeout carry on: radio_on() reads a register back. */
static void wait_ready(void)
{
	for (uint16_t i = 2000; i && (P2IN & SO); i--) {
	}
}

static void select(void)
{
	P2OUT &= ~CSN;
	wait_ready();
}

static void deselect(void)
{
	P2OUT |= CSN;
}

static void strobe(uint8_t cmd)
{
	select();
	spi_byte(cmd);
	deselect();
}

/* Write, or read with the READ bit in addr */
static uint8_t reg(uint8_t addr, uint8_t val)
{
	select();
	spi_byte(addr);
	val = spi_byte(val);
	deselect();
	return val;
}

static void radio_off(void)
{
	strobe(SIDLE);
	/* PA_PD and LNA_PD have their active level in sleep: force both low, like the OEM code */
	reg(IOCFG2, GDO_LOW);
	reg(IOCFG0, GDO_LOW);
	strobe(SPWD);
	P1OUT &= ~HGM;
}

/* Full reset and init: the chip loses PATABLE in sleep */
static bool radio_on(void)
{
	P2OUT &= ~CSN;
	__delay_cycles(10);
	P2OUT |= CSN;
	__delay_cycles(50);
	select();
	spi_byte(SRES);
	__delay_cycles(50);
	wait_ready();
	deselect();

	for (uint8_t i = 0; i < sizeof(radio_init) / sizeof(radio_init[0]); i++) {
		reg(radio_init[i][0], radio_init[i][1]);
	}
	select();
	spi_byte(PATABLE);
	for (uint8_t i = 8; i; i--) {
		spi_byte(0xFF);
	}
	deselect();
	P1OUT |= HGM;

	return reg(0x0D | READ, 0) == 0x5D && reg(0x06 | READ, 0) == PKT_LEN;
}

static void send_packet(const uint8_t *p)
{
	strobe(SIDLE);
	strobe(SFTX);
	select();
	spi_byte(TXFIFO);
	for (uint8_t i = 0; i < PKT_LEN; i++) {
		spi_byte(p[i]);
	}
	deselect();
	strobe(STX);
	/* Calibration 0.8 ms + TX 0.6 ms, then the chip returns to IDLE. Cutting it short would
	 * lose the packet. Two equal reads: a status read may be corrupted (CC2500 errata). */
	__delay_cycles(1000);
	for (uint8_t i = 50, idle = 0; i && idle < 2; i--) {
		idle = (reg(MARCSTATE, 0) & 0x1F) == 0x01 ? idle + 1 : 0;
	}
}

static void hw_init(void)
{
	WDTCTL = WDTPW | WDTHOLD;
	if (CALBC1_1MHZ != 0xFF) { /* factory calibration present */
		DCOCTL = 0;
		BCSCTL1 = CALBC1_1MHZ;
		DCOCTL = CALDCO_1MHZ;
	}

	/* P1: buttons and unused pins pulled up, own motor and HGM low */
	P1OUT = (uint8_t)~(MOTOR | HGM);
	P1DIR = MOTOR | HGM;
	P1REN = (uint8_t)~(MOTOR | HGM);
	P1IES = BTN_ALL; /* falling edge */

	/* P2: P2.6/P2.7 are crystal pins by default. P2.3/P2.4 (accelerometer, unused) stay inputs
	 * with their external pull-ups. SO floats while CSn is high: pull it down. */
	P2SEL = 0;
	P2SEL2 = 0;
	P2OUT = CSN | LED | BIT7;
	P2DIR = SCLK | SI | CSN | LED | BIT7;
	P2REN = SO;

	TACCR0 = TICK_MS * 125 - 1; /* 1 MHz / 8 */
	TACTL = TASSEL_2 | ID_3 | MC_1 | TACLR;
}

static void sleep(void)
{
	P2OUT |= LED;
	P1IFG = 0;
	P1IE = BTN_ALL;
	if (!(~P1IN & BTN_ALL)) { /* a press after this line sets P1IFG and wakes at once */
		__bis_SR_register(LPM4_bits | GIE);
	}
	__disable_interrupt();
	P1IE = 0;
}

__attribute__((interrupt(PORT1_VECTOR))) void port1_isr(void)
{
	P1IFG = 0;
	P1IE = 0;
	__bic_SR_register_on_exit(LPM4_bits);
}

int main(void)
{
	struct state st = {0};
	struct buttons btn = {0};
	uint8_t pkt[PKT_LEN];
	uint16_t left = 0;  /* packets left in the burst */
	uint16_t error = 0; /* ticks left with the error LED on */
	uint8_t awake = AWAKE_TICKS;

	hw_init();
	radio_on(); /* the CC2500 idles with its crystal running after power-up */
	radio_off();

	for (;;) {
		uint8_t raw = ~P1IN & BTN_ALL;
		enum send what = handle_event(&st, poll_buttons(&btn, raw, TICKS(HOLD_MS)));

		if (what != SEND_NONE) {
			build_packet(pkt, &st, what);
			if (left || radio_on()) {
				left = what == SEND_STOP ? TICKS(STOP_MS) : TICKS(BURST_MS);
				error = 0;
			} else {
				radio_off();
				error = TICKS(ERROR_MS);
			}
		}

		if (left) {
			send_packet(pkt);
			if (--left == 0) {
				radio_off();
			}
		} else if (error) {
			error--;
		}

		if (error || (left & 0x10)) {
			P2OUT &= ~LED;
		} else {
			P2OUT |= LED;
		}

		if (raw || left || error) {
			awake = AWAKE_TICKS;
		} else if (--awake == 0) {
			sleep();
			awake = AWAKE_TICKS;
		}

		while (!(TACCTL0 & CCIFG)) {
		}
		TACCTL0 = 0;
	}
}
