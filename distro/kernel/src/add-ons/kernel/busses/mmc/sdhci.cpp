/*
 * Copyright 2018-2025 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		B Krishnan Iyer, krishnaniyer97@gmail.com
 *		Adrien Destugues, pulkomandy@pulkomandy.tk
 *		Ron Ben Aroya, sed4906birdie@gmail.com
 */


#include <algorithm>
#include <new>
#include <stdio.h>
#include <string.h>

#include <bus/PCI.h>
#include <ACPI.h>
#include "acpi.h"

#include <KernelExport.h>

#include "IOSchedulerSimple.h"
#include "mmc.h"
#include "sdhci.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Off: it writes lines for every command and every interrupt (#3730).
//#define TRACE_SDHCI
// SPDX-SnippetEnd
#ifdef TRACE_SDHCI
#	define TRACE(x...) dprintf("\33[33msdhci:\33[0m " x)
#else
#	define TRACE(x...) ;
#endif
#define TRACE_ALWAYS(x...)	dprintf("\33[33msdhci:\33[0m " x)
#define ERROR(x...)			dprintf("\33[33msdhci:\33[0m " x)
#define CALLED(x...)		TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


#define SDHCI_DEVICE_MODULE_NAME "busses/mmc/sdhci/driver_v1"


device_manager_info* gDeviceManager;
device_module_info* gMMCBusController;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// How long to wait for a card. Without a limit, a card that is taken out or is
// broken keeps its caller waiting forever.
static const bigtime_t kCommandTimeout = 10000000;
static const bigtime_t kEraseTimeout = 300000000;
	// erasing a large card takes long
// SPDX-SnippetEnd


static int32
sdhci_generic_interrupt(void* data)
{
	SdhciBus* bus = (SdhciBus*)data;
	return bus->HandleInterrupt();
}


SdhciBus::SdhciBus(struct registers* registers, uint8_t irq, bool poll)
	:
	fRegisters(registers),
	fIrq(irq),
	fCardType(CARD_TYPE_UNKNOWN)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fCommandResult = 0;
	fScanSemaphore = -1;
	fWorkerThread = -1;
	fCardGone = false;
	B_INITIALIZE_SPINLOCK(&fResultLock);
	// SPDX-SnippetEnd
	if (irq == 0 || irq == 0xff) {
		ERROR("IRQ not assigned\n");
		fStatus = B_BAD_DATA;
		return;
	}

	fInterruptNotifier.Init(this, "SDHCI interrupts");

	DisableInterrupts();

	fStatus = install_io_interrupt_handler(fIrq,
		sdhci_generic_interrupt, this, 0);

	if (fStatus != B_OK) {
		ERROR("can't install interrupt handler\n");
		return;
	}

	// First of all, we have to make sure we are in a sane state. The easiest
	// way is to reset everything.
	Reset();

	TRACE("Controller spec version: %d, vendor version: %#02x\n",
		fRegisters->host_controller_version.specVersion,
		fRegisters->host_controller_version.vendorVersion);

	TRACE("Capabilities: %s%s%s%s%s%s%s%s%s%s%s%s%s%s\n"
		"    Clock multiplier: %" PRIx8 "\n"
		"    Retuning modes: %" PRIx8 "\n"
		"    Retuning timer count: %" PRIx8 "\n"
		"    Slot type: %" PRIx8 "\n"
		"    Supported voltages: %" PRIx8 "\n"
		"    Max block length: %" PRIx8 "\n"
		"    Base clock frequency: %" PRId8 " MHz\n"
		"    Timeout clock: %" PRId8 " kHz\n",
		fRegisters->capabilities.UseTuningForSDR50() ? "SDR50 needs retuning, " : "",
		fRegisters->capabilities.TypeDSupport() ? "Type-D, " : "",
		fRegisters->capabilities.TypeCSupport() ? "Type-C, " : "",
		fRegisters->capabilities.TypeASupport() ? "Type-A, " : "",
		fRegisters->capabilities.DDR50Support() ? "DDR50, " : "",
		fRegisters->capabilities.SDR104Support() ? "SDR104, " : "",
		fRegisters->capabilities.SDR50Support() ? "SDR50, " : "",
		fRegisters->capabilities.AsynchronousInterrupts() ? "Asynchronous interrupts, " : "",
		fRegisters->capabilities.SystemBus64Bits() ? "64-bit system bus, " : "",
		fRegisters->capabilities.SuspendResume() ? "Suspend/Resume, " : "",
		fRegisters->capabilities.SimpleDMA() ? "Simple DMA, " : "",
		fRegisters->capabilities.HighSpeed() ? "High speed, " : "",
		fRegisters->capabilities.AdvancedDMA() ? "Advanced DMA, " : "",
		fRegisters->capabilities.Embedded8Bit() ? "8-bit Embedded mode, " : "",
		fRegisters->capabilities.ClockMultiplier(),
		fRegisters->capabilities.RetuningModes(),
		fRegisters->capabilities.RetuningTimerCount(),
		fRegisters->capabilities.SlotType(),
		fRegisters->capabilities.SupportedVoltages(),
		fRegisters->capabilities.MaxBlockLength(),
		fRegisters->capabilities.BaseClockFrequency(),
		fRegisters->capabilities.TimeoutClockFrequency());
	TRACE("Initial host control: %x\n", fRegisters->host_control.Bits());
	TRACE("Initial host control 2: %x\n", fRegisters->host_control_2.Bits());

	if (fRegisters->host_controller_version.specVersion > 3) {
		fRegisters->host_control_2.DisableVersion4();
		TRACE("Host control 2 after disabling v4 DMA mode: %x\n", fRegisters->host_control_2.Bits());
	}

	// Turn on the power supply to the card, if there is a card inserted
	if (PowerOn()) {
		// Then we configure the clock to the frequency needed for
		// initialization
		SetClock(400, false);
	}

	fRegisters->timeout_control.SetDivider(fRegisters->capabilities.TimeoutClockFrequency(), 500);

	// Finally, configure some useful interrupts
	EnableInterrupts(SDHCI_INT_CMD_CMP | SDHCI_INT_CARD_REM
		| SDHCI_INT_TRANS_CMP | SDHCI_INT_DATA_TIMEOUT | SDHCI_INT_COMMAND_TIMEOUT);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The other errors too: a command or a transfer that fails with one of
	// these may never get its "complete" interrupt.
	EnableInterrupts(SDHCI_INT_CMD_ERROR_MASK | SDHCI_INT_DATA_ERROR_MASK);
	// SPDX-SnippetEnd

	// We want to see the other bits in the status register, but not have an
	// interrupt trigger on them (we get a "command complete" interrupt on
	// errors already)
	fRegisters->interrupt_status_enable |= SDHCI_INT_ERROR_MASK | SDHCI_INT_NORMAL_MASK;

	if (poll) {
		// Spawn a polling thread, as the interrupts won't currently work on ACPI.
		fWorkerThread = spawn_kernel_thread(_WorkerThread, "SD bus poller",
			B_NORMAL_PRIORITY, this);
		resume_thread(fWorkerThread);
	}
}


SdhciBus::~SdhciBus()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The poller uses the registers: it has to be gone before them.
	fStatus = B_SHUTTING_DOWN;
	if (fWorkerThread >= 0)
		wait_for_thread(fWorkerThread, NULL);
	// SPDX-SnippetEnd

	TerminateBus();

	if (fIrq != 0)
		remove_io_interrupt_handler(fIrq, sdhci_generic_interrupt, this);

	area_id regs_area = area_for(fRegisters);
	delete_area(regs_area);
}


void
SdhciBus::EnableInterrupts(uint32_t mask)
{
	fRegisters->interrupt_status_enable |= mask;
	fRegisters->interrupt_signal_enable |= mask;
}


void
SdhciBus::DisableInterrupts()
{
	fRegisters->interrupt_status_enable = 0;
	fRegisters->interrupt_signal_enable = 0;
}


// #pragma mark -
/*
PartA2, SD Host Controller Simplified Specification, Version 4.20
§3.7.1.1 The sequence to issue an SD Command
*/
status_t
SdhciBus::ExecuteCommand(uint8_t command, uint32_t argument, uint32_t* response)
{
	TRACE("ExecuteCommand(%d, %x)\n", command, argument);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Once a card is gone everything fails until the scan starts again, also
	// when the next card is in already: what waited was for the old one.
	if (fCardGone) {
		if (command != GO_IDLE_STATE
			|| !fRegisters->present_state.IsCardInserted()) {
			return B_DEV_NO_MEDIA;
		}
		fCardGone = false;
	}
	// SPDX-SnippetEnd

	// First of all clear the result
	fCommandResult = 0;

	// Check if it's possible to send a command right now.
	// It is not possible to send a command as long as the command line is busy.
	// The spec says we should wait, but we can't do that on kernel side, since
	// it leaves no chance for the upper layers to handle the problem. So we
	// just say we're busy and the caller can retry later.
	// Note that this should normally never happen: the command line is busy
	// only during command execution, and we don't leave this function with a
	// command running.
	if (fRegisters->present_state.CommandInhibit()) {
		TRACE_ALWAYS("Command execution impossible, command inhibit\n");
		return B_BUSY;
	}
	if (fRegisters->present_state.DataInhibit()) {
		TRACE_ALWAYS("Command execution unwise, data inhibit\n");
		return B_BUSY;
	}

	// Get ready to accet interrupts that will occur during the command
	ConditionVariableEntry waiter;
	fInterruptNotifier.Add(&waiter);

	uint32_t replyType;
	uint16 transferMode = 0;

	switch (command) {
		// Basic reply types
		case GO_IDLE_STATE:
			replyType = Command::kNoReplyType;
			break;
		case SD_APP_CMD:
		case SD_ERASE_WR_BLK_START:
		case SD_ERASE_WR_BLK_END:
			replyType = Command::kR1Type;
			break;
		case SELECT_DESELECT_CARD:
		case SD_ERASE:
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case SD_STOP_TRANSMISSION:
		// SPDX-SnippetEnd
			replyType = Command::kR1bType;
			break;
		case ALL_SEND_CID:
		case SEND_CSD:
			replyType = Command::kR2Type;
			break;
		case MMC_SEND_OP_COND:
		case SD_SEND_OP_COND: // SD Application command
			replyType = Command::kR3Type;
			break;

		// Commands defined with different reply types in SD and MMC specifications
		case SD_SET_BUS_WIDTH: // SD application command. Also MMC_SWITCH, which is not.
			if (fCardType == CARD_TYPE_MMC)
				replyType = Command::kR1bType;
			else
				replyType = Command::kR1Type;
			break;
		case SD_SEND_RELATIVE_ADDR: // also MMC_SET_RELATIVE_ADDR
			if (fCardType == CARD_TYPE_MMC)
				replyType = Command::kR1Type;
			else
				replyType = Command::kR6Type;
			break;
		case SD_SEND_IF_COND: // also MMC_SEND_EXT_CSD
			if (fCardType == CARD_TYPE_MMC)
				replyType = Command::kR1Type;
			else
				replyType = Command::kR7Type;
			break;

		// Commands with data transfer replies, also set transferMode
		case SD_READ_SINGLE_BLOCK:
			transferMode = TransferMode::kRead | TransferMode::kDmaEnable;
			replyType = Command::kR1Type | Command::kDataPresent;
			break;
		case SD_READ_MULTIPLE_BLOCKS:
			transferMode = TransferMode::kRead | TransferMode::kMulti
				| TransferMode::kAutoCmd12Enable | TransferMode::kBlockCountEnable
				| TransferMode::kDmaEnable;
			replyType = Command::kR1Type | Command::kDataPresent;
			break;
		case SD_WRITE_SINGLE_BLOCK:
			transferMode = TransferMode::kWrite | TransferMode::kDmaEnable;
			replyType = Command::kR1Type | Command::kDataPresent;
			break;
		case SD_WRITE_MULTIPLE_BLOCKS:
			transferMode = TransferMode::kWrite | TransferMode::kMulti
				| TransferMode::kAutoCmd12Enable | TransferMode::kBlockCountEnable
				| TransferMode::kDmaEnable;
			replyType = Command::kR1Type | Command::kDataPresent;
			break;
		default:
			ERROR("Unknown command %x\n", command);
			return B_BAD_DATA;
	}

	// Check if DATA line is available (if needed)
	if ((replyType & Command::k32BitResponseCheckBusy) != 0
		&& command != SD_STOP_TRANSMISSION && command != SD_IO_ABORT) {
		if (fRegisters->present_state.DataInhibit()) {
			ERROR("Execution aborted, data inhibit\n");
			return B_BUSY;
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A controller that is still busy with the last command gets a reset. If
	// that does not help, this command fails; it is no reason to stop the
	// computer (#3385).
	if (fRegisters->present_state.CommandInhibit()) {
		ERROR("Command line busy before command %d\n", command);
		fRegisters->software_reset.ResetCommandLine();
		if (fRegisters->present_state.CommandInhibit())
			return B_BUSY;
	}
	// SPDX-SnippetEnd

	fRegisters->argument = argument;

	if ((replyType == Command::kR1bType)
		|| (replyType == (Command::kR1Type | Command::kDataPresent)))
		fRegisters->transfer_mode = transferMode;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Erasing may take longer than the controller waits for a card, so that
	// limit is off for an erase (the thread has a limit of its own).
	if (command == SD_ERASE)
		fRegisters->interrupt_status_enable &= ~SDHCI_INT_DATA_TIMEOUT;
	else
		EnableInterrupts(SDHCI_INT_DATA_TIMEOUT);

	if (command == SD_STOP_TRANSMISSION) {
		fRegisters->command.SendCommand(command,
			replyType | Command::kAbortCommand);
	} else
		fRegisters->command.SendCommand(command, replyType);
	// SPDX-SnippetEnd

	// Wait for command response to be available ("command complete" interrupt)
	TRACE("Wait for command complete...");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Not for a "transfer complete": that can be a late one of the last command.
	status_t status = _WaitForResult(waiter, SDHCI_INT_CMD_MASK,
		kCommandTimeout);
	if (status != B_OK) {
		ERROR("No answer to command %d: %s, status %" B_PRIx32 "\n", command,
			strerror(status), (uint32)fRegisters->interrupt_status);
		fRegisters->software_reset.ResetCommandAndDataLines();
		return status;
	}
	// SPDX-SnippetEnd

	TRACE("Command response available\n");

	if (fCommandResult & SDHCI_INT_ERROR) {
		// TODO is it a good idea to clear interrupts here from outside the interrupt handler?
		fRegisters->interrupt_status = fCommandResult;
		if (fCommandResult & SDHCI_INT_COMMAND_TIMEOUT) {
			ERROR("Command execution timed out\n");
			// At this point, the "command inhibit" bit is not set yet, it will be set only after
			// another command is sent while the controller is in the timeout state.
			// But resetting the controller state pre-emptively will allow to send another command.
			//
			// Clear the data line at the same time if it is busy
			fRegisters->software_reset.ResetCommandAndDataLines();
			return B_TIMED_OUT;
		}
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// After any error the lines have to be reset before the next command.
		fRegisters->software_reset.ResetCommandAndDataLines();
		// SPDX-SnippetEnd
		if (fCommandResult & SDHCI_INT_COMMAND_CRC) {
			ERROR("CRC error\n");
			return B_BAD_VALUE;
		}
		ERROR("Command execution failed %x\n", fCommandResult);
		// TODO look at errors in interrupt_status register for more details
		// and return a more appropriate error code
		return B_ERROR;
	}

	if (fRegisters->present_state.CommandInhibit()) {
		TRACE("Command execution failed, card stalled\n");
		// Clear the stall
		fRegisters->software_reset.ResetCommandLine();
		return B_ERROR;
	}

	switch (replyType & Command::kReplySizeMask) {
		case Command::k32BitResponse:
			*response = fRegisters->response[0];
			break;
		case Command::k128BitResponse:
			response[0] = fRegisters->response[0];
			response[1] = fRegisters->response[1];
			response[2] = fRegisters->response[2];
			response[3] = fRegisters->response[3];
			break;

		default:
			// No response
			break;
	}

	if ((replyType == Command::kR1bType)
			&& (fCommandResult & SDHCI_INT_TRANSFER_MASK) == 0) {
		// R1b commands may use the data line so we must wait for the
		// "transfer complete" interrupt here.
		TRACE("Waiting for data line...\n");
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The entry is still added to the notifier here. Adding it twice
		// damages the list of waiters.
		const bigtime_t end = system_time()
			+ (command == SD_ERASE ? kEraseTimeout : kCommandTimeout);
		while ((fCommandResult & SDHCI_INT_TRANSFER_MASK) == 0) {
			if (fCardGone || system_time() > end) {
				ERROR("Card stays busy after command %d\n", command);
				fRegisters->software_reset.ResetCommandAndDataLines();
				return fCardGone ? B_DEV_NO_MEDIA : B_TIMED_OUT;
			}
			status = waiter.Wait(B_RELATIVE_TIMEOUT, 100000);
			fInterruptNotifier.Add(&waiter);
			// A controller may not send the interrupt for this. The line has
			// been free for long enough then that none comes any more: a late
			// one would end the next transfer too early.
			if (status == B_TIMED_OUT
				&& (fCommandResult & SDHCI_INT_TRANSFER_MASK) == 0
				&& !fRegisters->present_state.DataInhibit()) {
				break;
			}
		}
		// SPDX-SnippetEnd
		TRACE("Dataline is released.\n");
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (replyType == Command::kR1bType
		&& (fCommandResult & SDHCI_INT_DATA_ERROR_MASK) != 0
		&& (fCommandResult & SDHCI_INT_TRANS_CMP) == 0) {
		ERROR("Command %d failed, status %" B_PRIx32 "\n", command,
			fCommandResult);
		fRegisters->software_reset.ResetCommandAndDataLines();
		return B_IO_ERROR;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	TRACE("Command execution %d complete\n", command);
	// SPDX-SnippetEnd
	return B_OK;
}


status_t
SdhciBus::InitCheck()
{
	return fStatus;
}


void
SdhciBus::Reset()
{
	if (!fRegisters->software_reset.ResetAll())
		ERROR("SdhciBus::Reset: SoftwareReset timeout\n");
}


void
SdhciBus::SetClock(int kilohertz, bool allowAuto)
{
	if (allowAuto && (fRegisters->host_controller_version.specVersion > 2)) {
		TRACE("Ignoring set_clock, controller support presets\n");
		fRegisters->host_control_2.EnablePresetValues();
		TRACE("Host control 2 after enabling preset mode: %x\n", fRegisters->host_control_2.Bits());
		return;
	}

	int base_clock = fRegisters->capabilities.BaseClockFrequency();
	// Try to get as close to 400kHz as possible, but not faster
	int divider = base_clock * 1000 / kilohertz;

	if (fRegisters->host_controller_version.specVersion <= 1) {
		// Old controller only support power of two dividers up to 256,
		// round to next power of two up to 256
		if (divider > 256)
			divider = 256;

		divider--;
		divider |= divider >> 1;
		divider |= divider >> 2;
		divider |= divider >> 4;
		divider++;
	}

	divider = fRegisters->clock_control.SetDivider(divider);

	// Log the value after possible rounding by SetDivider (only even values
	// are allowed).
	TRACE("SDCLK frequency: requested %dkHz, effective %dMHz / %d = %dkHz\n", kilohertz,
		base_clock, divider, base_clock * 1000 / divider);

	// We have set the divider, now we can enable the internal clock.
	fRegisters->clock_control.EnableInternal();

	// wait until internal clock is stabilized
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!_WaitForClock())
		return;
	// SPDX-SnippetEnd

	fRegisters->clock_control.EnablePLL();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!_WaitForClock())
		return;
	// SPDX-SnippetEnd

	// Finally, route the clock to the SD card
	fRegisters->clock_control.EnableSD();
}


status_t
SdhciBus::DoIO(uint8_t command, IOOperation* operation, bool offsetAsSectors)
{
	static const uint32 kBlockSize = 512;
	off_t offset = operation->Offset();
	generic_size_t length = operation->Length();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	TRACE("%s %" B_PRIuGENADDR " bytes at %" B_PRIdOFF "\n",
		operation->IsWrite() ? "Write" : "Read", length, offset);
	// SPDX-SnippetEnd

	// Check that the IO scheduler did its job in following our DMA restrictions
	// We can start a read only at a sector boundary
	ASSERT(offset % kBlockSize == 0);
	// We can only read complete sectors
	ASSERT(length % kBlockSize == 0);

	const generic_io_vec* vecs = operation->Vecs();
	generic_size_t vecOffset = 0;

	status_t result = B_OK;

	while (length > 0) {
		size_t toCopy = std::min((generic_size_t)length,
			vecs->length - vecOffset);

		// If the current vec is empty, we can move to the next
		if (toCopy == 0) {
			vecs++;
			vecOffset = 0;
			continue;
		}

		// Follow steps from SD Host Controller Simplified Specification Version 4.20
		// section 3.7.2.2.

		// With SDMA we can only transfer multiples of 1 sector
		ASSERT(toCopy % kBlockSize == 0);

		// Step 1: set system address
		fRegisters->system_address = vecs->base + vecOffset;
		// TODO detect if the host controller supports "advanced DMA", in that case, use the ADMA
		// registers:
		// fRegisters->adma_system_address = fDmaMemory;

		// Step 2: Set block size
		// For simplicity we use a transfer size equal to the sector size. We could
		// go up to 2K here if the length to read in each individual vec is a
		// multiple of 2K, but we have no easy way to know this (we would need to
		// iterate through the IOOperation vecs and check the size of each of them).
		// We could also do smaller transfers, but it is not possible to start a
		// transfer anywhere else than the start of a sector, so it's a lot simpler
		// to always work in complete sectors. We set the B_DMA_ALIGNMENT device
		// node property accordingly, making sure that we don't get asked to do
		// transfers that are not aligned with sectors.
		//
		// Additionnally, set SDMA buffer boundary aligment to 512K. This is the
		// largest possible size. We also set the B_DMA_BOUNDARY property on the
		// published device node, so that the DMA resource manager knows that it
		// must respect this boundary. As a result, we will never be asked to
		// do a transfer that crosses this boundary, and we don't need to handle
		// the DMA boundary interrupt (the transfer will be split in two at an
		// upper layer).
		fRegisters->block_size.ConfigureTransfer(kBlockSize,
			BlockSize::kDmaBoundary512K);

		// Step 3: set block count
		fRegisters->block_count = toCopy / kBlockSize;

		// Steps done in ExecuteCommand:
		// Steps 4, 5 and 6: set argument register, transfer_mode and command register
		// Step 7, 8, 9: wait for command complete interrupt, clear interrupt, read response
		ConditionVariableEntry waiter;
		fInterruptNotifier.Add(&waiter);

		uint32_t response;
		result = ExecuteCommand(command,
			offset / (offsetAsSectors ? kBlockSize : 1), &response);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (result != B_OK) {
			if (result != B_BUSY)
				_StopTransfer();
			break;
		}
		// SPDX-SnippetEnd

		// Step 10: Wait for DMA transfer to complete
		// In theory we could go on and send other commands as long as they
		// don't need the DAT lines, but it's overcomplicating things.
		TRACE("Wait for transfer complete...");
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		result = _WaitForResult(waiter, SDHCI_INT_TRANSFER_MASK,
			kCommandTimeout);
		const uint32 errors = fCommandResult & SDHCI_INT_DATA_ERROR_MASK;
		// A timeout together with "transfer complete" is no error.
		if (result == B_OK && errors != 0
			&& (errors != SDHCI_INT_DATA_TIMEOUT
				|| (fCommandResult & SDHCI_INT_TRANS_CMP) == 0)) {
			result = errors == SDHCI_INT_DATA_TIMEOUT ? B_TIMED_OUT : B_IO_ERROR;
		}
		if (result != B_OK) {
			ERROR("Transfer failed: %s, status %" B_PRIx32 "\n",
				strerror(result), fCommandResult);
			_StopTransfer();
			return result;
		}
		// SPDX-SnippetEnd

		TRACE("transfer complete OK.\n");

		length -= toCopy;
		vecOffset += toCopy;
		offset += toCopy;
	}

	return result;
}


void
SdhciBus::SetScanSemaphore(sem_id sem)
{
	fScanSemaphore = sem;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// We can now enable the card insertion interrupt for next time a card
	// is inserted. Before the scan starts: its commands set the same register.
	EnableInterrupts(SDHCI_INT_CARD_INS);

	// If there is already a card in, start a scan immediately
	if (fRegisters->present_state.IsCardInserted())
		release_sem(fScanSemaphore);
	// SPDX-SnippetEnd
}


void
SdhciBus::SetBusWidth(int width)
{
	uint8_t widthBits;
	switch(width) {
		case 1:
			widthBits = HostControl::kDataTransfer1Bit;
			break;
		case 4:
			widthBits = HostControl::kDataTransfer4Bit;
			break;
		case 8:
			widthBits = HostControl::kDataTransfer8Bit;
			break;
		default:
			panic("Incorrect bitwidth value");
			return;
	}
	fRegisters->host_control.SetDataTransferWidth(widthBits);
}


void
SdhciBus::SetCardType(card_type type)
{
	fCardType = type;
}


bool
SdhciBus::PowerOn()
{
	if (!fRegisters->present_state.IsCardInserted()) {
		TRACE("Card not inserted, not powering on for now\n");
		return false;
	}

	uint8_t supportedVoltages = fRegisters->capabilities.SupportedVoltages();
	if ((supportedVoltages & Capabilities::k3v3) != 0)
		fRegisters->power_control.SetVoltage(PowerControl::k3v3);
	else if ((supportedVoltages & Capabilities::k3v0) != 0)
		fRegisters->power_control.SetVoltage(PowerControl::k3v0);
	else if ((supportedVoltages & Capabilities::k1v8) != 0)
		fRegisters->power_control.SetVoltage(PowerControl::k1v8);
	else {
		fRegisters->power_control.PowerOff();
		ERROR("No voltage is supported\n");
		return false;
	}

	return true;
}


void
SdhciBus::PowerOff()
{
	fRegisters->power_control.PowerOff();
}


void
SdhciBus::TerminateBus()
{
	CALLED();

	DisableInterrupts();
	fRegisters->clock_control.DisableSD();
	PowerOff();
	/*
	// Debugging.
	uint8_t powerBits = fRegisters->power_control.Bits();
	uint16_t clockBits = fRegisters->clock_control.Bits();
	if ((powerBits & 0x1) != 0 || (clockBits & (1 << 2)) != 0) {
		ERROR("TerminateBus: Not killed. "
			"(power=%#x, clock=%#x)\n", powerBits, clockBits);
	} else {
		TRACE("TerminateBus: killed. (power=%#x, "
			"clock=%#x)\n", powerBits, clockBits);
	}
	*/
}


void
SdhciBus::RecoverError()
{
	fRegisters->interrupt_signal_enable &= ~(SDHCI_INT_CMD_CMP
		| SDHCI_INT_TRANS_CMP | SDHCI_INT_CARD_INS | SDHCI_INT_CARD_REM);

	if (fRegisters->interrupt_status & 7)
		fRegisters->software_reset.ResetCommandLine();

	uint32_t error_status = fRegisters->interrupt_status;
	fRegisters->interrupt_status = error_status & SDHCI_INT_ERROR_MASK;
}


int32
SdhciBus::HandleInterrupt()
{
#if 0
	// We could use the slot register to quickly see for which slot the
	// interrupt is. But since we have an interrupt handler call for each slot
	// anyway, it's just as simple to let each of them scan its own interrupt
	// status register.
	if ( !(fRegisters->slot_interrupt_status & (1 << fSlot)) ) {
		TRACE("interrupt not for me.\n");
		return B_UNHANDLED_INTERRUPT;
	}
#endif
	
	uint32_t intmask = fRegisters->interrupt_status;

	// Shortcut: exit early if there is no interrupt or if the register is
	// clearly invalid.
	if ((intmask == 0) || (intmask == 0xffffffff)) {
		return B_UNHANDLED_INTERRUPT;
	}

	TRACE("interrupt function called %x\n", intmask);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Cleared before the slot is looked at: a change after that look gives an
	// interrupt of its own.
	fRegisters->interrupt_status
		= intmask & (SDHCI_INT_CARD_REM | SDHCI_INT_CARD_INS);
	// SPDX-SnippetEnd

	// handling card presence interrupts
	if ((intmask & SDHCI_INT_CARD_REM) != 0) {
		// We can get spurious interrupts as the card is inserted or removed,
		// so check the actual state before acting
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!fRegisters->present_state.IsCardInserted()) {
			fRegisters->power_control.PowerOff();
			// Who waits for the card stops waiting, and the scan takes the
			// disk of this card away.
			fCardGone = true;
			fInterruptNotifier.NotifyAll();
			release_sem_etc(fScanSemaphore, 1, B_DO_NOT_RESCHEDULE);
		} else
			TRACE("Card removed interrupt, but card is inserted\n");
		// SPDX-SnippetEnd

		TRACE("Card removal interrupt handled\n");
	}

	if ((intmask & SDHCI_INT_CARD_INS) != 0) {
		// We can get spurious interrupts as the card is inserted or removed,
		// so check the actual state before acting
		if (fRegisters->present_state.IsCardInserted()) {
			if (PowerOn())
				SetClock(400, false);
			release_sem_etc(fScanSemaphore, 1, B_DO_NOT_RESCHEDULE);
		} else
			TRACE("Card insertion interrupt, but card is removed\n");

		TRACE("Card presence interrupt handled\n");
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// handling command and transfer interrupts
	_HandleResult();
	// SPDX-SnippetEnd

	// handling bus power interrupt
	if (intmask & SDHCI_INT_BUS_POWER) {
		fRegisters->interrupt_status = SDHCI_INT_BUS_POWER;
		TRACE("card is consuming too much power\n");
	}

	// Check that all interrupts have been cleared (we check all the ones we
	// enabled, so that should always be the case)
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Clear what is left, or a line goes to the log for every interrupt. What
	// is handled above may have come in again and is for the next round.
	intmask = fRegisters->interrupt_status & ~(SDHCI_INT_CMD_MASK
		| SDHCI_INT_TRANSFER_MASK | SDHCI_INT_CARD_INS | SDHCI_INT_CARD_REM
		| SDHCI_INT_BUS_POWER | SDHCI_INT_ERROR);
	if (intmask != 0) {
		TRACE("Remaining interrupts at end of handler: %x\n", intmask);
		fRegisters->interrupt_status = intmask;
	}
	// SPDX-SnippetEnd

	return B_HANDLED_INTERRUPT;
}


status_t
SdhciBus::_WorkerThread(void* cookie) {
	SdhciBus* bus = (SdhciBus*)cookie;
	while (bus->fStatus != B_SHUTTING_DOWN) {
		uint32_t intmask = bus->fRegisters->interrupt_status;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (intmask != 0 && intmask != 0xffffffff)
			bus->_HandleResult();
		// SPDX-SnippetEnd
		snooze(100);
	}
	TRACE("poller thread terminating");
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Keeps the result of a command or transfer and wakes who waits for it. The
	interrupt handler and the poller both call this, so reading, clearing and
	keeping it is one step: an old "transfer complete" that is kept late would
	end the next transfer while it still runs.
*/
void
SdhciBus::_HandleResult()
{
	cpu_status state = disable_interrupts();
	acquire_spinlock(&fResultLock);

	const uint32 status = fRegisters->interrupt_status;
	const uint32 handled = status
		& (SDHCI_INT_CMD_MASK | SDHCI_INT_TRANSFER_MASK);
	if (handled != 0) {
		// Cleared first: the thread may send the next command as soon as it
		// sees the result, and that one's status must stay.
		fRegisters->interrupt_status = handled;
		fCommandResult |= status & (handled | SDHCI_INT_ERROR);
	}

	release_spinlock(&fResultLock);
	restore_interrupts(state);

	if (handled != 0)
		fInterruptNotifier.NotifyAll();
}


/*!	After a transfer that failed: the controller lets go of the lines, and the
	card is told to stop. Without that it may wait for data, and refuse every
	transfer that comes next.
*/
void
SdhciBus::_StopTransfer()
{
	if (!fRegisters->software_reset.ResetCommandAndDataLines())
		ERROR("The controller does not stop the transfer\n");

	uint32_t response;
	if (!fCardGone)
		ExecuteCommand(SD_STOP_TRANSMISSION, 0, &response);
			// fails when the card had stopped already, which is fine
}


/*!	Waits until the interrupt handler has seen one of the bits in \a mask.
	The \a waiter has to be added to fInterruptNotifier before the command is
	sent, and it is still added when this returns.
*/
status_t
SdhciBus::_WaitForResult(ConditionVariableEntry& waiter, uint32 mask,
	bigtime_t timeout)
{
	const bigtime_t end = system_time() + timeout;
	while ((fCommandResult & mask) == 0) {
		if (fCardGone)
			return B_DEV_NO_MEDIA;
		if (system_time() > end)
			return B_TIMED_OUT;

		waiter.Wait(B_RELATIVE_TIMEOUT, 1000000);
		fInterruptNotifier.Add(&waiter);
	}
	return B_OK;
}


/*!	Waits until the internal clock runs. The interrupt handler calls this too,
	so it may not sleep.
*/
bool
SdhciBus::_WaitForClock()
{
	for (int32 i = 0; i < 15000; i++) {
		if (fRegisters->clock_control.InternalStable())
			return true;
		spin(10);
	}
	ERROR("The clock does not start\n");
	return false;
}
// SPDX-SnippetEnd


// #pragma mark -


void
uninit_bus(void* bus_cookie)
{
	SdhciBus* bus = (SdhciBus*)bus_cookie;
	delete bus;

	// FIXME do we need to put() the PCI module here?
}


void
bus_removed(void* bus_cookie)
{
	return;
}


static status_t
register_child_devices(void* cookie)
{
	CALLED();
	SdhciDevice* context = (SdhciDevice*)cookie;
	status_t status = B_OK;
	const char* bus;
	device_node* parent = gDeviceManager->get_parent_node(context->fNode);
	status = gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false);
	if (status != B_OK) {
		TRACE("Could not find required attribute device/bus\n");
		return status;
	}

	if (strcmp(bus, "pci") == 0)
		status = register_child_devices_pci(cookie);
	else if (strcmp(bus, "acpi") == 0)
		status = register_child_devices_acpi(cookie);
	else
		status = B_BAD_VALUE;

	return status;
}


static status_t
init_device(device_node* node, void** device_cookie)
{
	CALLED();

	SdhciDevice* context = new(std::nothrow)SdhciDevice;
	if (context == NULL)
		return B_NO_MEMORY;
	context->fNode = node;
	*device_cookie = context;

	status_t status = B_OK;
	const char* bus;
	device_node* parent = gDeviceManager->get_parent_node(node);
	status = gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false);
	if (status != B_OK) {
		TRACE("Could not find required attribute device/bus\n");
		return status;
	}

	if (strcmp(bus, "pci") == 0)
		return init_device_pci(node, context);

	return B_OK;
}


static void
uninit_device(void* device_cookie)
{
	SdhciDevice* context = (SdhciDevice*)device_cookie;
	device_node* parent = gDeviceManager->get_parent_node(context->fNode);

	const char* bus;
	if (gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false) != B_OK) {
		TRACE("Could not find required attribute device/bus\n");
	}

	if (strcmp(bus, "pci") == 0)
		uninit_device_pci(context, parent);

	gDeviceManager->put_node(parent);

	delete context;
}


static status_t
register_device(device_node* parent)
{
	device_attr attrs[] = {
		{B_DEVICE_PRETTY_NAME, B_STRING_TYPE, {.string = "SD Host Controller"}},
		{}
	};

	return gDeviceManager->register_node(parent, SDHCI_DEVICE_MODULE_NAME,
		attrs, NULL, NULL);
}


static float
supports_device(device_node* parent)
{
	const char* bus;

	// make sure parent is either an ACPI or PCI SDHCI device node
	if (gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false)
		!= B_OK) {
		TRACE("Could not find required attribute device/bus\n");
		return -1;
	}

	if (strcmp(bus, "pci") == 0)
		return supports_device_pci(parent);
	else if (strcmp(bus, "acpi") == 0)
		return supports_device_acpi(parent);

	return 0.0f;
}


module_dependency module_dependencies[] = {
	{ MMC_BUS_MODULE_NAME, (module_info**)&gMMCBusController},
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&gDeviceManager },
	{}
};

status_t
set_clock(void* controller, uint32_t kilohertz)
{
	SdhciBus* bus = (SdhciBus*)controller;

	bus->SetClock(kilohertz, true);
	return B_OK;
}


status_t
execute_command(void* controller, uint8_t command, uint32_t argument,
	uint32_t* response)
{
	SdhciBus* bus = (SdhciBus*)controller;
	return bus->ExecuteCommand(command, argument, response);
}


status_t
do_io(void* controller, uint8_t command, IOOperation* operation,
	bool offsetAsSectors)
{
	SdhciBus* bus = (SdhciBus*)controller;
	return bus->DoIO(command, operation, offsetAsSectors);
}


void
set_scan_semaphore(void* controller, sem_id sem)
{
	SdhciBus* bus = (SdhciBus*)controller;
	return bus->SetScanSemaphore(sem);
}


void
set_bus_width(void* controller, int width)
{
	SdhciBus* bus = (SdhciBus*)controller;
	return bus->SetBusWidth(width);
}


void
set_card_type(void* controller, card_type type)
{
	SdhciBus* bus = (SdhciBus*)controller;
	bus->SetCardType(type);
}


void
terminate_bus(void* controller)
{
	SdhciBus* bus = (SdhciBus*)controller;
	bus->TerminateBus();
}


// Root device that binds to the ACPI or PCI bus. It will register an mmc_bus_interface
// node for each SD slot in the device.
static driver_module_info sSDHCIDevice = {
	{
		SDHCI_DEVICE_MODULE_NAME,
		0,
		NULL
	},
	supports_device,
	register_device,
	init_device,
	uninit_device,
	register_child_devices,
	NULL,	// rescan
	NULL,	// device removed
};


module_info* modules[] = {
	(module_info* )&sSDHCIDevice,
	(module_info* )&gSDHCIPCIDeviceModule,
	(module_info* )&gSDHCIACPIDeviceModule,
	NULL
};
