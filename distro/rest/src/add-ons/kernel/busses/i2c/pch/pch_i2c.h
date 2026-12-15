/*
 * Copyright 2020, Jérôme Duval, jerome.duval@gmail.com.
 *
 * Distributed under the terms of the MIT License.
 */
#ifndef _PCH_I2C_H
#define _PCH_I2C_H


#include "pch_i2c_hardware.h"

extern "C" {
#	include "acpi.h"
}

#include <condition_variable.h>
#include <i2c.h>
#include <lock.h>


//#define TRACE_PCH_I2C
#ifdef TRACE_PCH_I2C
#	define TRACE(x...) dprintf("\33[33mpch_i2c_pci:\33[0m " x)
#else
#	define TRACE(x...) ;
#endif
#define TRACE_ALWAYS(x...)	dprintf("\33[33mpch_i2c_pci:\33[0m " x)
#define ERROR(x...)			dprintf("\33[33mpch_i2c_pci:\33[0m " x)
#define CALLED(x...)		TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


#define PCH_I2C_ACPI_DEVICE_MODULE_NAME "busses/i2c/pch_i2c/acpi/driver_v1"
#define PCH_I2C_PCI_DEVICE_MODULE_NAME "busses/i2c/pch_i2c/pci/driver_v1"
#define PCH_I2C_SIM_MODULE_NAME "busses/i2c/pch_i2c/device/v1"


#define write32(address, data) \
	(*((volatile uint32*)(address)) = (data))
#define read32(address) \
	(*((volatile uint32*)(address)))



extern device_manager_info* gDeviceManager;
extern i2c_for_controller_interface* gI2c;
extern acpi_module_info* gACPI;
extern driver_module_info gPchI2cAcpiDevice;
extern driver_module_info gPchI2cPciDevice;


acpi_status pch_i2c_scan_bus_callback(acpi_handle object, uint32 nestingLevel,
	void *context, void** returnValue);


enum pch_version {
	PCH_NONE,
	PCH_EMAG,
	PCH_HASWELL,
	PCH_ATOM,
	PCH_SKYLAKE,
	PCH_APL,
	PCH_CANNONLAKE,
	PCH_TIGERLAKE,
	PCH_GEMINILAKE
};


struct pch_i2c_crs {
	uint16	i2c_addr;
	uint32	irq;
    uint8	irq_triggering;
	uint8	irq_polarity;
	uint8	irq_shareable;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The ACPI ConnectionSpeed is in Hz (400000), not a uint8.
	uint32	bus_speed;
	// SPDX-SnippetEnd

	uint32	addr_bas;
	uint32	addr_len;
};


typedef enum {
	PCH_I2C_IRQ_LEGACY,
	PCH_I2C_IRQ_MSI,
	PCH_I2C_IRQ_MSI_X_SHARED
} pch_i2c_irq_type;


typedef struct {
	phys_addr_t base_addr;
	uint64 map_size;
	uint32 irq;
	i2c_bus sim;

	device_node* node;
	device_node* driver_node;

	pch_version version;

	area_id registersArea;
	addr_t registers;
	uint32 capabilities;

	uint16 ss_hcnt;
	uint16 ss_lcnt;
	uint16 fs_hcnt;
	uint16 fs_lcnt;
	uint16 hs_hcnt;
	uint16 hs_lcnt;
	uint32 sda_hold_time;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The hardware allows FIFOs of 2 to 256 entries.
	uint16 tx_fifo_depth;
	uint16 rx_fifo_depth;
	// SPDX-SnippetEnd

	uint32 masterConfig;

	// transfer
	int32	busy;
	ConditionVariable wait_read, wait_write, wait_busy;
	i2c_op	op;
	void*	buffer;
	size_t	length;
	uint32	flags;
	int32	error;

	mutex	lock;
	status_t (*scan_bus)(i2c_bus_cookie cookie);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The ACPI node of the controller, or NULL. Its SSCN, FMCN, FPCN and
	// HSCN methods and the speeds of its children set the timings.
	acpi_device_module_info* acpi;
	acpi_device acpi_cookie;
	// Its namespace handle: a child names its bus by this device.
	acpi_handle acpi_object;

	// Input clock of the controller in kHz, and the hold and fall times
	// of the platform, as Linux intel-lpss-pci.c has them. A clock of 0
	// keeps the timing registers as they are.
	uint32 clock_khz;
	uint32 sda_hold_ns;
	uint32 sda_fall_ns;
	uint32 scl_fall_ns;

	uint32 bus_speed;
	uint16 fp_hcnt;
	uint16 fp_lcnt;
	bool intr_mask_quirk;
		// Linux ACCESS_INTR_MASK (AMD): rewrite the mask to raise a
		// pending interrupt again.

	// Transfer state, as i2c-designware-master.c keeps it. The interrupt
	// handler moves the transfer on; the caller waits on wait_done.
	struct {
		uint8*	buffer;
		size_t	length;
		size_t	capacity;
		bool	read;
		bool	receiveLength;
			// an SMBus block read: the first byte is the length
		bool	restart;
	} msgs[2];
	uint32	msgs_num;
	uint32	msg_write_idx;
	uint32	msg_read_idx;
	uint8*	tx_buf;
	size_t	tx_buf_len;
	uint8*	rx_buf;
	size_t	rx_buf_len;
	uint32	rx_outstanding;
	uint32	status;
	uint32	cmd_err;
	status_t msg_err;
	uint32	abort_source;
	uint32	sw_mask;
	bool	stop_at_end;
	bool	done;
	spinlock xfer_lock;
	ConditionVariable wait_done;
	// SPDX-SnippetEnd
} pch_i2c_sim_info;


#endif // _PCH_I2C_H
