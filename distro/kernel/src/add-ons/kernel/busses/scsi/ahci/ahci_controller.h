/*
 * Copyright 2007, Marcus Overhagen. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _AHCI_CONTROLLER_H
#define _AHCI_CONTROLLER_H


#include "ahci_defs.h"
#include "ahci_port.h"


class AHCIController {
public:
							AHCIController(device_node *node,
								pci_device_module_info *pciModule,
								pci_device *pciDevice);
							~AHCIController();

			status_t		Init();
			void			Uninit();

			void			ExecuteRequest(scsi_ccb *request);
			uchar			AbortRequest(scsi_ccb *request);
			uchar			TerminateRequest(scsi_ccb *request);
			uchar			ResetDevice(uchar targetID, uchar targetLUN);
			void			GetRestrictions(uchar targetID, bool *isATAPI,
								bool *noAutoSense, uint32 *maxBlocks);

			device_node *	DeviceNode() { return fNode; }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT

			status_t		Suspend();
			status_t		Resume();
			// SPDX-SnippetEnd

private:
			bool			IsDevicePresent(uint device);
			status_t		ResetController();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void			_EnableJMicronAHCI();
			status_t		_WakePorts(int count, bigtime_t limit);
			// SPDX-SnippetEnd
			void			FlushPostedWrites();

	static	int32			Interrupt(void *data);

	friend class AHCIPort;

private:
	device_node *			fNode;
	pci_device_module_info *fPCI;
	pci_device *			fPCIDevice;
	uint16					fPCIVendorID;
	uint16					fPCIDeviceID;
	uint32					fFlags;

	volatile ahci_hba *		fRegs;
	area_id					fRegsArea;
	int						fCommandSlotCount;
	int						fPortCount;
	uint32					fPortImplementedMask;
	uint32					fIRQ;
	bool					fUseMSI;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool					fAsleep;
	uint32					fVersion;
		// to know after a sleep that the registers answer
	// SPDX-SnippetEnd
	AHCIPort *				fPort[32];

// --- Instance check workaround begin
	port_id fInstanceCheck;
// --- Instance check workaround end

};


inline void
AHCIController::FlushPostedWrites()
{
	volatile uint32 dummy = fRegs->ghc;
	dummy = dummy;
}

#endif	// _AHCI_CONTROLLER_H
