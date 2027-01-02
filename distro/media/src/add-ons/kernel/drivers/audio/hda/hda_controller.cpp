/*
 * Copyright 2007-2012, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ithamar Adema, ithamar AT unet DOT nl
 *		Axel Dörfler, axeld@pinc-software.de
 *
 * R5 changes (the DMA layer, DMA.h) are marked with SPDX-Snippet tags,
 * copyright 2026 R5 Operating System Contributors, MIT.
 */


#include "hda_controller_defs.h"

#include <algorithm>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <util/AutoLock.h>
// SPDX-SnippetEnd
#include <vm/vm.h>

#include "driver.h"
#include "hda_codec_defs.h"


//#define TRACE_HDA_VERBS
#ifdef TRACE_HDA_VERBS
#	define TRACE_VERBS(x...) dprintf("\33[33mhda:\33[0m " x)
#else
#	define TRACE_VERBS(x...) ;
#endif


#define MAKE_RATE(base, multiply, divide) \
	((base == 44100 ? FORMAT_44_1_BASE_RATE : 0) \
		| ((multiply - 1) << FORMAT_MULTIPLY_RATE_SHIFT) \
		| ((divide - 1) << FORMAT_DIVIDE_RATE_SHIFT))

#define HDAC_INPUT_STREAM_OFFSET(controller, index) \
	((index) * HDAC_STREAM_SIZE)
#define HDAC_OUTPUT_STREAM_OFFSET(controller, index) \
	(((controller)->num_input_streams + (index)) * HDAC_STREAM_SIZE)
#define HDAC_BIDIR_STREAM_OFFSET(controller, index) \
	(((controller)->num_input_streams + (controller)->num_output_streams \
		+ (index)) * HDAC_STREAM_SIZE)

#define ALIGN(size, align)	(((size) + align - 1) & ~(align - 1))


#define PCI_VENDOR_ATI			0x1002
#define PCI_VENDOR_AMD			0x1022
#define PCI_VENDOR_CREATIVE		0x1102
#define PCI_VENDOR_CMEDIA		0x13f6
#define PCI_VENDOR_INTEL		0x8086
#define PCI_VENDOR_NVIDIA		0x10de
#define PCI_VENDOR_VMWARE		0x15ad
#define PCI_VENDOR_SIS			0x1039
#define PCI_ALL_DEVICES			0xffffffff

#define HDA_QUIRK_SNOOP					0x0001
#define HDA_QUIRK_NO_MSI				0x0002
#define HDA_QUIRK_NO_CORBRP_RESET_ACK	0x0004
#define HDA_QUIRK_NOTCSEL				0x0008
#define HDA_QUIRK_NO_64BITDMA			0x0010
#define HDA_QUIRK_NOINIT_MISCBDCGE		0x0020
#define HDA_QUIRKS_AMD \
	(HDA_QUIRK_SNOOP | HDA_QUIRK_NOTCSEL | HDA_QUIRK_NO_64BITDMA)



static const struct {
	uint32 vendor_id, device_id;
	uint32 quirks;
} kControllerQuirks[] = {
	{ PCI_VENDOR_INTEL, 0x02c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x06c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x080a, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x0a0c, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x0c0c, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x0d0c, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x0f04, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x160c, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x1a98, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x1c20, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x1d20, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x1e20, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x2284, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x3198, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x34c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x38c8, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x3b56, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x3b57, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x3dc8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x43c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x490d, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x4b55, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x4b58, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x4d55, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x4dc8, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x4f90, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x4f91, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x4f92, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x51c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x51c9, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x51ca, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x51cb, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x51cc, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x51cd, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x51ce, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x51cf, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x54c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x5a98, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x7a50, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x7ad0, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x7e28, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x811b, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x8c20, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x8c21, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x8ca0, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x8d20, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x8d21, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x9c20, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x9c21, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x9ca0, HDA_QUIRK_SNOOP },
	{ PCI_VENDOR_INTEL, 0x9d70, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x9d71, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0x9dc8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xa0c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xa170, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xa171, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xa1f0, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xa270, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xa2f0, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xa348, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xa3f0, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xf0c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_INTEL, 0xf1c8, HDA_QUIRK_SNOOP | HDA_QUIRK_NOINIT_MISCBDCGE },
	{ PCI_VENDOR_ATI, 0x437b, HDA_QUIRKS_AMD },
	{ PCI_VENDOR_ATI, 0x4383, HDA_QUIRKS_AMD },
	{ PCI_VENDOR_AMD, 0x157a, HDA_QUIRKS_AMD },
	{ PCI_VENDOR_AMD, 0x780d, HDA_QUIRKS_AMD },
	{ PCI_VENDOR_AMD, 0x1457, HDA_QUIRKS_AMD },
	{ PCI_VENDOR_AMD, 0x1487, HDA_QUIRKS_AMD },
	{ PCI_VENDOR_AMD, 0x15e3, HDA_QUIRKS_AMD },
	// Enable snooping for Nvidia, right now for all their hda-devices,
	// but only based on guessing.
	{ PCI_VENDOR_NVIDIA, PCI_ALL_DEVICES, HDA_QUIRK_SNOOP | HDA_QUIRK_NO_MSI
		| HDA_QUIRK_NO_CORBRP_RESET_ACK | HDA_QUIRK_NO_64BITDMA },
	{ PCI_VENDOR_CMEDIA, 0x5011, HDA_QUIRK_NO_MSI },
	{ PCI_VENDOR_CREATIVE, 0x0010, HDA_QUIRK_NO_MSI | HDA_QUIRK_NO_64BITDMA },
	{ PCI_VENDOR_CREATIVE, 0x0012, HDA_QUIRK_NO_MSI | HDA_QUIRK_NO_64BITDMA },
	{ PCI_VENDOR_VMWARE, PCI_ALL_DEVICES, HDA_QUIRK_NO_CORBRP_RESET_ACK },
	{ PCI_VENDOR_SIS, 0x7502, HDA_QUIRK_NO_CORBRP_RESET_ACK },
	{ PCI_VENDOR_ATI, PCI_ALL_DEVICES, HDA_QUIRK_NO_64BITDMA },
};


static const struct {
	uint32 multi_rate;
	uint32 hw_rate;
	uint32 rate;
} kRates[] = {
	{B_SR_8000, MAKE_RATE(48000, 1, 6), 8000},
	{B_SR_11025, MAKE_RATE(44100, 1, 4), 11025},
	{B_SR_16000, MAKE_RATE(48000, 1, 3), 16000},
	{B_SR_22050, MAKE_RATE(44100, 1, 2), 22050},
	{B_SR_32000, MAKE_RATE(48000, 2, 3), 32000},
	{B_SR_44100, MAKE_RATE(44100, 1, 1), 44100},
	{B_SR_48000, MAKE_RATE(48000, 1, 1), 48000},
	{B_SR_88200, MAKE_RATE(44100, 2, 1), 88200},
	{B_SR_96000, MAKE_RATE(48000, 2, 1), 96000},
	{B_SR_176400, MAKE_RATE(44100, 4, 1), 176400},
	{B_SR_192000, MAKE_RATE(48000, 4, 1), 192000},
	// this one is not supported by hardware.
	// {B_SR_384000, MAKE_RATE(44100, ??, ??), 384000},
};


static uint32
get_controller_quirks(const pci_info& info)
{
	for (size_t i = 0;
			i < sizeof(kControllerQuirks) / sizeof(kControllerQuirks[0]); i++) {
		if (info.vendor_id == kControllerQuirks[i].vendor_id
			&& (kControllerQuirks[i].device_id == PCI_ALL_DEVICES
				|| kControllerQuirks[i].device_id == info.device_id))
			return kControllerQuirks[i].quirks;
	}
	return 0;
}


template<int bits, typename base_type>
bool
wait_for_bits(base_type base, uint32 reg, uint32 mask, bool set,
	bigtime_t delay = 100, int timeout = 10)
{
	STATIC_ASSERT(bits == 8 || bits == 16 || bits == 32);

	for (; timeout >= 0; timeout--) {
		snooze(delay);

		uint32 value;
		switch (bits) {
			case 8:
				value = base->Read8(reg);
				break;
			case 16:
				value = base->Read16(reg);
				break;
			case 32:
				value = base->Read32(reg);
				break;
		}

		if (((value & mask) != 0) == set)
			return true;
	}

	return false;
}


static inline bool
update_pci_register(hda_controller* controller, uint8 reg, uint32 mask,
	uint32 value, uint8 size, bool check = false)
{
	uint32 originalValue = (gPci->read_pci_config)(controller->pci_info.bus,
		controller->pci_info.device, controller->pci_info.function, reg, size);
	(gPci->write_pci_config)(controller->pci_info.bus,
		controller->pci_info.device, controller->pci_info.function,
		reg, size, (originalValue & mask) | value);

	if (!check)
		return true;

	uint32 newValue = (gPci->read_pci_config)(controller->pci_info.bus,
		controller->pci_info.device, controller->pci_info.function, reg, size);
	return (newValue & ~mask) == value;
}


static inline rirb_t&
current_rirb(hda_controller* controller)
{
	return controller->rirb[controller->rirb_read_pos];
}


static inline uint32
next_rirb(hda_controller* controller)
{
	return (controller->rirb_read_pos + 1) % controller->rirb_length;
}


static inline uint32
next_corb(hda_controller* controller)
{
	return (controller->corb_write_pos + 1) % controller->corb_length;
}


/*! Called with interrupts off.
	Returns \c true, if the scheduler shall be invoked.
*/
static bool
stream_handle_interrupt(hda_controller* controller, hda_stream* stream,
	uint32 index)
{
	uint8 status = stream->Read8(HDAC_STREAM_STATUS);
	if (status == 0)
		return false;

	stream->Write8(HDAC_STREAM_STATUS, status);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Roman Zaiev
	// SPDX-License-Identifier: MIT
	// A status left from before the stream was stopped interrupts as soon as it
	// is started again: it must be cleared all the same, or a level-triggered
	// interrupt never ends.
	if (!stream->running)
		return false;
	// SPDX-SnippetEnd

	if ((status & STATUS_BUFFER_COMPLETED) == 0) {
		dprintf("hda: stream buffer not completed (id: %" B_PRIu32 ", "
			"status 0x%" B_PRIx32 ")\n", stream->id, status);
		return false;
	}

	if ((status & STATUS_FIFO_ERROR) != 0)
		dprintf("hda: stream fifo error (id:%" B_PRIu32 ")\n", stream->id);
	if ((status & STATUS_DESCRIPTOR_ERROR) != 0) {
		dprintf("hda: stream descriptor error (id:%" B_PRIu32 ")\n",
			stream->id);
	}

	// Normally we should use the DMA position for the stream. Apparently there
	// are broken chipsets, which don't support it correctly. If we detect this,
	// we switch to using the LPIB instead. The link position is ahead of the
	// DMA position for recording and behind for playback streams, but just
	// for determining the currently active buffer, it should be good enough.
	if (stream->use_dma_position && stream->incorrect_position_count >= 32) {
		dprintf("hda: DMA position for stream (id:%" B_PRIu32 ") seems to be "
			"broken. Switching to using LPIB.\n", stream->id);
		stream->use_dma_position = false;
	}

	// Determine the buffer we're switching to. Some chipsets seem to trigger
	// the interrupt before the DMA position in memory has been updated. We
	// round it, so we still get the right buffer.
	uint32 dmaPosition = stream->use_dma_position
		? controller->stream_positions[index * 2]
		: stream->Read32(HDAC_STREAM_POSITION);
	uint32 bufferIndex = ((dmaPosition + stream->buffer_size / 2)
		/ stream->buffer_size) % stream->num_buffers;

	// get the current recording/playing position and the system time
	uint32 linkBytePosition = stream->Read32(HDAC_STREAM_POSITION);
	bigtime_t now = system_time();

	// compute the frame position for the byte position
	uint32 linkFramePosition = 0;
	while (linkBytePosition >= stream->buffer_size) {
		linkFramePosition += stream->buffer_length;
		linkBytePosition -= stream->buffer_size;
	}
	linkFramePosition += std::min(
		linkBytePosition / (stream->num_channels * stream->sample_size),
		stream->buffer_length);

	// compute the number of frames processed since the previous interrupt
	int32 framesProcessed = (int32)linkFramePosition
		- (int32)stream->last_link_frame_position;
	if (framesProcessed < 0)
		framesProcessed += stream->num_buffers * stream->buffer_length;
	stream->last_link_frame_position = linkFramePosition;

	// update stream playing/recording state and notify buffer_exchange()
	acquire_spinlock(&stream->lock);

	if (bufferIndex == (stream->buffer_cycle + 1) % stream->num_buffers)
		stream->incorrect_position_count = 0;
	else
		stream->incorrect_position_count++;

	stream->real_time = now;
	stream->frames_count += framesProcessed;
	stream->buffer_cycle = bufferIndex;

	release_spinlock(&stream->lock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (controller->report_playing) {
		controller->report_playing = false;
		dprintf("hda: the sound runs again after the sleep\n");
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	release_sem_etc(stream->ready_sem != 0
		? stream->ready_sem : controller->buffer_ready_sem, 1,
		B_DO_NOT_RESCHEDULE);
	// SPDX-SnippetEnd

	return true;
}


static int32
hda_interrupt_handler(hda_controller* controller)
{
	int32 handled = B_HANDLED_INTERRUPT;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Other devices can have the same interrupt.
	if (atomic_get(&controller->power) == HDA_ASLEEP)
		return B_UNHANDLED_INTERRUPT;
	// SPDX-SnippetEnd

	// Check if this interrupt is ours
	uint32 intrStatus = controller->Read32(HDAC_INTR_STATUS);
	if ((intrStatus & INTR_STATUS_GLOBAL) == 0)
		return B_UNHANDLED_INTERRUPT;

	// Controller or stream related?
	if (intrStatus & INTR_STATUS_CONTROLLER) {
		uint8 rirbStatus = controller->Read8(HDAC_RIRB_STATUS);
		uint8 corbStatus = controller->Read8(HDAC_CORB_STATUS);

		// Check for incoming responses
		if (rirbStatus) {
			controller->Write8(HDAC_RIRB_STATUS, rirbStatus);

			if ((rirbStatus & RIRB_STATUS_RESPONSE) != 0) {
				uint16 writePos = (controller->Read16(HDAC_RIRB_WRITE_POS) + 1)
					% controller->rirb_length;

				for (; controller->rirb_read_pos != writePos;
						controller->rirb_read_pos = next_rirb(controller)) {
					uint32 response = current_rirb(controller).response;
					uint32 responseFlags = current_rirb(controller).flags;
					uint32 cad = responseFlags & RESPONSE_FLAGS_CODEC_MASK;
					hda_codec* codec = controller->codecs[cad];

					if (codec == NULL) {
						dprintf("hda: Response for unknown codec %" B_PRIu32
							": %08" B_PRIx32 "/%08" B_PRIx32 "\n", cad,
							response, responseFlags);
						continue;
					}

					if ((responseFlags & RESPONSE_FLAGS_UNSOLICITED) != 0) {
						dprintf("hda: Unsolicited response: %08" B_PRIx32
							"/%08" B_PRIx32 "\n", response, responseFlags);
						codec->unsol_responses[codec->unsol_response_write++] =
							response;
						codec->unsol_response_write %= MAX_CODEC_UNSOL_RESPONSES;
						release_sem_etc(codec->unsol_response_sem, 1,
							B_DO_NOT_RESCHEDULE);
						handled = B_INVOKE_SCHEDULER;
						continue;
					}
					if (codec->response_count >= MAX_CODEC_RESPONSES) {
						dprintf("hda: too many responses received for codec %"
							B_PRIu32 ": %08" B_PRIx32 "/%08" B_PRIx32 "!\n",
							cad, response, responseFlags);
						continue;
					}

					// Store response in codec
					codec->responses[codec->response_count++] = response;
					release_sem_etc(codec->response_sem, 1, B_DO_NOT_RESCHEDULE);
					handled = B_INVOKE_SCHEDULER;
				}
			}

			if ((rirbStatus & RIRB_STATUS_OVERRUN) != 0)
				dprintf("hda: RIRB Overflow\n");
		}

		// Check for sending errors
		if (corbStatus) {
			controller->Write8(HDAC_CORB_STATUS, corbStatus);

			if ((corbStatus & CORB_STATUS_MEMORY_ERROR) != 0)
				dprintf("hda: CORB Memory Error!\n");
		}
	}

	if ((intrStatus & INTR_STATUS_STREAM_MASK) != 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// hda_stream_delete() takes a stream out of streams[] under this lock
		// before it frees it
		acquire_spinlock(&controller->interrupt_lock);
		// SPDX-SnippetEnd
		for (uint32 index = 0; index < HDA_MAX_STREAMS; index++) {
			if ((intrStatus & (1 << index)) != 0) {
				if (controller->streams[index]) {
					if (stream_handle_interrupt(controller,
							controller->streams[index], index)) {
						handled = B_INVOKE_SCHEDULER;
					}
				} else {
					dprintf("hda: Stream interrupt for unconfigured stream "
						"%" B_PRIu32 "!\n", index);
				}
			}
		}
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		release_spinlock(&controller->interrupt_lock);
		// SPDX-SnippetEnd
	}

	// NOTE: See HDA001 => CIS/GIS cannot be cleared!

	return handled;
}


static status_t
reset_controller(hda_controller* controller)
{
	uint32 control = controller->Read32(HDAC_GLOBAL_CONTROL);
	if ((control & GLOBAL_CONTROL_RESET) != 0) {
		controller->Write32(HDAC_INTR_CONTROL, 0);

		// stop streams

		for (uint32 i = 0; i < controller->num_input_streams; i++) {
			controller->Write8(HDAC_STREAM_CONTROL0 + HDAC_STREAM_BASE
				+ HDAC_INPUT_STREAM_OFFSET(controller, i), 0);
			controller->Write8(HDAC_STREAM_STATUS + HDAC_STREAM_BASE
				+ HDAC_INPUT_STREAM_OFFSET(controller, i), 0);
		}
		for (uint32 i = 0; i < controller->num_output_streams; i++) {
			controller->Write8(HDAC_STREAM_CONTROL0 + HDAC_STREAM_BASE
				+ HDAC_OUTPUT_STREAM_OFFSET(controller, i), 0);
			controller->Write8(HDAC_STREAM_STATUS + HDAC_STREAM_BASE
				+ HDAC_OUTPUT_STREAM_OFFSET(controller, i), 0);
		}
		for (uint32 i = 0; i < controller->num_bidir_streams; i++) {
			controller->Write8(HDAC_STREAM_CONTROL0 + HDAC_STREAM_BASE
				+ HDAC_BIDIR_STREAM_OFFSET(controller, i), 0);
			controller->Write8(HDAC_STREAM_STATUS + HDAC_STREAM_BASE
				+ HDAC_BIDIR_STREAM_OFFSET(controller, i), 0);
		}

		// stop DMA
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const auto isZero = [controller](uint32 reg) {
			return wait_for_bits<8>(controller, reg, ~0, false);
		};
		if (r5_hda_stop_commands(controller, isZero) != B_OK) {
			dprintf("hda: unable to stop dma\n");
			return B_BUSY;
		}
		// SPDX-SnippetEnd

		// reset DMA position buffer
		controller->Write32(HDAC_DMA_POSITION_BASE_LOWER, 0);
		controller->Write32(HDAC_DMA_POSITION_BASE_UPPER, 0);

		control = controller->Read32(HDAC_GLOBAL_CONTROL);
	}

	// Set reset bit - it must be asserted for at least 100us
	controller->Write32(HDAC_GLOBAL_CONTROL, control & ~GLOBAL_CONTROL_RESET);
	if (!wait_for_bits<32>(controller, HDAC_GLOBAL_CONTROL,
			GLOBAL_CONTROL_RESET, false)) {
		dprintf("hda: unable to reset controller\n");
		return B_BUSY;
	}

	// Wait for codec PLL to lock at least 100us, section 5.5.1.2
	snooze(1000);

	// Unset reset bit

	control = controller->Read32(HDAC_GLOBAL_CONTROL);
	controller->Write32(HDAC_GLOBAL_CONTROL, control | GLOBAL_CONTROL_RESET);
	if (!wait_for_bits<32>(controller, HDAC_GLOBAL_CONTROL,
			GLOBAL_CONTROL_RESET, true)) {
		dprintf("hda: unable to exit reset\n");
		return B_BUSY;
	}

	// Wait for codecs to finish their own reset (apparently needs more
	// time than documented in the specs)
	snooze(1000);

	// Enable unsolicited responses
	control = controller->Read32(HDAC_GLOBAL_CONTROL);
	controller->Write32(HDAC_GLOBAL_CONTROL,
		control | GLOBAL_CONTROL_UNSOLICITED);

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The controller's device in the DMA layer, translated if the kernel
	settings say "iommu_translate hda". Called with the controller reset,
	before it gets its first address. Without the layer the addresses stay
	physical; an error from request_translation() leaves it in pass-through.
*/
static void
hda_dma_start(hda_controller* controller)
{
	if (controller->dma != NULL)
		return;
	if (get_module(B_DMA_MODULE_NAME, (module_info**)&controller->dma)
			!= B_OK) {
		controller->dma = NULL;
		return;
	}

	const pci_info& info = controller->pci_info;
	if (controller->dma->get_pci_device(0, info.bus, info.device,
			info.function, &controller->dmaDevice) != B_OK) {
		controller->dmaDevice = NULL;
		put_module(B_DMA_MODULE_NAME);
		controller->dma = NULL;
		return;
	}
	controller->dma->request_translation(controller->dmaDevice, "hda");

	dma_device_info dmaInfo;
	dmaInfo.size = sizeof(dmaInfo);
	if (controller->dma->get_device_info(controller->dmaDevice, &dmaInfo)
			== B_OK) {
		dprintf("hda: DMA device %02x:%02x.%x, %s\n", dmaInfo.pci_bus,
			dmaInfo.pci_device, dmaInfo.pci_function,
			dmaInfo.mode == B_DMA_TRANSLATED ? "translated"
				: dmaInfo.mode == B_DMA_PASS_THROUGH ? "pass-through"
				: "no IOMMU");
	}
}


//! After every area of the controller is unmapped and freed.
static void
hda_dma_stop(hda_controller* controller)
{
	if (controller->dma == NULL)
		return;
	controller->dma->put_device(controller->dmaDevice);
	controller->dmaDevice = NULL;
	put_module(B_DMA_MODULE_NAME);
	controller->dma = NULL;
}


/*!	The device address of a contiguous \a area at \a physical. The
	controller reads and writes it (CORB, RIRB, positions, buffers, BDL).
	On an error the caller still owns the area.
*/
static status_t
hda_dma_map_area(hda_controller* controller, area_id area,
	phys_addr_t physical, phys_addr_t* _deviceAddress)
{
	if (controller->dmaDevice == NULL) {
		*_deviceAddress = physical;
		return B_OK;
	}

	area_info info;
	status_t status = get_area_info(area, &info);
	if (status != B_OK)
		return status;

	generic_addr_t deviceAddress;
	status = controller->dma->map_physical(controller->dmaDevice, physical,
		info.size, B_DMA_IO | B_READ_DEVICE, &deviceAddress);
	if (status != B_OK) {
		dprintf("hda: cannot map %s: %s\n", info.name, strerror(status));
		return status;
	}
	*_deviceAddress = deviceAddress;
	return B_OK;
}


//! Unmaps an area of hda_dma_map_area() and deletes it.
static void
hda_dma_delete_area(hda_controller* controller, area_id area,
	phys_addr_t deviceAddress)
{
	if (area < 0)
		return;
	if (controller->dmaDevice != NULL) {
		area_info info;
		if (get_area_info(area, &info) == B_OK) {
			controller->dma->unmap_physical(controller->dmaDevice,
				deviceAddress, info.size);
		}
	}
	delete_area(area);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Lets the controller use the CORB, the RIRB and the position buffer, which
	exist. After a reset, also the one that a sleep is. (Was part of
	init_corb_rirb_pos() in Haiku.)
*/
static status_t
start_corb_rirb_pos(hda_controller* controller, uint32 quirks)
{
	controller->ReadModifyWrite8(HDAC_CORB_SIZE, HDAC_CORB_SIZE_MASK,
		controller->corb_length == 256 ? CORB_SIZE_256_ENTRIES
			: controller->corb_length == 16 ? CORB_SIZE_16_ENTRIES
			: CORB_SIZE_2_ENTRIES);
	controller->ReadModifyWrite8(HDAC_RIRB_SIZE, HDAC_RIRB_SIZE_MASK,
		controller->rirb_length == 256 ? RIRB_SIZE_256_ENTRIES
			: controller->rirb_length == 16 ? RIRB_SIZE_16_ENTRIES
			: RIRB_SIZE_2_ENTRIES);

	const phys_addr_t corb = controller->corb_rirb_pos_dma;
	const phys_addr_t rirb = corb
		+ ((addr_t)controller->rirb - (addr_t)controller->corb);
	const phys_addr_t positions = corb
		+ ((addr_t)controller->stream_positions - (addr_t)controller->corb);
	controller->Write32(HDAC_CORB_BASE_LOWER, (uint32)corb);
	controller->Write32(HDAC_RIRB_BASE_LOWER, (uint32)rirb);
	controller->Write32(HDAC_DMA_POSITION_BASE_LOWER, (uint32)positions);
	if (controller->is_64_bit) {
		controller->Write32(HDAC_CORB_BASE_UPPER,
			(uint32)((uint64)corb >> 32));
		controller->Write32(HDAC_RIRB_BASE_UPPER,
			(uint32)((uint64)rirb >> 32));
		controller->Write32(HDAC_DMA_POSITION_BASE_UPPER,
			(uint32)((uint64)positions >> 32));
	}

	controller->ReadModifyWrite16(HDAC_CORB_WRITE_POS,
		HDAC_CORB_WRITE_POS_MASK, 0);

	// Reset CORB read pointer. Preseve bits marked as RsvdP.
	// After setting the reset bit, we must wait for the hardware
	// to acknowledge it, then manually unset it and wait for that
	// to be acknowledged as well.
	uint16 corbReadPointer = controller->Read16(HDAC_CORB_READ_POS);

	corbReadPointer |= CORB_READ_POS_RESET;
	controller->Write16(HDAC_CORB_READ_POS, corbReadPointer);
	if (!wait_for_bits<16>(controller, HDAC_CORB_READ_POS, CORB_READ_POS_RESET,
			true)) {
		dprintf("hda: CORB read pointer reset not acknowledged\n");

		// According to HDA spec v1.0a ch3.3.21, software must read the
		// bit as 1 to verify that the reset completed, but not all HDA
		// controllers follow that...
		if ((quirks & HDA_QUIRK_NO_CORBRP_RESET_ACK) == 0)
			return B_BUSY;
	}

	corbReadPointer &= ~CORB_READ_POS_RESET;
	controller->Write16(HDAC_CORB_READ_POS, corbReadPointer);
	if (!wait_for_bits<16>(controller, HDAC_CORB_READ_POS, CORB_READ_POS_RESET,
			false)) {
		dprintf("hda: CORB read pointer reset failed\n");
		return B_BUSY;
	}

	// Reset RIRB write pointer
	controller->ReadModifyWrite16(HDAC_RIRB_WRITE_POS,
		RIRB_WRITE_POS_RESET, RIRB_WRITE_POS_RESET);

	// Generate interrupt for every response
	controller->ReadModifyWrite16(HDAC_RESPONSE_INTR_COUNT,
		HDAC_RESPONSE_INTR_COUNT_MASK, 1);

	// Setup cached read/write indices
	controller->rirb_read_pos = 1;
	controller->corb_write_pos = 0;
	controller->silences = 0;

	// Gentlemen, start your engines...
	controller->ReadModifyWrite8(HDAC_CORB_CONTROL,
		HDAC_CORB_CONTROL_MASK,
		CORB_CONTROL_RUN | CORB_CONTROL_MEMORY_ERROR_INTR);
	controller->ReadModifyWrite8(HDAC_RIRB_CONTROL,
		HDAC_RIRB_CONTROL_MASK,
		RIRB_CONTROL_DMA_ENABLE | RIRB_CONTROL_OVERRUN_INTR
		| RIRB_CONTROL_RESPONSE_INTR);

	return B_OK;
}
// SPDX-SnippetEnd


/*! Allocates and initializes the Command Output Ring Buffer (CORB), and
	Response Input Ring Buffer (RIRB) to the maximum supported size, and also
	the DMA position buffer.

	Programs the controller hardware to make use of these buffers (the DMA
	positioning is actually enabled in hda_stream_setup_buffers()).
*/
static status_t
init_corb_rirb_pos(hda_controller* controller, uint32 quirks)
{
	// Determine and set size of CORB
	uint8 corbSize = controller->Read8(HDAC_CORB_SIZE);
	if ((corbSize & CORB_SIZE_CAP_256_ENTRIES) != 0) {
		controller->corb_length = 256;
		controller->ReadModifyWrite8(
			HDAC_CORB_SIZE, HDAC_CORB_SIZE_MASK,
			CORB_SIZE_256_ENTRIES);
	} else if (corbSize & CORB_SIZE_CAP_16_ENTRIES) {
		controller->corb_length = 16;
		controller->ReadModifyWrite8(
			HDAC_CORB_SIZE, HDAC_CORB_SIZE_MASK,
			CORB_SIZE_16_ENTRIES);
	} else if (corbSize & CORB_SIZE_CAP_2_ENTRIES) {
		controller->corb_length = 2;
		controller->ReadModifyWrite8(
			HDAC_CORB_SIZE, HDAC_CORB_SIZE_MASK,
			CORB_SIZE_2_ENTRIES);
	}

	// Determine and set size of RIRB
	uint8 rirbSize = controller->Read8(HDAC_RIRB_SIZE);
	if (rirbSize & RIRB_SIZE_CAP_256_ENTRIES) {
		controller->rirb_length = 256;
		controller->ReadModifyWrite8(
			HDAC_RIRB_SIZE, HDAC_RIRB_SIZE_MASK,
			RIRB_SIZE_256_ENTRIES);
	} else if (rirbSize & RIRB_SIZE_CAP_16_ENTRIES) {
		controller->rirb_length = 16;
		controller->ReadModifyWrite8(
			HDAC_RIRB_SIZE, HDAC_RIRB_SIZE_MASK,
			RIRB_SIZE_16_ENTRIES);
	} else if (rirbSize & RIRB_SIZE_CAP_2_ENTRIES) {
		controller->rirb_length = 2;
		controller->ReadModifyWrite8(
			HDAC_RIRB_SIZE, HDAC_RIRB_SIZE_MASK,
			RIRB_SIZE_2_ENTRIES);
	}

	// Determine rirb offset in memory and total size of corb+alignment+rirb
	uint32 rirbOffset = ALIGN(controller->corb_length * sizeof(corb_t), 128);
	uint32 posOffset = ALIGN(rirbOffset
		+ controller->rirb_length * sizeof(rirb_t), 128);
	uint8 posSize = 8 * (controller->num_input_streams
		+ controller->num_output_streams + controller->num_bidir_streams);

	uint32 memSize = PAGE_ALIGN(posOffset + posSize);

	// Allocate memory area
	controller->corb_rirb_pos_area = create_area("hda corb/rirb/pos",
		(void**)&controller->corb, B_ANY_KERNEL_ADDRESS, memSize,
		controller->is_64_bit ? B_CONTIGUOUS : B_32_BIT_CONTIGUOUS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	if (controller->corb_rirb_pos_area < 0)
		return controller->corb_rirb_pos_area;

	// Rirb is after corb+aligment
	controller->rirb = (rirb_t*)(((uint8*)controller->corb) + rirbOffset);

	physical_entry pe;
	status_t status = get_memory_map(controller->corb, memSize, &pe, 1);
	if (status != B_OK) {
		delete_area(controller->corb_rirb_pos_area);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		controller->corb_rirb_pos_area = B_ERROR;
		// SPDX-SnippetEnd
		return status;
	}

	if (!controller->dma_snooping) {
		vm_set_area_memory_type(controller->corb_rirb_pos_area,
			pe.address, B_UNCACHED_MEMORY);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The controller gets the device address (DMA.h); the memory type
	// above stays a property of the physical memory.
	phys_addr_t dmaAddress;
	status = hda_dma_map_area(controller, controller->corb_rirb_pos_area,
		pe.address, &dmaAddress);
	if (status != B_OK) {
		delete_area(controller->corb_rirb_pos_area);
		controller->corb_rirb_pos_area = B_ERROR;
		return status;
	}
	controller->corb_rirb_pos_dma = dmaAddress;

	// SPDX-SnippetEnd

	controller->stream_positions = (uint32*)
		((uint8*)controller->corb + posOffset);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return start_corb_rirb_pos(controller, quirks);
	// SPDX-SnippetEnd
}


//	#pragma mark - public stream functions


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! The stream is stopped. (Was twice in Haiku.)
void
hda_stream_free_buffers(hda_stream* stream)
{
	if (stream->buffer_area >= 0) {
		hda_dma_delete_area(stream->controller, stream->buffer_area,
			stream->physical_buffers[0]);
		stream->buffer_area = B_ERROR;
	}

	if (stream->buffer_descriptors_area >= 0) {
		hda_dma_delete_area(stream->controller,
			stream->buffer_descriptors_area,
			stream->physical_buffer_descriptors);
		stream->buffer_descriptors_area = B_ERROR;
	}
}
// SPDX-SnippetEnd


void
hda_stream_delete(hda_stream* stream)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// The interrupt handler must not find it anymore.
	hda_controller* controller = stream->controller;
	for (uint32 index = 0; index < HDA_MAX_STREAMS; index++) {
		if (controller->streams[index] == stream) {
			cpu_status state = disable_interrupts();
			acquire_spinlock(&controller->interrupt_lock);
			controller->streams[index] = NULL;
			release_spinlock(&controller->interrupt_lock);
			restore_interrupts(state);
		}
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The stream was stopped and the controller reset (hda_hw_uninit()).
	hda_stream_free_buffers(stream);
	// SPDX-SnippetEnd

	free(stream);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
/*!	Whether the codec only plays through digital converters, like the display
	audio codec of a graphics card (hda_audio_group_get_widgets() takes
	digital converters only when there are no analog ones).
*/
static bool
codec_is_display_audio(hda_codec* codec)
{
	hda_audio_group* audioGroup = codec->audio_groups[0];
	hda_stream* stream = audioGroup->playback_stream;
	if (stream == NULL || stream->num_io_widgets == 0)
		return false;

	hda_widget* widget = hda_audio_group_get_widget(audioGroup,
		stream->io_widgets[0]);
	return widget != NULL
		&& (widget->capabilities.audio & AUDIO_CAP_DIGITAL) != 0;
}
// SPDX-SnippetEnd


hda_stream*
hda_stream_new(hda_audio_group* audioGroup, int type)
{
	hda_controller* controller = audioGroup->codec->controller;

	hda_stream* stream = (hda_stream*)calloc(1, sizeof(hda_stream));
	if (stream == NULL)
		return NULL;

	stream->buffer_area = B_ERROR;
	stream->buffer_descriptors_area = B_ERROR;
	stream->type = type;
	stream->controller = controller;
	stream->incorrect_position_count = 0;
	stream->use_dma_position = true;

	switch (type) {
		case STREAM_PLAYBACK:
			stream->id = 1;
			stream->offset = HDAC_OUTPUT_STREAM_OFFSET(controller, 0);
			break;

		case STREAM_RECORD:
			stream->id = 2;
			stream->offset = HDAC_INPUT_STREAM_OFFSET(controller, 0);
			break;

		default:
			dprintf("%s: Unknown stream type %d!\n", __func__, type);
			free(stream);
			return NULL;
	}

	// find I/O and Pin widgets for this stream

	if (hda_audio_group_get_widgets(audioGroup, stream) == B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// The controller's stream interrupts are routed once it is known
		// which codec the device plays through (see hda_hw_init()): with two
		// codecs on the link, the streams of the last one must not take them
		// over, or the other one gets no interrupts, which means no sound.
		// SPDX-SnippetEnd
		return stream;
	}

	dprintf("hda: hda_audio_group_get_widgets failed for %s stream\n",
		type == STREAM_PLAYBACK ? "playback" : "record");

	free(stream);
	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The register is for all streams, and two of them can start at the same time.
	(Was without a lock in Haiku, which has one device for each controller.)
*/
static void
route_interrupt(hda_controller* controller, hda_stream* stream, bool on)
{
	InterruptsSpinLocker locker(controller->interrupt_lock);
	const uint32 bit = 1u << (stream->offset / HDAC_STREAM_SIZE);
	const uint32 control = controller->Read32(HDAC_INTR_CONTROL);
	controller->Write32(HDAC_INTR_CONTROL, on ? control | bit : control & ~bit);
}
// SPDX-SnippetEnd


/*!	Starts a stream's DMA engine, and enables generating and receiving
	interrupts for this stream.
*/
status_t
hda_stream_start(hda_controller* controller, hda_stream* stream)
{
	dprintf("hda_stream_start() offset %" B_PRIx32 "\n", stream->offset);

	stream->frames_count = 0;
	stream->last_link_frame_position = 0;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// A completion from the previous run can still be pending. If the
	// interrupt arrives after running is set, it would wake buffer_exchange()
	// before the new stream has completed a buffer.
	stream->Write8(HDAC_STREAM_STATUS, STATUS_BUFFER_COMPLETED
		| STATUS_FIFO_ERROR | STATUS_DESCRIPTOR_ERROR);
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	route_interrupt(controller, stream, true);
	// SPDX-SnippetEnd
	stream->Write8(HDAC_STREAM_CONTROL0, stream->Read8(HDAC_STREAM_CONTROL0)
		| CONTROL0_BUFFER_COMPLETED_INTR | CONTROL0_FIFO_ERROR_INTR
		| CONTROL0_DESCRIPTOR_ERROR_INTR | CONTROL0_RUN);

	if (!wait_for_bits<8>(stream, HDAC_STREAM_CONTROL0, CONTROL0_RUN, true)) {
		dprintf("hda: unable to start stream\n");
		return B_BUSY;
	}

	stream->running = true;
	return B_OK;
}


/*!	Stops the stream's DMA engine, and turns off interrupts for this
	stream.
*/
status_t
hda_stream_stop(hda_controller* controller, hda_stream* stream)
{
	dprintf("hda_stream_stop()\n");
	stream->Write8(HDAC_STREAM_CONTROL0, stream->Read8(HDAC_STREAM_CONTROL0)
		& ~(CONTROL0_BUFFER_COMPLETED_INTR | CONTROL0_FIFO_ERROR_INTR
			| CONTROL0_DESCRIPTOR_ERROR_INTR | CONTROL0_RUN));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	route_interrupt(controller, stream, false);
	// SPDX-SnippetEnd

	if (!wait_for_bits<8>(stream, HDAC_STREAM_CONTROL0, CONTROL0_RUN, false)) {
		dprintf("hda: unable to stop stream\n");
		return B_BUSY;
	}

	stream->running = false;
	return B_OK;
}


/*! Runs a stream through a reset cycle.
*/
status_t
hda_stream_reset(hda_stream* stream)
{
	if (stream->running)
		hda_stream_stop(stream->controller, stream);

	stream->Write8(HDAC_STREAM_CONTROL0,
		stream->Read8(HDAC_STREAM_CONTROL0) | CONTROL0_RESET);
	if (!wait_for_bits<8>(stream, HDAC_STREAM_CONTROL0, CONTROL0_RESET, true)) {
		dprintf("hda: unable to start stream reset\n");
		return B_BUSY;
	}

	stream->Write8(HDAC_STREAM_CONTROL0,
		stream->Read8(HDAC_STREAM_CONTROL0) & ~CONTROL0_RESET);
	if (!wait_for_bits<8>(stream, HDAC_STREAM_CONTROL0, CONTROL0_RESET, false))
	{
		dprintf("hda: unable to stop stream reset\n");
		return B_BUSY;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Tells the controller about the buffers of a stream that is stopped. (Was
	part of hda_stream_setup_buffers() in Haiku.)
*/
static void
program_stream(hda_stream* stream)
{
	stream->Write16(HDAC_STREAM_FORMAT, stream->format);
	stream->Write32(HDAC_STREAM_BUFFERS_BASE_LOWER,
		(uint32)stream->physical_buffer_descriptors);
	if (stream->controller->is_64_bit) {
		stream->Write32(HDAC_STREAM_BUFFERS_BASE_UPPER,
			(uint32)((uint64)stream->physical_buffer_descriptors >> 32));
	}

	stream->Write16(HDAC_STREAM_LAST_VALID, stream->num_buffers - 1);
	// total cyclic buffer size in _bytes_
	stream->Write32(HDAC_STREAM_BUFFER_SIZE,
		stream->buffer_size * stream->num_buffers);
	stream->Write8(HDAC_STREAM_CONTROL2, stream->id << CONTROL2_STREAM_SHIFT);

	stream->controller->Write32(HDAC_DMA_POSITION_BASE_LOWER,
		stream->controller->Read32(HDAC_DMA_POSITION_BASE_LOWER)
		| DMA_POSITION_ENABLED);
}


/*!	Stops a stream for certain, with a reset when it has to be. After an error the
	controller may still use its buffers.
*/
status_t
hda_stream_halt(hda_stream* stream)
{
	if (hda_stream_stop(stream->controller, stream) == B_OK)
		return B_OK;
	status_t status = hda_stream_reset(stream);
	if (status == B_OK)
		stream->running = false;
	return status;
}


/*!	The stream goes away, but the controller may still use its buffers: they stay
	until it was reset (hda_hw_uninit()).
*/
void
hda_stream_leave_buffers(hda_stream* stream)
{
	hda_left_buffers& left
		= stream->controller->left_buffers[stream->offset / HDAC_STREAM_SIZE];
	left.area = stream->buffer_area;
	left.address = stream->physical_buffers[0];
	left.descriptors_area = stream->buffer_descriptors_area;
	left.descriptors_address = stream->physical_buffer_descriptors;
	stream->buffer_area = B_ERROR;
	stream->buffer_descriptors_area = B_ERROR;
}


//! The controller was reset.
static void
free_left_buffers(hda_controller* controller)
{
	for (hda_left_buffers& left : controller->left_buffers) {
		if (left.area > 0)
			hda_dma_delete_area(controller, left.area, left.address);
		if (left.descriptors_area > 0) {
			hda_dma_delete_area(controller, left.descriptors_area,
				left.descriptors_address);
		}
		memset(&left, 0, sizeof(left));
	}
}


status_t
hda_stream_prepare(hda_stream* stream)
{
	status_t status = hda_stream_reset(stream);
	if (status == B_OK)
		program_stream(stream);
	return status;
}
// SPDX-SnippetEnd


status_t
hda_stream_setup_buffers(hda_audio_group* audioGroup, hda_stream* stream,
	const char* desc)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The one of a screen has a place in the controller only while it plays.
	// One that does not stop keeps its buffers.
	if (audioGroup->offer == NULL && hda_stream_reset(stream) != B_OK
		&& stream->buffer_area >= 0) {
		return B_BUSY;
	}
	// SPDX-SnippetEnd

	// Clear previously allocated memory
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The reset above stopped the stream: its addresses can go.
	hda_stream_free_buffers(stream);
	// SPDX-SnippetEnd

	// Find out stream format and sample rate
	uint16 format = (stream->num_channels - 1) & 0xf;
	switch (stream->sample_format) {
		case B_FMT_8BIT_S:	format |= FORMAT_8BIT; stream->bps = 8; break;
		case B_FMT_16BIT:	format |= FORMAT_16BIT; stream->bps = 16; break;
		case B_FMT_20BIT:	format |= FORMAT_20BIT; stream->bps = 20; break;
		case B_FMT_24BIT:	format |= FORMAT_24BIT; stream->bps = 24; break;
		case B_FMT_32BIT:	format |= FORMAT_32BIT; stream->bps = 32; break;

		default:
			dprintf("hda: Invalid sample format: 0x%" B_PRIx32 "\n",
				stream->sample_format);
			break;
	}

	for (uint32 index = 0; index < sizeof(kRates) / sizeof(kRates[0]); index++) {
		if (kRates[index].multi_rate == stream->sample_rate) {
			format |= kRates[index].hw_rate;
			stream->rate = kRates[index].rate;
			break;
		}
	}

	// Calculate size of buffer (aligned to 128 bytes)
	stream->buffer_size = ALIGN(stream->buffer_length * stream->num_channels
		* stream->sample_size, 128);

	dprintf("hda: sample size %" B_PRIu32 ", num channels %" B_PRIu32 ", "
		"buffer length %" B_PRIu32 "\n", stream->sample_size,
		stream->num_channels, stream->buffer_length);
	dprintf("hda: %s: setup stream %" B_PRIu32 ": SR=%" B_PRIu32 ", SF=%"
		B_PRIu32 " F=0x%x (0x%" B_PRIx32 ")\n", __func__, stream->id,
		stream->rate, stream->bps, format, stream->sample_format);

	// Calculate total size of all buffers (aligned to size of B_PAGE_SIZE)
	uint32 alloc = stream->buffer_size * stream->num_buffers;
	alloc = PAGE_ALIGN(alloc);

	// Allocate memory for buffers
	uint8* buffer;
	stream->buffer_area = create_area("hda buffers", (void**)&buffer,
		B_ANY_KERNEL_ADDRESS, alloc,
		stream->controller->is_64_bit ? B_CONTIGUOUS : B_32_BIT_CONTIGUOUS,
		B_READ_AREA | B_WRITE_AREA);
	if (stream->buffer_area < B_OK)
		return stream->buffer_area;

	// Get the physical address of memory
	physical_entry pe;
	status_t status = get_memory_map(buffer, alloc, &pe, 1);
	if (status != B_OK) {
		delete_area(stream->buffer_area);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		stream->buffer_area = B_ERROR;
		// SPDX-SnippetEnd
		return status;
	}

	phys_addr_t bufferPhysicalAddress = pe.address;

	if (!stream->controller->dma_snooping) {
		vm_set_area_memory_type(stream->buffer_area,
			bufferPhysicalAddress, B_UNCACHED_MEMORY);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// From here on the buffers are known by their device address.
	status = hda_dma_map_area(stream->controller, stream->buffer_area,
		bufferPhysicalAddress, &bufferPhysicalAddress);
	if (status != B_OK) {
		delete_area(stream->buffer_area);
		stream->buffer_area = B_ERROR;
		return status;
	}
	// SPDX-SnippetEnd

	dprintf("hda: %s(%s): Allocated %" B_PRIu32 " bytes for %" B_PRIu32
		" buffers\n", __func__, desc, alloc, stream->num_buffers);

	// Store pointers (both virtual/physical)
	for (uint32 index = 0; index < stream->num_buffers; index++) {
		stream->buffers[index] = buffer + (index * stream->buffer_size);
		stream->physical_buffers[index] = bufferPhysicalAddress
			+ (index * stream->buffer_size);
	}

	// Now allocate BDL for buffer range
	uint32 bdlCount = stream->num_buffers;
	alloc = bdlCount * sizeof(bdl_entry_t);
	alloc = PAGE_ALIGN(alloc);

	bdl_entry_t* bufferDescriptors;
	stream->buffer_descriptors_area = create_area("hda buffer descriptors",
		(void**)&bufferDescriptors, B_ANY_KERNEL_ADDRESS, alloc,
		stream->controller->is_64_bit ? B_CONTIGUOUS : B_32_BIT_CONTIGUOUS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Each error unmaps what it gives back, and leaves no area id behind
	// for the next call or hda_stream_delete() to delete a second time.
	if (stream->buffer_descriptors_area < B_OK) {
		status = stream->buffer_descriptors_area;
		hda_dma_delete_area(stream->controller, stream->buffer_area,
			stream->physical_buffers[0]);
		stream->buffer_area = B_ERROR;
		stream->buffer_descriptors_area = B_ERROR;
		return status;
	}

	// Get the physical address of memory
	status = get_memory_map(bufferDescriptors, alloc, &pe, 1);
	if (status == B_OK && !stream->controller->dma_snooping) {
		vm_set_area_memory_type(stream->buffer_descriptors_area,
			pe.address, B_UNCACHED_MEMORY);
	}
	if (status == B_OK) {
		status = hda_dma_map_area(stream->controller,
			stream->buffer_descriptors_area, pe.address,
			&stream->physical_buffer_descriptors);
	}
	if (status != B_OK) {
		hda_dma_delete_area(stream->controller, stream->buffer_area,
			stream->physical_buffers[0]);
		delete_area(stream->buffer_descriptors_area);
		stream->buffer_area = B_ERROR;
		stream->buffer_descriptors_area = B_ERROR;
		return status;
	}
	// SPDX-SnippetEnd

	dprintf("hda: %s(%s): Allocated %" B_PRIu32 " bytes for %" B_PRIu32
		" BDLEs\n", __func__, desc, alloc, bdlCount);

	// Setup buffer descriptor list (BDL) entries
	uint32 fragments = 0;
	for (uint32 index = 0; index < stream->num_buffers;
			index++, bufferDescriptors++) {
		bufferDescriptors->lower = (uint32)stream->physical_buffers[index];
		bufferDescriptors->upper
			= (uint32)((uint64)stream->physical_buffers[index] >> 32);
		fragments++;
		bufferDescriptors->length = stream->buffer_size;
		bufferDescriptors->ioc = 1;
			// we want an interrupt after every buffer
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	stream->format = format;
	if (audioGroup->offer != NULL)
		return B_OK;
	program_stream(stream);
	// SPDX-SnippetEnd

	dprintf("hda: stream: %" B_PRIu32 " fifo size: %d num_io_widgets: %"
		B_PRIu32 "\n", stream->id, stream->Read16(HDAC_STREAM_FIFO_SIZE),
		stream->num_io_widgets);
	dprintf("hda: widgets: ");

	hda_codec* codec = audioGroup->codec;
	uint32 channelNum = 0;
	for (uint32 i = 0; i < stream->num_io_widgets; i++) {
		corb_t verb[2];
		verb[0] = MAKE_VERB(codec->addr, stream->io_widgets[i],
			VID_SET_CONVERTER_FORMAT, format);
		uint32 val = stream->id << 4;
		if (channelNum < stream->num_channels)
			val |= channelNum;
		else
			val = 0;
		verb[1] = MAKE_VERB(codec->addr, stream->io_widgets[i],
			VID_SET_CONVERTER_STREAM_CHANNEL, val);

		uint32 response[2];
		hda_send_verbs(codec, verb, response, 2);
		//channelNum += 2; // TODO stereo widget ? Every output gets the same stream for now
		dprintf("%" B_PRIu32 " ", stream->io_widgets[i]);

		hda_widget* widget = hda_audio_group_get_widget(audioGroup,
			stream->io_widgets[i]);
		if ((widget->capabilities.audio & AUDIO_CAP_DIGITAL) != 0) {
			// The format was already written with SET_CONVERTER_FORMAT.
			// This register enables the converter. Writing the PCM format
			// here leaves HDMI silent and is not the analog path.
			verb[0] = MAKE_VERB(codec->addr, stream->io_widgets[i],
				VID_SET_DIGITAL_CONVERTER_CONTROL1, DIGITAL_CONVERTER_DIGEN);
			hda_send_verbs(codec, verb, response, 1);
		}
	}
	dprintf("\n");

	snooze(1000);
	return B_OK;
}


//	#pragma mark - public controller functions


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// after each reset; one that never answers would fill the syslog
static const uint32 kMaxSilences = 4;


/*!	A codec did not answer in time. The line tells which side is silent: when
	the CORB was not read, the controller stands still; when the RIRB has an
	answer that was not taken out, its interrupt did not come. The caller holds
	verb_lock.
*/
static void
report_silence(hda_codec* codec, uint32 verb, status_t status)
{
	hda_controller* controller = codec->controller;
	if (controller->silences >= kMaxSilences)
		return;
	controller->silences++;
	dprintf("hda: codec %u: no answer to %08" B_PRIx32 " (%s): CORB written to "
		"%u, read to %#x, control %#x; RIRB written to %#x, next is %" B_PRIu32
		", control %#x, status %#x; interrupts %#" B_PRIx32 ", status %#"
		B_PRIx32 "\n", codec->addr, verb, strerror(status),
		(unsigned)controller->corb_write_pos,
		controller->Read16(HDAC_CORB_READ_POS),
		controller->Read8(HDAC_CORB_CONTROL),
		controller->Read16(HDAC_RIRB_WRITE_POS), controller->rirb_read_pos,
		controller->Read8(HDAC_RIRB_CONTROL),
		controller->Read8(HDAC_RIRB_STATUS),
		controller->Read32(HDAC_INTR_CONTROL),
		controller->Read32(HDAC_INTR_STATUS));
}


/*!	The caller holds verb_lock. (Was hda_send_verbs() in Haiku, which had no
	lock: the thread that watches the jacks and a program that sets the volume
	could take each other's answers.)
*/
static status_t
send_verbs_locked(hda_codec* codec, corb_t* verbs, uint32* responses,
	uint32 count)
// SPDX-SnippetEnd
{
	hda_controller* controller = codec->controller;
	uint32 sent = 0;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// An answer that came too late would count as the one to this command.
	while (acquire_sem_etc(codec->response_sem, 1, B_RELATIVE_TIMEOUT, 0)
			== B_OK) {
	}
	// SPDX-SnippetEnd

	codec->response_count = 0;

	while (sent < count) {
		uint32 readPos = controller->Read16(HDAC_CORB_READ_POS);
		uint32 queued = 0;

		while (sent < count) {
			uint32 writePos = next_corb(controller);

			if (writePos == readPos) {
				// There is no space left in the ring buffer; execute the
				// queued commands and wait until
				break;
			}

			controller->corb[writePos] = verbs[sent++];
			TRACE_VERBS("send_verb: (%02x:%02x.%x:%u) cmd 0x%08" B_PRIx32 "\n",
				controller->pci_info.bus, controller->pci_info.device,
				controller->pci_info.function, codec->addr, controller->corb[writePos]);
			controller->corb_write_pos = writePos;
			queued++;
		}

		controller->Write16(HDAC_CORB_WRITE_POS, controller->corb_write_pos);
		status_t status = acquire_sem_etc(codec->response_sem, queued,
			B_RELATIVE_TIMEOUT, 50000ULL);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK) {
			report_silence(codec, verbs[sent - 1], status);
			return status;
		}
		// SPDX-SnippetEnd
	}

	if (responses != NULL) {
		TRACE_VERBS("send_verb: (%02x:%02x.%x:%u) resp 0x%08" B_PRIx32 "\n",
			controller->pci_info.bus, controller->pci_info.device,
			controller->pci_info.function, codec->addr, codec->responses[0]);

		memcpy(responses, codec->responses, count * sizeof(uint32));
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
hda_send_verbs(hda_codec* codec, corb_t* verbs, uint32* responses, uint32 count)
{
	hda_controller* controller = codec->controller;
	MutexLocker locker(controller->verb_lock);
	// (one for screens gets everything again at each start)
	for (uint32 i = 0; i < count && codec->screens == NULL; i++)
		codec->settings.Note(verbs[i]);

	// (what was set is sent at the wake)
	if (atomic_get(&controller->power) != HDA_AWAKE)
		return B_DEV_NOT_READY;
	return send_verbs_locked(codec, verbs, responses, count);
}


/*!	Turns the audio functions of a codec off. That is not one of its settings:
	it is not off after the wake.
*/
static void
power_off_codec(hda_codec* codec)
{
	hda_controller* controller = codec->controller;
	MutexLocker locker(controller->verb_lock);
	if (atomic_get(&controller->power) != HDA_AWAKE)
		return;
	for (uint32 i = 0; i < codec->num_audio_groups; i++) {
		corb_t verb = MAKE_VERB(codec->addr,
			codec->audio_groups[i]->widget.node_id, VID_SET_POWER_STATE, 3);
		send_verbs_locked(codec, &verb, NULL, 1);
	}
}
// SPDX-SnippetEnd


status_t
hda_verb_write(hda_codec* codec, uint32 nid, uint32 vid, uint16 payload)
{
	corb_t verb = MAKE_VERB(codec->addr, nid, vid, payload);
	return hda_send_verbs(codec, &verb, NULL, 1);
}


status_t
hda_verb_read(hda_codec* codec, uint32 nid, uint32 vid, uint32* response)
{
	corb_t verb = MAKE_VERB(codec->addr, nid, vid, 0);
	return hda_send_verbs(codec, &verb, response, 1);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Lets the controller see what is in the processor's caches. Returns whether
	it does. (Was part of hda_hw_init() in Haiku.)
*/
static bool
enable_snooping(hda_controller* controller, uint32 quirks)
{
	if ((quirks & HDA_QUIRK_SNOOP) == 0)
		return false;

	switch (controller->pci_info.vendor_id) {
		case PCI_VENDOR_NVIDIA:
			return update_pci_register(controller, NVIDIA_HDA_TRANSREG,
					NVIDIA_HDA_TRANSREG_MASK, NVIDIA_HDA_ENABLE_COHBITS, 1,
					true)
				&& update_pci_register(controller, NVIDIA_HDA_ISTRM_COH,
					~NVIDIA_HDA_ENABLE_COHBIT, NVIDIA_HDA_ENABLE_COHBIT, 1,
					true)
				&& update_pci_register(controller, NVIDIA_HDA_OSTRM_COH,
					~NVIDIA_HDA_ENABLE_COHBIT, NVIDIA_HDA_ENABLE_COHBIT, 1,
					true);

		case PCI_VENDOR_AMD:
		case PCI_VENDOR_ATI:
			return update_pci_register(controller, ATI_HDA_MISC_CNTR2,
				ATI_HDA_MISC_CNTR2_MASK, ATI_HDA_ENABLE_SNOOP, 1, true);

		case PCI_VENDOR_INTEL:
			return update_pci_register(controller, INTEL_SCH_HDA_DEVC,
				~INTEL_SCH_HDA_DEVC_SNOOP, 0, 2, true);
	}
	return false;
}


/*!	The last steps after a reset, when the rings run. Returns which codecs
	there are, a bit for each. (Was part of hda_hw_init() in Haiku.)
*/
static uint16
enable_controller(hda_controller* controller, uint32 quirks)
{
	// Don't enable codec state change interrupts. We don't handle
	// them, as we want to use the STATE_STATUS register to identify
	// available codecs. We'd have to clear that register in the interrupt
	// handler to 'ack' the codec change.
	controller->ReadModifyWrite16(HDAC_WAKE_ENABLE, HDAC_WAKE_ENABLE_MASK, 0);

	// Enable controller interrupts
	controller->Write32(HDAC_INTR_CONTROL, INTR_CONTROL_GLOBAL_ENABLE
		| INTR_CONTROL_CONTROLLER_ENABLE);

	// Skylake, enable misc backbone dynamic clock gating after hda reset.
	if ((quirks & HDA_QUIRK_NOINIT_MISCBDCGE) != 0) {
		update_pci_register(controller,
			INTEL_SCH_HDA_CGCTL, ~INTEL_SCH_HDA_CGCTL_MISCBDCGE,
			INTEL_SCH_HDA_CGCTL_MISCBDCGE, 1);
	}

	snooze(1000);

	uint16 codecs = controller->Read16(HDAC_STATE_STATUS);
	controller->Write16(HDAC_STATE_STATUS, codecs);
	return codecs;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void
delete_codecs(hda_controller* controller)
{
	for (uint32 index = 0; index < HDA_MAX_CODECS; index++) {
		if (controller->codecs[index] != NULL) {
			hda_codec_delete(controller->codecs[index]);
			controller->codecs[index] = NULL;
		}
	}
	controller->active_codec = NULL;
}


static bool
has_screens_codec(hda_controller* controller)
{
	for (uint32 index = 0; index < HDA_MAX_CODECS; index++) {
		if (controller->codecs[index] != NULL
			&& controller->codecs[index]->screens != NULL) {
			return true;
		}
	}
	return false;
}


/*!	The codec of a graphics card that says nothing about its screens, on a
	controller without another codec, is used for what it is worth: one output
	for all of them.
*/
static void
use_screens_codec(hda_controller* controller)
{
	for (uint32 index = 0; index < HDA_MAX_CODECS; index++) {
		if (controller->codecs[index] != NULL
			&& controller->codecs[index]->num_audio_groups > 0) {
			return;
		}
	}
	for (uint32 index = 0; index < HDA_MAX_CODECS; index++) {
		hda_codec* codec = controller->codecs[index];
		if (codec != NULL && codec->screens != NULL)
			hda_codec_use_as_output(codec);
	}
}
// SPDX-SnippetEnd


/*! Setup hardware for use; detect codecs; etc */
status_t
hda_hw_init(hda_controller* controller)
{
	uint16 capabilities;
	uint16 stateStatus;
	uint16 cmd;
	status_t status;
	const pci_info& pciInfo = controller->pci_info;
	uint32 quirks = get_controller_quirks(pciInfo);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	atomic_set(&controller->power, HDA_AWAKE);
	controller->report_playing = false;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	B_INITIALIZE_SPINLOCK(&controller->interrupt_lock);
	// SPDX-SnippetEnd

	// enable power
	gPci->set_powerstate(pciInfo.bus, pciInfo.device, pciInfo.function,
		PCI_pm_state_d0);

	// map the registers (low + high for 64-bit when requested)
	phys_addr_t physicalAddress = pciInfo.u.h0.base_registers[0];
	if ((pciInfo.u.h0.base_register_flags[0] & PCI_address_type)
			== PCI_address_type_64) {
		physicalAddress |= (uint64)pciInfo.u.h0.base_registers[1] << 32;
	}

	// Map MMIO registers
	controller->regs_area = map_physical_memory("hda_hw_regs",
		physicalAddress, pciInfo.u.h0.base_register_sizes[0],
		B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
		(void**)&controller->regs);
	if (controller->regs_area < B_OK) {
		status = controller->regs_area;
		goto error;
	}

	cmd = gPci->read_pci_config(pciInfo.bus, pciInfo.device, pciInfo.function,
		PCI_command, 2);
	if (!(cmd & PCI_command_master)) {
		dprintf("hda: enabling PCI bus mastering\n");
		cmd |= PCI_command_master;
	}
	if (!(cmd & PCI_command_memory)) {
		dprintf("hda: enabling PCI memory access\n");
		cmd |= PCI_command_memory;
	}
	gPci->write_pci_config(pciInfo.bus, pciInfo.device, pciInfo.function,
		PCI_command, 2, cmd);

	// Disable misc. backbone dynamic clock gating before hda reset.
	// (may prevent CORB/RIRB logic from being reset on skylake and others)
	if ((quirks & HDA_QUIRK_NOINIT_MISCBDCGE) != 0) {
		dprintf("hda: quirk disable miscbdcge on init\n");
		update_pci_register(controller,
			INTEL_SCH_HDA_CGCTL, ~INTEL_SCH_HDA_CGCTL_MISCBDCGE, 0, 1);
	}

	// Disable interrupt generation
	controller->Write32(HDAC_INTR_CONTROL, 0);

	// Absolute minimum hw is online; we can now install interrupt handler

	controller->irq = pciInfo.u.h0.interrupt_line;
	controller->msi = false;

	if (controller->irq == 0xff)
		controller->irq = 0;

	if ((quirks & HDA_QUIRK_NO_MSI) == 0
			&& gPci->get_msi_count(pciInfo.bus, pciInfo.device,
				pciInfo.function) >= 1) {
		// Try MSI first
		uint32 vector;
		if (gPci->configure_msi(pciInfo.bus, pciInfo.device,
			pciInfo.function, 1, &vector) == B_OK && gPci->enable_msi(
				pciInfo.bus, pciInfo.device, pciInfo.function) == B_OK) {
			dprintf("hda: using MSI vector %" B_PRIu32 "\n", vector);
			controller->irq = vector;
			controller->msi = true;
		}
	}

	if (controller->irq == 0) {
		status = ENODEV;
		goto no_irq_handler;
	}

	status = install_io_interrupt_handler(controller->irq,
		(interrupt_handler)hda_interrupt_handler, controller, 0);
	if (status != B_OK)
		goto no_irq_handler;

	cmd = gPci->read_pci_config(pciInfo.bus, pciInfo.device, pciInfo.function,
		PCI_command, 2);
	if (controller->msi != ((cmd & PCI_command_int_disable) != 0)) {
		if ((cmd & PCI_command_int_disable) != 0) {
			dprintf("hda: enabling PCI interrupts\n");
			cmd &= ~PCI_command_int_disable;
		} else {
			dprintf("hda: disabling PCI interrupts for MSI use\n");
			cmd |= PCI_command_int_disable;
		}

		gPci->write_pci_config(pciInfo.bus, pciInfo.device, pciInfo.function,
			PCI_command, 2, cmd);
	}

	// TCSEL is reset to TC0 (clear 0-2 bits)
	if ((quirks & HDA_QUIRK_NOTCSEL) == 0) {
		update_pci_register(controller, PCI_HDA_TCSEL, PCI_HDA_TCSEL_MASK, 0,
			1);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	controller->dma_snooping = enable_snooping(controller, quirks);
	// SPDX-SnippetEnd

	dprintf("hda: DMA snooping: %s\n",
		controller->dma_snooping ? "yes" : "no");

	capabilities = controller->Read16(HDAC_GLOBAL_CAP);
	controller->num_input_streams = GLOBAL_CAP_INPUT_STREAMS(capabilities);
	controller->num_output_streams = GLOBAL_CAP_OUTPUT_STREAMS(capabilities);
	controller->num_bidir_streams = GLOBAL_CAP_BIDIR_STREAMS(capabilities);
	controller->is_64_bit = GLOBAL_CAP_64BIT(capabilities)
		&& (quirks & HDA_QUIRK_NO_64BITDMA) == 0;

	// show some hw features
	dprintf("hda: HDA v%d.%d, O:%" B_PRIu32 "/I:%" B_PRIu32 "/B:%" B_PRIu32
		", #SDO:%d, 64bit:%s\n",
		controller->Read8(HDAC_VERSION_MAJOR),
		controller->Read8(HDAC_VERSION_MINOR),
		controller->num_output_streams, controller->num_input_streams,
		controller->num_bidir_streams,
		GLOBAL_CAP_NUM_SDO(capabilities),
		controller->is_64_bit ? "yes" : "no");

	// Get controller into valid state
	status = reset_controller(controller);
	if (status != B_OK) {
		dprintf("hda: reset_controller failed\n");
		goto reset_failed;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The controller is reset and does no DMA: name its device now.
	hda_dma_start(controller);
	// SPDX-SnippetEnd

	// Setup CORB/RIRB/DMA POS
	status = init_corb_rirb_pos(controller, quirks);
	if (status != B_OK) {
		dprintf("hda: init_corb_rirb_pos failed\n");
		goto corb_rirb_failed;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	stateStatus = enable_controller(controller, quirks);
	if (stateStatus == 0) {
		dprintf("hda: bad codec status\n");
		status = ENODEV;
		goto corb_rirb_failed;
	}
	// SPDX-SnippetEnd

	// Create codecs
	for (uint32 index = 0; index < HDA_MAX_CODECS; index++) {
		if ((stateStatus & (1 << index)) != 0)
			hda_codec_new(controller, index);
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!hda_display_has_card(controller))
		use_screens_codec(controller);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// The device plays through one codec. Take the first one with analog
	// outputs: the display audio codec of Intel graphics shares the link with
	// the board's own codec up to Ivy Bridge, and it is the board's speakers
	// and jacks that are expected to play.
	for (int pass = 0; pass < 2 && controller->active_codec == NULL; pass++) {
		for (uint32 index = 0; index < HDA_MAX_CODECS; index++) {
			hda_codec* codec = controller->codecs[index];
			if (codec == NULL || codec->num_audio_groups == 0)
				continue;
			if (pass == 0 && codec_is_display_audio(codec))
				continue;

			controller->active_codec = codec;
			break;
		}
	}

	// The stream interrupts go to that codec's streams.
	if (controller->active_codec != NULL) {
		hda_audio_group* audioGroup = controller->active_codec->audio_groups[0];
		cpu_status state = disable_interrupts();
		acquire_spinlock(&controller->interrupt_lock);
		controller->streams[0] = audioGroup->record_stream;
		controller->streams[controller->num_input_streams]
			= audioGroup->playback_stream;
		release_spinlock(&controller->interrupt_lock);
		restore_interrupts(state);

		dprintf("hda: playing through codec %u (vendor 0x%04" B_PRIx16
			", product 0x%04" B_PRIx16 ")\n",
			(unsigned)controller->active_codec->addr,
			controller->active_codec->vendor_id,
			controller->active_codec->product_id);
	}
	// SPDX-SnippetEnd

	controller->buffer_ready_sem = create_sem(0, "hda_buffer_sem");
	if (controller->buffer_ready_sem < B_OK) {
		dprintf("hda: failed to create semaphore\n");
		status = ENODEV;
		goto corb_rirb_failed;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (controller->active_codec != NULL || has_screens_codec(controller))
		return B_OK;
	// SPDX-SnippetEnd

	dprintf("hda: no active codec\n");
	status = ENODEV;

	delete_sem(controller->buffer_ready_sem);

corb_rirb_failed:
	controller->Write32(HDAC_INTR_CONTROL, 0);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Stop the CORB and RIRB DMA before their memory goes (it was left
	// allocated here before).
	reset_controller(controller);
	if (controller->corb_rirb_pos_area > 0) {
		hda_dma_delete_area(controller, controller->corb_rirb_pos_area,
			controller->corb_rirb_pos_dma);
	}
	controller->corb_rirb_pos_area = B_ERROR;
	controller->corb = NULL;
	controller->rirb = NULL;
	controller->stream_positions = NULL;
	hda_dma_stop(controller);
	// SPDX-SnippetEnd

reset_failed:
	remove_io_interrupt_handler(controller->irq,
		(interrupt_handler)hda_interrupt_handler, controller);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (the handler uses them)
	delete_codecs(controller);
	// SPDX-SnippetEnd

no_irq_handler:
	if (controller->msi) {
		gPci->disable_msi(controller->pci_info.bus,
			controller->pci_info.device, controller->pci_info.function);
		gPci->unconfigure_msi(controller->pci_info.bus,
			controller->pci_info.device, controller->pci_info.function);
	}

	delete_area(controller->regs_area);
	controller->regs_area = B_ERROR;
	controller->regs = NULL;

error:
	dprintf("hda: ERROR: %s(%" B_PRIx32 ")\n", strerror(status), status);

	return status;
}


/*! Stop any activity */
void
hda_hw_stop(hda_controller* controller)
{
	// Stop all audio streams
	for (uint32 index = 0; index < HDA_MAX_STREAMS; index++) {
		if (controller->streams[index] && controller->streams[index]->running)
			hda_stream_stop(controller, controller->streams[index]);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Power off the audio functions
	if (controller->active_codec != NULL)
		power_off_codec(controller->active_codec);
	// SPDX-SnippetEnd
}


/*! Free resources */
void
hda_hw_uninit(hda_controller* controller)
{
	if (controller == NULL)
		return;

	// Stop all audio streams
	hda_hw_stop(controller);

	if (controller->buffer_ready_sem >= B_OK) {
		delete_sem(controller->buffer_ready_sem);
		controller->buffer_ready_sem = B_ERROR;
	}

	reset_controller(controller);

	// Disable interrupts, and remove interrupt handler
	controller->Write32(HDAC_INTR_CONTROL, 0);

	remove_io_interrupt_handler(controller->irq,
		(interrupt_handler)hda_interrupt_handler, controller);

	if (controller->msi) {
		// Disable MSI
		gPci->disable_msi(controller->pci_info.bus,
			controller->pci_info.device, controller->pci_info.function);
		gPci->unconfigure_msi(controller->pci_info.bus,
			controller->pci_info.device, controller->pci_info.function);
	}

	// Delete corb/rirb area
	if (controller->corb_rirb_pos_area >= 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		hda_dma_delete_area(controller, controller->corb_rirb_pos_area,
			controller->corb_rirb_pos_dma);
		// SPDX-SnippetEnd
		controller->corb_rirb_pos_area = B_ERROR;
		controller->corb = NULL;
		controller->rirb = NULL;
		controller->stream_positions = NULL;
	}

	// Unmap registers
	if (controller->regs_area >= 0) {
		delete_area(controller->regs_area);
		controller->regs_area = B_ERROR;
		controller->regs = NULL;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	delete_codecs(controller);
	free_left_buffers(controller);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The streams went with their codecs; every area is unmapped.
	hda_dma_stop(controller);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - open devices


static status_t restore_codec(hda_codec* codec);


status_t
hda_hw_use(hda_controller* controller)
{
	if (controller->users == 0) {
		if (controller->sleeping)
			return B_DEV_NOT_READY;
		controller->codec_off = false;
		controller->used_descriptors = 0;
		const int32 card = hda_display_hold(controller);
		status_t status = hda_hw_init(controller);
		hda_display_release(card);
		if (status != B_OK)
			return status;
	}
	controller->users++;
	return B_OK;
}


void
hda_hw_unuse(hda_controller* controller)
{
	if (--controller->users == 0)
		hda_hw_uninit(controller);
}


status_t
hda_hw_open_output(hda_controller* controller)
{
	status_t status = hda_hw_use(controller);
	if (status != B_OK)
		return status;

	if (controller->active_codec == NULL) {
		// Its screens have devices of their own.
		status = ENODEV;
	} else if (atomic_get(&controller->power) != HDA_AWAKE) {
		status = B_DEV_NOT_READY;
	} else if (controller->codec_off) {
		MutexLocker locker(controller->verb_lock);
		status = restore_codec(controller->active_codec);
		locker.Unlock();
		if (status == B_OK) {
			hda_codec_check_jacks(controller->active_codec);
			controller->codec_off = false;
		}
	}
	if (status != B_OK) {
		hda_hw_unuse(controller);
		return status;
	}

	while (acquire_sem_etc(controller->buffer_ready_sem, 1, B_RELATIVE_TIMEOUT,
			0) == B_OK) {
	}
	return B_OK;
}


void
hda_hw_close_output(hda_controller* controller)
{
	hda_audio_group* audioGroup = controller->active_codec->audio_groups[0];
	hda_stream* streams[]
		= { audioGroup->playback_stream, audioGroup->record_stream };
	for (hda_stream* stream : streams) {
		if (stream != NULL && stream->running)
			hda_stream_stop(controller, stream);
	}
	power_off_codec(controller->active_codec);
	controller->codec_off = true;
}


void
hda_hw_free_output(hda_controller* controller)
{
	if (controller->users > 1) {
		// The controller goes on for a screen. A call that was still in
		// buffer_exchange() at the close can have started the streams again. No
		// call is left now.
		hda_amp_codec_closing(controller->active_codec);
		hda_audio_group* audioGroup = controller->active_codec->audio_groups[0];
		hda_stream* streams[]
			= { audioGroup->playback_stream, audioGroup->record_stream };
		for (hda_stream* stream : streams) {
			if (stream == NULL || stream->buffer_area < 0)
				continue;
			if (hda_stream_reset(stream) == B_OK) {
				stream->running = false;
				hda_stream_free_buffers(stream);
			} else {
				// They stay until it can be reset: at the next open, or with the
				// controller.
				dprintf("hda: a stream does not stop, its buffers stay\n");
			}
		}
	}
	hda_hw_unuse(controller);
}


//	#pragma mark - sleep


/*!	Puts the settings of a codec back after a reset. The caller holds
	verb_lock.
*/
static status_t
restore_codec(hda_codec* codec)
{
	corb_t verb = MAKE_VERB(codec->addr, 0, VID_GET_PARAMETER, PID_VENDOR_ID);
	uint32 response = 0;
	status_t status = send_verbs_locked(codec, &verb, &response, 1);
	if (status != B_OK)
		return status;
	if (response != (((uint32)codec->vendor_id << 16) | codec->product_id)) {
		dprintf("hda: codec %u is %08" B_PRIx32 " after the sleep\n",
			codec->addr, response);
		return B_DEV_NOT_READY;
	}

	const auto send = [codec](uint32 command) {
		corb_t verb = command;
		return send_verbs_locked(codec, &verb, NULL, 1);
	};
	status = codec->settings.Replay(true, send);

	// Until the parts are on they may not take a setting (Linux waits as long).
	const bigtime_t end = system_time() + 500000;
	for (uint32 i = 0; i < codec->num_audio_groups && status == B_OK; i++) {
		verb = MAKE_VERB(codec->addr, codec->audio_groups[i]->widget.node_id,
			VID_GET_POWER_STATE, 0);
		while (true) {
			status = send_verbs_locked(codec, &verb, &response, 1);
			// (bits 4 to 7: the state it is in, 0 for on)
			if (status != B_OK || (response & 0xf0) == 0
				|| system_time() >= end) {
				break;
			}
			snooze(1000);
		}
	}
	snooze(1000);

	if (status == B_OK)
		status = codec->settings.Replay(false, send);
	return status;
}


/*!	After hda_hw_suspend(), or when that did not get to its end. The streams
	start again with the next buffer_exchange().
*/
static status_t
hda_hw_resume(hda_controller* controller)
{
	const pci_info& pciInfo = controller->pci_info;
	const uint32 quirks = get_controller_quirks(pciInfo);
	hda_codec* active = controller->active_codec;

	const uint16 capabilities = controller->Read16(HDAC_GLOBAL_CAP);
	if (GLOBAL_CAP_INPUT_STREAMS(capabilities) != controller->num_input_streams
		|| GLOBAL_CAP_OUTPUT_STREAMS(capabilities)
			!= controller->num_output_streams) {
		dprintf("hda: the controller does not answer after the sleep: %#x\n",
			capabilities);
		return B_DEV_NOT_READY;
	}

	// These registers are not among those that the PCI bus manager puts back.
	if ((quirks & HDA_QUIRK_NOINIT_MISCBDCGE) != 0) {
		update_pci_register(controller, INTEL_SCH_HDA_CGCTL,
			~INTEL_SCH_HDA_CGCTL_MISCBDCGE, 0, 1);
	}
	if ((quirks & HDA_QUIRK_NOTCSEL) == 0) {
		update_pci_register(controller, PCI_HDA_TCSEL, PCI_HDA_TCSEL_MASK, 0,
			1);
	}
	if (!enable_snooping(controller, quirks) && controller->dma_snooping) {
		// The buffers are in memory that needs it.
		dprintf("hda: no DMA snooping after the sleep\n");
		return B_ERROR;
	}

	status_t status = reset_controller(controller);
	if (status == B_OK)
		status = start_corb_rirb_pos(controller, quirks);
	if (status != B_OK)
		return status;

	// From here on it can answer.
	atomic_set(&controller->power, HDA_SWITCHING);
	const uint16 codecs = enable_controller(controller, quirks);

	{
		MutexLocker locker(controller->verb_lock);
		for (uint32 i = 0; i < HDA_MAX_CODECS; i++) {
			hda_codec* codec = controller->codecs[i];
			if (codec == NULL || codec->screens != NULL)
				continue;
			status_t codecStatus = (codecs & (1 << i)) != 0
				? restore_codec(codec) : B_DEV_NOT_READY;
			dprintf("hda: codec %" B_PRIu32 ": %" B_PRId32 " settings after "
				"the sleep: %s\n", i, codec->settings.count,
				strerror(codecStatus));
			if (codec == active)
				status = codecStatus;
		}
		if (status != B_OK)
			return status;

		if (active != NULL) {
			hda_audio_group* audioGroup = active->audio_groups[0];
			hda_stream* streams[]
				= { audioGroup->playback_stream, audioGroup->record_stream };
			for (hda_stream* stream : streams) {
				if (stream != NULL && stream->buffer_descriptors_area >= 0)
					program_stream(stream);
			}
		}
		atomic_set(&controller->power, HDA_AWAKE);
	}

	// Headphones can have been plugged in or out.
	if (active != NULL)
		hda_codec_check_jacks(active);
	return B_OK;
}


static status_t
hda_hw_suspend(hda_controller* controller)
{
	hda_codec* active = controller->active_codec;
	controller->was_playing = false;
	for (uint32 i = 0; i < HDA_MAX_CODECS; i++) {
		if (controller->codecs[i] != NULL
			&& controller->codecs[i]->settings.incomplete) {
			dprintf("hda: not every setting is known, not sleeping\n");
			return B_NO_MEMORY;
		}
	}

	hda_display_suspend(controller);

	status_t status = B_OK;
	if (active != NULL) {
		hda_stream* playback = active->audio_groups[0]->playback_stream;
		controller->was_playing = playback != NULL && playback->running;
		status = hda_group_suspend(active->audio_groups[0]);
		if (status != B_OK)
			return status;
	}

	for (uint32 i = 0; i < HDA_MAX_CODECS; i++) {
		if (controller->codecs[i] != NULL)
			power_off_codec(controller->codecs[i]);
	}

	{
		// (a command that is on its way still finishes)
		MutexLocker locker(controller->verb_lock);
		atomic_set(&controller->power, HDA_SWITCHING);
	}
	status = reset_controller(controller);
	controller->Write32(HDAC_INTR_CONTROL, 0);
	atomic_set(&controller->power, HDA_ASLEEP);
	return status;
}


//! With the codec of a graphics card on, if that is awake.
static status_t
wake_controller(hda_controller* controller)
{
	const int32 card = hda_display_hold(controller);
	status_t status = hda_hw_resume(controller);
	hda_display_release(card);
	return status;
}


/*!	The sleep hook of a controller. One that is not open has no registers and
	is set up when it is opened. No program is in a call of the driver now,
	except one that waits in buffer_exchange().
*/
status_t
hda_hw_sleep_hook(void* cookie, bool resume)
{
	hda_controller* controller = (hda_controller*)cookie;
	MutexLocker locker(controller->open_lock);
	controller->sleeping = !resume;
	if (resume)
		hda_display_look();
	if (controller->users == 0)
		return B_OK;

	status_t status = resume
		? wake_controller(controller) : hda_hw_suspend(controller);
	if (!resume && status == B_OK)
		return B_OK;
	controller->sleeping = false;

	status_t wakeStatus = status;
	if (!resume) {
		dprintf("hda: does not go to sleep: %s\n", strerror(status));
		wakeStatus = atomic_get(&controller->power) == HDA_AWAKE
			? B_OK : wake_controller(controller);
	}
	if (wakeStatus != B_OK)
		atomic_set(&controller->power, HDA_ASLEEP);
	// Not before the streams have stopped: a buffer that is ready until then
	// would write the line before the sleep, and none after it.
	controller->report_playing = controller->was_playing;
	if (controller->active_codec != NULL)
		hda_group_resume(controller->active_codec->audio_groups[0]);
	return status;
}
// SPDX-SnippetEnd
