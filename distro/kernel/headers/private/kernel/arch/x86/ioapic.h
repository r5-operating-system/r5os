/*
 * Copyright 2011, Michael Lotz, mmlr@mlotz.ch.
 * Distributed under the terms of the MIT License.
 */
#ifndef _KERNEL_ARCH_x86_IOAPIC_H
#define _KERNEL_ARCH_x86_IOAPIC_H

#include <SupportDefs.h>

struct kernel_args;

bool ioapic_is_interrupt_available(int32 gsi);

void ioapic_init(kernel_args* args);
void ioapic_routing_init();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
void ioapic_suspend();
void ioapic_resume();
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool ioapic_in_use();
// SPDX-SnippetEnd

#endif // _KERNEL_ARCH_x86_IOAPIC_H
