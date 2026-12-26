// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

/*!	A disk says that a command failed. Whoever asked has to hear that: with an
	answer "B_OK" the file cache and the journal of BFS go on as if the data is on
	the disk.

	sata_request.cpp (AHCI) and the error handling of the SCSI peripheral driver
	are compiled as they are, with scripts/disk-host in place of the kernel.
*/

#define _KERNEL_MODE 1

#include "disk_host.h"

#include <initializer_list>

#include "distro/kernel/src/add-ons/kernel/busses/scsi/ahci/sata_request.cpp"
#include "distro/kernel/src/add-ons/kernel/generic/scsi_periph/error_handling.cpp"
#include "distro/kernel/src/add-ons/kernel/generic/scsi_periph/sync.cpp"


static int sFailures;
static scsi_ccb sAnswer;
	// what sync_io() gives back


static void
check(const char* what, bool ok)
{
	if (ok)
		return;
	printf("failed: %s\n", what);
	sFailures++;
}


static void
finished(scsi_ccb*, uint)
{
}


static scsi_for_sim_interface sSim;
scsi_for_sim_interface* gSCSI = &sSim;


static void
sync_io(scsi_ccb* ccb)
{
	check("the request is a flush", ccb->cdb[0] == SCSI_OP_SYNCHRONIZE_CACHE);
	ccb->subsys_status = sAnswer.subsys_status;
	ccb->device_status = sAnswer.device_status;
	ccb->sense_resid = sAnswer.sense_resid;
	memcpy(ccb->sense, sAnswer.sense, sizeof(ccb->sense));
}


void
periph_media_changed(scsi_periph_device_info*, scsi_ccb*)
{
}


/*!	The registers of the disk after a command, and what comes out of it. */
static err_res
sata(scsi_periph_device_info* device, uint8 command, uint8 status, uint8 error,
	scsi_ccb* _ccb = NULL)
{
	scsi_ccb ccb = {};
	ccb.data_length = 4096;
	sata_request* request = new sata_request(&ccb);
	request->SetATACommand(command);
	request->Finish(status | error << 8, 4096);
		// (it deletes itself)
	if (_ccb != NULL)
		*_ccb = ccb;
	return periph_check_error(device, &ccb);
}


static scsi_ccb
sense(uint8 code, uint8 key, uint8 opcode)
{
	scsi_ccb ccb = {};
	ccb.cdb[0] = opcode;
	ccb.subsys_status = SCSI_REQ_CMP_ERR | SCSI_AUTOSNS_VALID;
	ccb.device_status = SCSI_STATUS_CHECK_CONDITION;
	scsi_sense* data = (scsi_sense*)ccb.sense;
	data->error_code = code;
	data->sense_key = key;
	return ccb;
}


int
main()
{
	sSim.finished = &finished;
	scsi_device_interface interface = {};
	interface.sync_io = &sync_io;
	scsi_periph_device_info device = {};
	device.scsi = &interface;

	const uint8 kReady = 0x50;
	const uint8 kError = 0x51;
	const uint8 kFault = 0x70;

	// SATA: a write, a read and a flush
	for (uint8 command : {0x35, 0x25, 0xea}) {
		check("a command that worked is fine",
			sata(&device, command, kReady, 0).error_code == B_OK);
		for (uint8 error : {0x04, 0x10, 0x40, 0x80, 0x84, 0x00}) {
			err_res result = sata(&device, command, kError, error);
			check("a command with an error fails", result.error_code != B_OK
				&& result.action != err_act_ok);
			check("the driver keeps using its commands",
				result.action != err_act_invalid_req);
		}
		check("a device fault fails",
			sata(&device, command, kFault, 0).error_code == B_DEV_SEEK_ERROR);
		check("a bad sector is an error of the medium", sata(&device, command,
			kError, 0x40).error_code == B_DEV_RECALIBRATE_ERROR);
	}

	// The bus says that it failed, and has no reason.
	scsi_ccb ccb = {};
	ccb.subsys_status = SCSI_REQ_CMP_ERR;
	check("a failed request without a reason fails",
		periph_check_error(&device, &ccb).error_code == B_IO_ERROR);

	// A flush: fine, then with a bad sector.
	ccb = scsi_ccb();
	sAnswer = scsi_ccb();
	sAnswer.subsys_status = SCSI_REQ_CMP;
	check("a flush works",
		periph_synchronize_cache(&device, &ccb).error_code == B_OK);
	sata(&device, 0xea, kError, 0x40, &sAnswer);
	check("a flush that failed says so", periph_synchronize_cache(&device,
		&ccb).error_code == B_DEV_RECALIBRATE_ERROR);

	// "An earlier write failed": this one was not carried out.
	ccb = sense(SCSIS_DEFERRED_ERROR, SCSIS_KEY_MEDIUM_ERROR, SCSI_OP_WRITE_10);
	err_res result = periph_check_error(&device, &ccb);
	check("the request is sent again", result.action == err_act_retry
		&& result.error_code != B_OK);

	// Then the flush works, but that write is lost. One flush says so.
	sAnswer = scsi_ccb();
	sAnswer.subsys_status = SCSI_REQ_CMP;
	check("the next flush reports a lost write",
		periph_synchronize_cache(&device, &ccb).error_code == B_IO_ERROR);
	check("the one after that is fine",
		periph_synchronize_cache(&device, &ccb).error_code == B_OK);

	// The same, when the flush itself gets that answer
	sAnswer = sense(SCSIS_DEFERRED_ERROR, SCSIS_KEY_MEDIUM_ERROR, 0);
	check("a flush with an error of an earlier write fails",
		periph_synchronize_cache(&device, &ccb).error_code == B_IO_ERROR);
	check("and is not retried",
		periph_synchronize_cache(&device, &ccb).action == err_act_fail);

	// These stay as they were.
	ccb = sense(SCSIS_CURR_ERROR, SCSIS_KEY_RECOVERED_ERROR, SCSI_OP_WRITE_10);
	check("a recovered error is fine",
		periph_check_error(&device, &ccb).error_code == B_OK);
	ccb = sense(SCSIS_CURR_ERROR, SCSIS_KEY_ILLEGAL_REQUEST,
		SCSI_OP_SYNCHRONIZE_CACHE);
	check("a flush that the disk does not know is refused",
		periph_check_error(&device, &ccb).error_code == B_ERROR);

	if (sFailures == 0)
		printf("disk errors: all fine\n");
	return sFailures == 0 ? 0 : 1;
}
