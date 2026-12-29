/*
 * Copyright 2011-2019, Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 *		Michael Lotz <mmlr@mlotz.ch>
 *		Jian Chiang <j.jian.chiang@gmail.com>
 *		Jérôme Duval <jerome.duval@gmail.com>
 */
#ifndef XHCI_H
#define XHCI_H


#include <util/DoublyLinkedList.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DMA.h>
#include <util/AutoLock.h>
// SPDX-SnippetEnd

#include "usb_private.h"
#include "xhci_hardware.h"


struct pci_info;
struct pci_device_module_info;
struct pci_device;
struct xhci_td;
struct xhci_device;
struct xhci_endpoint;
class XHCIRootHub;


/* The endpoint ring needs space for 2 TRBs per transfer
 * (one for the link TRB, and one for the Event Data TRB). */
#define XHCI_ENDPOINT_RING_SIZE	(XHCI_MAX_TRANSFERS * 2)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The VIA VL805 fetches TRBs past the end of a ring or a TD. Only that
// controller keeps this many unused TRBs after them. RenkuOS 942e51e6d6
// and dc8872b982.
#define XHCI_TRB_OVERFETCH		32
// SPDX-SnippetEnd


struct xhci_td : public DoublyLinkedListLinkImpl<xhci_td> {
	xhci_trb*	trbs;
	phys_addr_t	trb_addr;
	uint32		trb_count;
	uint32		trb_used;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	// SPDX-License-Identifier: MIT
	uint8		ring_link;
	uint8		ring_event_data;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Whether it has a place on the ring, and ring_clears of the endpoint when
	// it got that.
	bool		on_ring;
	uint32		ring_clears;
	// SPDX-SnippetEnd

	void**		buffers;
	phys_addr_t* buffer_addrs;
	size_t		buffer_size;
	uint32		buffer_count;

	Transfer*	transfer;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A transfer with physical vecs (usb_disk): the device addresses the
	// DMA layer gave them, given back in FreeDescriptor().
	generic_io_vec* dma_vecs;
	uint32		dma_vec_count;
	// SPDX-SnippetEnd
	uint8		trb_completion_code;
	int32		td_transferred;
	int32		trb_left;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// What the device sent or took in the data stage of a control transfer, -1
	// as long as no event told.
	int32		data_stage_length;
	// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// How long a device may take to connect again after a sleep: all devices on
// the ports of one controller together, and all on the ports of one hub.
#define XHCI_WAKE_CONNECT_TIME	2000000
// After this no further device is set up again; what is left is enumerated
// anew. A request to a device can take 5 s, and the kernel gives the whole
// driver 20 s (R5_SLEEP_HOOK_LIMIT).
#define XHCI_WAKE_LIMIT			10000000
// how far a device can be from the controller: five hubs, and then itself
#define XHCI_MAX_HUB_DEPTH		6


// How long to go on with an endpoint that the controller does not stop, or for
// which it refuses the new start of the ring. See _Tries().
struct xhci_tries {
	int32			count;
	int32			refusals;
		// so far, of all commands together
	int64			end;
		// tries_time of the endpoint at which they end, after two refusals
	bool			patient;
		// whether a refusal after that may stop the controller
};
// SPDX-SnippetEnd


struct xhci_endpoint {
	mutex 			lock;

	xhci_device*	device;
	uint8			id;
	uint8			status;

	uint16			max_burst_payload;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
	// One transaction. Bits 11-12 of a USB 2 wMaxPacketSize are not part of it.
	// air/OS 6d877da057.
	uint16			max_packet_size;
// SPDX-SnippetEnd

	DoublyLinkedList<xhci_td> td_list;
	uint8			used;
	uint8			next;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	bool			recovering;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The computer sleeps: transfers are queued and not started, and a
	// transfer the controller stopped stays queued.
	bool			asleep;
	// Not 0: the endpoint has to stay stopped, because its ring is being
	// cleared. Transfers are queued, and _ReleaseDoorbell() starts them.
	uint8			doorbell_holds;
	// _RestartRing() waits for the controller. Transfers are only put on
	// td_list, and get their place on the ring after that.
	bool			restarting;
	// The completion code of the last command for it that was refused.
	uint8			refusal;
	// How long the commands to stop and start it took, with the pauses between
	// them. It is never set back, see _IsLastTry().
	int64			tries_time;
	// The controller did not accept a new start, so where it is on the ring is
	// not known. The next transfer tries it again, see _RepairEndpoint().
	bool			needs_restart;
	// How often the ring was cleared.
	uint32			ring_clears;
	// How often its transfers were cancelled. A transfer with another fragment
	// is not on td_list for a moment, and must not come back after that.
	uint32			cancels;
	// The fragmented transfer that is being finished. It is not on td_list then,
	// and other transfers are refused until its next fragment is.
	Transfer*		finishing_fragment;
	// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A halted endpoint is being reset. A transfer linked meanwhile
		// is rung once that reset has finished.

	xhci_trb*		trbs;
		// SPDX-SnippetEnd
	phys_addr_t 	trb_addr;
};


struct xhci_device {
	uint8 slot;
	uint8 address;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	Device* usb_device;
	// SPDX-SnippetEnd
	area_id trb_area;
	phys_addr_t trb_addr;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	struct xhci_trb *trbs;
	// SPDX-SnippetEnd

	area_id input_ctx_area;
	phys_addr_t input_ctx_addr;
	struct xhci_input_device_ctx *input_ctx;

	area_id device_ctx_area;
	phys_addr_t device_ctx_addr;
	struct xhci_device_ctx *device_ctx;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// of a disk, before a sleep: its serial number, as a number of its own
	// (_ReadSerial()); 0 without one
	uint64 serial;
	// at the wake: it has its address and configuration again, and since when
	// the ports of a hub have power
	bool awake;
	bigtime_t ports_powered;
	// SPDX-SnippetEnd

	xhci_endpoint endpoints[XHCI_MAX_ENDPOINTS - 1];

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Of endpoints that the controller did not let go. Freed with the slot.
	DoublyLinkedList<xhci_td> kept_tds;
	// SPDX-SnippetEnd
};


class XHCI : public BusManager {
public:
	static	status_t			AddTo(Stack *stack);

								XHCI(pci_info *info, pci_device_module_info* pci, pci_device* device, Stack *stack,
									device_node* node);
								~XHCI();

	virtual	const char *		TypeName() const { return "xhci"; }

			status_t			Start();
	virtual	status_t			SubmitTransfer(Transfer *transfer);
			status_t			SubmitControlRequest(Transfer *transfer);
			status_t			SubmitNormalRequest(Transfer *transfer);
	virtual	status_t			CancelQueuedTransfers(Pipe *pipe, bool force);

	virtual	status_t			StartDebugTransfer(Transfer *transfer);
	virtual	status_t			CheckDebugTransfer(Transfer *transfer);
	virtual	void				CancelDebugTransfer(Transfer *transfer);

	virtual	status_t			NotifyPipeChange(Pipe *pipe,
									usb_change change);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	virtual	status_t			PlatformResetPort(uint8 index);
	// SPDX-SnippetEnd

	virtual	Device *			AllocateDevice(Hub *parent,
									int8 hubAddress, uint8 hubPort, uint8 devicePort,
									usb_speed speed);
	virtual	void				FreeDevice(Device *device);

			// Port operations for root hub
			uint8				PortCount() const { return fPortCount; }
			status_t			GetPortStatus(uint8 index,
									usb_port_status *status);
			status_t			SetPortFeature(uint8 index, uint16 feature);
			status_t			ClearPortFeature(uint8 index, uint16 feature);

			status_t			GetPortSpeed(uint8 index, usb_speed *speed);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			// Sleep (S3)
			status_t			Suspend();
			status_t			Resume();
			// SPDX-SnippetEnd

private:
			// Controller resets
			status_t			ControllerReset();
			status_t			ControllerHalt();

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			// Sleep (S3)
			void				_SetInterruptModeration();
			void				_StopEndpoints();
			void				_ResetCommandRing();
			status_t			_ResetResumeDevices();
			status_t			_GiveUpResume(status_t status);
			status_t			_ResetResumeDevice(xhci_device* device,
									Hub* hub, bigtime_t start);
			status_t			_ConfigureResetDevice(xhci_device* device,
									uint32 endpointFlags);
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void				_MarkDevicesToAddAgain();
			status_t			_EnableOldSlots(bool* used);
			status_t			_ResetRootPort(uint8 port,
									bigtime_t connectUntil);
			status_t			_ReadSerial(Device* device, uint64& serial);
			void				_RebuildRing(xhci_endpoint* endpoint);
			void				_RebuildRingLocked(xhci_endpoint* endpoint,
									DoublyLinkedList<xhci_td>& unused);
			bool				_IsRingUnknown(xhci_endpoint* endpoint);
			void				_WakeEndpoint(xhci_endpoint* endpoint);
			void				_RingIfAllowed(xhci_endpoint* endpoint);
			void				_ReleaseDoorbell(xhci_endpoint* endpoint,
									bool ring);
			status_t			_RestartRing(xhci_endpoint* endpoint,
									MutexLocker& endpointLocker,
									DoublyLinkedList<xhci_td>& tdList,
									xhci_tries& tries);
			status_t			_StopForRestart(xhci_endpoint* endpoint,
									xhci_tries& tries);
			xhci_tries			_Tries(xhci_endpoint* endpoint, bool patient);
			bool				_IsLastTry(xhci_endpoint* endpoint,
									xhci_tries& tries, int32 i);
			void				_PauseTries(xhci_endpoint* endpoint);
			void				_RepairEndpoint(xhci_endpoint* endpoint);
			int32				_TakeTransfers(xhci_endpoint* endpoint,
									Transfer** transfers);
			void				_WaitForFinished(Pipe* pipe);
			void				_EndTransfers(Transfer** transfers,
									int32 count, status_t status,
									bool force = false);
			void				_KeepDescriptors(
									DoublyLinkedList<xhci_td>& tdList);
			void				_FreeDescriptors(
									DoublyLinkedList<xhci_td>& tdList,
									bool force = false);
			void				_LosePort(uint32 rootPort);
			uint32				_EnableWakeDevices();
			void				_SuspendPorts();
			status_t			_WaitForCommand(bigtime_t timeout);
			bool				_FindCommandEvent(uint32* result);
			status_t			_AbortCommand();
			status_t			_DoEndpointCommand(xhci_trb* trb);
			void				_StopForGood(const char* reason);
			bool				_HasCallersMemory(xhci_endpoint* endpoint);
			bool				_StopIfInUse(xhci_endpoint* endpoint);
			// SPDX-SnippetEnd

			// Interrupt functions
	static	int32				InterruptHandler(void *data);
			int32				Interrupt();

			// Device management
			void				CleanupDevice(xhci_device *device);

			// Endpoint management
			status_t			ConfigureEndpoint(xhci_endpoint* ep, uint8 slot,
									uint8 number, uint8 type, bool directionIn,
									uint16 interval, uint16 maxPacketSize,
									usb_speed speed, uint8 maxBurst,
									uint16 bytesPerInterval);
			uint8				_GetEndpointState(xhci_endpoint* ep);

			status_t			_InsertEndpointForPipe(Pipe *pipe);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Witold Bołt
			// SPDX-License-Identifier: MIT
			void				_ClearRingEntries(xhci_endpoint* endpoint,
									uint8 start, uint8 count);
			// SPDX-SnippetEnd
			status_t			_RemoveEndpointForPipe(Pipe *pipe);

			// Event management
	static	int32				EventThread(void *data);
			void				CompleteEvents();
			void				ProcessEvents();

			// Transfer management
	static	int32				FinishThread(void *data);
			void				FinishTransfers();

			// Descriptor management
			xhci_td *			CreateDescriptor(uint32 trbCount,
									uint32 bufferCount, size_t bufferSize);
			void				FreeDescriptor(xhci_td *descriptor);

			size_t				WriteDescriptor(xhci_td *descriptor,
									generic_io_vec *vector, size_t vectorCount, bool physical);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			size_t				ReadDescriptor(xhci_td* descriptor,
									generic_io_vec* vector, size_t vectorCount,
									bool physical, size_t maxLength);
			// SPDX-SnippetEnd

			status_t			_LinkDescriptorForPipe(xhci_td *descriptor,
									xhci_endpoint *endpoint);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			_LinkDescriptorLocked(xhci_td* descriptor,
									xhci_endpoint* endpoint);
			void				_WriteRingEntries(xhci_td* descriptor,
									xhci_endpoint* endpoint);
			// SPDX-SnippetEnd
			status_t			_UnlinkDescriptorForPipe(xhci_td *descriptor,
									xhci_endpoint *endpoint);

			// Command
			void				DumpRing(xhci_trb *trb, uint32 size);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void				QueueCommand(xhci_trb* trb, bool wait);
			void				_SkipOldEvents();
			// SPDX-SnippetEnd
			void				HandleCmdComplete(xhci_trb *trb);
			void				HandleTransferComplete(xhci_trb *trb);
			status_t			DoCommand(xhci_trb *trb);

			// Doorbell
			void				Ring(uint8 slot, uint8 endpoint);

			// Commands
			status_t			Noop();
			status_t			EnableSlot(uint8 *slot);
			status_t			DisableSlot(uint8 slot);
			status_t			SetAddress(uint64 inputContext, bool bsr,
									uint8 slot);
			status_t			ConfigureEndpoint(uint64 inputContext,
									bool deconfigure, uint8 slot);
			status_t			EvaluateContext(uint64 inputContext,
									uint8 slot);
			status_t			ResetEndpoint(bool preserve, xhci_endpoint* endpoint);
			status_t			StopEndpoint(bool suspend, xhci_endpoint* endpoint);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void				RecoverHaltedEndpoint(xhci_endpoint* endpoint);
			void				_RecoverHaltedEndpoint(xhci_endpoint* endpoint,
									xhci_td* td);
			// SPDX-SnippetEnd
			status_t			SetTRDequeue(uint64 dequeue, uint16 stream,
									uint8 endpoint, uint8 slot);
			status_t			ResetDevice(uint8 slot);

			// Operational register functions
	inline	void				WriteOpReg(uint32 reg, uint32 value);
	inline	uint32				ReadOpReg(uint32 reg);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero
	// SPDX-License-Identifier: MIT
	inline	status_t			WaitOpBits(uint32 reg, uint32 mask, uint32 expected,
									bigtime_t timeout = 250000);
	// SPDX-SnippetEnd

			// Capability register functions
	inline	uint32				ReadCapReg32(uint32 reg);
	inline	void				WriteCapReg32(uint32 reg, uint32 value);

			// Runtime register functions
	inline	uint32				ReadRunReg32(uint32 reg);
	inline	void				WriteRunReg32(uint32 reg, uint32 value);

			// Doorbell register functions
	inline	uint32				ReadDoorReg32(uint32 reg);
	inline	void				WriteDoorReg32(uint32 reg, uint32 value);

			// Context functions
	inline	addr_t				_OffsetContextAddr(addr_t p);
	inline	uint32				_ReadContext(uint32* p);
	inline	void				_WriteContext(uint32* p, uint32 value);
	inline	uint64				_ReadContext(uint64* p);
	inline	void				_WriteContext(uint64* p, uint64 value);

			void				_SwitchIntelPorts();

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The DMA layer (DMA.h, docs/KERNEL.md "DMA mapping and the
			// IOMMU"). Every *_addr and dmaAddress in this driver is the
			// address the controller uses: the physical address in
			// pass-through, an I/O virtual address when it is translated.
			status_t			_StartDMA();
			void				_StopDMA();
			area_id				_AllocateDMAArea(void** logicalAddress,
									phys_addr_t* deviceAddress, size_t size,
									const char* name);
			void				_FreeDMAArea(area_id area,
									phys_addr_t deviceAddress);
			status_t			_AllocateChunk(void** logicalAddress,
									phys_addr_t* deviceAddress, size_t size);
			status_t			_MapPhysicalVecs(xhci_td* td,
									Transfer* transfer, bool directionIn);
			void				_UnmapPhysicalVecs(xhci_td* td);
			// SPDX-SnippetEnd

private:
			area_id				fRegisterArea;
			uint8 *				fRegisters;
			uint32				fCapabilityRegisterOffset;
			uint32				fOperationalRegisterOffset;
			uint32				fRuntimeRegisterOffset;
			uint32				fDoorbellRegisterOffset;

			pci_info *			fPCIInfo;
			pci_device_module_info* fPci;
			pci_device*			fDevice;

			Stack *				fStack;
			uint32				fIRQ;
			bool				fUseMSI;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Bryan Irvine
			// SPDX-License-Identifier: MIT
			uint32				fTrbPad;
			uint32				fRingStride;
			// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			dma_module_info*	fDMA;
			dma_device			fDMADevice;
			// The USB stack's chunk pool, mapped once for this controller.
			phys_addr_t			fPoolPhysical;
			phys_addr_t			fPoolDevice;
			size_t				fPoolSize;
			phys_addr_t			fErstDMAAddress;
			phys_addr_t			fDcbaDMAAddress;
			// SPDX-SnippetEnd

			area_id				fErstArea;
			xhci_erst_element *	fErst;
			xhci_trb *			fEventRing;
			xhci_trb *			fCmdRing;
			uint64				fCmdAddr;
			uint32				fCmdResult[2];

			area_id				fDcbaArea;
			struct xhci_device_context_array * fDcba;

			spinlock			fSpinlock;

			sem_id				fCmdCompSem;
			bool				fStopThreads;

			// Root Hub
			XHCIRootHub *		fRootHub;

			// Port management
			uint8				fPortCount;
			uint8				fSlotCount;
			usb_speed			fPortSpeeds[XHCI_MAX_PORTS];
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The device on this port did not survive the sleep. The port
			// says it is empty until the hub has seen that.
			bool				fPortLost[XHCI_MAX_PORTS];
			// From Suspend() to Resume(). Written with the bus locked, so
			// that no command is on its way when the controller stops.
			bool				fAsleep;
			// It did not answer, and was stopped. Never false again. Written
			// with the bus locked, when it no longer uses memory.
			volatile bool		fDead;
			// S0ix: the function can be in D3hot, where its registers do not
			// answer.
			bool				fPoweredDown;
			bool				fSwitchedPorts;
			uint32				fCapabilities[2];
				// the first registers and HCSPARAMS1, to know after a
				// sleep that the registers answer
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A warm reset change that does not clear, for example a USB-C
			// port whose lanes all carry DisplayPort.
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			bool				fStuckWarmResetChange[XHCI_MAX_PORTS];
			// SPDX-SnippetEnd

			// Scratchpad
			uint32				fScratchpadCount;
			area_id				fScratchpadArea[XHCI_MAX_SCRATCHPADS];
			void *				fScratchpad[XHCI_MAX_SCRATCHPADS];

			// Devices
			struct xhci_device	fDevices[XHCI_MAX_DEVICES];
			int32				fContextSizeShift; // 0/1 for 32/64 bytes

			// Transfers
			mutex				fFinishedLock;
			DoublyLinkedList<xhci_td> fFinishedList;
			sem_id				fFinishTransfersSem;
			thread_id			fFinishThread;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Whose transfer the finish thread has now, how many TDs it took from
			// the list, and how many of them it is done with. With fFinishedLock.
			Pipe*				fFinishingPipe;
			int64				fTakenCount;
			int64				fDoneCount;
			// SPDX-SnippetEnd

			// Events
			sem_id				fEventSem;
			thread_id			fEventThread;
			mutex				fEventLock;
			uint16				fEventIdx;
			uint16				fCmdIdx;
			uint8				fEventCcs;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			int32				fEventPosition;
				// fEventIdx, and fEventCcs in the upper half, in one piece
			uint16				fCmdEventIdx;
			uint8				fCmdEventCcs;
				// where the answer to the last command can be
			bigtime_t			fCommandTime;
				// how long that answer took
			// SPDX-SnippetEnd
			uint8				fCmdCcs;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Transfer error log rate limiting. ProcessEvents() holds
			// fEventLock around HandleTransferComplete().
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 David Beckman
			// SPDX-License-Identifier: MIT
			bigtime_t			fLastTransferErrorLog;
			uint32				fSuppressedTransferErrors;
			uint8				fLastTransferErrorCode;
			// SPDX-SnippetEnd

			uint32				fExitLatMax;
};


class XHCIRootHub : public Hub {
public:
									XHCIRootHub(Object *rootObject,
										int8 deviceAddress);

static	status_t					ProcessTransfer(XHCI *ehci,
										Transfer *transfer);
};


#endif // !XHCI_H
