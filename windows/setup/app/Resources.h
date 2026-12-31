/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETUP_RESOURCES_H
#define R5_SETUP_RESOURCES_H


// The program's icon, packed at build time from the generator's PNGs.
#define IDI_R5SETUP			1

// The generator's pebble PNGs (distro/artwork/brand-kit), embedded as they
// are: one per size the program shows.
#define IDP_PEBBLE_16		101
#define IDP_PEBBLE_22		102
#define IDP_PEBBLE_32		103
#define IDP_PEBBLE_64		104
#define IDP_PEBBLE_128		105
#define IDP_PEBBLE_256		106

// The R5 release key (distro/release/r5-release-key.pem), as it is.
#define IDR_RELEASE_KEY		201


#endif	// R5_SETUP_RESOURCES_H
