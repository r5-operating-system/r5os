/*
 * Copyright 2011-2021, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 *		Jian Chiang <j.jian.chiang@gmail.com>
 *		Jérôme Duval <jerome.duval@gmail.com>
 *		Akshay Jaggi <akshay1994.leo@gmail.com>
 *		Michael Lotz <mmlr@mlotz.ch>
 *		Alexander von Gluck <kallisti5@unixzen.com>
 */


#include <stdio.h>

#include <bus/PCI.h>
#include <USB3.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <usb/USB_massbulk.h>
#include <usb/USB_video.h>
// SPDX-SnippetEnd
#include <KernelExport.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ACPI.h>
#include <r5_sleep.h>
#include <r5_sleep_power.h>
// SPDX-SnippetEnd

#include <ByteOrder.h>
#include <util/AutoLock.h>

#include "xhci.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Michael Spanier
// SPDX-License-Identifier: MIT
#include "xhci_isochronous.h"
// SPDX-SnippetEnd


#define CALLED(x...)	TRACE_MODULE("CALLED %s\n", __PRETTY_FUNCTION__)


#define USB_MODULE_NAME	"xhci"

device_manager_info* gDeviceManager;
static usb_for_controller_interface* gUSB;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Most commands take far less than a millisecond. After this one is taken back.
static const bigtime_t kCommandTimeout = 800000;
// How long the controller may take to stop an endpoint, to give it the new start
// of its ring, or to take back a command. After that it is stopped. The same as
// in Linux (XHCI_CMD_DEFAULT_TIMEOUT, xhci.h).
static const bigtime_t kControllerTimeout = 5000000;
static const bigtime_t kCommandPollInterval = 50000;
static const bigtime_t kAbortPollInterval = 10000;
// An endpoint that does not stop at once gets 0.1 s for that. Some controllers
// say for a few ms after a doorbell that it is stopped, and start it after that
// (Linux: xhci_handle_cmd_stop_ep()).
static const int32 kEndpointTries = 10;
static const bigtime_t kEndpointTryInterval = 10000;
// When the controller is slow with its refusals, the tries end after this time,
// but not before the second refusal. With every answer just before
// kControllerTimeout that is four commands, or 20 s. A pipe waits longer than
// that (Pipe::kCloseTimeout).
static const bigtime_t kEndpointTriesTime = 2000000;
// SPDX-SnippetEnd


#define XHCI_PCI_DEVICE_MODULE_NAME "busses/usb/xhci/pci/driver_v1"
#define XHCI_PCI_USB_BUS_MODULE_NAME "busses/usb/xhci/device_v1"


typedef struct {
	XHCI* xhci;
	pci_device_module_info* pci;
	pci_device* device;

	pci_info pciinfo;

	device_node* node;
	device_node* driver_node;
} xhci_pci_sim_info;


//	#pragma mark -


static status_t
init_bus(device_node* node, void** bus_cookie)
{
	CALLED();

	driver_module_info* driver;
	xhci_pci_sim_info* bus;
	device_node* parent = gDeviceManager->get_parent_node(node);
	gDeviceManager->get_driver(parent, &driver, (void**)&bus);
	gDeviceManager->put_node(parent);

	Stack* stack;
	if (gUSB->get_stack((void**)&stack) != B_OK)
		return B_ERROR;

	XHCI* xhci = new(std::nothrow) XHCI(&bus->pciinfo, bus->pci, bus->device, stack, node);
	if (xhci == NULL)
		return B_NO_MEMORY;

	if (xhci->InitCheck() < B_OK) {
		TRACE_MODULE_ERROR("bus failed init check\n");
		delete xhci;
		return B_ERROR;
	}

	if (xhci->Start() != B_OK) {
		delete xhci;
		return B_ERROR;
	}

	*bus_cookie = xhci;

	return B_OK;
}


static void
uninit_bus(void* bus_cookie)
{
	CALLED();
	XHCI* xhci = (XHCI*)bus_cookie;
	delete xhci;
}


static status_t
register_child_devices(void* cookie)
{
	CALLED();
	xhci_pci_sim_info* bus = (xhci_pci_sim_info*)cookie;
	device_node* node = bus->driver_node;

	char prettyName[25];
	sprintf(prettyName, "XHCI Controller %" B_PRIu16, 0);

	device_attr attrs[] = {
		// properties of this controller for the usb bus manager
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE,
			{ .string = prettyName }},
		{ B_DEVICE_FIXED_CHILD, B_STRING_TYPE,
			{ .string = USB_FOR_CONTROLLER_MODULE_NAME }},

		// private data to identify the device
		{ NULL }
	};

	return gDeviceManager->register_node(node, XHCI_PCI_USB_BUS_MODULE_NAME,
		attrs, NULL, NULL);
}


static status_t
init_device(device_node* node, void** device_cookie)
{
	CALLED();
	xhci_pci_sim_info* bus = (xhci_pci_sim_info*)calloc(1,
		sizeof(xhci_pci_sim_info));
	if (bus == NULL)
		return B_NO_MEMORY;

	pci_device_module_info* pci;
	pci_device* device;
	{
		device_node* pciParent = gDeviceManager->get_parent_node(node);
		gDeviceManager->get_driver(pciParent, (driver_module_info**)&pci,
			(void**)&device);
		gDeviceManager->put_node(pciParent);
	}

	bus->pci = pci;
	bus->device = device;
	bus->driver_node = node;

	pci_info* pciInfo = &bus->pciinfo;
	pci->get_pci_info(device, pciInfo);

	*device_cookie = bus;
	return B_OK;
}


static void
uninit_device(void* device_cookie)
{
	CALLED();
	xhci_pci_sim_info* bus = (xhci_pci_sim_info*)device_cookie;
	free(bus);
}


static status_t
register_device(device_node* parent)
{
	CALLED();
	device_attr attrs[] = {
		{B_DEVICE_PRETTY_NAME, B_STRING_TYPE, {.string = "XHCI PCI"}},
		{}
	};

	return gDeviceManager->register_node(parent,
		XHCI_PCI_DEVICE_MODULE_NAME, attrs, NULL, NULL);
}


static float
supports_device(device_node* parent)
{
	CALLED();
	const char* bus;
	uint16 type, subType, api;

	// make sure parent is a XHCI PCI device node
	if (gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false)
		< B_OK) {
		return -1;
	}

	if (strcmp(bus, "pci") != 0)
		return 0.0f;

	if (gDeviceManager->get_attr_uint16(parent, B_DEVICE_SUB_TYPE, &subType,
			false) < B_OK
		|| gDeviceManager->get_attr_uint16(parent, B_DEVICE_TYPE, &type,
			false) < B_OK
		|| gDeviceManager->get_attr_uint16(parent, B_DEVICE_INTERFACE, &api,
			false) < B_OK) {
		TRACE_MODULE("Could not find type/subtype/interface attributes\n");
		return -1;
	}

	if (type == PCI_serial_bus && subType == PCI_usb && api == PCI_usb_xhci) {
		pci_device_module_info* pci;
		pci_device* device;
		gDeviceManager->get_driver(parent, (driver_module_info**)&pci,
			(void**)&device);
		TRACE_MODULE("XHCI Device found!\n");

		return 0.8f;
	}

	return 0.0f;
}


static const char*
xhci_error_string(uint32 error)
{
	switch (error) {
		case COMP_INVALID: return "Invalid";
		case COMP_SUCCESS: return "Success";
		case COMP_DATA_BUFFER: return "Data buffer";
		case COMP_BABBLE: return "Babble detected";
		case COMP_USB_TRANSACTION: return "USB transaction";
		case COMP_TRB: return "TRB";
		case COMP_STALL: return "Stall";
		case COMP_RESOURCE: return "Resource";
		case COMP_BANDWIDTH: return "Bandwidth";
		case COMP_NO_SLOTS: return "No slots";
		case COMP_INVALID_STREAM: return "Invalid stream";
		case COMP_SLOT_NOT_ENABLED: return "Slot not enabled";
		case COMP_ENDPOINT_NOT_ENABLED: return "Endpoint not enabled";
		case COMP_SHORT_PACKET: return "Short packet";
		case COMP_RING_UNDERRUN: return "Ring underrun";
		case COMP_RING_OVERRUN: return "Ring overrun";
		case COMP_VF_RING_FULL: return "VF Event Ring Full";
		case COMP_PARAMETER: return "Parameter";
		case COMP_BANDWIDTH_OVERRUN: return "Bandwidth overrun";
		case COMP_CONTEXT_STATE: return "Context state";
		case COMP_NO_PING_RESPONSE: return "No ping response";
		case COMP_EVENT_RING_FULL: return "Event ring full";
		case COMP_INCOMPATIBLE_DEVICE: return "Incompatible device";
		case COMP_MISSED_SERVICE: return "Missed service";
		case COMP_COMMAND_RING_STOPPED: return "Command ring stopped";
		case COMP_COMMAND_ABORTED: return "Command aborted";
		case COMP_STOPPED: return "Stopped";
		case COMP_STOPPED_LENGTH_INVALID: return "Stopped (length invalid)";
		case COMP_MAX_EXIT_LATENCY: return "Max exit latency too large";
		case COMP_ISOC_OVERRUN: return "Isoch buffer overrun";
		case COMP_EVENT_LOST: return "Event lost";
		case COMP_UNDEFINED: return "Undefined";
		case COMP_INVALID_STREAM_ID: return "Invalid stream ID";
		case COMP_SECONDARY_BANDWIDTH: return "Secondary bandwidth";
		case COMP_SPLIT_TRANSACTION: return "Split transaction";

		default: return "Undefined";
	}
}


static status_t
xhci_error_status(uint32 error, bool directionIn)
{
	switch (error) {
		case COMP_SHORT_PACKET:
		case COMP_SUCCESS:
			return B_OK;
		case COMP_DATA_BUFFER:
			return directionIn ? B_DEV_WRITE_ERROR : B_DEV_READ_ERROR;
		case COMP_BABBLE:
			return directionIn ? B_DEV_DATA_OVERRUN : B_DEV_DATA_UNDERRUN;
		case COMP_RING_UNDERRUN:
			return B_DEV_FIFO_UNDERRUN;
		case COMP_RING_OVERRUN:
			return B_DEV_FIFO_OVERRUN;
		case COMP_MISSED_SERVICE:
			return B_DEV_TOO_LATE;
		case COMP_USB_TRANSACTION:
			return B_DEV_CRC_ERROR;
		case COMP_STALL:
			return B_DEV_STALLED;
		default:
			return B_DEV_STALLED;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
suspend_bus(void* cookie, int32 /*state*/)
{
	return ((XHCI*)cookie)->Suspend();
}


static status_t
resume_bus(void* cookie)
{
	return ((XHCI*)cookie)->Resume();
}


/*!	The controller belongs to the bus, the node below this one, which stops
	and starts it. These two say that the PCI device can sleep.
*/
static status_t
suspend_device(void* /*cookie*/, int32 /*state*/)
{
	return B_OK;
}


static status_t
resume_device(void* /*cookie*/)
{
	return B_OK;
}
// SPDX-SnippetEnd


module_dependency module_dependencies[] = {
	{ USB_FOR_CONTROLLER_MODULE_NAME, (module_info**)&gUSB },
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&gDeviceManager },
	{}
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static usb_bus_interface gXHCIPCIDeviceModule = {
	{
		{
			XHCI_PCI_USB_BUS_MODULE_NAME,
			0,
			NULL
		},
		NULL,  // supports device
		NULL,  // register device
		init_bus,
		uninit_bus,
		NULL,  // register child devices
		NULL,  // rescan
		NULL,  // device removed
		suspend_bus,
		resume_bus,
	},
};
// SPDX-SnippetEnd

// Root device that binds to the PCI bus. It will register an usb_bus_interface
// node for each device.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static driver_module_info sXHCIDevice = {
	{
		XHCI_PCI_DEVICE_MODULE_NAME,
		0,
		NULL
	},
	supports_device,
	register_device,
	init_device,
	uninit_device,
	register_child_devices,
	NULL, // rescan
	NULL, // device removed
	suspend_device,
	resume_device,
};
// SPDX-SnippetEnd

module_info* modules[] = {
	(module_info* )&sXHCIDevice,
	(module_info* )&gXHCIPCIDeviceModule,
	NULL
};


XHCI::XHCI(pci_info* info, pci_device_module_info* pci, pci_device* device,
	Stack* stack, device_node* node)
	:
	BusManager(stack, node),
	fRegisterArea(-1),
	fRegisters(NULL),
	fPCIInfo(info),
	fPci(pci),
	fDevice(device),
	fStack(stack),
	fIRQ(0),
	fUseMSI(false),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fTrbPad(info != NULL && info->vendor_id == PCI_VENDOR_VIA
		&& info->device_id == PCI_DEVICE_VIA_VL805 ? XHCI_TRB_OVERFETCH : 0),
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Bryan Irvine
	// SPDX-License-Identifier: MIT
	fRingStride(XHCI_ENDPOINT_RING_SIZE + fTrbPad),
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fDMA(NULL),
	fDMADevice(NULL),
	fPoolPhysical(0),
	fPoolDevice(0),
	fPoolSize(0),
	fErstDMAAddress(0),
	fDcbaDMAAddress(0),
	// SPDX-SnippetEnd
	fErstArea(-1),
	fDcbaArea(-1),
	fCmdCompSem(-1),
	fStopThreads(false),
	fRootHub(NULL),
	fPortCount(0),
	fSlotCount(0),
	fScratchpadCount(0),
	fContextSizeShift(0),
	fFinishTransfersSem(-1),
	fFinishThread(-1),
	fEventSem(-1),
	fEventThread(-1),
	fEventIdx(0),
	fCmdIdx(0),
	fEventCcs(1),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	fCmdCcs(1),
	fLastTransferErrorLog(0),
	fSuppressedTransferErrors(0),
	fLastTransferErrorCode(COMP_INVALID)
	// SPDX-SnippetEnd
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	memset(fPortLost, 0, sizeof(fPortLost));
	fAsleep = false;
	fDead = false;
	fEventPosition = 1 << 16;
	fCmdEventIdx = 0;
	fCmdEventCcs = 1;
	fPoweredDown = false;
	fSwitchedPorts = false;
	// SPDX-SnippetEnd
	B_INITIALIZE_SPINLOCK(&fSpinlock);
	mutex_init(&fFinishedLock, "XHCI finished transfers");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fFinishingPipe = NULL;
	fTakenCount = 0;
	fDoneCount = 0;
	// SPDX-SnippetEnd
	mutex_init(&fEventLock, "XHCI event handler");

	if (BusManager::InitCheck() < B_OK) {
		TRACE_ERROR("bus manager failed to init\n");
		return;
	}

	TRACE("constructing new XHCI host controller driver\n");
	fInitOK = false;

	// enable busmaster and memory mapped access
	uint16 command = fPci->read_pci_config(fDevice, PCI_command, 2);
	command &= ~(PCI_command_io | PCI_command_int_disable);
	command |= PCI_command_master | PCI_command_memory;

	fPci->write_pci_config(fDevice, PCI_command, 2, command);

	// map the registers (low + high for 64-bit when requested)
	phys_addr_t physicalAddress = fPCIInfo->u.h0.base_registers[0];
	if ((fPCIInfo->u.h0.base_register_flags[0] & PCI_address_type)
			== PCI_address_type_64) {
		physicalAddress |= (uint64)fPCIInfo->u.h0.base_registers[1] << 32;
	}

	size_t mapSize = fPCIInfo->u.h0.base_register_sizes[0];

	TRACE("map registers %08" B_PRIxPHYSADDR ", size: %" B_PRIuSIZE "\n",
		physicalAddress, mapSize);

	fRegisterArea = map_physical_memory("XHCI memory mapped registers",
		physicalAddress, mapSize, B_ANY_KERNEL_BLOCK_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, (void**)&fRegisters);
	if (fRegisterArea < B_OK) {
		TRACE_ERROR("failed to map register memory\n");
		return;
	}

	// determine the register offsets
	fCapabilityRegisterOffset = 0;
	fOperationalRegisterOffset = HCI_CAPLENGTH(ReadCapReg32(XHCI_HCI_CAPLENGTH));
	fRuntimeRegisterOffset = ReadCapReg32(XHCI_RTSOFF) & ~0x1F;
	fDoorbellRegisterOffset = ReadCapReg32(XHCI_DBOFF) & ~0x3;

	TRACE("mapped registers: %p\n", fRegisters);
	TRACE("operational register offset: %" B_PRId32 "\n", fOperationalRegisterOffset);
	TRACE("runtime register offset: %" B_PRId32 "\n", fRuntimeRegisterOffset);
	TRACE("doorbell register offset: %" B_PRId32 "\n", fDoorbellRegisterOffset);

	int32 interfaceVersion = HCI_VERSION(ReadCapReg32(XHCI_HCI_VERSION));
	if (interfaceVersion < 0x0090 || interfaceVersion > 0x0120) {
		TRACE_ERROR("unsupported interface version: 0x%04" B_PRIx32 "\n",
			interfaceVersion);
		return;
	}
	TRACE_ALWAYS("interface version: 0x%04" B_PRIx32 "\n", interfaceVersion);

	TRACE_ALWAYS("structural parameters: 1:0x%08" B_PRIx32 " 2:0x%08"
		B_PRIx32 " 3:0x%08" B_PRIx32 "\n", ReadCapReg32(XHCI_HCSPARAMS1),
		ReadCapReg32(XHCI_HCSPARAMS2), ReadCapReg32(XHCI_HCSPARAMS3));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fCapabilities[0] = ReadCapReg32(XHCI_HCI_CAPLENGTH);
	fCapabilities[1] = ReadCapReg32(XHCI_HCSPARAMS1);
	// SPDX-SnippetEnd

	uint32 cparams = ReadCapReg32(XHCI_HCCPARAMS);
	if (cparams == 0xffffffff)
		return;
	TRACE_ALWAYS("capability parameters: 0x%08" B_PRIx32 "\n", cparams);

	// if 64 bytes context structures, then 1
	fContextSizeShift = HCC_CSZ(cparams);

	// Assume ownership of the controller from the BIOS.
	uint32 eec = 0xffffffff;
	uint32 eecp = HCS0_XECP(cparams) << 2;
	for (; eecp != 0 && XECP_NEXT(eec) != 0; eecp += XECP_NEXT(eec) << 2) {
		TRACE("eecp register: 0x%08" B_PRIx32 "\n", eecp);

		eec = ReadCapReg32(eecp);
		if (eec == 0xffffffff)
			break;
		if (XECP_ID(eec) != XHCI_LEGSUP_CAPID)
			continue;

		if (eec & XHCI_LEGSUP_BIOSOWNED) {
			TRACE_ALWAYS("the host controller is bios owned, claiming"
				" ownership\n");
			WriteCapReg32(eecp, eec | XHCI_LEGSUP_OSOWNED);

			for (int32 i = 0; i < 20; i++) {
				eec = ReadCapReg32(eecp);

				if ((eec & XHCI_LEGSUP_BIOSOWNED) == 0)
					break;

				TRACE_ALWAYS("controller is still bios owned, waiting\n");
				snooze(50000);
			}

			if (eec & XHCI_LEGSUP_BIOSOWNED) {
				TRACE_ERROR("bios won't give up control over the host "
					"controller (ignoring)\n");
			} else if (eec & XHCI_LEGSUP_OSOWNED) {
				TRACE_ALWAYS("successfully took ownership of the host "
					"controller\n");
			}

			// Force off the BIOS owned flag, and clear all SMIs. Some BIOSes
			// do indicate a successful handover but do not remove their SMIs
			// and then freeze the system when interrupts are generated.
			WriteCapReg32(eecp, eec & ~XHCI_LEGSUP_BIOSOWNED);
		}

		uint32 legctlsts = ReadCapReg32(eecp + XHCI_LEGCTLSTS);
		legctlsts &= (XHCI_LEGCTLSTS_RESERVED_BITS | XHCI_LEGCTLSTS_READONLY_BITS);
		WriteCapReg32(eecp + XHCI_LEGCTLSTS, legctlsts);
		break;
	}

	// We need to explicitly take ownership of EHCI ports on earlier Intel chipsets.
	if (fPCIInfo->vendor_id == PCI_VENDOR_INTEL) {
		switch (fPCIInfo->device_id) {
			case PCI_DEVICE_INTEL_PANTHER_POINT_XHCI:
			case PCI_DEVICE_INTEL_LYNX_POINT_XHCI:
			case PCI_DEVICE_INTEL_LYNX_POINT_LP_XHCI:
			case PCI_DEVICE_INTEL_BAYTRAIL_XHCI:
			case PCI_DEVICE_INTEL_WILDCAT_POINT_XHCI:
			case PCI_DEVICE_INTEL_WILDCAT_POINT_LP_XHCI:
				_SwitchIntelPorts();
				break;
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	// SPDX-License-Identifier: MIT
	if (fPCIInfo->vendor_id == PCI_VENDOR_VIA
		&& fPCIInfo->device_id == PCI_DEVICE_VIA_VL805) {
		uint32 firmware = fPci->read_pci_config(fDevice,
			XHCI_VL805_FIRMWARE_VERSION, 4);
		TRACE_ALWAYS("VL805 firmware version 0x%08" B_PRIx32 "\n", firmware);
	}
	// SPDX-SnippetEnd

	// halt the host controller
	if (ControllerHalt() < B_OK) {
		return;
	}

	// reset the host controller
	if (ControllerReset() < B_OK) {
		TRACE_ERROR("host controller failed to reset\n");
		return;
	}

	fCmdCompSem = create_sem(0, "XHCI Command Complete");
	fFinishTransfersSem = create_sem(0, "XHCI Finish Transfers");
	fEventSem = create_sem(0, "XHCI Event");
	if (fFinishTransfersSem < B_OK || fCmdCompSem < B_OK || fEventSem < B_OK) {
		TRACE_ERROR("failed to create semaphores\n");
		return;
	}

	// create event handler thread
	fEventThread = spawn_kernel_thread(EventThread, "xhci event thread",
		B_URGENT_PRIORITY, (void*)this);
	resume_thread(fEventThread);

	// create finisher service thread
	fFinishThread = spawn_kernel_thread(FinishThread, "xhci finish thread",
		B_URGENT_PRIORITY - 1, (void*)this);
	resume_thread(fFinishThread);

	// Find the right interrupt vector, using MSIs if available.
	fIRQ = fPCIInfo->u.h0.interrupt_line;
	if (fIRQ == 0xFF)
		fIRQ = 0;

#if 0
	if (fPci->get_msix_count(fDevice) >= 1) {
		uint8 msiVector = 0;
		if (fPci->configure_msix(fDevice, 1, &msiVector) == B_OK
			&& fPci->enable_msix(fDevice) == B_OK) {
			TRACE_ALWAYS("using MSI-X\n");
			fIRQ = msiVector;
			fUseMSI = true;
		}
	} else
#endif
	if (fPci->get_msi_count(fDevice) >= 1) {
		uint32 msiVector = 0;
		if (fPci->configure_msi(fDevice, 1, &msiVector) == B_OK
			&& fPci->enable_msi(fDevice) == B_OK) {
			TRACE_ALWAYS("using message signaled interrupts\n");
			fIRQ = msiVector;
			fUseMSI = true;
		}
	}

	if (fIRQ == 0) {
		TRACE_MODULE_ERROR("device PCI:%d:%d:%d was assigned an invalid IRQ\n",
			fPCIInfo->bus, fPCIInfo->device, fPCIInfo->function);
		return;
	}

	// Install the interrupt handler
	TRACE("installing interrupt handler\n");
	install_io_interrupt_handler(fIRQ, InterruptHandler, (void*)this, 0);

	memset(fPortSpeeds, 0, sizeof(fPortSpeeds));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	memset(fStuckWarmResetChange, 0, sizeof(fStuckWarmResetChange));
	// SPDX-SnippetEnd
	memset((void*)fDevices, 0, sizeof(fDevices));

	fInitOK = true;
	TRACE("driver construction successful\n");
}


XHCI::~XHCI()
{
	TRACE("tear down XHCI host controller driver\n");

	WriteOpReg(XHCI_CMD, 0);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// No address is given back before the controller has stopped.
	if (fRegisters != NULL && WaitOpBits(XHCI_STS, STS_HCH, STS_HCH) != B_OK)
		TRACE_ERROR("controller did not halt before teardown\n");
	// SPDX-SnippetEnd

	int32 result = 0;
	fStopThreads = true;
	delete_sem(fCmdCompSem);
	delete_sem(fFinishTransfersSem);
	delete_sem(fEventSem);
	wait_for_thread(fFinishThread, &result);
	wait_for_thread(fEventThread, &result);

	mutex_destroy(&fFinishedLock);
	mutex_destroy(&fEventLock);

	remove_io_interrupt_handler(fIRQ, InterruptHandler, (void*)this);

	delete_area(fRegisterArea);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The device contexts and rings of devices that are still there, then
	// the controller's own areas, each unmapped before it is deleted.
	// fDevices[] is only cleared once the constructor got that far.
	for (uint32 i = 0; fInitOK && i < XHCI_MAX_DEVICES; i++) {
		xhci_device* device = &fDevices[i];
		if (device->trb_addr != 0)
			_FreeDMAArea(device->trb_area, device->trb_addr);
		if (device->input_ctx_addr != 0)
			_FreeDMAArea(device->input_ctx_area, device->input_ctx_addr);
		if (device->device_ctx_addr != 0)
			_FreeDMAArea(device->device_ctx_area, device->device_ctx_addr);
	}
	if (fErstArea >= 0)
		_FreeDMAArea(fErstArea, fErstDMAAddress);
	// fScratchpadArea[] is only set once the DCBA exists.
	for (uint32 i = 0; fDcbaArea >= 0 && i < fScratchpadCount; i++) {
		if (fScratchpadArea[i] > 0)
			_FreeDMAArea(fScratchpadArea[i], fDcba->scratchpad[i]);
	}
	if (fDcbaArea >= 0)
		_FreeDMAArea(fDcbaArea, fDcbaDMAAddress);
	_StopDMA();
	// SPDX-SnippetEnd

	if (fUseMSI) {
		fPci->disable_msi(fDevice);
		fPci->unconfigure_msi(fDevice);
	}
}


void
XHCI::_SwitchIntelPorts()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSwitchedPorts = true;
	// SPDX-SnippetEnd
	TRACE("Looking for EHCI owned ports\n");
	uint32 ports = fPci->read_pci_config(fDevice, XHCI_INTEL_USB3PRM, 4);
	TRACE("Superspeed Ports: 0x%" B_PRIx32 "\n", ports);
	fPci->write_pci_config(fDevice, XHCI_INTEL_USB3_PSSEN, 4, ports);
	ports = fPci->read_pci_config(fDevice, XHCI_INTEL_USB3_PSSEN, 4);
	TRACE("Superspeed ports now under XHCI : 0x%" B_PRIx32 "\n", ports);
	ports = fPci->read_pci_config(fDevice, XHCI_INTEL_USB2PRM, 4);
	TRACE("USB 2.0 Ports : 0x%" B_PRIx32 "\n", ports);
	fPci->write_pci_config(fDevice, XHCI_INTEL_XUSB2PR, 4, ports);
	ports = fPci->read_pci_config(fDevice, XHCI_INTEL_XUSB2PR, 4);
	TRACE("USB 2.0 ports now under XHCI: 0x%" B_PRIx32 "\n", ports);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The DMA layer for this controller (DMA.h). Every address the controller
	gets comes from here: the areas through _AllocateDMAArea(), the stack's
	chunks through the pool mapped below, and the physical vecs of a
	transfer through _MapPhysicalVecs(). So the driver may ask for
	translation ("iommu_translate xhci" in the kernel settings). Without the
	layer, or for a controller it cannot name, the addresses stay physical.
*/
status_t
XHCI::_StartDMA()
{
	if (get_module(B_DMA_MODULE_NAME, (module_info**)&fDMA) != B_OK) {
		fDMA = NULL;
	} else if (fDMA->get_node_device(Node(), &fDMADevice) != B_OK) {
		fDMADevice = NULL;
		put_module(B_DMA_MODULE_NAME);
		fDMA = NULL;
	} else {
		// An error leaves the controller in pass-through, still working.
		fDMA->request_translation(fDMADevice, "xhci");
	}

	status_t status = fStack->GetChunkPool(&fPoolPhysical, &fPoolSize);
	if (status != B_OK) {
		TRACE_ERROR("no chunk pool: %s\n", strerror(status));
		fPoolSize = 0;
		return status;
	}

	if (fDMADevice == NULL) {
		fPoolDevice = fPoolPhysical;
		return B_OK;
	}

	// The controller reads and writes the chunks: rings, buffers.
	generic_addr_t deviceAddress;
	status = fDMA->map_physical(fDMADevice, fPoolPhysical, fPoolSize,
		B_DMA_IO | B_READ_DEVICE, &deviceAddress);
	if (status != B_OK) {
		TRACE_ERROR("cannot map the chunk pool: %s\n", strerror(status));
		fPoolSize = 0;
		return status;
	}
	fPoolDevice = deviceAddress;

	dma_device_info info;
	info.size = sizeof(info);
	if (fDMA->get_device_info(fDMADevice, &info) == B_OK) {
		TRACE_ALWAYS("DMA %s, chunk pool %#" B_PRIxPHYSADDR " (%" B_PRIuSIZE
			" bytes) at device address %#" B_PRIxPHYSADDR "\n",
			info.mode == B_DMA_TRANSLATED ? "translated"
				: info.mode == B_DMA_PASS_THROUGH ? "pass-through" : "no IOMMU",
			fPoolPhysical, fPoolSize, fPoolDevice);
	}
	return B_OK;
}


//! Gives the pool back; the controller is halted and every area is freed.
void
XHCI::_StopDMA()
{
	if (fDMA == NULL)
		return;

	if (fDMADevice != NULL) {
		if (fPoolSize != 0)
			fDMA->unmap_physical(fDMADevice, fPoolDevice, fPoolSize);
		fDMA->put_device(fDMADevice);
		fDMADevice = NULL;
	}
	fPoolSize = 0;
	put_module(B_DMA_MODULE_NAME);
	fDMA = NULL;
}


/*!	Stack::AllocateArea() and the device address of the whole area.
	On a mapping error the area is deleted again.
*/
area_id
XHCI::_AllocateDMAArea(void** logicalAddress, phys_addr_t* deviceAddress,
	size_t size, const char* name)
{
	void* logical;
	phys_addr_t physical;
	area_id area = fStack->AllocateArea(&logical, &physical, size, name);
	if (area < B_OK)
		return area;

	if (fDMADevice != NULL) {
		area_info info;
		generic_addr_t mapped;
		status_t status = get_area_info(area, &info);
		if (status == B_OK) {
			status = fDMA->map_physical(fDMADevice, physical, info.size,
				B_DMA_IO | B_READ_DEVICE, &mapped);
		}
		if (status != B_OK) {
			TRACE_ERROR("cannot map %s: %s\n", name, strerror(status));
			delete_area(area);
			return status;
		}
		physical = mapped;
	}

	if (logicalAddress != NULL)
		*logicalAddress = logical;
	*deviceAddress = physical;
	return area;
}


//! Unmaps an area of _AllocateDMAArea() and deletes it.
void
XHCI::_FreeDMAArea(area_id area, phys_addr_t deviceAddress)
{
	if (area < B_OK)
		return;

	if (fDMADevice != NULL) {
		area_info info;
		if (get_area_info(area, &info) == B_OK)
			fDMA->unmap_physical(fDMADevice, deviceAddress, info.size);
	}
	delete_area(area);
}


/*!	Stack::AllocateChunk() with the chunk's device address: the pool is
	mapped once, so this is only arithmetic, also in the kernel debugger.
*/
status_t
XHCI::_AllocateChunk(void** logicalAddress, phys_addr_t* deviceAddress,
	size_t size)
{
	phys_addr_t physical;
	status_t status = fStack->AllocateChunk(logicalAddress, &physical, size);
	if (status != B_OK)
		return status;

	if (physical < fPoolPhysical
		|| physical + size > fPoolPhysical + fPoolSize) {
		// Only the pool is mapped: never hand out anything else.
		TRACE_ERROR("chunk %#" B_PRIxPHYSADDR " is outside the pool\n",
			physical);
		fStack->FreeChunk(*logicalAddress, 0, size);
		*logicalAddress = NULL;
		return B_ERROR;
	}

	*deviceAddress = physical - fPoolPhysical + fPoolDevice;
	return B_OK;
}


/*!	Maps the physical vecs of \a transfer (queue_bulk_v_physical(), used by
	usb_disk) for the controller and keeps the device addresses in
	\a td->dma_vecs, for the TRBs and for FreeDescriptor(). The controller
	only takes 32-bit addresses here, as before.
*/
status_t
XHCI::_MapPhysicalVecs(xhci_td* td, Transfer* transfer, bool directionIn)
{
	const generic_io_vec* source = transfer->Vector();
	size_t count = transfer->VectorCount();

	td->dma_vecs = (generic_io_vec*)malloc(sizeof(generic_io_vec) * count);
	if (td->dma_vecs == NULL)
		return B_NO_MEMORY;
	td->dma_vec_count = 0;

	uint32 flags = B_DMA_IO | (directionIn ? B_READ_DEVICE : 0);
	for (size_t i = 0; i < count; i++) {
		generic_addr_t address = source[i].base;
		if (fDMADevice != NULL && source[i].length > 0) {
			status_t status = fDMA->map_physical(fDMADevice,
				(phys_addr_t)source[i].base, (size_t)source[i].length, flags,
				&address);
			if (status != B_OK)
				return status;
		}
		td->dma_vecs[i].base = address;
		td->dma_vecs[i].length = source[i].length;
		td->dma_vec_count = i + 1;

		// There's an XHCI context parameter to indicate if the controller is
		// 64-bit capable, but for consistency we require 32-bit DMA.
		if ((address + source[i].length) > UINT32_MAX)
			return B_BAD_VALUE;
	}
	return B_OK;
}


//! Gives back what _MapPhysicalVecs() mapped, also after an error.
void
XHCI::_UnmapPhysicalVecs(xhci_td* td)
{
	if (td->dma_vecs == NULL)
		return;

	for (uint32 i = 0; fDMADevice != NULL && i < td->dma_vec_count; i++) {
		if (td->dma_vecs[i].length > 0) {
			fDMA->unmap_physical(fDMADevice, td->dma_vecs[i].base,
				(size_t)td->dma_vecs[i].length);
		}
	}
	free(td->dma_vecs);
	td->dma_vecs = NULL;
	td->dma_vec_count = 0;
}
// SPDX-SnippetEnd


status_t
XHCI::Start()
{
	TRACE_ALWAYS("starting XHCI host controller\n");
	TRACE("usbcmd: 0x%08" B_PRIx32 "; usbsts: 0x%08" B_PRIx32 "\n",
		ReadOpReg(XHCI_CMD), ReadOpReg(XHCI_STS));

	if (WaitOpBits(XHCI_STS, STS_CNR, 0) != B_OK) {
		TRACE("Start() failed STS_CNR\n");
	}

	if ((ReadOpReg(XHCI_CMD) & CMD_RUN) != 0) {
		TRACE_ERROR("Start() warning, starting running XHCI controller!\n");
	}

	if ((ReadOpReg(XHCI_PAGESIZE) & (1 << 0)) == 0) {
		TRACE_ERROR("controller does not support 4K page size\n");
		return B_ERROR;
	}

	// read port count from capability register
	uint32 capabilities = ReadCapReg32(XHCI_HCSPARAMS1);
	fPortCount = HCS_MAX_PORTS(capabilities);
	if (fPortCount == 0) {
		TRACE_ERROR("invalid number of ports: %u\n", fPortCount);
		return B_ERROR;
	}

	fSlotCount = HCS_MAX_SLOTS(capabilities);
	if (fSlotCount > XHCI_MAX_DEVICES)
		fSlotCount = XHCI_MAX_DEVICES;
	WriteOpReg(XHCI_CONFIG, fSlotCount);

	// find out which protocol is used for each port
	uint8 portFound = 0;
	uint32 cparams = ReadCapReg32(XHCI_HCCPARAMS);
	uint32 eec = 0xffffffff;
	uint32 eecp = HCS0_XECP(cparams) << 2;
	for (; eecp != 0 && XECP_NEXT(eec) && portFound < fPortCount;
		eecp += XECP_NEXT(eec) << 2) {
		eec = ReadCapReg32(eecp);
		if (XECP_ID(eec) != XHCI_SUPPORTED_PROTOCOLS_CAPID)
			continue;
		uint32 protocolMajorVersion = XHCI_SUPPORTED_PROTOCOLS_0_MAJOR(eec);
		if (protocolMajorVersion > 3)
			continue;
		uint32 temp = ReadCapReg32(eecp + 8);
		uint32 offset = XHCI_SUPPORTED_PROTOCOLS_1_OFFSET(temp);
		uint32 count = XHCI_SUPPORTED_PROTOCOLS_1_COUNT(temp);
		if (offset == 0 || count == 0)
			continue;
		offset--;
		for (uint32 i = offset; i < offset + count; i++) {
			if (protocolMajorVersion == 3)
				fPortSpeeds[i] = USB_SPEED_SUPERSPEED;
			else
				fPortSpeeds[i] = USB_SPEED_HIGHSPEED;

			TRACE("speed for port %" B_PRIu32 " is %" B_PRIx32 "\n",
				i, protocolMajorVersion);
		}
		portFound += count;
	}

	uint32 params2 = ReadCapReg32(XHCI_HCSPARAMS2);
	fScratchpadCount = HCS_MAX_SC_BUFFERS(params2);
	if (fScratchpadCount > XHCI_MAX_SCRATCHPADS) {
		TRACE_ERROR("invalid number of scratchpads: %" B_PRIu32 "\n",
			fScratchpadCount);
		return B_ERROR;
	}

	uint32 params3 = ReadCapReg32(XHCI_HCSPARAMS3);
	fExitLatMax = HCS_U1_DEVICE_LATENCY(params3)
		+ HCS_U2_DEVICE_LATENCY(params3);

	// clear interrupts & disable device notifications
	WriteOpReg(XHCI_STS, ReadOpReg(XHCI_STS));
	WriteOpReg(XHCI_DNCTRL, 0);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The controller is halted and reset: ask for translation before it is
	// given its first address.
	status_t dmaStatus = _StartDMA();
	if (dmaStatus != B_OK)
		return dmaStatus;
	// SPDX-SnippetEnd

	// allocate Device Context Base Address array
	phys_addr_t dmaAddress;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fDcbaArea = _AllocateDMAArea((void**)&fDcba, &dmaAddress,
	// SPDX-SnippetEnd
		sizeof(*fDcba), "DCBA Area");
	if (fDcbaArea < B_OK) {
		TRACE_ERROR("unable to create the DCBA area\n");
		return B_ERROR;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fDcbaDMAAddress = dmaAddress;
	// SPDX-SnippetEnd
	memset(fDcba, 0, sizeof(*fDcba));
	memset(fScratchpadArea, 0, sizeof(fScratchpadArea));
	memset(fScratchpad, 0, sizeof(fScratchpad));

	// setting the first address to the scratchpad array address
	fDcba->baseAddress[0] = dmaAddress
		+ offsetof(struct xhci_device_context_array, scratchpad);

	// fill up the scratchpad array with scratchpad pages
	for (uint32 i = 0; i < fScratchpadCount; i++) {
		phys_addr_t scratchDmaAddress;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fScratchpadArea[i] = _AllocateDMAArea((void**)&fScratchpad[i],
		// SPDX-SnippetEnd
			&scratchDmaAddress, B_PAGE_SIZE, "Scratchpad Area");
		if (fScratchpadArea[i] < B_OK) {
			TRACE_ERROR("unable to create the scratchpad area\n");
			return B_ERROR;
		}
		fDcba->scratchpad[i] = scratchDmaAddress;
	}

	TRACE("setting DCBAAP %" B_PRIxPHYSADDR "\n", dmaAddress);
	WriteOpReg(XHCI_DCBAAP_LO, (uint32)dmaAddress);
	WriteOpReg(XHCI_DCBAAP_HI, (uint32)(dmaAddress >> 32));

	// allocate Event Ring Segment Table
	uint8* addr;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fErstArea = _AllocateDMAArea((void**)&addr, &dmaAddress,
	// SPDX-SnippetEnd
		(XHCI_MAX_COMMANDS + XHCI_MAX_EVENTS) * sizeof(xhci_trb)
			+ sizeof(xhci_erst_element),
		"USB XHCI ERST CMD_RING and EVENT_RING Area");

	if (fErstArea < B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The destructor gives back the DCBA and the scratchpads (this
		// path used to delete the DCBA, and the destructor a second time).
		// SPDX-SnippetEnd
		TRACE_ERROR("unable to create the ERST AND RING area\n");
		return B_ERROR;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fErstDMAAddress = dmaAddress;
	// SPDX-SnippetEnd
	fErst = (xhci_erst_element*)addr;
	memset(fErst, 0, (XHCI_MAX_COMMANDS + XHCI_MAX_EVENTS) * sizeof(xhci_trb)
		+ sizeof(xhci_erst_element));

	// fill with Event Ring Segment Base Address and Event Ring Segment Size
	fErst->rs_addr = dmaAddress + sizeof(xhci_erst_element);
	fErst->rs_size = XHCI_MAX_EVENTS;
	fErst->rsvdz = 0;

	addr += sizeof(xhci_erst_element);
	fEventRing = (xhci_trb*)addr;
	addr += XHCI_MAX_EVENTS * sizeof(xhci_trb);
	fCmdRing = (xhci_trb*)addr;

	TRACE("setting ERST size\n");
	WriteRunReg32(XHCI_ERSTSZ(0), XHCI_ERSTS_SET(1));

	TRACE("setting ERDP addr = 0x%" B_PRIx64 "\n", fErst->rs_addr);
	WriteRunReg32(XHCI_ERDP_LO(0), (uint32)fErst->rs_addr);
	WriteRunReg32(XHCI_ERDP_HI(0), (uint32)(fErst->rs_addr >> 32));

	TRACE("setting ERST base addr = 0x%" B_PRIxPHYSADDR "\n", dmaAddress);
	WriteRunReg32(XHCI_ERSTBA_LO(0), (uint32)dmaAddress);
	WriteRunReg32(XHCI_ERSTBA_HI(0), (uint32)(dmaAddress >> 32));

	dmaAddress += sizeof(xhci_erst_element) + XHCI_MAX_EVENTS
		* sizeof(xhci_trb);

	// Make sure the Command Ring is stopped
	if ((ReadOpReg(XHCI_CRCR_LO) & CRCR_CRR) != 0) {
		TRACE_ALWAYS("Command Ring is running, send stop/cancel\n");
		WriteOpReg(XHCI_CRCR_LO, CRCR_CS);
		WriteOpReg(XHCI_CRCR_HI, 0);
		WriteOpReg(XHCI_CRCR_LO, CRCR_CA);
		WriteOpReg(XHCI_CRCR_HI, 0);
		snooze(1000);
		if ((ReadOpReg(XHCI_CRCR_LO) & CRCR_CRR) != 0) {
			TRACE_ERROR("Command Ring still running after stop/cancel\n");
		}
	}
	TRACE("setting CRCR addr = 0x%" B_PRIxPHYSADDR "\n", dmaAddress);
	WriteOpReg(XHCI_CRCR_LO, (uint32)dmaAddress | CRCR_RCS);
	WriteOpReg(XHCI_CRCR_HI, (uint32)(dmaAddress >> 32));
	// link trb
	fCmdRing[XHCI_MAX_COMMANDS - 1].address = dmaAddress;

	TRACE("setting interrupt rate\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	_SetInterruptModeration();
	// SPDX-SnippetEnd

	TRACE("enabling interrupt\n");
	WriteRunReg32(XHCI_IMAN(0), ReadRunReg32(XHCI_IMAN(0)) | IMAN_INTR_ENA);

	WriteOpReg(XHCI_CMD, CMD_RUN | CMD_INTE | CMD_HSEE);

	// wait for start up state
	if (WaitOpBits(XHCI_STS, STS_HCH, 0) != B_OK) {
		TRACE_ERROR("HCH start up timeout\n");
	}

	fRootHub = new(std::nothrow) XHCIRootHub(RootObject(), 1);
	if (!fRootHub) {
		TRACE_ERROR("no memory to allocate root hub\n");
		return B_NO_MEMORY;
	}

	if (fRootHub->InitCheck() < B_OK) {
		TRACE_ERROR("root hub failed init check\n");
		return fRootHub->InitCheck();
	}

	SetRootHub(fRootHub);

	fRootHub->RegisterNode(Node());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Every port once, after the root hub has powered them, so a boot
	// log shows why a port reports no device (issue #5261).
	TRACE_ALWAYS("PCI %02x:%02x.%x [%04x:%04x], %u ports, port power "
		"control %u\n", fPCIInfo->bus, fPCIInfo->device, fPCIInfo->function,
		fPCIInfo->vendor_id, fPCIInfo->device_id, fPortCount,
		(unsigned)HCC_PPC(cparams));
	for (uint32 i = 0; i < fPortCount; i++) {
		uint32 portStatus = ReadOpReg(XHCI_PORTSC(i));
		TRACE_ALWAYS("port %" B_PRIu32 " (USB %u): PORTSC %#010" B_PRIx32
			" connected %d, power %d, link state %" B_PRIu32
			", cold attach %d\n", i,
			fPortSpeeds[i] >= USB_SPEED_SUPERSPEED ? 3 : 2, portStatus,
			(portStatus & PS_CCS) != 0, (portStatus & PS_PP) != 0,
			(portStatus & PS_PLS_MASK) >> 5, (portStatus & PS_CAS) != 0);
	}
	// SPDX-SnippetEnd

	TRACE_ALWAYS("successfully started the controller\n");

#ifdef TRACE_USB
	TRACE("No-Op test...\n");
	Noop();
#endif

	return BusManager::Start();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Was part of Start() in Haiku. */
void
XHCI::_SetInterruptModeration()
{
	// Setting IMOD below 0x3F8 on Intel Lynx Point can cause IRQ lockups
	if (fPCIInfo->vendor_id == PCI_VENDOR_INTEL
		&& (fPCIInfo->device_id == PCI_DEVICE_INTEL_PANTHER_POINT_XHCI
			|| fPCIInfo->device_id == PCI_DEVICE_INTEL_LYNX_POINT_XHCI
			|| fPCIInfo->device_id == PCI_DEVICE_INTEL_LYNX_POINT_LP_XHCI
			|| fPCIInfo->device_id == PCI_DEVICE_INTEL_BAYTRAIL_XHCI
			|| fPCIInfo->device_id == PCI_DEVICE_INTEL_WILDCAT_POINT_XHCI)) {
		WriteRunReg32(XHCI_IMOD(0), 0x000003f8); // 4000 irq/s
	} else {
		WriteRunReg32(XHCI_IMOD(0), 0x000001f4); // 8000 irq/s
	}
}


/*!	R5_WAKE_* for a keyboard or mouse that can signal a wake, or 0. */
static uint32
wake_sources_of(Device* device)
{
	const usb_configuration_info* configuration = device->Configuration();
	if (configuration == NULL
		|| (configuration->descr->attributes & 0x20) == 0) {
		return 0;
			// no remote wakeup
	}
	uint32 sources = 0;
	for (size_t i = 0; i < configuration->interface_count; i++) {
		const usb_interface_info* active = configuration->interface[i].active;
		if (active != NULL) {
			sources |= r5_usb_wake_source(active->descr->interface_class,
				active->descr->interface_subclass,
				active->descr->interface_protocol);
		}
	}
	return sources;
}


/*!	Tells the keyboards and mice that may wake the computer to do so, and the
	hubs in front of them to pass it on. Returns R5_WAKE_* for all of them
	together; the controller does not say which one it was.
*/
uint32
XHCI::_EnableWakeDevices()
{
	const r5_sleep_pci_device controller = { fPCIInfo->bus, fPCIInfo->device,
		fPCIInfo->function };
	if (!r5_sleep_can_wake_by(&controller))
		return 0;

	const uint32 allowed = r5_sleep_allowed_sources();
	uint32 result = 0;
	for (int32 slot = 1; slot < XHCI_MAX_DEVICES; slot++) {
		Device* device = fDevices[slot].slot != 0
			? fDevices[slot].usb_device : NULL;
		const uint32 sources = device != NULL
			? wake_sources_of(device) & allowed : 0;
		if (sources == 0)
			continue;

		status_t status = B_OK;
		for (Device* part = device;
				status == B_OK && part != NULL && part != fRootHub;
				part = (Device*)part->Parent()) {
			status = part->SetFeature(USB_FEATURE_DEVICE_REMOTE_WAKEUP);
		}
		TRACE_ALWAYS("slot %u may wake the computer: %s\n",
			fDevices[slot].slot, strerror(status));
		if (status == B_OK)
			result |= sources;
	}
	return result;
}


/*!	Suspends every port with a device (U3), while the controller still runs. A
	device then uses little power, and can signal that it wants to wake.
*/
void
XHCI::_SuspendPorts()
{
	for (uint32 i = 0; i < fPortCount; i++) {
		const uint32 status = ReadOpReg(XHCI_PORTSC(i));
		if ((status & PS_CCS) == 0 || (status & PS_PED) == 0
			|| (status & PS_PLS_MASK) >= PS_XDEV_U3) {
			continue;
		}
		WriteOpReg(XHCI_PORTSC(i),
			(status & ~PS_CLEAR) | PS_LWS | PS_XDEV_U3);
	}

	const bigtime_t end = system_time() + 200000;
	for (uint32 i = 0; i < fPortCount; i++) {
		uint32 status;
		while ((status = ReadOpReg(XHCI_PORTSC(i))) != 0xffffffff
			&& (status & PS_CCS) != 0 && (status & PS_PED) != 0
			&& (status & PS_PLS_MASK) < PS_XDEV_U3) {
			if (system_time() > end) {
				TRACE_ALWAYS("port %" B_PRIu32 " is not suspended: %#010"
					B_PRIx32 "\n", i, status);
				break;
			}
			snooze(5000);
		}
		// Only a new change of the link is a signal.
		if (status != 0xffffffff && (status & PS_PLC) != 0)
			WriteOpReg(XHCI_PORTSC(i), (status & ~PS_CLEAR) | PS_PLC);
	}
}


/*!	Before the computer sleeps. The controller loses its state, but the
	devices stay attached: they are reset and set up again on resume (Linux'
	reset-resume), so that a disk with mounted volumes comes back as the same
	device. Their endpoints are stopped with the transfers left queued.

	Locks: the stack's explore lock for a moment, each endpoint's lock for a
	moment, and the bus lock while fAsleep is set. Interrupts stay on. Each
	command to the controller has an end (DoCommand()).
*/
status_t
XHCI::Suspend()
{
	// No device may come or go from here on.
	status_t status = fStack->PauseExplore(10000000);
	if (status != B_OK) {
		TRACE_ERROR("the USB devices are still being looked at, not "
			"sleeping\n");
		return status;
	}

	// To know a disk again after the sleep. One without a serial number has
	// its size and its first blocks for that (usb_disk).
	for (int32 slot = 1; slot < XHCI_MAX_DEVICES; slot++) {
		xhci_device* device = &fDevices[slot];
		device->serial = 0;
		if (device->slot != 0 && device->usb_device != NULL
			&& device->usb_device->HasInterfaceClass(
				USB_MASS_STORAGE_DEVICE_CLASS)) {
			status = _ReadSerial(device->usb_device, device->serial);
			if (status != B_OK && status != B_ENTRY_NOT_FOUND) {
				TRACE_ALWAYS("slot %u: its serial number is not readable: %s\n",
					device->slot, strerror(status));
			}
		}
	}

	const bool powersDown = r5_sleep_powers_down();
	const uint32 sources = powersDown ? _EnableWakeDevices() : 0;
	_StopEndpoints();
	if (powersDown)
		_SuspendPorts();

	// (a command that is on its way still finishes)
	Lock();
	fAsleep = true;
	Unlock();

	if (fDead)
		return B_OK;

	status = ControllerHalt();
	if (status != B_OK) {
		Resume();
		return status;
	}
	if (powersDown) {
		if (sources != 0) {
			const r5_sleep_pci_device device = { fPCIInfo->bus,
				fPCIInfo->device, fPCIInfo->function };
			r5_sleep_wakes_by(&device, sources);
		}
		InterruptsSpinLocker _(fSpinlock);
		fPoweredDown = true;
	}
	return B_OK;
}


/*!	The controller does not run after a sleep. The devices are taken away. */
status_t
XHCI::_GiveUpResume(status_t status)
{
	Lock();
	fAsleep = true;
	_StopForGood("the controller does not start again");
	Unlock();
	fStack->ContinueExplore();
	return status;
}


/*!	After a sleep, and after a Suspend() that failed. The PCI configuration
	and the MSI are back already.
*/
status_t
XHCI::Resume()
{
	TRACE_ALWAYS("resuming\n");
	{
		InterruptsSpinLocker _(fSpinlock);
		fPoweredDown = false;
	}

	if (fDead) {
		// stopped before the sleep or during Suspend()
		fStack->ContinueExplore();
		return B_OK;
	}

	// A register that reads as 0 looks like a reset that is done and like a
	// controller that runs. These two are never 0.
	const uint32 version = ReadCapReg32(XHCI_HCI_CAPLENGTH);
	const uint32 parameters = ReadCapReg32(XHCI_HCSPARAMS1);
	if (version != fCapabilities[0] || parameters != fCapabilities[1]) {
		TRACE_ERROR("the registers do not answer after the sleep: %#" B_PRIx32
			" %#" B_PRIx32 ", not %#" B_PRIx32 " %#" B_PRIx32 "\n", version,
			parameters, fCapabilities[0], fCapabilities[1]);
		return _GiveUpResume(B_DEV_NOT_READY);
	}

	if (fSwitchedPorts)
		_SwitchIntelPorts();

	ControllerHalt();
	status_t status = ControllerReset();
	if (status != B_OK)
		return _GiveUpResume(status);

	// The controller forgot all endpoints. Their contexts still have the state
	// from before the sleep, also those of a device that is not set up again.
	for (int32 slot = 1; slot < XHCI_MAX_DEVICES; slot++) {
		xhci_device* device = &fDevices[slot];
		if (device->slot != 0 && device->device_ctx != NULL) {
			memset(device->device_ctx, 0,
				sizeof(*device->device_ctx) << fContextSizeShift);
		}
	}

	WriteOpReg(XHCI_CONFIG, fSlotCount);
	WriteOpReg(XHCI_STS, ReadOpReg(XHCI_STS));
	WriteOpReg(XHCI_DNCTRL, 0);

	// (the first address is that of the scratchpad array)
	for (uint32 i = 1; i < B_COUNT_OF(fDcba->baseAddress); i++)
		fDcba->baseAddress[i] = 0;
	WriteOpReg(XHCI_DCBAAP_LO, (uint32)fDcbaDMAAddress);
	WriteOpReg(XHCI_DCBAAP_HI, (uint32)(fDcbaDMAAddress >> 32));

	{
		MutexLocker eventLocker(fEventLock);
		memset(fEventRing, 0, XHCI_MAX_EVENTS * sizeof(xhci_trb));
		fEventIdx = 0;
		fEventCcs = 1;
		atomic_set(&fEventPosition, 1 << 16);
	}

	WriteRunReg32(XHCI_ERSTSZ(0), XHCI_ERSTS_SET(1));
	WriteRunReg32(XHCI_ERDP_LO(0), (uint32)fErst->rs_addr);
	WriteRunReg32(XHCI_ERDP_HI(0), (uint32)(fErst->rs_addr >> 32));
	WriteRunReg32(XHCI_ERSTBA_LO(0), (uint32)fErstDMAAddress);
	WriteRunReg32(XHCI_ERSTBA_HI(0), (uint32)(fErstDMAAddress >> 32));

	Lock();
	_ResetCommandRing();
	fAsleep = false;
	Unlock();

	_SetInterruptModeration();
	WriteRunReg32(XHCI_IMAN(0), ReadRunReg32(XHCI_IMAN(0)) | IMAN_INTR_ENA);

	WriteOpReg(XHCI_CMD, CMD_RUN | CMD_INTE | CMD_HSEE);
	if (WaitOpBits(XHCI_STS, STS_HCH, 0) != B_OK) {
		TRACE_ERROR("HCH start up timeout after resume\n");
		return _GiveUpResume(B_TIMED_OUT);
	}

	_MarkDevicesToAddAgain();
	status = _ResetResumeDevices();

	// The hub looks at the ports again: at those whose device is lost, and
	// at what was plugged in or out meanwhile.
	fStack->ContinueExplore();
	return status;
}


void
XHCI::_StopEndpoints()
{
	int32 stopped = 0;
	for (int32 slot = 1; slot < XHCI_MAX_DEVICES; slot++) {
		xhci_device* device = &fDevices[slot];
		if (device->slot == 0)
			continue;

		for (int32 i = 0; i < XHCI_MAX_ENDPOINTS - 1; i++) {
			xhci_endpoint* endpoint = &device->endpoints[i];
			if (endpoint->trbs == NULL)
				continue;

			MutexLocker locker(endpoint->lock);
			endpoint->asleep = true;
			const bool cancel = i == 0 && !endpoint->td_list.IsEmpty();
			locker.Unlock();

			if (cancel && device->usb_device != NULL) {
				// A request to the device itself would come before its new
				// address. The driver that waits for it gets an error.
				CancelQueuedTransfers(device->usb_device->DefaultPipe(),
					false);
			}
			if (_GetEndpointState(endpoint) == ENDPOINT_STATE_RUNNING
				&& StopEndpoint(true, endpoint) == B_OK) {
				stopped++;
			}
		}
	}
	TRACE_ALWAYS("suspending, %" B_PRId32 " endpoints stopped\n", stopped);
}


/*!	The caller has the bus locked, or is the only one that uses it. */
void
XHCI::_ResetCommandRing()
{
	const phys_addr_t address = fErst->rs_addr
		+ XHCI_MAX_EVENTS * sizeof(xhci_trb);
	memset(fCmdRing, 0, XHCI_MAX_COMMANDS * sizeof(xhci_trb));
	fCmdRing[XHCI_MAX_COMMANDS - 1].address = address;
	fCmdIdx = 0;
	fCmdCcs = 1;
	fCmdAddr = 0;
	memory_write_barrier();
	WriteOpReg(XHCI_CRCR_LO, (uint32)address | CRCR_RCS);
	WriteOpReg(XHCI_CRCR_HI, (uint32)(address >> 32));
}


/*!	The serial number of \a device as one number (FNV-1a of its string).
	B_ENTRY_NOT_FOUND when it has none; another error when it has one that
	cannot be read, which says nothing about what device it is.
*/
status_t
XHCI::_ReadSerial(Device* device, uint64& serial)
{
	static const bigtime_t kLimit = 5000000;
		// no new try after it: a request can take five seconds itself

	uint8 text[255];
	size_t length = 0;
	const bigtime_t start = system_time();
	status_t status = B_ERROR;
	for (int32 tries = 0; tries < 3; tries++) {
		status = device->GetString(device->DeviceDescriptor()->serial_number,
			text, sizeof(text), &length);
		if (status == B_OK || status == B_ENTRY_NOT_FOUND
			|| system_time() - start >= kLimit) {
			break;
		}
		snooze(50000);
	}
	if (status != B_OK)
		return status;
	if (length <= 2)
		return B_ENTRY_NOT_FOUND;

	serial = 0xcbf29ce484222325ULL;
	for (size_t i = 0; i < length; i++) {
		serial ^= text[i];
		serial *= 0x100000001b3ULL;
	}
	return B_OK;
}


void
XHCI::_LosePort(uint32 rootPort)
{
	if (rootPort >= 1 && rootPort <= fPortCount)
		fPortLost[rootPort - 1] = true;
}


/*!	Finds the devices that are not set up here, because nobody would tell
	their driver that they were reset. They are added as new ones.
*/
void
XHCI::_MarkDevicesToAddAgain()
{
	fStack->AddDevicesAgain(this);

	// A camera has no driver that is told about it: the media server uses it
	// through usb_raw. The camera forgets which picture was agreed on, and
	// the server only asks for one when it opens the camera.
	for (int32 slot = 1; slot < XHCI_MAX_DEVICES; slot++) {
		Device* device = fDevices[slot].slot != 0
			? fDevices[slot].usb_device : NULL;
		if (device != NULL && device->HasInterfaceClass(USB_VIDEO_DEVICE_CLASS)
			&& !device->HasInterfaceClass(USB_MASS_STORAGE_DEVICE_CLASS)) {
			device->AddAgain();
		}
	}
}


/*!	Gives every device its old slot back. They come in order: the controller
	hands out the lowest free one. Those of no device are given back
	afterwards; those of a device that fails stay enabled until it is freed.
	Clears \a used for a slot that did not come back.
*/
status_t
XHCI::_EnableOldSlots(bool* used)
{
	uint8 fillers[XHCI_MAX_DEVICES];
	int32 fillerCount = 0;
	status_t result = B_OK;
	for (int32 slot = 1; slot < XHCI_MAX_DEVICES; slot++) {
		if (!used[slot])
			continue;

		uint8 got = 0;
		// (at most one round for each slot the controller has)
		for (int32 tries = 0; tries < XHCI_MAX_DEVICES; tries++) {
			result = EnableSlot(&got);
			if (result != B_OK) {
				got = 0;
				break;
			}
			if (got >= slot)
				break;
			if (!used[got] && fillerCount < XHCI_MAX_DEVICES)
				fillers[fillerCount++] = got;
			// (a used slot below this one was enabled already)
		}
		if (got == slot)
			continue;

		TRACE_ERROR("slot %" B_PRId32 " not given back (%u)\n", slot, got);
		if (got != 0 && got < XHCI_MAX_DEVICES && !used[got]
			&& fillerCount < XHCI_MAX_DEVICES) {
			fillers[fillerCount++] = got;
		}
		for (int32 other = slot; other < XHCI_MAX_DEVICES; other++) {
			if (used[other]) {
				used[other] = false;
				_LosePort(SLOT_1_RH_PORT_GET(_ReadContext(
					&fDevices[other].input_ctx->slot.dwslot1)));
			}
		}
		break;
	}

	for (int32 i = 0; i < fillerCount; i++)
		DisableSlot(fillers[i]);
	return result;
}


/*!	After the controller is reset, every device gets its old slot back and is
	reset, addressed and configured again, its queued transfers continuing. A
	hub comes before the devices behind it.

	A device that does not come back the same, or whose driver wants it as a
	new one, is enumerated anew: one on a port of the controller because that
	port reports a connection change, one behind a hub because the hub is told
	to add it again. When a hub does not come back, what is behind it goes with
	it. An error means that the controller does not carry out commands.
*/
status_t
XHCI::_ResetResumeDevices()
{
	const bigtime_t start = system_time();
	bool used[XHCI_MAX_DEVICES] = {};
	for (int32 slot = 1; slot < XHCI_MAX_DEVICES; slot++) {
		xhci_device* device = &fDevices[slot];
		used[slot] = device->slot != 0 && device->input_ctx != NULL;
		device->awake = false;
	}

	status_t result = _EnableOldSlots(used);

	int32 resumed = 0, lost = 0;
	for (uint8 depth = 1; depth <= XHCI_MAX_HUB_DEPTH; depth++) {
		for (int32 slot = 1; slot < XHCI_MAX_DEVICES; slot++) {
			xhci_device* device = &fDevices[slot];
			Device* usbDevice = used[slot] ? device->usb_device : NULL;
			if (usbDevice == NULL) {
				if (used[slot] && depth == 1) {
					_LosePort(SLOT_1_RH_PORT_GET(_ReadContext(
						&device->input_ctx->slot.dwslot1)));
				}
				continue;
			}
			if (usbDevice->Depth() != depth)
				continue;

			Hub* hub = usbDevice->Parent() == fRootHub
				? NULL : (Hub*)usbDevice->Parent();
			if (hub != NULL
				&& !((xhci_device*)hub->ControllerCookie())->awake) {
				lost++;
				continue;
			}

			status_t status;
			if (usbDevice->IsToAddAgain())
				status = B_INTERRUPTED;
			else if (system_time() - start >= XHCI_WAKE_LIMIT)
				status = B_TIMED_OUT;
			else
				status = _ResetResumeDevice(device, hub, start);
			if (status == B_OK) {
				device->awake = true;
				resumed++;
				continue;
			}

			lost++;
			uint32 rootPort = SLOT_1_RH_PORT_GET(
				_ReadContext(&device->input_ctx->slot.dwslot1));
			if (hub == NULL)
				_LosePort(rootPort);
			else
				usbDevice->AddAgain();
			TRACE_ALWAYS("slot %" B_PRId32 " (root port %" B_PRIu32 ", %s): "
				"%s, enumerating again\n", slot, rootPort,
				hub == NULL ? "direct" : "behind a hub",
				status == B_INTERRUPTED ? "its driver wants a new device"
					: strerror(status));
		}
	}

	TRACE_ALWAYS("after reset: %" B_PRId32 " devices set up again, %" B_PRId32
		" enumerated anew, in %" B_PRIdBIGTIME " ms\n", resumed, lost,
		(system_time() - start) / 1000);
	return result;
}


/*!	Resets a port of the controller, for the device that was on it. */
status_t
XHCI::_ResetRootPort(uint8 port, bigtime_t connectUntil)
{
	// A device that was powered off in the sleep takes a moment to connect
	// again (Linux waits for the ports to settle, too).
	uint32 portStatus = ReadOpReg(XHCI_PORTSC(port));
	while ((portStatus & PS_CCS) == 0 && system_time() < connectUntil) {
		snooze(50000);
		portStatus = ReadOpReg(XHCI_PORTSC(port));
	}
	if ((portStatus & PS_CCS) == 0)
		return B_DEV_NOT_READY;

	// Reset the port: a USB 2 port is enabled by it; a SuperSpeed one trains
	// by itself, or needs a warm reset.
	bool superSpeed = fPortSpeeds[port] >= USB_SPEED_SUPERSPEED;
	if (!superSpeed || (portStatus & PS_PED) == 0) {
		WriteOpReg(XHCI_PORTSC(port), (portStatus & ~PS_CLEAR)
			| (superSpeed ? PS_WPR : PS_PR));
		for (int32 i = 0; i < 50; i++) {
			snooze(5000);
			portStatus = ReadOpReg(XHCI_PORTSC(port));
			if ((portStatus & PS_PR) == 0 && (portStatus & PS_PED) != 0)
				break;
		}
		snooze(USB_DELAY_PORT_RESET_RECOVERY);
		portStatus = ReadOpReg(XHCI_PORTSC(port));
	}
	WriteOpReg(XHCI_PORTSC(port), (portStatus & ~PS_CLEAR) | PS_CSC | PS_PEC
		| PS_WRC | PS_PRC | PS_PLC | PS_CEC);
	if ((portStatus & PS_PED) == 0 || (portStatus & PS_CCS) == 0)
		return B_DEV_NOT_READY;
	return B_OK;
}


/*!	\a hub is NULL for a device on a port of the controller itself. */
status_t
XHCI::_ResetResumeDevice(xhci_device* device, Hub* hub, bigtime_t start)
{
	const uint32 rootPort = SLOT_1_RH_PORT_GET(
		_ReadContext(&device->input_ctx->slot.dwslot1));
	status_t status;
	if (hub != NULL) {
		status = hub->ResumePort(device->usb_device,
			((xhci_device*)hub->ControllerCookie())->ports_powered
				+ XHCI_WAKE_CONNECT_TIME);
	} else if (rootPort >= 1 && rootPort <= fPortCount) {
		status = _ResetRootPort(rootPort - 1, start + XHCI_WAKE_CONNECT_TIME);
	} else
		status = B_BAD_VALUE;
	if (status != B_OK)
		return status;

	// The rings start over, with the transfers that were queued.
	uint32 endpointFlags = 0;
	for (int32 i = 0; i < XHCI_MAX_ENDPOINTS - 1; i++) {
		xhci_endpoint* endpoint = &device->endpoints[i];
		if (endpoint->trbs == NULL)
			continue;
		_RebuildRing(endpoint);
		if (i > 0)
			endpointFlags |= 1 << (i + 1);
	}

	status = _ConfigureResetDevice(device, endpointFlags);
	if (status == B_OK
		&& (device->usb_device->Type() & USB_OBJECT_HUB) != 0) {
		status = ((Hub*)device->usb_device)->ResumePorts();
		device->ports_powered = system_time();
	}
	if (status != B_OK) {
		// The queued transfers are canceled when the hub lets go of the
		// device.
		return status;
	}

	for (int32 i = 1; i < XHCI_MAX_ENDPOINTS - 1; i++)
		_WakeEndpoint(&device->endpoints[i]);

	TRACE_ALWAYS("slot %u (root port %" B_PRIu32 ", depth %u): set up again "
		"after reset, address %u\n", device->slot, rootPort,
		device->usb_device->Depth(), device->address);
	return B_OK;
}


/*!	Writes an endpoint's ring anew, with the transfers that are queued, in
	their order. In one go under the lock, so that a transfer can be canceled
	at any other moment. The controller does not know the ring yet.
*/
void
XHCI::_RebuildRing(xhci_endpoint* endpoint)
{
	DoublyLinkedList<xhci_td> unused;

	MutexLocker locker(endpoint->lock);
	_RebuildRingLocked(endpoint, unused);
	locker.Unlock();

	_FreeDescriptors(unused);
}


/*!	The caller has the endpoint locked, and frees the descriptors in \a unused
	after that.
*/
void
XHCI::_RebuildRingLocked(xhci_endpoint* endpoint,
	DoublyLinkedList<xhci_td>& unused)
{
	DoublyLinkedList<xhci_td> queued;
	queued.TakeFrom(&endpoint->td_list);
	memset(endpoint->trbs, 0, sizeof(xhci_trb) * XHCI_ENDPOINT_RING_SIZE);
	endpoint->used = 0;
	endpoint->next = 0;
	endpoint->ring_clears++;
	endpoint->needs_restart = false;
	endpoint->status = 0;
	while (xhci_td* td = queued.RemoveHead()) {
		// (without a transfer it was canceled)
		if (td->transfer == NULL
			|| _LinkDescriptorLocked(td, endpoint) != B_OK) {
			unused.Add(td);
		}
		// When _RestartRing() is waiting for the controller, it gives them their
		// place on the ring after that.
	}
}


/*!	Whether the endpoint sleeps and the controller does not use its ring. Before
	such an endpoint runs again, the controller is reset, and starts at the
	beginning of the ring; or the device is added as a new one, and this
	endpoint is removed. So there is nothing to tell the controller, and it would
	refuse the command after the reset. The endpoint is locked.
*/
bool
XHCI::_IsRingUnknown(xhci_endpoint* endpoint)
{
	if (!endpoint->asleep)
		return false;

	const uint8 state = _GetEndpointState(endpoint);
	return state == ENDPOINT_STATE_STOPPED || state == ENDPOINT_STATE_DISABLED;
}


/*!	Lets the endpoint run again, with what is queued. */
void
XHCI::_WakeEndpoint(xhci_endpoint* endpoint)
{
	if (endpoint->trbs == NULL)
		return;

	MutexLocker locker(endpoint->lock);
	endpoint->asleep = false;
	if (!endpoint->td_list.IsEmpty())
		_RingIfAllowed(endpoint);
}


/*!	Tells the controller that the endpoint has work, which also starts an
	endpoint that is stopped. The endpoint is locked, so that nobody stops it
	between the check and the doorbell.
*/
void
XHCI::_RingIfAllowed(xhci_endpoint* endpoint)
{
	if (!endpoint->recovering && !endpoint->asleep && !endpoint->needs_restart
		&& endpoint->doorbell_holds == 0 && !fDead) {
		Ring(endpoint->device->slot, endpoint->id + 1);
	}
}


/*!	The counterpart of doorbell_holds++. The endpoint is locked. With \a ring,
	the transfers that were queued meanwhile start.
*/
void
XHCI::_ReleaseDoorbell(xhci_endpoint* endpoint, bool ring)
{
	// (it is 0 when the endpoint was removed meanwhile)
	if (endpoint->doorbell_holds > 0)
		endpoint->doorbell_holds--;

	if (ring && endpoint->device != NULL && !endpoint->td_list.IsEmpty())
		_RingIfAllowed(endpoint);
}


/*!	How often to send the commands that stop an endpoint and give it the new start
	of its ring. Without \a patient that is twice, without a pause, and then the
	controller is not stopped for a refusal. The endpoint is locked.
*/
xhci_tries
XHCI::_Tries(xhci_endpoint* endpoint, bool patient)
{
	xhci_tries tries;
	tries.patient = patient;
	tries.count = patient ? kEndpointTries : 1;
	tries.refusals = 0;
	tries.end = atomic_get64(&endpoint->tries_time) + kEndpointTriesTime;
	return tries;
}


/*!	Called for every refusal, with the number of the try, from 0 on. Returns
	whether it was the last one. One refusal alone can be a doorbell that was late,
	so the time does not end the tries before the second. The time is the sum of
	what the commands took and the pauses, see _WaitForCommand(). (With two threads
	that try at the same time, it is the sum of both.)
*/
bool
XHCI::_IsLastTry(xhci_endpoint* endpoint, xhci_tries& tries, int32 i)
{
	tries.refusals++;
	return i >= tries.count || (tries.refusals >= 2
		&& atomic_get64(&endpoint->tries_time) >= tries.end);
}


void
XHCI::_PauseTries(xhci_endpoint* endpoint)
{
	snooze(kEndpointTryInterval);
	atomic_add64(&endpoint->tries_time, kEndpointTryInterval);
}


/*!	Stops an endpoint, also one that is halted. The caller holds the doorbell
	and does not have the lock: a transfer that completes meanwhile needs it.
*/
status_t
XHCI::_StopForRestart(xhci_endpoint* endpoint, xhci_tries& tries)
{
	for (int32 i = 0; ; i++) {
		if (endpoint->device == NULL) {
			// removed meanwhile
			return B_NO_INIT;
		}

		status_t status = StopEndpoint(false, endpoint);
		if (status == B_DEV_STALLED) {
			// Only exit from a Halted state is a RESET. (XHCI 1.2 § 4.8.3 p163.)
			TRACE("endpoint %u of slot %u is halted, reset!\n", endpoint->id,
				endpoint->device->slot);
			status = ResetEndpoint(false, endpoint);
		}

		// It is possible that the endpoint was stopped by the controller at the
		// same time our STOP command was in progress, causing a "Context State"
		// error, or that another thread was first. In that case, try again; if
		// the endpoint is already stopped, StopEndpoint will notice this.
		// (XHCI 1.2 § 4.6.9 p137.)
		if (status != B_IO_ERROR || _IsLastTry(endpoint, tries, i))
			return status;
		if (i > 0)
			_PauseTries(endpoint);
	}
}


/*!	Whether a transfer on the ring uses the memory of its caller, and not a
	buffer of this driver. The endpoint is locked.
*/
bool
XHCI::_HasCallersMemory(xhci_endpoint* endpoint)
{
	for (xhci_td* td = endpoint->td_list.Head(); td != NULL;
			td = endpoint->td_list.GetNext(td)) {
		if (td->on_ring && td->dma_vecs != NULL)
			return true;
	}
	return false;
}


/*!	For an endpoint that the controller still refused to stop, or to give the new
	start of its ring, after all tries. Returns whether the controller was stopped
	for that. It is only when the endpoint runs, and could write to the memory of
	a caller, or read it, after the transfer has ended. An endpoint in another
	state does not run before its doorbell rings, and needs_restart prevents that
	until the controller has accepted a new start. The endpoint is locked.
*/
bool
XHCI::_StopIfInUse(xhci_endpoint* endpoint)
{
	const uint8 state = _GetEndpointState(endpoint);
	if (state != ENDPOINT_STATE_RUNNING || !_HasCallersMemory(endpoint)
		|| !Lock()) {
		return false;
	}

	char reason[96];
	snprintf(reason, sizeof(reason), "endpoint %u of slot %u does not stop "
		"(completion code %u, state %u)", endpoint->id, endpoint->device->slot,
		endpoint->refusal, state);
	_StopForGood(reason);
	Unlock();
	return true;
}


/*!	Takes the transfers from the descriptors of a locked endpoint, for
	_EndTransfers(). There is room for them in XHCI_MAX_TRANSFERS.
*/
int32
XHCI::_TakeTransfers(xhci_endpoint* endpoint, Transfer** transfers)
{
	int32 count = 0;
	for (xhci_td* td = endpoint->td_list.Head(); td != NULL;
			td = endpoint->td_list.GetNext(td)) {
		if (td->transfer == NULL)
			continue;

		transfers[count++] = td->transfer;
		td->transfer = NULL;
	}
	return count;
}


/*!	Must not be called with the endpoint locked. With \a force the callbacks are
	not called.
*/
void
XHCI::_EndTransfers(Transfer** transfers, int32 count, status_t status,
	bool force)
{
	for (int32 i = 0; i < count; i++) {
		if (!force)
			transfers[i]->Finished(status, 0);
		delete transfers[i];
	}
}


/*!	Frees descriptors that the controller does not use. A transfer that one
	still has gets an error.
*/
void
XHCI::_FreeDescriptors(DoublyLinkedList<xhci_td>& tdList, bool force)
{
	while (xhci_td* td = tdList.RemoveHead()) {
		Transfer* transfer = td->transfer;
		FreeDescriptor(td);
		if (transfer != NULL)
			_EndTransfers(&transfer, 1, B_DEV_NOT_READY, force);
	}
}


/*!	For descriptors that the controller may use for ever. They are not freed. A
	transfer that one still has gets an error.
*/
void
XHCI::_KeepDescriptors(DoublyLinkedList<xhci_td>& tdList)
{
	while (xhci_td* td = tdList.RemoveHead()) {
		Transfer* transfer = td->transfer;
		td->transfer = NULL;
		if (transfer != NULL)
			_EndTransfers(&transfer, 1, B_DEV_NOT_READY);
	}
}


/*!	Lets a stopped endpoint go on at the first free place of its ring, and clears
	the rest. The caller has the lock, holds the doorbell, and has taken the
	transfers. The lock is released for the commands. The ring does not change
	in that time, because the controller may turn out to run after all.

	\a tdList is for _FreeDescriptors(). On success it has what was on the ring.
	If the controller refuses, that stays with the endpoint, as it may still be
	used, and \a tdList has what was queued meanwhile. When the endpoint still
	runs then, with the memory of a caller, the controller is stopped, and that is
	a success. That needs \a tries that are patient.

	The endpoint may also be one that _StopForRestart() did not stop.
*/
status_t
XHCI::_RestartRing(xhci_endpoint* endpoint, MutexLocker& endpointLocker,
	DoublyLinkedList<xhci_td>& tdList, xhci_tries& tries)
{
	while (endpoint->restarting && _HasCallersMemory(endpoint)) {
		// Another thread is doing it. Until it is done, the caller must not end
		// the transfers. It only waits for the controller, so not for us.
		endpointLocker.Unlock();
		snooze(1000);
		endpointLocker.Lock();
		if (endpoint->trbs == NULL)
			return B_OK;
	}

	if (endpoint->restarting) {
		// Another thread is doing it, and takes care of what is on the ring.
		xhci_td* next = endpoint->td_list.Head();
		while (xhci_td* td = next) {
			next = endpoint->td_list.GetNext(td);
			if (!td->on_ring) {
				_UnlinkDescriptorForPipe(td, endpoint);
				tdList.Add(td);
			}
		}
		return B_OK;
	}

	if (_IsRingUnknown(endpoint)) {
		_RebuildRingLocked(endpoint, tdList);
		return B_OK;
	}

	const uint8 slot = endpoint->device->slot;
	const uint8 id = endpoint->id;
	endpoint->restarting = true;

	status_t status;
	uint32 ringClears;
	do {
		ringClears = endpoint->ring_clears;
		const phys_addr_t start = endpoint->trb_addr
			+ endpoint->next * sizeof(xhci_trb);
		endpointLocker.Unlock();

		for (int32 i = 0; ; i++) {
			status = SetTRDequeue(start, 0, id + 1, slot);
			if (status != B_IO_ERROR || endpoint->device == NULL
				|| _IsLastTry(endpoint, tries, i)) {
				break;
			}

			// Most likely it runs after all, or a transfer halted it.
			if (i > 0)
				_PauseTries(endpoint);
			status = _StopForRestart(endpoint, tries);
			if (status != B_OK)
				break;
		}

		endpointLocker.Lock();
		if (endpoint->trbs == NULL) {
			// removed meanwhile, with its descriptors
			return B_OK;
		}

		// If the computer slept meanwhile, the ring is a new one, which begins at
		// 0. The command can have come after that, also one without an answer.
	} while ((status == B_OK || status == B_TIMED_OUT)
		&& endpoint->ring_clears != ringClears);

	endpoint->restarting = false;
	if (_IsRingUnknown(endpoint)) {
		// The computer went to sleep meanwhile.
		_RebuildRingLocked(endpoint, tdList);
		return B_OK;
	}

	if (status == B_IO_ERROR && endpoint->ring_clears == ringClears
		&& tries.patient && _StopIfInUse(endpoint)) {
		status = B_OK;
	}

	const bool cleared = status == B_OK;
	if (cleared) {
		memset(endpoint->trbs, 0,
			sizeof(xhci_trb) * XHCI_ENDPOINT_RING_SIZE);
		endpoint->ring_clears++;
		endpoint->needs_restart = false;
	} else if (endpoint->ring_clears != ringClears) {
		// The commands failed because the computer slept. The controller was
		// reset, and begins at the start of the new ring.
		status = B_OK;
	} else {
		TRACE_ERROR("endpoint %u of slot %u: could not restart the ring: %s "
			"(completion code %u, state %u)\n", id, slot, strerror(status),
			endpoint->refusal, _GetEndpointState(endpoint));
		endpoint->needs_restart = true;
	}

	xhci_td* next = endpoint->td_list.Head();
	while (xhci_td* td = next) {
		next = endpoint->td_list.GetNext(td);
		// (what is on the ring was cancelled by the caller)
		if (td->on_ring ? cleared : (status != B_OK || td->transfer == NULL)) {
			_UnlinkDescriptorForPipe(td, endpoint);
			tdList.Add(td);
		} else if (!td->on_ring)
			_WriteRingEntries(td, endpoint);
	}
	return status;
}


/*!	Tries again to restart an endpoint for which that failed before. The
	transfers that were on its ring have ended then. A cancel would do it too,
	but ControlPipe does not cancel when a new transfer is refused. Sends
	commands, so the endpoint must not be locked.
*/
void
XHCI::_RepairEndpoint(xhci_endpoint* endpoint)
{
	// (not locked yet, as this is on the way of every transfer)
	if (!endpoint->needs_restart)
		return;

	MutexLocker endpointLocker(endpoint->lock);
	if (endpoint->trbs == NULL || !endpoint->needs_restart
		|| endpoint->recovering || endpoint->asleep
		|| endpoint->doorbell_holds > 0) {
		return;
	}

	// This is on the way of a new transfer, and can be the thread that finishes
	// all of them. So it does not try for long, unless the controller still uses
	// the memory of a caller: that ends here, one way or the other.
	xhci_tries tries = _Tries(endpoint,
		_GetEndpointState(endpoint) == ENDPOINT_STATE_RUNNING
			&& _HasCallersMemory(endpoint));
	endpoint->doorbell_holds++;
	endpointLocker.Unlock();
	status_t status = _StopForRestart(endpoint, tries);
	endpointLocker.Lock();
	if (endpoint->trbs == NULL)
		return;
	if (!endpoint->needs_restart) {
		// A cancel or a wake repaired it meanwhile. New transfers can be on the
		// ring already.
		_ReleaseDoorbell(endpoint, true);
		return;
	}

	// What other threads queued meanwhile is not on the ring yet.
	Transfer* transfers[XHCI_MAX_TRANSFERS];
	int32 transfersCount = 0;
	DoublyLinkedList<xhci_td> tdList;
	if (status == B_OK || status == B_IO_ERROR)
		status = _RestartRing(endpoint, endpointLocker, tdList, tries);
	else {
		// (also when the computer slept, and the ring is a new one)
		endpoint->needs_restart = true;
		transfersCount = _TakeTransfers(endpoint, transfers);
	}
	_ReleaseDoorbell(endpoint, status == B_OK);
	endpointLocker.Unlock();

	// These are transfers of other threads, and their callbacks run in this one.
	// So a driver must not queue a transfer while it holds a lock that the
	// callback of another transfer on the same endpoint takes, unless each of
	// those is queued with that lock held.
	_EndTransfers(transfers, transfersCount, B_DEV_NOT_READY);
	_FreeDescriptors(tdList);
}


status_t
XHCI::_ConfigureResetDevice(xhci_device* device, uint32 endpointFlags)
{
	Device* usbDevice = device->usb_device;
	fDcba->baseAddress[device->slot] = device->device_ctx_addr;
	memset(device->device_ctx, 0,
		sizeof(*device->device_ctx) << fContextSizeShift);

	// The input context as at the device's first addressing: the slot and
	// EP0 only, one context entry; the endpoints come with Configure
	// Endpoint below.
	_WriteContext(&device->input_ctx->input.dropFlags, 0);
	_WriteContext(&device->input_ctx->input.addFlags, 3);
	uint32 dwslot0 = _ReadContext(&device->input_ctx->slot.dwslot0);
	const uint32 dwslot1 = _ReadContext(&device->input_ctx->slot.dwslot1);
	const uint32 dwslot2 = _ReadContext(&device->input_ctx->slot.dwslot2);
	const bool isHub = (dwslot0 & SLOT_0_HUB_BIT) != 0;
	_WriteContext(&device->input_ctx->slot.dwslot0,
		(dwslot0 & ~(SLOT_0_NUM_ENTRIES(0x1f) | SLOT_0_HUB_BIT))
			| SLOT_0_NUM_ENTRIES(1));
	// That it is a hub, with how many ports, comes with Configure Endpoint,
	// too (xHCI 1.2, 4.6.6 and 6.2.2).
	_WriteContext(&device->input_ctx->slot.dwslot1,
		dwslot1 & ~SLOT_1_NUM_PORTS(0xff));
	if (isHub) {
		_WriteContext(&device->input_ctx->slot.dwslot2,
			dwslot2 & ~SLOT_2_TT_TIME(3));
	}
	_WriteContext(&device->input_ctx->slot.dwslot3, 0);
	status_t status = SetAddress(device->input_ctx_addr, false, device->slot);
	if (status != B_OK) {
		// Try it in two steps (BSR first), as Linux does for devices that
		// want it.
		memset(device->device_ctx, 0,
			sizeof(*device->device_ctx) << fContextSizeShift);
		status = SetAddress(device->input_ctx_addr, true, device->slot);
		if (status == B_OK) {
			snooze(10000);
			status = SetAddress(device->input_ctx_addr, false, device->slot);
		}
	}
	_WriteContext(&device->input_ctx->slot.dwslot0, dwslot0);
	_WriteContext(&device->input_ctx->slot.dwslot1, dwslot1);
	_WriteContext(&device->input_ctx->slot.dwslot2, dwslot2);
	if (status != B_OK)
		return status;
	device->address = SLOT_3_DEVICE_ADDRESS_GET(_ReadContext(
		&device->device_ctx->slot.dwslot3));
	snooze(USB_DELAY_SET_ADDRESS);

	if (endpointFlags != 0 || isHub) {
		_WriteContext(&device->input_ctx->slot.dwslot0,
			(dwslot0 & ~SLOT_0_NUM_ENTRIES(0x1f))
				| SLOT_0_NUM_ENTRIES(XHCI_MAX_ENDPOINTS - 1));
		_WriteContext(&device->input_ctx->input.dropFlags, 0);
		_WriteContext(&device->input_ctx->input.addFlags, endpointFlags | 1);
		status = ConfigureEndpoint(device->input_ctx_addr, false,
			device->slot);
		if (status != B_OK)
			return status;
	}

	_WakeEndpoint(&device->endpoints[0]);

	// A different device can share the vendor and product IDs. Check
	// the entire descriptor before restoring the old configuration.
	usb_device_descriptor descriptor;
	size_t actualLength = 0;
	status = usbDevice->DefaultPipe()->SendRequest(
		USB_REQTYPE_DEVICE_IN | USB_REQTYPE_STANDARD,
		USB_REQUEST_GET_DESCRIPTOR, USB_DESCRIPTOR_DEVICE << 8, 0,
		sizeof(descriptor), &descriptor, sizeof(descriptor), &actualLength);
	const usb_device_descriptor* known = usbDevice->DeviceDescriptor();
	if (status != B_OK || actualLength != sizeof(descriptor)
		|| memcmp(&descriptor, known, sizeof(descriptor)) != 0) {
		return status != B_OK ? status : B_DEV_NOT_READY;
	}
	if (device->serial != 0) {
		uint64 serial = 0;
		status = _ReadSerial(usbDevice, serial);
		if (status != B_OK && status != B_ENTRY_NOT_FOUND) {
			TRACE_ALWAYS("slot %u: its serial number is not readable\n",
				device->slot);
			return status;
		}
		if (serial != device->serial) {
			TRACE_ALWAYS("slot %u: a disk with another serial number\n",
				device->slot);
			return B_DEV_NOT_READY;
		}
	}

	const usb_configuration_info* configuration = usbDevice->Configuration();
	if (configuration != NULL) {
		status = usbDevice->DefaultPipe()->SendRequest(
			USB_REQTYPE_DEVICE_OUT | USB_REQTYPE_STANDARD,
			USB_REQUEST_SET_CONFIGURATION,
			configuration->descr->configuration_value, 0, 0, NULL, 0, NULL);
		if (status != B_OK)
			return status;

		for (size_t i = 0; i < configuration->interface_count; i++) {
			const usb_interface_info* active
				= configuration->interface[i].active;
			if (active == NULL || active->descr->alternate_setting == 0)
				continue;
			usbDevice->DefaultPipe()->SendRequest(
				USB_REQTYPE_INTERFACE_OUT | USB_REQTYPE_STANDARD,
				USB_REQUEST_SET_INTERFACE, active->descr->alternate_setting,
				active->descr->interface_number, 0, NULL, 0, NULL);
		}
	}
	return B_OK;
}
// SPDX-SnippetEnd


status_t
XHCI::SubmitTransfer(Transfer* transfer)
{
	// short circuit the root hub
	if (transfer->TransferPipe()->DeviceAddress() == 1)
		return fRootHub->ProcessTransfer(this, transfer);

	TRACE("SubmitTransfer(%p)\n", transfer);
	Pipe* pipe = transfer->TransferPipe();
	if ((pipe->Type() & USB_OBJECT_CONTROL_PIPE) != 0)
		return SubmitControlRequest(transfer);
	return SubmitNormalRequest(transfer);
}


status_t
XHCI::SubmitControlRequest(Transfer* transfer)
{
	Pipe* pipe = transfer->TransferPipe();
	usb_request_data* requestData = transfer->RequestData();
	bool directionIn = (requestData->RequestType & USB_REQTYPE_DEVICE_IN) != 0;

	TRACE("SubmitControlRequest() length %d\n", requestData->Length);

	xhci_endpoint* endpoint = (xhci_endpoint*)pipe->ControllerCookie();
	if (endpoint == NULL) {
		TRACE_ERROR("control pipe has no endpoint!\n");
		return B_BAD_VALUE;
	}
	if (endpoint->device == NULL) {
		panic("endpoint is not initialized!");
		return B_NO_INIT;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (endpoint->asleep) {
		// It would run before the device has its address again.
		return B_DEV_NOT_READY;
	}
	// SPDX-SnippetEnd

	if (transfer->IsPhysical()) {
		// We don't handle this case.
		return B_NOT_SUPPORTED;
	}

	status_t status = transfer->InitKernelAccess();
	if (status != B_OK)
		return status;

	xhci_td* descriptor = CreateDescriptor(3, 1, requestData->Length);
	if (descriptor == NULL)
		return B_NO_MEMORY;
	descriptor->transfer = transfer;

	// Setup Stage
	uint8 index = 0;
	memcpy(&descriptor->trbs[index].address, requestData,
		sizeof(usb_request_data));
	descriptor->trbs[index].status = TRB_2_IRQ(0) | TRB_2_BYTES(8);
	descriptor->trbs[index].flags
		= TRB_3_TYPE(TRB_TYPE_SETUP_STAGE) | TRB_3_IDT_BIT | TRB_3_CYCLE_BIT;
	if (requestData->Length > 0) {
		descriptor->trbs[index].flags |=
			directionIn ? TRB_3_TRT_IN : TRB_3_TRT_OUT;
	}

	index++;

	// Data Stage (if any)
	if (requestData->Length > 0) {
		descriptor->trbs[index].address = descriptor->buffer_addrs[0];
		descriptor->trbs[index].status = TRB_2_IRQ(0)
			| TRB_2_BYTES(requestData->Length)
			| TRB_2_TD_SIZE(0);
		descriptor->trbs[index].flags = TRB_3_TYPE(TRB_TYPE_DATA_STAGE)
			| (directionIn ? TRB_3_DIR_IN : 0)
			| TRB_3_CYCLE_BIT;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (directionIn) {
			// Without this, nothing tells that the device sent less than was
			// asked for: the event at the end is about the status stage, which
			// has no data. Linux does the same (xhci-ring.c,
			// xhci_queue_ctrl_tx()).
			descriptor->trbs[index].flags |= TRB_3_ISP_BIT;
		}
		// SPDX-SnippetEnd

		if (!directionIn) {
			transfer->PrepareKernelAccess();
			memcpy(descriptor->buffers[0],
				(uint8*)transfer->Vector()[0].base, requestData->Length);
		}

		index++;
	}

	// Status Stage
	descriptor->trbs[index].address = 0;
	descriptor->trbs[index].status = TRB_2_IRQ(0);
	descriptor->trbs[index].flags = TRB_3_TYPE(TRB_TYPE_STATUS_STAGE)
			| TRB_3_CHAIN_BIT | TRB_3_ENT_BIT | TRB_3_CYCLE_BIT;
		// The CHAIN bit must be set when using an Event Data TRB
		// (XHCI 1.2 § 6.4.1.2.3 Table 6-31 p472).

	// Status Stage is an OUT transfer when the device is sending data
	// (XHCI 1.2 § 4.11.2.2 Table 4-7 p213), otherwise set the IN bit.
	if (requestData->Length == 0 || !directionIn)
		descriptor->trbs[index].flags |= TRB_3_DIR_IN;

	descriptor->trb_used = index + 1;

	status = _LinkDescriptorForPipe(descriptor, endpoint);
	if (status != B_OK) {
		FreeDescriptor(descriptor);
		return status;
	}

	return B_OK;
}


status_t
XHCI::SubmitNormalRequest(Transfer* transfer)
{
	TRACE("SubmitNormalRequest() length %" B_PRIuSIZE "\n", transfer->FragmentLength());

	Pipe* pipe = transfer->TransferPipe();
	usb_isochronous_data* isochronousData = transfer->IsochronousData();
	bool directionIn = (pipe->Direction() == Pipe::In);

	xhci_endpoint* endpoint = (xhci_endpoint*)pipe->ControllerCookie();
	if (endpoint == NULL) {
		TRACE_ERROR("pipe has no endpoint!\n");
		return B_BAD_VALUE;
	}
	if (endpoint->device == NULL) {
		panic("endpoint is not initialized!");
		return B_NO_INIT;
	}
	if (isochronousData != NULL && transfer->IsPhysical())
		return B_NOT_SUPPORTED;
	if (transfer->IsPhysical() && transfer->IsFragmented())
		return B_BAD_VALUE;

	status_t status = transfer->InitKernelAccess();
	if (status != B_OK)
		return status;

	// TRBs within a TD must be "grouped" into TD Fragments, which mostly means
	// that a max_burst_payload boundary cannot be crossed within a TRB, but
	// only between TRBs. More than one TRB can be in a TD Fragment, but we keep
	// things simple by setting trbSize to the MBP. (XHCI 1.2 § 4.11.7.1 p235.)
	size_t trbSize = endpoint->max_burst_payload;

	if (isochronousData != NULL) {
		if (isochronousData->packet_count == 0)
			return B_BAD_VALUE;

		// Each isochronous packet is a separate TD and may be shorter than the
		// endpoint's max_burst_payload or max packet size.
		trbSize = 0;
		size_t totalLength = 0;
		for (uint32 i = 0; i < isochronousData->packet_count; i++) {
			size_t packetLength = isochronousData->packet_descriptors[i].request_length;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
			// A packet may be as large as one service interval: several
			// transactions on a high-bandwidth endpoint. air/OS 6d877da057.
			if (packetLength == 0
				|| packetLength > endpoint->max_burst_payload)
				return B_BAD_VALUE;
// SPDX-SnippetEnd

			totalLength += packetLength;
			trbSize = max_c(trbSize, packetLength);
		}
		if (totalLength != transfer->FragmentLength())
			return B_BAD_VALUE;
	}

	// Now that we know trbSize, compute the count.
	int32 trbCount;
	if (isochronousData != NULL)
		trbCount = isochronousData->packet_count;
	else
		trbCount = (transfer->FragmentLength() + trbSize - 1) / trbSize;

	generic_io_vec* transferVec = transfer->Vector();
	generic_size_t transferVecOffset = 0;
	if (transfer->IsPhysical()) {
		trbSize = 0;
		trbCount = 0;

		for (size_t i = 0; i < transfer->VectorCount(); i++) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The 32-bit check is made on the device addresses, once the
			// vecs are mapped (_MapPhysicalVecs()).
			// SPDX-SnippetEnd
			trbCount += (transferVec[i].length + endpoint->max_burst_payload - 1)
				/ endpoint->max_burst_payload;
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	// Packets of different sizes must sit in one buffer. One buffer per
	// packet, each the size of the largest, makes WriteDescriptor skip the
	// tail of a short packet and the next packet reads the wrong bytes.
	// RenkuOS 3f4ee2d0fa.
	xhci_td* td;
	if (isochronousData != NULL)
		td = CreateDescriptor(trbCount, 1, transfer->FragmentLength());
	else
		td = CreateDescriptor(trbCount, trbCount, trbSize);
	// SPDX-SnippetEnd
	if (td == NULL)
		return B_NO_MEMORY;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (transfer->IsPhysical()) {
		// The controller gets the device addresses of the vecs, not the
		// physical addresses the caller passed.
		status = _MapPhysicalVecs(td, transfer, directionIn);
		if (status != B_OK) {
			FreeDescriptor(td);
			return status;
		}
		transferVec = td->dma_vecs;
	}
	// SPDX-SnippetEnd

	// Normal Stage
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	const size_t maxPacketSize = endpoint->max_packet_size;
	// SPDX-SnippetEnd
	size_t remaining = transfer->FragmentLength();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	size_t isochronousOffset = 0;
	// SPDX-SnippetEnd
	for (int32 i = 0; i < trbCount; i++) {
		phys_addr_t address;
		generic_size_t trbLength;
		if (!transfer->IsPhysical()) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 David Beckman
			// SPDX-License-Identifier: MIT
			if (isochronousData != NULL) {
				address = td->buffer_addrs[0] + isochronousOffset;
			// SPDX-SnippetEnd
				trbLength = isochronousData->packet_descriptors[i].request_length;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 David Beckman
				// SPDX-License-Identifier: MIT
				isochronousOffset += trbLength;
			} else {
				address = td->buffer_addrs[i];
				// SPDX-SnippetEnd
				trbLength = (remaining < trbSize) ? remaining : trbSize;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 David Beckman
			// SPDX-License-Identifier: MIT
			}
			// SPDX-SnippetEnd
		} else {
			address = transferVec->base + transferVecOffset;
			trbLength = transferVec->length - transferVecOffset;
			if (trbLength > endpoint->max_burst_payload)
				trbLength = endpoint->max_burst_payload;

			transferVecOffset += trbLength;
			if (transferVecOffset == transferVec->length) {
				transferVec++;
				transferVecOffset = 0;
			}
		}

		remaining -= trbLength;

		// The "TD Size" field of a transfer TRB indicates the number of
		// remaining maximum-size *packets* in this TD, *not* including the
		// packets in the current TRB, and capped at 31 if there are more
		// than 31 packets remaining in the TD. (XHCI 1.2 § 4.11.2.4 p218.)
		int32 tdSize = 0;
		if (isochronousData == NULL) {
			tdSize = (remaining + maxPacketSize - 1) / maxPacketSize;
			if (tdSize > 31)
				tdSize = 31;
		}

		td->trbs[i].address = address;
		td->trbs[i].status = TRB_2_IRQ(0)
			| TRB_2_BYTES(trbLength)
			| TRB_2_TD_SIZE(tdSize);
		td->trbs[i].flags = TRB_3_TYPE(TRB_TYPE_NORMAL)
			| TRB_3_CYCLE_BIT | TRB_3_CHAIN_BIT;

		td->trb_used++;
	}

	// Isochronous-specific.
	if (isochronousData != NULL) {
		// This is an isochronous transfer; it should have one TD per packet.
		for (uint32 i = 0; i < isochronousData->packet_count; i++) {
			td->trbs[i].flags &= ~(TRB_3_TYPE(TRB_TYPE_NORMAL));
			td->trbs[i].flags |= TRB_3_TYPE(TRB_TYPE_ISOCH);

			if (i != (isochronousData->packet_count - 1)) {
				// For all but the last TD, generate events (but not interrupts) on short packets.
				// (The last TD uses the regular Event Data TRB.)
				td->trbs[i].flags |= TRB_3_ISP_BIT | TRB_3_BEI_BIT;
				td->trbs[i].flags &= ~TRB_3_CHAIN_BIT;
			}
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
		// Bursts in each TD, and packets in the last burst. Without this a
		// high-bandwidth endpoint is asked for one packet per microframe.
		// (XHCI 1.2 § 4.11.2.3.) SuperSpeed Mult is still not applied.
		// air/OS 6d877da057.
		if (endpoint->max_packet_size == 0) {
			FreeDescriptor(td);
			return B_BAD_VALUE;
		}
		const uint32 packetsPerBurst
			= endpoint->max_burst_payload / endpoint->max_packet_size;
		for (uint32 i = 0; i < isochronousData->packet_count; i++) {
			const uint32 length
				= isochronousData->packet_descriptors[i].request_length;
			uint32 packets = (length + endpoint->max_packet_size - 1)
				/ endpoint->max_packet_size;
			if (packets == 0)
				packets = 1;
			const uint32 bursts
				= (packets + packetsPerBurst - 1) / packetsPerBurst;
			const uint32 residue = packets % packetsPerBurst;
			td->trbs[i].flags |= TRB_3_TBC(bursts - 1)
				| TRB_3_TLBPC(residue == 0
					? packetsPerBurst - 1 : residue - 1);
		}
// SPDX-SnippetEnd

		// Determine the (starting) frame number: if ISO_ASAP is set,
		// we are queueing this "right away", and so want to reset
		// the starting_frame_number. Otherwise we use the passed one.
		uint32 frame;
		if ((isochronousData->flags & USB_ISO_ASAP) != 0
				|| isochronousData->starting_frame_number == NULL) {
			// All reads from the microframe index register must be
			// incremented by 1. (XHCI 1.2 § 4.14.2.1.4 p265.)
			frame = (ReadRunReg32(XHCI_MFINDEX) + 1) >> 3;
			for (uint32 i = 0; i < isochronousData->packet_count; i++)
				td->trbs[i].flags |= TRB_3_ISO_SIA_BIT;
		} else {
			// TODO: We likely to apply FRIDs to each TD. (XHCI 1.2 § 4.11.2.5 p219.)
			frame = *isochronousData->starting_frame_number;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 David Beckman
			// SPDX-License-Identifier: MIT
			// A frame that has already passed makes the next one late too.
			// RenkuOS 8d6303031e.
			uint32 ist = ReadCapReg32(XHCI_HCSPARAMS2) & 0xf;
			uint32 istFrames = (ist & 0x8) != 0 ? (ist & 0x7) : 1;
			uint32 hcFrame = ((ReadRunReg32(XHCI_MFINDEX) + 1) >> 3) & 0x7ff;
			uint32 ahead = (frame - hcFrame) & 0x7ff;
			if (ahead <= istFrames || ahead > 0x400) {
				static int32 sChainFallbacks = 0;
				static bigtime_t sChainFallbackLastLog = 0;
				int32 count = atomic_add(&sChainFallbacks, 1) + 1;
				bigtime_t now = system_time();
				if (now - sChainFallbackLastLog >= 10000000) {
					sChainFallbackLastLog = now;
					dprintf("xhci: iso chain fallback #%" B_PRId32
						" (requested frame %" B_PRIu32 ", hc frame %" B_PRIu32
						", ahead %" B_PRIu32 ", ist %#" B_PRIx32 ")\n",
						count, frame & 0x7ff, hcFrame, ahead, ist);
				}
				uint32 margin = istFrames + 2;
				if (margin < 5)
					margin = 5;
				frame = (hcFrame + margin) & 0x7ff;
			}
			// SPDX-SnippetEnd
			td->trbs[0].flags |= TRB_3_FRID(frame);
		}
		if (isochronousData->starting_frame_number != NULL)
			*isochronousData->starting_frame_number = frame;
	}

	// Set the ENT (Evaluate Next TRB) bit, so that the HC will not switch
	// contexts before evaluating the Link TRB that _LinkDescriptorForPipe
	// will insert, as otherwise there would be a race between us freeing
	// and unlinking the descriptor, and the controller evaluating the Link TRB
	// and thus getting back onto the main ring and executing the Event Data
	// TRB that generates the interrupt for this transfer.
	//
	// Note that we *do not* unset the CHAIN bit in this TRB, thus including
	// the Link TRB in this TD formally, which is required when using the
	// ENT bit. (XHCI 1.2 § 4.12.3 p250.)
	td->trbs[td->trb_used - 1].flags |= TRB_3_ENT_BIT;

	if (!directionIn && !transfer->IsPhysical()) {
		TRACE("copying out iov count %ld\n", transfer->VectorCount());
		status_t status = transfer->PrepareKernelAccess();
		if (status != B_OK) {
			FreeDescriptor(td);
			return status;
		}
		WriteDescriptor(td, transfer->Vector(),
			transfer->VectorCount(), transfer->IsPhysical());
	}

	td->transfer = transfer;
	status = _LinkDescriptorForPipe(td, endpoint);
	if (status != B_OK) {
		FreeDescriptor(td);
		return status;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Returns when the callbacks of the transfers that the controller had finished
	for \a pipe before this call are done. Whoever cancels may free what they
	use. Must be called without a lock that such a callback needs. A callback
	that cancels runs on the thread itself, and has nothing to wait for.
*/
void
XHCI::_WaitForFinished(Pipe* pipe)
{
	if (find_thread(NULL) == fFinishThread)
		return;

	MutexLocker locker(fFinishedLock);
	int64 last = fFinishingPipe == pipe ? fTakenCount : 0;
	int64 number = fTakenCount;
	for (xhci_td* td = fFinishedList.Head(); td != NULL;
			td = fFinishedList.GetNext(td)) {
		number++;
		if (td->transfer != NULL && td->transfer->TransferPipe() == pipe)
			last = number;
	}

	const bigtime_t end = system_time() + kControllerTimeout;
	while (fDoneCount < last && !fStopThreads) {
		locker.Unlock();
		if (system_time() >= end) {
			TRACE_ERROR("a callback does not end, pipe %p\n", pipe);
			return;
		}
		snooze(1000);
		locker.Lock();
	}
}
// SPDX-SnippetEnd


status_t
XHCI::CancelQueuedTransfers(Pipe* pipe, bool force)
{
	xhci_endpoint* endpoint = (xhci_endpoint*)pipe->ControllerCookie();
	if (endpoint == NULL || endpoint->trbs == NULL) {
		// Someone's de-allocated this pipe or endpoint in the meantime.
		// (Possibly AllocateDevice failed, and we were the temporary pipe.)
		return B_NO_INIT;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker endpointLocker(endpoint->lock);

	// An empty endpoint has nothing to cancel. CodyCam's quit hits this
	// after the stream's transfers have already completed.
	// SPDX-SnippetEnd
#ifndef TRACE_USB
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (force && endpoint->used > 0)
	// SPDX-SnippetEnd
#endif
	{
		TRACE_ALWAYS("cancel queued transfers (%" B_PRId8 ") for pipe %p (%d)\n",
			endpoint->used, pipe, pipe->EndpointAddress());
	}

	// Calling the callbacks while holding the endpoint lock could potentially
	// cause deadlocks, so we instead store them in a pointer array. We need
	// to do this separately from freeing the TDs, for in the case we fail
	// to stop the endpoint, we cancel the transfers but do not free the TDs.
	Transfer* transfers[XHCI_MAX_TRANSFERS];
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const int32 transfersCount = _TakeTransfers(endpoint, transfers);
	endpoint->cancels++;
	// It does not come back, so what is queued from now on may go in.
	endpoint->finishing_fragment = NULL;

	// The doorbell would start the endpoint again.
	endpoint->doorbell_holds++;
	xhci_tries tries = _Tries(endpoint, true);
	// SPDX-SnippetEnd

	// It is possible that while waiting for the stop-endpoint command to
	// complete, one of the queued transfers posts a completion event, so in
	// order to avoid a deadlock, we must unlock the endpoint.
	endpointLocker.Unlock();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = _StopForRestart(endpoint, tries);
	// SPDX-SnippetEnd
	endpointLocker.Lock();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 DruSatori (RenkuOS)
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Transfers can have been queued while the endpoint was unlocked. Nothing
	// else finishes them once their TDs are gone, and their pipe would wait for
	// them forever. There are never more TDs than fit in this array.
	Transfer* lateTransfers[XHCI_MAX_TRANSFERS];
	const int32 lateTransfersCount = _TakeTransfers(endpoint, lateTransfers);
	endpoint->cancels++;
	endpoint->finishing_fragment = NULL;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	DoublyLinkedList<xhci_td> tdList;
	if (endpoint->trbs != NULL && (status == B_OK || status == B_IO_ERROR)) {
		// When this fails, the TDs stay with the endpoint, as below.
		status = _RestartRing(endpoint, endpointLocker, tdList, tries);
	} else {
		// We couldn't stop the endpoint. Most likely the device has been
		// removed and the endpoint was stopped by the hardware, or is
		// for some reason busy and cannot be stopped.
		TRACE_ERROR("cancel queued transfers: could not stop endpoint: %s!\n",
			strerror(status));

		// Instead of freeing the TDs, we want to leave them in the endpoint
		// so that when/if the hardware returns, they can be properly unlinked,
		// as otherwise the endpoint could get "stuck" by having the "used"
		// slowly accumulate due to "dead" transfers.
		// (without a ring it was removed meanwhile)
		endpoint->needs_restart = endpoint->trbs != NULL;
	}

	_ReleaseDoorbell(endpoint, status == B_OK);
	// SPDX-SnippetEnd
	endpointLocker.Unlock();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// If the transfer is canceled by force, the one causing the cancel is
	// possibly not the one who initiated the transfer and the callback is likely
	// not safe anymore.
	_EndTransfers(transfers, transfersCount, B_CANCELED, force);
	_EndTransfers(lateTransfers, lateTransfersCount, B_CANCELED, force);
	_FreeDescriptors(tdList, force);
	_WaitForFinished(pipe);
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
XHCI::StartDebugTransfer(Transfer* transfer)
{
	Pipe* pipe = transfer->TransferPipe();
	xhci_endpoint* endpoint = (xhci_endpoint*)pipe->ControllerCookie();
	if (endpoint == NULL)
		return B_BAD_VALUE;

	// Check all locks that we are going to hit when running transfers.
	if (mutex_trylock(&endpoint->lock) != B_OK)
		return B_WOULD_BLOCK;
	if (mutex_trylock(&fFinishedLock) != B_OK) {
		mutex_unlock(&endpoint->lock);
		return B_WOULD_BLOCK;
	}
	if (mutex_trylock(&fEventLock) != B_OK) {
		mutex_unlock(&endpoint->lock);
		mutex_unlock(&fFinishedLock);
		return B_WOULD_BLOCK;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Whoever has to start the endpoint again does not run now.
	const bool stopped = endpoint->doorbell_holds > 0 || endpoint->recovering
		|| endpoint->asleep || endpoint->needs_restart;
	// SPDX-SnippetEnd
	mutex_unlock(&endpoint->lock);
	mutex_unlock(&fFinishedLock);
	mutex_unlock(&fEventLock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (stopped)
		return B_WOULD_BLOCK;
	// SPDX-SnippetEnd

	status_t status = SubmitTransfer(transfer);
	if (status != B_OK)
		return status;

	// The endpoint's last TD is the TD of the just-submitted transfer.
	// Just like EHCI, abuse the callback cookie to hold the TD pointer.
	transfer->SetCallback(NULL, endpoint->td_list.Last());

	return B_OK;
}


status_t
XHCI::CheckDebugTransfer(Transfer* transfer)
{
	xhci_td* transfer_td = (xhci_td*)transfer->CallbackCookie();
	if (transfer_td == NULL)
		return B_NO_INIT;

	// Process events once, and then look for it in the finished list.
	ProcessEvents();
	for (xhci_td* td = fFinishedList.Head(); td != NULL; td = fFinishedList.GetNext(td)) {
		if (td != transfer_td)
			continue;

		// We've found it!
		fFinishedList.Remove(td);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fDoneCount = ++fTakenCount;
		// SPDX-SnippetEnd

		bool directionIn = (transfer->TransferPipe()->Direction() != Pipe::Out);
		status_t status = (td->trb_completion_code == COMP_SUCCESS
			|| td->trb_completion_code == COMP_SHORT_PACKET) ? B_OK : B_ERROR;

		if (status == B_OK && directionIn && !transfer->IsPhysical()) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			ReadDescriptor(td, transfer->Vector(), transfer->VectorCount(),
				transfer->IsPhysical(), SIZE_MAX);
			// SPDX-SnippetEnd
		}

		FreeDescriptor(td);
		transfer->SetCallback(NULL, NULL);
		return status;
	}

	// We didn't find it.
	spin(75);
	return B_DEV_PENDING;
}


void
XHCI::CancelDebugTransfer(Transfer* transfer)
{
	while (CheckDebugTransfer(transfer) == B_DEV_PENDING)
		spin(100);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)


static status_t
acpi_integer(acpi_module_info* acpi, acpi_handle handle, const char* name,
	uint64& value)
{
	acpi_object_type object;
	acpi_data buffer;
	buffer.pointer = &object;
	buffer.length = sizeof(object);
	status_t status = acpi->evaluate_method(handle, name, NULL, &buffer);
	if (status != B_OK)
		return status;
	if (object.object_type != ACPI_TYPE_INTEGER)
		return B_BAD_TYPE;

	value = object.integer.integer;
	return B_OK;
}


static acpi_handle
acpi_child_at(acpi_module_info* acpi, acpi_handle parent, uint64 address)
{
	acpi_handle child = NULL;
	while (acpi->get_next_object(ACPI_TYPE_DEVICE, parent, &child) == B_OK) {
		uint64 value;
		if (acpi_integer(acpi, child, "_ADR", value) == B_OK
			&& value == address) {
			return child;
		}
	}
	return NULL;
}


/*!	Looks for the PCI function \a target among the ACPI devices below
	\a parent, whose devices sit on PCI bus \a bus, and below the bridges
	there whose bus range holds the target's bus.
*/
static acpi_handle
acpi_find_pci_function(acpi_module_info* acpi, pci_module_info* pci,
	acpi_handle parent, uint8 bus, const pci_info& target, int32 depth)
{
	acpi_handle child = NULL;
	while (acpi->get_next_object(ACPI_TYPE_DEVICE, parent, &child) == B_OK) {
		uint64 address;
		if (acpi_integer(acpi, child, "_ADR", address) != B_OK)
			continue;

		uint16 device = address >> 16;
		uint16 function = address & 0xffff;
		if (device >= 32 || function >= 8)
			continue;
		if (bus == target.bus && device == target.device
			&& function == target.function) {
			return child;
		}

		if (depth == 0
			|| pci->read_pci_config(bus, device, function, PCI_device_id, 2)
				== 0xffff) {
			continue;
		}
		uint8 headerType = pci->read_pci_config(bus, device, function,
			PCI_header_type, 1);
		if ((headerType & PCI_header_type_mask)
				!= PCI_header_type_PCI_to_PCI_bridge) {
			continue;
		}
		uint8 secondaryBus = pci->read_pci_config(bus, device, function,
			PCI_secondary_bus, 1);
		uint8 subordinateBus = pci->read_pci_config(bus, device, function,
			PCI_subordinate_bus, 1);
		if (secondaryBus <= bus || target.bus < secondaryBus
			|| target.bus > subordinateBus) {
			continue;
		}

		acpi_handle found = acpi_find_pci_function(acpi, pci, child,
			secondaryBus, target, depth - 1);
		if (found != NULL)
			return found;
	}
	return NULL;
}


static acpi_handle
acpi_find_pci_function(acpi_module_info* acpi, const pci_info& target)
{
	pci_module_info* pci;
	if (get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK)
		return NULL;

	acpi_handle found = NULL;
	const char* rootBridgeIDs[] = { "PNP0A08", "PNP0A03" };
	for (int32 i = 0; i < 2 && found == NULL; i++) {
		char path[256];
		for (uint32 index = 0; found == NULL
				&& acpi->get_device(rootBridgeIDs[i], index, path,
					sizeof(path)) == B_OK; index++) {
			acpi_handle rootBridge;
			if (acpi->get_handle(NULL, path, &rootBridge) != B_OK)
				continue;
// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A root bridge on another firmware segment numbers its buses
			// in that segment. Those buses are not the bus numbers the
			// driver sees, so a match there would reset the wrong port.
			uint64 segment = 0;
			if (acpi_integer(acpi, rootBridge, "_SEG", segment) == B_OK
					&& segment != 0) {
				continue;
			}
			// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			uint64 bus = 0;
			acpi_integer(acpi, rootBridge, "_BBN", bus);
			found = acpi_find_pci_function(acpi, pci, rootBridge, bus, target,
				8);
		}
	}

	put_module(B_PCI_MODULE_NAME);
	return found;
}


/*!	Returns the power resource that resets the device behind port \a index
	of the controller \a controller (the first one its ACPI port lists in
	_PRR), or NULL. The root hub has address 0 below the controller, its
	ports count from 1, as the controller's.
*/
static acpi_handle
acpi_port_reset_resource(acpi_module_info* acpi, const pci_info& controller,
	uint8 index)
{
	acpi_handle controllerHandle = acpi_find_pci_function(acpi, controller);
	if (controllerHandle == NULL)
		return NULL;
	acpi_handle rootHub = acpi_child_at(acpi, controllerHandle, 0);
	if (rootHub == NULL)
		return NULL;
	acpi_handle port = acpi_child_at(acpi, rootHub, index + 1);
	if (port == NULL)
		return NULL;

	acpi_object_type resources[4];
	if (acpi->evaluate_object(port, "_PRR", NULL, resources,
			sizeof(resources)) != B_OK
		|| resources[0].object_type != ACPI_TYPE_PACKAGE
		|| resources[0].package.count == 0) {
		return NULL;
	}

	acpi_handle resource = NULL;
	acpi_object_type& reference = resources[0].package.objects[0];
	if (reference.object_type == ACPI_TYPE_LOCAL_REFERENCE)
		resource = reference.reference.handle;
	else if (reference.object_type == ACPI_TYPE_STRING)
		acpi->get_handle(NULL, reference.string.string, &resource);
	return resource;
}


#endif	// __i386__ || __x86_64__


/*!	A device built into the machine (the Bluetooth part of a Wi-Fi card) can
	have a reset line the firmware describes as the _PRR power resource of
	its port in ACPI. That resource's _RST holds the device in reset a moment
			// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	and lets it go.
	// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
*/
status_t
XHCI::PlatformResetPort(uint8 index)
{
#if defined(__i386__) || defined(__x86_64__)
	if (fPCIInfo == NULL || index >= fPortCount)
		return B_NOT_SUPPORTED;
// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only a controller on firmware segment 0. Another segment is given
	// its own bus numbers, which are not the numbers ACPI uses.
	uint8 domain = 0;
	device_node* sim = gDeviceManager->get_parent_node(Node());
	if (sim != NULL) {
		device_node* pciDevice = gDeviceManager->get_parent_node(sim);
		gDeviceManager->put_node(sim);
		if (pciDevice != NULL) {
			gDeviceManager->get_attr_uint8(pciDevice, B_PCI_DEVICE_DOMAIN,
				&domain, false);
			gDeviceManager->put_node(pciDevice);
		}
	}
	if (domain != 0)
		return B_NOT_SUPPORTED;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	acpi_module_info* acpi;
	if (get_module(B_ACPI_MODULE_NAME, (module_info**)&acpi) != B_OK)
		return B_NOT_SUPPORTED;

	status_t status = B_NOT_SUPPORTED;
	acpi_handle resource = acpi_port_reset_resource(acpi, *fPCIInfo, index);
	if (resource != NULL) {
		char name[128] = "?";
		acpi_data nameBuffer;
		nameBuffer.pointer = name;
		nameBuffer.length = sizeof(name);
		acpi->ns_handle_to_pathname(resource, &nameBuffer);

		TRACE_ALWAYS("port %" B_PRIu8 ": device does not respond, resetting it "
			"with %s._RST\n", index, name);
		status = acpi->evaluate_method(resource, "_RST", NULL, NULL);
		if (status != B_OK)
			TRACE_ERROR("port %" B_PRIu8 ": %s._RST failed\n", index, name);
	}

	put_module(B_ACPI_MODULE_NAME);
	return status;
#else
	return B_NOT_SUPPORTED;
#endif
}
	// SPDX-SnippetEnd



status_t
XHCI::NotifyPipeChange(Pipe* pipe, usb_change change)
{
	TRACE("pipe change %d for pipe %p (%d)\n", change, pipe,
		pipe->EndpointAddress());

	switch (change) {
		case USB_CHANGE_CREATED:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The Power page and a sleep want to know what can wake the
			// computer (S0ix). Only noted: with sleep off nobody asks.
			if ((pipe->Type() & USB_OBJECT_INTERRUPT_PIPE) != 0
				&& pipe->Parent() != fRootHub) {
				const uint32 sources = wake_sources_of((Device*)pipe->Parent());
				if (sources != 0) {
					const r5_sleep_pci_device controller = { fPCIInfo->bus,
						fPCIInfo->device, fPCIInfo->function };
					r5_sleep_add_wake_controller(&controller, sources);
				}
			}
			// SPDX-SnippetEnd
			return _InsertEndpointForPipe(pipe);
		case USB_CHANGE_DESTROYED:
			return _RemoveEndpointForPipe(pipe);

		case USB_CHANGE_PIPE_POLICY_CHANGED:
			// We don't care about these, at least for now.
			return B_OK;
	}

	TRACE_ERROR("unknown pipe change!\n");
	return B_UNSUPPORTED;
}


xhci_td*
XHCI::CreateDescriptor(uint32 trbCount, uint32 bufferCount, size_t bufferSize)
{
	const bool inKDL = debug_debugger_running();

	xhci_td* result;
	if (!inKDL) {
		result = (xhci_td*)calloc(1, sizeof(xhci_td));
	} else {
		// Just use the physical memory allocator while in KDL; it's less
		// secure than using the regular heap, but it's easier to deal with.
		phys_addr_t dummy;
		fStack->AllocateChunk((void**)&result, &dummy, sizeof(xhci_td));
	}

	if (result == NULL) {
		TRACE_ERROR("failed to allocate a transfer descriptor\n");
		return NULL;
	}

	// We always allocate 1 more TRB than requested, so that
	// _LinkDescriptorForPipe() has room to insert a link TRB.
	trbCount++;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	// SPDX-License-Identifier: MIT
	// Leave empty slots after the link. A VL805 reads past the doorbell.
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uint32 padded = trbCount + fTrbPad;
	result->dma_vecs = NULL;
	result->dma_vec_count = 0;
	if (_AllocateChunk((void**)&result->trbs, &result->trb_addr,
	// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Witold Bołt
			// SPDX-License-Identifier: MIT
			(padded * sizeof(xhci_trb))) < B_OK) {
			// SPDX-SnippetEnd
		TRACE_ERROR("failed to allocate TRBs\n");
		FreeDescriptor(result);
		return NULL;
	}
	result->trb_count = trbCount;
	result->trb_used = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	// SPDX-License-Identifier: MIT
	result->ring_link = 0;
	result->ring_event_data = 0;
	memset(result->trbs, 0, padded * sizeof(xhci_trb));
	// SPDX-SnippetEnd

	if (bufferSize > 0) {
		// Due to how the USB stack allocates physical memory, we can't just
		// request one large chunk the size of the transfer, and so instead we
		// create a series of buffers as requested by our caller.

		// We store the buffer pointers and addresses in one memory block.
		if (!inKDL) {
			result->buffers = (void**)calloc(bufferCount,
				(sizeof(void*) + sizeof(phys_addr_t)));
		} else {
			phys_addr_t dummy;
			fStack->AllocateChunk((void**)&result->buffers, &dummy,
				bufferCount * (sizeof(void*) + sizeof(phys_addr_t)));
		}
		if (result->buffers == NULL) {
			TRACE_ERROR("unable to allocate space for buffer infos\n");
			FreeDescriptor(result);
			return NULL;
		}
		result->buffer_addrs = (phys_addr_t*)&result->buffers[bufferCount];
		result->buffer_size = bufferSize;
		result->buffer_count = bufferCount;

		// Optimization: If the requested total size of all buffers is less
		// than 32*B_PAGE_SIZE (the maximum size that the physical memory
		// allocator can handle), we allocate only one buffer and segment it.
		size_t totalSize = bufferSize * bufferCount;
		if (totalSize < (32 * B_PAGE_SIZE)) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (_AllocateChunk(&result->buffers[0],
			// SPDX-SnippetEnd
					&result->buffer_addrs[0], totalSize) < B_OK) {
				TRACE_ERROR("unable to allocate space for large buffer (size %ld)\n",
					totalSize);
				FreeDescriptor(result);
				return NULL;
			}
			for (uint32 i = 1; i < bufferCount; i++) {
				result->buffers[i] = (void*)((addr_t)(result->buffers[i - 1])
					+ bufferSize);
				result->buffer_addrs[i] = result->buffer_addrs[i - 1]
					+ bufferSize;
			}
		} else {
			// Otherwise, we allocate each buffer individually.
			for (uint32 i = 0; i < bufferCount; i++) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				if (_AllocateChunk(&result->buffers[i],
				// SPDX-SnippetEnd
						&result->buffer_addrs[i], bufferSize) < B_OK) {
					TRACE_ERROR("unable to allocate space for a buffer (size "
						"%" B_PRIuSIZE ", count %" B_PRIu32 ")\n",
						bufferSize, bufferCount);
					FreeDescriptor(result);
					return NULL;
				}
			}
		}
	} else {
		result->buffers = NULL;
		result->buffer_addrs = NULL;
	}

	// Initialize all other fields.
	result->transfer = NULL;
	result->trb_completion_code = 0;
	result->trb_left = 0;

	TRACE("CreateDescriptor allocated %p, buffer_size %ld, buffer_count %" B_PRIu32 "\n",
		result, result->buffer_size, result->buffer_count);

	return result;
}


void
XHCI::FreeDescriptor(xhci_td* descriptor)
{
	if (descriptor == NULL)
		return;

	const bool inKDL = debug_debugger_running();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The chunks are given back by their kernel address: *_addr hold the
	// controller's addresses, which are not physical when it is translated.
	_UnmapPhysicalVecs(descriptor);
	// SPDX-SnippetEnd

	if (descriptor->trbs != NULL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fStack->FreeChunk(descriptor->trbs, 0,
			((descriptor->trb_count + fTrbPad) * sizeof(xhci_trb)));
		// SPDX-SnippetEnd
	}
	if (descriptor->buffers != NULL) {
		size_t totalSize = descriptor->buffer_size * descriptor->buffer_count;
		if (totalSize < (32 * B_PAGE_SIZE)) {
			// This was allocated as one contiguous buffer.
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (descriptor->buffers[0] != NULL)
				fStack->FreeChunk(descriptor->buffers[0], 0, totalSize);
			// SPDX-SnippetEnd
		} else {
			for (uint32 i = 0; i < descriptor->buffer_count; i++) {
				if (descriptor->buffers[i] == NULL)
					continue;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				fStack->FreeChunk(descriptor->buffers[i], 0,
				// SPDX-SnippetEnd
					descriptor->buffer_size);
			}
		}

		if (!inKDL) {
			free(descriptor->buffers);
		} else {
			fStack->FreeChunk(descriptor->buffers, 0,
				descriptor->buffer_count * (sizeof(void*) + sizeof(phys_addr_t)));
		}
	}

	if (!inKDL)
		free(descriptor);
	else
		fStack->FreeChunk(descriptor, 0, sizeof(xhci_td));
}


size_t
XHCI::WriteDescriptor(xhci_td* descriptor, generic_io_vec* vector, size_t vectorCount,
	bool physical)
{
	size_t written = 0;

	size_t bufIdx = 0, bufUsed = 0;
	for (size_t vecIdx = 0; vecIdx < vectorCount; vecIdx++) {
		size_t length = vector[vecIdx].length;

		while (length > 0 && bufIdx < descriptor->buffer_count) {
			size_t toCopy = min_c(length, descriptor->buffer_size - bufUsed);
			status_t status = generic_memcpy(
				(generic_addr_t)descriptor->buffers[bufIdx] + bufUsed, false,
				vector[vecIdx].base + (vector[vecIdx].length - length), physical,
				toCopy);
			ASSERT_ALWAYS(status == B_OK);

			written += toCopy;
			bufUsed += toCopy;
			length -= toCopy;
			if (bufUsed == descriptor->buffer_size) {
				bufIdx++;
				bufUsed = 0;
			}
		}
	}

	TRACE("wrote descriptor (%" B_PRIuSIZE " bytes)\n", written);
	return written;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Copies at most \a maxLength bytes: what is behind the data that the device
	sent is old content of the buffer, and not for the caller.
*/
size_t
XHCI::ReadDescriptor(xhci_td* descriptor, generic_io_vec* vector, size_t vectorCount,
	bool physical, size_t maxLength)
// SPDX-SnippetEnd
{
	size_t read = 0;

	size_t bufIdx = 0, bufUsed = 0;
	for (size_t vecIdx = 0; vecIdx < vectorCount; vecIdx++) {
		size_t length = vector[vecIdx].length;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		while (length > 0 && read < maxLength
			&& bufIdx < descriptor->buffer_count) {
			size_t toCopy = min_c(length, descriptor->buffer_size - bufUsed);
			toCopy = min_c(toCopy, maxLength - read);
			status_t status = generic_memcpy(
				vector[vecIdx].base + (vector[vecIdx].length - length), physical,
				(generic_addr_t)descriptor->buffers[bufIdx] + bufUsed, false, toCopy);
			ASSERT_ALWAYS(status == B_OK);

			read += toCopy;
			bufUsed += toCopy;
			length -= toCopy;
			if (bufUsed == descriptor->buffer_size) {
				bufIdx++;
				bufUsed = 0;
			}
		}
		// SPDX-SnippetEnd
	}

	TRACE("read descriptor (%" B_PRIuSIZE " bytes)\n", read);
	return read;
}


Device*
XHCI::AllocateDevice(Hub* parent, int8 hubAddress, uint8 hubPort, usb_speed speed)
{
	TRACE("AllocateDevice hubAddress %d hubPort %d speed %d\n",
		hubAddress, hubPort, speed);

	uint8 slot = XHCI_MAX_SLOTS;
	status_t status = EnableSlot(&slot);
	if (status != B_OK) {
		TRACE_ERROR("failed to enable slot: %s\n", strerror(status));
		return NULL;
	}

	if (slot == 0 || slot > fSlotCount) {
		TRACE_ERROR("AllocateDevice: bad slot\n");
		return NULL;
	}

	if (fDevices[slot].slot != 0) {
		TRACE_ERROR("AllocateDevice: slot already used\n");
		return NULL;
	}

	struct xhci_device* device = &fDevices[slot];
	device->slot = slot;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	device->input_ctx_area = _AllocateDMAArea((void**)&device->input_ctx,
	// SPDX-SnippetEnd
		&device->input_ctx_addr, sizeof(*device->input_ctx) << fContextSizeShift,
		"XHCI input context");
	if (device->input_ctx_area < B_OK) {
		TRACE_ERROR("unable to create a input context area\n");
		CleanupDevice(device);
		return NULL;
	}
	if (fContextSizeShift == 1) {
		// 64-byte contexts have to be page-aligned in order for
		// _OffsetContextAddr to function properly.
		ASSERT((((addr_t)device->input_ctx) % B_PAGE_SIZE) == 0);
	}

	memset(device->input_ctx, 0, sizeof(*device->input_ctx) << fContextSizeShift);
	_WriteContext(&device->input_ctx->input.dropFlags, 0);
	_WriteContext(&device->input_ctx->input.addFlags, 3);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The route string is the downstream port of every hub below the root.
	// hubPort and HubPort() name the transaction translator, which below a
	// full-speed hub is a port further up, not the device's own port.
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	uint8 rhPort = parent->EnumeratingPort() != 0
		? parent->EnumeratingPort() : hubPort;
	// SPDX-SnippetEnd
	uint32 route = 0;
	for (Device* hubDevice = parent; hubDevice != RootObject();
			hubDevice = (Device*)hubDevice->Parent()) {
		if (hubDevice->Parent() == RootObject())
			break;

		if (rhPort > 15)
			rhPort = 15;
		route = route << 4;
		route |= rhPort;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		Object* upper = hubDevice->Parent();
		uint8 port = 0;
		if ((upper->Type() & USB_OBJECT_HUB) != 0)
			port = static_cast<Hub*>(upper)->PortOf(hubDevice);
		rhPort = port != 0 ? port : hubDevice->HubPort();
		// SPDX-SnippetEnd
	}

	uint32 dwslot0 = SLOT_0_NUM_ENTRIES(1) | SLOT_0_ROUTE(route);

	// Get speed of port, only if device connected to root hub port
	// else we have to rely on value reported by the Hub Explore thread
	if (route == 0) {
		GetPortSpeed(hubPort - 1, &speed);
		TRACE("speed updated %d\n", speed);
	}

	// add the speed
	switch (speed) {
		case USB_SPEED_LOWSPEED:
			dwslot0 |= SLOT_0_SPEED(2);
			break;
		case USB_SPEED_FULLSPEED:
			dwslot0 |= SLOT_0_SPEED(1);
			break;
		case USB_SPEED_HIGHSPEED:
			dwslot0 |= SLOT_0_SPEED(3);
			break;
		case USB_SPEED_SUPERSPEED:
			dwslot0 |= SLOT_0_SPEED(4);
			break;
		case USB_SPEED_SUPERSPEEDPLUS:
			dwslot0 |= SLOT_0_SPEED(5);
			break;

		default:
			TRACE_ERROR("unknown usb speed\n");
			break;
	}

	_WriteContext(&device->input_ctx->slot.dwslot0, dwslot0);
	// TODO enable power save
	_WriteContext(&device->input_ctx->slot.dwslot1, SLOT_1_RH_PORT(rhPort));
	uint32 dwslot2 = SLOT_2_IRQ_TARGET(0);

	// If LS/FS device is connected to a non-root HS device. This includes a LS/FS
	// device connected to a full speed hub which is itself connected
	// to a non-root HS device
	if (route != 0 && (speed == USB_SPEED_LOWSPEED || speed == USB_SPEED_FULLSPEED)) {
		// Parent Port Number and Parent Hub Slot ID pertain to the
		// "parent High-speed hub", which is the high speed hub above this LS/FS
		// device. It may not be this device's direct parent (if this device is
		// connected to a full speed hub), so we need to look at all of our parent
		// devices to find the high speed hub.
		Device* parentHighSpeedHub = NULL;
		// The first full speed hub looking at this device's parents from the root hub
		// down. If this device is directly beneath a high speed hub, there will be
		// no full speed hub involved
		Device* firstFullSpeedHub = NULL;
		for (Device* hub = parent; hub != RootObject(); firstFullSpeedHub = hub,
			hub = (Device*)hub->Parent()) {
			if (hub->Speed() == USB_SPEED_HIGHSPEED) {
				parentHighSpeedHub = hub;
				break;
			}
		}
		if (parentHighSpeedHub != NULL && parentHighSpeedHub != RootObject()) {
			struct xhci_device* parentHSHub
				= (struct xhci_device*)parentHighSpeedHub->ControllerCookie();

			dwslot2 |= SLOT_2_TT_HUB_SLOT(parentHSHub->slot);
			if (firstFullSpeedHub == NULL)
				dwslot2 |= SLOT_2_PORT_NUM(hubPort);
			else
				dwslot2 |= SLOT_2_PORT_NUM(firstFullSpeedHub->HubPort());
		}
	}

	_WriteContext(&device->input_ctx->slot.dwslot2, dwslot2);

	_WriteContext(&device->input_ctx->slot.dwslot3, SLOT_3_SLOT_STATE(0)
		| SLOT_3_DEVICE_ADDRESS(0));

	TRACE("slot 0x%08" B_PRIx32 " 0x%08" B_PRIx32 " 0x%08" B_PRIx32 " 0x%08" B_PRIx32
		"\n", _ReadContext(&device->input_ctx->slot.dwslot0),
		_ReadContext(&device->input_ctx->slot.dwslot1),
		_ReadContext(&device->input_ctx->slot.dwslot2),
		_ReadContext(&device->input_ctx->slot.dwslot3));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	device->device_ctx_area = _AllocateDMAArea((void**)&device->device_ctx,
	// SPDX-SnippetEnd
		&device->device_ctx_addr, sizeof(*device->device_ctx) << fContextSizeShift,
		"XHCI device context");
	if (device->device_ctx_area < B_OK) {
		TRACE_ERROR("unable to create a device context area\n");
		CleanupDevice(device);
		return NULL;
	}
	memset(device->device_ctx, 0, sizeof(*device->device_ctx) << fContextSizeShift);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	device->trb_area = _AllocateDMAArea((void**)&device->trbs,
	// SPDX-SnippetEnd
		&device->trb_addr, sizeof(xhci_trb) * (XHCI_MAX_ENDPOINTS - 1)
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Bryan Irvine
			// SPDX-License-Identifier: MIT
			* fRingStride, "XHCI endpoint trbs");
			// SPDX-SnippetEnd
	if (device->trb_area < B_OK) {
		TRACE_ERROR("unable to create a device trbs area\n");
		CleanupDevice(device);
		return NULL;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	// SPDX-License-Identifier: MIT
	memset(device->trbs, 0, sizeof(xhci_trb) * (XHCI_MAX_ENDPOINTS - 1)
	// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		* fRingStride);
		// SPDX-SnippetEnd

	// set up slot pointer to device context
	fDcba->baseAddress[slot] = device->device_ctx_addr;

	size_t maxPacketSize;
	switch (speed) {
		case USB_SPEED_LOWSPEED:
		case USB_SPEED_FULLSPEED:
			maxPacketSize = 8;
			break;
		case USB_SPEED_HIGHSPEED:
			maxPacketSize = 64;
			break;
		default:
			maxPacketSize = 512;
			break;
	}

	xhci_endpoint* endpoint0 = &device->endpoints[0];
	mutex_init(&endpoint0->lock, "xhci endpoint lock");
	endpoint0->device = device;
	endpoint0->id = 0;
	endpoint0->status = 0;
	ASSERT(endpoint0->td_list.IsEmpty());
	endpoint0->used = 0;
	endpoint0->next = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	endpoint0->recovering = false;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	endpoint0->asleep = false;
	endpoint0->doorbell_holds = 0;
	endpoint0->restarting = false;
	endpoint0->needs_restart = false;
	// SPDX-SnippetEnd
	endpoint0->trbs = device->trbs;
	endpoint0->trb_addr = device->trb_addr;

	// configure the Control endpoint 0
	if (ConfigureEndpoint(endpoint0, slot, 0, USB_OBJECT_CONTROL_PIPE, false,
			0, maxPacketSize, speed, 0, 0) != B_OK) {
		TRACE_ERROR("unable to configure default control endpoint\n");
		CleanupDevice(device);
		return NULL;
	}

	// device should get to addressed state (bsr = 0)
	status = SetAddress(device->input_ctx_addr, false, slot);
	if (status != B_OK) {
		TRACE_ERROR("unable to set address: %s\n", strerror(status));
		CleanupDevice(device);
		return NULL;
	}

	device->address = SLOT_3_DEVICE_ADDRESS_GET(_ReadContext(
		&device->device_ctx->slot.dwslot3));

	TRACE("device: address 0x%x state 0x%08" B_PRIx32 "\n", device->address,
		SLOT_3_SLOT_STATE_GET(_ReadContext(
			&device->device_ctx->slot.dwslot3)));
	TRACE("endpoint0 state 0x%08" B_PRIx32 "\n",
		ENDPOINT_0_STATE_GET(_ReadContext(
			&device->device_ctx->endpoints[0].dwendpoint0)));

	// Wait a bit for the device to complete addressing
	snooze(USB_DELAY_SET_ADDRESS);

	// Create a temporary pipe with the new address
	ControlPipe pipe(parent);
	pipe.SetControllerCookie(endpoint0);
	pipe.InitCommon(device->address + 1, 0, speed, Pipe::Default, maxPacketSize, 0,
		hubAddress, hubPort);

	// Get the device descriptor
	// Just retrieve the first 8 bytes of the descriptor -> minimum supported
	// size of any device. It is enough because it includes the device type.

	size_t actualLength = 0;
	usb_device_descriptor deviceDescriptor;

	TRACE("getting the device descriptor\n");
	status = pipe.SendRequest(
		USB_REQTYPE_DEVICE_IN | USB_REQTYPE_STANDARD,		// type
		USB_REQUEST_GET_DESCRIPTOR,							// request
		USB_DESCRIPTOR_DEVICE << 8,							// value
		0,													// index
		8,													// length
		(void*)&deviceDescriptor,							// buffer
		8,													// buffer length
		&actualLength);										// actual length

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK || actualLength != 8) {
		TRACE_ERROR("failed to get the device descriptor: %s\n",
			strerror(status));
		CleanupDevice(device);
		return NULL;
	}
	// SPDX-SnippetEnd

	TRACE("device_class: %d device_subclass %d device_protocol %d\n",
		deviceDescriptor.device_class, deviceDescriptor.device_subclass,
		deviceDescriptor.device_protocol);

	if (speed == USB_SPEED_FULLSPEED && deviceDescriptor.max_packet_size_0 != 8) {
		TRACE("Full speed device with different max packet size for Endpoint 0\n");
		uint32 dwendpoint1 = _ReadContext(
			&device->input_ctx->endpoints[0].dwendpoint1);
		dwendpoint1 &= ~ENDPOINT_1_MAXPACKETSIZE(0xffff);
		dwendpoint1 |= ENDPOINT_1_MAXPACKETSIZE(
			deviceDescriptor.max_packet_size_0);
		_WriteContext(&device->input_ctx->endpoints[0].dwendpoint1,
			dwendpoint1);
		_WriteContext(&device->input_ctx->input.dropFlags, 0);
		_WriteContext(&device->input_ctx->input.addFlags, (1 << 1));
		EvaluateContext(device->input_ctx_addr, device->slot);
	}

	Device* deviceObject = NULL;
	if (deviceDescriptor.device_class == 0x09) {
		TRACE("creating new Hub\n");
		TRACE("getting the hub descriptor\n");
		size_t actualLength = 0;
		usb_hub_descriptor hubDescriptor;
		uint8 descriptorType = USB_DESCRIPTOR_HUB;
		if (speed >= USB_SPEED_SUPERSPEED)
			descriptorType = USB_DESCRIPTOR_HUB_SS;
		status = pipe.SendRequest(
			USB_REQTYPE_DEVICE_IN | USB_REQTYPE_CLASS,			// type
			USB_REQUEST_GET_DESCRIPTOR,							// request
			descriptorType << 8,								// value
			0,													// index
			sizeof(usb_hub_descriptor),							// length
			(void*)&hubDescriptor,								// buffer
			sizeof(usb_hub_descriptor),							// buffer length
			&actualLength);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The last byte is one that a hub may leave out, see Hub::Hub().
		if (status != B_OK || actualLength < 8) {
			TRACE_ERROR("error while getting the hub descriptor: %s\n",
				strerror(status));
			CleanupDevice(device);
			return NULL;
		}
		// SPDX-SnippetEnd

		uint32 dwslot0 = _ReadContext(&device->input_ctx->slot.dwslot0);
		dwslot0 |= SLOT_0_HUB_BIT;
		_WriteContext(&device->input_ctx->slot.dwslot0, dwslot0);
		uint32 dwslot1 = _ReadContext(&device->input_ctx->slot.dwslot1);
		dwslot1 |= SLOT_1_NUM_PORTS(hubDescriptor.num_ports);
		_WriteContext(&device->input_ctx->slot.dwslot1, dwslot1);
		if (speed == USB_SPEED_HIGHSPEED) {
			uint32 dwslot2 = _ReadContext(&device->input_ctx->slot.dwslot2);
			dwslot2 |= SLOT_2_TT_TIME(HUB_TTT_GET(hubDescriptor.characteristics));
			_WriteContext(&device->input_ctx->slot.dwslot2, dwslot2);
		}

		deviceObject = new(std::nothrow) Hub(parent, hubAddress, hubPort,
			deviceDescriptor, device->address + 1, speed, parent->Depth() + 1, device);
	} else {
		TRACE("creating new device\n");
		deviceObject = new(std::nothrow) Device(parent, hubAddress, hubPort,
			deviceDescriptor, device->address + 1, speed, parent->Depth() + 1, device);
	}
	if (deviceObject == NULL || deviceObject->InitCheck() != B_OK) {
		if (deviceObject == NULL) {
			TRACE_ERROR("no memory to allocate device\n");
		} else {
			TRACE_ERROR("device object failed to initialize\n");
			delete deviceObject;
		}
		CleanupDevice(device);
		return NULL;
	}

	// We don't want to disable the default endpoint, naturally, which would
	// otherwise happen when this Pipe object is destroyed.
	pipe.SetControllerCookie(NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	device->usb_device = deviceObject;
	// SPDX-SnippetEnd
	deviceObject->RegisterNode();

	TRACE("AllocateDevice() port %d slot %d\n", hubPort, slot);
	return deviceObject;
}


void
XHCI::FreeDevice(Device* usbDevice)
{
	xhci_device* device = (xhci_device*)usbDevice->ControllerCookie();
	TRACE("FreeDevice() slot %d\n", device->slot);

	// Delete the device first, so it cleans up its pipes and tells us
	// what we need to destroy before we tear down our internal state.
	delete usbDevice;

	CleanupDevice(device);
}


void
XHCI::CleanupDevice(xhci_device* device)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (device->slot != 0) {
		const status_t status = DisableSlot(device->slot);
		if (status != B_OK && !fDead) {
			// The controller may still use the contexts, the rings and what is
			// on them.
			TRACE_ERROR("slot %u: could not be disabled (%s), its memory is "
				"kept\n", device->slot, strerror(status));
			_KeepDescriptors(device->endpoints[0].td_list);
			_KeepDescriptors(device->kept_tds);
			memset((void*)device, 0, sizeof(xhci_device));
			return;
		}
		fDcba->baseAddress[device->slot] = 0;
	}

	// After Disable Slot the controller no longer uses the contexts.
	// SPDX-SnippetEnd
	if (device->trb_addr != 0)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		_FreeDMAArea(device->trb_area, device->trb_addr);
		// SPDX-SnippetEnd
	if (device->input_ctx_addr != 0)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		_FreeDMAArea(device->input_ctx_area, device->input_ctx_addr);
		// SPDX-SnippetEnd
	if (device->device_ctx_addr != 0)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		_FreeDMAArea(device->device_ctx_area, device->device_ctx_addr);
		// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// What a cancel had to leave with the default endpoint. The other endpoints
	// were removed with their pipes.
	_FreeDescriptors(device->endpoints[0].td_list);
	_FreeDescriptors(device->kept_tds);
	// SPDX-SnippetEnd

	memset((void*)device, 0, sizeof(xhci_device));
}


uint8
XHCI::_GetEndpointState(xhci_endpoint* endpoint)
{
	struct xhci_device_ctx* device_ctx = endpoint->device->device_ctx;
	return ENDPOINT_0_STATE_GET(
		_ReadContext(&device_ctx->endpoints[endpoint->id].dwendpoint0));
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Witold Bołt
// SPDX-License-Identifier: MIT
void
XHCI::_ClearRingEntries(xhci_endpoint* endpoint, uint8 start, uint8 count)
{
	if (endpoint->trbs == NULL || count == 0)
		return;

	for (uint8 i = 0; i < count; i++) {
		uint8 index = (start + i) & (XHCI_ENDPOINT_RING_SIZE - 1);
		endpoint->trbs[index].address = 0;
		endpoint->trbs[index].status = 0;
		endpoint->trbs[index].flags = 0;
	}
}
// SPDX-SnippetEnd


status_t
XHCI::_InsertEndpointForPipe(Pipe* pipe)
{
	TRACE("insert endpoint for pipe %p (%d)\n", pipe, pipe->EndpointAddress());

	if (pipe->ControllerCookie() != NULL
			|| pipe->Parent()->Type() != USB_OBJECT_DEVICE) {
		// default pipe is already referenced
		return B_OK;
	}

	Device* usbDevice = (Device*)pipe->Parent();
	if (usbDevice->Parent() == RootObject()) {
		// root hub needs no initialization
		return B_OK;
	}

	struct xhci_device* device = (struct xhci_device*)usbDevice->ControllerCookie();
	if (device == NULL) {
		panic("device is NULL\n");
		return B_NO_INIT;
	}

	const uint8 id = (2 * pipe->EndpointAddress()
		+ (pipe->Direction() != Pipe::Out ? 1 : 0)) - 1;
	if (id >= XHCI_MAX_ENDPOINTS - 1)
		return B_BAD_VALUE;

	if (id > 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 atomozero
		// SPDX-License-Identifier: MIT
		// The default alternate setting of an interface with isochronous
		// endpoints reserves no bandwidth, so they have a wMaxPacketSize
		// of 0 (USB 2.0 § 5.6.3). They cannot move data, so they get no
		// endpoint context and no controller cookie: transfers queued on
		// them fail at once, and an alternate setting with bandwidth on
		// the same endpoint is configured normally when selected.
		if ((pipe->Type() & USB_OBJECT_ISO_PIPE) != 0
			&& xhci_isochronous_packet_size(pipe->MaxPacketSize()) == 0) {
			TRACE("endpoint %d has no bandwidth, not configuring it\n", id);
			return B_OK;
		}
		// SPDX-SnippetEnd

		uint32 devicedwslot0 = _ReadContext(&device->device_ctx->slot.dwslot0);
		if (SLOT_0_NUM_ENTRIES_GET(devicedwslot0) == 1) {
			uint32 inputdwslot0 = _ReadContext(&device->input_ctx->slot.dwslot0);
			inputdwslot0 &= ~(SLOT_0_NUM_ENTRIES(0x1f));
			inputdwslot0 |= SLOT_0_NUM_ENTRIES(XHCI_MAX_ENDPOINTS - 1);
			_WriteContext(&device->input_ctx->slot.dwslot0, inputdwslot0);
			EvaluateContext(device->input_ctx_addr, device->slot);
		}

		xhci_endpoint* endpoint = &device->endpoints[id];
		mutex_init(&endpoint->lock, "xhci endpoint lock");
		MutexLocker endpointLocker(endpoint->lock);

		endpoint->device = device;
		endpoint->id = id;
		ASSERT(endpoint->td_list.IsEmpty());
		endpoint->used = 0;
		endpoint->next = 0;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		endpoint->recovering = false;
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		endpoint->asleep = false;
		endpoint->doorbell_holds = 0;
		endpoint->restarting = false;
		endpoint->needs_restart = false;
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Bryan Irvine
		// SPDX-License-Identifier: MIT
		endpoint->trbs = device->trbs + id * fRingStride;
		// SPDX-SnippetEnd
		endpoint->trb_addr = device->trb_addr
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Bryan Irvine
			// SPDX-License-Identifier: MIT
			+ id * fRingStride * sizeof(xhci_trb);
			// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		memset(endpoint->trbs, 0, sizeof(xhci_trb) * fRingStride);
		// SPDX-SnippetEnd

		TRACE("insert endpoint for pipe: trbs, device %p endpoint %p\n",
			device->trbs, endpoint->trbs);
		TRACE("insert endpoint for pipe: trb_addr, device 0x%" B_PRIxPHYSADDR
			" endpoint 0x%" B_PRIxPHYSADDR "\n", device->trb_addr,
			endpoint->trb_addr);

		const uint8 endpointNum = id + 1;

		status_t status = ConfigureEndpoint(endpoint, device->slot, id, pipe->Type(),
			pipe->Direction() == Pipe::In, pipe->Interval(), pipe->MaxPacketSize(),
			usbDevice->Speed(), pipe->MaxBurst(), pipe->BytesPerInterval());
		if (status != B_OK) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// A default alternate advertises an isochronous endpoint with
			// wMaxPacketSize 0. It is not configured until an alternate
			// with bandwidth is selected.
			if (status != B_BAD_VALUE || pipe->MaxPacketSize() != 0)
				TRACE_ERROR("unable to configure endpoint: %s\n", strerror(status));
			// SPDX-SnippetEnd
			return status;
		}

		_WriteContext(&device->input_ctx->input.dropFlags, 0);
		_WriteContext(&device->input_ctx->input.addFlags,
			(1 << endpointNum) | (1 << 0));

		status = ConfigureEndpoint(device->input_ctx_addr, false, device->slot);
		if (status != B_OK) {
			TRACE_ERROR("unable to configure endpoint: %s\n", strerror(status));
			return status;
		}

		TRACE("device: address 0x%x state 0x%08" B_PRIx32 "\n",
			device->address, SLOT_3_SLOT_STATE_GET(_ReadContext(
				&device->device_ctx->slot.dwslot3)));
		TRACE("endpoint[0] state 0x%08" B_PRIx32 "\n",
			ENDPOINT_0_STATE_GET(_ReadContext(
				&device->device_ctx->endpoints[0].dwendpoint0)));
		TRACE("endpoint[%d] state 0x%08" B_PRIx32 "\n", id,
			ENDPOINT_0_STATE_GET(_ReadContext(
				&device->device_ctx->endpoints[id].dwendpoint0)));
	}
	pipe->SetControllerCookie(&device->endpoints[id]);

	return B_OK;
}


status_t
XHCI::_RemoveEndpointForPipe(Pipe* pipe)
{
	TRACE("remove endpoint for pipe %p (%d)\n", pipe, pipe->EndpointAddress());

	if (pipe->Parent()->Type() != USB_OBJECT_DEVICE)
		return B_OK;
	Device* usbDevice = (Device*)pipe->Parent();
	if (usbDevice->Parent() == RootObject())
		return B_BAD_VALUE;

	xhci_endpoint* endpoint = (xhci_endpoint*)pipe->ControllerCookie();
	if (endpoint == NULL || endpoint->trbs == NULL)
		return B_NO_INIT;

	pipe->SetControllerCookie(NULL);

	if (endpoint->id > 0) {
		xhci_device* device = endpoint->device;
		uint8 epNumber = endpoint->id + 1;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Nothing starts it again: a thread that got the endpoint before it was
		// taken from the pipe can still queue a transfer.
		mutex_lock(&endpoint->lock);
		endpoint->doorbell_holds++;
		mutex_unlock(&endpoint->lock);

		// If this fails, the endpoint stops when it is dropped below.
		StopEndpoint(true, endpoint);
		// SPDX-SnippetEnd

		_WriteContext(&device->input_ctx->input.dropFlags, (1 << epNumber));
		_WriteContext(&device->input_ctx->input.addFlags, (1 << 0));

		// The Deconfigure bit in the Configure Endpoint command indicates
		// that *all* endpoints are to be deconfigured, and not just the ones
		// specified in the context flags. (XHCI 1.2 § 4.6.6 p115.)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (After a sleep, the controller does not have the endpoints of a device
		// that is added as a new one.)
		const status_t status
			= fDead || _GetEndpointState(endpoint) == ENDPOINT_STATE_DISABLED
				? B_OK : ConfigureEndpoint(device->input_ctx_addr, false,
					device->slot);

		mutex_lock(&endpoint->lock);
		DoublyLinkedList<xhci_td> tdList;
		if (status == B_OK)
			tdList.TakeFrom(&endpoint->td_list);
		else {
			// The controller may still use them, until the slot is disabled.
			TRACE_ERROR("could not remove endpoint %u of slot %u: %s\n",
				endpoint->id, device->slot, strerror(status));
			device->kept_tds.TakeFrom(&endpoint->td_list);
		}

		mutex_destroy(&endpoint->lock);
		memset((void*)endpoint, 0, sizeof(xhci_endpoint));

		_FreeDescriptors(tdList, true);
		// SPDX-SnippetEnd
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-SnippetCopyrightText: 2026 Witold Bołt
// SPDX-License-Identifier: MIT
/*!	Puts the descriptor on the list of the endpoint and on its ring, without
	telling the controller. The endpoint is locked. Was part of
	_LinkDescriptorForPipe() in Haiku.
*/
status_t
XHCI::_LinkDescriptorLocked(xhci_td* descriptor, xhci_endpoint* endpoint)
{
	if (fDead)
		return B_DEV_NOT_READY;

	Transfer* transfer = descriptor->transfer;
	if (transfer->QueuedAfter() >= 0
		&& transfer->QueuedAfter() != endpoint->cancels) {
		// It was cancelled between two fragments. This comes first: what is
		// queued since then is no conflict for it.
		return B_CANCELED;
	}

	if (endpoint->needs_restart && endpoint->doorbell_holds == 0) {
		// It would never run, and _RepairEndpoint() could not change that.
		return B_DEV_NOT_READY;
	}

	// "used" refers to the number of currently linked TDs, not the number of
	// used TRBs on the ring (we use 2 TRBs on the ring per transfer.)
	// Furthermore, we have to leave an empty item between the head and tail.
	if (endpoint->used >= (XHCI_MAX_TRANSFERS - 1)) {
		TRACE_ERROR("link descriptor for pipe: max transfers count exceeded\n");
		return B_BAD_VALUE;
	}

	// We do not support queuing other transfers in tandem with a fragmented one.
	if (!endpoint->td_list.IsEmpty() && endpoint->td_list.Tail()->transfer != NULL
			&& endpoint->td_list.Tail()->transfer->IsFragmented()) {
		TRACE_ERROR("cannot submit transfer: a fragmented transfer is queued\n");
		return B_DEV_RESOURCE_CONFLICT;
	}

	if (endpoint->finishing_fragment != NULL
		&& endpoint->finishing_fragment != transfer) {
		TRACE_ERROR("cannot submit transfer: a fragmented transfer is being "
			"finished\n");
		return B_DEV_RESOURCE_CONFLICT;
	}
	transfer->SetQueuedAfter(endpoint->cancels);
	endpoint->finishing_fragment = NULL;

	endpoint->used++;
	endpoint->td_list.Add(descriptor);
	descriptor->on_ring = false;
	if (!endpoint->restarting && !endpoint->needs_restart)
		_WriteRingEntries(descriptor, endpoint);
	return B_OK;
}


/*!	Gives a descriptor of the endpoint its place on the ring. */
void
XHCI::_WriteRingEntries(xhci_td* descriptor, xhci_endpoint* endpoint)
{
	uint32 link = endpoint->next, eventdata = link + 1, next = eventdata + 1;
	if (eventdata == XHCI_ENDPOINT_RING_SIZE || next == XHCI_ENDPOINT_RING_SIZE) {
		// If it's "next" not "eventdata" that got us here, we will be leaving
		// one TRB at the end of the ring unused.
		eventdata = 0;
		next = 1;
	}

	TRACE("link descriptor for pipe: link %d, next %d\n", link, next);

	// Add a Link TRB to the end of the descriptor.
	phys_addr_t addr = endpoint->trb_addr + (eventdata * sizeof(xhci_trb));
	descriptor->trbs[descriptor->trb_used].address = addr;
	descriptor->trbs[descriptor->trb_used].status = TRB_2_IRQ(0);
	descriptor->trbs[descriptor->trb_used].flags = TRB_3_TYPE(TRB_TYPE_LINK)
		| TRB_3_CHAIN_BIT | TRB_3_CYCLE_BIT;
		// It is specified that (XHCI 1.2 § 4.12.3 Note 2 p251) if the TRB
		// following one with the ENT bit set is a Link TRB, the Link TRB
		// shall be evaluated *and* the subsequent TRB shall be. Thus a
		// TRB_3_ENT_BIT is unnecessary here; and from testing seems to
		// break all transfers on a (very) small number of controllers.

#if !B_HOST_IS_LENDIAN
	// Convert endianness.
	for (uint32 i = 0; i <= descriptor->trb_used; i++) {
		descriptor->trbs[i].address =
			B_HOST_TO_LENDIAN_INT64(descriptor->trbs[i].address);
		descriptor->trbs[i].status =
			B_HOST_TO_LENDIAN_INT32(descriptor->trbs[i].status);
		descriptor->trbs[i].flags =
			B_HOST_TO_LENDIAN_INT32(descriptor->trbs[i].flags);
	}
#endif

	// Link the descriptor.
	endpoint->trbs[link].address =
		B_HOST_TO_LENDIAN_INT64(descriptor->trb_addr);
	endpoint->trbs[link].status =
		B_HOST_TO_LENDIAN_INT32(TRB_2_IRQ(0));
	endpoint->trbs[link].flags =
		B_HOST_TO_LENDIAN_INT32(TRB_3_TYPE(TRB_TYPE_LINK));

	// Set up the Event Data TRB (XHCI 1.2 § 4.11.5.2 p230.)
	//
	// We do this on the main ring for two reasons: first, to avoid a small
	// potential race between the interrupt and the controller evaluating
	// the link TRB to get back onto the ring; and second, because many
	// controllers throw errors if the target of a Link TRB is not valid
	// (i.e. does not have its Cycle Bit set.)
	//
	// We also set the "address" field, which the controller will copy
	// verbatim into the TRB it posts to the event ring, to be the last
	// "real" TRB in the TD; this will allow us to determine what transfer
	// the resulting Transfer Event TRB refers to.
	endpoint->trbs[eventdata].address = B_HOST_TO_LENDIAN_INT64(descriptor->trb_addr
		+ (descriptor->trb_used - 1) * sizeof(xhci_trb));
	endpoint->trbs[eventdata].status = B_HOST_TO_LENDIAN_INT32(TRB_2_IRQ(0));
	endpoint->trbs[eventdata].flags = B_HOST_TO_LENDIAN_INT32(TRB_3_TYPE(TRB_TYPE_EVENT_DATA)
		| TRB_3_IOC_BIT | TRB_3_CYCLE_BIT);

	endpoint->trbs[next].address = 0;
	endpoint->trbs[next].status = 0;
	endpoint->trbs[next].flags = 0;

	memory_write_barrier();

	// Everything is ready, so write the cycle bit.
	endpoint->trbs[link].flags |= B_HOST_TO_LENDIAN_INT32(TRB_3_CYCLE_BIT);
	descriptor->ring_link = (uint8)link;
	descriptor->ring_event_data = (uint8)eventdata;
	descriptor->data_stage_length = -1;
	descriptor->on_ring = true;
	descriptor->ring_clears = endpoint->ring_clears;

	TRACE("_LinkDescriptorForPipe pLink %p phys 0x%" B_PRIxPHYSADDR
		" 0x%" B_PRIxPHYSADDR " 0x%08" B_PRIx32 "\n", &endpoint->trbs[link],
		endpoint->trb_addr + link * sizeof(struct xhci_trb),
		endpoint->trbs[link].address,
		B_LENDIAN_TO_HOST_INT32(endpoint->trbs[link].flags));

	endpoint->next = next;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
XHCI::_LinkDescriptorForPipe(xhci_td* descriptor, xhci_endpoint* endpoint)
{
	TRACE("link descriptor for pipe\n");

	_RepairEndpoint(endpoint);

	// Use mutex_trylock first, in case we are in KDL.
	MutexLocker endpointLocker(&endpoint->lock, mutex_trylock(&endpoint->lock) == B_OK);

	status_t status = _LinkDescriptorLocked(descriptor, endpoint);
	if (status != B_OK)
		return status;

	TRACE("Endpoint status 0x%08" B_PRIx32 " 0x%08" B_PRIx32 " 0x%016" B_PRIx64 "\n",
		_ReadContext(&endpoint->device->device_ctx->endpoints[endpoint->id].dwendpoint0),
		_ReadContext(&endpoint->device->device_ctx->endpoints[endpoint->id].dwendpoint1),
		_ReadContext(&endpoint->device->device_ctx->endpoints[endpoint->id].qwendpoint2));

	_RingIfAllowed(endpoint);

	TRACE("Endpoint status 0x%08" B_PRIx32 " 0x%08" B_PRIx32 " 0x%016" B_PRIx64 "\n",
		_ReadContext(&endpoint->device->device_ctx->endpoints[endpoint->id].dwendpoint0),
		_ReadContext(&endpoint->device->device_ctx->endpoints[endpoint->id].dwendpoint1),
		_ReadContext(&endpoint->device->device_ctx->endpoints[endpoint->id].qwendpoint2));

	return B_OK;
}
// SPDX-SnippetEnd


status_t
XHCI::_UnlinkDescriptorForPipe(xhci_td* descriptor, xhci_endpoint* endpoint)
{
	TRACE("unlink descriptor for pipe\n");
	ASSERT_LOCKED_MUTEX(&endpoint->lock);

	endpoint->td_list.Remove(descriptor);
	endpoint->used--;
	return B_OK;
}


status_t
XHCI::ConfigureEndpoint(xhci_endpoint* ep, uint8 slot, uint8 number, uint8 type,
	bool directionIn, uint16 interval, uint16 maxPacketSize, usb_speed speed,
	uint8 maxBurst, uint16 bytesPerInterval)
{
	struct xhci_device* device = &fDevices[slot];

	uint32 dwendpoint0 = 0;
	uint32 dwendpoint1 = 0;
	uint64 qwendpoint2 = 0;
	uint32 dwendpoint4 = 0;

	// Compute and assign the endpoint type. (XHCI 1.2 § 6.2.3 Table 6-9 p452.)
	uint8 xhciType = 4;
	if ((type & USB_OBJECT_INTERRUPT_PIPE) != 0)
		xhciType = 3;
	if ((type & USB_OBJECT_BULK_PIPE) != 0)
		xhciType = 2;
	if ((type & USB_OBJECT_ISO_PIPE) != 0)
		xhciType = 1;
	xhciType |= directionIn ? (1 << 2) : 0;
	dwendpoint1 |= ENDPOINT_1_EPTYPE(xhciType);

	// Compute and assign interval. (XHCI 1.2 § 6.2.3.6 p456.)
	uint16 calcInterval;
	if ((type & USB_OBJECT_BULK_PIPE) != 0
			|| (type & USB_OBJECT_CONTROL_PIPE) != 0) {
		// Bulk and Control endpoints never issue NAKs.
		calcInterval = 0;
	} else {
		switch (speed) {
			case USB_SPEED_FULLSPEED:
				if ((type & USB_OBJECT_ISO_PIPE) != 0) {
					// Convert 1-16 into 3-18.
					calcInterval = min_c(max_c(interval, 1), 16) + 2;
					break;
				}

				// fall through
			case USB_SPEED_LOWSPEED: {
				// Convert 1ms-255ms into 3-10.

				// Find the index of the highest set bit in "interval".
				uint32 temp = min_c(max_c(interval, 1), 255);
				for (calcInterval = 0; temp != 1; calcInterval++)
					temp = temp >> 1;
				calcInterval += 3;
				break;
			}

			case USB_SPEED_HIGHSPEED:
			case USB_SPEED_SUPERSPEED:
			case USB_SPEED_SUPERSPEEDPLUS:
			default:
				// Convert 1-16 into 0-15.
				calcInterval = min_c(max_c(interval, 1), 16) - 1;
				break;
		}
	}
	dwendpoint0 |= ENDPOINT_0_INTERVAL(calcInterval);

	// For non-isochronous endpoints, we want the controller to retry failed
	// transfers, if possible. (XHCI 1.2 § 4.10.2.3 p197.)
	if ((type & USB_OBJECT_ISO_PIPE) == 0)
		dwendpoint1 |= ENDPOINT_1_CERR(3);

	// Assign maximum burst size. (XHCI 1.2 § 4.8.2 p161.)
	dwendpoint1 |= ENDPOINT_1_MAXBURST(maxBurst);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
	// Bits 11 and 12 of a USB 2 wMaxPacketSize are extra transactions per
	// microframe, already taken as the burst size, not part of the packet
	// size. air/OS 6d877da057.
	if (speed < USB_SPEED_SUPERSPEED)
		maxPacketSize &= 0x7ff;
	ep->max_packet_size = maxPacketSize;
// SPDX-SnippetEnd

	// Assign maximum packet size, set the ring address, and set the
	// "Dequeue Cycle State" bit. (XHCI 1.2 § 6.2.3 Table 6-10 p453.)
	dwendpoint1 |= ENDPOINT_1_MAXPACKETSIZE(maxPacketSize);
	qwendpoint2 |= ENDPOINT_2_DCS_BIT | ep->trb_addr;

	// The Max Burst Payload is the number of bytes moved by a
	// maximum sized burst. (XHCI 1.2 § 4.11.7.1 p236.)
	ep->max_burst_payload = (maxBurst + 1) * maxPacketSize;
	if (ep->max_burst_payload == 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Zero means the endpoint has no packet size. The caller refuses
		// it without a syslog line.
		// SPDX-SnippetEnd
		return B_BAD_VALUE;
	}

	// Assign average TRB length.
	if ((type & USB_OBJECT_CONTROL_PIPE) != 0) {
		// Control pipes are a special case, as they rarely have
		// outbound transfers of any substantial size.
		dwendpoint4 |= ENDPOINT_4_AVGTRBLENGTH(8);
	} else if ((type & USB_OBJECT_ISO_PIPE) != 0) {
		// Isochronous pipes are another special case: the TRB size will be
		// one packet (which is normally smaller than the max packet size,
		// but we don't know what it is here.)
		dwendpoint4 |= ENDPOINT_4_AVGTRBLENGTH(maxPacketSize);
	} else {
		// Under all other circumstances, we put max_burst_payload in a TRB.
		dwendpoint4 |= ENDPOINT_4_AVGTRBLENGTH(ep->max_burst_payload);
	}

	// Assign maximum ESIT payload. (XHCI 1.2 § 4.14.2 p259.)
	if ((type & (USB_OBJECT_INTERRUPT_PIPE | USB_OBJECT_ISO_PIPE)) != 0) {
		// TODO: For SuperSpeedPlus endpoints, there is yet another descriptor
		// for isochronous endpoints that specifies the maximum ESIT payload.
		// We don't fetch this yet, so just fall back to the USB2 computation
		// method if bytesPerInterval is 0.
		if (speed >= USB_SPEED_SUPERSPEED && bytesPerInterval != 0)
			dwendpoint4 |= ENDPOINT_4_MAXESITPAYLOAD(bytesPerInterval);
		else
			dwendpoint4 |= ENDPOINT_4_MAXESITPAYLOAD((maxBurst + 1) * maxPacketSize);
	}

	_WriteContext(&device->input_ctx->endpoints[number].dwendpoint0,
		dwendpoint0);
	_WriteContext(&device->input_ctx->endpoints[number].dwendpoint1,
		dwendpoint1);
	_WriteContext(&device->input_ctx->endpoints[number].qwendpoint2,
		qwendpoint2);
	_WriteContext(&device->input_ctx->endpoints[number].dwendpoint4,
		dwendpoint4);

	TRACE("endpoint 0x%" B_PRIx32 " 0x%" B_PRIx32 " 0x%" B_PRIx64 " 0x%"
		B_PRIx32 "\n",
		_ReadContext(&device->input_ctx->endpoints[number].dwendpoint0),
		_ReadContext(&device->input_ctx->endpoints[number].dwendpoint1),
		_ReadContext(&device->input_ctx->endpoints[number].qwendpoint2),
		_ReadContext(&device->input_ctx->endpoints[number].dwendpoint4));

	return B_OK;
}


status_t
XHCI::GetPortSpeed(uint8 index, usb_speed* speed)
{
	if (index >= fPortCount)
		return B_BAD_INDEX;

	uint32 portStatus = ReadOpReg(XHCI_PORTSC(index));

	switch (PS_SPEED_GET(portStatus)) {
		case 1:
			*speed = USB_SPEED_FULLSPEED;
			break;
		case 2:
			*speed = USB_SPEED_LOWSPEED;
			break;
		case 3:
			*speed = USB_SPEED_HIGHSPEED;
			break;
		case 4:
			*speed = USB_SPEED_SUPERSPEED;
			break;
		case 5:
			*speed = USB_SPEED_SUPERSPEEDPLUS;
			break;

		default:
			TRACE_ALWAYS("nonstandard port speed %" B_PRId32 ", "
				"assuming SuperSpeed\n", PS_SPEED_GET(portStatus));
			*speed = USB_SPEED_SUPERSPEED;
			break;
	}

	return B_OK;
}


status_t
XHCI::GetPortStatus(uint8 index, usb_port_status* status)
{
	if (index >= fPortCount)
		return B_BAD_INDEX;

	status->status = status->change = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// Let the hub retire the old slot before addressing a replacement
	// on this port. Once the hub clears the change it sees the actual
	// connection on its next pass.
	if (fPortLost[index]) {
		status->change = PORT_STATUS_CONNECTION;
		return B_OK;
	}
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fDead)
		return B_OK;
			// empty
	// SPDX-SnippetEnd
	uint32 portStatus = ReadOpReg(XHCI_PORTSC(index));
	TRACE("port %" B_PRId8 " status=0x%08" B_PRIx32 "\n", index, portStatus);

	// build the status
	switch (PS_SPEED_GET(portStatus)) {
		case 2:
			status->status |= PORT_STATUS_LOW_SPEED;
			break;
		case 3:
			status->status |= PORT_STATUS_HIGH_SPEED;
			break;
		default:
			break;
	}

	if (portStatus & PS_CCS)
		status->status |= PORT_STATUS_CONNECTION;
	if (portStatus & PS_PED)
		status->status |= PORT_STATUS_ENABLE;
	if (portStatus & PS_OCA)
		status->status |= PORT_STATUS_OVER_CURRENT;
	if (portStatus & PS_PR)
		status->status |= PORT_STATUS_RESET;
	if (portStatus & PS_PP) {
		if (fPortSpeeds[index] >= USB_SPEED_SUPERSPEED)
			status->status |= PORT_STATUS_SS_POWER;
		else
			status->status |= PORT_STATUS_POWER;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Cold Attach Status (xHCI 1.2, 5.4.8 and 4.19.8): the port sees a
	// USB 3 device but could not train the link, often because the device
	// was attached across the controller reset at start. CCS stays 0 until
	// software gives the port a warm reset. Like Linux
	// (xhci_hub_report_usb3_link_state), report such a port as Compliance
	// mode, so Hub::Explore warm-resets it. Connection is not reported: a
	// hot reset (PR) does not leave this state.
	if (fPortSpeeds[index] >= USB_SPEED_SUPERSPEED) {
		uint32 linkState = portStatus & PS_PLS_MASK;
		if ((portStatus & PS_CAS) != 0 && linkState != PS_XDEV_COMP_MODE
			&& linkState != PS_XDEV_INACTIVE) {
			linkState = PS_XDEV_COMP_MODE;
		}
		status->status |= linkState;
	}
	// SPDX-SnippetEnd

	// build the change
	if (portStatus & PS_CSC)
		status->change |= PORT_STATUS_CONNECTION;
	if (portStatus & PS_PEC)
		status->change |= PORT_STATUS_ENABLE;
	if (portStatus & PS_OCC)
		status->change |= PORT_STATUS_OVER_CURRENT;
	if (portStatus & PS_PRC)
		status->change |= PORT_STATUS_RESET;

	if (fPortSpeeds[index] >= USB_SPEED_SUPERSPEED) {
		if (portStatus & PS_PLC)
			status->change |= PORT_CHANGE_LINK_STATE;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if ((portStatus & PS_WRC) == 0)
			fStuckWarmResetChange[index] = false;
		else if (!fStuckWarmResetChange[index])
		// SPDX-SnippetEnd
			status->change |= PORT_CHANGE_BH_PORT_RESET;
	}

	return B_OK;
}


status_t
XHCI::SetPortFeature(uint8 index, uint16 feature)
{
	TRACE("set port feature index %u feature %u\n", index, feature);
	if (index >= fPortCount)
		return B_BAD_INDEX;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fDead)
		return B_DEV_NOT_READY;
	// SPDX-SnippetEnd

	uint32 portRegister = XHCI_PORTSC(index);
	uint32 portStatus = ReadOpReg(portRegister) & ~PS_CLEAR;

	switch (feature) {
		case PORT_SUSPEND:
			if ((portStatus & PS_PED) == 0 || (portStatus & PS_PR)
				|| (portStatus & PS_PLS_MASK) >= PS_XDEV_U3) {
				TRACE_ERROR("USB core suspending device not in U0/U1/U2.\n");
				return B_BAD_VALUE;
			}
			portStatus &= ~PS_PLS_MASK;
			WriteOpReg(portRegister, portStatus | PS_LWS | PS_XDEV_U3);
			break;
		case PORT_RESET:
			WriteOpReg(portRegister, portStatus | PS_PR);
			break;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		case PORT_BH_PORT_RESET:
			// a warm reset, SuperSpeed ports only
			if (fPortSpeeds[index] < USB_SPEED_SUPERSPEED
				&& (portStatus & PS_PLS_MASK) != PS_XDEV_INACTIVE
				&& (portStatus & PS_PLS_MASK) != PS_XDEV_COMP_MODE)
				return B_BAD_VALUE;
		{
			uint32 before = ReadOpReg(portRegister);
			WriteOpReg(portRegister, portStatus | PS_WPR);
			uint32 after = before;
			for (int i = 0; i < 20; i++) {
				snooze(10000);
				after = ReadOpReg(portRegister);
				if ((after & (PS_WRC | PS_PRC)) != 0)
					break;
			}
			TRACE_ALWAYS("port %u warm reset: PORTSC %#" B_PRIx32 " -> %#"
				B_PRIx32 " (link state %" B_PRIu32 ", connected %d)\n", index,
				before, after, (after & PS_PLS_MASK) >> 5,
				(after & PS_CCS) != 0);
			break;
		}
		// SPDX-SnippetEnd
		case PORT_POWER:
			WriteOpReg(portRegister, portStatus | PS_PP);
			break;
		default:
			return B_BAD_VALUE;
	}
	ReadOpReg(portRegister);
	return B_OK;
}


status_t
XHCI::ClearPortFeature(uint8 index, uint16 feature)
{
	TRACE("clear port feature index %u feature %u\n", index, feature);
	if (index >= fPortCount)
		return B_BAD_INDEX;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fDead) {
		// the hub has seen that the port is empty
		if (feature == C_PORT_CONNECTION)
			fPortLost[index] = false;
		return B_OK;
	}
	// SPDX-SnippetEnd

	uint32 portRegister = XHCI_PORTSC(index);
	uint32 portStatus = ReadOpReg(portRegister) & ~PS_CLEAR;

	switch (feature) {
		case PORT_SUSPEND:
			portStatus = ReadOpReg(portRegister);
			if (portStatus & PS_PR)
				return B_BAD_VALUE;
			if (portStatus & PS_XDEV_U3) {
				if ((portStatus & PS_PED) == 0)
					return B_BAD_VALUE;
				portStatus &= ~PS_PLS_MASK;
				WriteOpReg(portRegister, portStatus | PS_XDEV_U0 | PS_LWS);
			}
			break;
		case PORT_ENABLE:
			WriteOpReg(portRegister, portStatus | PS_PED);
			break;
		case PORT_POWER:
			WriteOpReg(portRegister, portStatus & ~PS_PP);
			break;
		case C_PORT_CONNECTION:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			fPortLost[index] = false;
			// SPDX-SnippetEnd
			WriteOpReg(portRegister, portStatus | PS_CSC);
			break;
		case C_PORT_ENABLE:
			WriteOpReg(portRegister, portStatus | PS_PEC);
			break;
		case C_PORT_OVER_CURRENT:
			WriteOpReg(portRegister, portStatus | PS_OCC);
			break;
		case C_PORT_RESET:
			WriteOpReg(portRegister, portStatus | PS_PRC);
			break;
		case C_PORT_BH_PORT_RESET:
			WriteOpReg(portRegister, portStatus | PS_WRC);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			if ((ReadOpReg(portRegister) & PS_WRC) != 0
				&& !fStuckWarmResetChange[index]) {
				TRACE_ALWAYS("port %u: its warm reset change does not clear, "
					"not reporting it\n", index);
				fStuckWarmResetChange[index] = true;
			}
			// SPDX-SnippetEnd
			break;
		case C_PORT_LINK_STATE:
			WriteOpReg(portRegister, portStatus | PS_PLC);
			break;
		default:
			return B_BAD_VALUE;
	}

	ReadOpReg(portRegister);
	return B_OK;
}


status_t
XHCI::ControllerHalt()
{
	// Mask off run state
	WriteOpReg(XHCI_CMD, ReadOpReg(XHCI_CMD) & ~CMD_RUN);

	// wait for shutdown state
	if (WaitOpBits(XHCI_STS, STS_HCH, STS_HCH) != B_OK) {
		TRACE_ERROR("HCH shutdown timeout\n");
		return B_ERROR;
	}
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 atomozero
// SPDX-License-Identifier: MIT
static const bigtime_t kResetTimeout = 10000000;
// SPDX-SnippetEnd


status_t
XHCI::ControllerReset()
{
	TRACE("ControllerReset() cmd: 0x%" B_PRIx32 " sts: 0x%" B_PRIx32 "\n",
		ReadOpReg(XHCI_CMD), ReadOpReg(XHCI_STS));
	WriteOpReg(XHCI_CMD, ReadOpReg(XHCI_CMD) | CMD_HCRST);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Intel controllers need 1 ms after HCRST before any register is
	// read; an early read can hang the machine (Linux xhci_reset,
	// XHCI_INTEL_HOST). This covers the PCH and the Thunderbolt xHCI.
	if (fPCIInfo->vendor_id == PCI_VENDOR_INTEL)
		snooze(1000);
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero
	// SPDX-License-Identifier: MIT
	// The specification sets no limit for the reset; Linux waits up to
	// 10 seconds for HCRST and for CNR.
	if (WaitOpBits(XHCI_CMD, CMD_HCRST, 0, kResetTimeout) != B_OK) {
		TRACE_ERROR("ControllerReset() failed CMD_HCRST, sts: 0x%" B_PRIx32
			"\n", ReadOpReg(XHCI_STS));
		return B_ERROR;
	}

	if (WaitOpBits(XHCI_STS, STS_CNR, 0, kResetTimeout) != B_OK) {
		TRACE_ERROR("ControllerReset() failed STS_CNR\n");
		return B_ERROR;
	}
	// SPDX-SnippetEnd

	return B_OK;
}


int32
XHCI::InterruptHandler(void* data)
{
	return ((XHCI*)data)->Interrupt();
}


int32
XHCI::Interrupt()
{
	SpinLocker _(&fSpinlock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fPoweredDown || fDead)
		return B_UNHANDLED_INTERRUPT;
			// another device on the same line
	// SPDX-SnippetEnd

	uint32 status = ReadOpReg(XHCI_STS);
	uint32 temp = ReadRunReg32(XHCI_IMAN(0));
	WriteOpReg(XHCI_STS, status);
	WriteRunReg32(XHCI_IMAN(0), temp);

	int32 result = B_HANDLED_INTERRUPT;

	if ((status & STS_HCH) != 0) {
		TRACE_ERROR("Host Controller halted\n");
		return result;
	}
	if ((status & STS_HSE) != 0) {
		TRACE_ERROR("Host System Error\n");
		return result;
	}
	if ((status & STS_HCE) != 0) {
		TRACE_ERROR("Host Controller Error\n");
		return result;
	}

	if ((status & STS_EINT) == 0) {
		TRACE("STS: 0x%" B_PRIx32 " IRQ_PENDING: 0x%" B_PRIx32 "\n",
			status, temp);
		return B_UNHANDLED_INTERRUPT;
	}

	TRACE("Event Interrupt\n");
	release_sem_etc(fEventSem, 1, B_DO_NOT_RESCHEDULE);
	return B_INVOKE_SCHEDULER;
}


void
XHCI::Ring(uint8 slot, uint8 endpoint)
{
	TRACE("Ding Dong! slot:%d endpoint %d\n", slot, endpoint)
	if ((slot == 0 && endpoint > 0) || (slot > 0 && endpoint == 0))
		panic("Ring() invalid slot/endpoint combination\n");
	if (slot > fSlotCount || endpoint >= XHCI_MAX_ENDPOINTS)
		panic("Ring() invalid slot or endpoint\n");

	WriteDoorReg32(XHCI_DOORBELL(slot), XHCI_DOORBELL_TARGET(endpoint)
		| XHCI_DOORBELL_STREAMID(0));
	ReadDoorReg32(XHCI_DOORBELL(slot));
		// Flush PCI writes
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	As in Haiku, but only with \a wait does DoCommand() get the answer. */
void
XHCI::QueueCommand(xhci_trb* trb, bool wait)
{
	uint8 i, j;
	uint32 temp;

	i = fCmdIdx;
	j = fCmdCcs;

	TRACE("command[%u] = %" B_PRId32 " (0x%016" B_PRIx64 ", 0x%08" B_PRIx32
		", 0x%08" B_PRIx32 ")\n", i, TRB_3_TYPE_GET(trb->flags), trb->address,
		trb->status, trb->flags);

	fCmdRing[i].address = trb->address;
	fCmdRing[i].status = trb->status;
	temp = trb->flags;

	if (j)
		temp |= TRB_3_CYCLE_BIT;
	else
		temp &= ~TRB_3_CYCLE_BIT;
	temp &= ~TRB_3_TC_BIT;
	if (wait) {
		// first, because the answer can come as soon as the cycle bit is there
		atomic_set64((int64*)&fCmdAddr, fErst->rs_addr
			+ (XHCI_MAX_EVENTS + i) * sizeof(xhci_trb));
	}
	memory_write_barrier();
	fCmdRing[i].flags = B_HOST_TO_LENDIAN_INT32(temp);

	i++;

	if (i == (XHCI_MAX_COMMANDS - 1)) {
		temp = TRB_3_TYPE(TRB_TYPE_LINK) | TRB_3_TC_BIT;
		if (j)
			temp |= TRB_3_CYCLE_BIT;
		fCmdRing[i].flags = B_HOST_TO_LENDIAN_INT32(temp);

		i = 0;
		j ^= 1;
	}

	fCmdIdx = i;
	fCmdCcs = j;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Only one of this and _WaitForCommand() takes the address, so an answer that
	comes too late is never one to the next command.
*/
void
XHCI::HandleCmdComplete(xhci_trb* trb)
{
	if (TRB_2_COMP_CODE_GET(trb->status) == COMP_COMMAND_RING_STOPPED) {
		// not about a command, see _AbortCommand()
		return;
	}

	// In this order, and each only once: _SkipOldEvents() clears the address of an
	// old event before fCmdAddr is set for the next command.
	const uint64 command = atomic_get64((int64*)&fCmdAddr);
	memory_read_barrier();
	const uint64 address = trb->address;
	if (address == 0)
		return;

	if (address == command
		&& (uint64)atomic_test_and_set64((int64*)&fCmdAddr, 0, command)
			== command) {
		TRACE("Received command event\n");
		fCmdResult[0] = trb->status;
		fCmdResult[1] = B_LENDIAN_TO_HOST_INT32(trb->flags);
		release_sem_etc(fCmdCompSem, 1, B_DO_NOT_RESCHEDULE);
	} else
		TRACE_ERROR("received command event for unknown command!\n");
}
// SPDX-SnippetEnd


void
XHCI::HandleTransferComplete(xhci_trb* trb)
{
	const uint32 flags = B_LENDIAN_TO_HOST_INT32(trb->flags);
	const uint8 endpointNumber = TRB_3_ENDPOINT_GET(flags),
		slot = TRB_3_SLOT_GET(flags);

	if (slot > fSlotCount) {
		TRACE_ERROR("invalid slot\n");
		return;
	}
	if (endpointNumber == 0 || endpointNumber >= XHCI_MAX_ENDPOINTS) {
		TRACE_ERROR("invalid endpoint\n");
		return;
	}

	xhci_device* device = &fDevices[slot];
	xhci_endpoint* endpoint = &device->endpoints[endpointNumber - 1];

	if (endpoint->trbs == NULL) {
		TRACE_ERROR("got TRB but endpoint is not allocated!\n");
		return;
	}

	// Use mutex_trylock first, in case we are in KDL.
	MutexLocker endpointLocker(endpoint->lock, mutex_trylock(&endpoint->lock) == B_OK);
	if (!endpointLocker.IsLocked()) {
		// We failed to get the lock. Most likely it was destroyed
		// while we were waiting for it.
		return;
	}

	TRACE("HandleTransferComplete: ed %" B_PRIu32 ", status %" B_PRId32 "\n",
		  (flags & TRB_3_EVENT_DATA_BIT), trb->status);

	uint8 completionCode = TRB_2_COMP_CODE_GET(trb->status);

	if (completionCode == COMP_RING_OVERRUN || completionCode == COMP_RING_UNDERRUN) {
		// These occur on isochronous endpoints when there is no TRB ready to be
		// executed at the appropriate time. (XHCI 1.2 § 4.10.3.1 p204.)
		endpoint->status = completionCode;
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (endpoint->asleep && (completionCode == COMP_STOPPED
			|| completionCode == COMP_STOPPED_LENGTH_INVALID)) {
		// The computer goes to sleep. The transfer stays queued, and starts
		// again after the wake.
		return;
	}
	// SPDX-SnippetEnd

	int32 remainder = TRB_2_REM_GET(trb->status), transferred = -1;
	if ((flags & TRB_3_EVENT_DATA_BIT) != 0) {
		// In the case of an Event Data TRB, value in the status field refers
		// to the actual number of bytes transferred across the whole TD.
		// (XHCI 1.2 § 6.4.2.1 Table 6-38 p478.)
		transferred = remainder;
		remainder = -1;
	} else {
		// This should only occur under error conditions, or for isochronous transfers.
		TRACE("got transfer event for a non-Event Data TRB!\n");

		if (completionCode == COMP_STOPPED_LENGTH_INVALID)
			remainder = -1;
	}

	if (completionCode != COMP_SUCCESS && completionCode != COMP_SHORT_PACKET
			&& completionCode != COMP_STOPPED && completionCode != COMP_STOPPED_LENGTH_INVALID) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Once per transfer event. An isochronous endpoint raises one event
		// per packet, so an unplug can print thousands of identical lines
		// and stall the machine on the serial port. Log one code at most
		// once per 100 ms. ProcessEvents() holds fEventLock around this.
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 David Beckman
		// SPDX-License-Identifier: MIT
		const bigtime_t now = system_time();
		if (completionCode != fLastTransferErrorCode
				|| now - fLastTransferErrorLog >= 100000) {
			if (fSuppressedTransferErrors > 0) {
				TRACE_ALWAYS("(%" B_PRIu32 " further transfer errors "
					"suppressed)\n", fSuppressedTransferErrors);
				fSuppressedTransferErrors = 0;
			}
		// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			TRACE_ALWAYS("transfer error on slot %" B_PRId8 " endpoint %" B_PRId8
				": %s\n", slot, endpointNumber, xhci_error_string(completionCode));
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 David Beckman
			// SPDX-License-Identifier: MIT
			fLastTransferErrorLog = now;
			fLastTransferErrorCode = completionCode;
		} else
			fSuppressedTransferErrors++;
			// SPDX-SnippetEnd
	}

	phys_addr_t source = B_LENDIAN_TO_HOST_INT64(trb->address);
	if (source >= endpoint->trb_addr
			&& (source - endpoint->trb_addr) < (XHCI_ENDPOINT_RING_SIZE * sizeof(xhci_trb))) {
		// The "source" address points to a TRB on the ring.
		// See if we can figure out what it really corresponds to.
		const int64 offset = (source - endpoint->trb_addr) / sizeof(xhci_trb);
		const int32 type = TRB_3_TYPE_GET(endpoint->trbs[offset].flags);
		if (type == TRB_TYPE_EVENT_DATA || type == TRB_TYPE_LINK)
			source = B_LENDIAN_TO_HOST_INT64(endpoint->trbs[offset].address);
	}

	for (xhci_td* td = endpoint->td_list.Head(); td != NULL; td = endpoint->td_list.GetNext(td)) {
		int64 offset = (source - td->trb_addr) / sizeof(xhci_trb);
		if (offset < 0 || offset >= td->trb_count)
			continue;

		TRACE("HandleTransferComplete td %p trb %" B_PRId64 " found\n",
			td, offset);

		if (td->transfer != NULL && td->transfer->IsochronousData() != NULL) {
			usb_isochronous_data* isochronousData = td->transfer->IsochronousData();
			usb_iso_packet_descriptor& descriptor = isochronousData->packet_descriptors[offset];
			if (transferred < 0)
				transferred = (TRB_2_BYTES_GET(td->trbs[offset].status) - remainder);
			descriptor.actual_length = transferred;
			descriptor.status = xhci_error_status(completionCode,
				(td->transfer->TransferPipe()->Direction() != Pipe::Out));

			// Don't double-report completion status.
			completionCode = COMP_SUCCESS;

			if (offset != (td->trb_used - 1)) {
				// We'll be sent here again.
				return;
			}

			// Compute the real transferred length.
			transferred = 0;
			for (int32 i = 0; i <= offset; i++) {
				usb_iso_packet_descriptor& descriptor = isochronousData->packet_descriptors[i];
				if (descriptor.status == B_NO_INIT) {
					// Assume success.
					descriptor.actual_length = descriptor.request_length;
					descriptor.status = B_OK;
				}
				transferred += descriptor.actual_length;
			}

			// Report the endpoint status (if any.)
			if (endpoint->status != 0) {
				completionCode = endpoint->status;
				endpoint->status = 0;
			}
		} else if (completionCode == COMP_STOPPED_LENGTH_INVALID) {
			// To determine transferred length, sum up the lengths of all TRBs
			// prior to the referenced one. (XHCI 1.2 § 4.6.9 p136.)
			transferred = 0;
			for (int32 i = 0; i < offset; i++)
				transferred += TRB_2_BYTES_GET(td->trbs[i].status);
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (TRB_3_TYPE_GET(B_LENDIAN_TO_HOST_INT32(td->trbs[0].flags))
				== TRB_TYPE_SETUP_STAGE) {
			// The stages of a control transfer are TDs of their own, so the event
			// at the end knows nothing about the data. With the data stage, a
			// short packet has an event, and the status stage still follows.
			// (As process_ctrl_td() in Linux' xhci-ring.c.)
			const bool success = completionCode == COMP_SUCCESS
				|| completionCode == COMP_SHORT_PACKET;
			int32 requested = 0;
			if (TRB_3_TYPE_GET(B_LENDIAN_TO_HOST_INT32(td->trbs[1].flags))
					== TRB_TYPE_DATA_STAGE) {
				requested = TRB_2_BYTES_GET(
					B_LENDIAN_TO_HOST_INT32(td->trbs[1].status));
				if (offset == 1 && remainder >= 0) {
					td->data_stage_length = max_c(0, requested - remainder);
					if (success)
						return;
				}
			}
			if (td->data_stage_length >= 0)
				transferred = td->data_stage_length;
			else
				transferred = success ? requested : 0;
		}
		// SPDX-SnippetEnd

		// The TRB at offset trb_used will be the link TRB, which we do not
		// care about (and should not generate an interrupt at all.) We really
		// care about the properly last TRB, at index "count - 1", which the
		// Event Data TRB that _LinkDescriptorForPipe creates points to.
		//
		// But if we have an unsuccessful completion code, the transfer
		// likely failed midway; so just accept it anyway.
		if (offset == (td->trb_used - 1) || completionCode != COMP_SUCCESS) {
			_UnlinkDescriptorForPipe(td, endpoint);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (td->transfer != NULL && td->transfer->IsFragmented()
				&& completionCode == COMP_SUCCESS) {
				// FinishTransfers() may queue its next fragment
				endpoint->finishing_fragment = td->transfer;
			}
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Witold Bołt
			// SPDX-License-Identifier: MIT
			_ClearRingEntries(endpoint, td->ring_link, 1);
			_ClearRingEntries(endpoint, td->ring_event_data, 1);
			// SPDX-SnippetEnd

			td->trb_completion_code = completionCode;
			td->td_transferred = transferred;
			td->trb_left = remainder;

			// add descriptor to finished list
			if (mutex_trylock(&fFinishedLock) != B_OK)
				mutex_lock(&fFinishedLock);
			fFinishedList.Add(td);
			mutex_unlock(&fFinishedLock);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Not before it is on that list, or a cancel would not see it.
			endpointLocker.Unlock();
			// SPDX-SnippetEnd

			release_sem_etc(fFinishTransfersSem, 1, B_DO_NOT_RESCHEDULE);
			TRACE("HandleTransferComplete td %p done\n", td);
		} else {
			TRACE_ERROR("successful TRB 0x%" B_PRIxPHYSADDR " was found, but it wasn't "
				"the last in the TD!\n", source);
		}
		return;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The TD was already retired. An isochronous event-data completion,
	// or the stop when CodyCam quits, can still name its TRB.
	if (completionCode == COMP_SUCCESS || completionCode == COMP_SHORT_PACKET
			|| completionCode == COMP_STOPPED
			|| completionCode == COMP_STOPPED_LENGTH_INVALID) {
		TRACE("TRB 0x%" B_PRIxPHYSADDR " was already retired\n", source);
		return;
	}
	// SPDX-SnippetEnd
	TRACE_ERROR("TRB 0x%" B_PRIxPHYSADDR " was not found in the endpoint!\n", source);
}


void
XHCI::DumpRing(xhci_trb* trbs, uint32 size)
{
	if (!Lock()) {
		TRACE("Unable to get lock!\n");
		return;
	}

	for (uint32 i = 0; i < size; i++) {
		TRACE("command[%" B_PRId32 "] = %" B_PRId32 " (0x%016" B_PRIx64 ","
			" 0x%08" B_PRIx32 ", 0x%08" B_PRIx32 ")\n", i,
			TRB_3_TYPE_GET(B_LENDIAN_TO_HOST_INT32(trbs[i].flags)),
			trbs[i].address, trbs[i].status, trbs[i].flags);
	}

	Unlock();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Sends a command and waits for the answer. Mostly as in Haiku, but one that has
	no answer does not stay in the way of the next. An endpoint that has to stop
	can be using the memory of a transfer. When the controller does not answer
	that, all of it is stopped.
*/
status_t
XHCI::DoCommand(xhci_trb* trb)
{
	if (!Lock()) {
		TRACE("Unable to get lock!\n");
		return B_ERROR;
	}
	if (fAsleep || fDead) {
		Unlock();
		return B_DEV_NOT_READY;
	}

	const uint32 type = TRB_3_TYPE_GET(trb->flags);
	const bool mustAnswer = type == TRB_TYPE_STOP_ENDPOINT
		|| type == TRB_TYPE_SET_TR_DEQUEUE;

	// Nothing from before is for this command.
	int32 semCount = 0;
	get_sem_count(fCmdCompSem, &semCount);
	if (semCount > 0)
		acquire_sem_etc(fCmdCompSem, semCount, B_RELATIVE_TIMEOUT, 0);
	_SkipOldEvents();

	QueueCommand(trb, true);
	Ring(0, 0);

	status_t status = _WaitForCommand(
		mustAnswer ? kControllerTimeout : kCommandTimeout);
	if (mustAnswer || type == TRB_TYPE_RESET_ENDPOINT) {
		xhci_device& device = fDevices[TRB_3_SLOT_GET(trb->flags)];
		atomic_add64(&device.endpoints[TRB_3_ENDPOINT_GET(trb->flags) - 1]
			.tries_time, fCommandTime);
	}
	if (status != B_OK) {
		if (status == B_TIMED_OUT) {
			TRACE_ERROR("no answer to command %" B_PRIu32 "\n", type);
			if (mustAnswer || _AbortCommand() != B_OK)
				_StopForGood("the controller does not answer any more");
		}
		Unlock();
		return status;
	}

	uint32 completionCode = TRB_2_COMP_CODE_GET(fCmdResult[0]);
	TRACE("command complete\n");
	if (completionCode != COMP_SUCCESS) {
		// (The commands that stop an endpoint are tried again, and who sends them
		// has one line for all of that.)
		if (!mustAnswer && type != TRB_TYPE_RESET_ENDPOINT) {
			TRACE_ERROR("unsuccessful command %" B_PRId32 ", error %s (%" B_PRId32
				")\n", type, xhci_error_string(completionCode), completionCode);
		}
		status = B_IO_ERROR;
	}

	trb->status = fCmdResult[0];
	trb->flags = fCmdResult[1];

	Unlock();
	return status;
}


/*!	Waits for the answer to the last command. The caller has the bus locked. The
	time is counted in short waits and not read from the clock: when the whole
	computer stood still (a virtual machine, the kernel debugger), the controller
	still gets its time after that. fCommandTime is how long it took, counted in
	the same way.
*/
status_t
XHCI::_WaitForCommand(bigtime_t timeout)
{
	for (bigtime_t waited = 0; waited < timeout;
			waited += kCommandPollInterval) {
		const bigtime_t start = system_time();
		status_t status = acquire_sem_etc(fCmdCompSem, 1, B_RELATIVE_TIMEOUT,
			kCommandPollInterval);
		// (min_c() would read the clock twice)
		const bigtime_t turn = system_time() - start;
		fCommandTime = waited + min_c(turn, kCommandPollInterval);
		if (status != B_TIMED_OUT)
			return status;

		// In some error cases there is no interrupt. And the event thread can be
		// waiting for an endpoint that is locked by who sent this command.
		uint32 result[2];
		if (_FindCommandEvent(result)) {
			if (atomic_get_and_set64((int64*)&fCmdAddr, 0) == 0) {
				// the event thread has it after all
				return acquire_sem(fCmdCompSem);
			}
			fCmdResult[0] = result[0];
			fCmdResult[1] = result[1];
			return B_OK;
		}
		release_sem(fEventSem);
	}

	// From here on an answer is too late, unless the event thread has it already.
	if (atomic_get_and_set64((int64*)&fCmdAddr, 0) == 0)
		return acquire_sem(fCmdCompSem);
	return B_TIMED_OUT;
}


/*!	The answer to the next command comes after the events that are there now.
	Those can have one to an older command at the same place of its ring, when
	the event thread has been waiting for long. They lose their address, so that
	thread does not take them for the answer either. The controller does not write
	there before it has processed them. The caller has the bus locked.
*/
void
XHCI::_SkipOldEvents()
{
	const uint32 position = atomic_get(&fEventPosition);
	fCmdEventIdx = position & 0xffff;
	fCmdEventCcs = position >> 16;
	for (int32 i = 0; i < XHCI_MAX_EVENTS; i++) {
		xhci_trb* event = &fEventRing[fCmdEventIdx];
		const uint32 flags = B_LENDIAN_TO_HOST_INT32(event->flags);
		if (((flags & TRB_3_CYCLE_BIT) != 0 ? 1 : 0) != fCmdEventCcs)
			break;
		if (TRB_3_TYPE_GET(flags) == TRB_TYPE_COMMAND_COMPLETION)
			event->address = 0;
		if (++fCmdEventIdx == XHCI_MAX_EVENTS) {
			fCmdEventIdx = 0;
			fCmdEventCcs ^= 1;
		}
	}
	memory_write_barrier();
}


/*!	Looks for the answer to the last command among the events that came after it
	was sent, and leaves it there. When the event thread has processed it, that
	has taken fCmdAddr.
*/
bool
XHCI::_FindCommandEvent(uint32* result)
{
	const uint64 command = atomic_get64((int64*)&fCmdAddr);
	if (command == 0)
		return false;

	uint16 index = fCmdEventIdx;
	uint8 cycle = fCmdEventCcs;
	for (int32 i = 0; i < XHCI_MAX_EVENTS; i++) {
		const xhci_trb* event = &fEventRing[index];
		const uint32 flags = B_LENDIAN_TO_HOST_INT32(event->flags);
		if (((flags & TRB_3_CYCLE_BIT) != 0 ? 1 : 0) != cycle)
			return false;

		memory_read_barrier();
		if (TRB_3_TYPE_GET(flags) == TRB_TYPE_COMMAND_COMPLETION
			&& event->address == command
			&& TRB_2_COMP_CODE_GET(event->status)
				!= COMP_COMMAND_RING_STOPPED) {
			result[0] = event->status;
			result[1] = flags;
			return true;
		}
		if (++index == XHCI_MAX_EVENTS) {
			index = 0;
			cycle ^= 1;
		}
	}
	return false;
}


/*!	Takes back a command that has no answer (XHCI 1.2 § 4.6.1.2). A controller
	that works can be stuck in one, for example when a device never accepts its
	address. No other command would run until then, also not one that has to stop
	an endpoint. The caller has the bus locked. An error means that the controller
	does not answer this either.
*/
status_t
XHCI::_AbortCommand()
{
	// The controller goes on at another place than that of the old command, so
	// that a late answer is not taken for one to the next. That place has to be
	// at a multiple of 64 bytes. The commands in between do nothing, and nobody
	// waits for them: they are run when the old command ends just now.
	while ((fCmdIdx * sizeof(xhci_trb)) % 64 != 0) {
		xhci_trb noop = {};
		noop.flags = TRB_3_TYPE(TRB_TYPE_CMD_NOOP);
		QueueCommand(&noop, false);
	}
	memory_write_barrier();

	const uint64 next = fErst->rs_addr
		+ (XHCI_MAX_EVENTS + fCmdIdx) * sizeof(xhci_trb);
	const uint32 low = (uint32)next | (fCmdCcs != 0 ? CRCR_RCS : 0);
	if ((ReadOpReg(XHCI_CRCR_LO) & CRCR_CRR) != 0) {
		// The ring can stop between the two, and then the address counts.
		WriteOpReg(XHCI_CRCR_LO, low | CRCR_CA);
		WriteOpReg(XHCI_CRCR_HI, (uint32)(next >> 32));
		// (counted as in _WaitForCommand())
		bigtime_t waited = 0;
		while ((ReadOpReg(XHCI_CRCR_LO) & CRCR_CRR) != 0) {
			if (waited >= kControllerTimeout)
				return B_TIMED_OUT;
			snooze(kAbortPollInterval);
			waited += kAbortPollInterval;
		}
	}

	WriteOpReg(XHCI_CRCR_LO, low);
	WriteOpReg(XHCI_CRCR_HI, (uint32)(next >> 32));
	return B_OK;
}


/*!	For an endpoint that has to stop, or that is stopped already. When the
	controller was stopped for good, so are all endpoints. B_IO_ERROR means that
	the controller refuses, and B_DEV_NOT_READY that it does not know the endpoint
	(any more), so it does not use its ring.
*/
status_t
XHCI::_DoEndpointCommand(xhci_trb* trb)
{
	const uint8 slot = TRB_3_SLOT_GET(trb->flags);
	const uint8 id = TRB_3_ENDPOINT_GET(trb->flags) - 1;
	const status_t status = DoCommand(trb);
	if (fDead)
		return B_OK;
	if (status == B_IO_ERROR) {
		const uint8 code = TRB_2_COMP_CODE_GET(trb->status);
		fDevices[slot].endpoints[id].refusal = code;
		if (code == COMP_SLOT_NOT_ENABLED || code == COMP_ENDPOINT_NOT_ENABLED)
			return B_DEV_NOT_READY;
	}
	return status;
}


/*!	The controller does not answer any more, or does not stop an endpoint, as
	\a reason says. It must not touch the memory of a transfer after that has
	ended, so it is stopped, and does not come back until the computer restarts.
	Its ports are empty from now on: the stack takes the devices away, and that
	ends their transfers. Linux does the same for a controller that does not
	answer (xhci_hc_died()). The caller has the bus locked.
*/
void
XHCI::_StopForGood(const char* reason)
{
	if (fDead)
		return;

	TRACE_ERROR("PCI %02x:%02x.%x: %s (status %#" B_PRIx32 ", command ring %#"
		B_PRIx32 ")\n", fPCIInfo->bus, fPCIInfo->device, fPCIInfo->function,
		reason,
		ReadOpReg(XHCI_STS), ReadOpReg(XHCI_CRCR_LO));

	// (this turns its interrupts off as well)
	WriteOpReg(XHCI_CMD, 0);
	const bool halted = WaitOpBits(XHCI_STS, STS_HCH, STS_HCH) == B_OK;

	// Also when it says that it halted. A controller that is gone reads as all
	// ones, and that looks the same.
	uint16 command = fPci->read_pci_config(fDevice, PCI_command, 2);
	command &= ~PCI_command_master;
	command |= PCI_command_int_disable;
	fPci->write_pci_config(fDevice, PCI_command, 2, command);
	command = fPci->read_pci_config(fDevice, PCI_command, 2);
	if (command != 0xffff && (command & PCI_command_master) != 0) {
		TRACE_ERROR("it still has access to memory, and has %shalted\n",
			halted ? "" : "not ");
	}

	for (uint32 i = 0; i < fPortCount; i++)
		fPortLost[i] = true;

	// Not before this: other threads give memory back when they see it.
	memory_write_barrier();
	fDead = true;

	TRACE_ERROR("PCI %02x:%02x.%x: controller stopped. All USB devices on it "
		"are gone until the computer restarts\n", fPCIInfo->bus,
		fPCIInfo->device, fPCIInfo->function);
	fStack->TriggerExplore();
}
// SPDX-SnippetEnd


status_t
XHCI::Noop()
{
	TRACE("Issue No-Op\n");
	xhci_trb trb;
	trb.address = 0;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_CMD_NOOP);

	return DoCommand(&trb);
}


status_t
XHCI::EnableSlot(uint8* slot)
{
	TRACE("Enable Slot\n");
	xhci_trb trb;
	trb.address = 0;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_ENABLE_SLOT);

	status_t status = DoCommand(&trb);
	if (status != B_OK)
		return status;

	*slot = TRB_3_SLOT_GET(trb.flags);
	return *slot != 0 ? B_OK : B_BAD_VALUE;
}


status_t
XHCI::DisableSlot(uint8 slot)
{
	TRACE("Disable Slot\n");
	xhci_trb trb;
	trb.address = 0;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_DISABLE_SLOT) | TRB_3_SLOT(slot);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const status_t status = DoCommand(&trb);
	if (status == B_IO_ERROR
		&& TRB_2_COMP_CODE_GET(trb.status) == COMP_SLOT_NOT_ENABLED) {
		return B_OK;
	}
	return status;
	// SPDX-SnippetEnd
}


status_t
XHCI::SetAddress(uint64 inputContext, bool bsr, uint8 slot)
{
	TRACE("Set Address\n");
	xhci_trb trb;
	trb.address = inputContext;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_ADDRESS_DEVICE) | TRB_3_SLOT(slot);

	if (bsr)
		trb.flags |= TRB_3_BSR_BIT;

	return DoCommand(&trb);
}


status_t
XHCI::ConfigureEndpoint(uint64 inputContext, bool deconfigure, uint8 slot)
{
	TRACE("Configure Endpoint\n");
	xhci_trb trb;
	trb.address = inputContext;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_CONFIGURE_ENDPOINT) | TRB_3_SLOT(slot);

	if (deconfigure)
		trb.flags |= TRB_3_DCEP_BIT;

	return DoCommand(&trb);
}


status_t
XHCI::EvaluateContext(uint64 inputContext, uint8 slot)
{
	TRACE("Evaluate Context\n");
	xhci_trb trb;
	trb.address = inputContext;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_EVALUATE_CONTEXT) | TRB_3_SLOT(slot);

	return DoCommand(&trb);
}


status_t
XHCI::ResetEndpoint(bool preserve, xhci_endpoint* endpoint)
{
	TRACE("Reset Endpoint\n");

	switch (_GetEndpointState(endpoint)) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
		case ENDPOINT_STATE_DISABLED:
			// The controller does not have it, see Resume().
			return B_OK;
			// SPDX-SnippetEnd
		case ENDPOINT_STATE_STOPPED:
			TRACE("Reset Endpoint: already stopped");
			return B_OK;
		case ENDPOINT_STATE_HALTED:
			TRACE("Reset Endpoint: warning, weird state!");
		default:
			break;
	}

	xhci_trb trb;
	trb.address = 0;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_RESET_ENDPOINT)
		| TRB_3_SLOT(endpoint->device->slot) | TRB_3_ENDPOINT(endpoint->id + 1);
	if (preserve)
		trb.flags |= TRB_3_PRSV_BIT;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return _DoEndpointCommand(&trb);
	// SPDX-SnippetEnd
}


status_t
XHCI::StopEndpoint(bool suspend, xhci_endpoint* endpoint)
{
	TRACE("Stop Endpoint\n");

	switch (_GetEndpointState(endpoint)) {
		case ENDPOINT_STATE_HALTED:
			TRACE("Stop Endpoint: error, halted");
			return B_DEV_STALLED;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
		case ENDPOINT_STATE_DISABLED:
			// The controller does not have it, see Resume().
			return B_OK;
		case ENDPOINT_STATE_ERROR:
			// It does not run, and Set TR Dequeue is what it needs.
			// (XHCI 1.2 § 4.8.3.)
			return B_OK;
			// SPDX-SnippetEnd
		case ENDPOINT_STATE_STOPPED:
			TRACE("Stop Endpoint: already stopped");
			return B_OK;
		default:
			break;
	}

	xhci_trb trb;
	trb.address = 0;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_STOP_ENDPOINT)
		| TRB_3_SLOT(endpoint->device->slot) | TRB_3_ENDPOINT(endpoint->id + 1);
	if (suspend)
		trb.flags |= TRB_3_SUSPEND_ENDPOINT_BIT;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const status_t status = _DoEndpointCommand(&trb);
	if (suspend && status == B_IO_ERROR) {
		TRACE_ERROR("could not stop endpoint %u of slot %u (completion code %u)\n",
			endpoint->id, endpoint->device->slot, endpoint->refusal);
	}
	return status;
	// SPDX-SnippetEnd
}


status_t
XHCI::SetTRDequeue(uint64 dequeue, uint16 stream, uint8 endpoint, uint8 slot)
{
	TRACE("Set TR Dequeue\n");
	xhci_trb trb;
	trb.address = dequeue | ENDPOINT_2_DCS_BIT;
		// The DCS bit is copied from the address field as in ConfigureEndpoint.
		// (XHCI 1.2 § 4.6.10 p142.)
	trb.status = TRB_2_STREAM(stream);
	trb.flags = TRB_3_TYPE(TRB_TYPE_SET_TR_DEQUEUE)
		| TRB_3_SLOT(slot) | TRB_3_ENDPOINT(endpoint);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return _DoEndpointCommand(&trb);
	// SPDX-SnippetEnd
}


status_t
XHCI::ResetDevice(uint8 slot)
{
	TRACE("Reset Device\n");
	xhci_trb trb;
	trb.address = 0;
	trb.status = 0;
	trb.flags = TRB_3_TYPE(TRB_TYPE_RESET_DEVICE) | TRB_3_SLOT(slot);

	return DoCommand(&trb);
}


int32
XHCI::EventThread(void* data)
{
	((XHCI*)data)->CompleteEvents();
	return B_OK;
}


void
XHCI::CompleteEvents()
{
	while (!fStopThreads) {
		if (acquire_sem(fEventSem) < B_OK)
			continue;

		// eat up sems that have been released by multiple interrupts
		int32 semCount = 0;
		get_sem_count(fEventSem, &semCount);
		if (semCount > 0)
			acquire_sem_etc(fEventSem, semCount, B_RELATIVE_TIMEOUT, 0);

		ProcessEvents();
	}
}


void
XHCI::ProcessEvents()
{
	// Use mutex_trylock first, in case we are in KDL.
	MutexLocker locker(fEventLock, mutex_trylock(&fEventLock) == B_OK);
	if (!locker.IsLocked()) {
		// We failed to get the lock. This really should not happen.
		TRACE_ERROR("failed to acquire event lock!\n");
		return;
	}

	uint16 i = fEventIdx;
	uint8 j = fEventCcs;
	uint8 t = 2;

	while (1) {
		uint32 temp = B_LENDIAN_TO_HOST_INT32(fEventRing[i].flags);
		uint8 event = TRB_3_TYPE_GET(temp);
		TRACE("event[%u] = %u (0x%016" B_PRIx64 " 0x%08" B_PRIx32 " 0x%08"
			B_PRIx32 ")\n", i, event, fEventRing[i].address,
			fEventRing[i].status, B_LENDIAN_TO_HOST_INT32(fEventRing[i].flags));
		uint8 k = (temp & TRB_3_CYCLE_BIT) ? 1 : 0;
		if (j != k)
			break;

		switch (event) {
			case TRB_TYPE_COMMAND_COMPLETION:
				HandleCmdComplete(&fEventRing[i]);
				break;
			case TRB_TYPE_TRANSFER:
				HandleTransferComplete(&fEventRing[i]);
				break;
			case TRB_TYPE_PORT_STATUS_CHANGE:
				TRACE("port change detected\n");
				break;
			default:
				TRACE_ERROR("Unhandled event = %u\n", event);
				break;
		}

		i++;
		if (i == XHCI_MAX_EVENTS) {
			i = 0;
			j ^= 1;
			if (!--t)
				break;
		}
	}

	fEventIdx = i;
	fEventCcs = j;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	atomic_set(&fEventPosition, i | (j << 16));
	// SPDX-SnippetEnd

	uint64 addr = fErst->rs_addr + i * sizeof(xhci_trb);
	WriteRunReg32(XHCI_ERDP_LO(0), (uint32)addr | ERDP_BUSY);
	WriteRunReg32(XHCI_ERDP_HI(0), (uint32)(addr >> 32));
}


int32
XHCI::FinishThread(void* data)
{
	((XHCI *)data)->FinishTransfers();
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
XHCI::_RecoverHaltedEndpoint(xhci_endpoint* endpoint, xhci_td* td)
{
	if (endpoint == NULL || endpoint->trbs == NULL || endpoint->device == NULL
		|| td == NULL || td->trbs == NULL
		|| td->trb_used >= td->trb_count) {
		return;
	}

	// The link at the end of the descriptor returns to its Event Data TRB
	// on the endpoint ring. The ring continues at the TRB after that one.
	// On this CPU the descriptor buffer is host endian, which is little
	// endian, so the swap is a no-op.
	const phys_addr_t resume = B_LENDIAN_TO_HOST_INT64(
		td->trbs[td->trb_used].address) + sizeof(xhci_trb);

	MutexLocker endpointLocker(endpoint->lock);
	if (_GetEndpointState(endpoint) != ENDPOINT_STATE_HALTED
		|| endpoint->recovering || td->ring_clears != endpoint->ring_clears) {
		// (When the ring was cleared since, it is a later transfer that halted
		// the endpoint, and that one comes here too.)
		return;
	}
	if (endpoint->doorbell_holds > 0) {
		// Whoever holds the doorbell resets a halted endpoint too, and until
		// that succeeds nothing can run.
		endpoint->needs_restart = true;
		return;
	}
	endpoint->recovering = true;
	xhci_tries tries = _Tries(endpoint, true);
	endpointLocker.Unlock();

	TRACE("recovering halted endpoint %" B_PRIu8 " of slot %" B_PRIu8 "\n",
		endpoint->id, endpoint->device->slot);
	status_t status = _StopForRestart(endpoint, tries);

	endpointLocker.Lock();
	if (endpoint->trbs == NULL)
		return;
	endpoint->recovering = false;

	Transfer* transfers[XHCI_MAX_TRANSFERS];
	int32 transfersCount = 0;
	DoublyLinkedList<xhci_td> tdList;
	if (endpoint->ring_clears != td->ring_clears) {
		// The transfers were cancelled meanwhile. The controller goes on at
		// another place now, and not at the TRB after this descriptor.
		status = B_OK;
	} else if (endpoint->doorbell_holds > 0) {
		// They are being cancelled.
		endpoint->needs_restart = true;
		return;
	} else if (status == B_OK && endpoint->td_list.IsEmpty()) {
		memset(endpoint->trbs, 0, sizeof(xhci_trb) * XHCI_ENDPOINT_RING_SIZE);
		endpoint->used = 0;
		endpoint->next = 0;
		endpoint->ring_clears++;
		status = SetTRDequeue(endpoint->trb_addr, 0, endpoint->id + 1,
			endpoint->device->slot);
	} else if (status == B_OK) {
		status = SetTRDequeue(resume, 0, endpoint->id + 1,
			endpoint->device->slot);
	}
	if (status != B_OK) {
		TRACE_ERROR("recovering halted endpoint %" B_PRIu8 " of slot %" B_PRIu8
			" failed: %s\n", endpoint->id, endpoint->device->slot,
			strerror(status));
		// Nothing would ever finish what is queued.
		endpoint->needs_restart = true;
		transfersCount = _TakeTransfers(endpoint, transfers);
		if (status == B_IO_ERROR) {
			tries.refusals++;
			// The controller refuses, and may still use what is on the ring.
			endpoint->doorbell_holds++;
			status = _RestartRing(endpoint, endpointLocker, tdList, tries);
			_ReleaseDoorbell(endpoint, status == B_OK);
		}
	} else if (!endpoint->td_list.IsEmpty())
		_RingIfAllowed(endpoint);
	endpointLocker.Unlock();

	_EndTransfers(transfers, transfersCount, B_DEV_NOT_READY);
	_FreeDescriptors(tdList);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
XHCI::RecoverHaltedEndpoint(xhci_endpoint* endpoint)
{
	if (endpoint == NULL || endpoint->trbs == NULL || endpoint->device == NULL)
		return;

	// The completed TD is already off the endpoint list. Only a halted
	// endpoint needs a reset; a soft error still has a live ring.
	MutexLocker endpointLocker(endpoint->lock);
	if (_GetEndpointState(endpoint) != ENDPOINT_STATE_HALTED)
		return;
	if (endpoint->doorbell_holds > 0) {
		// see _RecoverHaltedEndpoint()
		endpoint->needs_restart = true;
		return;
	}

	TRACE_ERROR("reset halted endpoint %u slot %u\n",
		endpoint->id, endpoint->device->slot);

	endpoint->doorbell_holds++;
	xhci_tries tries = _Tries(endpoint, true);
	endpointLocker.Unlock();
	status_t status = _StopForRestart(endpoint, tries);
	endpointLocker.Lock();
	if (endpoint->trbs == NULL)
		return;

	Transfer* transfers[XHCI_MAX_TRANSFERS];
	const int32 transfersCount = _TakeTransfers(endpoint, transfers);
	DoublyLinkedList<xhci_td> tdList;
	endpoint->status = 0;
	if (status == B_OK || status == B_IO_ERROR)
		status = _RestartRing(endpoint, endpointLocker, tdList, tries);
	else
		endpoint->needs_restart = true;
	_ReleaseDoorbell(endpoint, status == B_OK);
	endpointLocker.Unlock();

	_EndTransfers(transfers, transfersCount, B_CANCELED);
	_FreeDescriptors(tdList);
}
// SPDX-SnippetEnd


void
XHCI::FinishTransfers()
{
	while (!fStopThreads) {
		if (acquire_sem(fFinishTransfersSem) < B_OK)
			continue;

		// eat up sems that have been released by multiple interrupts
		int32 semCount = 0;
		get_sem_count(fFinishTransfersSem, &semCount);
		if (semCount > 0)
			acquire_sem_etc(fFinishTransfersSem, semCount, B_RELATIVE_TIMEOUT, 0);

		mutex_lock(&fFinishedLock);
		TRACE("finishing transfers\n");
		while (!fFinishedList.IsEmpty()) {
			xhci_td* td = fFinishedList.RemoveHead();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// for _WaitForFinished()
			fTakenCount++;
			fFinishingPipe = td->transfer != NULL
				? td->transfer->TransferPipe() : NULL;
			// SPDX-SnippetEnd
			mutex_unlock(&fFinishedLock);

			TRACE("finishing transfer td %p\n", td);

			Transfer* transfer = td->transfer;
			if (transfer == NULL) {
				// No transfer? Quick way out.
				FreeDescriptor(td);
				mutex_lock(&fFinishedLock);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				fDoneCount = fTakenCount;
				// SPDX-SnippetEnd
				continue;
			}

			bool directionIn = (transfer->TransferPipe()->Direction() != Pipe::Out);

			const uint8 completionCode = td->trb_completion_code;
			status_t callbackStatus = xhci_error_status(completionCode, directionIn);

			size_t actualLength = transfer->FragmentLength();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			const bool isControl = (transfer->TransferPipe()->Type()
				& USB_OBJECT_CONTROL_PIPE) != 0;
			if (isControl) {
				// HandleTransferComplete() knows it, also after a success.
				actualLength = td->td_transferred;
			} else if (completionCode != COMP_SUCCESS) {
				actualLength = td->td_transferred;
				if (td->td_transferred == -1)
					actualLength = transfer->FragmentLength() - td->trb_left;
				TRACE("transfer not successful, actualLength=%" B_PRIuSIZE "\n",
					actualLength);
			}
			// SPDX-SnippetEnd

			if (directionIn && actualLength > 0 && !transfer->IsPhysical()) {
				TRACE("copying in iov count %ld\n", transfer->VectorCount());
				status_t status = transfer->PrepareKernelAccess();
				if (status == B_OK) {
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					// The packets of an isochronous transfer that were short leave
					// room between them.
					ReadDescriptor(td, transfer->Vector(),
						transfer->VectorCount(), transfer->IsPhysical(),
						transfer->IsochronousData() != NULL
							? SIZE_MAX : actualLength);
					// SPDX-SnippetEnd
				} else {
					callbackStatus = status;
				}
			}

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A control endpoint that halted is reset before the callback.
			// A device refuses a request it does not support with a stall,
			// and the next request needs the endpoint running.
			// A bulk or interrupt endpoint that stalled is reset too. The
			// driver clears the halt in the device, and nothing else would
			// reset the endpoint in the controller, so the next transfer
			// would never run. Only a stall: an unplug raises transaction
			// errors in bursts, and each command to a slot that is gone
			// costs a timeout on this thread.
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			xhci_endpoint* endpoint
				= (xhci_endpoint*)transfer->TransferPipe()->ControllerCookie();
			if (endpoint != NULL && completionCode != COMP_SUCCESS
				&& completionCode != COMP_SHORT_PACKET
				&& (endpoint->id == 0 || (completionCode == COMP_STALL
					&& transfer->IsochronousData() == NULL))) {
				_RecoverHaltedEndpoint(endpoint, td);
			}
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A transaction error or babble halts a bulk or interrupt
			// endpoint too (xHCI 1.2, 4.10.2.3 and 4.10.2.4). Linux resets it
			// (xhci-ring.c, xhci_handle_halted_endpoint() for
			// COMP_USB_TRANSACTION_ERROR and COMP_BABBLE_DETECTED_ERROR).
			// Left halted, a receive transfer queued again behind it never
			// completed: a Bluetooth radio's events stopped without a word.
			// _RecoverHaltedEndpoint() acts only on an endpoint that is
			// halted.
			if (endpoint != NULL && endpoint->id != 0
				&& transfer->IsochronousData() == NULL
				&& (completionCode == COMP_USB_TRANSACTION
					|| completionCode == COMP_BABBLE
					|| completionCode == COMP_SPLIT_TRANSACTION)) {
				_RecoverHaltedEndpoint(endpoint, td);
			}
			// SPDX-SnippetEnd

			FreeDescriptor(td);

			// this transfer may still have data left
			bool finished = true;
			transfer->AdvanceByFragment(actualLength);
			if (completionCode == COMP_SUCCESS
					&& transfer->FragmentLength() > 0) {
				TRACE("still %" B_PRIuSIZE " bytes left on transfer\n",
					transfer->FragmentLength());
				callbackStatus = SubmitTransfer(transfer);
				finished = (callbackStatus != B_OK);
			}
			if (finished) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// Babble, stall, and a transaction error halt the endpoint.
				// Leave it halted and every later transfer on this controller
				// stops (Haiku #20149). Reset the ring before the callback
				// queues the next packet.
				// Isochronous audio keeps the earlier reset. A stall, a
				// transaction error or babble on any other pipe was already
				// handled above.
				if (transfer->IsochronousData() != NULL
					&& (completionCode == COMP_BABBLE || completionCode == COMP_STALL
						|| completionCode == COMP_USB_TRANSACTION
						|| completionCode == COMP_SPLIT_TRANSACTION)) {
					Pipe* pipe = transfer->TransferPipe();
					xhci_endpoint* endpoint = (pipe != NULL)
						? (xhci_endpoint*)pipe->ControllerCookie() : NULL;
					RecoverHaltedEndpoint(endpoint);
				}
				// SPDX-SnippetEnd

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// No fragment follows, so the callback may queue a transfer.
				if (endpoint != NULL && transfer->IsFragmented()) {
					MutexLocker endpointLocker(endpoint->lock);
					if (endpoint->finishing_fragment == transfer)
						endpoint->finishing_fragment = NULL;
				}
				// SPDX-SnippetEnd

				// The actualLength was already handled in AdvanceByFragment.
				transfer->Finished(callbackStatus, 0);
				delete transfer;
			}

			mutex_lock(&fFinishedLock);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			fDoneCount = fTakenCount;
			fFinishingPipe = NULL;
			// SPDX-SnippetEnd
		}
		mutex_unlock(&fFinishedLock);
	}
}


inline void
XHCI::WriteOpReg(uint32 reg, uint32 value)
{
	*(volatile uint32*)(fRegisters + fOperationalRegisterOffset + reg) = value;
}


inline uint32
XHCI::ReadOpReg(uint32 reg)
{
	return *(volatile uint32*)(fRegisters + fOperationalRegisterOffset + reg);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 atomozero
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	One turn counts for 10 ms at most, so that time in which this thread, or the
	whole computer, stood still is not held against the controller.
*/
inline status_t
XHCI::WaitOpBits(uint32 reg, uint32 mask, uint32 expected, bigtime_t timeout)
{
	bigtime_t waited = 0;
	bool reported = false;
	uint32 value = ReadOpReg(reg);
	while ((value & mask) != expected) {
		if (!reported && waited > 100000) {
			TRACE("delay waiting on reg 0x%" B_PRIX32 " match 0x%" B_PRIX32
				" (0x%" B_PRIX32 ")\n",	reg, expected, mask);
			reported = true;
		}
		if (waited > timeout) {
			TRACE_ERROR("timeout waiting on reg 0x%" B_PRIX32
				" match 0x%" B_PRIX32 " (0x%" B_PRIX32 "), value 0x%" B_PRIX32
				"\n", reg, expected, mask, value);
			return B_ERROR;
		}
		const bigtime_t start = system_time();
		snooze(1000);
		const bigtime_t turn = system_time() - start;
		waited += min_c(turn, 10000);
		value = ReadOpReg(reg);
	}
	return B_OK;
}
// SPDX-SnippetEnd


inline uint32
XHCI::ReadCapReg32(uint32 reg)
{
	return *(volatile uint32*)(fRegisters + fCapabilityRegisterOffset + reg);
}


inline void
XHCI::WriteCapReg32(uint32 reg, uint32 value)
{
	*(volatile uint32*)(fRegisters + fCapabilityRegisterOffset + reg) = value;
}


inline uint32
XHCI::ReadRunReg32(uint32 reg)
{
	return *(volatile uint32*)(fRegisters + fRuntimeRegisterOffset + reg);
}


inline void
XHCI::WriteRunReg32(uint32 reg, uint32 value)
{
	*(volatile uint32*)(fRegisters + fRuntimeRegisterOffset + reg) = value;
}


inline uint32
XHCI::ReadDoorReg32(uint32 reg)
{
	return *(volatile uint32*)(fRegisters + fDoorbellRegisterOffset + reg);
}


inline void
XHCI::WriteDoorReg32(uint32 reg, uint32 value)
{
	*(volatile uint32*)(fRegisters + fDoorbellRegisterOffset + reg) = value;
}


inline addr_t
XHCI::_OffsetContextAddr(addr_t p)
{
	if (fContextSizeShift == 1) {
		// each structure is page aligned, each pointer is 32 bits aligned
		uint32 offset = p & ((B_PAGE_SIZE - 1) & ~31U);
		p += offset;
	}
	return p;
}

inline uint32
XHCI::_ReadContext(uint32* p)
{
	p = (uint32*)_OffsetContextAddr((addr_t)p);
	return *p;
}


inline void
XHCI::_WriteContext(uint32* p, uint32 value)
{
	p = (uint32*)_OffsetContextAddr((addr_t)p);
	*p = value;
}


inline uint64
XHCI::_ReadContext(uint64* p)
{
	p = (uint64*)_OffsetContextAddr((addr_t)p);
	return *p;
}


inline void
XHCI::_WriteContext(uint64* p, uint64 value)
{
	p = (uint64*)_OffsetContextAddr((addr_t)p);
	*p = value;
}
