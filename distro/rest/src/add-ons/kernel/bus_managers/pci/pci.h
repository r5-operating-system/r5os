/*
 * Copyright 2003-2008, Marcus Overhagen. All rights reserved.
 * Copyright 2005-2008, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 */
#ifndef __PCI_H__
#define __PCI_H__

#include <bus/PCI.h>

#include <VectorMap.h>

#include "pci_msi.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <r5_pci_extended.h>
// SPDX-SnippetEnd


#define TRACE_PCI
#ifdef TRACE_PCI
#	define TRACE(x) dprintf x
#else
#	define TRACE(x)
#endif

struct PCIDev;


class PCIResourceWindow {
public:
	status_t		AllocateResource(uint64 size, uint64 alignment, pci_resource_range& out, uint8 flags);
	void			FreeResource(pci_resource_range resource);
	status_t		ReserveResource(uint64 start, uint64 size, pci_resource_range& out);

private:
	void			_MergeResourcesAt(int lower, int upper);

	Vector<pci_resource_range> fResources;
};


struct PCIBus {
	PCIDev *			parent;
	PCIDev *			child;
	uint8				domain;
	uint8				bus;

	PCIResourceWindow	io_window;
	PCIResourceWindow	memory_window;
};


struct PCIDev {
	PCIDev *			next;
	PCIBus *			parent;
	PCIBus *			child;
	uint8				domain;
	uint8				bus;
	uint8				device;
	uint8				function;
	pci_info			info;

	msi_info			msi;
	msix_info			msix;
	ht_mapping_info		ht_mapping;

	pci_resource_range	bar[6];

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// what a sleep needs (docs/POWER.md, section 6)
	bool				used_by_old_module = false;
		// an old-style driver programs it
	bool				config_saved = false;
	bool				powered_down = false;
		// R5 put it into D3hot
	uint32				wake_sources = 0;
		// R5_WAKE_*, while its PME is on for a sleep
	uint32				saved_config[64];
	r5_pci_extended_state	extended = {};
		// only for a sleep in which R5 powers the devices down
	// SPDX-SnippetEnd
};


struct domain_data {
	~domain_data()
	{
#if !(defined(__i386__) || defined(__x86_64__))
		if (io_port_area >= 0)
			delete_area(io_port_area);
#endif
	}

	// These two are set in PCI::AddController:
	pci_controller_module_info *controller;
	void *				controller_cookie;
	device_node *		root_node;
	PCIBus *			bus;

	// All the rest is set in PCI::InitDomainData
	int					max_bus_devices;
	Vector<pci_resource_range> ranges;

#if !(defined(__i386__) || defined(__x86_64__))
	area_id				io_port_area = -1;
	uint8 *				io_port_adr = NULL;
#endif
};


class PCI {
public:
							PCI();
							~PCI();

			void			InitDomainData(domain_data &data);
			void			InitBus(PCIBus *bus);

			status_t		AddController(pci_controller_module_info *controller,
								void *controllerCookie, device_node *rootNode,
								domain_data **domainData);

			status_t		LookupRange(uint32 type, phys_addr_t pciAddr,
								uint8 &domain, pci_resource_range &range, uint8 **mappedAdr = NULL);

			status_t		GetNthInfo(long index, pci_info *outInfo);

			status_t		ReadConfig(uint8 domain, uint8 bus, uint8 device,
								uint8 function, uint16 offset, uint8 size,
								uint32 *value);
			uint32			ReadConfig(uint8 domain, uint8 bus, uint8 device,
								uint8 function, uint16 offset, uint8 size);
			uint32			ReadConfig(PCIDev *device, uint16 offset,
								uint8 size);

			status_t		WriteConfig(uint8 domain, uint8 bus, uint8 device,
								uint8 function, uint16 offset, uint8 size,
								uint32 value);
			status_t		WriteConfig(PCIDev *device, uint16 offset,
								uint8 size, uint32 value);

			status_t		FindCapability(uint8 domain, uint8 bus,
								uint8 device, uint8 function, uint8 capID,
								uint8 *offset = NULL);
			status_t		FindCapability(PCIDev *device, uint8 capID,
								uint8 *offset = NULL);
			status_t		FindExtendedCapability(uint8 domain, uint8 bus,
								uint8 device, uint8 function, uint16 capID,
								uint16 *offset = NULL);
			status_t		FindExtendedCapability(PCIDev *device,
								uint16 capID, uint16 *offset = NULL);
			status_t		FindHTCapability(uint8 domain, uint8 bus,
								uint8 device, uint8 function, uint16 capID,
								uint8 *offset);
			status_t		FindHTCapability(PCIDev *device,
								uint16 capID, uint8 *offset = NULL);

			status_t		ResolveVirtualBus(uint8 virtualBus, uint8 *domain,
								uint8 *bus);

			PCIDev *		FindDevice(uint8 domain, uint8 bus, uint8 device,
								uint8 function);

			void			ClearDeviceStatus(PCIBus *bus, bool dumpStatus);

			uint8			GetPowerstate(PCIDev *device);
			status_t		GetPowerstate(uint8 domain, uint8 bus, uint8 device,
								uint8 function, uint8* state);
			void			SetPowerstate(PCIDev *device, uint8 state);
			status_t		SetPowerstate(uint8 domain, uint8 bus, uint8 device,
								uint8 function, uint8 newState);

			void			RefreshDeviceInfo();

			status_t		UpdateInterruptLine(uint8 domain, uint8 bus,
								uint8 device, uint8 function,
								uint8 newInterruptLineValue);

			uint32			GetMSICount(PCIDev *device);
			status_t		ConfigureMSI(PCIDev *device, uint32 count, uint32 *startVector);
			status_t		UnconfigureMSI(PCIDev *device);
			status_t		EnableMSI(PCIDev *device);
			status_t		DisableMSI(PCIDev *device);
			uint32			GetMSIXCount(PCIDev *device);
			status_t		ConfigureMSIX(PCIDev *device, uint32 count, uint32 *startVector);
			status_t		EnableMSIX(PCIDev *device);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void			SaveConfiguration();
			status_t		RestoreConfiguration();
			void			PowerDown(PCIBus* bus);
			bool			PowerDownDevice(PCIDev* device);
			void			CheckWakeDevices();
			status_t		CheckSleep(char* reason, size_t size);
			void			NoteOldModuleUse(uint8 domain, uint8 bus,
								uint8 device, uint8 function);
			// SPDX-SnippetEnd

private:
			void			_EnumerateBus(uint8 domain, uint8 bus,
								uint8 *subordinateBus = NULL);

			void			_FixupDevices(uint8 domain, uint8 bus);

			void			_DiscoverBus(PCIBus *bus);
			void			_DiscoverDevice(PCIBus *bus, uint8 dev,
								uint8 function);

			PCIDev *		_CreateDevice(PCIBus *parent, uint8 dev,
								uint8 function);
			PCIBus *		_CreateBus(PCIDev *parent, uint8 domain,
								uint8 bus);

			status_t		_ReadConfig(domain_data *domain, uint8 bus, uint8 device,
								uint8 function, uint16 offset, uint8 size,
								uint32 *value);
			status_t		_WriteConfig(domain_data *domain, uint8 bus, uint8 device,
								uint8 function, uint16 offset, uint8 size,
								uint32 value);

			status_t		_GetNthInfo(PCIBus *bus, long *currentIndex,
								long wantIndex, pci_info *outInfo);
			void			_ReadBasicInfo(PCIDev *dev);
			void			_ReadHeaderInfo(PCIDev *dev);

			void			_ConfigureBridges(PCIBus *bus);
			void			_ReserveBARs(PCIBus *bus);
			void			_AssignBARs(PCIBus *bus);
			void			_RefreshDeviceInfo(PCIBus *bus);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void			_SaveConfiguration(PCIBus* bus);
			void			_SaveDeviceConfiguration(PCIDev* device);
			status_t		_RestoreConfiguration(PCIBus* bus,
								bigtime_t end);
			status_t		_RestoreDeviceConfiguration(PCIDev* device,
								bigtime_t end);
			bool			_RestoreConfig(PCIDev* device, uint16 offset,
								uint8 size, uint32 value);
			void			_RestoreMSIX(PCIDev* device, uint8 capability);
			void			_RestoreLink(PCIDev* port);
			void			_PowerUp(PCIDev* device);
			void			_StopWake(PCIDev* device);
			void			_CheckWakeDevices(PCIBus* bus);
			bool			_GetVirtualBus(PCIDev* device,
								uint8& virtualBus);
			status_t		_CheckSleep(PCIBus* bus, device_node* root,
								char* reason, size_t size);
			// SPDX-SnippetEnd

			uint64			_BarSize(uint64 bits);
			size_t			_GetBarInfo(PCIDev *dev, uint8 offset,
								uint32 &ramAddress, uint32 &pciAddress,
								uint32 &size, uint8 &flags,
								uint32 *highRAMAddress = NULL,
								uint32 *highPCIAddress = NULL,
								uint32 *highSize = NULL);
			void			_GetRomBarInfo(PCIDev *dev, uint8 offset,
								uint32 &address, uint32 *size = NULL,
								uint8 *flags = NULL);

public:
			domain_data *	_GetDomainData(uint8 domain);

private:
			status_t		_CreateVirtualBus(uint8 domain, uint8 bus,
								uint8 *virtualBus);

			int				_NumFunctions(domain_data *domain, uint8 bus,
								uint8 device);
			PCIDev *		_FindDevice(PCIBus *current, uint8 domain,
								uint8 bus, uint8 device, uint8 function);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			uint16			_CommandForMSI(PCIDev* device);
			// SPDX-SnippetEnd
			void			_HtMSIMap(PCIDev *device, uint64 address);
			void			_ReadMSIInfo(PCIDev *device);
			void			_ReadMSIXInfo(PCIDev *device);
			void			_ReadHtMappingInfo(PCIDev *device);
			status_t		_UnconfigureMSIX(PCIDev *device);
			status_t		_DisableMSIX(PCIDev *device);

private:
	enum { MAX_PCI_DOMAINS = 8 };

	domain_data				fDomainData[MAX_PCI_DOMAINS];
	uint8					fDomainCount;
	bool					fBusEnumeration;

	typedef VectorMap<uint8, uint16> VirtualBusMap;

	VirtualBusMap			fVirtualBusMap;
	int						fNextVirtualBus;
};

extern PCI *gPCI;



extern "C" {

status_t	pci_init(void);
status_t	pci_init_deferred(void);
void		pci_uninit(void);

long		pci_get_nth_pci_info(long index, pci_info *outInfo);

uint32		pci_read_config(uint8 virtualBus, uint8 device, uint8 function,
				uint16 offset, uint8 size);
void		pci_write_config(uint8 virtualBus, uint8 device, uint8 function,
				uint16 offset, uint8 size, uint32 value);

void		__pci_resolve_virtual_bus(uint8 virtualBus, uint8 *domain, uint8 *bus);

}

#endif	/* __PCI_H__ */
