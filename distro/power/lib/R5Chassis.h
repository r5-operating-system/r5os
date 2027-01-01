/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 * The R5 Power Kit, libr5power.so: the chassis type, a plain C call
 * (docs/LIBR5.md, "Power Kit"). C code includes this header; C++ programs
 * also get it with <PowerRoster.h>.
 * A function that shipped does not change. New ones go at the end.
 */
#ifndef _R5_CHASSIS_H
#define _R5_CHASSIS_H


#include <SupportDefs.h>


// Added 15 Dec 2026: what kind of computer this is, as the firmware's
// SMBIOS System Enclosure names it (SMBIOS 3.x, 7.4.1). The numbers are
// SMBIOS's own; any other value the firmware reports is passed on.
enum chassis_type {
	B_CHASSIS_OTHER					= 0x01,
	B_CHASSIS_UNKNOWN				= 0x02,
	B_CHASSIS_DESKTOP				= 0x03,
	B_CHASSIS_LOW_PROFILE_DESKTOP	= 0x04,
	B_CHASSIS_MINI_TOWER			= 0x06,
	B_CHASSIS_TOWER					= 0x07,
	B_CHASSIS_PORTABLE				= 0x08,
	B_CHASSIS_LAPTOP				= 0x09,
	B_CHASSIS_NOTEBOOK				= 0x0a,
	B_CHASSIS_HAND_HELD				= 0x0b,
	B_CHASSIS_ALL_IN_ONE			= 0x0d,
	B_CHASSIS_SUB_NOTEBOOK			= 0x0e,
	B_CHASSIS_MAIN_SERVER			= 0x11,
	B_CHASSIS_BLADE					= 0x1c,
	B_CHASSIS_BLADE_ENCLOSURE		= 0x1d,
	B_CHASSIS_TABLET				= 0x1e,
	B_CHASSIS_CONVERTIBLE			= 0x1f,
	B_CHASSIS_DETACHABLE			= 0x20,
	B_CHASSIS_IOT_GATEWAY			= 0x21,
	B_CHASSIS_EMBEDDED_PC			= 0x22,
	B_CHASSIS_MINI_PC				= 0x23,
	B_CHASSIS_STICK_PC				= 0x24
};


#ifdef __cplusplus
extern "C" {
#endif

// B_OK with the type, also for B_CHASSIS_OTHER and B_CHASSIS_UNKNOWN when
// the firmware says so; B_NOT_SUPPORTED when the firmware has no SMBIOS
// System Enclosure (or on a processor without the smbios module);
// B_BAD_VALUE for a NULL pointer.
status_t	r5_get_chassis_type(uint8* _type);

#ifdef __cplusplus
}
#endif


#endif	// _R5_CHASSIS_H
