/*
 * Copyright 2009, Vincent Duvert, vincent.duvert@free.fr
 * Copyright 2009, Clemens Zeidler, haiku@clemens-zeidler.de
 * Copyright 2008-2015, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2006, Bryan Varner. All rights reserved.
 * Copyright 2005, Nathan Whitehorn. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ACPI.h>
#include <dpc.h>
#include <KernelExport.h>
#include <PCI.h>
#include <drivers/smbios.h>

#include <safemode.h>

extern "C" {
#include "acpi.h"
#include "accommon.h"
#include "acdisasm.h"
#include "acnamesp.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "achware.h"
// SPDX-SnippetEnd
}
#include "ACPIPrivate.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "pci_private.h"
#include "r5_device_power.h"
#include "r5_wake_power.h"
#include <lock.h>
#include <r5_sleep_idle.h>
#include <util/AutoLock.h>


// as in pci_root.cpp
#define PCI_ROOT_MODULE_NAME "bus_managers/pci/root/driver_v1"

struct pci_root_module_info* gPCIRootManager;
// SPDX-SnippetEnd

#include "arch_init.h"


//#define TRACE_ACPI_BUS
#ifdef TRACE_ACPI_BUS
#define TRACE(x...) dprintf("acpi: " x)
#else
#define TRACE(x...)
#endif

#define ERROR(x...) dprintf("acpi: " x)

#define ACPI_DEVICE_ID_LENGTH	0x08

extern dpc_module_info* gDPC;
void* gDPCHandle = NULL;


static bool
checkAndLogFailure(const ACPI_STATUS status, const char* msg)
{
	bool failure = ACPI_FAILURE(status);
	if (failure)
		dprintf("acpi: %s %s\n", msg, AcpiFormatException(status));

	return failure;
}


static ACPI_STATUS
get_device_by_hid_callback(ACPI_HANDLE object, UINT32 depth, void* context,
	void** _returnValue)
{
	uint32* counter = (uint32*)context;
	ACPI_BUFFER buffer;

	TRACE("get_device_by_hid_callback %p, %d, %p\n", object, depth, context);

	*_returnValue = NULL;

	if (counter[0] == counter[1]) {
		buffer.Length = 254;
		buffer.Pointer = malloc(255);

		if (checkAndLogFailure(AcpiGetName(object, ACPI_FULL_PATHNAME, &buffer),
				"Failed to find device")) {
			free(buffer.Pointer);
			return AE_CTRL_TERMINATE;
		}

		((char*)buffer.Pointer)[buffer.Length] = '\0';
		*_returnValue = buffer.Pointer;
		return AE_CTRL_TERMINATE;
	}

	counter[1]++;
	return AE_OK;
}


#ifdef ACPI_DEBUG_OUTPUT


static void
globalGPEHandler(UINT32 eventType, ACPI_HANDLE device, UINT32 eventNumber,
	void* context)
{
	ACPI_BUFFER path;
	char deviceName[256];
	path.Length = sizeof(deviceName);
	path.Pointer = deviceName;

	ACPI_STATUS status = AcpiNsHandleToPathname(device, &path);
	if (ACPI_FAILURE(status))
		strcpy(deviceName, "(missing)");

	switch (eventType) {
		case ACPI_EVENT_TYPE_GPE:
			dprintf("acpi: GPE Event %d for %s\n", eventNumber, deviceName);
			break;

		case ACPI_EVENT_TYPE_FIXED:
		{
			switch (eventNumber) {
				case ACPI_EVENT_PMTIMER:
					dprintf("acpi: PMTIMER(%d) event for %s\n", eventNumber,
						deviceName);
					break;

				case ACPI_EVENT_GLOBAL:
					dprintf("acpi: Global(%d) event for %s\n", eventNumber,
						deviceName);
					break;

				case ACPI_EVENT_POWER_BUTTON:
					dprintf("acpi: Powerbutton(%d) event for %s\n", eventNumber,
						deviceName);
					break;

				case ACPI_EVENT_SLEEP_BUTTON:
					dprintf("acpi: sleepbutton(%d) event for %s\n", eventNumber,
						deviceName);
					break;

				case ACPI_EVENT_RTC:
					dprintf("acpi: RTC(%d) event for %s\n", eventNumber,
						deviceName);
					break;

				default:
					dprintf("acpi: unknown fixed(%d) event for %s\n",
						eventNumber, deviceName);
			}
			break;
		}

		default:
			dprintf("acpi: unknown event type (%d:%d)  event for %s\n",
				eventType, eventNumber, deviceName);
	}
}


static void globalNotifyHandler(ACPI_HANDLE device, UINT32 value, void* context)
{
	ACPI_BUFFER path;
	char deviceName[256];
	path.Length = sizeof(deviceName);
	path.Pointer = deviceName;

	ACPI_STATUS status = AcpiNsHandleToPathname(device, &path);
	if (ACPI_FAILURE(status))
		strcpy(deviceName, "(missing)");

	dprintf("acpi: Notify event %d for %s\n", value, deviceName);
}


#endif


//	#pragma mark - ACPI bus manager API


static status_t
acpi_std_ops(int32 op,...)
{
	switch (op) {
		case B_MODULE_INIT:
		{
			void *settings;
			bool acpiDisabled = false;
			AcpiGbl_CopyDsdtLocally = true;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (the same add-on as gPCIManager, which is loaded)
			if (get_module(PCI_ROOT_MODULE_NAME,
					(module_info**)&gPCIRootManager) != B_OK) {
				gPCIRootManager = NULL;
			}
			// SPDX-SnippetEnd

			settings = load_driver_settings("kernel");
			if (settings != NULL) {
				acpiDisabled = !get_driver_boolean_parameter(settings, "acpi",
					true, true);
				unload_driver_settings(settings);
			}

			if (!acpiDisabled) {
				// check if safemode settings disable ACPI
				settings = load_driver_settings(B_SAFEMODE_DRIVER_SETTINGS);
				if (settings != NULL) {
					acpiDisabled = get_driver_boolean_parameter(settings,
						B_SAFEMODE_DISABLE_ACPI, false, false);
					unload_driver_settings(settings);
				}
			}

			if (acpiDisabled) {
				ERROR("ACPI disabled\n");
				return ENOSYS;
			}

			if (gDPC->new_dpc_queue(&gDPCHandle, "acpi_task",
					B_URGENT_DISPLAY_PRIORITY + 1) != B_OK) {
				ERROR("failed to create os execution queue\n");
				return B_ERROR;
			}

#ifdef ACPI_DEBUG_OUTPUT
			AcpiDbgLevel = ACPI_DEBUG_ALL | ACPI_LV_VERBOSE;
			AcpiDbgLayer = ACPI_ALL_COMPONENTS;
#endif

			bool isApple = false;
#if defined(__i386__) || defined(__x86_64__)
			smbios_module_info* smbios;
			if (get_module(SMBIOS_MODULE_NAME, (module_info**)&smbios) == B_OK) {
				if (smbios->match_vendor_product("Apple Inc.", NULL)
					|| smbios->match_vendor_product("Apple Computer, Inc.", NULL))
					isApple = true;
				else if (smbios->match_vendor_product("Dell Inc.", "XPS 13 9343"))
					// Dell XPS 13 9343 needs _REV to be 5, as otherwise the Intel HDA does not show
					// up on the bus. Needs to be set before AcpiInitializeSubsystem() is called.
					gOverrideREV = 5;

				put_module(SMBIOS_MODULE_NAME);
			}
#endif

			if (checkAndLogFailure(AcpiInitializeSubsystem(),
					"AcpiInitializeSubsystem failed"))
				goto err_dpc;

			// Enable "slack" interpreter mode that tolerates common mistakes in BIOSes
			AcpiGbl_EnableInterpreterSlack = TRUE;

			if (checkAndLogFailure(AcpiInitializeTables(NULL, 0, TRUE),
					"AcpiInitializeTables failed"))
				goto err_acpi;

			if (isApple) {
				// Apple's ACPI disables certain hardware (iGPUs, Thunderbolt controllers) when _OSI
				// returns values other than "Darwin".
				if (AcpiUpdateInterfaces(ACPI_DISABLE_ALL_VENDOR_STRINGS) != AE_OK
					|| AcpiInstallInterface((ACPI_STRING)"Darwin") != AE_OK)
					ERROR("failed to install Darwin OSI");
			}

			if (checkAndLogFailure(AcpiLoadTables(),
					"AcpiLoadTables failed"))
				goto err_acpi;

			/* Install the default address space handlers. */

			arch_init_interrupt_controller();

			if (checkAndLogFailure(AcpiEnableSubsystem(
						ACPI_FULL_INITIALIZATION),
					"AcpiEnableSubsystem failed"))
				goto err_acpi;

			embedded_controller_probe_ecdt();

			if (checkAndLogFailure(AcpiInitializeObjects(
						ACPI_FULL_INITIALIZATION),
					"AcpiInitializeObjects failed"))
				goto err_acpi;

			//TODO: Walk namespace init ALL _PRW's

#ifdef ACPI_DEBUG_OUTPUT
			checkAndLogFailure(
				AcpiInstallGlobalEventHandler(globalGPEHandler, NULL),
				"Failed to install global GPE-handler.");

			checkAndLogFailure(AcpiInstallNotifyHandler(ACPI_ROOT_OBJECT,
					ACPI_ALL_NOTIFY, globalNotifyHandler, NULL),
				"Failed to install global Notify-handler.");
#endif
			checkAndLogFailure(AcpiEnableAllRuntimeGpes(),
				"Failed to enable all runtime Gpes");

			checkAndLogFailure(AcpiUpdateAllGpes(),
				"Failed to update all Gpes");

			TRACE("ACPI initialized\n");
			return B_OK;

		err_acpi:
			checkAndLogFailure(AcpiTerminate(), "AcpiTerminate failed");

		err_dpc:
			gDPC->delete_dpc_queue(gDPCHandle);
			gDPCHandle = NULL;

			return B_ERROR;
		}

		case B_MODULE_UNINIT:
		{
			checkAndLogFailure(AcpiTerminate(),
				"Could not bring system out of ACPI mode. Oh well.");

			gDPC->delete_dpc_queue(gDPCHandle);
			gDPCHandle = NULL;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (gPCIRootManager != NULL) {
				put_module(PCI_ROOT_MODULE_NAME);
				gPCIRootManager = NULL;
			}
			// SPDX-SnippetEnd
			break;
		}

		default:
			return B_ERROR;
	}
	return B_OK;
}


status_t
get_handle(acpi_handle parent, const char *pathname, acpi_handle *retHandle)
{
	return AcpiGetHandle(parent, (ACPI_STRING)pathname, retHandle) == AE_OK
		? B_OK : B_ERROR;
}


status_t
get_name(acpi_handle handle, uint32 nameType, char* returnedName,
	size_t bufferLength)
{
	ACPI_BUFFER buffer = {bufferLength, (void*)returnedName};
	return AcpiGetName(handle, nameType, &buffer) == AE_OK ? B_OK : B_ERROR;
}


status_t
acquire_global_lock(uint16 timeout, uint32 *handle)
{
	return AcpiAcquireGlobalLock(timeout, (UINT32*)handle) == AE_OK
		? B_OK : B_ERROR;
}


status_t
release_global_lock(uint32 handle)
{
	return AcpiReleaseGlobalLock(handle) == AE_OK ? B_OK : B_ERROR;
}


status_t
install_notify_handler(acpi_handle device, uint32 handlerType,
	acpi_notify_handler handler, void *context)
{
	return AcpiInstallNotifyHandler(device, handlerType,
		(ACPI_NOTIFY_HANDLER)handler, context) == AE_OK ? B_OK : B_ERROR;
}


status_t
remove_notify_handler(acpi_handle device, uint32 handlerType,
	acpi_notify_handler handler)
{
	return AcpiRemoveNotifyHandler(device, handlerType,
		(ACPI_NOTIFY_HANDLER)handler) == AE_OK ? B_OK : B_ERROR;
}


status_t
update_all_gpes()
{
	return AcpiUpdateAllGpes() == AE_OK ? B_OK : B_ERROR;
}


status_t
enable_gpe(acpi_handle handle, uint32 gpeNumber)
{
	return AcpiEnableGpe(handle, gpeNumber) == AE_OK ? B_OK : B_ERROR;
}


status_t
disable_gpe(acpi_handle handle, uint32 gpeNumber)
{
	return AcpiDisableGpe(handle, gpeNumber) == AE_OK ? B_OK : B_ERROR;
}


status_t
clear_gpe(acpi_handle handle, uint32 gpeNumber)
{
	return AcpiClearGpe(handle, gpeNumber) == AE_OK ? B_OK : B_ERROR;
}


status_t
set_gpe(acpi_handle handle, uint32 gpeNumber, uint8 action)
{
	return AcpiSetGpe(handle, gpeNumber, action) == AE_OK ? B_OK : B_ERROR;
}


status_t
finish_gpe(acpi_handle handle, uint32 gpeNumber)
{
	return AcpiFinishGpe(handle, gpeNumber) == AE_OK ? B_OK : B_ERROR;
}


status_t
install_gpe_handler(acpi_handle handle, uint32 gpeNumber, uint32 type,
	acpi_gpe_handler handler, void *data)
{
	return AcpiInstallGpeHandler(handle, gpeNumber, type,
		(ACPI_GPE_HANDLER)handler, data) == AE_OK ? B_OK : B_ERROR;
}


status_t
remove_gpe_handler(acpi_handle handle, uint32 gpeNumber,
	acpi_gpe_handler address)
{
	return AcpiRemoveGpeHandler(handle, gpeNumber, (ACPI_GPE_HANDLER)address)
		== AE_OK ? B_OK : B_ERROR;
}


status_t
install_address_space_handler(acpi_handle handle, uint32 spaceId,
	acpi_adr_space_handler handler, acpi_adr_space_setup setup,	void *data)
{
	return AcpiInstallAddressSpaceHandler(handle, spaceId,
		(ACPI_ADR_SPACE_HANDLER)handler, (ACPI_ADR_SPACE_SETUP)setup, data)
		== AE_OK ? B_OK : B_ERROR;
}


status_t
remove_address_space_handler(acpi_handle handle, uint32 spaceId,
	acpi_adr_space_handler handler)
{
	return AcpiRemoveAddressSpaceHandler(handle, spaceId,
		(ACPI_ADR_SPACE_HANDLER)handler) == AE_OK ? B_OK : B_ERROR;
}


void
enable_fixed_event(uint32 event)
{
	AcpiEnableEvent(event, 0);
}


void
disable_fixed_event(uint32 event)
{
	AcpiDisableEvent(event, 0);
}


uint32
fixed_event_status(uint32 event)
{
	ACPI_EVENT_STATUS status = 0;
	AcpiGetEventStatus(event, &status);
	return status/* & ACPI_EVENT_FLAG_SET*/;
}


void
reset_fixed_event(uint32 event)
{
	AcpiClearEvent(event);
}


status_t
install_fixed_event_handler(uint32 event, acpi_event_handler handler,
	void *data)
{
	return AcpiInstallFixedEventHandler(event, (ACPI_EVENT_HANDLER)handler, data) == AE_OK
		? B_OK : B_ERROR;
}


status_t
remove_fixed_event_handler(uint32 event, acpi_event_handler handler)
{
	return AcpiRemoveFixedEventHandler(event, (ACPI_EVENT_HANDLER)handler) == AE_OK
		? B_OK : B_ERROR;
}


status_t
get_next_entry(uint32 objectType, const char *base, char *result,
	size_t length, void **counter)
{
	ACPI_HANDLE parent, child, newChild;
	ACPI_BUFFER buffer;
	ACPI_STATUS status;

	// TRACE("get_next_entry %" B_PRId32 ", %s\n", objectType, base);

	if (base == NULL || !strcmp(base, "\\")) {
		parent = ACPI_ROOT_OBJECT;
	} else {
		status = AcpiGetHandle(NULL, (ACPI_STRING)base, &parent);
		if (status != AE_OK)
			return B_ENTRY_NOT_FOUND;
	}

	child = *counter;

	status = AcpiGetNextObject(objectType, parent, child, &newChild);
	if (status != AE_OK)
		return B_ENTRY_NOT_FOUND;

	*counter = newChild;
	buffer.Length = length;
	buffer.Pointer = result;

	status = AcpiGetName(newChild, ACPI_FULL_PATHNAME, &buffer);
	if (status != AE_OK)
		return B_NO_MEMORY; /* Corresponds to AE_BUFFER_OVERFLOW */

	return B_OK;
}


status_t
get_next_object(uint32 objectType, acpi_handle parent,
	acpi_handle* currentChild)
{
	acpi_handle child = *currentChild;
	return AcpiGetNextObject(objectType, parent, child, currentChild) == AE_OK
		? B_OK : B_ERROR;
}


status_t
get_device(const char* hid, uint32 index, char* result, size_t resultLength)
{
	ACPI_STATUS status;
	uint32 counter[2] = {index, 0};
	char *buffer = NULL;

	TRACE("get_device %s, index %" B_PRId32 "\n", hid, index);
	status = AcpiGetDevices((ACPI_STRING)hid, (ACPI_WALK_CALLBACK)&get_device_by_hid_callback,
		counter, (void**)&buffer);
	if (status != AE_OK || buffer == NULL)
		return B_ENTRY_NOT_FOUND;

	strlcpy(result, buffer, resultLength);
	free(buffer);
	return B_OK;
}


status_t
get_device_info(const char *path, char** hid, char** cidList,
	size_t cidListCount, char** uid, char** cls)
{
	ACPI_HANDLE handle;
	ACPI_DEVICE_INFO *info;

	TRACE("get_device_info: path %s\n", path);
	if (AcpiGetHandle(NULL, (ACPI_STRING)path, &handle) != AE_OK)
		return B_ENTRY_NOT_FOUND;

	if (AcpiGetObjectInfo(handle, &info) != AE_OK)
		return B_BAD_TYPE;

	if ((info->Valid & ACPI_VALID_HID) != 0 && hid != NULL)
		*hid = strndup(info->HardwareId.String, info->HardwareId.Length);

	if ((info->Valid & ACPI_VALID_CID) != 0 && cidList != NULL) {
		if (cidListCount > info->CompatibleIdList.Count)
			cidListCount = info->CompatibleIdList.Count;
		for (size_t i = 0; i < cidListCount; i++) {
			cidList[i] = strndup(info->CompatibleIdList.Ids[i].String,
				info->CompatibleIdList.Ids[i].Length);
		}
	}

	if ((info->Valid & ACPI_VALID_UID) != 0 && uid != NULL)
		*uid = strndup(info->UniqueId.String, info->UniqueId.Length);

	if ((info->Valid & ACPI_VALID_CLS) != 0 && cls != NULL
		&& info->ClassCode.Length >= ACPI_PCICLS_STRING_SIZE) {
		*cls = strndup(info->ClassCode.String, info->ClassCode.Length);
	}

	AcpiOsFree(info);
	return B_OK;
}


status_t
get_device_addr(const char *path, uint32 *addr)
{
	ACPI_HANDLE handle;

	TRACE("get_device_adr: path %s\n", path);
	if (AcpiGetHandle(NULL, (ACPI_STRING)path, &handle) != AE_OK)
		return B_ENTRY_NOT_FOUND;

	status_t status = B_BAD_VALUE;
	acpi_data buf;
	acpi_object_type object;
	buf.pointer = &object;
	buf.length = sizeof(acpi_object_type);
	if (addr != NULL
		&& evaluate_method(handle, "_ADR", NULL, &buf) == B_OK
		&& object.object_type == ACPI_TYPE_INTEGER) {
		status = B_OK;
		*addr = object.integer.integer;
	}
	return status;
}


uint32
get_object_type(const char* path)
{
	ACPI_HANDLE handle;
	ACPI_OBJECT_TYPE type;

	if (AcpiGetHandle(NULL, (ACPI_STRING)path, &handle) != AE_OK)
		return B_ENTRY_NOT_FOUND;

	AcpiGetType(handle, &type);
	return type;
}


status_t
get_object(const char* path, acpi_object_type** _returnValue)
{
	ACPI_HANDLE handle;
	ACPI_BUFFER buffer;
	ACPI_STATUS status;

	status = AcpiGetHandle(NULL, (ACPI_STRING)path, &handle);
	if (status != AE_OK)
		return B_ENTRY_NOT_FOUND;

	buffer.Pointer = NULL;
	buffer.Length = ACPI_ALLOCATE_BUFFER;

	status = AcpiEvaluateObject(handle, NULL, NULL, &buffer);

	*_returnValue = (acpi_object_type*)buffer.Pointer;
	return status == AE_OK ? B_OK : B_ERROR;
}


status_t
get_object_typed(const char* path, acpi_object_type** _returnValue,
	uint32 objectType)
{
	ACPI_HANDLE handle;
	ACPI_BUFFER buffer;
	ACPI_STATUS status;

	status = AcpiGetHandle(NULL, (ACPI_STRING)path, &handle);
	if (status != AE_OK)
		return B_ENTRY_NOT_FOUND;

	buffer.Pointer = NULL;
	buffer.Length = ACPI_ALLOCATE_BUFFER;

	status = AcpiEvaluateObjectTyped(handle, NULL, NULL, &buffer, objectType);

	*_returnValue = (acpi_object_type*)buffer.Pointer;
	return status == AE_OK ? B_OK : B_ERROR;
}


status_t
ns_handle_to_pathname(acpi_handle targetHandle, acpi_data *buffer)
{
	status_t status = AcpiNsHandleToPathname(targetHandle,
		(ACPI_BUFFER*)buffer, false);
	return status == AE_OK ? B_OK : B_ERROR;
}


status_t
evaluate_object(acpi_handle handle, const char* object, acpi_objects *args,
	acpi_object_type* returnValue, size_t bufferLength)
{
	ACPI_BUFFER buffer;
	ACPI_STATUS status;

	buffer.Pointer = returnValue;
	buffer.Length = bufferLength;

	status = AcpiEvaluateObject(handle, (ACPI_STRING)object,
		(ACPI_OBJECT_LIST*)args, returnValue != NULL ? &buffer : NULL);
	if (status == AE_BUFFER_OVERFLOW)
		dprintf("evaluate_object: the passed buffer is too small!\n");

	return status == AE_OK ? B_OK : B_ERROR;
}


status_t
evaluate_method(acpi_handle handle, const char* method,
	acpi_objects *args, acpi_data *returnValue)
{
	ACPI_STATUS status;

	status = AcpiEvaluateObject(handle, (ACPI_STRING)method,
		(ACPI_OBJECT_LIST*)args, (ACPI_BUFFER*)returnValue);
	if (status == AE_BUFFER_OVERFLOW)
		dprintf("evaluate_method: the passed buffer is too small!\n");

	return status == AE_OK ? B_OK : B_ERROR;
}


status_t
get_irq_routing_table(acpi_handle busDeviceHandle, acpi_data *retBuffer)
{
	ACPI_STATUS status;

	status = AcpiGetIrqRoutingTable(busDeviceHandle, (ACPI_BUFFER*)retBuffer);
	if (status == AE_BUFFER_OVERFLOW)
		dprintf("get_irq_routing_table: the passed buffer is too small!\n");

	return status == AE_OK ? B_OK : B_ERROR;
}


status_t
get_current_resources(acpi_handle busDeviceHandle, acpi_data *retBuffer)
{
	return AcpiGetCurrentResources(busDeviceHandle, (ACPI_BUFFER*)retBuffer)
		== AE_OK ? B_OK : B_ERROR;
}


status_t
get_possible_resources(acpi_handle busDeviceHandle, acpi_data *retBuffer)
{
	return AcpiGetPossibleResources(busDeviceHandle, (ACPI_BUFFER*)retBuffer)
		== AE_OK ? B_OK : B_ERROR;
}


status_t
set_current_resources(acpi_handle busDeviceHandle, acpi_data *buffer)
{
	return AcpiSetCurrentResources(busDeviceHandle, (ACPI_BUFFER*)buffer)
		== AE_OK ? B_OK : B_ERROR;
}


status_t
walk_resources(acpi_handle busDeviceHandle, char* method,
	acpi_walk_resources_callback callback, void* context)
{
	return AcpiWalkResources(busDeviceHandle, method,
		(ACPI_WALK_RESOURCE_CALLBACK)callback, context);
}


status_t
walk_namespace(acpi_handle busDeviceHandle, uint32 objectType,
	uint32 maxDepth, acpi_walk_callback descendingCallback,
	acpi_walk_callback ascendingCallback, void* context, void** returnValue)
{
	return AcpiWalkNamespace(objectType, busDeviceHandle, maxDepth,
		(ACPI_WALK_CALLBACK)descendingCallback,
		(ACPI_WALK_CALLBACK)ascendingCallback, context, returnValue);
}


status_t
prepare_sleep_state(uint8 state, void (*wakeFunc)(void), size_t size)
{
	ACPI_STATUS acpiStatus;

	TRACE("prepare_sleep_state %d, %p, %ld\n", state, wakeFunc, size);

	if (state != ACPI_POWER_STATE_OFF) {
		physical_entry wakeVector;
		status_t status;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if (size == 0) {
			// wakeFunc is already the physical address of the vector
			wakeVector.address = (phys_addr_t)(addr_t)wakeFunc;
		} else {
			// Note: The supplied code must already be locked into memory.
			status = get_memory_map((const void*)wakeFunc, size, &wakeVector,
				1);
			if (status != B_OK)
				return status;
		}
		// SPDX-SnippetEnd

#	if B_HAIKU_PHYSICAL_BITS > 32
		if (wakeVector.address >= 0x100000000LL) {
			ERROR("prepare_sleep_state(): ACPI 2.0c says use 32 bit "
				"vector, but we have a physical address >= 4 GB\n");
		}
#	endif
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// Only set the real mode vector: a 64 bit vector would make the
		// firmware enter it in protected mode.
		acpiStatus = AcpiSetFirmwareWakingVector(wakeVector.address, 0);
		// SPDX-SnippetEnd
		if (acpiStatus != AE_OK)
			return B_ERROR;
	}

	acpiStatus = AcpiEnterSleepStatePrep(state);
	if (acpiStatus != AE_OK)
		return B_ERROR;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
status_t
enter_sleep_state(uint8 state)
{
	ACPI_STATUS status;

	TRACE("enter_sleep_state %d\n", state);

	cpu_status cpu = disable_interrupts();
	status = AcpiEnterSleepState(state);
	restore_interrupts(cpu);
	if (state == ACPI_POWER_STATE_OFF)
		panic("AcpiEnterSleepState should not return.");

	// When sleeping succeeds, the system resumes through the firmware waking
	// vector instead of returning here.
	ERROR("enter_sleep_state(%d) failed: %s\n", state,
		AcpiFormatException(status));
	return B_ERROR;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
struct acpi_power_backend {
	bool GetState(void* handle, bool* _on)
	{
		ACPI_OBJECT object;
		ACPI_BUFFER buffer = { sizeof(object), &object };
		if (AcpiEvaluateObjectTyped((ACPI_HANDLE)handle, (char*)"_STA", NULL,
				&buffer, ACPI_TYPE_INTEGER) != AE_OK) {
			return false;
		}
		*_on = (object.Integer.Value & 1) != 0;
		return true;
	}

	bool SetState(void* handle, bool on)
	{
		ACPI_STATUS status = AcpiEvaluateObject((ACPI_HANDLE)handle,
			(char*)(on ? "_ON" : "_OFF"), NULL, NULL);
		dprintf("acpi: power resource %.4s %s: %s\n",
			AcpiUtGetNodeName(handle), on ? "on" : "off",
			AcpiFormatException(status));
		return status == AE_OK;
	}
};


struct wake_device {
	ACPI_HANDLE	handle;
	ACPI_HANDLE	gpe_device;
	uint32		gpe;
	void*		resources[8];
		// Linux keeps a list; devices name one or two
	int32		resource_count;
	bool		gpe_enabled;
		// only for S0
};


static const int32 kMaxWakeDevices = 16;

// Everything below, the roots of PCI and the devices in D3hot too: the thread of
// a sleep uses it, and whoever asks what can wake the computer. The methods of
// the firmware run with it; nothing they call comes back here.
static mutex sPowerLock = MUTEX_INITIALIZER("acpi power");

static acpi_power_backend sPowerBackend;
static R5WakePower<acpi_power_backend> sWakePower(sPowerBackend);
static wake_device sWakeDevices[kMaxWakeDevices];
static int32 sWakeDeviceCount;
static r5_power_resource* sPowerResources;


static ACPI_STATUS
count_power_resource(ACPI_HANDLE /*handle*/, UINT32 /*level*/, void* _count,
	void** /*returnValue*/)
{
	(*(int32*)_count)++;
	return AE_OK;
}


static ACPI_STATUS
add_power_resource(ACPI_HANDLE handle, UINT32 /*level*/, void* /*context*/,
	void** /*returnValue*/)
{
	ACPI_OBJECT object;
	ACPI_BUFFER buffer = { sizeof(object), &object };
	if (AcpiEvaluateObject(handle, NULL, NULL, &buffer) == AE_OK
		&& object.Type == ACPI_TYPE_POWER) {
		sWakePower.Add(handle, object.PowerResource.ResourceOrder,
			object.PowerResource.SystemLevel);
	}
	return AE_OK;
}


/*!	Finds the power resources again at every sleep: a table that is loaded
	later can have brought some.
*/
static void
find_power_resources()
{
	free(sPowerResources);
	int32 count = 0;
	AcpiWalkNamespace(ACPI_TYPE_POWER, ACPI_ROOT_OBJECT, ACPI_UINT32_MAX,
		&count_power_resource, NULL, &count, NULL);
	sPowerResources = (r5_power_resource*)malloc(
		count * sizeof(r5_power_resource));
	sWakePower.SetTo(sPowerResources, sPowerResources != NULL ? count : 0);
	AcpiWalkNamespace(ACPI_TYPE_POWER, ACPI_ROOT_OBJECT, ACPI_UINT32_MAX,
		&add_power_resource, NULL, NULL, NULL);
	sWakePower.NoteStates();
}


/*!	Reads _PRW: the GPE, the deepest sleep state it can wake from, and the
	power resources that have to be on for that. Changes nothing here.
*/
static bool
read_wake_device(ACPI_HANDLE handle, uint8 state, wake_device& device)
{
	ACPI_BUFFER buffer = { ACPI_ALLOCATE_BUFFER, NULL };
	if (AcpiEvaluateObjectTyped(handle, (char*)"_PRW", NULL, &buffer,
			ACPI_TYPE_PACKAGE) != AE_OK) {
		return false;
	}

	memset(&device, 0, sizeof(device));
	device.handle = handle;
	ACPI_OBJECT* prw = (ACPI_OBJECT*)buffer.Pointer;
	bool valid = prw->Package.Count >= 2
		&& prw->Package.Elements[1].Type == ACPI_TYPE_INTEGER
		&& prw->Package.Elements[1].Integer.Value >= state
		&& prw->Package.Count - 2 <= B_COUNT_OF(device.resources);
	if (valid) {
		ACPI_OBJECT* gpe = &prw->Package.Elements[0];
		if (gpe->Type == ACPI_TYPE_INTEGER) {
			device.gpe = gpe->Integer.Value;
		} else if (gpe->Type == ACPI_TYPE_PACKAGE && gpe->Package.Count == 2
			&& gpe->Package.Elements[0].Type == ACPI_TYPE_LOCAL_REFERENCE
			&& gpe->Package.Elements[1].Type == ACPI_TYPE_INTEGER) {
			device.gpe_device = gpe->Package.Elements[0].Reference.Handle;
			device.gpe = gpe->Package.Elements[1].Integer.Value;
		} else
			valid = false;
	}
	for (uint32 i = 2; valid && i < prw->Package.Count; i++) {
		if (prw->Package.Elements[i].Type == ACPI_TYPE_LOCAL_REFERENCE) {
			device.resources[device.resource_count++]
				= prw->Package.Elements[i].Reference.Handle;
		} else
			valid = false;
	}
	AcpiOsFree(buffer.Pointer);
	return valid;
}


/*!	After find_power_resources(): also whether its power can stay on. */
static bool
get_wake_device(ACPI_HANDLE handle, uint8 state, wake_device& device)
{
	return read_wake_device(handle, state, device)
		&& sWakePower.CanWakeFrom(device.resources, device.resource_count,
			state);
}


/*!	_DSW(enable, target state, device state) or, older, _PSW(enable). A device
	needs neither.
*/
static bool
set_device_wake(ACPI_HANDLE handle, bool enable, uint8 state)
{
	ACPI_OBJECT arguments[3];
	arguments[0].Type = ACPI_TYPE_INTEGER;
	arguments[0].Integer.Value = enable ? 1 : 0;
	arguments[1].Type = ACPI_TYPE_INTEGER;
	arguments[1].Integer.Value = enable ? state : 0;
	arguments[2].Type = ACPI_TYPE_INTEGER;
	arguments[2].Integer.Value = enable ? 3 : 0;
		// D3: the device's state while sleeping
	ACPI_OBJECT_LIST list = { 3, arguments };
	ACPI_STATUS status = AcpiEvaluateObject(handle, (char*)"_DSW", &list,
		NULL);
	if (status == AE_NOT_FOUND) {
		list.Count = 1;
		status = AcpiEvaluateObject(handle, (char*)"_PSW", &list, NULL);
	}
	return status == AE_OK || status == AE_NOT_FOUND;
}


static void
log_wake_device(const wake_device& device, uint8 state, const char* what)
{
	char path[128];
	ACPI_BUFFER pathBuffer = { sizeof(path), path };
	if (AcpiGetName(device.handle, ACPI_FULL_PATHNAME, &pathBuffer) != AE_OK)
		strlcpy(path, "?", sizeof(path));
	dprintf("acpi: %s wakes from S%u: %s (GPE %#" B_PRIx32 ", %" B_PRId32
		" power resources)\n", path, state, what, device.gpe,
		device.resource_count);
}


/*!	While the computer stays on (S0ix), the GPE of a wake device has to come
	through like any other. Most are on already, with a method of the firmware;
	one without a method becomes a notification for the device.
*/
static bool
enable_wake_gpe(const wake_device& device)
{
	ACPI_STATUS status = AcpiEnableGpe(device.gpe_device, device.gpe);
	if (status == AE_NO_HANDLER) {
		AcpiSetupGpeForWake(device.handle, device.gpe_device, device.gpe);
		status = AcpiEnableGpe(device.gpe_device, device.gpe);
	}
	return status == AE_OK;
}


/*!	The firmware lists devices that this computer does not have, too. Without
	_STA a device is there.
*/
static bool
is_device_present(ACPI_HANDLE handle)
{
	ACPI_OBJECT object;
	ACPI_BUFFER buffer = { sizeof(object), &object };
	ACPI_STATUS status = AcpiEvaluateObjectTyped(handle, (char*)"_STA", NULL,
		&buffer, ACPI_TYPE_INTEGER);
	if (status == AE_NOT_FOUND)
		return true;
	return status == AE_OK
		&& (object.Integer.Value & ACPI_STA_DEVICE_PRESENT) != 0;
}


//	#pragma mark - the power of PCI devices in S0ix


static bool
get_integer(ACPI_HANDLE handle, const char* name, uint64* _value)
{
	ACPI_OBJECT object;
	ACPI_BUFFER buffer = { sizeof(object), &object };
	if (AcpiEvaluateObjectTyped(handle, (char*)name, NULL, &buffer,
			ACPI_TYPE_INTEGER) != AE_OK) {
		return false;
	}
	*_value = object.Integer.Value;
	return true;
}


struct pci_roots {
	ACPI_HANDLE	handles[8];
	int32		count;
};


static ACPI_STATUS
add_pci_root(ACPI_HANDLE handle, UINT32 /*level*/, void* _roots,
	void** /*returnValue*/)
{
	pci_roots* roots = (pci_roots*)_roots;
	for (int32 i = 0; i < roots->count; i++) {
		if (roots->handles[i] == handle)
			return AE_OK;
	}
	if (roots->count < (int32)B_COUNT_OF(roots->handles))
		roots->handles[roots->count++] = handle;
	return AE_OK;
}


static const pci_roots&
get_pci_roots()
{
	// (AcpiGetDevices() looks at _CID, too)
	static pci_roots sRoots;
	if (sRoots.count == 0) {
		AcpiGetDevices((char*)"PNP0A03", &add_pci_root, &sRoots, NULL);
		AcpiGetDevices((char*)"PNP0A08", &add_pci_root, &sRoots, NULL);
	}
	return sRoots;
}


/*!	Looks for the function below \a parent, whose devices are on \a parentBus.
	The bridges on the way have to be on.
*/
static ACPI_HANDLE
find_pci_device_below(ACPI_HANDLE parent, uint8 parentBus, uint8 bus,
	uint8 device, uint8 function, int32 depth = 0)
{
	ACPI_HANDLE child = NULL;
	while (AcpiGetNextObject(ACPI_TYPE_DEVICE, parent, child, &child)
			== AE_OK) {
		uint64 address;
		if (!get_integer(child, "_ADR", &address))
			continue;
		const uint32 childDevice = address >> 16;
		const uint32 childFunction = address & 0xffff;
		if (childDevice > 31 || childFunction > 7)
			continue;
		if (parentBus == bus) {
			if (childDevice == device && childFunction == function)
				return child;
			continue;
		}

		ACPI_PCI_ID id = { 0, parentBus, (UINT16)childDevice,
			(UINT16)childFunction };
		UINT64 type;
		UINT64 buses;
		if (depth >= 8
			|| AcpiOsReadPciConfiguration(&id, PCI_header_type, &type, 8)
				!= AE_OK
			|| type == 0xff || (type & PCI_header_type_mask)
				!= PCI_header_type_PCI_to_PCI_bridge
			|| AcpiOsReadPciConfiguration(&id, PCI_primary_bus, &buses, 32)
				!= AE_OK) {
			continue;
		}
		const uint8 first = buses >> 8;
		const uint8 last = buses >> 16;
		if (first <= parentBus || bus < first || bus > last)
			continue;
		return find_pci_device_below(child, first, bus, device, function,
			depth + 1);
	}
	return NULL;
}


static ACPI_HANDLE
find_pci_device(uint8 bus, uint8 device, uint8 function)
{
	const pci_roots& roots = get_pci_roots();
	for (int32 i = 0; i < roots.count; i++) {
		uint64 rootBus;
		if (!get_integer(roots.handles[i], "_BBN", &rootBus))
			rootBus = 0;
		ACPI_HANDLE handle = find_pci_device_below(roots.handles[i], rootBus,
			bus, device, function);
		if (handle != NULL)
			return handle;
	}
	return NULL;
}


/*!	The power resources in _PR0 or _PR3. False when there are more than fit, or
	something else is in it.
*/
static bool
get_power_list(ACPI_HANDLE handle, const char* name, void* (&list)[8],
	int32& count)
{
	count = 0;
	ACPI_BUFFER buffer = { ACPI_ALLOCATE_BUFFER, NULL };
	if (AcpiEvaluateObjectTyped(handle, (char*)name, NULL, &buffer,
			ACPI_TYPE_PACKAGE) != AE_OK) {
		return true;
	}
	const ACPI_OBJECT* package = (ACPI_OBJECT*)buffer.Pointer;
	bool valid = package->Package.Count <= B_COUNT_OF(list);
	for (uint32 i = 0; valid && i < package->Package.Count; i++) {
		const ACPI_OBJECT& element = package->Package.Elements[i];
		valid = element.Type == ACPI_TYPE_LOCAL_REFERENCE;
		if (valid)
			list[count++] = element.Reference.Handle;
	}
	AcpiOsFree(buffer.Pointer);
	return valid;
}


struct power_users {
	void*	resource;
	int32	count;
};


static ACPI_STATUS
count_power_user(ACPI_HANDLE handle, UINT32 /*level*/, void* _users,
	void** /*returnValue*/)
{
	power_users* users = (power_users*)_users;
	void* list[8];
	int32 count;
	const bool valid = get_power_list(handle, "_PR0", list, count);
	for (int32 i = 0; i < count; i++) {
		if (list[i] == users->resource && is_device_present(handle)) {
			users->count++;
			break;
		}
	}
	if (!valid) {
		// Not known what else it needs: then nothing is switched off.
		users->count += 1000;
	}
	return AE_OK;
}


struct acpi_device_power_backend : acpi_power_backend {
	int32 CountUsers(void* resource)
	{
		power_users users = { resource, 0 };
		AcpiWalkNamespace(ACPI_TYPE_DEVICE, ACPI_ROOT_OBJECT, ACPI_UINT32_MAX,
			&count_power_user, NULL, &users, NULL);
		return users.count;
	}

	bool Call(void* device, bool on)
	{
		ACPI_STATUS status = AcpiEvaluateObject((ACPI_HANDLE)device,
			(char*)(on ? "_PS0" : "_PS3"), NULL, NULL);
		return status == AE_OK || status == AE_NOT_FOUND;
	}
};


struct sleeping_device {
	ACPI_HANDLE					handle;
	uint8						bus;
	uint8						device;
	uint8						function;
	uint32						wake_sources;
	void						(*woken)(uint32 wakeSources);
	bool						hears;
		// device_woke() is installed
	bool						by_method;
		// the message about a wake is the firmware's own
	r5_device_resources_list	resources;
};

static acpi_device_power_backend sDevicePowerBackend;
static R5DevicePower<acpi_device_power_backend> sDevicePower(
	sDevicePowerBackend);
static sleeping_device sSleepingDevices[48];
	// Without a handle the place is free. An entry never moves: device_woke()
	// has its address.


/*!	Whether the firmware has a method for the GPE that wakes the device: _Lxx or
	_Exx. Without one, ACPICA itself sends the message about a wake, for every
	signal on that GPE, whoever sent it (enable_wake_gpe()).
*/
static bool
has_wake_method(ACPI_HANDLE handle)
{
	wake_device wake;
	if (!read_wake_device(handle, ACPI_POWER_STATE_ON, wake)
		|| wake.gpe > 0xff) {
		return false;
	}
	const char* const kNames[] = { "_L%02" B_PRIX32, "_E%02" B_PRIX32 };
	ACPI_HANDLE block = wake.gpe_device;
	if (block == NULL && AcpiGetHandle(NULL, "\\_GPE", &block) != AE_OK)
		return false;
	for (uint32 i = 0; i < B_COUNT_OF(kNames); i++) {
		char name[8];
		snprintf(name, sizeof(name), kNames[i], wake.gpe);
		ACPI_HANDLE method;
		if (AcpiGetHandle(block, name, &method) == AE_OK)
			return true;
	}
	return false;
}


/*!	A message that this device woke. Without a method of the firmware it is only
	a reason to look at the device: no source is passed on. In a thread of ACPI,
	and without sPowerLock: AcpiRemoveNotifyHandler() does not wait for a call
	that is on its way, so the entry can be free by now.
*/
static void
device_woke(ACPI_HANDLE handle, UINT32 value, void* _entry)
{
	const sleeping_device* entry = (const sleeping_device*)_entry;
	if (value != ACPI_NOTIFY_DEVICE_WAKE || entry->handle != handle)
		return;
	void (*woken)(uint32) = entry->woken;
	const uint32 sources = entry->wake_sources;
	if (woken != NULL && sources != 0)
		woken(entry->by_method ? sources : 0);
}


/*!	A PCI device that may wake the computer in this sleep: R5_WAKE_*, or 0. */
static uint32
pci_wake_source_of(ACPI_HANDLE handle)
{
	for (uint32 i = 0; i < B_COUNT_OF(sSleepingDevices); i++) {
		if (sSleepingDevices[i].handle == handle)
			return sSleepingDevices[i].wake_sources;
	}
	return 0;
}


/*!	Whether the properties of the device (_DSD) say StorageD3Enable. Microsoft:
	"Power management for storage hardware devices".
*/
static bool
has_storage_d3(ACPI_HANDLE handle)
{
	static const uint8 kProperties[16] = {
		// 5025030f-842f-4ab4-a561-99a5189762d0
		0x0f, 0x03, 0x25, 0x50, 0x2f, 0x84, 0xb4, 0x4a,
		0xa5, 0x61, 0x99, 0xa5, 0x18, 0x97, 0x62, 0xd0
	};
	ACPI_BUFFER buffer = { ACPI_ALLOCATE_BUFFER, NULL };
	if (AcpiEvaluateObjectTyped(handle, (char*)"_DSD", NULL, &buffer,
			ACPI_TYPE_PACKAGE) != AE_OK) {
		return false;
	}
	bool found = false;
	const ACPI_OBJECT* data = (ACPI_OBJECT*)buffer.Pointer;
	for (uint32 i = 0; i + 1 < data->Package.Count; i += 2) {
		const ACPI_OBJECT& id = data->Package.Elements[i];
		const ACPI_OBJECT& list = data->Package.Elements[i + 1];
		if (id.Type != ACPI_TYPE_BUFFER
			|| id.Buffer.Length != sizeof(kProperties)
			|| memcmp(id.Buffer.Pointer, kProperties, sizeof(kProperties)) != 0
			|| list.Type != ACPI_TYPE_PACKAGE) {
			continue;
		}
		for (uint32 j = 0; j < list.Package.Count; j++) {
			const ACPI_OBJECT& property = list.Package.Elements[j];
			if (property.Type == ACPI_TYPE_PACKAGE
				&& property.Package.Count == 2
				&& property.Package.Elements[0].Type == ACPI_TYPE_STRING
				&& strcmp(property.Package.Elements[0].String.Pointer,
					"StorageD3Enable") == 0
				&& property.Package.Elements[1].Type == ACPI_TYPE_INTEGER
				&& property.Package.Elements[1].Integer.Value == 1) {
				found = true;
			}
		}
	}
	AcpiOsFree(buffer.Pointer);
	return found;
}


/*!	Whether the function can signal a wake (PME) from D3hot: PCI Power
	Management 1.2, 3.2.3.
*/
static bool
signals_from_d3hot(uint8 bus, uint8 device, uint8 function)
{
	const uint16 kPMEFromD3 = 0x4000;
	ACPI_PCI_ID id = { 0, bus, device, function };
	UINT64 value;
	if (AcpiOsReadPciConfiguration(&id, PCI_status, &value, 16) != AE_OK
		|| (value & PCI_status_capabilities) == 0
		|| AcpiOsReadPciConfiguration(&id, PCI_capabilities_ptr, &value, 8)
			!= AE_OK) {
		return false;
	}
	uint8 offset = value & ~3;
	for (int32 i = 0; offset != 0 && i < 48; i++) {
		if (AcpiOsReadPciConfiguration(&id, offset, &value, 16) != AE_OK)
			return false;
		if ((value & 0xff) == PCI_cap_id_pm) {
			return AcpiOsReadPciConfiguration(&id, offset + PCI_pm_ctrl,
					&value, 16) == AE_OK
				&& value != 0xffff && (value & kPMEFromD3) != 0;
		}
		offset = (value >> 8) & ~3;
	}
	return false;
}


/*!	Whether the firmware has an event for a wake of the device from D3hot while
	the computer stays on. Leaves the list of a sleep alone.
*/
static bool
can_wake_from_d3hot(ACPI_HANDLE handle)
{
	wake_device wake;
	uint64 deepest;
	if (!read_wake_device(handle, ACPI_POWER_STATE_ON, wake)
		|| (get_integer(handle, "_S0W", &deepest) && deepest < 3)) {
		return false;
	}
	for (int32 i = 0; i < wake.resource_count; i++) {
		ACPI_OBJECT object;
		ACPI_BUFFER buffer = { sizeof(object), &object };
		if (AcpiEvaluateObject((ACPI_HANDLE)wake.resources[i], NULL, NULL,
				&buffer) != AE_OK
			|| object.Type != ACPI_TYPE_POWER) {
			return false;
		}
	}
	return true;
}


uint32
get_pci_power_flags(uint8 bus, uint8 device, uint8 function, uint32 asked)
{
	MutexLocker _(sPowerLock);
	ACPI_HANDLE handle = find_pci_device(bus, device, function);
	if (handle == NULL)
		return 0;
	uint32 flags = R5_ACPI_PCI_FOUND;
	if ((asked & R5_ACPI_PCI_STORAGE_D3) != 0 && has_storage_d3(handle))
		flags |= R5_ACPI_PCI_STORAGE_D3;
	if ((asked & R5_ACPI_PCI_CAN_WAKE) != 0
		&& signals_from_d3hot(bus, device, function)
		&& can_wake_from_d3hot(handle)) {
		flags |= R5_ACPI_PCI_CAN_WAKE;
	}
	return flags;
}


/*!	\a entry is not in use any more. */
static void
forget_sleeping_device(sleeping_device& entry)
{
	if (entry.hears) {
		AcpiRemoveNotifyHandler(entry.handle, ACPI_DEVICE_NOTIFY,
			&device_woke);
	}
	entry.hears = false;
	entry.wake_sources = 0;
	entry.handle = NULL;
}


status_t
set_pci_device_power(uint8 bus, uint8 device, uint8 function, bool on,
	uint32 wakeSources, void (*woken)(uint32 wakeSources))
{
	MutexLocker _(sPowerLock);
	int32 index = -1;
	int32 unused = -1;
	for (int32 i = B_COUNT_OF(sSleepingDevices) - 1; i >= 0; i--) {
		const sleeping_device& other = sSleepingDevices[i];
		if (other.handle == NULL)
			unused = i;
		else if (other.bus == bus && other.device == device
			&& other.function == function) {
			index = i;
		}
	}

	if (on) {
		if (index < 0)
			return B_ENTRY_NOT_FOUND;
		sleeping_device& entry = sSleepingDevices[index];
		const ACPI_HANDLE handle = entry.handle;
		forget_sleeping_device(entry);
		return sDevicePower.Up(handle, entry.resources) ? B_OK : B_ERROR;
	}

	if (index >= 0)
		return B_BUSY;
	if (unused < 0)
		return B_NO_MEMORY;
	ACPI_HANDLE handle = find_pci_device(bus, device, function);
	if (handle == NULL)
		return B_ENTRY_NOT_FOUND;

	sleeping_device& entry = sSleepingDevices[unused];
	memset(&entry, 0, sizeof(entry));
	entry.handle = handle;
	entry.bus = bus;
	entry.device = device;
	entry.function = function;
	if (!get_power_list(handle, "_PR0", entry.resources.d0,
			entry.resources.d0_count)
		|| !get_power_list(handle, "_PR3", entry.resources.d3,
			entry.resources.d3_count)) {
		// Not known what it needs: only _PS3, nothing is switched off.
		entry.resources.d0_count = 0;
		entry.resources.d3_count = 0;
	}
	if (wakeSources != 0) {
		// The GPE is armed in any case: its interrupt alone makes the PCI bus
		// manager look at the device.
		entry.wake_sources = wakeSources;
		entry.woken = woken;
		entry.by_method = has_wake_method(handle);
		const ACPI_STATUS status = AcpiInstallNotifyHandler(handle,
			ACPI_DEVICE_NOTIFY, &device_woke, &entry);
		entry.hears = status == AE_OK;
		if (!entry.hears) {
			dprintf("acpi: PCI %u:%u.%u: the firmware's messages about its "
				"wake are not heard: %s\n", bus, device, function,
				AcpiFormatException(status));
		}
	}
	if (!sDevicePower.Down(handle, entry.resources)) {
		forget_sleeping_device(entry);
		return B_ERROR;
	}
	return B_OK;
}


/*!	Which R5_WAKE_* the device is, or 0. The lid and the buttons are what Linux
	lets wake the system by default. A keyboard and a mouse on PS/2 only count
	in S3: in S0ix they have their own interrupts.
*/
static uint32
wake_source_of(ACPI_HANDLE handle, uint8 state)
{
	if (state == ACPI_POWER_STATE_ON && pci_wake_source_of(handle) != 0)
		return pci_wake_source_of(handle);
	ACPI_DEVICE_INFO* info;
	if (AcpiGetObjectInfo(handle, &info) != AE_OK)
		return 0;
	const uint32 input = R5_WAKE_KEYBOARD | R5_WAKE_POINTER;
	uint32 source = 0;
	if ((info->Valid & ACPI_VALID_HID) != 0)
		source = r5_wake_source_for_id(info->HardwareId.String);
	if (source == 0 && (info->Valid & ACPI_VALID_CID) != 0) {
		for (uint32 i = 0; source == 0 && i < info->CompatibleIdList.Count;
				i++) {
			source = r5_wake_source_for_id(info->CompatibleIdList.Ids[i].String)
				& input;
		}
	}
	AcpiOsFree(info);
	if ((source & input) != 0
		&& (state == ACPI_POWER_STATE_ON || !is_device_present(handle))) {
		return 0;
	}
	return source;
}


struct wake_request {
	uint8	state;
	uint32	sources;
		// enable_wake_device(): what may wake the computer.
		// add_wake_source(): what can.
};


static ACPI_STATUS
add_wake_source(ACPI_HANDLE handle, UINT32 /*level*/, void* _request,
	void** /*returnValue*/)
{
	wake_request* request = (wake_request*)_request;
	uint32 source = wake_source_of(handle, request->state);
	wake_device device;
	if (source != 0 && get_wake_device(handle, request->state, device))
		request->sources |= source;
	return AE_OK;
}


static ACPI_STATUS
enable_wake_device(ACPI_HANDLE handle, UINT32 /*level*/, void* _request,
	void** /*returnValue*/)
{
	const wake_request* request = (wake_request*)_request;
	uint8 state = request->state;
	uint32 source = wake_source_of(handle, state);
	if (source == 0 || sWakeDeviceCount == kMaxWakeDevices)
		return AE_OK;

	wake_device& device = sWakeDevices[sWakeDeviceCount];
	if (!get_wake_device(handle, state, device))
		return AE_OK;
	if ((source & request->sources) == 0) {
		// The firmware can have it on by itself. Linux says no to every
		// device when it finds it.
		log_wake_device(device, state, set_device_wake(handle, false, state)
			? "turned off" : "turned off, but _DSW failed");
		return AE_OK;
	}
	// Not AcpiSetupGpeForWake(): that turns a GPE with a method off for good
	// while the computer is on, and refuses one without at the second sleep.
	if (AcpiMarkGpeForWake(device.gpe_device, device.gpe) != AE_OK)
		return AE_OK;

	// Its power first, then the device, then its GPE.
	if (!sWakePower.TurnOn(device.resources, device.resource_count)) {
		log_wake_device(device, state, "no, its power does not come on");
		return AE_OK;
	}
	if (!set_device_wake(handle, true, state)) {
		sWakePower.TurnOff(device.resources, device.resource_count);
		log_wake_device(device, state, "no, _DSW failed");
		return AE_OK;
	}
	if (state == ACPI_POWER_STATE_ON)
		device.gpe_enabled = enable_wake_gpe(device);
	else
		AcpiSetGpeWakeMask(device.gpe_device, device.gpe, ACPI_GPE_ENABLE);
	log_wake_device(device, state, state == ACPI_POWER_STATE_ON
		&& !device.gpe_enabled ? "no, its GPE does not come on" : "armed");
	sWakeDeviceCount++;
	return AE_OK;
}


uint32
get_wake_sources(uint8 state)
{
	MutexLocker _(sPowerLock);
	find_power_resources();
	wake_request request = { state, 0 };
	AcpiWalkNamespace(ACPI_TYPE_DEVICE, ACPI_ROOT_OBJECT, ACPI_UINT32_MAX,
		&add_wake_source, NULL, &request, NULL);
	return request.sources;
}


int32
enable_wake_devices(uint8 state, bool enable, uint32 sources)
{
	MutexLocker _(sPowerLock);
	if (enable) {
		wake_request request = { state, sources };
		sWakeDeviceCount = 0;
		find_power_resources();
		AcpiWalkNamespace(ACPI_TYPE_DEVICE, ACPI_ROOT_OBJECT, ACPI_UINT32_MAX,
			&enable_wake_device, NULL, &request, NULL);
		return sWakeDeviceCount;
	}

	int32 count = sWakeDeviceCount;
	for (int32 i = 0; i < count; i++) {
		const wake_device& device = sWakeDevices[i];
		if (state != ACPI_POWER_STATE_ON) {
			AcpiSetGpeWakeMask(device.gpe_device, device.gpe,
				ACPI_GPE_DISABLE);
		} else if (device.gpe_enabled)
			AcpiDisableGpe(device.gpe_device, device.gpe);
		set_device_wake(device.handle, false, state);
		sWakePower.TurnOff(device.resources, device.resource_count);
		log_wake_device(device, state, "disarmed");
	}
	sWakeDeviceCount = 0;
	return count;
}


/*!	The firmware's wake method ran. Linux switches on what it left off, too
	(acpi_resume_power_resources()).
*/
static void
restore_power_resources()
{
	MutexLocker _(sPowerLock);
	int32 count = sWakePower.Restore();
	if (count > 0) {
		dprintf("acpi: %" B_PRId32 " power resources were off after the "
			"wake\n", count);
	}
}


status_t
leave_sleep_state(uint8 state, bool prepare)
{
	ACPI_STATUS status;

	TRACE("leave_sleep_state %d, prepare %d\n", state, prepare);

	if (prepare) {
		status = AcpiLeaveSleepStatePrep(state);
		// Interrupts come on after this. A GPE that woke the computer has to
		// wait for AcpiLeaveSleepState(), which enables them again.
		AcpiHwDisableAllGpes();
	} else {
		status = AcpiLeaveSleepState(state);
		restore_power_resources();
		AcpiSetFirmwareWakingVector(0, 0);
			// the next start of this computer is not a wake
	}

	return status == AE_OK ? B_OK : B_ERROR;
}
// SPDX-SnippetEnd


status_t
reboot(void)
{
	ACPI_STATUS status;

	TRACE("reboot\n");

	status = AcpiReset();
	if (status == AE_NOT_EXIST)
		return B_UNSUPPORTED;

	if (status != AE_OK) {
		ERROR("Reset failed, status = %d\n", status);
		return B_ERROR;
	}

	snooze(1000000);
	ERROR("Reset failed, timeout\n");
	return B_ERROR;
}


status_t
get_table(const char* signature, uint32 instance, void** tableHeader)
{
	return AcpiGetTable((char*)signature, instance,
		(ACPI_TABLE_HEADER**)tableHeader) == AE_OK ? B_OK : B_ERROR;
}


status_t
read_bit_register(uint32 regid, uint32 *val)
{
	return AcpiReadBitRegister(regid, (UINT32 *)val);
}


status_t
write_bit_register(uint32 regid, uint32 val)
{
	return AcpiWriteBitRegister(regid, val);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
struct acpi_module_info gACPIModule = {
	{
		B_ACPI_MODULE_NAME,
		B_KEEP_LOADED,
		acpi_std_ops
	},

	get_handle,
	get_name,
	acquire_global_lock,
	release_global_lock,
	install_notify_handler,
	remove_notify_handler,
	update_all_gpes,
	enable_gpe,
	disable_gpe,
	clear_gpe,
	set_gpe,
	finish_gpe,
	install_gpe_handler,
	remove_gpe_handler,
	install_address_space_handler,
	remove_address_space_handler,
	enable_fixed_event,
	disable_fixed_event,
	fixed_event_status,
	reset_fixed_event,
	install_fixed_event_handler,
	remove_fixed_event_handler,
	get_next_entry,
	get_next_object,
	walk_namespace,
	get_device,
	get_device_info,
	get_object_type,
	get_object,
	get_object_typed,
	ns_handle_to_pathname,
	evaluate_object,
	evaluate_method,
	get_irq_routing_table,
	get_current_resources,
	get_possible_resources,
	set_current_resources,
	walk_resources,
	prepare_sleep_state,
	enter_sleep_state,
	reboot,
	get_table,
	read_bit_register,
	write_bit_register,
	leave_sleep_state,
	enable_wake_devices,
	get_wake_sources,
	get_pci_power_flags,
	set_pci_device_power
};
// SPDX-SnippetEnd
