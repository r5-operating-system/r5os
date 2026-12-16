/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The ACPI processor handshake (issue #5614, docs/POWER.md "ACPI processor
 * handshake"). The order and the bits follow Linux, not its code:
 *
 * - acpi_bus_init() (drivers/acpi/bus.c) first negotiates the platform
 *   _OSC of \_SB (acpi_bus_osc_negotiate_platform_control(), a query and
 *   then the request with what the firmware acknowledged,
 *   acpi_osc_handshake()), then evaluates the processor _OSC of every
 *   processor that is present (acpi_early_processor_osc(),
 *   drivers/acpi/acpi_processor.c). If one of those fails, every processor
 *   gets _PDC instead (acpi_early_processor_set_pdc(),
 *   drivers/acpi/processor_pdc.c).
 * - The capability word is arch_acpi_set_proc_cap_bits()
 *   (arch/x86/include/asm/acpi.h), including "collaborative processor
 *   performance control" (bit 12) when the CPU has HWP. FreeBSD sets the
 *   same bit, as "native interrupt handling for CPPC notifications", when
 *   the CPU has HWP notifications (sys/dev/acpica/acpi_cpu.c, commit
 *   67f2a563bfca, FreeBSD PR 253288): without it the SMM code of
 *   ThinkPads such as the X1 Carbon Gen 7 and 8 handles those
 *   notifications itself and hangs once the OS enables HWP.
 *
 * It runs once, from arch_cpu_init_post_modules(), so before any cpufreq
 * module enables HWP and whatever cpuidle module is chosen. The _OSC and
 * _PDC methods may load the processor SSDTs (_CST, _PSS, _CPC), so this
 * also comes before anything reads those.
 */


#include <arch/x86/r5_acpi_processor.h>

#include <stdlib.h>
#include <string.h>

#include <ACPI.h>
#include <KernelExport.h>

#include <arch/x86/arch_cpu.h>
#include <cpu.h>
#include <smp.h>


// _OSC capabilities DWORD 1 (include/linux/acpi.h)
static const uint32 kOSCQueryEnable = 0x00000001;
static const uint32 kOSCRequestError = 0x00000002;
static const uint32 kOSCInvalidUUIDError = 0x00000004;
static const uint32 kOSCInvalidRevisionError = 0x00000008;
static const uint32 kOSCCapabilitiesMaskError = 0x00000010;
static const uint32 kOSCErrorMask = kOSCRequestError | kOSCInvalidUUIDError
	| kOSCInvalidRevisionError | kOSCCapabilitiesMaskError;

static const uint32 kOSCRevision = 1;
static const uint32 kPDCRevision = 1;

// 0811B06E-4A27-44F9-8D60-3CBBC22E7B48, the platform-wide capabilities
static const uint8 kPlatformUUID[16] = {
	0x6e, 0xb0, 0x11, 0x08, 0x27, 0x4a, 0xf9, 0x44,
	0x8d, 0x60, 0x3c, 0xbb, 0xc2, 0x2e, 0x7b, 0x48
};
// 4077A616-290C-47BE-9EBD-D87058713953, the Intel processor capabilities
static const uint8 kProcessorUUID[16] = {
	0x16, 0xa6, 0x77, 0x40, 0x0c, 0x29, 0xbe, 0x47,
	0x9e, 0xbd, 0xd8, 0x70, 0x58, 0x71, 0x39, 0x53
};

// Processor objects and processor devices (ACPI0007) together
static const int32 kMaxProcessors = SMP_MAX_CPUS * 2;

struct processor {
	acpi_handle	handle;
	int32		cpu;
	char		name[64];
};

static int32 sResult = R5_ACPI_PROCESSOR_NOT_RUN;
static uint32 sCapabilities;
static uint32 sPlatformControl;


/*!	Evaluates _OSC with \a count capability words. On B_OK, \a returned
	holds the words the firmware returned.
*/
static status_t
evaluate_osc(acpi_module_info* acpi, acpi_handle handle, const uint8* uuid,
	const uint32* capabilities, uint32 count, uint32* returned)
{
	acpi_object_type arguments[4];
	arguments[0].object_type = ACPI_TYPE_BUFFER;
	arguments[0].buffer.length = 16;
	arguments[0].buffer.buffer = (void*)uuid;
	arguments[1].object_type = ACPI_TYPE_INTEGER;
	arguments[1].integer.integer = kOSCRevision;
	arguments[2].object_type = ACPI_TYPE_INTEGER;
	arguments[2].integer.integer = count;
	arguments[3].object_type = ACPI_TYPE_BUFFER;
	arguments[3].buffer.length = count * sizeof(uint32);
	arguments[3].buffer.buffer = (void*)capabilities;

	acpi_objects list;
	list.count = 4;
	list.pointer = arguments;

	acpi_data output;
	output.pointer = NULL;
	output.length = ACPI_ALLOCATE_BUFFER;
	if (acpi->evaluate_method(handle, "_OSC", &list, &output) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (output.pointer == NULL)
		return B_BAD_DATA;

	acpi_object_type* object = (acpi_object_type*)output.pointer;
	status_t status = B_OK;
	if (object->object_type != ACPI_TYPE_BUFFER
		|| object->buffer.length != count * sizeof(uint32)) {
		// "Invalid _OSC return buffer" in acpi_eval_osc()
		status = B_BAD_DATA;
	} else
		memcpy(returned, object->buffer.buffer, count * sizeof(uint32));

	free(output.pointer);
	return status;
}


/*!	acpi_osc_error_check(): whether the answer counts as a failure. */
static bool
osc_failed(const uint32* capabilities, const uint32* returned)
{
	uint32 errors = returned[0] & kOSCErrorMask;
	if ((capabilities[0] & kOSCQueryEnable) != 0)
		errors &= ~kOSCCapabilitiesMaskError;
	if (errors == 0)
		return false;

	// Only a query fails on the error bits, except an unknown UUID
	return (capabilities[0] & kOSCQueryEnable) != 0
		|| (errors & kOSCInvalidUUIDError) != 0;
}


/*!	acpi_bus_osc_negotiate_platform_control() for the bits R5 supports:
	R5 reads the _CPC registers (amd_pstates, amd_cppc_acpi.cpp), in every
	address space ACPI 6.2 allows.
*/
static void
negotiate_platform(acpi_module_info* acpi)
{
	acpi_handle handle;
	if (acpi->get_handle(NULL, "\\_SB", &handle) != B_OK) {
		dprintf("R5 ACPI: platform _OSC: no \\_SB\n");
		return;
	}

	uint32 support = R5_OSC_SB_CPC_SUPPORT | R5_OSC_SB_CPCV2_SUPPORT
		| R5_OSC_SB_CPC_FLEXIBLE_ADR_SPACE;
	uint32 capabilities[2] = { kOSCQueryEnable, support };
	uint32 returned[2] = {};

	// acpi_osc_handshake(): first the query
	status_t status = evaluate_osc(acpi, handle, kPlatformUUID, capabilities,
		2, returned);
	if (status != B_OK) {
		dprintf("R5 ACPI: platform _OSC: support 0x%08" B_PRIx32 ", not "
			"evaluated (%s)\n", support, strerror(status));
		return;
	}
	if (osc_failed(capabilities, returned)) {
		dprintf("R5 ACPI: platform _OSC: support 0x%08" B_PRIx32 ", query "
			"refused, status 0x%08" B_PRIx32 "\n", support, returned[0]);
		return;
	}

	uint32 queryStatus = returned[0];
	uint32 queried = returned[1];
	capabilities[1] &= returned[1];
	if (capabilities[1] == 0) {
		dprintf("R5 ACPI: platform _OSC: support 0x%08" B_PRIx32 ", query "
			"returned 0x%08" B_PRIx32 "/0x%08" B_PRIx32 ", nothing "
			"acknowledged\n", support, queryStatus, queried);
		return;
	}

	// then the request with what the query acknowledged
	capabilities[0] = 0;
	memset(returned, 0, sizeof(returned));
	status = evaluate_osc(acpi, handle, kPlatformUUID, capabilities, 2,
		returned);
	if (status != B_OK) {
		dprintf("R5 ACPI: platform _OSC: support 0x%08" B_PRIx32 ", query "
			"returned 0x%08" B_PRIx32 "/0x%08" B_PRIx32 ", request not "
			"evaluated (%s)\n", support, queryStatus, queried,
			strerror(status));
		return;
	}

	// The acknowledged bits are what the OS now controls. Linux complains
	// about the error bits here, but keeps the acknowledged bits.
	uint32 control = capabilities[1] & returned[1];
	sPlatformControl = control;
	dprintf("R5 ACPI: platform _OSC: support 0x%08" B_PRIx32 ", query "
		"returned 0x%08" B_PRIx32 "/0x%08" B_PRIx32 ", request 0x%08"
		B_PRIx32 " returned 0x%08" B_PRIx32 "/0x%08" B_PRIx32 ", control "
		"0x%08" B_PRIx32 "\n", support, queryStatus, queried,
		capabilities[1], returned[0], returned[1], control);
}


/*!	arch_acpi_set_proc_cap_bits() */
static uint32
processor_capabilities()
{
	uint32 capabilities = R5_ACPI_PROC_CAP_SMP_C2C3
		| R5_ACPI_PROC_CAP_SMP_C1PT | R5_ACPI_PROC_CAP_C_C1_HALT
		| R5_ACPI_PROC_CAP_C_C1_FFH | R5_ACPI_PROC_CAP_C_C2C3_FFH;

	// coordination with the firmware's _TSD
	capabilities |= R5_ACPI_PROC_CAP_SMP_T_SWCOORD;

	if (x86_check_feature(IA32_FEATURE_EXT_EST, FEATURE_EXT)) {
		capabilities |= R5_ACPI_PROC_CAP_SMP_C1PT
			| R5_ACPI_PROC_CAP_C_C1_HALT | R5_ACPI_PROC_CAP_SMP_P_SWCOORD
			| R5_ACPI_PROC_CAP_SMP_P_HWCOORD | R5_ACPI_PROC_CAP_P_FFH;
	}

	if (x86_check_feature(IA32_FEATURE_ACPI, FEATURE_COMMON))
		capabilities |= R5_ACPI_PROC_CAP_T_FFH;

	if (x86_check_feature(IA32_FEATURE_HWP, FEATURE_6_EAX))
		capabilities |= R5_ACPI_PROC_CAP_COLLAB_PROC_PERF;

	if (!x86_check_feature(IA32_FEATURE_EXT_MONITOR, FEATURE_EXT)) {
		capabilities &= ~(R5_ACPI_PROC_CAP_C_C1_FFH
			| R5_ACPI_PROC_CAP_C_C2C3_FFH);
	}

	return capabilities;
}


/*!	processor_physically_present(): the CPU whose MADT entry has this
	processor's ACPI id (a Processor object's id, or a processor device's
	_UID), or -1.
*/
static int32
processor_cpu(acpi_module_info* acpi, acpi_handle handle, bool isDevice)
{
	acpi_data buffer;
	buffer.pointer = NULL;
	buffer.length = ACPI_ALLOCATE_BUFFER;
	if (acpi->evaluate_method(handle, isDevice ? "_UID" : NULL, NULL,
			&buffer) != B_OK || buffer.pointer == NULL) {
		return -1;
	}

	acpi_object_type* object = (acpi_object_type*)buffer.pointer;
	int64 id = -1;
	if (!isDevice && object->object_type == ACPI_TYPE_PROCESSOR)
		id = object->processor.cpu_id;
	else if (isDevice && object->object_type == ACPI_TYPE_INTEGER)
		id = object->integer.integer;
	free(buffer.pointer);

	if (id < 0)
		return -1;
	for (int32 i = 0; i < smp_get_num_cpus(); i++) {
		if (gCPU[i].arch.acpi_processor_id >= 0
			&& gCPU[i].arch.acpi_processor_id == id) {
			return i;
		}
	}
	return -1;
}


struct walk_context {
	processor*	processors;
	int32		count;
};


static acpi_status
collect_processor_object(acpi_handle object, uint32 level, void* _context,
	void** _returnValue)
{
	walk_context* context = (walk_context*)_context;
	if (context->count < kMaxProcessors)
		context->processors[context->count++].handle = object;
	return 0;
		// AE_OK
}


static int32
collect_processors(acpi_module_info* acpi, processor* processors)
{
	walk_context context = { processors, 0 };

	acpi_handle root;
	if (acpi->get_handle(NULL, "\\", &root) == B_OK) {
		acpi->walk_namespace(root, ACPI_TYPE_PROCESSOR, UINT32_MAX,
			&collect_processor_object, NULL, &context, NULL);
	}
	int32 objects = context.count;

	for (uint32 index = 0; context.count < kMaxProcessors; index++) {
		char path[256];
		acpi_handle handle;
		if (acpi->get_device("ACPI0007", index, path, sizeof(path)) != B_OK)
			break;
		if (acpi->get_handle(NULL, path, &handle) == B_OK)
			processors[context.count++].handle = handle;
	}

	// only the processors that are present, as Linux
	int32 count = 0;
	for (int32 i = 0; i < context.count; i++) {
		int32 cpu = processor_cpu(acpi, processors[i].handle, i >= objects);
		if (cpu < 0)
			continue;

		processor& entry = processors[count++];
		entry.handle = processors[i].handle;
		entry.cpu = cpu;
		if (acpi->get_name(entry.handle, 0, entry.name, sizeof(entry.name))
				!= B_OK) {
			// 0 is ACPI_FULL_PATHNAME
			strlcpy(entry.name, "?", sizeof(entry.name));
		}
	}
	return count;
}


static status_t
evaluate_pdc(acpi_module_info* acpi, acpi_handle handle, uint32 capabilities)
{
	uint32 buffer[3] = { kPDCRevision, 1, capabilities };

	acpi_object_type argument;
	argument.object_type = ACPI_TYPE_BUFFER;
	argument.buffer.length = sizeof(buffer);
	argument.buffer.buffer = buffer;

	acpi_objects list;
	list.count = 1;
	list.pointer = &argument;

	return acpi->evaluate_method(handle, "_PDC", &list, NULL);
}


static void
negotiate_processors(acpi_module_info* acpi, uint32 capabilities)
{
	processor* processors
		= (processor*)calloc(kMaxProcessors, sizeof(processor));
	if (processors == NULL) {
		dprintf("R5 ACPI: processor _OSC: no memory\n");
		return;
	}

	int32 count = collect_processors(acpi, processors);
	if (count == 0)
		dprintf("R5 ACPI: processor _OSC: no processor present\n");

	// acpi_early_processor_osc(): stops at the first one that fails
	bool oscWorked = count > 0;
	for (int32 i = 0; i < count; i++) {
		uint32 sent[2] = { 0, capabilities };
		uint32 returned[2] = {};
		status_t status = evaluate_osc(acpi, processors[i].handle,
			kProcessorUUID, sent, 2, returned);
		if (status == B_OK && osc_failed(sent, returned))
			status = B_ERROR;

		if (status != B_OK) {
			dprintf("R5 ACPI: processor %s (cpu %" B_PRId32 "): _OSC sent "
				"0x%08" B_PRIx32 ", failed (%s, status 0x%08" B_PRIx32
				")\n", processors[i].name, processors[i].cpu, capabilities,
				strerror(status), returned[0]);
			oscWorked = false;
			break;
		}

		dprintf("R5 ACPI: processor %s (cpu %" B_PRId32 "): _OSC sent "
			"0x%08" B_PRIx32 ", returned 0x%08" B_PRIx32 "/0x%08" B_PRIx32
			"\n", processors[i].name, processors[i].cpu, capabilities,
			returned[0], returned[1]);
	}

	if (oscWorked) {
		atomic_set(&sResult, R5_ACPI_PROCESSOR_OSC);
		free(processors);
		return;
	}

	// acpi_early_processor_set_pdc(), only on Intel and Centaur
	// (arch_has_acpi_pdc())
	uint8 vendor = gCPU[0].arch.vendor;
	if (vendor == VENDOR_INTEL || vendor == VENDOR_CENTAUR) {
		for (int32 i = 0; i < count; i++) {
			status_t status = evaluate_pdc(acpi, processors[i].handle,
				capabilities);
			dprintf("R5 ACPI: processor %s (cpu %" B_PRId32 "): _PDC sent "
				"0x%08" B_PRIx32 ", %s\n", processors[i].name,
				processors[i].cpu, capabilities,
				status == B_OK ? "evaluated" : "not evaluated");
		}
	}
	atomic_set(&sResult, R5_ACPI_PROCESSOR_PDC);
	free(processors);
}


void
r5_acpi_processor_handshake(void)
{
	if (atomic_get(&sResult) != R5_ACPI_PROCESSOR_NOT_RUN)
		return;

	acpi_module_info* acpi;
	if (get_module(B_ACPI_MODULE_NAME, (module_info**)&acpi) != B_OK) {
		atomic_set(&sResult, R5_ACPI_PROCESSOR_NO_ACPI);
		return;
	}

	sCapabilities = processor_capabilities();

	negotiate_platform(acpi);
	negotiate_processors(acpi, sCapabilities);
	if (atomic_get(&sResult) == R5_ACPI_PROCESSOR_NOT_RUN)
		atomic_set(&sResult, R5_ACPI_PROCESSOR_NO_ACPI);

	put_module(B_ACPI_MODULE_NAME);
}


int32
r5_acpi_processor_result(uint32* capabilities)
{
	if (capabilities != NULL)
		*capabilities = sCapabilities;
	return atomic_get(&sResult);
}


uint32
r5_acpi_platform_control(void)
{
	return sPlatformControl;
}
