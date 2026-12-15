/*
 * Copyright 2020, Jérôme Duval, jerome.duval@gmail.com.
 * Distributed under the terms of the MIT License.
 */


#include <new>
#include <stdio.h>
#include <string.h>

#include <ACPI.h>
#include <ByteOrder.h>
#include <bus/PCI.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Akakor
// SPDX-License-Identifier: MIT
#include <AutoDeleter.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <util/AutoLock.h>
// SPDX-SnippetEnd


#include "pch_i2c.h"


device_manager_info* gDeviceManager;
i2c_for_controller_interface* gI2c;
acpi_module_info* gACPI;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	The controller is set up and driven the way Linux drives the same
	DesignWare controller (drivers/i2c/busses/i2c-designware-common.c and
	i2c-designware-master.c, drivers/mfd/intel-lpss.c, Linux 7.3). GitHub
	#5450 lists every register write of both, field by field. The function
	names in the comments are the Linux ones.
*/

#define STATUS_ACTIVE				(1 << 0)
#define STATUS_WRITE_IN_PROGRESS	(1 << 1)
#define STATUS_READ_IN_PROGRESS		(1 << 2)
#define STATUS_MASK					0x7

#define ERR_TX_ABRT					0x1

// I2C_SMBUS_BLOCK_MAX
static const uint32 kSmbusBlockMax = 32;
// DW_IC_ABORT_TIMEOUT_US: poll interval of the abort, ten polls at most
static const bigtime_t kAbortPollInterval = 10;
// DW_IC_BUSY_POLL_TIMEOUT_US: poll interval while the bus is busy,
// twenty polls at most
static const bigtime_t kBusyPollInterval = 1000;
// i2c_dw_is_controller_active(): 1.1 ms polls, 20 ms at most
static const bigtime_t kActivePollInterval = 1100;
static const bigtime_t kActivePollTimeout = 20000;
// The adapter timeout of the Linux I2C core (HZ, one second)
static const bigtime_t kTransferTimeout = 1000000;
// adap->retries: a transfer that lost arbitration is tried again
static const int32 kArbitrationRetries = 3;

// I2C_MAX_*_FREQ
static const uint32 kStandardSpeed = 100000;
static const uint32 kFastSpeed = 400000;
static const uint32 kFastPlusSpeed = 1000000;
static const uint32 kHighSpeed = 3400000;


static void
write_intr_mask(pch_i2c_sim_info* bus, uint32 mask)
{
	// __i2c_dw_write_intr_mask(). The copy is set first: the interrupt the
	// write lets through may change it.
	bus->sw_mask = mask;
	write32(bus->registers + PCH_IC_INTR_MASK, mask);
}


static void
enable_nowait(pch_i2c_sim_info* bus)
{
	// __i2c_dw_enable()
	bus->status |= STATUS_ACTIVE;
	write32(bus->registers + PCH_IC_ENABLE, PCH_IC_ENABLE_ENABLE);
}


static void
disable_nowait(pch_i2c_sim_info* bus)
{
	// __i2c_dw_disable_nowait()
	write32(bus->registers + PCH_IC_ENABLE, 0);
	bus->status &= ~STATUS_ACTIVE;
}


/*!	__i2c_dw_disable(): a controller that holds the bus with an empty TX
	FIFO (left so by a previous transfer, the firmware or another operating
	system) does not disable. It is aborted first.
*/
static void
disable_controller(pch_i2c_sim_info* bus)
{
	uint32 rawStatus = read32(bus->registers + PCH_IC_RAW_INTR_STAT);
	uint32 status = read32(bus->registers + PCH_IC_STATUS);
	uint32 enable = read32(bus->registers + PCH_IC_ENABLE);

	if ((rawStatus & PCH_IC_INTR_STAT_MST_ON_HOLD) != 0
		|| (status & PCH_IC_STATUS_MASTER_HOLD_TX_FIFO_EMPTY) != 0) {
		if ((enable & PCH_IC_ENABLE_ENABLE) == 0) {
			write32(bus->registers + PCH_IC_ENABLE, PCH_IC_ENABLE_ENABLE);
			// Ten periods of the bus clock (25 us at 400 kHz), so that
			// ENABLE is set before ABORT.
			snooze((10 * 1000000 + bus->bus_speed / 2) / bus->bus_speed);
			enable |= PCH_IC_ENABLE_ENABLE;
		}

		write32(bus->registers + PCH_IC_ENABLE, enable | PCH_IC_ENABLE_ABORT);
		bool aborted = false;
		for (int32 poll = 0; poll <= 10; poll++) {
			enable = read32(bus->registers + PCH_IC_ENABLE);
			if ((enable & PCH_IC_ENABLE_ABORT) == 0) {
				aborted = true;
				break;
			}
			snooze(kAbortPollInterval);
		}
		if (!aborted)
			ERROR("timeout while trying to abort current transfer\n");
	}

	for (int32 timeout = 100; timeout >= 0; timeout--) {
		disable_nowait(bus);
		// The enable status register may be unimplemented; it then reads
		// zero.
		if ((read32(bus->registers + PCH_IC_ENABLE_STATUS) & 1) == 0)
			return;

		// ten periods of the bus clock at 400 kHz
		snooze(25);
	}

	ERROR("timeout in disabling adapter\n");
}


/*!	i2c_dw_init() for the master mode: disables the controller and writes
	all its settings. Also used to recover from a failed transfer.
*/
static void
init_master(pch_i2c_sim_info* bus)
{
	disable_controller(bus);

	// Firmware may leave IC_SMBUS set; its interrupts are never served.
	write32(bus->registers + PCH_IC_SMBUS_INTR_MASK, 0);

	// i2c_dw_write_timings()
	write32(bus->registers + PCH_IC_SS_SCL_HCNT, bus->ss_hcnt);
	write32(bus->registers + PCH_IC_SS_SCL_LCNT, bus->ss_lcnt);
	write32(bus->registers + PCH_IC_FS_SCL_HCNT, bus->fs_hcnt);
	write32(bus->registers + PCH_IC_FS_SCL_LCNT, bus->fs_lcnt);
	// Linux 7.3 writes the HS counts even when they are 0. R5 keeps Haiku's
	// rule: only counts that were set, so the firmware's values stay on a
	// bus that does not run in high speed.
	if (bus->hs_hcnt != 0 && bus->hs_lcnt != 0) {
		write32(bus->registers + PCH_IC_HS_SCL_HCNT, bus->hs_hcnt);
		write32(bus->registers + PCH_IC_HS_SCL_LCNT, bus->hs_lcnt);
	}

	if (bus->sda_hold_time != 0)
		write32(bus->registers + PCH_IC_SDA_HOLD, bus->sda_hold_time);

	// i2c_dw_configure_mode(DW_IC_MASTER)
	write32(bus->registers + PCH_IC_TX_TL, bus->tx_fifo_depth / 2);
	write32(bus->registers + PCH_IC_RX_TL, 0);
	write32(bus->registers + PCH_IC_CON, bus->masterConfig);
}


/*!	i2c_dw_read_clear_intrbits(): clears each interrupt that is set on its
	own register. IC_CLR_INTR would lose an interrupt that comes between the
	read and the clear.
*/
static uint32
read_clear_intrbits(pch_i2c_sim_info* bus)
{
	uint32 stat = read32(bus->registers + PCH_IC_INTR_STAT);

	if ((stat & PCH_IC_INTR_STAT_RX_UNDER) != 0)
		read32(bus->registers + PCH_IC_CLR_RX_UNDER);
	if ((stat & PCH_IC_INTR_STAT_RX_OVER) != 0)
		read32(bus->registers + PCH_IC_CLR_RX_OVER);
	if ((stat & PCH_IC_INTR_STAT_TX_OVER) != 0)
		read32(bus->registers + PCH_IC_CLR_TX_OVER);
	if ((stat & PCH_IC_INTR_STAT_RD_REQ) != 0)
		read32(bus->registers + PCH_IC_CLR_RD_REQ);
	if ((stat & PCH_IC_INTR_STAT_TX_ABRT) != 0) {
		// Reading IC_CLR_TX_ABRT also clears the abort source.
		bus->abort_source = read32(bus->registers + PCH_IC_TX_ABRT_SOURCE);
		read32(bus->registers + PCH_IC_CLR_TX_ABRT);
	}
	if ((stat & PCH_IC_INTR_STAT_RX_DONE) != 0)
		read32(bus->registers + PCH_IC_CLR_RX_DONE);
	if ((stat & PCH_IC_INTR_STAT_ACTIVITY) != 0)
		read32(bus->registers + PCH_IC_CLR_ACTIVITY);
	if ((stat & PCH_IC_INTR_STAT_STOP_DET) != 0
		&& (bus->rx_outstanding == 0
			|| (stat & PCH_IC_INTR_STAT_RX_FULL) != 0)) {
		read32(bus->registers + PCH_IC_CLR_STOP_DET);
	}
	if ((stat & PCH_IC_INTR_STAT_START_DET) != 0)
		read32(bus->registers + PCH_IC_CLR_START_DET);
	if ((stat & PCH_IC_INTR_STAT_GEN_CALL) != 0)
		read32(bus->registers + PCH_IC_CLR_GEN_CALL);

	return stat;
}


/*!	i2c_dw_xfer_msg(): fills the TX FIFO with the bytes to write and the
	read commands, never more read commands than the RX FIFO can hold.
*/
static void
xfer_msg(pch_i2c_sim_info* bus)
{
	uint32 intrMask = PCH_IC_INTR_MASTER_MASK;
	size_t bufferLength = bus->tx_buf_len;
	uint8* buffer = bus->tx_buf;
	bool needRestart = false;

	for (; bus->msg_write_idx < bus->msgs_num; bus->msg_write_idx++) {
		uint32 index = bus->msg_write_idx;

		if ((bus->status & STATUS_WRITE_IN_PROGRESS) == 0) {
			// a new message
			buffer = bus->msgs[index].buffer;
			bufferLength = bus->msgs[index].length;

			// IC_RESTART_EN is set: the restart between two messages is
			// set by hand. The bytes to write after a command go on in the
			// same message; R5's exec_command() has no restart there.
			if ((bus->masterConfig & PCH_IC_CON_RESTART_EN) != 0
				&& index > 0 && bus->msgs[index].restart) {
				needRestart = true;
			}
		}

		int32 txLimit = bus->tx_fifo_depth
			- read32(bus->registers + PCH_IC_TXFLR);
		int32 rxLimit = bus->rx_fifo_depth
			- read32(bus->registers + PCH_IC_RXFLR);

		while (bufferLength > 0 && txLimit > 0 && rxLimit > 0) {
			uint32 cmd = 0;

			// The stop goes with the last byte of the last message. A
			// block read does not know its length yet.
			if (index == bus->msgs_num - 1 && bufferLength == 1
				&& !bus->msgs[index].receiveLength && bus->stop_at_end) {
				cmd |= PCH_IC_DATA_CMD_STOP;
			}

			if (needRestart) {
				cmd |= PCH_IC_DATA_CMD_RESTART;
				needRestart = false;
			}

			if (bus->msgs[index].read) {
				// avoid an RX FIFO overrun
				if (bus->rx_outstanding >= bus->rx_fifo_depth)
					break;

				write32(bus->registers + PCH_IC_DATA_CMD,
					cmd | PCH_IC_DATA_CMD_READ);
				rxLimit--;
				bus->rx_outstanding++;
			} else {
				write32(bus->registers + PCH_IC_DATA_CMD, cmd | *buffer++);
			}
			txLimit--;
			bufferLength--;
		}

		bus->tx_buf = buffer;
		bus->tx_buf_len = bufferLength;

		if (bus->msgs[index].receiveLength) {
			// Wait for the length byte; no TX_EMPTY interrupts until then.
			bus->status |= STATUS_WRITE_IN_PROGRESS;
			intrMask &= ~PCH_IC_INTR_STAT_TX_EMPTY;
			break;
		} else if (bufferLength > 0) {
			// more bytes to write
			bus->status |= STATUS_WRITE_IN_PROGRESS;
			break;
		} else
			bus->status &= ~STATUS_WRITE_IN_PROGRESS;
	}

	// All messages are in the FIFO: no TX_EMPTY interrupt any more.
	if (bus->msg_write_idx == bus->msgs_num)
		intrMask &= ~PCH_IC_INTR_STAT_TX_EMPTY;

	if (bus->msg_err != B_OK)
		intrMask = 0;

	write_intr_mask(bus, intrMask);
}


/*!	i2c_dw_recv_len(): the first byte of a block read is its length. */
static size_t
receive_length(pch_i2c_sim_info* bus, uint8 length)
{
	uint32 index = bus->msg_read_idx;

	size_t total = length + 1;
	if (total > bus->msgs[index].capacity)
		total = bus->msgs[index].capacity;
	bus->tx_buf_len = total - min_c(total, bus->rx_outstanding);
	bus->msgs[index].length = total;
	bus->msgs[index].receiveLength = false;

	// The length is known: the transfer goes on.
	write_intr_mask(bus, bus->sw_mask | PCH_IC_INTR_STAT_TX_EMPTY);

	return total;
}


/*!	i2c_dw_read() */
static void
read_rx_fifo(pch_i2c_sim_info* bus)
{
	for (; bus->msg_read_idx < bus->msgs_num; bus->msg_read_idx++) {
		uint32 index = bus->msg_read_idx;
		if (!bus->msgs[index].read)
			continue;

		size_t length;
		uint8* buffer;
		if ((bus->status & STATUS_READ_IN_PROGRESS) == 0) {
			length = bus->msgs[index].length;
			buffer = bus->msgs[index].buffer;
		} else {
			length = bus->rx_buf_len;
			buffer = bus->rx_buf;
		}

		uint32 rxValid = read32(bus->registers + PCH_IC_RXFLR);

		for (; length > 0 && rxValid > 0; length--, rxValid--) {
			uint32 data = read32(bus->registers + PCH_IC_DATA_CMD)
				& PCH_IC_DATA_CMD_DAT;
			if (bus->msgs[index].receiveLength) {
				// A length of 0 or above the SMBus maximum is read as 1,
				// so that the transfer ends with one more byte.
				if (data == 0 || data > kSmbusBlockMax)
					data = 1;
				length = receive_length(bus, data);
			}
			*buffer++ = data;
			bus->rx_outstanding--;
		}

		if (length > 0) {
			bus->status |= STATUS_READ_IN_PROGRESS;
			bus->rx_buf_len = length;
			bus->rx_buf = buffer;
			return;
		} else
			bus->status &= ~STATUS_READ_IN_PROGRESS;
	}
}


static void
complete_transfer(pch_i2c_sim_info* bus)
{
	bus->done = true;
	bus->wait_done.NotifyAll();
}


/*!	i2c_dw_process_transfer() */
static void
process_transfer(pch_i2c_sim_info* bus, uint32 stat)
{
	if ((stat & PCH_IC_INTR_STAT_TX_ABRT) != 0) {
		bus->cmd_err |= ERR_TX_ABRT;
		bus->status &= ~STATUS_MASK;
		bus->rx_outstanding = 0;

		// An abort flushes both FIFOs: their contents are skipped.
		write_intr_mask(bus, 0);
	} else {
		if ((stat & PCH_IC_INTR_STAT_RX_FULL) != 0)
			read_rx_fifo(bus);

		if ((stat & PCH_IC_INTR_STAT_TX_EMPTY) != 0)
			xfer_msg(bus);

		// a stop in the middle of a read or a write
		if ((stat & PCH_IC_INTR_STAT_STOP_DET) != 0
			&& (bus->status
				& (STATUS_READ_IN_PROGRESS | STATUS_WRITE_IN_PROGRESS)) != 0) {
			ERROR("spurious STOP detected\n");
			bus->rx_outstanding = 0;
			bus->msg_err = B_IO_ERROR;
		}
	}

	if (((stat & (PCH_IC_INTR_STAT_TX_ABRT | PCH_IC_INTR_STAT_STOP_DET)) != 0
			|| bus->msg_err != B_OK)
		&& bus->rx_outstanding == 0) {
		complete_transfer(bus);
	} else if (bus->intr_mask_quirk) {
		// Write the mask again so that a pending interrupt is raised.
		uint32 mask = read32(bus->registers + PCH_IC_INTR_MASK);
		write32(bus->registers + PCH_IC_INTR_MASK, 0);
		write32(bus->registers + PCH_IC_INTR_MASK, mask);
	}
}


/*!	i2c_dw_isr_master() */
static int32
pch_i2c_interrupt_handler(pch_i2c_sim_info* bus)
{
	uint32 enabled = read32(bus->registers + PCH_IC_ENABLE);
	uint32 stat = read32(bus->registers + PCH_IC_RAW_INTR_STAT);
	if (enabled == 0 || (stat & ~PCH_IC_INTR_STAT_ACTIVITY) == 0)
		return B_UNHANDLED_INTERRUPT;
	// all ones: the controller is gone or powered down
	if (stat == 0xffffffff)
		return B_UNHANDLED_INTERRUPT;

	SpinLocker locker(bus->xfer_lock);

	stat = read_clear_intrbits(bus);

	if ((bus->status & STATUS_ACTIVE) == 0) {
		// No transfer runs: the firmware left the controller active, or
		// the transfer timed out. Mask the interrupts.
		write_intr_mask(bus, 0);
		return B_HANDLED_INTERRUPT;
	}

	process_transfer(bus, stat);

	return B_HANDLED_INTERRUPT;
}


/*!	i2c_dw_wait_bus_not_busy() */
static status_t
wait_bus_not_busy(pch_i2c_sim_info* bus)
{
	for (int32 poll = 0; poll <= 20; poll++) {
		if ((read32(bus->registers + PCH_IC_STATUS)
				& PCH_IC_STATUS_ACTIVITY) == 0) {
			return B_OK;
		}
		snooze(kBusyPollInterval);
	}

	ERROR("timeout waiting for bus ready\n");

	// There is no GPIO bus recovery for these controllers; check once more.
	if ((read32(bus->registers + PCH_IC_STATUS) & PCH_IC_STATUS_ACTIVITY)
			== 0) {
		return B_OK;
	}
	return B_TIMED_OUT;
}


/*!	i2c_dw_is_controller_active() */
static bool
is_controller_active(pch_i2c_sim_info* bus)
{
	if ((read32(bus->registers + PCH_IC_STATUS)
			& PCH_IC_STATUS_MASTER_ACTIVITY) == 0) {
		return false;
	}

	for (bigtime_t waited = 0; waited < kActivePollTimeout;
			waited += kActivePollInterval) {
		snooze(kActivePollInterval);
		if ((read32(bus->registers + PCH_IC_STATUS)
				& PCH_IC_STATUS_MASTER_ACTIVITY) == 0) {
			return false;
		}
	}
	return true;
}


/*!	i2c_dw_handle_tx_abort() */
static status_t
handle_tx_abort(pch_i2c_sim_info* bus, bool* _arbitrationLost)
{
	uint32 source = bus->abort_source;

	if ((source & PCH_IC_TX_ABRT_NOACK) != 0) {
		TRACE("tx abort: no acknowledge, source 0x%08" B_PRIx32 "\n", source);
		return B_DEV_NOT_READY;
	}

	ERROR("tx abort: source 0x%08" B_PRIx32 "\n", source);

	if ((source & PCH_IC_TX_ARB_LOST) != 0) {
		*_arbitrationLost = true;
		return B_BUSY;
	}
	return B_IO_ERROR;
}


/*!	i2c_dw_xfer_init(), after __i2c_dw_disable(): xfer_one() disables the
	controller first, as that can sleep.
*/
static void
xfer_start(pch_i2c_sim_info* bus, i2c_addr slaveAddress)
{
	write32(bus->registers + PCH_IC_CON,
		read32(bus->registers + PCH_IC_CON) & ~PCH_IC_CON_10BIT_ADDR_MASTER);
	write32(bus->registers + PCH_IC_TAR, slaveAddress);

	// Interrupts are off while the controller is enabled (a hardware
	// issue in Linux's notes).
	write_intr_mask(bus, 0);

	enable_nowait(bus);

	// dummy read: the register can stick otherwise (Bay Trail)
	read32(bus->registers + PCH_IC_ENABLE_STATUS);

	read32(bus->registers + PCH_IC_CLR_INTR);
	write_intr_mask(bus, PCH_IC_INTR_MASTER_MASK);
}


/*!	__i2c_dw_xfer_one_part(): one transfer, up to its stop. */
static status_t
xfer_one(pch_i2c_sim_info* bus, i2c_addr slaveAddress, bool* _arbitrationLost)
{
	bus->msg_write_idx = 0;
	bus->msg_read_idx = 0;
	bus->tx_buf = NULL;
	bus->tx_buf_len = 0;
	bus->rx_buf = NULL;
	bus->rx_buf_len = 0;
	bus->cmd_err = 0;
	bus->msg_err = B_OK;
	bus->status = 0;
	bus->abort_source = 0;
	bus->rx_outstanding = 0;
	bus->done = false;

	status_t status = wait_bus_not_busy(bus);
	if (status != B_OK)
		return status;

	// i2c_dw_xfer_init()
	disable_controller(bus);

	ConditionVariableEntry waiter;
	bus->wait_done.Add(&waiter);

	xfer_start(bus, slaveAddress);

	status = waiter.Wait(B_RELATIVE_TIMEOUT, kTransferTimeout);
	if (status != B_OK) {
		bool done;
		{
			InterruptsSpinLocker locker(bus->xfer_lock);
			done = bus->done;
			if (!done) {
				// The interrupt handler ignores the controller from now on.
				bus->status &= ~STATUS_ACTIVE;
			}
		}
		if (!done) {
			ERROR("controller timed out: raw intr stat 0x%08" B_PRIx32
				", status 0x%08" B_PRIx32 ", tx abort source 0x%08" B_PRIx32
				"\n", read32(bus->registers + PCH_IC_RAW_INTR_STAT),
				read32(bus->registers + PCH_IC_STATUS),
				read32(bus->registers + PCH_IC_TX_ABRT_SOURCE));
			init_master(bus);
			return B_TIMED_OUT;
		}
	}

	// A stop can come while the controller is still active; disabling it
	// then can leave SCL held low.
	if (is_controller_active(bus)) {
		ERROR("controller active after xfer, recovering\n");
		InterruptsSpinLocker locker(bus->xfer_lock);
		bus->status &= ~STATUS_ACTIVE;
		locker.Unlock();
		init_master(bus);
	} else {
		// Disabled before the end is signalled, so that no late interrupt
		// mixes with the next transfer.
		InterruptsSpinLocker locker(bus->xfer_lock);
		disable_nowait(bus);
	}

	if (bus->msg_err != B_OK)
		return bus->msg_err;

	if (bus->cmd_err == 0 && (bus->status & STATUS_MASK) == 0)
		return B_OK;

	if (bus->cmd_err == ERR_TX_ABRT)
		return handle_tx_abort(bus, _arbitrationLost);

	if ((bus->status & STATUS_MASK) != 0)
		ERROR("transfer terminated early - interrupt latency too high?\n");

	return B_IO_ERROR;
}
// SPDX-SnippetEnd


//	#pragma mark -


static void
set_sim(i2c_bus_cookie cookie, i2c_bus sim)
{
	CALLED();
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;
	bus->sim = sim;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Runs one transfer: \a cmdBuffer is written first. For a read, the data
	is read after a restart; for a write, the data follows the command in
	the same message. With a stop operation the transfer ends with a stop.
	Linux i2c_dw_xfer() and the retries of i2c_transfer().
*/
static status_t
exec_command(i2c_bus_cookie cookie, i2c_op op, i2c_addr slaveAddress,
	const void* cmdBuffer, size_t cmdLength, void* dataBuffer,
	size_t dataLength)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;

	// I2C_AQ_NO_ZERO_LEN: the controller can not send an address alone.
	if (cmdLength == 0 && dataLength == 0)
		return B_NOT_SUPPORTED;
	// A transfer ends at STOP_DET or TX_ABRT: one without a stop would
	// only end at the timeout.
	if (!IS_STOP_OP(op))
		return B_NOT_SUPPORTED;
	// A block read needs room for the length byte and one more.
	if (IS_READ_OP(op) && IS_BLOCK_OP(op) && dataLength < 2)
		return B_BAD_VALUE;

	if (atomic_test_and_set(&bus->busy, 1, 0) != 0)
		return B_BUSY;

	bus->msgs_num = 0;
	if (cmdLength > 0) {
		bus->msgs[bus->msgs_num].buffer = (uint8*)cmdBuffer;
		bus->msgs[bus->msgs_num].length = cmdLength;
		bus->msgs[bus->msgs_num].capacity = cmdLength;
		bus->msgs[bus->msgs_num].read = false;
		bus->msgs[bus->msgs_num].receiveLength = false;
		bus->msgs[bus->msgs_num].restart = false;
		bus->msgs_num++;
	}
	if (dataLength > 0) {
		bool read = IS_READ_OP(op);
		bool receiveLength = read && IS_BLOCK_OP(op);
		bus->msgs[bus->msgs_num].buffer = (uint8*)dataBuffer;
		// i2c-core: a block read starts with a length of 1, the length
		// byte.
		bus->msgs[bus->msgs_num].length = receiveLength ? 1 : dataLength;
		bus->msgs[bus->msgs_num].capacity = dataLength;
		bus->msgs[bus->msgs_num].read = read;
		bus->msgs[bus->msgs_num].receiveLength = receiveLength;
		bus->msgs[bus->msgs_num].restart = read;
		bus->msgs_num++;
	}
	bus->stop_at_end = IS_STOP_OP(op);

	status_t status = B_OK;
	bigtime_t start = system_time();
	for (int32 attempt = 0; attempt <= kArbitrationRetries; attempt++) {
		bool arbitrationLost = false;
		status = xfer_one(bus, slaveAddress, &arbitrationLost);
		if (!arbitrationLost || system_time() - start > kTransferTimeout)
			break;

		// The block read changed its length; start it over.
		if (bus->msgs_num > 0 && bus->msgs[bus->msgs_num - 1].read
			&& IS_BLOCK_OP(op)) {
			bus->msgs[bus->msgs_num - 1].length = 1;
			bus->msgs[bus->msgs_num - 1].receiveLength = true;
		}
	}

	bus->busy = 0;
	return status;
}
// SPDX-SnippetEnd


static acpi_status
pch_i2c_scan_parse_callback(ACPI_RESOURCE *res, void *context)
{
	struct pch_i2c_crs* crs = (struct pch_i2c_crs*)context;

	TRACE("pch_i2c_scan_parse_callback: res type %x\n", res->Type);

	if (res->Type == ACPI_RESOURCE_TYPE_SERIAL_BUS) {
		TRACE("scan_parse_callback:     serial bus type %x\n", res->Data.CommonSerialBus.Type);
		if (res->Data.CommonSerialBus.Type == ACPI_RESOURCE_SERIAL_TYPE_I2C) {
			crs->i2c_addr = B_LENDIAN_TO_HOST_INT16(res->Data.I2cSerialBus.SlaveAddress);
			crs->bus_speed = res->Data.I2cSerialBus.ConnectionSpeed;
		}
	}

	return B_OK;
}


static status_t
acpi_GetInteger(acpi_handle acpiCookie,
	const char* path, int64* number)
{
	acpi_data buf;
	acpi_object_type object;
	buf.pointer = &object;
	buf.length = sizeof(acpi_object_type);

	// Assume that what we've been pointed at is an Integer object, or
	// a method that will return an Integer.
	status_t status = gACPI->evaluate_method(acpiCookie, path, NULL, &buf);
	if (status == B_OK) {
		if (object.object_type == ACPI_TYPE_INTEGER)
			*number = object.integer.integer;
		else
			status = B_BAD_VALUE;
	}
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Akakor
// SPDX-License-Identifier: MIT
/*!	Registers the I2C device that \a object describes, if it is one.

	A device that can not be registered is skipped, and the scan goes on with
	the next one: returning an error would stop the walk over the children of
	the bus, so that a single broken or unrelated child would hide all devices
	that come after it.
*/
// SPDX-SnippetEnd
acpi_status
pch_i2c_scan_bus_callback(acpi_handle object, uint32 nestingLevel,
	void *context, void** returnValue)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)context;
	TRACE("pch_i2c_scan_bus_callback %p\n", object);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	acpi_data buffer;
	buffer.pointer = NULL;
	buffer.length = ACPI_ALLOCATE_BUFFER;
	status_t status = gACPI->ns_handle_to_pathname(object, &buffer);
	if (status != B_OK) {
		ERROR("pch_i2c_scan_bus_callback ns_handle_to_pathname failed: %#"
			B_PRIx32 "\n", status);
		return B_OK;
	}
	MemoryDeleter pathDeleter(buffer.pointer);
	const char* path = (const char*)buffer.pointer;

	// skip absent devices
	int64 sta;
	status = acpi_GetInteger(object, "_STA", &sta);
	// SPDX-SnippetEnd
	if (status == B_OK && (sta & ACPI_STA_DEVICE_PRESENT) == 0)
		return B_OK;

	// Attach devices for I2C resources
	struct pch_i2c_crs crs = { .i2c_addr = UINT16_MAX };
	status = gACPI->walk_resources(object, (ACPI_STRING)"_CRS",
		pch_i2c_scan_parse_callback, &crs);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	if (status != B_OK) {
		TRACE("%s: no I2C resources (%#" B_PRIx32 "), skipping\n", path,
			status);
		return B_OK;
	}

	if (crs.i2c_addr == UINT16_MAX) {
		TRACE("%s: no I2C address in the device resources, skipping\n",
			path);
		return B_OK;
	}
	// SPDX-SnippetEnd

	TRACE("pch_i2c_scan_bus_callback deviceAddress %x speed %x irq 0x%x\n", crs.i2c_addr, crs.bus_speed, crs.irq);

	char* hid = NULL;
	char* cidList[8] = { NULL };
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	status = gACPI->get_device_info(path, &hid, (char**)&cidList, 8, NULL,
		NULL);
	if (status != B_OK) {
		ERROR("%s: get_device_info failed: %#" B_PRIx32 "\n", path, status);
		return B_OK;
	}
	// SPDX-SnippetEnd

	status = gI2c->register_device(bus->sim, crs.i2c_addr, hid, cidList,
		object);
	free(hid);
	for (int i = 0; cidList[i] != NULL; i++)
		free(cidList[i]);

	TRACE("pch_i2c_scan_bus_callback registered device: %s\n", strerror(status));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	if (status != B_OK) {
		ERROR("%s: registering the I2C device failed: %s\n", path,
			strerror(status));
	}

	return B_OK;
	// SPDX-SnippetEnd
}


static status_t
scan_bus(i2c_bus_cookie cookie)
{
	CALLED();
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;
	if (bus->scan_bus != NULL)
		return bus->scan_bus(bus);
	return B_OK;
}


static status_t
acquire_bus(i2c_bus_cookie cookie)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;
	return mutex_lock(&bus->lock);
}


static void
release_bus(i2c_bus_cookie cookie)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)cookie;
	mutex_unlock(&bus->lock);
}


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	i2c_acpi_find_bus_speed() and i2c_acpi_lookup_speed() in
	drivers/i2c/i2c-core-acpi.c (Linux 7.3): the whole namespace is walked,
	and a device counts when the ResourceSource of its I2cSerialBus names
	this controller.
*/
static const uint32 kAcpiMaxScanDepth = 32;
	// I2C_ACPI_MAX_SCAN_DEPTH

// i2c_acpi_force_400khz_device_ids and i2c_acpi_force_100khz_device_ids
static const char* const kForceFastSpeedIDs[] = { "MSSL1680" };
static const char* const kForceStandardSpeedIDs[] = {
	"DLL0945", "ELAN0678", "ELAN06FA", "ELAN1300"
};

struct speed_lookup {
	acpi_handle	adapter;
	uint32		minimumSpeed;
	uint32		forceSpeed;
};

struct speed_resource {
	acpi_handle	device;
	acpi_handle	adapter;
	uint32		speed;
	bool		found;
};


//!	i2c_acpi_fill_info(): the first I2cSerialBus of the device.
static acpi_status
pch_i2c_speed_resource_callback(ACPI_RESOURCE* res, void* context)
{
	speed_resource* resource = (speed_resource*)context;
	if (resource->found || res->Type != ACPI_RESOURCE_TYPE_SERIAL_BUS
		|| res->Data.CommonSerialBus.Type != ACPI_RESOURCE_SERIAL_TYPE_I2C) {
		return AE_OK;
	}

	resource->found = true;
	const char* source = res->Data.I2cSerialBus.ResourceSource.StringPtr;
	if (source == NULL
		|| gACPI->get_handle(resource->device, source, &resource->adapter)
			!= B_OK) {
		resource->adapter = NULL;
	}
	resource->speed = res->Data.I2cSerialBus.ConnectionSpeed;
	return AE_OK;
}


static bool
device_matches(const char* path, const char* const* ids, size_t count)
{
	char* hid = NULL;
	char* cidList[9] = { NULL };
	if (gACPI->get_device_info(path, &hid, cidList, 8, NULL, NULL) != B_OK)
		return false;

	bool match = false;
	for (size_t i = 0; i < count && !match; i++) {
		if (hid != NULL && strcmp(hid, ids[i]) == 0)
			match = true;
		for (int32 j = 0; cidList[j] != NULL && !match; j++) {
			if (strcmp(cidList[j], ids[i]) == 0)
				match = true;
		}
	}

	free(hid);
	for (int32 j = 0; cidList[j] != NULL; j++)
		free(cidList[j]);
	return match;
}


static acpi_status
pch_i2c_speed_callback(acpi_handle object, uint32 nestingLevel,
	void* context, void** returnValue)
{
	speed_lookup* lookup = (speed_lookup*)context;

	// acpi_dev_ready_for_enumeration(): present or functioning
	int64 sta;
	if (acpi_GetInteger(object, "_STA", &sta) == B_OK
		&& (sta & (ACPI_STA_DEVICE_PRESENT | ACPI_STA_DEVICE_FUNCTIONING))
			== 0) {
		return AE_OK;
	}

	speed_resource resource = {};
	resource.device = object;
	if (gACPI->walk_resources(object, (ACPI_STRING)"_CRS",
			pch_i2c_speed_resource_callback, &resource) != B_OK
		|| !resource.found || resource.adapter != lookup->adapter) {
		return AE_OK;
	}

	if (resource.speed <= lookup->minimumSpeed)
		lookup->minimumSpeed = resource.speed;

	char path[256];
	if (gACPI->get_name(object, ACPI_FULL_PATHNAME, path, sizeof(path))
			== B_OK) {
		if (device_matches(path, kForceFastSpeedIDs,
				B_COUNT_OF(kForceFastSpeedIDs))) {
			lookup->forceSpeed = kFastSpeed;
		}
		if (device_matches(path, kForceStandardSpeedIDs,
				B_COUNT_OF(kForceStandardSpeedIDs))) {
			lookup->forceSpeed = kStandardSpeed;
		}
	}
	return AE_OK;
}


/*!	i2c_dw_adjust_bus_speed() and i2c_dw_acpi_round_bus_speed(): the speed
	of the slowest device, rounded down to a standard speed; fast mode
	without one.
*/
static uint32
find_bus_speed(pch_i2c_sim_info* bus)
{
	if (bus->acpi_object == NULL)
		return kFastSpeed;

	acpi_handle root;
	if (gACPI->get_handle(NULL, "\\", &root) != B_OK)
		return kFastSpeed;

	speed_lookup lookup = { bus->acpi_object, UINT32_MAX, 0 };
	gACPI->walk_namespace(root, ACPI_TYPE_DEVICE, kAcpiMaxScanDepth,
		pch_i2c_speed_callback, NULL, &lookup, NULL);

	uint32 speed = lookup.minimumSpeed;
	if (lookup.forceSpeed != 0) {
		if (lookup.forceSpeed != speed) {
			ERROR("DSDT uses known not-working I2C bus speed %" B_PRIu32
				", forcing it to %" B_PRIu32 "\n", speed, lookup.forceSpeed);
		}
		speed = lookup.forceSpeed;
	}
	if (speed == UINT32_MAX || speed == 0)
		return kFastSpeed;

	static const uint32 kSupportedSpeeds[] = {
		kHighSpeed, kFastPlusSpeed, kFastSpeed, kStandardSpeed
	};
	for (size_t i = 0; i < B_COUNT_OF(kSupportedSpeeds); i++) {
		if (speed >= kSupportedSpeeds[i])
			return kSupportedSpeeds[i];
	}
	return kFastSpeed;
}


/*!	i2c_dw_acpi_params(): SSCN, FPCN, HSCN and FMCN give HCNT, LCNT and the
	SDA hold time of one speed.
*/
static void
read_acpi_params(pch_i2c_sim_info* bus, const char* method, uint16* hcnt,
	uint16* lcnt, uint32* sdaHold)
{
	if (bus->acpi == NULL)
		return;

	acpi_data buffer;
	buffer.pointer = NULL;
	buffer.length = ACPI_ALLOCATE_BUFFER;
	if (bus->acpi->evaluate_method(bus->acpi_cookie, method, NULL, &buffer)
			!= B_OK || buffer.pointer == NULL) {
		return;
	}
	MemoryDeleter deleter(buffer.pointer);

	acpi_object_type* object = (acpi_object_type*)buffer.pointer;
	if (object->object_type != ACPI_TYPE_PACKAGE
		|| object->package.count != 3) {
		return;
	}

	acpi_object_type* items = object->package.objects;
	for (int32 i = 0; i < 3; i++) {
		if (items[i].object_type != ACPI_TYPE_INTEGER)
			return;
	}
	*hcnt = (uint16)items[0].integer.integer;
	*lcnt = (uint16)items[1].integer.integer;
	*sdaHold = (uint32)items[2].integer.integer;
	TRACE_ALWAYS("%s: hcnt %" B_PRIu16 " lcnt %" B_PRIu16 " sda hold %"
		B_PRIu32 "\n", method, *hcnt, *lcnt, *sdaHold);
}


/*!	i2c_dw_scl_hcnt(): without a clock, the value in the register stays. */
static uint32
scl_hcnt(pch_i2c_sim_info* bus, uint32 reg, uint32 symbolNs, uint32 fallNs)
{
	if (bus->clock_khz == 0)
		return read32(bus->registers + reg);

	// IC_[FS]S_SCL_HCNT + 3 >= IC_CLK * (tHD;STA + tf)
	return ((uint64)bus->clock_khz * (symbolNs + fallNs) + 500000) / 1000000
		- 3;
}


/*!	i2c_dw_scl_lcnt() */
static uint32
scl_lcnt(pch_i2c_sim_info* bus, uint32 reg, uint32 lowNs, uint32 fallNs)
{
	if (bus->clock_khz == 0)
		return read32(bus->registers + reg);

	// IC_[FS]S_SCL_LCNT + 1 >= IC_CLK * (tLOW + tf)
	return ((uint64)bus->clock_khz * (lowNs + fallNs) + 500000) / 1000000
		- 1;
}


/*!	intel_lpss_init_dev(): takes the controller and its DMA out of reset
	and tells it its own address.
*/
static status_t
init_lpss(pch_i2c_sim_info* bus)
{
	bus->capabilities = read32(bus->registers + PCH_SUP_CAPABLITIES);
	uint32 type = (bus->capabilities >> PCH_SUP_CAPABLITIES_TYPE_SHIFT)
		& PCH_SUP_CAPABLITIES_TYPE_MASK;
	TRACE_ALWAYS("init_bus() capabilities 0x%" B_PRIx32 ", type %" B_PRIu32
		"\n", bus->capabilities, type);
	if (type != 0) {
		ERROR("init_bus() device type not supported\n");
		return B_ERROR;
	}

	write32(bus->registers + PCH_SUP_RESETS, 0);
	write32(bus->registers + PCH_SUP_RESETS,
		PCH_SUP_RESETS_FUNC | PCH_SUP_RESETS_IDMA);
	write32(bus->registers + PCH_SUP_REMAP_ADDR_LO, (uint32)bus->base_addr);
	write32(bus->registers + PCH_SUP_REMAP_ADDR_HI,
		(uint32)((uint64)bus->base_addr >> 32));
	return B_OK;
}


/*!	i2c_dw_fw_parse_and_configure(), i2c_dw_set_sda_hold(),
	i2c_dw_set_fifo_size(), i2c_dw_configure_master() and
	i2c_dw_set_timings_master(): every value that init_master() writes.
*/
static void
configure_master(pch_i2c_sim_info* bus)
{
	bus->bus_speed = find_bus_speed(bus);

	uint32 ssHold = 0, fpHold = 0, hsHold = 0, fsHold = 0;
	read_acpi_params(bus, "SSCN", &bus->ss_hcnt, &bus->ss_lcnt, &ssHold);
	read_acpi_params(bus, "FPCN", &bus->fp_hcnt, &bus->fp_lcnt, &fpHold);
	read_acpi_params(bus, "HSCN", &bus->hs_hcnt, &bus->hs_lcnt, &hsHold);
	read_acpi_params(bus, "FMCN", &bus->fs_hcnt, &bus->fs_lcnt, &fsHold);
	if (bus->acpi != NULL) {
		switch (bus->bus_speed) {
			case kStandardSpeed:
				bus->sda_hold_time = ssHold;
				break;
			case kFastPlusSpeed:
				bus->sda_hold_time = fpHold;
				break;
			case kHighSpeed:
				bus->sda_hold_time = hsHold;
				break;
			default:
				bus->sda_hold_time = fsHold;
				break;
		}
	}

	// dw_i2c_plat_probe(): the platform hold time
	if (bus->sda_hold_time == 0 && bus->sda_hold_ns != 0
		&& bus->clock_khz != 0) {
		bus->sda_hold_time = ((uint64)bus->clock_khz * bus->sda_hold_ns
			+ 500000) / 1000000;
	}

	uint32 version = read32(bus->registers + PCH_IC_COMP_VERSION);
	if (version >= PCH_IC_COMP_VERSION_MIN) {
		// keep the previous hold time if nothing set one
		if (bus->sda_hold_time == 0)
			bus->sda_hold_time = read32(bus->registers + PCH_IC_SDA_HOLD);
		// A non-zero RX hold avoids a lost arbitration when a device pulls
		// SDA low too soon after the falling edge of SCL.
		if ((bus->sda_hold_time & PCH_IC_SDA_HOLD_RX_MASK) == 0)
			bus->sda_hold_time |= 1 << PCH_IC_SDA_HOLD_RX_SHIFT;
	} else if (bus->sda_hold_time != 0) {
		ERROR("Hardware too old to adjust SDA hold time.\n");
		bus->sda_hold_time = 0;
	}

	uint32 param1 = read32(bus->registers + PCH_IC_COMP_PARAM1);
	bus->tx_fifo_depth = PCH_IC_COMP_PARAM1_TX(param1);
	bus->rx_fifo_depth = PCH_IC_COMP_PARAM1_RX(param1);

	bus->masterConfig = PCH_IC_CON_MASTER | PCH_IC_CON_SLAVE_DISABLE
		| PCH_IC_CON_RESTART_EN;
	switch (bus->bus_speed) {
		case kStandardSpeed:
			bus->masterConfig |= PCH_IC_CON_SPEED_STD;
			break;
		case kHighSpeed:
			bus->masterConfig |= PCH_IC_CON_SPEED_HIGH;
			break;
		default:
			bus->masterConfig |= PCH_IC_CON_SPEED_FAST;
			break;
	}

	uint32 sdaFall = bus->sda_fall_ns != 0 ? bus->sda_fall_ns : 300;
	uint32 sclFall = bus->scl_fall_ns != 0 ? bus->scl_fall_ns : 300;

	if (bus->ss_hcnt == 0 || bus->ss_lcnt == 0) {
		// tHD;STA = tHIGH = 4.0 us, tLOW = 4.7 us
		bus->ss_hcnt = scl_hcnt(bus, PCH_IC_SS_SCL_HCNT, 4000, sdaFall);
		bus->ss_lcnt = scl_lcnt(bus, PCH_IC_SS_SCL_LCNT, 4700, sclFall);
	}

	if (bus->bus_speed == kFastPlusSpeed) {
		if (bus->fp_hcnt != 0 && bus->fp_lcnt != 0) {
			bus->fs_hcnt = bus->fp_hcnt;
			bus->fs_lcnt = bus->fp_lcnt;
		} else {
			// tHIGH = 260 ns, tLOW = 500 ns
			bus->fs_hcnt = scl_hcnt(bus, PCH_IC_FS_SCL_HCNT, 260, sdaFall);
			bus->fs_lcnt = scl_lcnt(bus, PCH_IC_FS_SCL_LCNT, 500, sclFall);
		}
	}
	if (bus->fs_hcnt == 0 || bus->fs_lcnt == 0) {
		// tHD;STA = tHIGH = 0.6 us, tLOW = 1.3 us
		bus->fs_hcnt = scl_hcnt(bus, PCH_IC_FS_SCL_HCNT, 600, sdaFall);
		bus->fs_lcnt = scl_lcnt(bus, PCH_IC_FS_SCL_LCNT, 1300, sclFall);
	}

	if ((bus->masterConfig & PCH_IC_CON_SPEED_HIGH)
			== PCH_IC_CON_SPEED_HIGH) {
		if ((param1 & PCH_IC_COMP_PARAM1_SPEED_MODE_MASK)
				!= PCH_IC_COMP_PARAM1_SPEED_MODE_HIGH) {
			ERROR("High Speed not supported!\n");
			bus->bus_speed = kFastSpeed;
			bus->masterConfig &= ~PCH_IC_CON_SPEED_HIGH;
			bus->masterConfig |= PCH_IC_CON_SPEED_FAST;
			bus->hs_hcnt = 0;
			bus->hs_lcnt = 0;
		} else if (bus->hs_hcnt == 0 || bus->hs_lcnt == 0) {
			// a bus capacitance of 100 pF: tHIGH = 60 ns, tLOW = 160 ns
			bus->hs_hcnt = scl_hcnt(bus, PCH_IC_HS_SCL_HCNT, 60, sdaFall);
			bus->hs_lcnt = scl_lcnt(bus, PCH_IC_HS_SCL_LCNT, 160, sclFall);
		}
	}

	// i2c_dw_probe_master(): the bus clear feature the firmware set stays.
	if ((read32(bus->registers + PCH_IC_CON) & PCH_IC_CON_BUS_CLEAR_CTRL)
			!= 0) {
		bus->masterConfig |= PCH_IC_CON_BUS_CLEAR_CTRL;
	}
}


// SPDX-SnippetEnd


static status_t
init_bus(device_node* node, void** bus_cookie)
{
	CALLED();
	status_t status = B_OK;

	driver_module_info* driver;
	pch_i2c_sim_info* bus;
	device_node* parent = gDeviceManager->get_parent_node(node);
	gDeviceManager->get_driver(parent, &driver, (void**)&bus);
	gDeviceManager->put_node(parent);

	TRACE_ALWAYS("init_bus() addr 0x%" B_PRIxPHYSADDR " size 0x%" B_PRIx64
		" irq 0x%" B_PRIx32 "\n", bus->base_addr, bus->map_size, bus->irq);

	bus->wait_read.Init(bus, "pch_i2c bus");
	bus->wait_write.Init(bus, "pch_i2c bus");
	bus->wait_busy.Init(bus, "pch_i2c bus");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bus->wait_done.Init(bus, "pch_i2c transfer");
	B_INITIALIZE_SPINLOCK(&bus->xfer_lock);
	// SPDX-SnippetEnd
	mutex_init(&bus->lock, "pch_i2c");

	bus->registersArea = map_physical_memory("PCHI2C memory mapped registers",
		bus->base_addr, bus->map_size, B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
		(void **)&bus->registers);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (bus->registersArea < 0)
		return bus->registersArea;

	// The LPSS reset comes first: before it, the registers of a controller
	// that the firmware left in reset read 0.
	if (bus->clock_khz != 0 || bus->version >= PCH_SKYLAKE) {
		status = init_lpss(bus);
		if (status != B_OK) {
			delete_area(bus->registersArea);
			return status;
		}
	}
	// SPDX-SnippetEnd

	// init bus
	uint32 version = read32(bus->registers + PCH_IC_COMP_VERSION);
	TRACE_ALWAYS("version 0x%" B_PRIx32 "\n", version);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	configure_master(bus);
	init_master(bus);

	TRACE_ALWAYS("init_bus() %" B_PRIu32 " Hz, clock %" B_PRIu32 " kHz, ss "
		"%" B_PRIu16 "/%" B_PRIu16 ", fs %" B_PRIu16 "/%" B_PRIu16 ", sda hold"
		" 0x%08" B_PRIx32 ", fifo %" B_PRIu16 "/%" B_PRIu16 ", con 0x%" B_PRIx32
		"\n", bus->bus_speed, bus->clock_khz, bus->ss_hcnt, bus->ss_lcnt,
		bus->fs_hcnt, bus->fs_lcnt, bus->sda_hold_time, bus->tx_fifo_depth,
		bus->rx_fifo_depth, bus->masterConfig);
	// SPDX-SnippetEnd

	write32(bus->registers + PCH_IC_INTR_MASK, 0);
	read32(bus->registers + PCH_IC_CLR_INTR);

	status = install_io_interrupt_handler(bus->irq,
		(interrupt_handler)pch_i2c_interrupt_handler, bus, 0);
	if (status != B_OK) {
		ERROR("install interrupt handler failed\n");
		goto err;
	}

	*bus_cookie = bus;
	return status;

err:
	if (bus->registersArea >= 0)
		delete_area(bus->registersArea);
	return status;
}


static void
uninit_bus(void* bus_cookie)
{
	pch_i2c_sim_info* bus = (pch_i2c_sim_info*)bus_cookie;

	mutex_destroy(&bus->lock);
	remove_io_interrupt_handler(bus->irq,
		(interrupt_handler)pch_i2c_interrupt_handler, bus);
	if (bus->registersArea >= 0)
		delete_area(bus->registersArea);
}


//	#pragma mark -


module_dependency module_dependencies[] = {
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&gDeviceManager },
	{ B_ACPI_MODULE_NAME, (module_info**)&gACPI },
	{ I2C_FOR_CONTROLLER_MODULE_NAME, (module_info**)&gI2c },
	{}
};


static i2c_sim_interface sPchI2cDeviceModule = {
	{
		{
			PCH_I2C_SIM_MODULE_NAME,
			0,
			NULL
		},

		NULL,	// supports device
		NULL,	// register device
		init_bus,
		uninit_bus,
		NULL,	// register child devices
		NULL,	// rescan
		NULL, 	// device removed
	},

	set_sim,
	exec_command,
	scan_bus,
	acquire_bus,
	release_bus,
};


module_info* modules[] = {
	(module_info* )&gPchI2cAcpiDevice,
	(module_info* )&gPchI2cPciDevice,
	(module_info* )&sPchI2cDeviceModule,
	NULL
};
