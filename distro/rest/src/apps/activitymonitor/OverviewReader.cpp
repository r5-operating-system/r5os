/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "OverviewReader.h"

#include <new>
#include <string.h>

#include <Autolock.h>
#include <Entry.h>
#include <List.h>
#include <LocaleRoster.h>
#include <Path.h>
#include <Roster.h>
#include <Screen.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <GPUDevice.h>
#include <PowerRoster.h>
#include <R5Media.h>
#include <R5UI.h>
#include <SensorRoster.h>
#if defined(__i386__) || defined(__x86_64__)
#	include <system/r5_x86_cpu.h>
#endif

#include "SystemInfo.h"


static const bigtime_t kReadInterval = 1000000;
static const bigtime_t kFirstInterval = 300000;
	// a load needs two readings


OverviewData::OverviewData()
	:
	cardRendersDesktop(false),
	vulkan(OVERVIEW_ASKING),
	video(OVERVIEW_NONE),
	videoWidth(0),
	videoHeight(0),
	processorLoad(-1),
	processorClock(0),
	processorTemperature(0),
	cores(0),
	memoryTotal(0),
	memoryUsed(0),
	memoryCached(0),
	swapUsed(0),
	swapTotal(0),
	received(-1),
	sent(-1),
	screenWidth(0),
	screenHeight(0),
	screenRate(0),
	running(0),
	diskUsed(0),
	diskTotal(0),
	batteryPercent(-1),
	batteryState(0),
	batteryTimeLeft(-1),
	powerUse(-1)
{
}


// #pragma mark - reading


static BString
processor_name()
{
#if defined(__i386__) || defined(__x86_64__)
	char name[49];
	r5_x86_cpu_brand(name);
	return BString(name).Trim();
#else
	return BString();
#endif
}


static int32
count_cores()
{
	uint32 count = 0;
	if (get_cpu_topology_info(NULL, &count) != B_OK || count == 0)
		return 0;
	std::vector<cpu_topology_node_info> nodes(count);
	if (get_cpu_topology_info(&nodes[0], &count) != B_OK)
		return 0;

	int32 cores = 0;
	for (uint32 i = 0; i < count; i++) {
		if (nodes[i].type == B_TOPOLOGY_CORE)
			cores++;
	}
	return cores;
}


/*!	What the program has for itself, as ProcessController counts it. The
	bitmaps that app_server keeps for programs are not its own.
*/
static uint64
team_memory(team_id team, bool isAppServer)
{
	uint64 size = 0;
	ssize_t cookie = 0;
	area_info info;
	while (get_next_area_info(team, &cookie, &info) == B_OK) {
		if (isAppServer && strncmp(info.name, "a:", 2) == 0)
			continue;
		if ((info.protection & B_WRITE_AREA) != 0)
			size += info.ram_size;
	}
	return size;
}


/*!	The times of a team of someone else are only for root, those of its
	threads are for everyone. Adds what the threads did since the last call to
	\a busy, so that it does not go down when a thread ends.
*/
static bool
add_thread_times(team_id team, std::map<thread_id, bigtime_t>& threads,
	bigtime_t& busy)
{
	std::map<thread_id, bigtime_t> now;
	int32 cookie = 0;
	thread_info info;
	while (get_next_thread_info(team, &cookie, &info) == B_OK) {
		bigtime_t time = info.user_time + info.kernel_time;
		now[info.thread] = time;
		std::map<thread_id, bigtime_t>::iterator before
			= threads.find(info.thread);
		busy += before == threads.end() ? time
			: max_c((bigtime_t)0, time - before->second);
	}
	if (now.empty())
		return false;
	threads.swap(now);
	return true;
}


static team_id
find_app_server()
{
	int32 cookie = 0;
	team_info info;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		BString path(info.args);
		int32 end = path.FindFirst(' ');
		if (end >= 0)
			path.Truncate(end);
		if (path.EndsWith("/app_server"))
			return info.team;
	}
	return -1;
}


// #pragma mark - OverviewReader


OverviewReader::OverviewReader(BMessenger target)
	:
	fTarget(target),
	fThread(-1),
	fVulkanThread(-1),
	fWake(create_sem(0, "overview wake")),
	fActive(0),
	fVulkanWanted(1),
	fVulkanRunning(0),
	fLock("overview data"),
	fTime(0),
	fPreviousTime(0),
	fReceived(0),
	fSent(0),
	fCores(0),
	fAppServer(-1)
{
	fThread = spawn_thread(_ReadEntry, "overview reader", B_NORMAL_PRIORITY,
		this);
	if (fThread >= 0)
		resume_thread(fThread);
}


OverviewReader::~OverviewReader()
{
	delete_sem(fWake);
	status_t status;
	if (fThread >= 0)
		wait_for_thread(fThread, &status);
	if (fVulkanThread >= 0)
		wait_for_thread(fVulkanThread, &status);
}


void
OverviewReader::SetActive(bool active)
{
	if (atomic_get_and_set(&fActive, active ? 1 : 0) == 0 && active)
		release_sem(fWake);
}


void
OverviewReader::AskVulkan()
{
	atomic_set(&fVulkanWanted, 1);
}


void
OverviewReader::GetData(OverviewData& data)
{
	BAutolock _(fLock);
	data = fData;
}


/*static*/ status_t
OverviewReader::_ReadEntry(void* self)
{
	((OverviewReader*)self)->_ReadLoop();
	return B_OK;
}


void
OverviewReader::_ReadLoop()
{
	fProcessor = processor_name();
	fCores = count_cores();

	while (true) {
		bool active = atomic_get(&fActive) != 0;
		bigtime_t timeout = B_INFINITE_TIMEOUT;
		if (active) {
			if (atomic_get(&fVulkanWanted) != 0)
				_StartVulkan();

			OverviewData data;
			_Read(data);

			if (fLock.Lock()) {
				data.vulkan = fData.vulkan;
				data.vulkanCard = fData.vulkanCard;
				data.vulkanVersion = fData.vulkanVersion;
				data.vulkanDriver = fData.vulkanDriver;
				fData = data;
				fLock.Unlock();
			}
			_Tell();
			timeout = fPreviousTime == 0 ? kFirstInterval : kReadInterval;
		} else
			_Forget();

		status_t status = acquire_sem_etc(fWake, 1, B_RELATIVE_TIMEOUT,
			timeout);
		if (status != B_OK && status != B_TIMED_OUT
			&& status != B_INTERRUPTED) {
			return;
		}
	}
}


//! After a pause the first load would be that of the whole pause.
void
OverviewReader::_Forget()
{
	fTime = 0;
	fProcessorBusy.clear();
	fCardBusy.clear();
	fPrograms.clear();
}


//! The part of the time since the last reading; both in microseconds.
float
OverviewReader::_Share(uint64 now, uint64 before) const
{
	if (fPreviousTime == 0 || fTime <= fPreviousTime || now < before)
		return -1;
	return min_c(1.0f, float(double(now - before)
		/ double(fTime - fPreviousTime)));
}


void
OverviewReader::_Read(OverviewData& data)
{
	SystemInfo info;
	fPreviousTime = fTime;
	fTime = info.Time();

	// made each time: a card that rests at the start gives its clock later
	BSensorRoster sensors;
	std::map<team_id, uint64> clients;

	_ReadProcessor(data, info, sensors);
	_ReadCards(data, sensors, clients);
	_ReadSystem(data, info);
	_ReadPrograms(data, clients);
	_ReadVideo(data);
}


void
OverviewReader::_ReadProcessor(OverviewData& data, SystemInfo& info,
	const BSensorRoster& sensors)
{
	data.processor = fProcessor;
	data.cores = fCores;

	uint32 count = info.CPUCount();
	bool known = fProcessorBusy.size() == count;
	fProcessorBusy.resize(count);
	float sum = 0;
	for (uint32 i = 0; i < count; i++) {
		float load = _Share(info.CPUActiveTime(i), fProcessorBusy[i]);
		known = known && load >= 0;
		sum += load;
		fProcessorBusy[i] = info.CPUActiveTime(i);
		data.processorClock = max_c(data.processorClock,
			info.CPUCurrentFrequency(i));
	}
	if (known && count > 0)
		data.processorLoad = sum / count;

	for (int32 i = 0; i < sensors.CountSensors(); i++) {
		r5_sensor_info sensor;
		if (sensors.GetSensorInfo(i, &sensor) == B_OK
			&& sensor.source == B_SENSOR_SOURCE_CPU
			&& sensor.kind == B_SENSOR_TEMPERATURE) {
			data.processorTemperature = max_c(data.processorTemperature,
				(int32)((sensor.value + 500) / 1000));
		}
	}
}


void
OverviewReader::_ReadCards(OverviewData& data, const BSensorRoster& sensors,
	std::map<team_id, uint64>& clients)
{
	data.cardRendersDesktop = r5_is_gpu_accelerated();
	r5_graphics_card_name(&data.desktopCard);

	int32 count = sensors.CountGPUs();
	bool known = (int32)fCardBusy.size() == count;
	fCardBusy.resize(count);

	for (int32 gpu = 0; gpu < count; gpu++) {
		r5_gpu_activity_info activity;
		if (sensors.GetGPUActivity(gpu, &activity) != B_OK)
			continue;

		if (count > 1 && gpu == 0 && activity.name[0] != '\0'
			&& data.cardRendersDesktop) {
			// the card that renders, which need not have the screen
			data.desktopCard = activity.name;
		}
		if (gpu == 0 && data.cardRendersDesktop) {
			data.driverMaker = r5_gpu_maker_name(activity.vendor);
			data.driver = activity.driver;
		}

		// The load of the busiest engine: they work side by side.
		float load = -1;
		bool usable = false;
		uint32 engines = min_c(activity.engine_count,
			(uint32)B_GPU_MAX_ENGINES);
		for (uint32 i = 0; i < engines; i++) {
			const r5_gpu_engine_info& engine = activity.engine[i];
			if ((engine.flags & B_GPU_ENGINE_MEASURED) != 0) {
				usable = true;
				uint64 busy = engine.busy_ns / 1000;
				if (known)
					load = max_c(load, _Share(busy, fCardBusy[gpu].busy[i]));
				fCardBusy[gpu].busy[i] = busy;
			} else if ((engine.flags & B_GPU_ENGINE_FIRMWARE) != 0
				&& engine.percent_x100 >= 0) {
				usable = true;
				load = max_c(load, engine.percent_x100 / 10000.0f);
			}
		}
		if (!usable)
			continue;

		OverviewCard card;
		card.name = count == 1 && !data.desktopCard.IsEmpty()
			? data.desktopCard : BString(activity.name);
		card.load = load;
		card.memoryTotal = activity.vram_total;
		card.memoryUsed = activity.vram_total > 0 ? activity.vram_used
			: activity.shared_used;
		card.clock = 0;
		card.temperature = 0;
		for (int32 i = 0; i < sensors.CountSensors(); i++) {
			r5_sensor_info sensor;
			if (sensors.GetSensorInfo(i, &sensor) != B_OK
				|| sensor.source != B_SENSOR_SOURCE_GPU
				|| sensor.index != (uint32)gpu) {
				continue;
			}
			if (sensor.kind == B_SENSOR_CLOCK)
				card.clock = sensor.value;
			else if (sensor.kind == B_SENSOR_TEMPERATURE)
				card.temperature = (int32)((sensor.value + 500) / 1000);
		}
		data.cards.push_back(card);

		int32 cookie = 0;
		r5_gpu_client_info client;
		while (sensors.GetNextGPUClient(gpu, &cookie, &client) == B_OK) {
			uint64 busy = 0;
			for (int32 i = 0; i < B_GPU_MAX_ENGINES; i++)
				busy += client.busy_ns[i];
			clients[client.team] += busy / 1000;
		}
	}
}


void
OverviewReader::_ReadSystem(OverviewData& data, SystemInfo& info)
{
	const system_info& system = info.Info();
	data.memoryTotal = (system.max_pages + system.ignored_pages)
		* B_PAGE_SIZE;
	data.memoryUsed = info.UsedMemory();
	data.memoryCached = info.CachedMemory() + info.BlockCacheMemory();
	data.swapUsed = info.UsedSwapSpace();
	data.swapTotal = info.MaxSwapSpace();
	data.running = system_time();

	uint64 received = info.NetworkReceived();
	uint64 sent = info.NetworkSent();
	if (fPreviousTime != 0 && fTime > fPreviousTime) {
		// an interface that went away takes its count with it
		double seconds = (fTime - fPreviousTime) / 1000000.0;
		data.received = received < fReceived ? 0
			: (int64)((received - fReceived) / seconds);
		data.sent = sent < fSent ? 0 : (int64)((sent - fSent) / seconds);
	}
	fReceived = received;
	fSent = sent;

	display_mode mode;
	if (BScreen(B_MAIN_SCREEN_ID).GetMode(&mode) == B_OK) {
		data.screenWidth = mode.timing.h_display;
		data.screenHeight = mode.timing.v_display;
		if (mode.timing.h_total != 0 && mode.timing.v_total != 0) {
			data.screenRate = mode.timing.pixel_clock * 1000.0
				/ (double(mode.timing.h_total) * mode.timing.v_total);
		}
	}

	BVolume boot;
	if (BVolumeRoster().GetBootVolume(&boot) == B_OK && boot.Capacity() > 0) {
		data.diskTotal = boot.Capacity();
		off_t unused = max_c((off_t)0, boot.FreeBytes());
		data.diskUsed = data.diskTotal - min_c((uint64)unused, data.diskTotal);
	}

	BPowerRoster power;
	power_battery_info battery;
	if (power.CountBatteries() > 0
		&& power.GetBatteryInfo(0, &battery) == B_OK) {
		data.batteryPercent = battery.percent;
		data.batteryState = battery.state;
		data.batteryTimeLeft = battery.time_left;
		if ((battery.state & B_POWER_BATTERY_DISCHARGING) != 0
			&& !battery.in_mah && battery.rate > 0) {
			data.powerUse = battery.rate;
		}
	}
}


void
OverviewReader::_ReadPrograms(OverviewData& data,
	const std::map<team_id, uint64>& clients)
{
	std::map<team_id, Program>::iterator program;
	for (program = fPrograms.begin(); program != fPrograms.end(); program++)
		program->second.seen = false;

	team_info team;
	if (fAppServer < 0 || get_team_info(fAppServer, &team) != B_OK)
		fAppServer = find_app_server();
	if (fAppServer >= 0)
		_ReadProgram(data, fAppServer, clients);

	BList teams;
	be_roster->GetAppList(&teams);
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_id id = (team_id)(addr_t)teams.ItemAt(i);
		if (id != fAppServer)
			_ReadProgram(data, id, clients);
	}

	for (program = fPrograms.begin(); program != fPrograms.end();) {
		if (program->second.seen)
			program++;
		else
			fPrograms.erase(program++);
	}
}


void
OverviewReader::_ReadProgram(OverviewData& data, team_id team,
	const std::map<team_id, uint64>& clients)
{
	bool isDesktop = team == fAppServer;
	std::map<team_id, uint64>::const_iterator client = clients.find(team);

	app_info app;
	if (!isDesktop) {
		if (be_roster->GetRunningAppInfo(team, &app) != B_OK)
			return;
		// A program without a window only when it uses the card.
		if ((app.flags & B_BACKGROUND_APP) != 0 && client == clients.end())
			return;
	}

	std::map<team_id, Program>::iterator found = fPrograms.find(team);
	bool isNew = found == fPrograms.end();
	if (isNew) {
		Program program;
		if (isDesktop)
			program.path = "/boot/system/servers/app_server";
		else {
			BPath path(&app.ref);
			program.path = path.Path();
			if (BLocaleRoster::Default()->GetLocalizedFileName(program.name,
					app.ref) != B_OK) {
				program.name = app.ref.name;
			}
		}
		program.busy = 0;
		program.cardBusy = 0;
		found = fPrograms.insert(std::make_pair(team, program)).first;
	}
	Program& program = found->second;
	program.seen = true;

	bigtime_t busy = program.busy;
	team_usage_info usage;
	bool hasTimes = true;
	if (get_team_usage_info(team, B_TEAM_USAGE_SELF, &usage) == B_OK)
		busy = usage.user_time + usage.kernel_time;
	else
		hasTimes = add_thread_times(team, program.threads, busy);

	OverviewProgram entry;
	entry.team = team;
	entry.name = program.name;
	entry.path = program.path;
	entry.isDesktop = isDesktop;
	entry.video = OVERVIEW_NONE;
	entry.memory = team_memory(team, isDesktop);
	entry.load = -1;
	if (hasTimes && !isNew && fPreviousTime != 0 && fTime > fPreviousTime
		&& busy >= program.busy) {
		// of all processors, so that the programs add up to the load above
		entry.load = min_c(1.0f, float(double(busy - program.busy)
			/ double(fTime - fPreviousTime) / fProcessorBusy.size()));
	}
	entry.cardLoad = -1;
	if (client != clients.end()) {
		if (!isNew)
			entry.cardLoad = _Share(client->second, program.cardBusy);
		program.cardBusy = client->second;
	}
	program.busy = busy;
	data.programs.push_back(entry);
}


void
OverviewReader::_ReadVideo(OverviewData& data)
{
	r5_media_video_decoder decoders[16];
	int32 count = 16;
	if (r5_media_get_video_decoders(decoders, &count) != B_OK)
		return;

	// The card shows the largest film, the list says it for each program.
	int64 largest = 0;
	for (int32 i = 0; i < count; i++) {
		const r5_media_video_decoder& decoder = decoders[i];
		overview_answer answer = decoder.hardware
			? OVERVIEW_HARDWARE : OVERVIEW_SOFTWARE;

		BString name;
		for (size_t j = 0; j < data.programs.size(); j++) {
			OverviewProgram& program = data.programs[j];
			if (program.team != decoder.team)
				continue;
			name = program.name;
			if (program.video != OVERVIEW_SOFTWARE)
				program.video = answer;
			break;
		}

		int64 size = (int64)decoder.width * decoder.height;
		if (size <= largest)
			continue;
		largest = size;
		data.video = answer;
		data.videoFormat = decoder.format;
		data.videoWidth = decoder.width;
		data.videoHeight = decoder.height;
		data.videoProgram = name;
		app_info app;
		if (name.IsEmpty() && be_roster->GetRunningAppInfo(decoder.team, &app)
				== B_OK) {
			data.videoProgram = app.ref.name;
		}
	}
}


// #pragma mark - Vulkan


void
OverviewReader::_StartVulkan()
{
	if (atomic_get(&fVulkanRunning) != 0)
		return;

	if (fVulkanThread >= 0) {
		status_t status;
		wait_for_thread(fVulkanThread, &status);
	}
	atomic_set(&fVulkanWanted, 0);
	atomic_set(&fVulkanRunning, 1);
	fVulkanThread = spawn_thread(_VulkanEntry, "ask vulkan",
		B_NORMAL_PRIORITY, this);
	if (fVulkanThread < 0 || resume_thread(fVulkanThread) != B_OK)
		atomic_set(&fVulkanRunning, 0);
}


/*static*/ status_t
OverviewReader::_VulkanEntry(void* self)
{
	((OverviewReader*)self)->_AskVulkan();
	return B_OK;
}


void
OverviewReader::_AskVulkan()
{
	overview_answer answer = OVERVIEW_NONE;
	BString card;
	BString version;
	BString driver;
	{
		// The device goes at the end of this block: this program does not
		// keep one.
		BGraphicsKit::BGPUDevice device;
		if (device.InitCheck() == B_OK) {
			answer = device.IsSoftware()
				? OVERVIEW_SOFTWARE : OVERVIEW_HARDWARE;
			card = device.Name();

			PFN_vkGetPhysicalDeviceProperties2 getProperties
				= (PFN_vkGetPhysicalDeviceProperties2)device.GetProcAddress(
					"vkGetPhysicalDeviceProperties2");
			if (getProperties != NULL) {
				VkPhysicalDeviceDriverProperties driverProperties = {};
				driverProperties.sType
					= VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
				VkPhysicalDeviceProperties2 properties = {};
				properties.sType
					= VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
				properties.pNext = &driverProperties;
				getProperties(device.PhysicalDevice(), &properties);

				uint32 number = properties.properties.apiVersion;
				version.SetToFormat("%u.%u",
					(unsigned)VK_API_VERSION_MAJOR(number),
					(unsigned)VK_API_VERSION_MINOR(number));
				driver = driverProperties.driverInfo;
			}
		}
	}
	// "Mesa 26.3.2 (git-…)" and "AMD Radeon RX 6600 (RADV NAVI23)"
	int32 end = driver.FindFirst(" (");
	if (end >= 0)
		driver.Truncate(end);
	end = card.FindFirst(" (");
	if (end > 0)
		card.Truncate(end);

	if (fLock.Lock()) {
		fData.vulkan = answer;
		fData.vulkanCard = card;
		fData.vulkanVersion = version;
		fData.vulkanDriver = driver;
		fLock.Unlock();
	}
	atomic_set(&fVulkanRunning, 0);
	_Tell();
}


//! The window may be waiting for this thread to end, so this does not wait.
void
OverviewReader::_Tell()
{
	BMessage message(kMsgNewData);
	fTarget.SendMessage(&message, (BHandler*)NULL, 0);
}
