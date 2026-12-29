/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Numbers of the PCI standard that the drivers and lx/pci.h use by Linux's
 * names. The values are of the PCI Local Bus and PCI Express Base
 * Specifications.
 */
#ifndef R5_PCI_NUMBERS_H
#define R5_PCI_NUMBERS_H


/* one line of a driver's list of cards; a line of zeros ends it */
struct pci_device_id {
	u32 vendor;
	u32 device;
	u32 subvendor;
	u32 subdevice;
	u32 class;
	u32 class_mask;
	unsigned long driver_data;
	u32 override_only;
};
typedef unsigned long kernel_ulong_t;

/* the header */
#define PCI_CFG_SPACE_SIZE	256
#define PCI_CFG_SPACE_EXP_SIZE	4096
#define PCI_VENDOR_ID		0x00
#define PCI_DEVICE_ID		0x02
#define PCI_COMMAND		0x04
#define PCI_COMMAND_IO		0x0001
#define PCI_COMMAND_MEMORY	0x0002
#define PCI_COMMAND_MASTER	0x0004
#define PCI_STATUS		0x06
#define PCI_STATUS_CAP_LIST	0x0010
#define PCI_REVISION_ID		0x08
#define PCI_CLASS_DEVICE	0x0a
/* in the capabilities for MSI-X and for reports of errors */
#define PCI_MSIX_FLAGS		0x02
#define PCI_MSIX_FLAGS_ENABLE	0x8000
#define PCI_ERR_UNCOR_STATUS	0x04
#define PCI_ERR_COR_STATUS	0x10
#define PCI_EXP_DEVCAP2_ATOMIC_COMP32	0x0080
#define PCI_EXP_DEVCAP2_ATOMIC_COMP64	0x0100
#define PCI_HEADER_TYPE_BRIDGE	1
#define PCI_BASE_ADDRESS_0	0x10
#define PCI_BASE_ADDRESS_1	0x14
#define PCI_BASE_ADDRESS_2	0x18
#define PCI_BASE_ADDRESS_3	0x1c
#define PCI_BASE_ADDRESS_4	0x20
#define PCI_BASE_ADDRESS_5	0x24
#define PCI_BASE_ADDRESS_MEM_TYPE_MASK	0x06
#define PCI_BASE_ADDRESS_MEM_TYPE_32	0x00
#define PCI_BASE_ADDRESS_MEM_TYPE_1M	0x02
#define PCI_BASE_ADDRESS_MEM_TYPE_64	0x04
#define PCI_BASE_ADDRESS_MEM_MASK	(~0x0ful)
#define PCI_PRIMARY_BUS		0x18
#define PCI_SECONDARY_BUS	0x19
#define PCI_ROM_ADDRESS		0x30
#define PCI_ROM_ADDRESS_ENABLE	0x01
#define PCI_ROM_ADDRESS_MASK	(~0x7ffu)
#define PCI_CAPABILITY_LIST	0x34
#define PCI_INTERRUPT_LINE	0x3c

/* capabilities */
#define PCI_CAP_LIST_ID		0
#define PCI_CAP_LIST_NEXT	1
#define PCI_CAP_ID_PM		0x01
#define PCI_CAP_ID_MSI		0x05
#define PCI_CAP_ID_EXP		0x10
#define PCI_CAP_ID_MSIX		0x11
#define PCI_PM_CTRL		4
#define PCI_PM_CTRL_STATE_MASK	0x0003
#define PCI_MSI_FLAGS		2
#define PCI_MSI_FLAGS_ENABLE	0x0001
#define PCI_MSI_FLAGS_64BIT	0x0080
#define PCI_MSI_FLAGS_MASKBIT	0x0100
#define PCI_EXT_CAP_ID(header)	((header) & 0xffff)
#define PCI_EXT_CAP_NEXT(header)	(((header) >> 20) & 0xffc)
#define PCI_EXT_CAP_ID_ERR	0x01
#define PCI_EXT_CAP_ID_VNDR	0x0b
#define PCI_EXT_CAP_ID_LTR	0x18

/* PCI Express, from the start of that capability */
#define PCI_EXP_FLAGS		0x02
#define PCI_EXP_FLAGS_TYPE	0x00f0
#define PCI_EXP_TYPE_ENDPOINT	0x0
#define PCI_EXP_TYPE_ROOT_PORT	0x4
#define PCI_EXP_TYPE_UPSTREAM	0x5
#define PCI_EXP_TYPE_DOWNSTREAM	0x6
#define PCI_EXP_DEVCTL		0x08
#define PCI_EXP_DEVCTL_PAYLOAD	0x00e0
#define PCI_EXP_DEVCTL_READRQ	0x7000
#define PCI_EXP_DEVSTA		0x0a
#define PCI_EXP_DEVSTA_TRPND	0x0020
#define PCI_EXP_LNKCAP		0x0c
#define PCI_EXP_LNKCAP_SLS	0x0000000f
#define PCI_EXP_LNKCAP_SLS_2_5GB	1
#define PCI_EXP_LNKCAP_SLS_5_0GB	2
#define PCI_EXP_LNKCAP_MLW	0x000003f0
#define PCI_EXP_LNKCAP_CLKPM	0x00040000
#define PCI_EXP_LNKCTL		0x10
#define PCI_EXP_LNKCTL_HAWD	0x0200
#define PCI_EXP_LNKSTA		0x12
#define PCI_EXP_LNKSTA_CLS	0x000f
#define PCI_EXP_LNKSTA_NLW	0x03f0
#define PCI_EXP_LNKSTA_NLW_SHIFT	4
#define PCI_EXP_DEVCTL2		0x28
#define PCI_EXP_DEVCTL2_LTR_EN	0x0400
#define PCI_EXP_LNKCAP2		0x2c
#define PCI_EXP_LNKCAP2_SLS_2_5GB	0x02
#define PCI_EXP_LNKCAP2_SLS_5_0GB	0x04
#define PCI_EXP_LNKCAP2_SLS_8_0GB	0x08
#define PCI_EXP_LNKCAP2_SLS_16_0GB	0x10
#define PCI_EXP_LNKCAP2_SLS_32_0GB	0x20
#define PCI_EXP_LNKCAP2_SLS_64_0GB	0x40
#define PCI_EXP_LNKCTL2		0x30
#define PCI_EXP_LNKCTL2_TLS	0x000f
#define PCI_EXP_LNKCTL2_TLS_2_5GT	1
#define PCI_EXP_LNKCTL2_TLS_5_0GT	2
#define PCI_EXP_LNKCTL2_TLS_8_0GT	3
#define PCI_EXP_LNKCTL2_ENTER_COMP	0x0010
#define PCI_EXP_LNKCTL2_TX_MARGIN	0x0380

/* kinds of devices, and makers */
#define PCI_BASE_CLASS_DISPLAY	0x03
#define PCI_CLASS_DISPLAY_VGA	0x0300
#define PCI_CLASS_DISPLAY_3D	0x0302
#define PCI_CLASS_DISPLAY_OTHER	0x0380
#define PCI_CLASS_SERIAL_USB_XHCI	0x0c0330
#define PCI_CLASS_ACCELERATOR_PROCESSING	0x1200
#define PCI_VENDOR_ID_ATI	0x1002
#define PCI_VENDOR_ID_AMD	0x1022
#define PCI_VENDOR_ID_DELL	0x1028
#define PCI_VENDOR_ID_APPLE	0x106b
#define PCI_VENDOR_ID_INTEL	0x8086


#endif	/* R5_PCI_NUMBERS_H */
