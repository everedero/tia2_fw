/*
 * Tia2 firmware (MSP430G2xx + CC2500): plays the patterns by itself, controlled by one button
 * and by the commands of the remote. It also builds for the remote's board, for tests.
 */
#include <msp430.h>
#include "logic.h"

/* Calibration knobs */
#define CH_FIRST    3 /* scan around channel 4: the crystals of the two boards differ */
#define CH_LAST     5
#define CHANNEL     4 /* transmit channel of the test builds */
#define DWELL       3 /* ticks per channel */
#define START_HOLD  TICKS(1000)
#define IDLE_OFF    TICKS(3600000) /* turn off after 1 h with the motor stopped */
#define FAST_BLINK  TICKS(100)
#define AWAKE_TICKS 10
#define ECHO_TICKS  8 /* shorter than the shortest pattern step, 13 ticks */

#define MOTOR BIT2 /* P1, TA0.1 */
#define LED   BIT6 /* P2, active low */

#ifdef BOARD_remote
#define BTN      BIT3 /* P1, the + button */
#define CHARGING 0    /* no charger */
#define CHARGED  0
#define HGM      BIT6 /* P1, CC2591 high gain */
#define SPI_OUT  P2OUT
#define SPI_IN   P2IN
#define SCLK     BIT0
#define SI       BIT1
#define SO       BIT2
#define CSN      BIT5
#define GDO2_CFG 0x5C /* drives CC2591 EN */
#define GDO0_CFG 0x5B /* drives CC2591 PAEN */
#else
#define BTN      BIT0 /* P1 */
#define CHARGING BIT6 /* P1, bq24085 STAT1, active low */
#define CHARGED  BIT7 /* P1, bq24085 STAT2, active low */
#define HGM      0
#define SPI_OUT  P1OUT
#define SPI_IN   P1IN
#define SCLK     BIT1
#define SI       BIT3
#define SO       BIT4
#define CSN      BIT5
#define GDO2_CFG 0x29
#define GDO0_CFG 0x06
#endif
#define WAKE_PINS (BTN | CHARGING | CHARGED)

#define MCLK_MHZ 4
#include "../common/cc2500.h"

#define CHANNR  0x0A
#define SRX     0x34
#define SFRX    0x3A
#define RXBYTES 0xFB
#define RXFIFO  0xFF /* burst read */

static uint8_t channel, dwell;

static void hw_init(void)
{
	WDTCTL = WDTPW | WDTHOLD;
	BCSCTL2 = DIVM_1 | DIVS_1; /* 8 MHz / 2, like the OEM firmware */
	if (CALBC1_8MHZ != 0xFF) { /* factory calibration present */
		DCOCTL = 0;
		BCSCTL1 = CALBC1_8MHZ;
		DCOCTL = CALDCO_8MHZ;
	}

	/* SO floats while CSn is high: pull it down. Pull up the other inputs. */
#ifdef BOARD_remote
	P1OUT = (uint8_t)~(MOTOR | HGM);
	P1DIR = MOTOR | HGM;
	P1REN = (uint8_t)~(MOTOR | HGM);
	P2OUT = CSN | LED | BIT7;
	P2DIR = SCLK | SI | CSN | LED | BIT7; /* P2.3/P2.4 have external pull-ups */
	P2REN = SO;
#else
	P1OUT = BTN | CHARGING | CHARGED | CSN;
	P1DIR = SCLK | MOTOR | SI | CSN;
	P1REN = BTN | CHARGING | CHARGED | SO;
	P2OUT = LED | BIT7;
	P2DIR = 0xFF; /* P2.0 to P2.5 have no pin on this package */
#endif
	P1IES = WAKE_PINS; /* falling edge */
	P2SEL = 0; /* P2.6/P2.7 are crystal pins by default */
	P2SEL2 = 0;

	TACCR0 = 128 - 1; /* 31 kHz. Full strength, 128, is never reached: always on */
	TACCTL1 = OUTMOD_7;
	TACTL = TASSEL_2 | MC_1 | TACLR;

	WDTCTL = WDT_MDLY_32; /* tick: SMCLK / 32768 */
	IE1 |= WDTIE;
}

/* Interrupts are only enabled while sleeping */
static void wait_tick(void)
{
	__bis_SR_register(LPM0_bits | GIE);
	__disable_interrupt();
}

__attribute__((interrupt(WDT_VECTOR))) void wdt_isr(void)
{
	__bic_SR_register_on_exit(LPM0_bits);
}

static void deep_sleep(void)
{
	IE1 &= ~WDTIE;
	P1IFG = 0;
	P1IE = WAKE_PINS;
	if (!(~P1IN & WAKE_PINS)) { /* an edge after this line sets P1IFG and wakes at once */
		__bis_SR_register(LPM4_bits | GIE);
		__disable_interrupt();
	}
	P1IE = 0;
	IFG1 &= ~WDTIFG;
	IE1 |= WDTIE;
}

__attribute__((interrupt(PORT1_VECTOR))) void port1_isr(void)
{
	P1IFG = 0;
	P1IE = 0;
	__bic_SR_register_on_exit(LPM4_bits);
}

static void led(bool on)
{
	if (on) {
		P2OUT &= ~LED;
	} else {
		P2OUT |= LED;
	}
}

static void motor(uint8_t strength)
{
	if (strength) {
		TACCR1 = strength * 8;
		P1SEL |= MOTOR;
	} else {
		P1SEL &= ~MOTOR; /* plain low output */
	}
}

static bool button(void)
{
	return !(P1IN & BTN);
}

/* Supply below about 2.7 V, same threshold as the OEM firmware */
static bool battery_low(void)
{
	uint16_t v;

	ADC10CTL1 = INCH_11; /* VCC / 2 */
	ADC10CTL0 = SREF_1 | ADC10SHT_3 | REFON | ADC10ON; /* 1.5 V reference */
	__delay_cycles(40 * MCLK_MHZ);
	ADC10CTL0 |= ENC | ADC10SC;
	while (ADC10CTL1 & ADC10BUSY) {
	}
	v = ADC10MEM;
	ADC10CTL0 &= ~ENC;
	ADC10CTL0 = 0;
	return v < LOW_BATT;
}

static void rx_start(void)
{
	strobe(SIDLE);
	strobe(SFRX);
	reg(CHANNR, channel);
	strobe(SRX); /* calibrates first */
}

static bool radio_listen(void)
{
	channel = CH_FIRST;
	dwell = DWELL;
	if (!radio_on()) {
		radio_off();
		return false;
	}
	rx_start();
	return true;
}

/* Call once per tick. Returns true if p was filled. Clears *listening if the radio is dead. */
static bool radio_poll(uint8_t p[PKT_LEN], bool *listening)
{
	bool got = false;

	/* The chip goes to IDLE after a packet, once the CRC is checked. Two equal reads: a status
	 * read may be corrupted (CC2500 errata). */
	if ((reg(MARCSTATE, 0) & 0x1F) == 0x01 && (reg(MARCSTATE, 0) & 0x1F) == 0x01) {
		if (reg(RXBYTES, 0) == PKT_LEN) {
			select();
			spi_byte(RXFIFO);
			for (uint8_t i = 0; i < PKT_LEN; i++) {
				p[i] = spi_byte(0);
			}
			deselect();
			got = true;
		}
		rx_start();
	}
	if (--dwell == 0) {
		dwell = DWELL;
		channel = channel < CH_LAST ? channel + 1 : CH_FIRST;
		if (reg(0x0D | READ, 0) != 0x5D) { /* the chip was reset by a supply dip */
			*listening = radio_listen();
		} else {
			rx_start();
		}
	}
	return got;
}

#if ECHO
static void echo(const struct state *st, uint8_t level, bool listening, bool low, uint8_t seq,
		 uint8_t count)
{
	uint8_t p[PKT_LEN] = {0x01, CMD_ECHO, 0xA5, level, st->m, st->s,
			      (listening ? ECHO_LISTENING : 0) | (low ? ECHO_LOW_BATT : 0), seq, count};

	if (!listening) {
		radio_on();
	}
	strobe(SIDLE);
	reg(CHANNR, CHANNEL);
	send_packet(p);
	if (listening) {
		rx_start();
	} else {
		radio_off();
	}
}
#endif

/* Off: sleep, show the charge. Returns once the button was held long enough. */
static void run_off(void)
{
	bool released = false; /* the press that turned off must end first */
	uint16_t held = 0;
	uint8_t awake = AWAKE_TICKS, t = 0;

	for (;;) {
		uint8_t pins = ~P1IN & (CHARGING | CHARGED);

		t++;
		if (pins & CHARGING) {
			led(t & 0x40); /* pulse, 1 s period */
		} else {
			led(pins & CHARGED);
		}

		if (!button()) {
			released = true;
			held = 0;
		} else if (released && ++held >= START_HOLD) {
			return;
		}

		if (pins || button()) {
			awake = AWAKE_TICKS;
		} else if (--awake == 0) {
			deep_sleep();
			awake = AWAKE_TICKS;
		}
		wait_tick();
	}
}

/* On, until the button or the idle time turns it off */
static void run_on(void)
{
	struct state st = {0, S_MIN};
	struct button btn = BUTTON_INIT;
	struct pattern pat = {0};
	struct rx rx = {0};
	uint32_t idle = 0;
	uint8_t pkt[PKT_LEN];
	uint8_t t = 0, level = 0, low = 0;
	uint8_t blink = 0; /* half periods left in the acknowledgement */
	uint8_t blink_t = 0;
	bool listening = radio_listen();
#if ECHO
	uint8_t count = 0;
#endif

	for (;;) {
		enum action local = poll_button(&btn, button());
		enum action remote = ACT_NONE;
		uint8_t l;

		rx_tick(&rx);
		if (listening && radio_poll(pkt, &listening)) {
			remote = parse_command(&rx, pkt);
		}
		if (local == ACT_POWER_OFF) {
			break;
		}
		apply(&st, local);
		apply(&st, remote);
		if (local == ACT_RADIO_OFF || remote == ACT_RADIO_OFF) {
			radio_off();
			listening = false;
			blink = 10;
			blink_t = 0;
		}

		l = pattern_tick(&pat, &st);
		if (l != level) {
			level = l;
			motor(level);
		}

		idle = st.m || local || remote ? 0 : idle + 1;
		if (idle >= IDLE_OFF) {
			break;
		}

		if (++t == 0) { /* every 2 s. Three times in a row: the motor makes it dip */
			low = !battery_low() ? 0 : low < 3 ? low + 1 : 3;
		}

		if (blink) {
			led(!(blink & 1));
			if (++blink_t >= FAST_BLINK) {
				blink_t = 0;
				blink--;
			}
		} else if (low == 3) {
			led(t & 0x08);
		} else {
			led(!listening || (t & 0x80)); /* 2 s period while listening */
		}

#if ECHO
		count += (local != ACT_NONE) + (remote != ACT_NONE);
		if (t % ECHO_TICKS == 0) {
			echo(&st, level * 8, listening, low == 3, rx.seq, count);
		}
#endif
		wait_tick();
	}

	motor(0);
	radio_off();
}

int main(void)
{
	hw_init();
	radio_on(); /* the CC2500 idles with its crystal running after power-up */
	radio_off();

	for (;;) {
		run_off();
		run_on();
	}
}
