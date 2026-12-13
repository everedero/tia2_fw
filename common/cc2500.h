/*
 * CC2500 driver over bit-banged SPI, included once by the main.c of each firmware.
 * Define first: MCLK_MHZ, SPI_OUT, SPI_IN, SCLK, SI, SO, CSN, HGM (P1 bit, 0 if there is no
 * CC2591), GDO2_CFG, GDO0_CFG, CHANNEL, PKT_LEN.
 */
#ifndef CC2500_H_
#define CC2500_H_

#include <msp430.h>
#include <stdbool.h>
#include <stdint.h>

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

/* OEM values, common to both boards except the GDO pins */
static const uint8_t radio_init[][2] = {
	{0x0B, 0x0A}, {0x0C, 0x00}, {0x0D, 0x5D}, {0x0E, 0x13}, {0x0F, 0xB1},
	{0x10, 0x2D}, {0x11, 0x3B}, {0x12, 0x73}, {0x13, 0x22}, {0x14, 0xF8},
	{0x0A, CHANNEL}, {0x15, 0x00}, {0x21, 0xB6}, {0x22, 0x10}, {0x18, 0x18},
	{0x19, 0x1D}, {0x1A, 0x1C}, {0x1B, 0xC7}, {0x1C, 0x00}, {0x1D, 0xB0},
	{0x23, 0xEA}, {0x24, 0x0A}, {0x25, 0x00}, {0x26, 0x11}, {0x29, 0x59},
	{0x2C, 0x88}, {0x2D, 0x31}, {0x2E, 0x0B}, {IOCFG2, GDO2_CFG}, {IOCFG0, GDO0_CFG},
	{0x07, 0x0A}, {0x08, 0x04}, {0x09, 0x01}, {0x06, PKT_LEN},
};

static uint8_t spi_byte(uint8_t out)
{
	uint8_t in = 0;

	for (uint8_t i = 8; i; i--) {
		if (out & 0x80) {
			SPI_OUT |= SI;
		} else {
			SPI_OUT &= ~SI;
		}
		out <<= 1;
		SPI_OUT |= SCLK;
		in = (in << 1) | ((SPI_IN & SO) != 0);
		SPI_OUT &= ~SCLK;
	}
	return in;
}

/* SO goes low when the crystal runs. On timeout carry on: radio_on() reads a register back. */
static void wait_ready(void)
{
	for (uint16_t i = 2000 * MCLK_MHZ; i && (SPI_IN & SO); i--) {
	}
}

static void select(void)
{
	SPI_OUT &= ~CSN;
	wait_ready();
}

static void deselect(void)
{
	SPI_OUT |= CSN;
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
	SPI_OUT &= ~CSN;
	__delay_cycles(10 * MCLK_MHZ);
	SPI_OUT |= CSN;
	__delay_cycles(50 * MCLK_MHZ);
	select();
	spi_byte(SRES);
	__delay_cycles(50 * MCLK_MHZ);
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

static inline void send_packet(const uint8_t *p)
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
	__delay_cycles(1000 * MCLK_MHZ);
	for (uint8_t i = 50 * MCLK_MHZ, idle = 0; i && idle < 2; i--) {
		idle = (reg(MARCSTATE, 0) & 0x1F) == 0x01 ? idle + 1 : 0;
	}
}

#endif
