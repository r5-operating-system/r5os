/*
 * Copyright 2004-2009, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 *
 * R5 changes (Disable IOMMU) are marked with SPDX-Snippet tags,
 * copyright 2026 R5 Operating System Contributors, MIT.
 */
#ifndef _SYSTEM_SAFEMODE_DEFS_H
#define _SYSTEM_SAFEMODE_DEFS_H


#define B_SAFEMODE_4_GB_MEMORY_LIMIT		"4gb_memory_limit"
#define B_SAFEMODE_256_TB_MEMORY_LIMIT		"256tb_memory_limit"
#define B_SAFEMODE_DISABLE_USER_ADD_ONS		"disable_user_addons"
#define B_SAFEMODE_FAIL_SAFE_VIDEO_MODE		"fail_safe_video_mode"

#define B_SAFEMODE_DISABLE_ACPI				"disable_acpi"
#define B_SAFEMODE_DISABLE_APIC				"disable_apic"
#define B_SAFEMODE_DISABLE_APM				"disable_apm"
#define B_SAFEMODE_DISABLE_BIOS_CALLS		"disable_bios_calls"
#define B_SAFEMODE_DISABLE_HYPER_THREADING	"disable_hyperthreading"
#define B_SAFEMODE_DISABLE_IDE_DMA			"disable_ide_dma"
#define B_SAFEMODE_DISABLE_IOAPIC			"disable_ioapic"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#define B_SAFEMODE_DISABLE_IOMMU			"disable_iommu"
	// R5: the IOMMU stays off, whatever the kernel settings say
// SPDX-SnippetEnd
#define B_SAFEMODE_DISABLE_PAT				"disable_pat"
#define B_SAFEMODE_DISABLE_SMEP_SMAP		"disable_smep_smap"
#define B_SAFEMODE_DISABLE_SMP				"disable_smp"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#define B_SAFEMODE_DISABLE_UMIP				"disable_umip"
// SPDX-SnippetEnd
#define B_SAFEMODE_DISABLE_X2APIC			"disable_x2apic"


#endif	/* _SYSTEM_SAFEMODE_DEFS_H */
