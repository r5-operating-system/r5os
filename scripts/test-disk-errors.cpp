// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

/*!	A disk says that a command failed. Whoever asked has to hear that: with an
	answer "B_OK" the file cache and the journal of BFS go on as if the data is on
	the disk.

	sata_request.cpp (AHCI), the error handling of the SCSI peripheral driver, and
	what usb_disk and devfs make of a flush are compiled as they are, with
	scripts/disk-host in place of the kernel. Not here: AHCIPort and usb_disk
	themselves, which need the hardware.
*/

#define _KERNEL_MODE 1

#include "disk_host.h"

#include <errno.h>

#include <initializer_list>
#include <vector>

#include "distro/kernel/src/add-ons/kernel/busses/scsi/ahci/sata_request.cpp"
#include "distro/kernel/src/add-ons/kernel/generic/scsi_periph/error_handling.cpp"
#include "distro/kernel/src/add-ons/kernel/generic/scsi_periph/sync.cpp"
#include "distro/kernel/src/add-ons/kernel/busses/scsi/ahci/ahci_flush.h"
#include "distro/kernel/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk_flush.h"
#include "distro/kernel/src/system/kernel/device_manager/flush_errors.h"

namespace usb {
// the table of usb_disk; it has an err_act of its own
#include "scsi_sense.h"
}


static int sFailures;
static scsi_ccb sAnswer;
	// what sync_io() gives back
static std::vector<scsi_ccb> sFirst;
	// what it gives back before that, one by one
static int sSent;
	// how often it was called
static int sStarted;
static bigtime_t sTakes;
	// how long the disk needs for an answer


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
	check("the request is a flush", ccb->cdb[0] == SCSI_OP_SYNCHRONIZE_CACHE
		&& ccb->cdb_length == sizeof(scsi_cmd_sync_cache));
	check("it gets a minute", ccb->timeout == 60);
	sSent++;
	sHostTime += sTakes;
	scsi_ccb answer = sAnswer;
	if (!sFirst.empty()) {
		answer = sFirst.front();
		sFirst.erase(sFirst.begin());
	}
	ccb->subsys_status = answer.subsys_status;
	ccb->device_status = answer.device_status;
	ccb->sense_resid = answer.sense_resid;
	memcpy(ccb->sense, answer.sense, sizeof(ccb->sense));
}


err_res
periph_send_start_stop(scsi_periph_device_info*, scsi_ccb* ccb, bool, bool)
{
	sStarted++;
	memset(ccb->cdb, 0xff, sizeof(ccb->cdb));
	ccb->cdb_length = 6;
	ccb->timeout = 10;
	return MK_ERROR(err_act_ok, B_OK);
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
sense(uint8 code, uint8 key, uint8 opcode, uint16 reason = 0)
{
	scsi_ccb ccb = {};
	ccb.cdb[0] = opcode;
	ccb.subsys_status = SCSI_REQ_CMP_ERR | SCSI_AUTOSNS_VALID;
	ccb.device_status = SCSI_STATUS_CHECK_CONDITION;
	scsi_sense* data = (scsi_sense*)ccb.sense;
	data->error_code = code;
	data->sense_key = key;
	data->asc = reason >> 8;
	data->ascq = reason & 0xff;
	return ccb;
}


/*!	One flush of a SCSI disk that answers \a first, and then that it is done. */
static err_res
flush(scsi_periph_device_info* device, std::vector<scsi_ccb> first)
{
	sAnswer = scsi_ccb();
	sAnswer.subsys_status = SCSI_REQ_CMP;
	sFirst = first;
	sSent = 0;
	scsi_ccb ccb = {};
	return periph_synchronize_cache(device, &ccb);
}


static void
write(scsi_periph_device_info* device)
{
	scsi_ccb ccb = {};
	ccb.flags = SCSI_DIR_OUT;
	ccb.subsys_status = SCSI_REQ_CMP;
	periph_check_error(device, &ccb);
}


static void
test_scsi_flush(scsi_device_interface* interface)
{
	scsi_periph_device_info device = {};
	device.scsi = interface;
	const uint8 kCurrent = SCSIS_CURR_ERROR;
	const uint8 kAttention = SCSIS_KEY_UNIT_ATTENTION;

	// a disk that does not know the command
	for (uint16 reason : {0x2000, 0x2400}) {
		check("a disk without the command has no cache",
			flush(&device, {sense(kCurrent, SCSIS_KEY_ILLEGAL_REQUEST, 0, reason)})
				.error_code == B_UNSUPPORTED && sSent == 1);
	}

	// What goes away is sent again.
	scsi_ccb reset = sense(kCurrent, kAttention, 0, 0x2900);
	scsi_ccb powerOn = sense(kCurrent, kAttention, 0, 0x2901);
	scsi_ccb aborted = {};
	aborted.subsys_status = SCSI_REQ_ABORTED;
	scsi_ccb busy = {};
	busy.subsys_status = SCSI_REQ_CMP_ERR;
	busy.device_status = SCSI_STATUS_BUSY;
	scsi_ccb settings = sense(kCurrent, kAttention, 0, 0x2a01);
	for (scsi_ccb& answer : std::vector<scsi_ccb>{reset, powerOn, aborted, busy,
			settings}) {
		check("the flush is sent again",
			flush(&device, {answer}).error_code == B_OK && sSent == 2);
	}
	check("but not for ever", flush(&device,
		std::vector<scsi_ccb>(50, busy)).error_code != B_OK && sSent == 3);
	check("a disk that is becoming ready gets more time", flush(&device,
		std::vector<scsi_ccb>(20, sense(kCurrent, SCSIS_KEY_NOT_READY, 0,
			0x0401))).error_code == B_OK && sSent == 21);
	check("a disk that is spun down is started", flush(&device,
		{sense(kCurrent, SCSIS_KEY_NOT_READY, 0, 0x0402)}).error_code == B_OK
		&& sSent == 2 && sStarted == 1);

	sTakes = 60000000;
	check("a disk that was silent for a minute is not asked again",
		flush(&device, {aborted}).error_code != B_OK && sSent == 1);
	sTakes = 25000000;
	check("one that becomes ready slowly is, but not for ever", flush(&device,
		std::vector<scsi_ccb>(20, sense(kCurrent, SCSIS_KEY_NOT_READY, 0,
			0x0401))).error_code != B_OK && sSent == 3);
	sTakes = 0;

	// The second one would work without the block that is lost.
	for (uint8 key : {SCSIS_KEY_MEDIUM_ERROR, SCSIS_KEY_HARDWARE_ERROR,
			SCSIS_KEY_ABORTED_COMMAND}) {
		check("a flush that failed is not sent again", flush(&device,
			{sense(kCurrent, key, 0)}).error_code != B_OK && sSent == 1);
	}
	check("a disk that knows the flush does not fail with B_ERROR",
		flush(&device, {sense(kCurrent, SCSIS_KEY_ABORTED_COMMAND, 0)})
			.error_code == B_IO_ERROR);

	// A reset, with something in the cache
	for (scsi_ccb& answer : std::vector<scsi_ccb>{reset, powerOn}) {
		write(&device);
		check("a reset after a write is a loss",
			flush(&device, {answer}).error_code == B_IO_ERROR);
		check("which is said once", flush(&device, {}).error_code == B_OK);
		check("a reset after a flush is not",
			flush(&device, {answer}).error_code == B_OK);

		write(&device);
		scsi_ccb ccb = answer;
		check("another command that hears of the reset is sent again",
			periph_check_error(&device, &ccb).action == err_act_retry);
		check("and the next flush tells", flush(&device, {}).error_code
			== B_IO_ERROR);
		flush(&device, {});
	}
	write(&device);
	check("a link that is set up again leaves the cache alone", flush(&device,
		{sense(kCurrent, kAttention, 0, 0x2907)}).error_code == B_OK);

	// "An earlier write", which went well or was not a write
	for (uint8 key : {SCSIS_KEY_NO_SENSE, SCSIS_KEY_RECOVERED_ERROR,
			SCSIS_KEY_UNIT_ATTENTION}) {
		scsi_ccb ccb = sense(SCSIS_DEFERRED_ERROR, key, SCSI_OP_WRITE_10);
		check("the request is sent again after such a deferred error",
			periph_check_error(&device, &ccb).action == err_act_retry);
		check("a deferred error that lost nothing is no loss",
			flush(&device, {}).error_code == B_OK);
		check("also as the answer to a flush", flush(&device,
			{sense(SCSIS_DEFERRED_ERROR, key, 0)}).error_code == B_OK);
	}

	// Another medium
	device.removable = true;
	write(&device);
	scsi_ccb ccb = sense(SCSIS_DEFERRED_ERROR, SCSIS_KEY_MEDIUM_ERROR, 0);
	periph_check_error(&device, &ccb);
	ccb = sense(kCurrent, kAttention, 0, 0x2800);
	periph_check_error(&device, &ccb);
	check("the loss on the old medium is not one of the new",
		flush(&device, {}).error_code == B_OK);
}


static void
test_ahci_flush()
{
	ata_device_infoblock data = {};
	bool promised = true;
	check("a SATA disk without a flush gets none",
		ahci_flush_command(data, promised) == 0 && !promised);
	data.word_87_bit_14_one = 1;
	data.write_cache_enabled = 1;
	check("one with a cache is asked", ahci_flush_command(data, promised)
		== ATA_COMMAND_FLUSH_CACHE && !promised);
	data.mandatory_flush_cache_supported = 1;
	check("a word that is not valid says nothing",
		ahci_flush_command(data, promised) == ATA_COMMAND_FLUSH_CACHE
		&& !promised);
	data.word_83_bit_14_one = 1;
	check("one with the flush", ahci_flush_command(data, promised)
		== ATA_COMMAND_FLUSH_CACHE && promised);
	data.flush_cache_ext_supported = 1;
	check("one with the flush of large disks", ahci_flush_command(data,
		promised) == ATA_COMMAND_FLUSH_CACHE_EXT && promised);

	check("a link error without a word of the disk",
		ahci_link_failed(B_ERROR, 0x50));
	check("an error of the disk itself", !ahci_link_failed(B_ERROR, 0x4051));
	check("no error", !ahci_link_failed(B_OK, 0x50));

	sata_request request;
	request.Finish(0x4051, 0);
	check("an error of the disk is no abort",
		!ahci_was_aborted(request.CompletionStatus()));
	request.Finish(0x50, 0);
	check("a command that worked is none",
		!ahci_was_aborted(request.CompletionStatus()));
	request.Abort();
	check("a command that was given up is one",
		ahci_was_aborted(request.CompletionStatus()));

	ahci_command command;
	check("an error of an idle port tells nobody", !command.End(true));
	command.Start();
	check("and does not fail the next command",
		command.End(false) && !command.failed);
	command.Start();
	check("an error of the command fails it",
		command.End(true) && command.failed);
	check("which ends once", !command.End(false) && command.failed);
	command.Start();
	check("the next one starts clean", command.active && !command.failed);
	check("a command that is given up", !command.GiveUp() && !command.active);
	check("has no end after that", !command.End(false));
	command.Start();
	command.End(false);
	check("one that ends just then released the semaphore", command.GiveUp());

	check("a minute for a flush",
		ahci_time_limit(ATA_COMMAND_FLUSH_CACHE_EXT) == 60000000
		&& ahci_time_limit(ATA_COMMAND_FLUSH_CACHE) == 60000000
		&& ahci_time_limit(ATA_COMMAND_READ_DMA) == 20000000);
}


/*!	A flush of a USB disk, with an answer for each time that it is sent. */
struct usb_unit {
	usb_disk_flush_state	state;
	bool					unflushed = false;
	int						sent = 0;
	int						waited = 0;
	bigtime_t				takes = 0;

	status_t Send(std::vector<std::pair<status_t, usb_disk_flush_again>> answers)
	{
		sent = waited = 0;
		return usb_disk_empty_cache(state, unflushed,
			[&](usb_disk_flush_again& again) -> status_t {
				size_t index = min_c((size_t)sent, answers.size() - 1);
				sent++;
				sHostTime += takes;
				again = answers[index].second;
				return answers[index].first;
			},
			[&]() { waited++; });
	}

	status_t Flush(status_t answer)
	{
		return usb_disk_report_lost(state,
			Send({{answer, USB_DISK_FLUSH_DONE}}));
	}
};


static void
test_usb_flush()
{
	// Two cards in one reader
	usb_unit first;
	usb_unit second;
	check("the first disk does a flush", first.Flush(B_OK) == B_OK);
	check("the second one does not know it",
		second.Flush(B_DEV_INVALID_IOCTL) == B_DEV_INVALID_IOCTL);
	check("and is not asked again", second.Flush(B_OK) == B_UNSUPPORTED);
	check("the first one still is", first.Flush(B_OK) == B_OK);
	check("a disk that knows the flush cannot refuse it",
		first.Flush(B_DEV_INVALID_IOCTL) == B_IO_ERROR
		&& first.Flush(B_ERROR) == B_IO_ERROR
		&& first.state.support == SYNC_SUPPORT_RELOAD);

	// An error that nobody passes on
	usb_disk_keep_lost(first.state,
		first.Send({{B_DEV_RECALIBRATE_ERROR, USB_DISK_FLUSH_DONE}}));
	check("a flush that failed at a close() is reported by the next one",
		first.sent == 1 && first.Flush(B_OK) == B_IO_ERROR);
	check("once", first.Flush(B_OK) == B_OK);
	usb_disk_keep_lost(first.state, B_UNSUPPORTED);
	usb_disk_keep_lost(first.state, B_OK);
	check("no error is not kept", first.Flush(B_OK) == B_OK);

	// Again
	check("a flush is sent again", first.Send({
			{B_DEV_NOT_READY, USB_DISK_FLUSH_AGAIN}, {B_OK, USB_DISK_FLUSH_DONE}})
		== B_OK && first.sent == 2);
	check("three times at most", first.Send({
			{B_DEV_NOT_READY, USB_DISK_FLUSH_AGAIN}}) == B_DEV_NOT_READY
		&& first.sent == 3);
	check("longer when it is becoming ready", first.Send({
			{B_DEV_NOT_READY, USB_DISK_FLUSH_WAIT}}) == B_DEV_NOT_READY
		&& first.sent == 30 && first.waited == 29);


	// A disk that does not answer
	usb_unit unknown;
	check("a disk that never did a flush gets ten seconds",
		usb_disk_answer_timeout(unknown.state, true) == 10000000);
	check("one that did gets a minute",
		usb_disk_answer_timeout(first.state, true) == 60000000);
	check("but not for other commands",
		usb_disk_answer_timeout(first.state, false) == 10000000);
	for (status_t status : {(status_t)B_TIMED_OUT, (status_t)B_ERROR}) {
		first.takes = 70000000;
		first.Send({{status, USB_DISK_FLUSH_AGAIN}});
		check("after a minute it is not asked again", first.sent == 1);
		unknown.takes = 20000000;
		unknown.Send({{status, USB_DISK_FLUSH_AGAIN}});
		check("nor is a new one after ten seconds", unknown.sent == 1);
	}
	first.takes = 25000000;
	first.Send({{B_DEV_NOT_READY, USB_DISK_FLUSH_WAIT}});
	check("a disk that becomes ready has a minute", first.sent == 3);
	first.takes = 0;

	// Another card
	usb_disk_keep_lost(first.state, B_DEV_MEDIA_CHANGED);
	check("a new card does not get the error of the old one",
		first.Flush(B_OK) == B_OK);

	// What the driver makes of "becoming ready" and "no medium"
	const char* label = NULL;
	usb::err_act action = usb::err_act_ok;
	status_t status = B_OK;
	usb::scsi_get_sense_asc_info(0x0401, &label, &action, &status);
	check("a disk that is becoming ready keeps its size",
		usb_disk_becoming_ready(status,
			action == usb::err_act_many_retries));
	for (uint16 code : {0x0403, 0x3a00, 0x2800, 0x2900}) {
		usb::scsi_get_sense_asc_info(code, &label, &action, &status);
		check("the others do not count as that",
			!usb_disk_becoming_ready(status,
				action == usb::err_act_many_retries));
	}

	// A reset
	first.unflushed = true;
	usb_disk_note_reset(first.state, first.unflushed, 0x29, 0x00);
	check("a reset after a write is a loss", first.Flush(B_OK) == B_IO_ERROR);
	usb_disk_note_reset(first.state, first.unflushed, 0x29, 0x00);
	check("a reset after a flush is not", first.Flush(B_OK) == B_OK);
	first.unflushed = true;
	usb_disk_note_reset(first.state, first.unflushed, 0x29, 0x07);
	usb_disk_note_reset(first.state, first.unflushed, 0x2a, 0x00);
	check("other news is not", first.Flush(B_OK) == B_OK);
}


/*!	Two volumes on one drive, and sync(). */
static void
test_flush_errors()
{
	FlushErrors errors;
	errors.Init();
	int32 volume = errors.Seen();
	int32 other = errors.Seen();
	auto answer = [](status_t status) { return [=]() { return status; }; };

	check("a flush works", errors.Flush(volume, answer(B_OK)) == B_OK);
	check("who asked hears that it failed",
		errors.Flush(other, answer(B_DEV_SEEK_ERROR)) == B_DEV_SEEK_ERROR);
	check("the other one hears it too, although its flush works",
		errors.Flush(volume, answer(B_OK)) == B_IO_ERROR);
	check("once", errors.Flush(volume, answer(B_OK)) == B_OK
		&& errors.Flush(other, answer(B_OK)) == B_OK);
	int32 later = errors.Seen();
	check("a file that is opened later has nothing to do with it",
		errors.Flush(later, answer(B_OK)) == B_OK);
	for (status_t status : {(status_t)B_DEV_INVALID_IOCTL, (status_t)ENOTTY,
			(status_t)B_UNSUPPORTED, (status_t)B_NO_MEMORY}) {
		check("these go to who asked",
			errors.Flush(other, answer(status)) == status);
		check("and are no loss", errors.Flush(volume, answer(B_OK)) == B_OK);
	}

	// Another medium
	int32 onOld = errors.Seen();
	int32 manager = errors.Seen();
	int32 asks = errors.Seen();
	check("who asked hears of the new medium", errors.Flush(asks,
		answer(B_DEV_MEDIA_CHANGED)) == B_DEV_MEDIA_CHANGED);
	int32 onNew = errors.Seen();
	check("a volume on the old one hears it too",
		errors.Flush(onOld, answer(B_OK)) == B_DEV_MEDIA_CHANGED);
	check("one on the new one has nothing to do with it",
		errors.Flush(onNew, answer(B_OK)) == B_OK);
	check("the disk device manager does not take it for a loss",
		errors.Flush(manager, answer(B_OK)) == B_DEV_MEDIA_CHANGED);
	errors.Flush(asks, answer(B_IO_ERROR));
	check("an error after that is one",
		errors.Flush(onNew, answer(B_OK)) == B_IO_ERROR);

	// A file that is opened during a flush
	int32 opened = 0;
	bool locked = true;
	errors.Flush(asks, [&]() -> status_t {
		opened = errors.Seen();
		locked = errors.lock.locked;
		return B_IO_ERROR;
	});
	check("the flush has the lock", locked);
	check("opening did not wait, and hears when that flush fails",
		errors.Flush(opened, answer(B_OK)) == B_IO_ERROR);
	errors.Uninit();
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

	test_scsi_flush(&interface);
	test_ahci_flush();
	test_usb_flush();
	test_flush_errors();

	if (sFailures == 0)
		printf("disk errors: all fine\n");
	return sFailures == 0 ? 0 : 1;
}
