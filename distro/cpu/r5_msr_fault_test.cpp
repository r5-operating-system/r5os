/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads IA32_HWP_CAPABILITIES (0x771) in the kernel through the fault-safe
 * MSR read (issue #5259). The ioctl is R5_PSTATE_MSR_FAULT_TEST in
 * r5_pstate_info.h (B_DEVICE_OP_CODES_END + 0x5237). Root only. AMD64 only.
 *
 * PASS means the machine is still running: "refused" shows that the CPU
 * gave a #GP and the kernel caught it (an AMD CPU, an Intel CPU with HWP
 * off, QEMU with KVM), "readable" that the CPU returned a value (an Intel
 * CPU with HWP on; QEMU without KVM may read 0).
 */


#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <Drivers.h>
#include <OS.h>
#include <fcntl.h>

#include <r5_pstate_info.h>


int
main(void)
{
	int fd = open("/dev/misc/r5_pstate", O_RDONLY);
	if (fd < 0) {
		printf("r5_msr_fault_test FAIL open\n");
		return 1;
	}

	r5_pstate_msr_probe probe;
	memset(&probe, 0, sizeof(probe));
	int rc = ioctl(fd, R5_PSTATE_MSR_FAULT_TEST, &probe, sizeof(probe));
	int error = errno;
	close(fd);
	if (rc != 0) {
		printf("r5_msr_fault_test FAIL ioctl %s\n", strerror(error));
		return 1;
	}

	printf("r5_msr_fault_test PASS cpu %u msr 0x%x %s value 0x%llx\n",
		(unsigned)probe.cpu, (unsigned)probe.msr,
		probe.status == B_OK ? "readable" : "refused",
		(unsigned long long)probe.value);
	return 0;
}
