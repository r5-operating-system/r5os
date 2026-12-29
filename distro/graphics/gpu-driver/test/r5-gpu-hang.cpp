/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Only for a test stick: hangs the graphics card, as a program with a fault does,
	and looks whether another program can go on. It is an ordinary program on the
	render node, so the driver has nothing in it for this. Intel only.

	r5-gpu-hang [3d|video] [stubborn|long] [times]

	"stubborn" goes round and round and lets no other job go first: the driver has to
	reset that engine. "long" lets others go first, and is ended when it has run for
	too long. Meanwhile a second process gives small jobs to every ring.
*/


#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>

#include "r5_gpu.h"
#include "r5_gpu_node.h"


static const uint32 kRings = 2;		// 3D, and the first engine for video
static const uint64 kAddress = 0x80000000ull;
static const uint32 kResult = 2048;	// where a small job writes in its page
static const bigtime_t kHangLimit = 60000000;
static const bigtime_t kPause = 2000000;
static const int kMaxTimes = 20;

// commands of the card, from i915's gt/intel_gpu_commands.h (MIT)
static const uint32 kLetOthersGo = 0x05u << 23;
static const uint32 kNobodyGoesFirst = 0x08u << 23;
static const uint32 kEnd = 0x0au << 23;
static const uint32 kStore = 0x20u << 23 | 2;
static const uint32 kGoOnAt = 0x31u << 23 | 1 << 8 | 1;

// what the second process has seen, in memory of both
struct Witness {
	volatile bool	stop;
	volatile uint32	done[kRings];
	volatile bigtime_t	longest[kRings];
	volatile int	error;
};


class Client {
public:
								~Client();
			bool				Open(uint32 ring);
			void				PutHang(bool stubborn);
			void				PutStore(uint32 value);
			int					Submit();
			int					Wait(bigtime_t timeout);
			uint32				Result() const
									{ return fWords[kResult / 4]; }
			bool				Ask(uint32* _capabilities);

private:
			int					fNode = -1;
			volatile uint32*	fWords = NULL;
			uint32				fRing = 0;
			uint32				fLength = 0;
			uint64				fSequence = 0;
};


template<typename Type>
static Type
make(uint32 version)
{
	Type out;
	memset(&out, 0, sizeof(out));
	out.size = sizeof(out);
	out.version = version;
	return out;
}


static int
call(int node, uint32 op, void* data, size_t size)
{
	return ioctl(node, op, data, size) == 0 ? 0 : errno;
}


static bool
render_node(char* path, size_t size)
{
	char driver[64];
	if (r5_gpu_render_node(path, size, driver, sizeof(driver)) != 0) {
		printf("there is no graphics card that programs can use\n");
		return false;
	}
	if (strcmp(driver, "intel_extreme") != 0) {
		printf("no commands for %s\n", driver);
		return false;
	}
	return true;
}


Client::~Client()
{
	if (fNode >= 0)
		close(fNode);
}


bool
Client::Open(uint32 ring)
{
	char path[B_PATH_NAME_LENGTH];
	if (!render_node(path, sizeof(path)))
		return false;
	fRing = ring;
	fNode = open(path, O_RDWR | O_CLOEXEC);
	if (fNode < 0)
		return false;

	r5_gpu_ctx context = make<r5_gpu_ctx>(1);
	r5_gpu_bo buffer = make<r5_gpu_bo>(1);
	buffer.domain = R5_GPU_DOMAIN_GTT;
	buffer.flags = R5_GPU_BO_WC;
	buffer.bytes = B_PAGE_SIZE;
	if (call(fNode, R5_GPU_CTX_CREATE, &context, sizeof(context)) != 0
		|| call(fNode, R5_GPU_BO_CREATE, &buffer, sizeof(buffer)) != 0)
		return false;

	r5_gpu_va place = make<r5_gpu_va>(1);
	place.context = 1;
	place.handle = buffer.handle;
	place.gpu_va = kAddress;
	place.map_bytes = B_PAGE_SIZE;
	place.flags = R5_GPU_VA_READ | R5_GPU_VA_WRITE | R5_GPU_VA_EXEC;
	area_info info;
	if (call(fNode, R5_GPU_VA_MAP, &place, sizeof(place)) != 0
		|| call(fNode, R5_GPU_BO_MAP, &buffer, sizeof(buffer)) != 0
		|| get_area_info(buffer.area, &info) != B_OK)
		return false;
	fWords = (volatile uint32*)info.address;
	return true;
}


//! The zeros in the middle do nothing; without them the card only reads memory.
void
Client::PutHang(bool stubborn)
{
	const uint32 last = 256;
	for (uint32 i = 0; i < last; i++)
		fWords[i] = 0;
	fWords[0] = stubborn ? kNobodyGoesFirst : 0;
	fWords[1] = stubborn ? 0 : kLetOthersGo;
	fWords[last] = kGoOnAt;
	fWords[last + 1] = (uint32)kAddress + 4;
	fWords[last + 2] = (uint32)(kAddress >> 32);
	fWords[last + 3] = 0;
	fLength = last + 4;
}


void
Client::PutStore(uint32 value)
{
	const uint64 target = kAddress + kResult;
	fWords[kResult / 4] = 0;
	fWords[0] = kStore;
	fWords[1] = (uint32)target;
	fWords[2] = (uint32)(target >> 32);
	fWords[3] = value;
	fWords[4] = kEnd;
	fWords[5] = 0;
	fLength = 6;
}


int
Client::Submit()
{
	r5_gpu_ib commands;
	memset(&commands, 0, sizeof(commands));
	commands.gpu_va = kAddress;
	commands.dwords = fLength;
	r5_gpu_cs job = make<r5_gpu_cs>(R5_GPU_SEQUENCE_VERSION);
	job.context = 1;
	job.ring = fRing;
	job.ib_count = 1;
	job.ibs = (uint64)(addr_t)&commands;
	int error = call(fNode, R5_GPU_CS_SUBMIT, &job, sizeof(job));
	fSequence = job.sequence;
	return error;
}


int
Client::Wait(bigtime_t timeout)
{
	r5_gpu_fence fence = make<r5_gpu_fence>(R5_GPU_SEQUENCE_VERSION);
	fence.sequence = fSequence;
	fence.timeout_us = timeout;
	return call(fNode, R5_GPU_FENCE_WAIT, &fence, sizeof(fence));
}


bool
Client::Ask(uint32* _capabilities)
{
	r5_gpu_info info = make<r5_gpu_info>(1);
	if (call(fNode, R5_GPU_GET_INFO, &info, sizeof(info)) != 0)
		return false;
	*_capabilities = info.capabilities;
	return true;
}


// #pragma mark - the two processes


static int
be_witness(Witness& seen, uint32 rings)
{
	Client clients[kRings];
	for (uint32 i = 0; i < rings; i++) {
		if (!clients[i].Open(i)) {
			seen.error = errno != 0 ? errno : B_ERROR;
			return 1;
		}
	}
	// Each ring gets its next job when the last one is done, so that a ring that
	// stands still does not hide what the other one does.
	uint32 value = 0;
	uint32 expected[kRings] = {};
	bigtime_t start[kRings] = {};
	bool busy[kRings] = {};
	bool any = true;
	while (!seen.stop || any) {
		any = false;
		for (uint32 i = 0; i < rings; i++) {
			int error = 0;
			if (busy[i]) {
				error = clients[i].Wait(1000);
				bigtime_t took = system_time() - start[i];
				if (took > seen.longest[i])
					seen.longest[i] = took;
				if (error == B_TIMED_OUT && took < kHangLimit) {
					any = true;
					continue;
				}
				if (error == 0 && clients[i].Result() != expected[i])
					error = B_BAD_DATA;
				if (error == 0)
					seen.done[i] = seen.done[i] + 1;
				busy[i] = false;
			}
			if (error == 0 && !seen.stop) {
				expected[i] = ++value;
				clients[i].PutStore(value);
				start[i] = system_time();
				error = clients[i].Submit();
				busy[i] = any = true;
			}
			if (error != 0) {
				seen.error = error;
				return 1;
			}
		}
	}
	return 0;
}


/*!	False when the driver did not end this job, or did not say whose fault it was.
*/
static bool
hang(uint32 ring, bool stubborn)
{
	Client client;
	if (!client.Open(ring)) {
		printf("cannot use the card: %s\n", strerror(errno));
		return false;
	}
	client.PutHang(stubborn);
	bigtime_t start = system_time();
	int error = client.Submit();
	if (error == 0)
		error = client.Wait(kHangLimit);
	bigtime_t took = system_time() - start;
	uint32 capabilities = 0;
	bool known = client.Ask(&capabilities);
	bool guilty = known && r5_gpu_query_guilty(capabilities);
	printf("  ended after %.1f s: %s, %s\n", took / 1000000.0, strerror(error),
		guilty ? "told that it was its own fault" : "NOT told whose fault it was");
	return error == ECANCELED && guilty;
}


static int
usage()
{
	printf("usage: r5-gpu-hang [3d|video] [stubborn|long] [times]\n");
	return 2;
}


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	uint32 ring = 0;
	bool stubborn = true;
	int times = 1;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "3d") == 0)
			ring = 0;
		else if (strcmp(argv[i], "video") == 0)
			ring = 1;
		else if (strcmp(argv[i], "stubborn") == 0)
			stubborn = true;
		else if (strcmp(argv[i], "long") == 0)
			stubborn = false;
		else {
			times = atoi(argv[i]);
			if (times < 1 || times > kMaxTimes)
				return usage();
		}
	}

	// A ring that is not there refuses the first job.
	uint32 rings = 0;
	while (rings < kRings) {
		Client probe;
		if (!probe.Open(rings))
			break;
		probe.PutStore(1);
		if (probe.Submit() != 0 || probe.Wait(kHangLimit) != 0)
			break;
		rings++;
	}
	if (ring >= rings) {
		printf("FAIL: this card has no working engine for %s now\n",
			ring == 0 ? "3D" : "video");
		return 1;
	}

	Witness* seen = (Witness*)mmap(NULL, sizeof(Witness),
		PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (seen == MAP_FAILED)
		return 1;
	pid_t child = fork();
	if (child < 0)
		return 1;
	if (child == 0)
		_exit(be_witness(*seen, rings));

	usleep(kPause);
	bool good = true;
	for (int i = 0; i < times; i++) {
		printf("hang %d of %d, %s, %s\n", i + 1, times,
			ring == 0 ? "3D" : "video", stubborn ? "stubborn" : "long");
		uint32 before[kRings];
		for (uint32 k = 0; k < rings; k++) {
			seen->longest[k] = 0;
			before[k] = seen->done[k];
		}
		good = hang(ring, stubborn) && good;
		usleep(kPause);
		for (uint32 k = 0; k < rings; k++) {
			uint32 jobs = seen->done[k] - before[k];
			printf("  the other program, %s: %" B_PRIu32 " jobs, the slowest took "
				"%" B_PRId64 " ms\n", k == 0 ? "3D" : "video", jobs,
				seen->longest[k] / 1000);
			good = good && jobs > 0;
		}
	}

	seen->stop = true;
	int status = 0;
	waitpid(child, &status, 0);
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		printf("  the other program stopped: %s\n", strerror(seen->error));
		good = false;
	}
	printf("%s\n", good
		? "PASS: only the job that hung was ended, and the other program went on"
		: "FAIL");
	return good ? 0 : 1;
}
