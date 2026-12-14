/*
 * Copyright 2008-2009, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2024, Emir SARI, emir_sari@icloud.com.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 changes are MIT, in SPDX-Snippet markers: the instances and one
 * temperature line per sensor (from RenkuOS, github.com/RenkuOS/Source,
 * MIT, by atomozero, commit 2dc8ae6026), the GPU lines, and "unavailable"
 * instead of 0 (docs/design/GPU-SENSORS.md).
 */


#include "DataSource.h"

#include <stdio.h>
#include <stdint.h>

#include <Catalog.h>
#include <OS.h>
#include <String.h>
#include <StringForRate.h>
#include <StringForSize.h>

#include "SystemInfo.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DataSource"


const DataSource* kSources[] = {
	new UsedMemoryDataSource(),
	new CachedMemoryDataSource(),
	new SwapSpaceDataSource(),
	new PageFaultsDataSource(),
	new CPUFrequencyDataSource(),
	new CPUUsageDataSource(),
	new CPUCombinedUsageDataSource(),
	new ThermalDataSource(),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	new GPUEngineDataSource(),
	new GPUSensorDataSource(B_SENSOR_CLOCK),
	new GPUSensorDataSource(B_SENSOR_MEMORY_CLOCK),
	new GPUSensorDataSource(B_SENSOR_LOAD),
	new GPUMemoryDataSource(false),
	new GPUMemoryDataSource(true),
// SPDX-SnippetEnd
	new NetworkUsageDataSource(true),
	new NetworkUsageDataSource(false),
	new BlockCacheDataSource(),
	new SemaphoresDataSource(),
	new PortsDataSource(),
	new ThreadsDataSource(),
	new TeamsDataSource(),
	new RunningAppsDataSource(),
	new ClipboardSizeDataSource(false),
	new ClipboardSizeDataSource(true),
	new MediaNodesDataSource()
};
const size_t kSourcesCount = sizeof(kSources) / sizeof(kSources[0]);


DataSource::DataSource(int64 initialMin, int64 initialMax)
	:
	fMinimum(initialMin),
	fMaximum(initialMax),
	fInterval(1000000LL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fColorChosen(false),
// SPDX-SnippetEnd
	fColor((rgb_color){200, 0, 0})
{
}


DataSource::DataSource()
	:
	fMinimum(0),
	fMaximum(100),
	fInterval(1000000LL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fColorChosen(false),
// SPDX-SnippetEnd
	fColor((rgb_color){200, 0, 0})
{
}


DataSource::DataSource(const DataSource& other)
{
	fMinimum = other.fMinimum;
	fMaximum = other.fMaximum;
	fInterval = other.fInterval;
	fColor = other.fColor;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fColorChosen = other.fColorChosen;
// SPDX-SnippetEnd
}


DataSource::~DataSource()
{
}


DataSource*
DataSource::Copy() const
{
	return NULL;
		// this class cannot be copied
}


DataSource*
DataSource::CopyForCPU(int32 cpu) const
{
	return Copy();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
DataSource*
DataSource::CopyForInstance(int32 instance) const
{
	if (PerCPU())
		return CopyForCPU(instance);

	return Copy();
}
// SPDX-SnippetEnd


int64
DataSource::Minimum() const
{
	return fMinimum;
}


int64
DataSource::Maximum() const
{
	return fMaximum;
}


bigtime_t
DataSource::RefreshInterval() const
{
	return fInterval;
}


void
DataSource::SetLimits(int64 min, int64 max)
{
	fMinimum = min;
	fMaximum = max;
}


void
DataSource::SetRefreshInterval(bigtime_t interval)
{
	fInterval = interval;
}


void
DataSource::SetColor(rgb_color color)
{
	fColor = color;
}


int64
DataSource::NextValue(SystemInfo& info)
{
	return 0;
}


void
DataSource::Print(BString& text, int64 value) const
{
	text = "";
	fNumberFormat.Format(text, (int32)value);
}


const char*
DataSource::ShortLabel() const
{
	return Label();
}


const char*
DataSource::Name() const
{
	return Label();
}


const char*
DataSource::Label() const
{
	return "";
}


const char*
DataSource::Unit() const
{
	return "";
}


rgb_color
DataSource::Color() const
{
	return fColor;
}


bool
DataSource::AdaptiveScale() const
{
	return false;
}


scale_type
DataSource::ScaleType() const
{
	return kNoScale;
}


int32
DataSource::CPU() const
{
	return 0;
}


bool
DataSource::PerCPU() const
{
	return false;
}


bool
DataSource::MultiCPUOnly() const
{
	return false;
}


bool
DataSource::Primary() const
{
	return false;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
int32
DataSource::CountInstances() const
{
	if (PerCPU())
		return SystemInfo().CPUCount();

	return 1;
}


int32
DataSource::Instance() const
{
	return CPU();
}


bool
DataSource::Available() const
{
	return true;
}


BString
DataSource::Group() const
{
	static const struct {
		const char* internalName;
		int32 group;
	} kGroups[] = {
		{"Used memory", 0}, {"Cached memory", 0}, {"Swap space", 0},
		{"Block cache memory", 0},
		{"CPU usage", 1}, {"CPU usage (combined)", 1}, {"CPU speed", 1},
		{"Network receive", 2}, {"Network send", 2},
		{"Temperature", 3}
	};

	for (size_t i = 0; i < B_COUNT_OF(kGroups); i++) {
		if (strcmp(kGroups[i].internalName, InternalName()) != 0)
			continue;
		switch (kGroups[i].group) {
			case 0:
				return B_TRANSLATE("Memory");
			case 1:
				return B_TRANSLATE("Processor");
			case 2:
				return B_TRANSLATE("Network");
			default:
				return B_TRANSLATE("Temperature");
		}
	}

	return Name();
}
// SPDX-SnippetEnd


/*static*/ int32
DataSource::CountSources()
{
	return kSourcesCount;
}


/*static*/ const DataSource*
DataSource::SourceAt(int32 index)
{
	if (index >= (int32)kSourcesCount || index < 0)
		return NULL;

	return kSources[index];
}


/*static*/ const DataSource*
DataSource::FindSource(const char* internalName)
{
	for (uint32 i = 0; i < kSourcesCount; i++) {
		const DataSource* source = kSources[i];
		if (!strcmp(source->InternalName(), internalName))
			return source;
	}

	return NULL;
}


/*static*/ int32
DataSource::IndexOf(const DataSource* source)
{
	const char* name = source->Name();

	for (uint32 i = 0; i < kSourcesCount; i++) {
		if (!strcmp(kSources[i]->Name(), name))
			return i;
	}

	return -1;
}


//	#pragma mark -


MemoryDataSource::MemoryDataSource()
{
	SystemInfo info;

	fMinimum = 0;
	fMaximum = info.MaxMemory();
}


MemoryDataSource::~MemoryDataSource()
{
}


void
MemoryDataSource::Print(BString& text, int64 value) const
{
	char buffer[32];
	string_for_size(value, buffer, sizeof(buffer));
	text = buffer;
}


//	#pragma mark -


UsedMemoryDataSource::UsedMemoryDataSource()
{
}


UsedMemoryDataSource::~UsedMemoryDataSource()
{
}


DataSource*
UsedMemoryDataSource::Copy() const
{
	return new UsedMemoryDataSource(*this);
}


int64
UsedMemoryDataSource::NextValue(SystemInfo& info)
{
	return info.UsedMemory();
}


const char*
UsedMemoryDataSource::InternalName() const
{
	return "Used memory";
}


const char*
UsedMemoryDataSource::Label() const
{
	return B_TRANSLATE("Used memory");
}


const char*
UsedMemoryDataSource::ShortLabel() const
{
	return B_TRANSLATE("Memory");
}


bool
UsedMemoryDataSource::Primary() const
{
	return true;
}


//	#pragma mark -


CachedMemoryDataSource::CachedMemoryDataSource()
{
	fColor = (rgb_color){0, 200, 0};
}


CachedMemoryDataSource::~CachedMemoryDataSource()
{
}


DataSource*
CachedMemoryDataSource::Copy() const
{
	return new CachedMemoryDataSource(*this);
}


int64
CachedMemoryDataSource::NextValue(SystemInfo& info)
{
	return info.CachedMemory();
}


const char*
CachedMemoryDataSource::InternalName() const
{
	return "Cached memory";
}


const char*
CachedMemoryDataSource::Label() const
{
	return B_TRANSLATE("Cached memory");
}


const char*
CachedMemoryDataSource::ShortLabel() const
{
	return B_TRANSLATE("Cache");
}


bool
CachedMemoryDataSource::Primary() const
{
	return true;
}


//	#pragma mark -


SwapSpaceDataSource::SwapSpaceDataSource()
{
	SystemInfo info;

	fColor = (rgb_color){0, 120, 0};
	fMaximum = info.MaxSwapSpace();
}


SwapSpaceDataSource::~SwapSpaceDataSource()
{
}


DataSource*
SwapSpaceDataSource::Copy() const
{
	return new SwapSpaceDataSource(*this);
}


int64
SwapSpaceDataSource::NextValue(SystemInfo& info)
{
	return info.UsedSwapSpace();
}


const char*
SwapSpaceDataSource::InternalName() const
{
	return "Swap space";
}


const char*
SwapSpaceDataSource::Label() const
{
	return B_TRANSLATE("Swap space");
}


const char*
SwapSpaceDataSource::ShortLabel() const
{
	return B_TRANSLATE("Swap");
}


bool
SwapSpaceDataSource::Primary() const
{
	return true;
}


//	#pragma mark -


BlockCacheDataSource::BlockCacheDataSource()
{
	fColor = (rgb_color){0, 0, 120};
}


BlockCacheDataSource::~BlockCacheDataSource()
{
}


DataSource*
BlockCacheDataSource::Copy() const
{
	return new BlockCacheDataSource(*this);
}


int64
BlockCacheDataSource::NextValue(SystemInfo& info)
{
	return info.BlockCacheMemory();
}


const char*
BlockCacheDataSource::InternalName() const
{
	return "Block cache memory";
}


const char*
BlockCacheDataSource::Label() const
{
	return B_TRANSLATE("Block cache memory");
}


const char*
BlockCacheDataSource::ShortLabel() const
{
	return B_TRANSLATE("Block cache");
}


//	#pragma mark -


SemaphoresDataSource::SemaphoresDataSource()
{
	SystemInfo info;

	fMinimum = 0;
	fMaximum = info.MaxSemaphores();

	fColor = (rgb_color){100, 200, 100};
}


SemaphoresDataSource::~SemaphoresDataSource()
{
}


DataSource*
SemaphoresDataSource::Copy() const
{
	return new SemaphoresDataSource(*this);
}


int64
SemaphoresDataSource::NextValue(SystemInfo& info)
{
	return info.UsedSemaphores();
}


const char*
SemaphoresDataSource::InternalName() const
{
	return "Semaphores";
}


const char*
SemaphoresDataSource::Label() const
{
	return B_TRANSLATE("Semaphores");
}


const char*
SemaphoresDataSource::ShortLabel() const
{
	return B_TRANSLATE("Sems");
}


bool
SemaphoresDataSource::AdaptiveScale() const
{
	return true;
}


//	#pragma mark -


PortsDataSource::PortsDataSource()
{
	SystemInfo info;

	fMinimum = 0;
	fMaximum = info.MaxPorts();

	fColor = (rgb_color){180, 200, 180};
}


PortsDataSource::~PortsDataSource()
{
}


DataSource*
PortsDataSource::Copy() const
{
	return new PortsDataSource(*this);
}


int64
PortsDataSource::NextValue(SystemInfo& info)
{
	return info.UsedPorts();
}


const char*
PortsDataSource::InternalName() const
{
	return "Ports";
}


const char*
PortsDataSource::Label() const
{
	return B_TRANSLATE("Ports");
}


bool
PortsDataSource::AdaptiveScale() const
{
	return true;
}


//	#pragma mark -


ThreadsDataSource::ThreadsDataSource()
{
	SystemInfo info;

	fMinimum = 0;
	fMaximum = info.MaxThreads();

	fColor = (rgb_color){0, 0, 200};
}


ThreadsDataSource::~ThreadsDataSource()
{
}


DataSource*
ThreadsDataSource::Copy() const
{
	return new ThreadsDataSource(*this);
}


int64
ThreadsDataSource::NextValue(SystemInfo& info)
{
	return info.UsedThreads();
}


const char*
ThreadsDataSource::InternalName() const
{
	return "Threads";
}


const char*
ThreadsDataSource::Label() const
{
	return B_TRANSLATE("Threads");
}


bool
ThreadsDataSource::AdaptiveScale() const
{
	return true;
}


//	#pragma mark -


TeamsDataSource::TeamsDataSource()
{
	SystemInfo info;

	fMinimum = 0;
	fMaximum = info.MaxTeams();

	fColor = (rgb_color){0, 150, 255};
}


TeamsDataSource::~TeamsDataSource()
{
}


DataSource*
TeamsDataSource::Copy() const
{
	return new TeamsDataSource(*this);
}


int64
TeamsDataSource::NextValue(SystemInfo& info)
{
	return info.UsedTeams();
}


const char*
TeamsDataSource::InternalName() const
{
	return "Teams";
}


const char*
TeamsDataSource::Label() const
{
	return B_TRANSLATE("Teams");
}


bool
TeamsDataSource::AdaptiveScale() const
{
	return true;
}


//	#pragma mark -


RunningAppsDataSource::RunningAppsDataSource()
{
	SystemInfo info;

	fMinimum = 0;
	fMaximum = info.MaxRunningApps();

	fColor = (rgb_color){100, 150, 255};
}


RunningAppsDataSource::~RunningAppsDataSource()
{
}


DataSource*
RunningAppsDataSource::Copy() const
{
	return new RunningAppsDataSource(*this);
}


int64
RunningAppsDataSource::NextValue(SystemInfo& info)
{
	return info.UsedRunningApps();
}


const char*
RunningAppsDataSource::InternalName() const
{
	return "Running applications";
}


const char*
RunningAppsDataSource::Label() const
{
	return B_TRANSLATE("Running applications");
}


const char*
RunningAppsDataSource::ShortLabel() const
{
	return B_TRANSLATE("Apps");
}


bool
RunningAppsDataSource::AdaptiveScale() const
{
	return true;
}


//	#pragma mark -


CPUFrequencyDataSource::CPUFrequencyDataSource(int32 cpu)
{
	fMinimum = 0;
	fMaximum = 1000000000ll;
		// Maximum initially set at 1GHz, will be automatically raised if the actual frequency gets
		// higher than that

	_SetCPU(cpu);
}


CPUFrequencyDataSource::CPUFrequencyDataSource(const CPUFrequencyDataSource& other)
	: DataSource(other)
{
	fCPU = other.fCPU;
	fLabel = other.fLabel;
	fShortLabel = other.fShortLabel;
}


CPUFrequencyDataSource::~CPUFrequencyDataSource()
{
}


DataSource*
CPUFrequencyDataSource::Copy() const
{
	return new CPUFrequencyDataSource(*this);
}


DataSource*
CPUFrequencyDataSource::CopyForCPU(int32 cpu) const
{
	CPUFrequencyDataSource* copy = new CPUFrequencyDataSource(*this);
	copy->_SetCPU(cpu);

	return copy;
}


void
CPUFrequencyDataSource::Print(BString& text, int64 value) const
{
	BString printedFrequency;
	fNumberFormat.Format(printedFrequency, (int32)(value / 1000000));
	text.SetToFormat("%s MHz", printedFrequency.String());
}


int64
CPUFrequencyDataSource::NextValue(SystemInfo& info)
{
	int64 value = info.CPUCurrentFrequency(fCPU);

	if (value > fMaximum)
		SetLimits(0, value);

	return value;
}


const char*
CPUFrequencyDataSource::Label() const
{
	return fLabel.String();
}


const char*
CPUFrequencyDataSource::ShortLabel() const
{
	return fShortLabel.String();
}


const char*
CPUFrequencyDataSource::InternalName() const
{
	return "CPU speed";
}


const char*
CPUFrequencyDataSource::Name() const
{
	return B_TRANSLATE("CPU speed");
}


int32
CPUFrequencyDataSource::CPU() const
{
	return fCPU;
}


bool
CPUFrequencyDataSource::PerCPU() const
{
	return true;
}


bool
CPUFrequencyDataSource::Primary() const
{
	return true;
}


void
CPUFrequencyDataSource::_SetCPU(int32 cpu)
{
	fCPU = cpu;

	if (SystemInfo().CPUCount() > 1) {
		fLabel.SetToFormat(B_TRANSLATE("CPU %d speed"), (int)cpu + 1);
		fShortLabel.SetToFormat(B_TRANSLATE("CPU %d"), (int)cpu + 1);
	} else {
		fLabel = B_TRANSLATE("CPU usage");
		fShortLabel = B_TRANSLATE("CPU");
	}

	const rgb_color kColors[] = {
		// TODO: find some better defaults...
		{200, 0, 200},
		{0, 200, 200},
		{80, 80, 80},
		{230, 150, 50},
		{255, 0, 0},
		{0, 255, 0},
		{0, 0, 255},
		{0, 150, 230}
	};
	const uint32 kNumColors = B_COUNT_OF(kColors);

	fColor = kColors[cpu % kNumColors];
}


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// One line per sensor and per GPU (docs/design/GPU-SENSORS.md). The
// instance model and the per-sensor ThermalDataSource follow RenkuOS
// (github.com/RenkuOS/Source, MIT, atomozero, commit 2dc8ae6026); the
// values come from BSensorRoster instead of the thermal drivers' text.


static const uint32 kTemperatureKinds = (1 << B_SENSOR_TEMPERATURE)
	| (1 << B_SENSOR_TEMPERATURE_HOT_SPOT)
	| (1 << B_SENSOR_TEMPERATURE_MEMORY);

static const rgb_color kInstanceColors[] = {
	{200, 150, 0},
	{200, 0, 200},
	{0, 200, 200},
	{80, 80, 80},
	{255, 0, 0},
	{0, 160, 0},
	{0, 0, 255},
	{0, 150, 230},
	{120, 200, 60},
	{150, 80, 0}
};


/*!	Finds the \a instance th sensor of one of \a kinds (a mask of
	1 << sensor_kind). Returns its index in the roster's list, or -1; with
	\a instance -1 it returns how many there are.
*/
static int32
find_sensor(uint32 kinds, int32 instance, r5_sensor_info* _info = NULL)
{
	BSensorRoster roster;
	int32 found = 0;
	for (int32 i = 0; i < roster.CountSensors(); i++) {
		r5_sensor_info info;
		if (roster.GetSensorInfo(i, &info) != B_OK
			|| info.kind >= 32 || (kinds & (1u << info.kind)) == 0)
			continue;
		if (found++ == instance) {
			if (_info != NULL)
				*_info = info;
			return i;
		}
	}

	return instance < 0 ? found : -1;
}


//! The card's name, or "GPU" when the driver has none.
static BString
gpu_name(int32 gpu)
{
	BSensorRoster roster;
	r5_gpu_activity_info activity;
	if (roster.GetGPUActivity(gpu, &activity) == B_OK
		&& activity.name[0] != '\0')
		return activity.name;

	return B_TRANSLATE("GPU");
}


static BString
sensor_label(const r5_sensor_info& info)
{
	BString label;
	switch (info.source) {
		case B_SENSOR_SOURCE_GPU:
			switch (info.kind) {
				case B_SENSOR_TEMPERATURE:
					label = B_TRANSLATE("GPU");
					break;
				case B_SENSOR_TEMPERATURE_HOT_SPOT:
					label = B_TRANSLATE("GPU hot spot");
					break;
				case B_SENSOR_TEMPERATURE_MEMORY:
					label = B_TRANSLATE("GPU memory");
					break;
				case B_SENSOR_CLOCK:
					label = B_TRANSLATE("GPU clock");
					break;
				case B_SENSOR_MEMORY_CLOCK:
					label = B_TRANSLATE("GPU memory clock");
					break;
				case B_SENSOR_LOAD:
					label = B_TRANSLATE("GPU load");
					break;
				default:
					label = info.label;
					break;
			}
			break;
		case B_SENSOR_SOURCE_CPU:
			label = B_TRANSLATE("CPU");
			break;
		default:
			// An ACPI zone's own name, as Haiku showed it.
			label = info.label;
			break;
	}

	if (info.source != B_SENSOR_SOURCE_ZONE && info.index > 0)
		label << " " << (int32)info.index + 1;

	return label;
}


//	#pragma mark -


ThermalDataSource::ThermalDataSource(int32 instance)
	:
	fInstance(instance),
	fSensor(-1),
	fAvailable(true)
{
	fMinimum = 0;
	fMaximum = 100000000LL;
		// micro-degrees, raised when it gets warmer

	fColor = kInstanceColors[instance % B_COUNT_OF(kInstanceColors)];
}


ThermalDataSource::~ThermalDataSource()
{
}


DataSource*
ThermalDataSource::Copy() const
{
	return new ThermalDataSource(*this);
}


DataSource*
ThermalDataSource::CopyForInstance(int32 instance) const
{
	ThermalDataSource* copy = new ThermalDataSource(*this);
	copy->fInstance = instance;
	copy->fSensor = -1;
	copy->fColor = kInstanceColors[instance % B_COUNT_OF(kInstanceColors)];
	copy->_Resolve();
	return copy;
}


void
ThermalDataSource::_Resolve() const
{
	r5_sensor_info info;
	fSensor = find_sensor(kTemperatureKinds, fInstance, &info);
	if (fSensor >= 0)
		fLabel = sensor_label(info);
	else
		fLabel = B_TRANSLATE("Temperature");
}


const char*
ThermalDataSource::InternalName() const
{
	return "Temperature";
}


const char*
ThermalDataSource::Name() const
{
	return B_TRANSLATE("Temperature");
}


const char*
ThermalDataSource::Label() const
{
	return fLabel.String();
}


const char*
ThermalDataSource::ShortLabel() const
{
	return fLabel.String();
}


void
ThermalDataSource::Print(BString& text, int64 value) const
{
	BString printed;
	fNumberFormat.Format(printed, (int32)(value / 1000000));
	text.SetToFormat("%s °C", printed.String());
}


int64
ThermalDataSource::NextValue(SystemInfo& info)
{
	r5_sensor_info sensor;
	if (fSensor < 0 || info.GetSensor(fSensor, &sensor) != B_OK
		|| sensor.value < -40000 || sensor.value > 150000) {
		// Never 0 °C, or a number from a zone that has no reading, such
		// as 429496 °C (F11). The roster already drops those; this keeps
		// the graph safe from any other source.
		fAvailable = false;
		return fMinimum;
	}
	fAvailable = true;

	int64 value = sensor.value * 1000;
		// milli-degrees from the roster, micro-degrees in the graph

	if (value > fMaximum)
		SetLimits(0, value);

	return value;
}


int32
ThermalDataSource::CountInstances() const
{
	return find_sensor(kTemperatureKinds, -1);
}


int32
ThermalDataSource::Instance() const
{
	return fInstance;
}


bool
ThermalDataSource::Available() const
{
	return fAvailable;
}


//	#pragma mark -


static const char*
engine_name(uint32 engine)
{
	switch (engine) {
		case B_GPU_ENGINE_3D:
			return B_TRANSLATE("3D");
		case B_GPU_ENGINE_COMPUTE:
			return B_TRANSLATE("Compute");
		case B_GPU_ENGINE_COPY:
			return B_TRANSLATE("Copy");
		case B_GPU_ENGINE_VIDEO_DECODE:
			return B_TRANSLATE("Video decode");
		case B_GPU_ENGINE_VIDEO_ENCODE:
			return B_TRANSLATE("Video encode");
	}
	return B_TRANSLATE("Engine");
}


/*!	Finds the \a instance th engine R5 measures itself, on a GPU that
	draws. Engines R5 does not drive stay out (owner's choice 14). With
	\a instance -1 it returns how many there are.
*/
static int32
find_engine(int32 instance, int32* _gpu = NULL, uint32* _engine = NULL)
{
	BSensorRoster roster;
	int32 found = 0;
	for (int32 gpu = 0; gpu < roster.CountGPUs(); gpu++) {
		r5_gpu_activity_info activity;
		if (roster.GetGPUActivity(gpu, &activity) != B_OK
			|| (activity.flags & B_GPU_ACCELERATED) == 0)
			continue;
		for (uint32 i = 0; i < activity.engine_count; i++) {
			if ((activity.engine[i].flags & B_GPU_ENGINE_MEASURED) == 0)
				continue;
			if (found++ == instance) {
				if (_gpu != NULL)
					*_gpu = gpu;
				if (_engine != NULL)
					*_engine = activity.engine[i].engine;
				return 1;
			}
		}
	}

	return instance < 0 ? found : -1;
}


static int32
count_accelerated_gpus()
{
	BSensorRoster roster;
	int32 count = 0;
	for (int32 gpu = 0; gpu < roster.CountGPUs(); gpu++) {
		r5_gpu_activity_info activity;
		if (roster.GetGPUActivity(gpu, &activity) == B_OK
			&& (activity.flags & B_GPU_ACCELERATED) != 0)
			count++;
	}
	return count;
}


GPUEngineDataSource::GPUEngineDataSource(int32 instance)
	:
	fInstance(instance),
	fGPU(-1),
	fEngine(B_GPU_ENGINE_3D),
	fPreviousBusy(0),
	fPreviousTime(0),
	fAvailable(true)
{
	fMinimum = 0;
	fMaximum = 1000;
	fColor = (rgb_color){0, 150, 230};
}


GPUEngineDataSource::~GPUEngineDataSource()
{
}


DataSource*
GPUEngineDataSource::Copy() const
{
	return new GPUEngineDataSource(*this);
}


DataSource*
GPUEngineDataSource::CopyForInstance(int32 instance) const
{
	GPUEngineDataSource* copy = new GPUEngineDataSource(*this);
	copy->fInstance = instance;
	copy->fPreviousBusy = 0;
	copy->fPreviousTime = 0;
	copy->fGPU = -1;
	if (find_engine(instance, &copy->fGPU, &copy->fEngine) < 0)
		copy->fGPU = -1;

	const char* engine = engine_name(copy->fEngine);
	copy->fShortLabel = engine;
	if (copy->fGPU < 0) {
		copy->fLabel = B_TRANSLATE("GPU");
		copy->fGroup = B_TRANSLATE("GPU");
	} else {
		BString name = gpu_name(copy->fGPU);
		if (count_accelerated_gpus() > 1)
			copy->fLabel.SetToFormat("%s: %s", name.String(), engine);
		else
			copy->fLabel.SetToFormat(B_TRANSLATE("GPU %s"), engine);
		copy->fGroup.SetToFormat(B_TRANSLATE("%s: activity"), name.String());
	}

	const rgb_color kColors[] = {
		{0, 150, 230},
		{0, 180, 160},
		{230, 150, 50},
		{150, 80, 200},
		{200, 0, 120}
	};
	uint32 index = copy->fEngine > 0 ? copy->fEngine - 1 : 0;
	copy->fColor = kColors[index % B_COUNT_OF(kColors)];
	return copy;
}


void
GPUEngineDataSource::Print(BString& text, int64 value) const
{
	text = "";
	fNumberFormat.SetPrecision(1);
	fNumberFormat.FormatPercent(text, value / 1000.0);
}


int64
GPUEngineDataSource::NextValue(SystemInfo& info)
{
	r5_gpu_activity_info activity;
	if (fGPU < 0 || info.GetGPUActivity(fGPU, &activity) != B_OK
		|| (activity.flags & B_GPU_ACCELERATED) == 0) {
		fAvailable = false;
		fPreviousTime = 0;
		return fMinimum;
	}

	const r5_gpu_engine_info* engine = NULL;
	for (uint32 i = 0; i < activity.engine_count; i++) {
		if (activity.engine[i].engine == fEngine)
			engine = &activity.engine[i];
	}
	if (engine == NULL) {
		fAvailable = false;
		fPreviousTime = 0;
		return fMinimum;
	}
	fAvailable = true;

	// Load is the rise of the busy time over the time between two
	// readings, as CPUUsageDataSource does with the active time.
	int64 permille = 0;
	if (fPreviousTime > 0 && activity.time > fPreviousTime
		&& engine->busy_ns >= fPreviousBusy) {
		permille = int64(1000.0 * (engine->busy_ns - fPreviousBusy)
			/ ((activity.time - fPreviousTime) * 1000.0));
	}
	if (permille < 0)
		permille = 0;
	if (permille > 1000)
		permille = 1000;

	fPreviousBusy = engine->busy_ns;
	fPreviousTime = activity.time;
	return permille;
}


const char*
GPUEngineDataSource::InternalName() const
{
	return "GPU activity";
}


const char*
GPUEngineDataSource::Name() const
{
	return B_TRANSLATE("GPU activity");
}


const char*
GPUEngineDataSource::Label() const
{
	return fLabel.String();
}


const char*
GPUEngineDataSource::ShortLabel() const
{
	return fShortLabel.String();
}


bool
GPUEngineDataSource::Primary() const
{
	return true;
}


int32
GPUEngineDataSource::CountInstances() const
{
	return find_engine(-1);
}


int32
GPUEngineDataSource::Instance() const
{
	return fInstance;
}


bool
GPUEngineDataSource::Available() const
{
	return fAvailable;
}


BString
GPUEngineDataSource::Group() const
{
	return fGroup;
}


//	#pragma mark -


GPUSensorDataSource::GPUSensorDataSource(uint32 kind, int32 instance)
	:
	fKind(kind),
	fInstance(instance),
	fSensor(-1),
	fAvailable(true)
{
	fMinimum = 0;
	fMaximum = kind == B_SENSOR_LOAD ? 1000 : 1000000;
		// per mille; or kHz, 1 GHz at first and raised as it runs faster
	fColor = kind == B_SENSOR_LOAD ? (rgb_color){0, 180, 160}
		: kind == B_SENSOR_CLOCK ? (rgb_color){230, 150, 50}
		: (rgb_color){150, 80, 200};
}


GPUSensorDataSource::~GPUSensorDataSource()
{
}


DataSource*
GPUSensorDataSource::Copy() const
{
	return new GPUSensorDataSource(*this);
}


DataSource*
GPUSensorDataSource::CopyForInstance(int32 instance) const
{
	GPUSensorDataSource* copy = new GPUSensorDataSource(*this);
	copy->fInstance = instance;

	r5_sensor_info info;
	copy->fSensor = find_sensor(1u << fKind, instance, &info);
	if (copy->fSensor >= 0) {
		copy->fLabel = sensor_label(info);
		copy->fGroup.SetToFormat(B_TRANSLATE("%s: activity"),
			gpu_name(info.index).String());
	} else {
		copy->fLabel = Name();
		copy->fGroup = B_TRANSLATE("GPU");
	}
	return copy;
}


void
GPUSensorDataSource::Print(BString& text, int64 value) const
{
	if (fKind == B_SENSOR_LOAD) {
		text = "";
		fNumberFormat.SetPrecision(1);
		fNumberFormat.FormatPercent(text, value / 1000.0);
		return;
	}

	BString printed;
	fNumberFormat.Format(printed, (int32)(value / 1000));
	text.SetToFormat("%s MHz", printed.String());
}


int64
GPUSensorDataSource::NextValue(SystemInfo& info)
{
	r5_sensor_info sensor;
	if (fSensor < 0 || info.GetSensor(fSensor, &sensor) != B_OK) {
		fAvailable = false;
		return fMinimum;
	}
	fAvailable = true;

	int64 value = sensor.value;
	if (value < 0)
		value = 0;
	if (fKind == B_SENSOR_LOAD && value > 1000)
		value = 1000;
	if (value > fMaximum)
		SetLimits(0, value);

	return value;
}


const char*
GPUSensorDataSource::InternalName() const
{
	switch (fKind) {
		case B_SENSOR_MEMORY_CLOCK:
			return "GPU memory clock";
		case B_SENSOR_LOAD:
			return "GPU load";
		default:
			return "GPU clock";
	}
}


const char*
GPUSensorDataSource::Name() const
{
	switch (fKind) {
		case B_SENSOR_MEMORY_CLOCK:
			return B_TRANSLATE("GPU memory clock");
		case B_SENSOR_LOAD:
			return B_TRANSLATE("GPU load");
		default:
			return B_TRANSLATE("GPU clock");
	}
}


const char*
GPUSensorDataSource::Label() const
{
	return fLabel.String();
}


const char*
GPUSensorDataSource::ShortLabel() const
{
	return fLabel.String();
}


int32
GPUSensorDataSource::CountInstances() const
{
	return find_sensor(1u << fKind, -1);
}


int32
GPUSensorDataSource::Instance() const
{
	return fInstance;
}


bool
GPUSensorDataSource::Available() const
{
	return fAvailable;
}


BString
GPUSensorDataSource::Group() const
{
	return fGroup;
}


//	#pragma mark -


/*!	Finds the \a instance th GPU that draws. With \a instance -1 it
	returns how many there are.
*/
static int32
find_gpu(int32 instance)
{
	BSensorRoster roster;
	int32 found = 0;
	for (int32 gpu = 0; gpu < roster.CountGPUs(); gpu++) {
		r5_gpu_activity_info activity;
		if (roster.GetGPUActivity(gpu, &activity) != B_OK
			|| (activity.flags & B_GPU_ACCELERATED) == 0)
			continue;
		if (found++ == instance)
			return gpu;
	}

	return instance < 0 ? found : -1;
}


GPUMemoryDataSource::GPUMemoryDataSource(bool shared, int32 instance)
	:
	fShared(shared),
	fInstance(instance),
	fGPU(-1),
	fAvailable(true)
{
	fColor = shared ? (rgb_color){0, 160, 80} : (rgb_color){0, 120, 200};
}


GPUMemoryDataSource::~GPUMemoryDataSource()
{
}


DataSource*
GPUMemoryDataSource::Copy() const
{
	return new GPUMemoryDataSource(*this);
}


DataSource*
GPUMemoryDataSource::CopyForInstance(int32 instance) const
{
	GPUMemoryDataSource* copy = new GPUMemoryDataSource(*this);
	copy->fInstance = instance;
	copy->fGPU = find_gpu(instance);

	BString name = copy->fGPU >= 0 ? gpu_name(copy->fGPU)
		: BString(B_TRANSLATE("GPU"));
	if (find_gpu(-1) > 1)
		copy->fLabel.SetToFormat("%s: %s", name.String(), Name());
	else
		copy->fLabel = Name();
	copy->fGroup.SetToFormat(B_TRANSLATE("%s: memory"), name.String());

	BSensorRoster roster;
	r5_gpu_activity_info activity;
	if (copy->fGPU >= 0
		&& roster.GetGPUActivity(copy->fGPU, &activity) == B_OK) {
		uint64 total = fShared ? activity.shared_total : activity.vram_total;
		if (total > 0)
			copy->SetLimits(0, total);
	}
	return copy;
}


int64
GPUMemoryDataSource::NextValue(SystemInfo& info)
{
	r5_gpu_activity_info activity;
	if (fGPU < 0 || info.GetGPUActivity(fGPU, &activity) != B_OK
		|| (activity.flags & B_GPU_ACCELERATED) == 0) {
		fAvailable = false;
		return fMinimum;
	}
	fAvailable = true;

	uint64 total = fShared ? activity.shared_total : activity.vram_total;
	if (total > 0 && (int64)total != fMaximum)
		SetLimits(0, total);

	return fShared ? activity.shared_used : activity.vram_used;
}


const char*
GPUMemoryDataSource::InternalName() const
{
	return fShared ? "Shared GPU memory" : "Dedicated GPU memory";
}


const char*
GPUMemoryDataSource::Name() const
{
	return fShared ? B_TRANSLATE("Shared GPU memory")
		: B_TRANSLATE("Dedicated GPU memory");
}


const char*
GPUMemoryDataSource::Label() const
{
	return fLabel.String();
}


const char*
GPUMemoryDataSource::ShortLabel() const
{
	return fShared ? B_TRANSLATE("Shared") : B_TRANSLATE("Dedicated");
}


bool
GPUMemoryDataSource::Primary() const
{
	return !fShared;
}


int32
GPUMemoryDataSource::CountInstances() const
{
	return find_gpu(-1);
}


int32
GPUMemoryDataSource::Instance() const
{
	return fInstance;
}


bool
GPUMemoryDataSource::Available() const
{
	return fAvailable;
}


BString
GPUMemoryDataSource::Group() const
{
	return fGroup;
}
// SPDX-SnippetEnd




//	#pragma mark -


CPUUsageDataSource::CPUUsageDataSource(int32 cpu)
	:
	fPreviousActive(0),
	fPreviousTime(0)
{
	fMinimum = 0;
	fMaximum = 1000;

	_SetCPU(cpu);
}


CPUUsageDataSource::CPUUsageDataSource(const CPUUsageDataSource& other)
	: DataSource(other)
{
	fPreviousActive = other.fPreviousActive;
	fPreviousTime = other.fPreviousTime;
	fCPU = other.fCPU;
	fLabel = other.fLabel;
	fShortLabel = other.fShortLabel;
}


CPUUsageDataSource::~CPUUsageDataSource()
{
}


DataSource*
CPUUsageDataSource::Copy() const
{
	return new CPUUsageDataSource(*this);
}


DataSource*
CPUUsageDataSource::CopyForCPU(int32 cpu) const
{
	CPUUsageDataSource* copy = new CPUUsageDataSource(*this);
	copy->_SetCPU(cpu);

	return copy;
}


void
CPUUsageDataSource::Print(BString& text, int64 value) const
{
	text = "";
	fNumberFormat.SetPrecision(1);
	fNumberFormat.FormatPercent(text, value / 1000.0);
}


int64
CPUUsageDataSource::NextValue(SystemInfo& info)
{
	bigtime_t active = info.CPUActiveTime(fCPU);

	int64 percent = int64(1000.0 * (active - fPreviousActive)
		/ (info.Time() - fPreviousTime));
	if (percent < 0)
		percent = 0;
	if (percent > 1000)
		percent = 1000;

	fPreviousActive = active;
	fPreviousTime = info.Time();

	return percent;
}


const char*
CPUUsageDataSource::Label() const
{
	return fLabel.String();
}


const char*
CPUUsageDataSource::ShortLabel() const
{
	return fShortLabel.String();
}


const char*
CPUUsageDataSource::InternalName() const
{
	return "CPU usage";
}


const char*
CPUUsageDataSource::Name() const
{
	return B_TRANSLATE("CPU usage");
}


int32
CPUUsageDataSource::CPU() const
{
	return fCPU;
}


bool
CPUUsageDataSource::PerCPU() const
{
	return true;
}


bool
CPUUsageDataSource::Primary() const
{
	return true;
}


void
CPUUsageDataSource::_SetCPU(int32 cpu)
{
	fCPU = cpu;

	if (SystemInfo().CPUCount() > 1) {
		fLabel.SetToFormat(B_TRANSLATE("CPU %d usage"), (int)cpu + 1);
		fShortLabel.SetToFormat(B_TRANSLATE("CPU %d"), (int)cpu + 1);

	} else {
		fLabel = B_TRANSLATE("CPU usage");
		fShortLabel = B_TRANSLATE("CPU");
	}

	const rgb_color kColors[] = {
		// TODO: find some better defaults...
		{200, 0, 200},
		{0, 200, 200},
		{80, 80, 80},
		{230, 150, 50},
		{255, 0, 0},
		{0, 255, 0},
		{0, 0, 255},
		{0, 150, 230}
	};
	const uint32 kNumColors = B_COUNT_OF(kColors);

	fColor = kColors[cpu % kNumColors];
}


//	#pragma mark -


CPUCombinedUsageDataSource::CPUCombinedUsageDataSource()
	:
	fPreviousActive(0),
	fPreviousTime(0)
{
	fMinimum = 0;
	fMaximum = 1000;

	fColor = (rgb_color){200, 200, 0};
}


CPUCombinedUsageDataSource::CPUCombinedUsageDataSource(
		const CPUCombinedUsageDataSource& other)
	: DataSource(other)
{
	fPreviousActive = other.fPreviousActive;
	fPreviousTime = other.fPreviousTime;
}


CPUCombinedUsageDataSource::~CPUCombinedUsageDataSource()
{
}


DataSource*
CPUCombinedUsageDataSource::Copy() const
{
	return new CPUCombinedUsageDataSource(*this);
}


void
CPUCombinedUsageDataSource::Print(BString& text, int64 value) const
{
	text = "";
	fNumberFormat.SetPrecision(1);
	fNumberFormat.FormatPercent(text, value / 1000.0);
}


int64
CPUCombinedUsageDataSource::NextValue(SystemInfo& info)
{
	int32 running = 0;
	bigtime_t active = 0;

	for (uint32 cpu = 0; cpu < info.CPUCount(); cpu++) {
		active += info.CPUActiveTime(cpu);
		running++;
			// TODO: take disabled CPUs into account
	}

	int64 percent = int64(1000.0 * (active - fPreviousActive)
		/ (running * (info.Time() - fPreviousTime)));
	if (percent < 0)
		percent = 0;
	if (percent > 1000)
		percent = 1000;

	fPreviousActive = active;
	fPreviousTime = info.Time();

	return percent;
}


const char*
CPUCombinedUsageDataSource::Label() const
{
	return B_TRANSLATE("CPU usage");
}


const char*
CPUCombinedUsageDataSource::ShortLabel() const
{
	return B_TRANSLATE("CPU");
}


const char*
CPUCombinedUsageDataSource::InternalName() const
{
	return "CPU usage (combined)";
}


const char*
CPUCombinedUsageDataSource::Name() const
{
	return B_TRANSLATE("CPU usage (combined)");
}


bool
CPUCombinedUsageDataSource::MultiCPUOnly() const
{
	return true;
}


bool
CPUCombinedUsageDataSource::Primary() const
{
	return true;
}


//	#pragma mark -


PageFaultsDataSource::PageFaultsDataSource()
	:
	fPreviousFaults(0),
	fPreviousTime(0)
{
	SystemInfo info;
	NextValue(info);

	fMinimum = 0;
	fMaximum = 1000000000LL;

	fColor = (rgb_color){200, 0, 150, 0};
}


PageFaultsDataSource::PageFaultsDataSource(const PageFaultsDataSource& other)
	: DataSource(other)
{
	fPreviousFaults = other.fPreviousFaults;
	fPreviousTime = other.fPreviousTime;
}


PageFaultsDataSource::~PageFaultsDataSource()
{
}


DataSource*
PageFaultsDataSource::Copy() const
{
	return new PageFaultsDataSource(*this);
}


void
PageFaultsDataSource::Print(BString& text, int64 value) const
{
	BString printedPageFaults;
	fNumberFormat.SetPrecision(1);
	fNumberFormat.Format(printedPageFaults, value / 1024.0);
	text.SetToFormat(B_TRANSLATE("%s faults/s"), printedPageFaults.String());
}


int64
PageFaultsDataSource::NextValue(SystemInfo& info)
{
	uint64 faults = info.PageFaults();

	int64 faultsPerSecond = uint64(1024 * double(faults - fPreviousFaults)
		/ (info.Time() - fPreviousTime) * 1000000.0);

	fPreviousFaults = faults;
	fPreviousTime = info.Time();

	return faultsPerSecond;
}


const char*
PageFaultsDataSource::Label() const
{
	return B_TRANSLATE("Page faults");
}


const char*
PageFaultsDataSource::ShortLabel() const
{
	return B_TRANSLATE("P-faults");
}


const char*
PageFaultsDataSource::InternalName() const
{
	return "Page faults";
}


const char*
PageFaultsDataSource::Name() const
{
	return B_TRANSLATE("Page faults");
}


bool
PageFaultsDataSource::AdaptiveScale() const
{
	return true;
}


bool
PageFaultsDataSource::Primary() const
{
	return false;
}


//	#pragma mark -


NetworkUsageDataSource::NetworkUsageDataSource(bool in)
	:
	fIn(in),
	fPreviousBytes(0),
	fPreviousTime(0)
{
	SystemInfo info;
	NextValue(info);

	fMinimum = 0;
	fMaximum = 1000000000LL;

	fColor = fIn ? (rgb_color){200, 150, 0} : (rgb_color){200, 220, 0};
}


NetworkUsageDataSource::NetworkUsageDataSource(
		const NetworkUsageDataSource& other)
	: DataSource(other)
{
	fIn = other.fIn;
	fPreviousBytes = other.fPreviousBytes;
	fPreviousTime = other.fPreviousTime;
}


NetworkUsageDataSource::~NetworkUsageDataSource()
{
}


DataSource*
NetworkUsageDataSource::Copy() const
{
	return new NetworkUsageDataSource(*this);
}


void
NetworkUsageDataSource::Print(BString& text, int64 value) const
{
	char buffer[32];
	string_for_rate(value, buffer, sizeof(buffer));

	text = buffer;
}


int64
NetworkUsageDataSource::NextValue(SystemInfo& info)
{
	uint64 transferred = fIn ? info.NetworkReceived() : info.NetworkSent();

	int64 bytesPerSecond = uint64(double(transferred - fPreviousBytes)
		/ (info.Time() - fPreviousTime) * 1000000.0);

	fPreviousBytes = transferred;
	fPreviousTime = info.Time();

	return bytesPerSecond;
}


const char*
NetworkUsageDataSource::Label() const
{
	return fIn ? B_TRANSLATE("Receiving") : B_TRANSLATE("Sending");
}


const char*
NetworkUsageDataSource::ShortLabel() const
{
	return fIn ? B_TRANSLATE_COMMENT("RX", "Shorter version for Receiving.") :
		B_TRANSLATE_COMMENT("TX", "Shorter version for Sending");
}


const char*
NetworkUsageDataSource::InternalName() const
{
	return fIn ? "Network receive" : "Network send";
}


const char*
NetworkUsageDataSource::Name() const
{
	return fIn ? B_TRANSLATE("Network receive") : B_TRANSLATE("Network send");
}


bool
NetworkUsageDataSource::AdaptiveScale() const
{
	return true;
}


scale_type
NetworkUsageDataSource::ScaleType() const
{
	return kBytePerSecondScale;
}


bool
NetworkUsageDataSource::Primary() const
{
	return true;
}


//	#pragma mark -


ClipboardSizeDataSource::ClipboardSizeDataSource(bool text)
{
	fMinimum = 0;
	fMaximum = UINT32_MAX;
	fText = text;

	fColor = (rgb_color){0, 150, 255};
}


ClipboardSizeDataSource::ClipboardSizeDataSource(
		const ClipboardSizeDataSource& other)
	: DataSource(other)
{
	fText = other.fText;
}


ClipboardSizeDataSource::~ClipboardSizeDataSource()
{
}


DataSource*
ClipboardSizeDataSource::Copy() const
{
	return new ClipboardSizeDataSource(*this);
}


int64
ClipboardSizeDataSource::NextValue(SystemInfo& info)
{
	if (fText)
		return info.ClipboardTextSize()/* / 1024*/;
	return info.ClipboardSize()/* / 1024*/;
}


const char*
ClipboardSizeDataSource::InternalName() const
{
	return fText ? "Text clipboard size" : "Raw clipboard size";
}


const char*
ClipboardSizeDataSource::Label() const
{
	return fText ? B_TRANSLATE("Text clipboard")
		: B_TRANSLATE("Raw clipboard");
}


const char*
ClipboardSizeDataSource::Unit() const
{
	return "bytes"/*"KB"*/;
}


bool
ClipboardSizeDataSource::AdaptiveScale() const
{
	return true;
}


//	#pragma mark -


MediaNodesDataSource::MediaNodesDataSource()
{
	SystemInfo info;

	fMinimum = 0;
	fMaximum = INT32_MAX;

	fColor = (rgb_color){255, 150, 225};
}


MediaNodesDataSource::~MediaNodesDataSource()
{
}


DataSource*
MediaNodesDataSource::Copy() const
{
	return new MediaNodesDataSource(*this);
}


int64
MediaNodesDataSource::NextValue(SystemInfo& info)
{
	return info.MediaNodes();
}


const char*
MediaNodesDataSource::InternalName() const
{
	return "Media nodes";
}


const char*
MediaNodesDataSource::Label() const
{
	return B_TRANSLATE("Media nodes");
}


bool
MediaNodesDataSource::AdaptiveScale() const
{
	return true;
}


