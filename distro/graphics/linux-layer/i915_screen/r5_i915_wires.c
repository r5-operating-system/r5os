/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A bus of two wires that the driver pulls up and down itself, as the I2C
 * specification has it (UM10204). i915 falls back to it when the card's own part
 * for that bus gets no answer from a screen.
 */


#include <linux/delay.h>
#include <linux/i2c-algo-bit.h>
#include <linux/i2c.h>
#include <linux/jiffies.h>


struct wires {
	struct i2c_adapter* bus;
	const struct i2c_algo_bit_data* way;
};


static void
set_data(const struct wires* wires, int up)
{
	wires->way->setsda(wires->way->data, up);
	udelay((wires->way->udelay + 1) / 2);
}


static void
clock_down(const struct wires* wires)
{
	wires->way->setscl(wires->way->data, 0);
	udelay(wires->way->udelay / 2);
}


/* The other side may hold the wire down as long as it is busy. */
static int
clock_up(const struct wires* wires)
{
	const unsigned long end = jiffies + wires->way->timeout;

	wires->way->setscl(wires->way->data, 1);
	while (!wires->way->getscl(wires->way->data)) {
		if (time_after(jiffies, end)) {
			if (wires->way->getscl(wires->way->data))
				break;
			return -ETIMEDOUT;
		}
		cpu_relax();
	}
	udelay(wires->way->udelay);
	return 0;
}


/* also when the bus is in use: the clock is down then */
static int
start(const struct wires* wires)
{
	int status;

	set_data(wires, 1);
	status = clock_up(wires);
	if (status != 0)
		return status;
	wires->way->setsda(wires->way->data, 0);
	udelay(wires->way->udelay);
	clock_down(wires);
	return 0;
}


static void
stop(const struct wires* wires)
{
	set_data(wires, 0);
	clock_up(wires);
	wires->way->setsda(wires->way->data, 1);
	udelay(wires->way->udelay);
}


/* 0 when the other side took it, -ENXIO when it did not */
static int
write_byte(const struct wires* wires, u8 value)
{
	int bit, status, refused;

	for (bit = 7; bit >= 0; bit--) {
		set_data(wires, value >> bit & 1);
		status = clock_up(wires);
		if (status != 0)
			return status;
		clock_down(wires);
	}
	set_data(wires, 1);
	status = clock_up(wires);
	if (status != 0)
		return status;
	refused = wires->way->getsda(wires->way->data);
	clock_down(wires);
	return refused ? -ENXIO : 0;
}


static int
read_byte(const struct wires* wires, u8* _value, bool last)
{
	u8 value = 0;
	int bit, status;

	set_data(wires, 1);
	for (bit = 7; bit >= 0; bit--) {
		status = clock_up(wires);
		if (status != 0)
			return status;
		if (wires->way->getsda(wires->way->data))
			value |= 1 << bit;
		clock_down(wires);
	}
	/* the last one is not acknowledged, so that the other side lets go */
	set_data(wires, last);
	status = clock_up(wires);
	if (status != 0)
		return status;
	clock_down(wires);
	*_value = value;
	return 0;
}


static int
do_message(const struct wires* wires, const struct i2c_msg* message)
{
	const bool reads = (message->flags & I2C_M_RD) != 0;
	int status = 0;
	u16 i;

	/* the message before it goes on: no start, and no address */
	if ((message->flags & I2C_M_NOSTART) == 0) {
		status = start(wires);
		if (status == 0)
			status = write_byte(wires, message->addr << 1 | reads);
	}
	for (i = 0; i < message->len && status == 0; i++) {
		status = reads
			? read_byte(wires, &message->buf[i], i == message->len - 1)
			: write_byte(wires, message->buf[i]);
	}
	return status;
}


static int
transfer(struct i2c_adapter* bus, struct i2c_msg* messages, int count)
{
	const struct wires wires = { bus, bus->algo_data };
	int status = 0;
	int tries;
	int i = 0;

	if (wires.way->pre_xfer != NULL) {
		status = wires.way->pre_xfer(bus);
		if (status < 0)
			return status;
	}
	/* a screen that just woke up may miss the first call */
	for (tries = 0; tries <= max(bus->retries, 1); tries++) {
		for (i = 0; i < count; i++) {
			status = do_message(&wires, &messages[i]);
			if (status != 0)
				break;
		}
		stop(&wires);
		if (status != -ENXIO || i > 0)
			break;
	}
	if (wires.way->post_xfer != NULL)
		wires.way->post_xfer(bus);
	return status != 0 ? status : count;
}


static u32
what_it_can(struct i2c_adapter* bus)
{
	return I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL | I2C_FUNC_SMBUS_READ_BLOCK_DATA
		| I2C_FUNC_SMBUS_BLOCK_PROC_CALL;
}


const struct i2c_algorithm i2c_bit_algo = {
	.master_xfer = transfer,
	.functionality = what_it_can
};
