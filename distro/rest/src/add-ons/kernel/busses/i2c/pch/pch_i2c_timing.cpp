/*
 * Copyright 2026, R5 Operating System Contributors.
 * Distributed under the terms of the MIT License.
 * SPDX-License-Identifier: MIT
 */


//!	Bus speed and SCL counts of a DesignWare I2C controller.


#include "pch_i2c_r5.h"

#include <stdlib.h>
#include <string.h>

#include <AutoDeleter.h>

extern "C" {
#	include "acpi.h"
}


static const uint32 kStandardSpeed = 100000;
static const uint32 kFastSpeed = 400000;
static const uint32 kFastPlusSpeed = 1000000;
static const uint32 kHighSpeed = 3400000;

// Speeds a bus can run at, fastest first. An ACPI speed is rounded down to
// one of them.
static const uint32 kBusSpeeds[] = {
	kHighSpeed,
	kFastPlusSpeed,
	kFastSpeed,
	kStandardSpeed,
};

// SCL high and low times in ns that the I2C specification requires.
struct scl_times {
	uint32	highNs;
	uint32	lowNs;
};

static const scl_times kStandardTimes = { 4000, 4700 };
static const scl_times kFastTimes = { 600, 1300 };
static const scl_times kFastPlusTimes = { 260, 500 };
// High speed on a bus of 100 pF.
static const scl_times kHighSpeedTimes = { 60, 160 };

// The count written is the cycle count less what the controller adds.
static const uint32 kHighCountOverhead = 3;
static const uint32 kLowCountOverhead = 1;

// Devices whose firmware states a speed they do not work at.
struct forced_speed {
	const char*	id;
	uint32		speed;
};

static const forced_speed kForcedSpeeds[] = {
	{ "MSSL1680", kFastSpeed },
	{ "DLL0945", kStandardSpeed },
	{ "ELAN0678", kStandardSpeed },
	{ "ELAN06FA", kStandardSpeed },
	{ "ELAN1300", kStandardSpeed },
};

static const uint32 kNamespaceDepth = 32;
static const uint32 kMaxDeviceIDs = 8;

// _STA bits: present, functioning.
static const uint64 kStatusPresent = 1 << 0;
static const uint64 kStatusFunctioning = 1 << 3;


struct acpi_counts {
	bool	valid;
	uint32	high;
	uint32	low;
	uint32	hold;
};


struct bus_connection {
	bool	found;
	char	source[256];
	uint32	speed;
};


struct speed_search {
	acpi_handle	controller;
	uint32		lowest;
	uint32		forced;
	bool		found;
};


// #pragma mark - ACPI


static status_t
evaluate_integer(acpi_handle handle, const char* name, uint64* value)
{
	acpi_object_type object;
	acpi_data buffer;
	buffer.pointer = &object;
	buffer.length = sizeof(object);
	if (gACPI->evaluate_method(handle, name, NULL, &buffer) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (object.object_type != ACPI_TYPE_INTEGER)
		return B_BAD_TYPE;
	*value = object.integer.integer;
	return B_OK;
}


/*!	Reads one of the SSCN, FMCN, FPCN and HSCN methods: a package of the
	high count, the low count and the SDA hold. Anything else is ignored.
*/
static acpi_counts
read_counts(acpi_handle handle, const char* method)
{
	acpi_counts counts = {};
	if (handle == NULL)
		return counts;

	acpi_data buffer;
	buffer.pointer = NULL;
	buffer.length = ACPI_ALLOCATE_BUFFER;
	if (gACPI->evaluate_method(handle, method, NULL, &buffer) != B_OK)
		return counts;
	MemoryDeleter deleter(buffer.pointer);

	const acpi_object_type* object = (const acpi_object_type*)buffer.pointer;
	if (object == NULL || object->object_type != ACPI_TYPE_PACKAGE
		|| object->package.count != 3) {
		PCH_I2C_LOG("%s is not a package of three values, ignored\n",
			method);
		return counts;
	}

	const acpi_object_type* values = object->package.objects;
	for (uint32 i = 0; i < 3; i++) {
		if (values[i].object_type != ACPI_TYPE_INTEGER) {
			PCH_I2C_LOG("%s value %" B_PRIu32 " is not an integer, ignored\n",
				method, i);
			return counts;
		}
	}

	counts.valid = true;
	counts.high = values[0].integer.integer;
	counts.low = values[1].integer.integer;
	counts.hold = values[2].integer.integer;
	return counts;
}


static acpi_status
find_bus_connection(ACPI_RESOURCE* resource, void* context)
{
	bus_connection* connection = (bus_connection*)context;
	if (connection->found || resource->Type != ACPI_RESOURCE_TYPE_SERIAL_BUS
		|| resource->Data.CommonSerialBus.Type
			!= ACPI_RESOURCE_SERIAL_TYPE_I2C) {
		return AE_OK;
	}

	const ACPI_RESOURCE_I2C_SERIALBUS& bus = resource->Data.I2cSerialBus;
	if (bus.ResourceSource.StringPtr == NULL)
		return AE_OK;

	strlcpy(connection->source, bus.ResourceSource.StringPtr,
		sizeof(connection->source));
	connection->speed = bus.ConnectionSpeed;
	connection->found = true;
	return AE_OK;
}


static bool
has_device_id(acpi_handle device, const char* id)
{
	acpi_data buffer;
	buffer.pointer = NULL;
	buffer.length = ACPI_ALLOCATE_BUFFER;
	if (gACPI->ns_handle_to_pathname(device, &buffer) != B_OK)
		return false;
	MemoryDeleter pathDeleter(buffer.pointer);

	char* hid = NULL;
	char* cids[kMaxDeviceIDs] = {};
	if (gACPI->get_device_info((const char*)buffer.pointer, &hid, cids,
			kMaxDeviceIDs, NULL, NULL) != B_OK) {
		return false;
	}

	bool found = hid != NULL && strcmp(hid, id) == 0;
	free(hid);
	for (uint32 i = 0; i < kMaxDeviceIDs && cids[i] != NULL; i++) {
		if (strcmp(cids[i], id) == 0)
			found = true;
		free(cids[i]);
	}
	return found;
}


static acpi_status
check_device_speed(acpi_handle device, uint32 level, void* context,
	void** returnValue)
{
	speed_search* search = (speed_search*)context;

	uint64 status;
	if (evaluate_integer(device, "_STA", &status) == B_OK
		&& (status & (kStatusPresent | kStatusFunctioning)) == 0) {
		return AE_OK;
	}

	bus_connection connection = {};
	if (gACPI->walk_resources(device, (char*)"_CRS", find_bus_connection,
			&connection) != B_OK || !connection.found) {
		return AE_OK;
	}

	acpi_handle target;
	if (gACPI->get_handle(device, connection.source, &target) != B_OK
		|| target != search->controller) {
		return AE_OK;
	}

	if (!search->found || connection.speed < search->lowest)
		search->lowest = connection.speed;
	search->found = true;

	for (size_t i = 0; i < B_COUNT_OF(kForcedSpeeds); i++) {
		if (has_device_id(device, kForcedSpeeds[i].id))
			search->forced = kForcedSpeeds[i].speed;
	}

	return AE_OK;
}


/*!	Returns the bus speed in Hz that the devices on this controller ask for
	in ACPI, rounded down to a speed the controller knows, or 0.
*/
static uint32
acpi_bus_speed(acpi_handle controller)
{
	if (controller == NULL)
		return 0;

	acpi_handle root;
	if (gACPI->get_handle(NULL, "\\", &root) != B_OK)
		return 0;

	speed_search search = {};
	search.controller = controller;
	gACPI->walk_namespace(root, ACPI_TYPE_DEVICE, kNamespaceDepth,
		check_device_speed, NULL, &search, NULL);

	uint32 speed = 0;
	if (search.forced != 0) {
		if (!search.found || search.forced != search.lowest) {
			PCH_I2C_LOG("firmware asks for %" B_PRIu32 " Hz, a speed this "
				"device does not work at; using %" B_PRIu32 " Hz\n",
				search.lowest, search.forced);
		}
		speed = search.forced;
	} else if (search.found)
		speed = search.lowest;

	for (size_t i = 0; i < B_COUNT_OF(kBusSpeeds); i++) {
		if (speed >= kBusSpeeds[i])
			return kBusSpeeds[i];
	}
	return 0;
}


// #pragma mark - counts


//!	Cycles of the input clock in \a ns, rounded to the nearest.
static uint32
clock_cycles(uint32 clockKHz, uint32 ns)
{
	return ((uint64)clockKHz * ns + 500000) / 1000000;
}


static uint32
high_count(uint32 clockKHz, uint32 ns, uint32 fallNs)
{
	uint32 cycles = clock_cycles(clockKHz, ns + fallNs);
	return cycles > kHighCountOverhead ? cycles - kHighCountOverhead : 0;
}


static uint32
low_count(uint32 clockKHz, uint32 ns, uint32 fallNs)
{
	uint32 cycles = clock_cycles(clockKHz, ns + fallNs);
	return cycles > kLowCountOverhead ? cycles - kLowCountOverhead : 0;
}


/*!	Chooses the high and low count of one speed: from ACPI when it gives
	both, else from the input clock, else the ones already in the registers.
*/
static void
choose_counts(const pch_i2c_controller* controller, const acpi_counts& acpi,
	const scl_times& times, uint32 highRegister, uint32 lowRegister,
	uint32* high, uint32* low)
{
	uint32 clockKHz = controller->clock.clockHz / 1000;
	if (acpi.valid && acpi.high != 0 && acpi.low != 0) {
		*high = acpi.high;
		*low = acpi.low;
	} else if (clockKHz != 0) {
		*high = high_count(clockKHz, times.highNs,
			controller->clock.sdaFallNs);
		*low = low_count(clockKHz, times.lowNs, controller->clock.sclFallNs);
	} else {
		*high = pch_i2c_read(controller, highRegister);
		*low = pch_i2c_read(controller, lowRegister);
	}
}


/*!	Chooses the bus speed, the SCL counts, the SDA hold and the master
	configuration, then sets the controller up. It stays disabled until a
	transfer starts.
*/
void
pch_i2c_configure(pch_i2c_controller* controller)
{
	controller->version = pch_i2c_read(controller, PCH_IC_COMP_VERSION);

	uint32 parameters = pch_i2c_read(controller, PCH_IC_COMP_PARAM1);
	controller->rxDepth = PCH_IC_COMP_PARAM1_RX(parameters);
	controller->txDepth = PCH_IC_COMP_PARAM1_TX(parameters);

	// Firmware can turn on the bus clear feature; keep it.
	uint32 firmwareConfig = pch_i2c_read(controller, PCH_IC_CON);

	uint32 speed = acpi_bus_speed(controller->acpiHandle);
	if (speed == 0)
		speed = kFastSpeed;
	if (speed == kHighSpeed && PCH_IC_COMP_PARAM1_SPEED(parameters)
			!= PCH_IC_COMP_PARAM1_SPEED_HIGH) {
		PCH_I2C_LOG("no high speed in this controller, using %" B_PRIu32
			" Hz\n", kFastSpeed);
		speed = kFastSpeed;
	}
	controller->busSpeed = speed;

	acpi_handle handle = controller->acpiHandle;
	acpi_counts standard = read_counts(handle, "SSCN");
	acpi_counts fast = read_counts(handle, "FMCN");
	acpi_counts fastPlus = {};
	acpi_counts high = {};
	if (speed == kFastPlusSpeed)
		fastPlus = read_counts(handle, "FPCN");
	if (speed == kHighSpeed)
		high = read_counts(handle, "HSCN");

	choose_counts(controller, standard, kStandardTimes, PCH_IC_SS_SCL_HCNT,
		PCH_IC_SS_SCL_LCNT, &controller->ssHigh, &controller->ssLow);
	if (speed == kFastPlusSpeed) {
		choose_counts(controller, fastPlus, kFastPlusTimes,
			PCH_IC_FS_SCL_HCNT, PCH_IC_FS_SCL_LCNT, &controller->fsHigh,
			&controller->fsLow);
	} else {
		choose_counts(controller, fast, kFastTimes, PCH_IC_FS_SCL_HCNT,
			PCH_IC_FS_SCL_LCNT, &controller->fsHigh, &controller->fsLow);
	}

	controller->hsHigh = 0;
	controller->hsLow = 0;
	if (speed == kHighSpeed) {
		uint32 clockKHz = controller->clock.clockHz / 1000;
		if (high.valid && high.high != 0 && high.low != 0) {
			controller->hsHigh = high.high;
			controller->hsLow = high.low;
		} else if (clockKHz != 0) {
			controller->hsHigh = high_count(clockKHz,
				kHighSpeedTimes.highNs, controller->clock.sdaFallNs);
			controller->hsLow = low_count(clockKHz, kHighSpeedTimes.lowNs,
				controller->clock.sclFallNs);
		}

		// Without counts the controller would run high speed on whatever
		// the registers hold.
		if (controller->hsHigh == 0 || controller->hsLow == 0) {
			PCH_I2C_LOG("no high-speed counts, using %" B_PRIu32 " Hz\n",
				kFastSpeed);
			speed = kFastSpeed;
			controller->busSpeed = speed;
			controller->hsHigh = 0;
			controller->hsLow = 0;
		}
	}

	// The SDA hold comes from the method of the chosen speed, else from
	// the table, else it stays as the firmware set it.
	const acpi_counts* holdSource = &fast;
	if (speed == kStandardSpeed)
		holdSource = &standard;
	else if (speed == kFastPlusSpeed)
		holdSource = &fastPlus;
	else if (speed == kHighSpeed)
		holdSource = &high;

	controller->sdaHold = 0;
	if (controller->version >= PCH_IC_COMP_VERSION_MIN) {
		uint32 clockKHz = controller->clock.clockHz / 1000;
		if (holdSource->valid && holdSource->hold != 0)
			controller->sdaHold = holdSource->hold;
		else if (clockKHz != 0 && controller->clock.sdaHoldNs != 0) {
			controller->sdaHold = clock_cycles(clockKHz,
				controller->clock.sdaHoldNs);
		} else
			controller->sdaHold = pch_i2c_read(controller, PCH_IC_SDA_HOLD);

		// A device that pulls SDA low very quickly makes the controller
		// lose arbitration without an RX hold.
		if ((controller->sdaHold & PCH_IC_SDA_HOLD_RX_MASK) == 0)
			controller->sdaHold |= 1 << PCH_IC_SDA_HOLD_RX_SHIFT;
	}

	uint32 speedBits = PCH_IC_CON_SPEED_FAST;
	if (speed == kStandardSpeed)
		speedBits = PCH_IC_CON_SPEED_STD;
	else if (speed == kHighSpeed)
		speedBits = PCH_IC_CON_SPEED_HIGH;
	controller->masterConfig = PCH_IC_CON_MASTER | PCH_IC_CON_SLAVE_DISABLE
		| PCH_IC_CON_RESTART_EN | speedBits
		| (firmwareConfig & PCH_IC_CON_BUS_CLEAR);

	PCH_I2C_LOG("clock %" B_PRIu32 " kHz, bus %" B_PRIu32 " Hz, SS %" B_PRIu32
		"/%" B_PRIu32 ", FS %" B_PRIu32 "/%" B_PRIu32 ", HS %" B_PRIu32 "/%"
		B_PRIu32 ", hold 0x%08" B_PRIx32 ", IC_CON 0x%" B_PRIx32 ", FIFO %"
		B_PRIu32 "/%" B_PRIu32 ", version 0x%08" B_PRIx32 "\n",
		controller->clock.clockHz / 1000, speed, controller->ssHigh,
		controller->ssLow, controller->fsHigh, controller->fsLow,
		controller->hsHigh, controller->hsLow, controller->sdaHold,
		controller->masterConfig, controller->rxDepth, controller->txDepth,
		controller->version);

	pch_i2c_setup(controller);
}
