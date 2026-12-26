/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _AHCI_FLUSH_H
#define _AHCI_FLUSH_H


#include <ATACommands.h>
#include <ATAInfoBlock.h>


/*!	The command that writes the cache of a disk, 0 when it has none. The rules
	are those of ata_try_flush_cache() and ata_scsi_flush_xlat() in Linux.
	With \a _promised false the disk has a write cache and does not say that it
	knows the command: it can be refused.
*/
static inline uint8
ahci_flush_command(const ata_device_infoblock& data, bool& _promised)
{
	const bool valid = data.word_83_bit_14_one && !data.word_83_bit_15_zero;
	_promised = valid && (data.mandatory_flush_cache_supported
		|| data.flush_cache_ext_supported);
	if (valid && data.flush_cache_ext_supported)
		return ATA_COMMAND_FLUSH_CACHE_EXT;
	if (_promised || (data.word_87_bit_14_one && !data.word_87_bit_15_zero
			&& data.write_cache_enabled)) {
		return ATA_COMMAND_FLUSH_CACHE;
	}
	return 0;
}


/*!	How long to wait for a command. A slow disk with a full cache can need a
	minute to write it (Linux waits that long, SD_FLUSH_TIMEOUT), and a flush that
	is given up counts as lost data.
*/
static inline bigtime_t
ahci_time_limit(uint8 command)
{
	return command == ATA_COMMAND_FLUSH_CACHE
		|| command == ATA_COMMAND_FLUSH_CACHE_EXT ? 60000000 : 20000000;
}


/*!	Whether a command ended without the disk saying that something is wrong,
	although the controller saw an error: a link that broke, or a transfer in
	memory that failed. What the disk did is not known, so the command has to
	be sent again. \a tfd is the task file, \a status that of
	AHCIPort::WaitForTransfer().
*/
static inline bool
ahci_link_failed(status_t status, int tfd)
{
	return status == B_ERROR
		&& (tfd & (ATA_STATUS_ERROR | ATA_STATUS_DEVICE_FAULT)) == 0;
}


#endif	// _AHCI_FLUSH_H
