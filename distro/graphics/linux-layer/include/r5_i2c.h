/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small bus on a card, over which the driver reads chips beside the GPU
 * (linux/i2c.h). Written from how the MIT files of amdgpu and DRM use it. Only
 * the driver of the card uses its bus; Haiku's own I2C bus manager is for the
 * buses of the computer and is not told of this one.
 */
#ifndef R5_I2C_H
#define R5_I2C_H


struct i2c_msg {
	u16 addr;
	u16 flags;
	u16 len;
	u8* buf;
};
/* from the chip to the driver; otherwise the other way */
#define I2C_M_RD	0x0001
/* the bus is free after this message, also when it is not the last */
#define I2C_M_STOP	0x8000

struct i2c_adapter;

struct i2c_algorithm {
	/* how many of the messages went well, or an error */
	int (*master_xfer)(struct i2c_adapter* bus, struct i2c_msg* messages,
		int count);
	u32 (*functionality)(struct i2c_adapter* bus);
};
#define I2C_FUNC_I2C		0x00000001
#define I2C_FUNC_10BIT_ADDR	0x00000002
/* DRM says that it has them; nothing here asks */
#define I2C_FUNC_SMBUS_BLOCK_PROC_CALL	0x00008000
#define I2C_FUNC_SMBUS_READ_BLOCK_DATA	0x01000000
#define I2C_FUNC_SMBUS_EMUL	0x0eff0008

/* the driver's own lock for the bus, in the place of "lx_lock" */
struct i2c_lock_operations {
	void (*lock_bus)(struct i2c_adapter* bus, unsigned int flags);
	int (*trylock_bus)(struct i2c_adapter* bus, unsigned int flags);
	void (*unlock_bus)(struct i2c_adapter* bus, unsigned int flags);
};

/* what this bus cannot do; a number that is 0 is no limit */
struct i2c_adapter_quirks {
	u64 flags;
	int max_num_msgs;
	u16 max_write_len;
	u16 max_read_len;
	/* for two messages that belong together */
	u16 max_comb_1st_msg_len;
	u16 max_comb_2nd_msg_len;
};
/* two messages at most, the first one a write and the second one a read */
#define I2C_AQ_COMB		0x01
#define I2C_AQ_COMB_WRITE_FIRST	0x02
#define I2C_AQ_COMB_READ_SECOND	0x04
/* and both to the same chip */
#define I2C_AQ_COMB_SAME_ADDR	0x08
#define I2C_AQ_NO_ZERO_LEN	0x10

struct i2c_adapter {
	struct module* owner;
	unsigned int class;
	const struct i2c_algorithm* algo;
	void* algo_data;
	const struct i2c_lock_operations* lock_ops;
	const struct i2c_adapter_quirks* quirks;
	int timeout;
	int retries;
	struct device dev;
	int nr;
	char name[48];
	struct mutex lx_lock;
};
/* Linux looks for sensors on such a bus */
#define I2C_CLASS_HWMON		0x01

/*	A bus of two wires that the driver of the card pulls up and down itself
	(linux/i2c-algo-bit.h). Only i915 with its screen code has "i2c_bit_algo"
	(i915_screen/r5_i915_wires.c). */
struct i2c_algo_bit_data {
	void* data;
	void (*setsda)(void* data, int up);
	void (*setscl)(void* data, int up);
	int (*getsda)(void* data);
	int (*getscl)(void* data);
	int (*pre_xfer)(struct i2c_adapter* bus);
	void (*post_xfer)(struct i2c_adapter* bus);
	int udelay;		/* half a turn of the clock, in microseconds */
	int timeout;	/* how long the other side may stop the clock, in jiffies */
};
extern const struct i2c_algorithm i2c_bit_algo;

/* drivers of chips on a bus, for sensors of cards from before 2012 */
struct i2c_board_info {
	char type[20];
	u16 flags;
	u16 addr;
};
#define i2c_new_client_device(bus, info)	((void)(bus), (void)(info))

#define i2c_get_adapdata(bus)		dev_get_drvdata(&(bus)->dev)
#define i2c_set_adapdata(bus, data)	dev_set_drvdata(&(bus)->dev, data)

int i2c_add_adapter(struct i2c_adapter* bus);
void i2c_del_adapter(struct i2c_adapter* bus);
/* it goes with the device */
int devm_i2c_add_adapter(struct device* device, struct i2c_adapter* bus);
/* how many of the messages went well, or an error */
int i2c_transfer(struct i2c_adapter* bus, struct i2c_msg* messages, int count);


#endif	/* R5_I2C_H */
