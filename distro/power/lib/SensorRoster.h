/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Temperatures, GPU clocks and GPU activity, in the R5 Power Kit,
 * libr5power.so (docs/design/GPU-SENSORS.md; docs/LIBR5.md, "Power Kit";
 * R5Book power-kit.html). Next to libbe, never part of it.
 *
 * A function that shipped does not change. New ones go at the end, and a
 * struct grows only at its end: the size argument of the _r5_ calls keeps
 * an older program working.
 */
#ifndef _R5_SENSOR_ROSTER_H
#define _R5_SENSOR_ROSTER_H


#include <Messenger.h>
#include <OS.h>
#include <StorageDefs.h>
#include <SupportDefs.h>


// Where a sensor is.
enum sensor_source {
	B_SENSOR_SOURCE_GPU			= 1,
		// a graphics card, from /dev/sensors/gpu/<driver>/<n>
	B_SENSOR_SOURCE_CPU			= 2,
		// the processor package (amd_thermal, pch_thermal)
	B_SENSOR_SOURCE_ZONE		= 3
		// an ACPI thermal zone, or another board sensor
};

// What a sensor measures; the unit follows from the kind. The numbers are
// the kernel's (r5_gpu.h, R5_GPU_SENSOR_*) and never change.
enum sensor_kind {
	B_SENSOR_TEMPERATURE		= 1,
		// milli-degree Celsius; a GPU's edge, or a CPU or zone
	B_SENSOR_TEMPERATURE_HOT_SPOT = 2,
		// milli-degree Celsius, the hottest point of a GPU
	B_SENSOR_TEMPERATURE_MEMORY	= 3,
		// milli-degree Celsius
	B_SENSOR_CLOCK				= 4,
		// kHz, a GPU's current graphics clock
	B_SENSOR_MEMORY_CLOCK		= 5,
		// kHz, a GPU's current memory clock
	B_SENSOR_LOAD				= 6
		// per mille, the GPU firmware's own figure
};

// Why a GPU runs slower than it could (r5_sensor_info::throttle).
enum sensor_throttle {
	B_SENSOR_THROTTLE_THERMAL	= 0x01,
	B_SENSOR_THROTTLE_POWER		= 0x02,
	B_SENSOR_THROTTLE_CURRENT	= 0x04,
	B_SENSOR_THROTTLE_OTHER		= 0x08
};

typedef struct {
	char		device[B_PATH_NAME_LENGTH];
		// the node it came from
	char		label[B_OS_NAME_LENGTH];
		// fixed English: "GPU", "GPU hot spot", "GPU memory", "GPU clock",
		// "GPU memory clock", "GPU load", "CPU", or the ACPI zone's name.
		// A program translates it with B_TRANSLATE and the kind.
	uint32		source;
		// sensor_source
	uint32		kind;
		// sensor_kind
	uint32		index;
		// which GPU, CPU or zone, 0 first
	uint32		throttle;
		// GPU only: sensor_throttle flags of that GPU, 0 none or unknown
	int64		value;
		// in the kind's unit
	bigtime_t	time;
		// system_time() of the reading
} r5_sensor_info;


// GPU engines (r5_gpu_activity_info::engine).
enum gpu_engine {
	B_GPU_ENGINE_3D				= 1,
	B_GPU_ENGINE_COMPUTE		= 2,
	B_GPU_ENGINE_COPY			= 3,
	B_GPU_ENGINE_VIDEO_DECODE	= 4,
	B_GPU_ENGINE_VIDEO_ENCODE	= 5
};

enum gpu_engine_flags {
	B_GPU_ENGINE_MEASURED		= 0x01,
		// busy_ns is R5's own measurement of its jobs
	B_GPU_ENGINE_FIRMWARE		= 0x02
		// percent_x100 is the GPU firmware's figure
};

enum gpu_flags {
	B_GPU_ACCELERATED			= 0x01
		// the GPU renders the desktop: it passed its checks, or its driver's
		// settings name gpu_compositor true; otherwise the processor
		// renders (software)
};

#define B_GPU_MAX_ENGINES 8

typedef struct {
	uint32		engine;
		// gpu_engine
	uint32		flags;
		// gpu_engine_flags
	uint64		busy_ns;
		// rises only. Load is its rise over the time between two readings
	int32		percent_x100;
		// the firmware's load in 1/100 %, -1 when there is none
	uint32		_reserved;
} r5_gpu_engine_info;

typedef struct {
	int32		gpu;
		// 0 first
	uint32		flags;
		// gpu_flags
	uint32		vendor;
	uint32		device;
		// PCI ids
	char		name[64];
		// the card, from the driver's device table
	char		node[B_PATH_NAME_LENGTH];
	bigtime_t	time;
	uint64		vram_total;
	uint64		vram_used;
		// dedicated memory, bytes
	uint64		shared_total;
	uint64		shared_used;
		// system memory the GPU uses (GART), bytes
	uint32		engine_count;
	uint32		_pad;
	r5_gpu_engine_info engine[B_GPU_MAX_ENGINES];
	char		driver[32];
		// the maker's driver that renders ("i915", "amdgpu"); empty when it is
		// R5's own
} r5_gpu_activity_info;

typedef struct {
	int32		gpu;
	team_id		team;
	uid_t		uid;
	uint32		files;
		// open render-node files of the team
	uint64		busy_ns[B_GPU_MAX_ENGINES];
		// index = gpu_engine - 1; the team's own jobs, rising
	uint64		vram_bytes;
	uint64		shared_bytes;
		// buffers the team made; a shared buffer counts for its maker
} r5_gpu_client_info;


#ifdef __cplusplus
extern "C" {
#endif

// One sensor per call: GPUs first, then CPUs, then zones. Start with
// *cookie 0. B_BAD_VALUE when there are no more, as get_next_team_info().
status_t	_r5_get_next_sensor_info(int32* cookie, r5_sensor_info* info,
				size_t size);
#define r5_get_next_sensor_info(cookie, info) \
	_r5_get_next_sensor_info((cookie), (info), sizeof(*(info)))

// The activity of one GPU. B_BAD_VALUE when there is no such GPU.
status_t	_r5_get_gpu_activity(int32 gpu, r5_gpu_activity_info* info,
				size_t size);
#define r5_get_gpu_activity(gpu, info) \
	_r5_get_gpu_activity((gpu), (info), sizeof(*(info)))

// One team that uses a GPU per call. Start with *cookie 0; B_BAD_VALUE
// when there are no more.
status_t	_r5_get_next_gpu_client_info(int32 gpu, int32* cookie,
				r5_gpu_client_info* info, size_t size);
#define r5_get_next_gpu_client_info(gpu, cookie, info) \
	_r5_get_next_gpu_client_info((gpu), (cookie), (info), sizeof(*(info)))

// Whether a graphics card renders the desktop now, asked of app_server. In a
// program without a BApplication: what the state of the card's driver
// promises (B_GPU_ACCELERATED of GPU 0).
bool		r5_is_gpu_accelerated(void);

// The maker of a graphics card from its PCI vendor: "Intel" or "AMD". NULL
// for any other. The names are not translated.
const char*	r5_gpu_maker_name(uint32 vendor);

#ifdef __cplusplus
}
#endif


#ifdef __cplusplus

// The one message a watching program gets. Its int32 "change" says what
// changed. A new temperature is no change: a graph reads the value.
const uint32 kMsgSensorChanged = 'r5sn';

enum sensor_change {
	B_SENSOR_THROTTLE_CHANGED	= 1,
		// int32 "index" (the GPU), uint32 "throttle"
	B_SENSOR_LIST_CHANGED		= 2
		// a GPU, CPU or zone sensor came or went
};


class BSensorRoster {
public:
								BSensorRoster();
								~BSensorRoster();

			status_t			InitCheck() const;

	// Reading needs no service and no rights, and works in Safe mode. The
	// list is taken when the roster is made.
			int32				CountSensors() const;
			status_t			GetSensorInfo(int32 index,
									r5_sensor_info* info) const;

	// Changes reach the target as kMsgSensorChanged. A program never polls.
	// B_NO_INIT when the power service is not running (Safe mode).
	static	status_t			StartWatching(BMessenger target);
	static	status_t			StopWatching(BMessenger target);

	// GPU activity (no watch message: a graph reads it).
			int32				CountGPUs() const;
			status_t			GetGPUActivity(int32 gpu,
									r5_gpu_activity_info* info) const;
			status_t			GetNextGPUClient(int32 gpu, int32* cookie,
									r5_gpu_client_info* info) const;

private:
								BSensorRoster(const BSensorRoster&);
			BSensorRoster&		operator=(const BSensorRoster&);

			void*				fData;
			uint32				_reserved[8];
};

#endif	// __cplusplus


#endif	// _R5_SENSOR_ROSTER_H
