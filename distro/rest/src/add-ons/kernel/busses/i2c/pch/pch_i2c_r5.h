/*
 * Copyright 2026, R5 Operating System Contributors.
 * Distributed under the terms of the MIT License.
 * SPDX-License-Identifier: MIT
 */
#ifndef _PCH_I2C_R5_H
#define _PCH_I2C_R5_H


//!	The R5 part of the DesignWare I2C controller driver: power-up, timings,
//	bus speed and an interrupt-driven transfer engine.


#include <ACPI.h>
#include <KernelExport.h>
#include <bus/PCI.h>
#include <condition_variable.h>
#include <i2c.h>

#include "pch_i2c_hardware.h"


// DesignWare I2C register bits that pch_i2c_hardware.h does not name.
#define PCH_IC_CON_BUS_CLEAR			(1 << 11)
#define PCH_IC_ENABLE_ENABLE			(1 << 0)
#define PCH_IC_ENABLE_ABORT				(1 << 1)
#define PCH_IC_STATUS_MASTER_ACTIVITY	(1 << 5)
#define PCH_IC_STATUS_MASTER_HOLD		(1 << 7)
#define PCH_IC_INTR_STAT_RESTART_DET	(1 << 12)
#define PCH_IC_ENABLE_STATUS_ENABLED	(1 << 0)
#define PCH_IC_SMBUS_INTR_MASK			0xcc
#define PCH_IC_COMP_PARAM1_SPEED(x)		(((x) >> 2) & 0x3)
#define PCH_IC_COMP_PARAM1_SPEED_HIGH	3
#define PCH_IC_SDA_HOLD_RX_SHIFT		16
#define PCH_IC_SDA_HOLD_RX_MASK			(0xffU << PCH_IC_SDA_HOLD_RX_SHIFT)
#define PCH_IC_INTR_MASTER_MASK \
	(PCH_IC_INTR_STAT_RX_FULL | PCH_IC_INTR_STAT_TX_ABRT \
		| PCH_IC_INTR_STAT_STOP_DET | PCH_IC_INTR_STAT_TX_EMPTY)

// IC_TX_ABRT_SOURCE: the bits that mean nobody answered, and lost
// arbitration and a read after a general call.
#define PCH_IC_ABRT_NO_ANSWER_MASK		0x1f
#define PCH_IC_ABRT_GENERAL_CALL_READ	(1 << 5)
#define PCH_IC_ABRT_LOST_ARBITRATION	(1 << 12)



#define PCH_I2C_LOG(x...)	dprintf("\33[33mpch_i2c:\33[0m " x)
//#define TRACE_PCH_I2C_R5
#ifdef TRACE_PCH_I2C_R5
#	define PCH_I2C_DEBUG(x...)	PCH_I2C_LOG(x)
#else
#	define PCH_I2C_DEBUG(x...)	;
#endif


extern acpi_module_info* gACPI;


// Input clock and pad times of one LPSS controller family.
struct pch_i2c_clock_info {
	uint32	clockHz;		// 0: unknown, keep the counts the firmware set
	uint16	sdaHoldNs;		// 0: none
	uint16	sdaFallNs;
	uint16	sclFallNs;
};


// One part of a transfer: a write or a read of some bytes.
struct pch_i2c_message {
	uint8*	buffer;
	size_t	length;			// bytes to move; grows for a block read
	size_t	capacity;		// size of buffer
	bool	read;
	bool	noRestart;		// a write that goes on from the one before
	bool	blockLength;	// a block read whose length byte has not come
};


#define PCH_I2C_MAX_MESSAGES	2


struct pch_i2c_controller {
	// Filled in by the PCI or ACPI attach code before init_bus.
	addr_t				registers;
	acpi_handle			acpiHandle;		// the controller's ACPI device, or NULL
	pch_i2c_clock_info	clock;
	bool				lpss;			// Intel LPSS function found on PCI
	phys_addr_t			lpssBase;		// BAR0, for the remap registers
	bool				maskRetrigger;	// AMD: rewrite the mask to re-raise
	bool				privateRegisters;	// it has the LPSS reset and remap

	// Chosen by pch_i2c_configure().
	uint32				version;
	uint32				busSpeed;		// Hz
	uint32				ssHigh;
	uint32				ssLow;
	uint32				fsHigh;
	uint32				fsLow;
	uint32				hsHigh;
	uint32				hsLow;
	uint32				sdaHold;
	uint32				masterConfig;

	// Private registers of an LPSS function, kept during a sleep: the latency
	// that it tolerates, and its clock gate.
	uint32				privateValues[3];
	uint32				txDepth;
	uint32				rxDepth;

	// The running transfer. The interrupt handler owns it while active.
	spinlock			lock;
	ConditionVariable	completion;
	bool				asleep;			// the handler leaves the registers alone
	bool				active;
	bool				done;
	pch_i2c_message		messages[PCH_I2C_MAX_MESSAGES];
	uint32				messageCount;
	uint32				writeIndex;
	size_t				writeOffset;
	uint32				readIndex;
	size_t				readOffset;
	uint32				outstanding;	// read commands not yet answered
	bool				writing;		// a message is half commanded
	bool				reading;		// a message is half read
	uint32				errors;
	uint32				abortSource;
	uint32				mask;
};


static inline uint32
pch_i2c_read(const pch_i2c_controller* controller, uint32 offset)
{
	return *(volatile uint32*)(controller->registers + offset);
}


static inline void
pch_i2c_write(const pch_i2c_controller* controller, uint32 offset,
	uint32 value)
{
	*(volatile uint32*)(controller->registers + offset) = value;
}


// pch_i2c_lpss.cpp
bool		pch_i2c_lpss_clock(uint16 deviceID, pch_i2c_clock_info* clock);
acpi_handle	pch_i2c_pci_companion(const pci_info* info);
void		pch_i2c_pci_power_up(pci_device_module_info* pci,
				pci_device* device, acpi_handle companion);
void		pch_i2c_pci_enable_mwi(pci_device_module_info* pci,
				pci_device* device);
bool		pch_i2c_acpi_retriggers_mask(const char* hid);

// pch_i2c_timing.cpp
void		pch_i2c_configure(pch_i2c_controller* controller);

// pch_i2c_transfer.cpp
void		pch_i2c_controller_init(pch_i2c_controller* controller);
void		pch_i2c_disable(pch_i2c_controller* controller);
void		pch_i2c_setup(pch_i2c_controller* controller);
void		pch_i2c_lpss_start(pch_i2c_controller* controller);
void		pch_i2c_sleep(pch_i2c_controller* controller);
status_t	pch_i2c_wake(pch_i2c_controller* controller);
int32		pch_i2c_handle_interrupt(void* data);
status_t	pch_i2c_transfer(pch_i2c_controller* controller, i2c_op op,
				i2c_addr address, const void* command, size_t commandLength,
				void* data, size_t dataLength);


#endif	// _PCH_I2C_R5_H
