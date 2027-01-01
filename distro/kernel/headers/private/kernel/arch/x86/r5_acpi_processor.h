/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The ACPI processor handshake (issue #5614): the platform _OSC of \_SB and
 * the processor _OSC or _PDC, done once by the kernel before the cpufreq and
 * cpuidle modules are loaded, the way Linux does it in acpi_bus_init()
 * (drivers/acpi/bus.c, drivers/acpi/acpi_processor.c,
 * drivers/acpi/processor_pdc.c). docs/POWER.md, "ACPI processor handshake".
 */
#ifndef _KERNEL_ARCH_X86_R5_ACPI_PROCESSOR_H
#define _KERNEL_ARCH_X86_R5_ACPI_PROCESSOR_H


#include <OS.h>


// The processor capabilities of the Intel "Processor Vendor-Specific ACPI"
// interface, as include/acpi/proc_cap_intel.h in Linux names them.
#define R5_ACPI_PROC_CAP_P_FFH				0x0001
#define R5_ACPI_PROC_CAP_C_C1_HALT			0x0002
#define R5_ACPI_PROC_CAP_T_FFH				0x0004
#define R5_ACPI_PROC_CAP_SMP_C1PT			0x0008
#define R5_ACPI_PROC_CAP_SMP_C2C3			0x0010
#define R5_ACPI_PROC_CAP_SMP_P_SWCOORD		0x0020
#define R5_ACPI_PROC_CAP_SMP_C_SWCOORD		0x0040
#define R5_ACPI_PROC_CAP_SMP_T_SWCOORD		0x0080
#define R5_ACPI_PROC_CAP_C_C1_FFH			0x0100
#define R5_ACPI_PROC_CAP_C_C2C3_FFH			0x0200
#define R5_ACPI_PROC_CAP_SMP_P_HWCOORD		0x0800
	// Linux: "collaborative processor performance control"; FreeBSD
	// (ACPI_CAP_INTR_CPPC): the OS handles the CPPC notifications itself.
	// The same bit.
#define R5_ACPI_PROC_CAP_COLLAB_PROC_PERF	0x1000

// The platform-wide _OSC of \_SB, capabilities DWORD 2 (include/linux/acpi.h)
#define R5_OSC_SB_CPC_SUPPORT				0x00000020
#define R5_OSC_SB_CPCV2_SUPPORT				0x00000040
#define R5_OSC_SB_CPC_FLEXIBLE_ADR_SPACE	0x00004000


enum {
	R5_ACPI_PROCESSOR_NOT_RUN = 0,
	R5_ACPI_PROCESSOR_NO_ACPI,
	R5_ACPI_PROCESSOR_OSC,
		// every processor accepted the _OSC
	R5_ACPI_PROCESSOR_PDC,
		// an _OSC failed, so every processor got _PDC, and took it
	R5_ACPI_PROCESSOR_NOT_TOLD,
		// a CPU's processor took neither _OSC nor _PDC, or no processor
		// was found: firmware that left HWP off must keep it off (#5614)
	R5_ACPI_PROCESSOR_NO_METHODS,
		// no processor has an _OSC or a _PDC, so there is nothing to tell and
		// the firmware cannot wait for it (#5637)
};


#ifdef __cplusplus
extern "C" {
#endif

/*!	Runs the handshake once; later calls do nothing. Called from
	arch_cpu_init_post_modules(), before the cpufreq module is loaded.
*/
void r5_acpi_processor_handshake(void);

/*!	How the handshake went (R5_ACPI_PROCESSOR_*), and the capability word
	it sent. Only R5_ACPI_PROCESSOR_OSC and R5_ACPI_PROCESSOR_PDC mean that
	the firmware was told about every CPU. For the cpuidle and cpufreq
	modules, which must not evaluate _OSC or _PDC themselves.
*/
int32 r5_acpi_processor_result(uint32* capabilities);

/*!	The R5_OSC_SB_* bits the firmware granted in the platform _OSC of \_SB,
	0 when it granted none or has no such _OSC. Linux keeps the same as
	osc_sb_cppc2_support_acked and osc_cpc_flexible_adr_space_confirmed;
	amd_cppc_acpi.cpp gates the _CPC registers on it as cppc_acpi.c does.
*/
uint32 r5_acpi_platform_control(void);

#ifdef __cplusplus
}
#endif


#endif	// _KERNEL_ARCH_X86_R5_ACPI_PROCESSOR_H
