/*
 * Copyright 2007, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Bruno Albuquerque, bga@bug-br.org.br
 *
 * Copyright 2004-2006 yellowTAB GMbH. This file is
 * based on work I did for ZETA while employed by
 * yellowTAB and is used under permission.
 */


#include "scsi_periph_int.h"

#include <scsi_cmds.h>

#include <string.h>


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// In seconds. A slow drive with a full cache can need a minute to write it.
// Linux waits that long as well: SD_TIMEOUT times SD_FLUSH_TIMEOUT_MULTIPLIER.
static const int kFlushTimeout = 60;


/*!	Whether the drive did not carry out the flush for a reason that goes away.
	Not after an error of the medium or of the drive itself: the next flush can
	work without the blocks that this one could not write. A SATA disk may say
	"aborted" for that, so the same goes for an aborted command (B_ERROR). A
	drive that was silent for a long time is not asked again: \a spent is the
	time since the first try.
*/
static bool
flush_again(const err_res& result, int32 tries, bigtime_t spent)
{
	if (result.error_code == B_DEV_RECALIBRATE_ERROR
		|| result.error_code == B_DEV_SEEK_ERROR
		|| result.error_code == B_ERROR) {
		return false;
	}
	return ((result.action == err_act_retry || result.action == err_act_start)
			&& tries < 3 && spent < 10000000)
		|| (result.action == err_act_many_retries && tries < 30
			&& spent < kFlushTimeout * 1000000LL);
}
// SPDX-SnippetEnd


err_res
periph_synchronize_cache(scsi_periph_device_info *device, scsi_ccb *request)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (a write that ends while the flush runs may not be part of it)
	const int32 writes = atomic_get(&device->writes);
	// SPDX-SnippetEnd

	scsi_cmd_sync_cache* cmd = (scsi_cmd_sync_cache*)request->cdb;
	
	request->flags = SCSI_DIR_NONE;
	
	request->data = NULL;
	request->sg_list = NULL;
	request->data_length = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	request->timeout = kFlushTimeout;
	// SPDX-SnippetEnd
	request->sort = -1;
	
	memset(cmd, 0, sizeof(*cmd));
	
	cmd->opcode	= SCSI_OP_SYNCHRONIZE_CACHE;
	cmd->immediately = 0;
	
	// TODO: Maybe we will actually want to set this one day...
	cmd->block_count = 0;
	
	request->cdb_length = sizeof(*cmd);
	
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const bigtime_t start = system_time();
	// SPDX-SnippetEnd
	device->scsi->sync_io(request);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	err_res result = periph_check_error(device, request);
	for (int32 tries = 1;
			flush_again(result, tries, system_time() - start); tries++) {
		if (result.action == err_act_start) {
			// it is spun down
			uint8 cdb[SCSI_MAX_CDB_SIZE];
			memcpy(cdb, request->cdb, sizeof(cdb));
			result = periph_send_start_stop(device, request, true,
				device->removable);
			memcpy(request->cdb, cdb, sizeof(cdb));
			request->cdb_length = sizeof(*cmd);
			request->flags = SCSI_DIR_NONE;
			request->timeout = kFlushTimeout;
			if (result.action != err_act_ok)
				continue;
		}
		device->scsi->sync_io(request);
		result = periph_check_error(device, request);
	}

	if (result.action == err_act_invalid_req) {
		// It does not know the command, so it has no cache.
		return MK_ERROR(err_act_invalid_req, B_UNSUPPORTED);
	}
	if (result.error_code == B_OK) {
		atomic_set(&device->flushed_writes, writes);
		atomic_set(&device->flush_worked, 1);
	} else if (result.error_code == B_ERROR
		&& atomic_get(&device->flush_worked) != 0) {
		// (for a file system B_ERROR can be a drive that knows no flush)
		result = MK_ERROR(err_act_fail, B_IO_ERROR);
	}

	if (atomic_get_and_set(&device->deferred_error, 0) != 0) {
		// An earlier write is not on the disk after all. Whoever wants to know
		// that asks here.
		return MK_ERROR(err_act_fail, B_IO_ERROR);
	}
	return result;
	// SPDX-SnippetEnd
}
