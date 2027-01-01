/*
 * Copyright 2008-2009, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 changes are MIT, in SPDX-Snippet markers. The instances
 * (CountInstances(), CopyForInstance(), Instance()) and the per-sensor
 * ThermalDataSource are from RenkuOS (github.com/RenkuOS/Source, MIT, by
 * atomozero, commit 2dc8ae6026, 1 Dec 2026). docs/design/GPU-SENSORS.md.
 */
#ifndef DATA_SOURCE_H
#define DATA_SOURCE_H


#include <InterfaceDefs.h>
#include <NumberFormat.h>
#include <String.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <SensorRoster.h>
// SPDX-SnippetEnd

class SystemInfo;


enum scale_type {
	kNoScale,
	kBytePerSecondScale,
};

class DataSource {
public:
						DataSource(int64 initialMin, int64 initialMax);
						DataSource();
						DataSource(const DataSource& other);
	virtual				~DataSource();

	virtual DataSource*	Copy() const;
	virtual DataSource*	CopyForCPU(int32 cpu) const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual DataSource*	CopyForInstance(int32 instance) const;
// SPDX-SnippetEnd

			int64		Minimum() const;
			int64		Maximum() const;
			bigtime_t	RefreshInterval() const;

	virtual void		SetLimits(int64 min, int64 max);
	virtual void		SetRefreshInterval(bigtime_t interval);
	virtual void		SetColor(rgb_color color);

	virtual	int64		NextValue(SystemInfo& info);
	virtual void		Print(BString& text, int64 value) const;

	virtual const char*	InternalName() const = 0;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual const char*	Unit() const;
	virtual rgb_color	Color() const;
	virtual bool		AdaptiveScale() const;
	virtual scale_type	ScaleType() const;
	virtual int32		CPU() const;
	virtual bool		PerCPU() const;
	virtual bool		MultiCPUOnly() const;
	virtual bool		Primary() const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A source can be shown several times: once per CPU, sensor or GPU.
	// None means the computer does not have it: it is not offered.
	virtual int32		CountInstances() const;
	virtual int32		Instance() const;
	// False when the last NextValue() had no data: the legend says
	// "unavailable" and no line is drawn, never 0.
	virtual bool		Available() const;
	// The title of the card a graph sits in: "Processor", "Memory", or
	// the GPU's name. The first line of a graph names it.
	virtual BString		Group() const;
	// True when the person chose this line's colour; else the first line
	// of a graph takes the accent (owner's choice 20).
			bool		ColorChosen() const { return fColorChosen; }
			void		SetColorChosen(bool chosen)
							{ fColorChosen = chosen; }
// SPDX-SnippetEnd

	static int32		CountSources();
	static const DataSource* SourceAt(int32 index);
	static const DataSource* FindSource(const char* internalName);
	static int32		IndexOf(const DataSource* source);

protected:
	int64				fMinimum;
	int64				fMaximum;
	bigtime_t			fInterval;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	bool				fColorChosen;
// SPDX-SnippetEnd

	rgb_color			fColor;

	mutable BNumberFormat	fNumberFormat;
};


class MemoryDataSource : public DataSource {
public:
						MemoryDataSource();
	virtual				~MemoryDataSource();

	virtual void		Print(BString& text, int64 value) const;
};


class UsedMemoryDataSource : public MemoryDataSource {
public:
						UsedMemoryDataSource();
	virtual				~UsedMemoryDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		Primary() const;
};


class CachedMemoryDataSource : public MemoryDataSource {
public:
						CachedMemoryDataSource();
	virtual				~CachedMemoryDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		Primary() const;
};


class SwapSpaceDataSource : public MemoryDataSource {
public:
						SwapSpaceDataSource();
	virtual				~SwapSpaceDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		Primary() const;
};


class BlockCacheDataSource : public MemoryDataSource {
public:
						BlockCacheDataSource();
	virtual				~BlockCacheDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
};


class SemaphoresDataSource : public DataSource {
public:
						SemaphoresDataSource();
	virtual				~SemaphoresDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		AdaptiveScale() const;
};


class PortsDataSource : public DataSource {
public:
						PortsDataSource();
	virtual				~PortsDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual bool		AdaptiveScale() const;
};


class ThreadsDataSource : public DataSource {
public:
						ThreadsDataSource();
	virtual				~ThreadsDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual bool		AdaptiveScale() const;
};


class TeamsDataSource : public DataSource {
public:
						TeamsDataSource();
	virtual				~TeamsDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual bool		AdaptiveScale() const;
};


class RunningAppsDataSource : public DataSource {
public:
						RunningAppsDataSource();
	virtual				~RunningAppsDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		AdaptiveScale() const;
};


class CPUUsageDataSource : public DataSource {
public:
						CPUUsageDataSource(int32 cpu = 0);
						CPUUsageDataSource(const CPUUsageDataSource& other);
	virtual				~CPUUsageDataSource();

	virtual DataSource*	Copy() const;
	virtual DataSource*	CopyForCPU(int32 cpu) const;

	virtual void		Print(BString& text, int64 value) const;
	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;

	virtual int32		CPU() const;
	virtual bool		PerCPU() const;
	virtual bool		Primary() const;

private:
			void		_SetCPU(int32 cpu);

	bigtime_t			fPreviousActive;
	bigtime_t			fPreviousTime;
	int32				fCPU;
	BString				fLabel;
	BString				fShortLabel;
};


class CPUCombinedUsageDataSource : public DataSource {
public:
						CPUCombinedUsageDataSource();
						CPUCombinedUsageDataSource(
							const CPUCombinedUsageDataSource& other);
	virtual				~CPUCombinedUsageDataSource();

	virtual DataSource*	Copy() const;

	virtual void		Print(BString& text, int64 value) const;
	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;

	virtual bool		MultiCPUOnly() const;
	virtual bool		Primary() const;

private:
	bigtime_t			fPreviousActive;
	bigtime_t			fPreviousTime;
};


class CPUFrequencyDataSource : public DataSource {
public:
						CPUFrequencyDataSource(int32 cpu = 0);
						CPUFrequencyDataSource(const CPUFrequencyDataSource& other);
	virtual				~CPUFrequencyDataSource();

	virtual DataSource*	Copy() const;
	virtual DataSource*	CopyForCPU(int32 cpu) const;

	virtual void		Print(BString& text, int64 value) const;
	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;

	virtual int32		CPU() const;
	virtual bool		PerCPU() const;
	virtual bool		Primary() const;

private:
			void		_SetCPU(int32 cpu);

	int32				fCPU;
	BString				fLabel;
	BString				fShortLabel;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class ThermalDataSource : public DataSource {
public:
						ThermalDataSource(int32 instance = 0);
	virtual				~ThermalDataSource();

	virtual DataSource*	Copy() const;
	virtual DataSource*	CopyForInstance(int32 instance) const;

	virtual void		Print(BString& text, int64 value) const;
	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;

	virtual int32		CountInstances() const;
	virtual int32		Instance() const;
	virtual bool		Available() const;

private:
			void		_Resolve() const;

	int32				fInstance;
	mutable int32		fSensor;
	mutable BString		fLabel;
	bool				fAvailable;
};


// Load of one GPU engine, from R5's own busy time (owner's choice 12).
class GPUEngineDataSource : public DataSource {
public:
						GPUEngineDataSource(int32 instance = 0);
	virtual				~GPUEngineDataSource();

	virtual DataSource*	Copy() const;
	virtual DataSource*	CopyForInstance(int32 instance) const;

	virtual void		Print(BString& text, int64 value) const;
	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		Primary() const;

	virtual int32		CountInstances() const;
	virtual int32		Instance() const;
	virtual bool		Available() const;
	virtual BString		Group() const;

private:
	int32				fInstance;
	int32				fGPU;
	uint32				fEngine;
	BString				fLabel;
	BString				fGroup;
	BString				fShortLabel;
	uint64				fPreviousBusy;
	bigtime_t			fPreviousTime;
	bool				fAvailable;
};


// A GPU sensor that is no temperature: the graphics clock, the memory
// clock, or the firmware's own load figure (owner's choice 10).
class GPUSensorDataSource : public DataSource {
public:
						GPUSensorDataSource(uint32 kind = B_SENSOR_CLOCK,
							int32 instance = 0);
	virtual				~GPUSensorDataSource();

	virtual DataSource*	Copy() const;
	virtual DataSource*	CopyForInstance(int32 instance) const;

	virtual void		Print(BString& text, int64 value) const;
	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;

	virtual int32		CountInstances() const;
	virtual int32		Instance() const;
	virtual bool		Available() const;
	virtual BString		Group() const;

private:
	uint32				fKind;
	int32				fInstance;
	int32				fSensor;
	BString				fLabel;
	BString				fGroup;
	bool				fAvailable;
};


// Dedicated (VRAM) or shared (GART) memory a GPU uses.
class GPUMemoryDataSource : public MemoryDataSource {
public:
						GPUMemoryDataSource(bool shared,
							int32 instance = 0);
	virtual				~GPUMemoryDataSource();

	virtual DataSource*	Copy() const;
	virtual DataSource*	CopyForInstance(int32 instance) const;

	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		Primary() const;

	virtual int32		CountInstances() const;
	virtual int32		Instance() const;
	virtual bool		Available() const;
	virtual BString		Group() const;

private:
	bool				fShared;
	int32				fInstance;
	int32				fGPU;
	BString				fLabel;
	BString				fGroup;
	bool				fAvailable;
};
// SPDX-SnippetEnd



class PageFaultsDataSource : public DataSource {
public:
						PageFaultsDataSource();
						PageFaultsDataSource(
							const PageFaultsDataSource& other);
	virtual				~PageFaultsDataSource();

	virtual DataSource*	Copy() const;

	virtual void		Print(BString& text, int64 value) const;
	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		AdaptiveScale() const;
	virtual bool		Primary() const;

private:
	uint32				fPreviousFaults;
	bigtime_t			fPreviousTime;
};


class NetworkUsageDataSource : public DataSource {
public:
						NetworkUsageDataSource(bool in);
						NetworkUsageDataSource(
							const NetworkUsageDataSource& other);
	virtual				~NetworkUsageDataSource();

	virtual DataSource*	Copy() const;

	virtual void		Print(BString& text, int64 value) const;
	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Name() const;
	virtual const char*	Label() const;
	virtual const char*	ShortLabel() const;
	virtual bool		AdaptiveScale() const;
	virtual scale_type	ScaleType() const;
	virtual bool		Primary() const;

private:
	bool				fIn;
	uint64				fPreviousBytes;
	bigtime_t			fPreviousTime;
};


class ClipboardSizeDataSource : public DataSource {
public:
						ClipboardSizeDataSource(bool text);
						ClipboardSizeDataSource(
							const ClipboardSizeDataSource& other);
	virtual				~ClipboardSizeDataSource();

	virtual DataSource*	Copy() const;

	virtual	int64		NextValue(SystemInfo& info);

	virtual const char*	InternalName() const;
	virtual const char*	Label() const;
	virtual const char*	Unit() const;
	virtual bool		AdaptiveScale() const;

private:
	bool				fText;
};


class MediaNodesDataSource : public DataSource {
public:
						MediaNodesDataSource();
	virtual				~MediaNodesDataSource();

	virtual DataSource*	Copy() const;

	virtual const char*	InternalName() const;
	virtual	int64		NextValue(SystemInfo& info);
	virtual const char*	Label() const;
	virtual bool		AdaptiveScale() const;
};

#endif	// DATA_SOURCE_H
