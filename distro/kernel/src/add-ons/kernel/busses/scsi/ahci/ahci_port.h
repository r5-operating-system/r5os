/*
 * Copyright 2007-2008, Marcus Overhagen. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _AHCI_PORT_H
#define _AHCI_PORT_H


#include <ATAInfoBlock.h>

#include "ahci_defs.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "ahci_flush.h"
// SPDX-SnippetEnd


class AHCIController;
class sata_request;

class AHCIPort {
public:
				AHCIPort(AHCIController *controller, int index);
				~AHCIPort();

	status_t	Init1();
	status_t	Init2();
	void		Uninit();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void		InitRegisters();
	status_t	Suspend(bigtime_t end);
	void		StartWake();
	bool		ContinueWake(bigtime_t now);
	status_t	FinishWake();
	// SPDX-SnippetEnd

	void		Interrupt();
	void		InterruptErrorHandler(uint32 is);


	void		ScsiExecuteRequest(scsi_ccb *request);
	uchar		ScsiAbortRequest(scsi_ccb *request);
	uchar		ScsiTerminateRequest(scsi_ccb *request);
	uchar		ScsiResetDevice();
	void		ScsiGetRestrictions(bool *isATAPI, bool *noAutoSense, uint32 *maxBlocks);

private:
	void		ScsiTestUnitReady(scsi_ccb *request);
	void		ScsiInquiry(scsi_ccb *request);
	void		ScsiVPDInquiry(scsi_ccb* request, ata_device_infoblock* ataData);

	void		ScsiReadCapacity(scsi_ccb *request);
	void		ScsiReadCapacity16(scsi_ccb *request);
	void		ScsiReadWrite(scsi_ccb *request, uint64 lba, size_t sectorCount, bool isWrite);
	void		ScsiSynchronizeCache(scsi_ccb *request);
	void		ScsiUnmap(scsi_ccb* request,
					struct scsi_unmap_parameter_list* unmapBlocks);

	void		ExecuteSataRequest(sata_request *request, bool isWrite = false);

	void		ResetDevice();
	status_t	PortReset();
	status_t	Probe();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t	_SleepCommand(uint8 command, bigtime_t end);
	void		_StartLink();

	// SPDX-SnippetEnd
	bool		Enable();
	bool		Disable();

	void		FlushPostedWrites();
	void		DumpD2HFis();
	void		DumpHBAState();

	void		StartTransfer();
	status_t	WaitForTransfer(int *tfd, bigtime_t timeout);
	void		FinishTransfer();

	inline	void				_ClearErrorRegister();

//	uint8 *		SetCommandFis(volatile command_list_entry *cmd, volatile fis *fis, const void *data, size_t dataSize);
	status_t	FillPrdTable(volatile prd *prdTable, int *prdCount, int prdMax, const void *data, size_t dataSize);
	status_t	FillPrdTable(volatile prd *prdTable, int *prdCount, int prdMax, const physical_entry *sgTable, int sgCount, size_t dataSize);

private:
	AHCIController*			fController;
	int						fIndex;
	volatile ahci_port *	fRegs;
	area_id					fArea;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	phys_addr_t				fPhysicalAddress;
	bigtime_t				fBusyLimit;
		// how long Probe() waits for a disk that is busy
	bigtime_t				fLinkStart;
	bool					fAwake;
	bool					fMessageRetried;
	uint8					fFlushCommand;
		// 0: the disk has no cache to flush
	bool					fFlushPromised;
		// see ahci_flush_command()
	bool					fFlushFailed;
		// at Suspend(), and no flush has reported it yet
	// SPDX-SnippetEnd
	spinlock						fSpinlock;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ahci_command					fCommand;
		// belongs to fSpinlock
	// SPDX-SnippetEnd
	sem_id							fRequestSem;
	sem_id							fResponseSem;
	bool							fDevicePresent;
	bool							fUse48BitCommands;
	uint32							fSectorSize;
	uint32							fPhysicalSectorSize;
	uint64							fSectorCount;
	bool							fIsATAPI;
	bool							fTestUnitReadyActive;
	bool							fPortReset;
	bool							fTrimSupported;
	bool							fTrimReturnsZeros;
	uint32							fMaxTrimRangeBlocks;

	volatile fis *					fFIS;
	volatile command_list_entry *	fCommandList;
	volatile command_table *		fCommandTable;
	volatile prd *					fPRDTable;
};


inline void
AHCIPort::FlushPostedWrites()
{
	volatile uint32 dummy = fRegs->cmd;
	dummy = dummy;
}


#endif	// _AHCI_PORT_H
