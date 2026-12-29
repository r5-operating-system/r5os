/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small bus on a card (r5_i2c.h): one transfer at a time, and none that the
 * bus cannot do.
 */


#include <linux/i2c.h>


static bool
is_longer(unsigned int length, unsigned int limit)
{
	return limit != 0 && length > limit;
}


/* 0 when the bus can do it */
static int
check(const struct i2c_adapter_quirks* quirks, const struct i2c_msg* messages,
	int count)
{
	bool together = count == 2 && (quirks->flags & I2C_AQ_COMB) != 0;
	int limit = quirks->max_num_msgs;
	int i;

	if ((quirks->flags & I2C_AQ_COMB) != 0) {
		limit = 2;
		if (together) {
			if (((quirks->flags & I2C_AQ_COMB_WRITE_FIRST) != 0
					&& (messages[0].flags & I2C_M_RD) != 0)
				|| ((quirks->flags & I2C_AQ_COMB_READ_SECOND) != 0
					&& (messages[1].flags & I2C_M_RD) == 0)
				|| ((quirks->flags & I2C_AQ_COMB_SAME_ADDR) != 0
					&& messages[0].addr != messages[1].addr)
				|| is_longer(messages[0].len, quirks->max_comb_1st_msg_len)
				|| is_longer(messages[1].len, quirks->max_comb_2nd_msg_len))
				return -EOPNOTSUPP;
		}
	}
	if (is_longer(count, limit))
		return -EOPNOTSUPP;

	for (i = 0; i < count; i++) {
		if (messages[i].len == 0 && (quirks->flags & I2C_AQ_NO_ZERO_LEN) != 0)
			return -EOPNOTSUPP;
		if (!together && is_longer(messages[i].len,
				(messages[i].flags & I2C_M_RD) != 0
					? quirks->max_read_len : quirks->max_write_len))
			return -EOPNOTSUPP;
	}
	return 0;
}


int
i2c_add_adapter(struct i2c_adapter* bus)
{
	if (bus->algo == NULL || bus->algo->master_xfer == NULL)
		return -EINVAL;
	mutex_init(&bus->lx_lock);
	return 0;
}


void
i2c_del_adapter(struct i2c_adapter* bus)
{
	/* a transfer that runs has the lock */
	mutex_lock(&bus->lx_lock);
	mutex_unlock(&bus->lx_lock);
	mutex_destroy(&bus->lx_lock);
}


int
i2c_transfer(struct i2c_adapter* bus, struct i2c_msg* messages, int count)
{
	int status, tries = 0;

	if (bus->algo == NULL || count <= 0)
		return bus->algo == NULL ? -EOPNOTSUPP : -EINVAL;
	if (bus->quirks != NULL) {
		status = check(bus->quirks, messages, count);
		if (status != 0)
			return status;
	}

	if (bus->lock_ops != NULL)
		bus->lock_ops->lock_bus(bus, 0);
	else
		mutex_lock(&bus->lx_lock);
	/* -EAGAIN: somebody else had the bus */
	do {
		status = bus->algo->master_xfer(bus, messages, count);
	} while (status == -EAGAIN && tries++ < bus->retries);
	if (bus->lock_ops != NULL)
		bus->lock_ops->unlock_bus(bus, 0);
	else
		mutex_unlock(&bus->lx_lock);
	return status;
}


static void
delete_adapter(void* bus)
{
	i2c_del_adapter(bus);
}


int
devm_i2c_add_adapter(struct device* device, struct i2c_adapter* bus)
{
	int error = i2c_add_adapter(bus);

	return error != 0 ? error
		: devm_add_action_or_reset(device, &delete_adapter, bus);
}
