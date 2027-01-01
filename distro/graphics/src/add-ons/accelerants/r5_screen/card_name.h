/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef CARD_NAME_H
#define CARD_NAME_H


#include <SupportDefs.h>


// The name that the card has with R5's own driver, radeon_hd or intel_extreme, by its
// PCI number. NULL for a card that the driver does not know or has no name for; Haiku's
// list of PCI devices may have one (pci_card_name.h).
const char*		amd_card_name(uint16 device);
const char*		intel_card_name(uint16 device);


#endif	/* CARD_NAME_H */
