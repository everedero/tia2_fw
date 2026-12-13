/*
 * Tia2 remote firmware (MSP430G2452 + CC2500 + CC2591): sends one command per button press,
 * as a burst of identical packets, and sleeps in between. The tia2 plays the patterns.
 */
#include <msp430.h>
#include "logic.h"

/* Calibration knobs */
#define CHANNEL      4
#define TICK_MS      8    /* one packet per tick */
#define BURST_MS     300  /* 4 channel scans of the tia2 */
#define HOLD_MS      1000 /* long press: - turns off, + and - turn the radio of the tia2 off */
#define POWER_MS     768  /* 3 blinks of 256 ms when the remote turns on or off */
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

#define MCLK_MHZ 1
#define SPI_OUT  P2OUT
#define SPI_IN   P2IN
#define GDO2_CFG 0x5C /* inverted LNA_PD, drives CC2591 EN */
#define GDO0_CFG 0x5B /* inverted PA_PD, drives CC2591 PAEN */
#include "../common/cc2500.h"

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
	struct buttons btn = {0};
	uint8_t pkt[PKT_LEN];
	uint8_t seq = 0;
	uint16_t left = 0;  /* packets left in the burst */
	uint16_t error = 0; /* ticks left with the error LED on */
	uint16_t blink = 0; /* ticks left in the blinks of a power change */
	bool off = false;   /* ignores the buttons, except + */
	uint8_t awake = AWAKE_TICKS;

	hw_init();
	radio_on(); /* the CC2500 idles with its crystal running after power-up */
	radio_off();

	for (;;) {
		uint8_t raw = ~P1IN & BTN_ALL;
		enum action act = poll_buttons(&btn, raw, TICKS(HOLD_MS));
		bool was_off = off;

		act = handle_power(&off, act);
		if (off != was_off) {
			blink = TICKS(POWER_MS);
		}
		if (act != ACT_NONE) {
			build_command(pkt, act, ++seq);
			if (left || radio_on()) {
				left = TICKS(BURST_MS);
				error = 0;
				blink = 0;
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
		} else if (blink) {
			blink--;
		}

		if (error || ((left | blink) & 0x10)) {
			P2OUT &= ~LED;
		} else {
			P2OUT |= LED;
		}

		if (raw || left || error || blink) {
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
