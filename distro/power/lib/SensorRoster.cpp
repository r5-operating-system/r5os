/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Temperatures, GPU clocks and GPU activity in the R5 Power Kit
 * (docs/design/GPU-SENSORS.md). The search of the thermal drivers follows
 * RenkuOS's ActivityMonitor (github.com/RenkuOS/Source, MIT, by atomozero:
 * commits 99bfc39cd5, b62cf03e32 and 2dc8ae6026 of 17 Nov to 1 Dec 2026):
 * the ACPI zones, then the other *_thermal drivers in /dev/power, then
 * /dev/sensor, each in natural order, and the value from the text after
 * "Current Temperature: ".
 *
 * The thermal drivers are read through read(), not drvOpGetThermalType:
 * their ioctl writes the caller's struct without user_memcpy(), which a
 * program cannot use with SMAP on, and ACPI's needs the kelvin offset that
 * only the driver knows.
 */


#include <SensorRoster.h>

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <vector>

#include <Drivers.h>
#include <driver_settings.h>
#include <Application.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>

#include <AppServerLink.h>
#include <NaturalCompare.h>
#include <r5_gpu.h>
#include <r5_gpu_node.h>
#include <ServerProtocol.h>

#include "PowerProtocol.h"


static_assert((int)B_SENSOR_TEMPERATURE == R5_GPU_SENSOR_TEMP_EDGE
	&& (int)B_SENSOR_TEMPERATURE_HOT_SPOT == R5_GPU_SENSOR_TEMP_JUNCTION
	&& (int)B_SENSOR_TEMPERATURE_MEMORY == R5_GPU_SENSOR_TEMP_MEMORY
	&& (int)B_SENSOR_CLOCK == R5_GPU_SENSOR_CLOCK_GFX
	&& (int)B_SENSOR_MEMORY_CLOCK == R5_GPU_SENSOR_CLOCK_MEMORY
	&& (int)B_SENSOR_LOAD == R5_GPU_SENSOR_LOAD_GFX,
	"sensor kinds are the kernel's");
static_assert((int)B_SENSOR_THROTTLE_THERMAL == R5_GPU_THROTTLE_THERMAL
	&& (int)B_SENSOR_THROTTLE_POWER == R5_GPU_THROTTLE_POWER
	&& (int)B_SENSOR_THROTTLE_CURRENT == R5_GPU_THROTTLE_CURRENT
	&& (int)B_SENSOR_THROTTLE_OTHER == R5_GPU_THROTTLE_OTHER,
	"throttle flags are the kernel's");
static_assert((int)B_GPU_ENGINE_3D == R5_GPU_ENGINE_3D
	&& (int)B_GPU_ENGINE_VIDEO_ENCODE == R5_GPU_ENGINE_VIDEO_ENC
	&& B_GPU_MAX_ENGINES == R5_GPU_ENGINE_MAX
	&& (int)B_GPU_ENGINE_MEASURED == R5_GPU_ACTIVITY_MEASURED
	&& (int)B_GPU_ENGINE_FIRMWARE == R5_GPU_ACTIVITY_FIRMWARE,
	"engines are the kernel's");


static const char* kGpuSensorDirectory = "/dev/sensors/gpu";
static const bigtime_t kServiceTimeout = 2000000;
// A temperature outside this range is no reading: an ACPI zone whose _TMP
// fails answers 0xFFFFFFFF tenths of a kelvin, which the driver prints as
// 429496729 °C. In milli-degrees Celsius.
static const int64 kMinTemperature = -40000;
static const int64 kMaxTemperature = 150000;


namespace {


struct SensorEntry {
	BString		device;
	BString		label;
	uint32		source;
	uint32		kind;
	uint32		index;
};


static bool
natural_less(const BString& a, const BString& b)
{
	return BPrivate::NaturalCompare(a.String(), b.String()) < 0;
}


/*!	The entries of \a directory, full paths, in natural order. */
static std::vector<BString>
list_directory(const char* directory)
{
	std::vector<BString> paths;
	DIR* dir = opendir(directory);
	if (dir == NULL)
		return paths;
	dirent* entry;
	while ((entry = readdir(dir)) != NULL) {
		if (entry->d_name[0] == '.')
			continue;
		BString path(directory);
		path << "/" << entry->d_name;
		paths.push_back(path);
	}
	closedir(dir);
	std::sort(paths.begin(), paths.end(), natural_less);
	return paths;
}


/*!	The place of a GPU driver in the order in which app_server and Vulkan take
	the cards (r5_gpu_node.h). A driver without a render node comes last.
*/
static int
driver_place(const BString& path)
{
	const char* name = path.String() + path.FindLast('/') + 1;
	char driver[64];
	int place = 0;
	while (r5_gpu_driver_at(place, driver, sizeof(driver)) == 0) {
		if (strcmp(driver, name) == 0)
			return place;
		place++;
	}
	return INT_MAX;
}


static bool
render_order_less(const BString& a, const BString& b)
{
	return driver_place(a) < driver_place(b);
}


/*!	The GPU sensor nodes, /dev/sensors/gpu/<driver>/<n>. Their place in this
	list is the GPU's index, so GPU 0 is the one that programs use.
*/
static std::vector<BString>
gpu_nodes()
{
	std::vector<BString> nodes;
	std::vector<BString> drivers = list_directory(kGpuSensorDirectory);
	std::stable_sort(drivers.begin(), drivers.end(), render_order_less);
	for (size_t i = 0; i < drivers.size(); i++) {
		std::vector<BString> devices = list_directory(drivers[i].String());
		nodes.insert(nodes.end(), devices.begin(), devices.end());
	}
	return nodes;
}


/*!	A thermal driver's text, "Current Temperature: 41.5 C", in milli-degree
	Celsius. The text is read whole, terminated, and only digits are taken.
*/
static bool
read_thermal_text(int fd, int64* _value)
{
	char buffer[512];
	ssize_t length = pread(fd, buffer, sizeof(buffer) - 1, 0);
	if (length <= 0)
		return false;
	buffer[length] = '\0';
	const char* key = "Current Temperature: ";
	const char* text = strstr(buffer, key);
	if (text == NULL)
		return false;
	text += strlen(key);
	bool negative = false;
	if (*text == '-') {
		negative = true;
		text++;
	}
	if (*text < '0' || *text > '9')
		return false;
	int64 whole = 0;
	while (*text >= '0' && *text <= '9' && whole < 100000)
		whole = whole * 10 + (*text++ - '0');
	int64 milli = whole * 1000;
	if (*text == '.') {
		text++;
		int64 scale = 100;
		while (*text >= '0' && *text <= '9') {
			milli += (*text++ - '0') * scale;
			scale /= 10;
		}
	}
	*_value = negative ? -milli : milli;
	return *_value >= kMinTemperature && *_value <= kMaxTemperature;
}


static bool
is_temperature(uint32 kind)
{
	return kind == R5_GPU_SENSOR_TEMP_EDGE
		|| kind == R5_GPU_SENSOR_TEMP_JUNCTION
		|| kind == R5_GPU_SENSOR_TEMP_MEMORY;
}


static bool
read_gpu_sensors(int fd, r5_gpu_sensors* sensors)
{
	memset(sensors, 0, sizeof(*sensors));
	sensors->size = sizeof(*sensors);
	sensors->version = R5_GPU_SENSORS_VERSION;
	if (ioctl(fd, R5_GPU_GET_SENSORS, sensors, sizeof(*sensors)) != 0)
		return false;
	if (sensors->count > R5_GPU_SENSOR_MAX)
		sensors->count = R5_GPU_SENSOR_MAX;
	return true;
}


static const char*
gpu_label(uint32 kind)
{
	switch (kind) {
		case R5_GPU_SENSOR_TEMP_EDGE:
			return "GPU";
		case R5_GPU_SENSOR_TEMP_JUNCTION:
			return "GPU hot spot";
		case R5_GPU_SENSOR_TEMP_MEMORY:
			return "GPU memory";
		case R5_GPU_SENSOR_CLOCK_GFX:
			return "GPU clock";
		case R5_GPU_SENSOR_CLOCK_MEMORY:
			return "GPU memory clock";
		case R5_GPU_SENSOR_LOAD_GFX:
			return "GPU load";
	}
	return NULL;
}


/*!	One thermal driver's devices. amd_thermal is the processor, pch_thermal
	the chipset; the ACPI zones and other drivers are zones.
*/
static void
add_thermal(const char* directory, std::vector<SensorEntry>& list,
	uint32* cpuIndex, uint32* zoneIndex)
{
	BString name(directory);
	name.Remove(0, name.FindLast('/') + 1);
	bool cpu = name == "amd_thermal";
	std::vector<BString> devices = list_directory(directory);
	for (size_t i = 0; i < devices.size(); i++) {
		int fd = open(devices[i].String(), O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			continue;
		int64 value;
		if (!read_thermal_text(fd, &value)) {
			close(fd);
			continue;
		}
		SensorEntry entry;
		entry.device = devices[i];
		entry.kind = B_SENSOR_TEMPERATURE;
		if (cpu) {
			entry.source = B_SENSOR_SOURCE_CPU;
			entry.index = (*cpuIndex)++;
			entry.label = "CPU";
		} else {
			entry.source = B_SENSOR_SOURCE_ZONE;
			entry.index = (*zoneIndex)++;
			if (name == "pch_thermal")
				entry.label = "Chipset";
			else {
				char buffer[B_OS_NAME_LENGTH];
				buffer[0] = '\0';
				if (ioctl(fd, B_GET_DEVICE_NAME, buffer, sizeof(buffer)) == 0)
					buffer[sizeof(buffer) - 1] = '\0';
				else
					buffer[0] = '\0';
				entry.label = buffer;
				entry.label.Trim();
				if (entry.label.IsEmpty()) {
					// named after its device, like "acpi_thermal/0"
					entry.label = devices[i];
					if (entry.label.StartsWith("/dev/power/"))
						entry.label.Remove(0, strlen("/dev/power/"));
					else if (entry.label.StartsWith("/dev/"))
						entry.label.Remove(0, strlen("/dev/"));
				}
			}
		}
		close(fd);
		list.push_back(entry);
	}
}


/*!	Every sensor: the GPUs, then the processor and chipset, then the zones
	(sorted by source after the search).
*/
static void
collect_sensors(std::vector<SensorEntry>& list)
{
	list.clear();
	std::vector<BString> nodes = gpu_nodes();
	for (size_t gpu = 0; gpu < nodes.size(); gpu++) {
		int fd = open(nodes[gpu].String(), O_RDONLY | O_CLOEXEC);
		if (fd < 0)
			continue;
		r5_gpu_sensors sensors;
		if (read_gpu_sensors(fd, &sensors)) {
			for (uint32 i = 0; i < sensors.count; i++) {
				const char* label = gpu_label(sensors.sensor[i].kind);
				if (label == NULL)
					continue;
				if (is_temperature(sensors.sensor[i].kind)
					&& (sensors.sensor[i].value < kMinTemperature
						|| sensors.sensor[i].value > kMaxTemperature))
					continue;
				SensorEntry entry;
				entry.device = nodes[gpu];
				entry.label = label;
				entry.source = B_SENSOR_SOURCE_GPU;
				entry.kind = sensors.sensor[i].kind;
				entry.index = (uint32)gpu;
				list.push_back(entry);
			}
		}
		close(fd);
	}

	uint32 cpuIndex = 0;
	uint32 zoneIndex = 0;
	add_thermal("/dev/power/acpi_thermal", list, &cpuIndex, &zoneIndex);
	std::vector<BString> drivers = list_directory("/dev/power");
	for (size_t i = 0; i < drivers.size(); i++) {
		if (!drivers[i].EndsWith("_thermal")
			|| drivers[i] == "/dev/power/acpi_thermal")
			continue;
		add_thermal(drivers[i].String(), list, &cpuIndex, &zoneIndex);
	}
	add_thermal("/dev/sensor", list, &cpuIndex, &zoneIndex);

	std::stable_sort(list.begin(), list.end(),
		[](const SensorEntry& a, const SensorEntry& b) {
			return a.source < b.source;
		});
}


/*!	The current value of \a entry. The fd is the entry's device, open. */
static status_t
read_entry(int fd, const SensorEntry& entry, r5_sensor_info* info)
{
	memset(info, 0, sizeof(*info));
	strlcpy(info->device, entry.device.String(), sizeof(info->device));
	strlcpy(info->label, entry.label.String(), sizeof(info->label));
	info->source = entry.source;
	info->kind = entry.kind;
	info->index = entry.index;
	info->time = system_time();
	if (entry.source != B_SENSOR_SOURCE_GPU) {
		if (!read_thermal_text(fd, &info->value))
			return B_ERROR;
		return B_OK;
	}
	r5_gpu_sensors sensors;
	if (!read_gpu_sensors(fd, &sensors))
		return B_ERROR;
	for (uint32 i = 0; i < sensors.count; i++) {
		if (sensors.sensor[i].kind != entry.kind)
			continue;
		if (is_temperature(entry.kind)
			&& (sensors.sensor[i].value < kMinTemperature
				|| sensors.sensor[i].value > kMaxTemperature))
			return B_ERROR;
		info->value = sensors.sensor[i].value;
		info->throttle = sensors.throttle;
		info->time = (bigtime_t)sensors.time;
		return B_OK;
	}
	// The sensor went away (the GPU stopped answering).
	return B_ERROR;
}


static status_t
read_entry(const SensorEntry& entry, r5_sensor_info* info)
{
	int fd = open(entry.device.String(), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno;
	status_t status = read_entry(fd, entry, info);
	close(fd);
	return status;
}


/*!	Whether the GPU renders the desktop. X1 boot 54: ANV did, but Intel
	is not release-supported, so R5_GPU_CAP_AVAILABLE was not set and
	Information said "Drawn by the processor". app_server uses a GPU
	that renders (R5_GPU_CAP_RENDER) when it passed its checks, or when its
	driver's settings name "gpu_compositor true" (gpu_available() in
	Compositor.cpp); the same rule here, the only copy outside app_server
	(Information and ActivityMonitor ask r5_is_gpu_accelerated() or
	B_GPU_ACCELERATED). driver names the driver's settings file.
*/
static bool
gpu_renders(uint32 capabilities, const char* driver)
{
	if ((capabilities & R5_GPU_CAP_LOST) != 0
		|| (capabilities & R5_GPU_CAP_RENDER) == 0)
		return false;
	if ((capabilities & R5_GPU_CAP_AVAILABLE) != 0)
		return true;
	if (driver == NULL || driver[0] == '\0')
		return false;
	void* handle = load_driver_settings(driver);
	if (handle == NULL)
		return false;
	// named and true, as GPUNode::NamedTrue()
	bool named = get_driver_parameter(handle, "gpu_compositor", NULL, "")
		!= NULL;
	bool value = named
		&& get_driver_boolean_parameter(handle, "gpu_compositor", false, true);
	unload_driver_settings(handle);
	return value;
}


//!	The driver of a sensor node, /dev/sensors/gpu/<driver>/<n>.
static BString
sensor_driver(const BString& node)
{
	static const char* kPrefix = "/dev/sensors/gpu/";
	BString driver = node;
	if (!driver.StartsWith(kPrefix))
		return BString();
	driver.Remove(0, strlen(kPrefix));
	int32 slash = driver.FindFirst('/');
	if (slash <= 0)
		return BString();
	driver.Truncate(slash);
	return driver;
}


static status_t
gpu_activity(int fd, int32 gpu, const BString& node,
	r5_gpu_activity_info* info)
{
	r5_gpu_activity activity;
	memset(&activity, 0, sizeof(activity));
	activity.size = sizeof(activity);
	activity.version = R5_GPU_ACTIVITY_VERSION;
	if (ioctl(fd, R5_GPU_GET_ACTIVITY, &activity, sizeof(activity)) != 0)
		return errno != 0 ? errno : B_ERROR;
	memset(info, 0, sizeof(*info));
	info->gpu = gpu;
	if (gpu_renders(activity.capabilities, sensor_driver(node).String()))
		info->flags |= B_GPU_ACCELERATED;
	info->vendor = activity.vendor;
	info->device = activity.device;
	activity.name[sizeof(activity.name) - 1] = '\0';
	strlcpy(info->name, activity.name, sizeof(info->name));
	strlcpy(info->node, node.String(), sizeof(info->node));
	activity.driver[sizeof(activity.driver) - 1] = '\0';
	strlcpy(info->driver, activity.driver, sizeof(info->driver));
	info->time = (bigtime_t)activity.time;
	info->vram_total = activity.vram_total;
	info->vram_used = activity.vram_used;
	info->shared_total = activity.shared_total;
	info->shared_used = activity.shared_used;
	uint32 count = activity.engine_count;
	if (count > B_GPU_MAX_ENGINES)
		count = B_GPU_MAX_ENGINES;
	info->engine_count = count;
	for (uint32 i = 0; i < count; i++) {
		info->engine[i].engine = activity.engine[i].engine;
		info->engine[i].flags = activity.engine[i].flags;
		info->engine[i].busy_ns = activity.engine[i].busy_ns;
		info->engine[i].percent_x100 = activity.engine[i].percent_x100;
	}
	return B_OK;
}


static status_t
gpu_client(int fd, int32 gpu, int32* cookie, r5_gpu_client_info* info)
{
	r5_gpu_client client;
	memset(&client, 0, sizeof(client));
	client.size = sizeof(client);
	client.version = R5_GPU_CLIENT_VERSION;
	client.cookie = *cookie;
	if (ioctl(fd, R5_GPU_GET_CLIENTS, &client, sizeof(client)) != 0)
		return B_BAD_VALUE;
	*cookie = client.cookie;
	memset(info, 0, sizeof(*info));
	info->gpu = gpu;
	info->team = client.team;
	info->uid = (uid_t)client.uid;
	info->files = client.files;
	for (uint32 i = 0; i < B_GPU_MAX_ENGINES; i++)
		info->busy_ns[i] = client.busy_ns[i];
	info->vram_bytes = client.vram_bytes;
	info->shared_bytes = client.shared_bytes;
	return B_OK;
}


/*!	Copies the first \a size bytes of \a full: an older caller's struct is
	shorter, never longer.
*/
template<typename Info>
static status_t
copy_sized(const Info& full, void* to, size_t size)
{
	if (to == NULL || size == 0 || size > sizeof(Info))
		return B_BAD_VALUE;
	memcpy(to, &full, size);
	return B_OK;
}


struct RosterData {
	std::vector<SensorEntry>	sensors;
	std::vector<int>			sensorFDs;
	std::vector<BString>		gpus;
	std::vector<int>			gpuFDs;

	~RosterData()
	{
		for (size_t i = 0; i < sensorFDs.size(); i++) {
			if (sensorFDs[i] >= 0)
				close(sensorFDs[i]);
		}
		for (size_t i = 0; i < gpuFDs.size(); i++) {
			if (gpuFDs[i] >= 0)
				close(gpuFDs[i]);
		}
	}
};


}	// namespace


// #pragma mark - C calls


status_t
_r5_get_next_sensor_info(int32* cookie, r5_sensor_info* info, size_t size)
{
	if (cookie == NULL || info == NULL || *cookie < 0)
		return B_BAD_VALUE;
	std::vector<SensorEntry> list;
	collect_sensors(list);
	// A sensor that does not answer now is skipped, not returned empty.
	while ((size_t)*cookie < list.size()) {
		r5_sensor_info full;
		status_t status = read_entry(list[*cookie], &full);
		(*cookie)++;
		if (status == B_OK)
			return copy_sized(full, info, size);
	}
	return B_BAD_VALUE;
}


status_t
_r5_get_gpu_activity(int32 gpu, r5_gpu_activity_info* info, size_t size)
{
	std::vector<BString> nodes = gpu_nodes();
	if (info == NULL || gpu < 0 || (size_t)gpu >= nodes.size())
		return B_BAD_VALUE;
	int fd = open(nodes[gpu].String(), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno;
	r5_gpu_activity_info full;
	status_t status = gpu_activity(fd, gpu, nodes[gpu], &full);
	close(fd);
	if (status != B_OK)
		return status;
	return copy_sized(full, info, size);
}


status_t
_r5_get_next_gpu_client_info(int32 gpu, int32* cookie,
	r5_gpu_client_info* info, size_t size)
{
	std::vector<BString> nodes = gpu_nodes();
	if (cookie == NULL || info == NULL || *cookie < 0 || gpu < 0
		|| (size_t)gpu >= nodes.size())
		return B_BAD_VALUE;
	int fd = open(nodes[gpu].String(), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno;
	r5_gpu_client_info full;
	status_t status = gpu_client(fd, gpu, cookie, &full);
	close(fd);
	if (status != B_OK)
		return status;
	return copy_sized(full, info, size);
}


/*!	What app_server says: a card can stop during a session, and then the
	processor goes on. False when it cannot be asked.
*/
static bool
ask_app_server(bool* _onCard)
{
	if (be_app == NULL)
		return false;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_GPU_RENDERS_DESKTOP);
	int32 code;
	return link.FlushWithReply(code) == B_OK && code == B_OK
		&& link.Read<bool>(_onCard) == B_OK;
}


bool
r5_is_gpu_accelerated(void)
{
	bool onCard;
	if (ask_app_server(&onCard))
		return onCard;

	// A program without a connection: what the driver's state promises.
	r5_gpu_activity_info activity;
	if (r5_get_gpu_activity(0, &activity) == B_OK)
		return (activity.flags & B_GPU_ACCELERATED) != 0;

	// A driver without a sensor node: the render node of any vendor, by
	// the rule every R5 GPU program uses (r5_gpu_node.h).
	char node[B_PATH_NAME_LENGTH];
	char driver[64];
	if (r5_gpu_render_node(node, sizeof(node), driver, sizeof(driver)) != 0)
		return false;
	int fd = open(node, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return false;
	r5_gpu_info info;
	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	info.version = 1;
	bool ok = ioctl(fd, R5_GPU_GET_INFO, &info, sizeof(info)) == 0;
	close(fd);
	return ok && gpu_renders(info.capabilities, driver);
}


const char*
r5_gpu_maker_name(uint32 vendor)
{
	switch (vendor) {
		case 0x8086:
			return "Intel";
		case 0x1002:
			return "AMD";
	}
	return NULL;
}


// #pragma mark - BSensorRoster


BSensorRoster::BSensorRoster()
	:
	fData(NULL)
{
	memset(_reserved, 0, sizeof(_reserved));
	RosterData* data = new(std::nothrow) RosterData;
	if (data == NULL)
		return;
	collect_sensors(data->sensors);
	for (size_t i = 0; i < data->sensors.size(); i++) {
		data->sensorFDs.push_back(open(data->sensors[i].device.String(),
			O_RDONLY | O_CLOEXEC));
	}
	data->gpus = gpu_nodes();
	for (size_t i = 0; i < data->gpus.size(); i++)
		data->gpuFDs.push_back(open(data->gpus[i].String(),
			O_RDONLY | O_CLOEXEC));
	fData = data;
}


BSensorRoster::~BSensorRoster()
{
	delete (RosterData*)fData;
}


status_t
BSensorRoster::InitCheck() const
{
	return fData != NULL ? B_OK : B_NO_MEMORY;
}


int32
BSensorRoster::CountSensors() const
{
	RosterData* data = (RosterData*)fData;
	return data != NULL ? (int32)data->sensors.size() : 0;
}


status_t
BSensorRoster::GetSensorInfo(int32 index, r5_sensor_info* info) const
{
	RosterData* data = (RosterData*)fData;
	if (data == NULL || info == NULL || index < 0
		|| (size_t)index >= data->sensors.size())
		return B_BAD_VALUE;
	int fd = data->sensorFDs[index];
	if (fd < 0)
		return B_ERROR;
	return read_entry(fd, data->sensors[index], info);
}


/*static*/ status_t
BSensorRoster::StartWatching(BMessenger target)
{
	if (!target.IsValid())
		return B_BAD_VALUE;
	BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	if (!service.IsValid())
		return B_NO_INIT;
	BMessage request(kMsgSensorWatch);
	request.AddMessenger("target", target);
	if (service.SendMessage(&request, (BHandler*)NULL, kServiceTimeout)
			!= B_OK)
		return B_NO_INIT;
	return B_OK;
}


/*static*/ status_t
BSensorRoster::StopWatching(BMessenger target)
{
	BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	if (!service.IsValid())
		return B_NO_INIT;
	BMessage request(kMsgSensorUnwatch);
	request.AddMessenger("target", target);
	return service.SendMessage(&request, (BHandler*)NULL, kServiceTimeout);
}


int32
BSensorRoster::CountGPUs() const
{
	RosterData* data = (RosterData*)fData;
	return data != NULL ? (int32)data->gpus.size() : 0;
}


status_t
BSensorRoster::GetGPUActivity(int32 gpu, r5_gpu_activity_info* info) const
{
	RosterData* data = (RosterData*)fData;
	if (data == NULL || info == NULL || gpu < 0
		|| (size_t)gpu >= data->gpus.size())
		return B_BAD_VALUE;
	int fd = data->gpuFDs[gpu];
	if (fd < 0)
		return B_ERROR;
	return gpu_activity(fd, gpu, data->gpus[gpu], info);
}


status_t
BSensorRoster::GetNextGPUClient(int32 gpu, int32* cookie,
	r5_gpu_client_info* info) const
{
	RosterData* data = (RosterData*)fData;
	if (data == NULL || cookie == NULL || info == NULL || *cookie < 0
		|| gpu < 0 || (size_t)gpu >= data->gpus.size())
		return B_BAD_VALUE;
	int fd = data->gpuFDs[gpu];
	if (fd < 0)
		return B_ERROR;
	return gpu_client(fd, gpu, cookie, info);
}
