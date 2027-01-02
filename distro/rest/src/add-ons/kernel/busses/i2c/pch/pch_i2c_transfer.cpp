/*
 * Copyright 2026, R5 Operating System Contributors.
 * Distributed under the terms of the MIT License.
 * SPDX-License-Identifier: MIT
 */


//!	Transfers on a DesignWare I2C controller, driven by its interrupt.


#include "pch_i2c_r5.h"

#include <string.h>

#include <util/AutoLock.h>


static const bigtime_t kTransferTimeout = 1000000;
static const bigtime_t kBusIdlePoll = 1000;
static const bigtime_t kBusIdleTimeout = 20000;
static const bigtime_t kAbortPoll = 10;
static const bigtime_t kAbortTimeout = 100;
static const int32 kDisableTries = 101;
static const bigtime_t kDisablePoll = 25;
static const bigtime_t kMasterIdlePoll = 1100;
static const bigtime_t kMasterIdleTimeout = 20000;
static const int32 kArbitrationRetries = 3;
static const uint32 kMaxBlockLength = 32;
static const uint32 kDeviceGone = 0xffffffff;

static const uint32 kKeptPrivateRegisters[] = {
	PCH_SUP_ACTIVELTR_VALUE, PCH_SUP_IDLELTR_VALUE, PCH_SUP_CLOCK_GATE
};

// errors of a transfer
enum {
	TRANSFER_ABORTED	= 1 << 0,
	TRANSFER_IO_ERROR	= 1 << 1,
};


// Interrupt sources cleared through their own register.
struct clear_register {
	uint32	source;
	uint32	offset;
};

static const clear_register kClearRegisters[] = {
	{ PCH_IC_INTR_STAT_RX_UNDER, PCH_IC_CLR_RX_UNDER },
	{ PCH_IC_INTR_STAT_RX_OVER, PCH_IC_CLR_RX_OVER },
	{ PCH_IC_INTR_STAT_TX_OVER, PCH_IC_CLR_TX_OVER },
	{ PCH_IC_INTR_STAT_RD_REQ, PCH_IC_CLR_RD_REQ },
	{ PCH_IC_INTR_STAT_RX_DONE, PCH_IC_CLR_RX_DONE },
	{ PCH_IC_INTR_STAT_ACTIVITY, PCH_IC_CLR_ACTIVITY },
	{ PCH_IC_INTR_STAT_START_DET, PCH_IC_CLR_START_DET },
	{ PCH_IC_INTR_STAT_GEN_CALL, PCH_IC_CLR_GEN_CALL },
	{ PCH_IC_INTR_STAT_RESTART_DET, PCH_IC_CLR_RESTRART_DET },
};

// IC_TX_ABRT_SOURCE bits, by bit number.
static const char* const kAbortReasons[] = {
	"address not acknowledged",
	"first 10-bit address byte not acknowledged",
	"second 10-bit address byte not acknowledged",
	"data not acknowledged",
	"general call not acknowledged",
	"read after a general call",
	NULL,
	"start byte acknowledged",
	NULL,
	"start byte with restart disabled",
	"10-bit read with restart disabled",
	"master disabled",
	"lost arbitration",
	"slave: TX FIFO flushed by a read command",
	"slave: lost the bus while transmitting",
	"slave: read request while transmitting",
};


void
pch_i2c_controller_init(pch_i2c_controller* controller)
{
	B_INITIALIZE_SPINLOCK(&controller->lock);
	controller->completion.Init(controller, "pch_i2c transfer");
	controller->asleep = false;
	controller->active = false;
}


//!	Ten bit times of the bus, in microseconds.
static bigtime_t
ten_bit_times(const pch_i2c_controller* controller)
{
	uint32 speed = controller->busSpeed != 0 ? controller->busSpeed : 100000;
	return (10 * 1000000 + speed - 1) / speed;
}


/*!	Disables the controller. A master that holds the bus is aborted first,
	or the controller does not let go.
*/
void
pch_i2c_disable(pch_i2c_controller* controller)
{
	uint32 raw = pch_i2c_read(controller, PCH_IC_RAW_INTR_STAT);
	uint32 status = pch_i2c_read(controller, PCH_IC_STATUS);
	uint32 enable = pch_i2c_read(controller, PCH_IC_ENABLE);

	if ((raw & PCH_IC_INTR_STAT_MST_ON_HOLD) != 0
		|| (status & PCH_IC_STATUS_MASTER_HOLD) != 0) {
		if ((enable & PCH_IC_ENABLE_ENABLE) == 0) {
			pch_i2c_write(controller, PCH_IC_ENABLE, PCH_IC_ENABLE_ENABLE);
			snooze(ten_bit_times(controller));
		}
		pch_i2c_write(controller, PCH_IC_ENABLE,
			PCH_IC_ENABLE_ENABLE | PCH_IC_ENABLE_ABORT);

		bigtime_t waited = 0;
		while ((pch_i2c_read(controller, PCH_IC_ENABLE)
				& PCH_IC_ENABLE_ABORT) != 0) {
			if (waited >= kAbortTimeout) {
				PCH_I2C_LOG("abort did not finish\n");
				break;
			}
			snooze(kAbortPoll);
			waited += kAbortPoll;
		}
	}

	for (int32 i = 0; i < kDisableTries; i++) {
		pch_i2c_write(controller, PCH_IC_ENABLE, 0);
		if ((pch_i2c_read(controller, PCH_IC_ENABLE_STATUS)
				& PCH_IC_ENABLE_STATUS_ENABLED) == 0) {
			return;
		}
		snooze(kDisablePoll);
	}

	PCH_I2C_LOG("controller did not disable\n");
}


/*!	Writes the timings and the master configuration. Also the recovery
	after a transfer that timed out. The controller stays disabled.
*/
void
pch_i2c_setup(pch_i2c_controller* controller)
{
	pch_i2c_disable(controller);

	// Firmware can leave SMBus interrupts on, and nobody handles them.
	pch_i2c_write(controller, PCH_IC_SMBUS_INTR_MASK, 0);

	pch_i2c_write(controller, PCH_IC_SS_SCL_HCNT, controller->ssHigh);
	pch_i2c_write(controller, PCH_IC_SS_SCL_LCNT, controller->ssLow);
	pch_i2c_write(controller, PCH_IC_FS_SCL_HCNT, controller->fsHigh);
	pch_i2c_write(controller, PCH_IC_FS_SCL_LCNT, controller->fsLow);
	// The high-speed counts the firmware set stay when there are none.
	if (controller->hsHigh != 0 && controller->hsLow != 0) {
		pch_i2c_write(controller, PCH_IC_HS_SCL_HCNT, controller->hsHigh);
		pch_i2c_write(controller, PCH_IC_HS_SCL_LCNT, controller->hsLow);
	}
	if (controller->sdaHold != 0)
		pch_i2c_write(controller, PCH_IC_SDA_HOLD, controller->sdaHold);

	pch_i2c_write(controller, PCH_IC_TX_TL, controller->txDepth / 2);
	pch_i2c_write(controller, PCH_IC_RX_TL, 0);
	pch_i2c_write(controller, PCH_IC_CON, controller->masterConfig);
}


// #pragma mark - sleep


/*!	Takes an LPSS function out of its reset and tells it the address of its
	own registers.
*/
void
pch_i2c_lpss_start(pch_i2c_controller* controller)
{
	pch_i2c_write(controller, PCH_SUP_RESETS, 0);
	pch_i2c_write(controller, PCH_SUP_RESETS,
		PCH_SUP_RESETS_FUNC | PCH_SUP_RESETS_IDMA);

	if (controller->lpss) {
		pch_i2c_write(controller, PCH_SUP_REMAP_ADDR_LO,
			(uint32)controller->lpssBase);
		pch_i2c_write(controller, PCH_SUP_REMAP_ADDR_HI,
			(uint32)((uint64)controller->lpssBase >> 32));
	}
}


/*!	Stops the controller before the computer sleeps. The caller has seen to it
	that no transfer runs and none begins.
*/
void
pch_i2c_sleep(pch_i2c_controller* controller)
{
	pch_i2c_disable(controller);

	// Another device on the same interrupt can be awake longer, or wake
	// earlier: the handler does not look at registers that are off.
	InterruptsSpinLocker locker(controller->lock);
	controller->asleep = true;
	pch_i2c_write(controller, PCH_IC_INTR_MASK, 0);
	pch_i2c_read(controller, PCH_IC_CLR_INTR);
	if (controller->privateRegisters) {
		for (uint32 i = 0; i < B_COUNT_OF(kKeptPrivateRegisters); i++) {
			controller->privateValues[i]
				= pch_i2c_read(controller, kKeptPrivateRegisters[i]);
		}
		pch_i2c_write(controller, PCH_SUP_RESETS, 0);
	}
}


/*!	Sets the controller up as it was before pch_i2c_sleep(), from what
	pch_i2c_configure() chose: the registers can be empty after S3. Also right
	when the computer did not sleep after all.
*/
status_t
pch_i2c_wake(pch_i2c_controller* controller)
{
	// The reset first: the other registers do not answer before it.
	if (controller->privateRegisters) {
		pch_i2c_lpss_start(controller);
		for (uint32 i = 0; i < B_COUNT_OF(kKeptPrivateRegisters); i++) {
			pch_i2c_write(controller, kKeptPrivateRegisters[i],
				controller->privateValues[i]);
		}
	}

	uint32 version = pch_i2c_read(controller, PCH_IC_COMP_VERSION);
	if (version != controller->version) {
		PCH_I2C_LOG("the controller did not come back (version 0x%08" B_PRIx32
			", not 0x%08" B_PRIx32 ")\n", version, controller->version);
		return B_DEVICE_NOT_FOUND;
	}

	pch_i2c_setup(controller);
	pch_i2c_write(controller, PCH_IC_INTR_MASK, 0);
	pch_i2c_read(controller, PCH_IC_CLR_INTR);

	InterruptsSpinLocker locker(controller->lock);
	controller->asleep = false;
	return B_OK;
}


// #pragma mark - interrupt


/*!	Puts commands and data in the TX FIFO, as far as it and the RX FIFO
	have room. Called with the lock held.
*/
static void
fill_tx_fifo(pch_i2c_controller* controller)
{
	uint32 mask = PCH_IC_INTR_MASTER_MASK;

	for (; controller->writeIndex < controller->messageCount;
			controller->writeIndex++) {
		pch_i2c_message& message
			= controller->messages[controller->writeIndex];
		const bool lastMessage
			= controller->writeIndex == controller->messageCount - 1;

		uint32 space = controller->txDepth
			- pch_i2c_read(controller, PCH_IC_TXFLR);
		uint32 room = controller->rxDepth
			- pch_i2c_read(controller, PCH_IC_RXFLR);

		while (controller->writeOffset < message.length && space > 0
			&& room > 0) {
			uint32 command = 0;
			if (controller->writeOffset == 0 && controller->writeIndex > 0
				&& !message.noRestart
				&& (controller->masterConfig & PCH_IC_CON_RESTART_EN) != 0) {
				command |= PCH_IC_DATA_CMD_RESTART;
			}
			if (lastMessage && controller->writeOffset == message.length - 1
				&& !message.blockLength) {
				command |= PCH_IC_DATA_CMD_STOP;
			}

			if (message.read) {
				if (controller->outstanding >= controller->rxDepth)
					break;
				command |= PCH_IC_DATA_CMD_READ;
				controller->outstanding++;
				room--;
			} else
				command |= message.buffer[controller->writeOffset];

			pch_i2c_write(controller, PCH_IC_DATA_CMD, command);
			controller->writeOffset++;
			space--;
		}

		if (message.read && message.blockLength) {
			// Nothing more until the length byte is in.
			controller->writing = true;
			mask &= ~PCH_IC_INTR_STAT_TX_EMPTY;
			break;
		}
		if (controller->writeOffset < message.length) {
			controller->writing = true;
			break;
		}

		controller->writing = false;
		controller->writeOffset = 0;
	}

	if (controller->writeIndex >= controller->messageCount)
		mask &= ~PCH_IC_INTR_STAT_TX_EMPTY;
	if (controller->errors != 0)
		mask = 0;

	pch_i2c_write(controller, PCH_IC_INTR_MASK, mask);
	controller->mask = mask;
}


//!	Takes bytes out of the RX FIFO. Called with the lock held.
static void
drain_rx_fifo(pch_i2c_controller* controller)
{
	for (; controller->readIndex < controller->messageCount;
			controller->readIndex++) {
		pch_i2c_message& message
			= controller->messages[controller->readIndex];
		if (!message.read)
			continue;

		uint32 available = pch_i2c_read(controller, PCH_IC_RXFLR);
		while (controller->readOffset < message.length && available > 0) {
			uint8 byte = pch_i2c_read(controller, PCH_IC_DATA_CMD) & 0xff;
			available--;

			if (message.blockLength) {
				// The first byte of a block read is its length. A bad one
				// reads one more byte and stops.
				uint32 length = byte;
				if (length == 0 || length > kMaxBlockLength
					|| length + 1 > message.capacity) {
					PCH_I2C_LOG("block length %u not valid\n", byte);
					length = 1;
				}
				byte = length;
				message.length = length + 1;
				message.blockLength = false;

				uint32 mask = pch_i2c_read(controller, PCH_IC_INTR_MASK)
					| PCH_IC_INTR_STAT_TX_EMPTY;
				pch_i2c_write(controller, PCH_IC_INTR_MASK, mask);
				controller->mask = mask;
			}

			message.buffer[controller->readOffset++] = byte;
			if (controller->outstanding > 0)
				controller->outstanding--;
		}

		if (controller->readOffset < message.length) {
			controller->reading = true;
			return;
		}

		controller->reading = false;
		controller->readOffset = 0;
	}
}


static void
clear_interrupts(pch_i2c_controller* controller, uint32 status)
{
	for (size_t i = 0; i < B_COUNT_OF(kClearRegisters); i++) {
		if ((status & kClearRegisters[i].source) != 0)
			pch_i2c_read(controller, kClearRegisters[i].offset);
	}

	if ((status & PCH_IC_INTR_STAT_TX_ABRT) != 0) {
		// Reading CLR_TX_ABRT also clears the source register.
		controller->abortSource
			= pch_i2c_read(controller, PCH_IC_TX_ABRT_SOURCE);
		pch_i2c_read(controller, PCH_IC_CLR_TX_ABRT);
	}

	// A stop with answers still in the RX FIFO is cleared once they are
	// read.
	if ((status & PCH_IC_INTR_STAT_STOP_DET) != 0
		&& (controller->outstanding == 0
			|| (status & PCH_IC_INTR_STAT_RX_FULL) != 0)) {
		pch_i2c_read(controller, PCH_IC_CLR_STOP_DET);
	}
}


int32
pch_i2c_handle_interrupt(void* data)
{
	pch_i2c_controller* controller = (pch_i2c_controller*)data;
	SpinLocker locker(controller->lock);
	if (controller->asleep)
		return B_UNHANDLED_INTERRUPT;

	uint32 enable = pch_i2c_read(controller, PCH_IC_ENABLE);
	uint32 raw = pch_i2c_read(controller, PCH_IC_RAW_INTR_STAT);
	if (raw == kDeviceGone)
		return B_UNHANDLED_INTERRUPT;
	if ((enable & PCH_IC_ENABLE_ENABLE) == 0
		|| (raw & ~PCH_IC_INTR_STAT_ACTIVITY) == 0) {
		return B_UNHANDLED_INTERRUPT;
	}

	uint32 status = pch_i2c_read(controller, PCH_IC_INTR_STAT);
	clear_interrupts(controller, status);

	if (!controller->active) {
		// Firmware can leave the block running.
		pch_i2c_write(controller, PCH_IC_INTR_MASK, 0);
		return B_HANDLED_INTERRUPT;
	}

	if ((status & PCH_IC_INTR_STAT_TX_ABRT) != 0) {
		// The controller flushes both FIFOs on an abort.
		controller->errors |= TRANSFER_ABORTED;
		controller->reading = false;
		controller->writing = false;
		controller->outstanding = 0;
		pch_i2c_write(controller, PCH_IC_INTR_MASK, 0);
		controller->mask = 0;
	} else {
		if ((status & PCH_IC_INTR_STAT_RX_FULL) != 0)
			drain_rx_fifo(controller);
		if ((status & PCH_IC_INTR_STAT_TX_EMPTY) != 0)
			fill_tx_fifo(controller);
		if ((status & PCH_IC_INTR_STAT_STOP_DET) != 0
			&& (controller->reading || controller->writing)) {
			PCH_I2C_LOG("spurious stop\n");
			controller->outstanding = 0;
			controller->errors |= TRANSFER_IO_ERROR;
		}
	}

	if (((status & (PCH_IC_INTR_STAT_TX_ABRT | PCH_IC_INTR_STAT_STOP_DET))
				!= 0 || controller->errors != 0)
		&& controller->outstanding == 0) {
		controller->done = true;
		controller->completion.NotifyAll();
	} else if (controller->maskRetrigger) {
		// Raise an interrupt that is still pending again.
		uint32 mask = pch_i2c_read(controller, PCH_IC_INTR_MASK);
		pch_i2c_write(controller, PCH_IC_INTR_MASK, 0);
		pch_i2c_write(controller, PCH_IC_INTR_MASK, mask);
	}

	return B_HANDLED_INTERRUPT;
}


// #pragma mark - transfer


/*!	Splits a bus manager command into messages. A write sends the command
	and the data as one message; a read writes the command, then reads
	after a restart.
*/
static status_t
build_messages(pch_i2c_controller* controller, i2c_op op,
	const void* command, size_t commandLength, void* data, size_t dataLength)
{
	if (!IS_STOP_OP(op))
		return B_NOT_SUPPORTED;

	controller->messageCount = 0;
	if (commandLength > 0) {
		pch_i2c_message& message
			= controller->messages[controller->messageCount++];
		message.buffer = (uint8*)command;
		message.length = commandLength;
		message.capacity = commandLength;
		message.read = false;
		message.noRestart = false;
		message.blockLength = false;
	}

	if (dataLength > 0) {
		pch_i2c_message& message
			= controller->messages[controller->messageCount++];
		message.buffer = (uint8*)data;
		message.capacity = dataLength;
		message.read = IS_READ_OP(op);
		message.noRestart = !message.read && commandLength > 0;
		message.blockLength = message.read && IS_BLOCK_OP(op);
		message.length = message.blockLength ? 1 : dataLength;
	}

	// The controller cannot send an address alone.
	if (controller->messageCount == 0)
		return B_BAD_VALUE;
	// A block read needs room for the length byte and one more, which is
	// read even when the length is not valid.
	if (IS_READ_OP(op) && IS_BLOCK_OP(op) && dataLength < 2)
		return B_BAD_VALUE;
	return B_OK;
}


static status_t
abort_status(uint32 source)
{
	if ((source & PCH_IC_ABRT_NO_ANSWER_MASK) != 0) {
		PCH_I2C_DEBUG("no answer (abort source 0x%" B_PRIx32 ")\n", source);
		return B_DEVICE_NOT_FOUND;
	}

	for (size_t bit = 0; bit < B_COUNT_OF(kAbortReasons); bit++) {
		if ((source & (1U << bit)) != 0) {
			PCH_I2C_LOG("transfer aborted: %s\n", kAbortReasons[bit] != NULL
				? kAbortReasons[bit] : "unknown reason");
		}
	}

	if ((source & PCH_IC_ABRT_LOST_ARBITRATION) != 0)
		return B_WOULD_BLOCK;
	if ((source & PCH_IC_ABRT_GENERAL_CALL_READ) != 0)
		return B_BAD_VALUE;
	return B_IO_ERROR;
}


static status_t
run_transfer(pch_i2c_controller* controller, i2c_addr address)
{
	{
		InterruptsSpinLocker locker(controller->lock);
		controller->writeIndex = 0;
		controller->writeOffset = 0;
		controller->readIndex = 0;
		controller->readOffset = 0;
		controller->outstanding = 0;
		controller->writing = false;
		controller->reading = false;
		controller->errors = 0;
		controller->abortSource = 0;
		controller->done = false;
	}

	bigtime_t waited = 0;
	while ((pch_i2c_read(controller, PCH_IC_STATUS)
			& PCH_IC_STATUS_ACTIVITY) != 0) {
		if (waited >= kBusIdleTimeout) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A transfer left on hold keeps the activity bit set, and every
			// later transfer would give up here until a restart: end it
			// (abort, then disable) and look again. The idea is RenkuOS
			// b7f0b646e1 by Alan Shearer.
			PCH_I2C_LOG("bus stays busy (raw 0x%08" B_PRIx32 "), recovering\n",
				pch_i2c_read(controller, PCH_IC_RAW_INTR_STAT));
			pch_i2c_setup(controller);
			if ((pch_i2c_read(controller, PCH_IC_STATUS)
					& PCH_IC_STATUS_ACTIVITY) == 0) {
				break;
			}
			// SPDX-SnippetEnd
			PCH_I2C_LOG("bus stays busy\n");
			return B_BUSY;
		}
		snooze(kBusIdlePoll);
		waited += kBusIdlePoll;
	}

	pch_i2c_disable(controller);

	pch_i2c_write(controller, PCH_IC_CON,
		pch_i2c_read(controller, PCH_IC_CON) & ~PCH_IC_CON_10BIT_ADDR_MASTER);
	pch_i2c_write(controller, PCH_IC_TAR, address);

	// The controller can misbehave when interrupts are on while it is
	// enabled.
	pch_i2c_write(controller, PCH_IC_INTR_MASK, 0);

	ConditionVariableEntry entry;
	controller->completion.Add(&entry);

	{
		InterruptsSpinLocker locker(controller->lock);
		controller->active = true;
	}
	pch_i2c_write(controller, PCH_IC_ENABLE, PCH_IC_ENABLE_ENABLE);
	// Some Intel parts need this read, or the register sticks.
	pch_i2c_read(controller, PCH_IC_ENABLE_STATUS);
	pch_i2c_read(controller, PCH_IC_CLR_INTR);

	{
		InterruptsSpinLocker locker(controller->lock);
		controller->mask = PCH_IC_INTR_MASTER_MASK;
		pch_i2c_write(controller, PCH_IC_INTR_MASK, controller->mask);
	}

	entry.Wait(B_RELATIVE_TIMEOUT, kTransferTimeout);

	bool done;
	{
		InterruptsSpinLocker locker(controller->lock);
		done = controller->done;
		if (!done) {
			controller->active = false;
			pch_i2c_write(controller, PCH_IC_INTR_MASK, 0);
		}
	}

	if (!done) {
		PCH_I2C_LOG("controller timed out (address 0x%02x, raw 0x%08" B_PRIx32
			", status 0x%08" B_PRIx32 ")\n", address,
			pch_i2c_read(controller, PCH_IC_RAW_INTR_STAT),
			pch_i2c_read(controller, PCH_IC_STATUS));
		// No SCL GPIO for a bus recovery: set the controller up again.
		pch_i2c_setup(controller);
		return B_TIMED_OUT;
	}

	// About one transfer in 500 still shows master activity at the stop;
	// disabling then holds SCL low.
	uint32 status = pch_i2c_read(controller, PCH_IC_STATUS);
	waited = 0;
	while ((status & PCH_IC_STATUS_MASTER_ACTIVITY) != 0
		&& waited < kMasterIdleTimeout) {
		snooze(kMasterIdlePoll);
		waited += kMasterIdlePoll;
		status = pch_i2c_read(controller, PCH_IC_STATUS);
	}

	{
		InterruptsSpinLocker locker(controller->lock);
		controller->active = false;
	}

	if ((status & PCH_IC_STATUS_MASTER_ACTIVITY) != 0) {
		PCH_I2C_LOG("master stays active after the transfer\n");
		pch_i2c_setup(controller);
	} else
		pch_i2c_write(controller, PCH_IC_ENABLE, 0);

	if ((controller->errors & TRANSFER_IO_ERROR) != 0)
		return B_IO_ERROR;
	if ((controller->errors & TRANSFER_ABORTED) != 0)
		return abort_status(controller->abortSource);
	if (controller->writing || controller->reading) {
		PCH_I2C_LOG("transfer ended early\n");
		return B_IO_ERROR;
	}
	return B_OK;
}


status_t
pch_i2c_transfer(pch_i2c_controller* controller, i2c_op op, i2c_addr address,
	const void* command, size_t commandLength, void* data, size_t dataLength)
{
	// It did not come back from a sleep. Nobody would hear its interrupts.
	if (controller->asleep)
		return B_IO_ERROR;

	status_t status;
	for (int32 attempt = 0;; attempt++) {
		status = build_messages(controller, op, command, commandLength, data,
			dataLength);
		if (status != B_OK)
			return status;

		status = run_transfer(controller, address);
		if (status != B_WOULD_BLOCK || attempt >= kArbitrationRetries)
			break;
	}
	return status;
}
