/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef PCI_CARD_NAME_H
#define PCI_CARD_NAME_H


#include <SupportDefs.h>


// Fits accelerant_device_info::name.
static const size_t kCardNameSize = 32;


// The name of an Intel or AMD graphics card in Haiku's list of PCI devices, the one
// that Device Manager shows, in the short form that people know: "Intel UHD Graphics".
// False when the list does not have the card; the name is empty then.
bool pci_card_name(uint16 vendor, uint16 device, char name[kCardNameSize]);


#endif	/* PCI_CARD_NAME_H */
