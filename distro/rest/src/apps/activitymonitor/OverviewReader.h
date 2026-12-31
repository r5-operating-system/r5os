/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef OVERVIEW_READER_H
#define OVERVIEW_READER_H


#include <Locker.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>

#include <map>
#include <vector>


class BSensorRoster;
class SystemInfo;


// Numbers only: the page writes them in the person's language. What is not
// known is -1, 0 or empty.

struct OverviewCard {
	BString				name;
	float				load;
		// 0 to 1, -1 unknown, as for every load here
	uint64				memoryUsed;
	uint64				memoryTotal;
		// 0 when the card has no memory of its own
	int64				clock;
		// kHz
	int32				temperature;
		// degrees Celsius, 0 unknown
};

enum overview_answer {
	OVERVIEW_NONE		= 0,
	OVERVIEW_SOFTWARE	= 1,
	OVERVIEW_HARDWARE	= 2,
	OVERVIEW_ASKING		= 3
};

struct OverviewProgram {
	team_id				team;
	BString				name;
	BString				path;
	bool				isDesktop;
	float				load;
		// of all processors together
	uint64				memory;
	float				cardLoad;
	overview_answer		video;
};

struct OverviewData {
						OverviewData();

	bool				cardRendersDesktop;
	BString				desktopCard;
	BString				driverMaker;
	BString				driver;

	overview_answer		vulkan;
	BString				vulkanCard;
	BString				vulkanVersion;
	BString				vulkanDriver;

	overview_answer		video;
	BString				videoProgram;
	BString				videoFormat;
	int32				videoWidth;
	int32				videoHeight;

	BString				processor;
	float				processorLoad;
	uint64				processorClock;
		// Hz
	int32				processorTemperature;
	int32				cores;

	std::vector<OverviewCard> cards;

	uint64				memoryTotal;
	uint64				memoryUsed;
	uint64				memoryCached;
	uint64				swapUsed;
	uint64				swapTotal;

	int64				received;
	int64				sent;
		// bytes per second
	int32				screenWidth;
	int32				screenHeight;
	float				screenRate;
	bigtime_t			running;
	uint64				diskUsed;
	uint64				diskTotal;
	int32				batteryPercent;
	uint32				batteryState;
	bigtime_t			batteryTimeLeft;
	int32				powerUse;
		// mW

	std::vector<OverviewProgram> programs;
};


/*!	Reads what the Overview page shows, once a second and only while the page
	is on the screen. It has a thread of its own, so that the window never
	waits for the media server, and one more for the question to Vulkan, which
	makes a whole device.
*/
class OverviewReader {
public:
	static	const uint32		kMsgNewData = 'ovnd';

								OverviewReader(BMessenger target);
								~OverviewReader();

			void				SetActive(bool active);
			void				AskVulkan();
				// again: what renders may have changed
			void				GetData(OverviewData& data);

private:
			struct Program {
				BString			name;
				BString			path;
				bigtime_t		busy;
				std::map<thread_id, bigtime_t> threads;
					// only of a team whose own times are not for this user
				uint64			cardBusy;
				bool			seen;
			};
			struct CardBusy {
				uint64			busy[8];
			};

	static	status_t			_ReadEntry(void* self);
	static	status_t			_VulkanEntry(void* self);
			void				_ReadLoop();
			void				_StartVulkan();
			void				_AskVulkan();
			void				_Tell();

			void				_Read(OverviewData& data);
			void				_ReadProcessor(OverviewData& data,
									SystemInfo& info,
									const BSensorRoster& sensors);
			void				_ReadCards(OverviewData& data,
									const BSensorRoster& sensors,
									std::map<team_id, uint64>& clients);
			void				_ReadSystem(OverviewData& data,
									SystemInfo& info);
			void				_ReadPrograms(OverviewData& data,
									const std::map<team_id, uint64>& clients);
			void				_ReadProgram(OverviewData& data, team_id team,
									const std::map<team_id, uint64>& clients);
			void				_ReadVideo(OverviewData& data);
			float				_Share(uint64 now, uint64 before) const;
			void				_Forget();

			BMessenger			fTarget;
			thread_id			fThread;
			thread_id			fVulkanThread;
			sem_id				fWake;
			int32				fActive;
			int32				fVulkanWanted;
			int32				fVulkanRunning;

			BLocker				fLock;
			OverviewData		fData;
				// the last reading, and the answer of Vulkan

			// of the reading before this one, only used in fThread
			bigtime_t			fTime;
			bigtime_t			fPreviousTime;
			std::vector<bigtime_t> fProcessorBusy;
			uint64				fReceived;
			uint64				fSent;
			std::vector<CardBusy> fCardBusy;
			std::map<team_id, Program> fPrograms;
			BString				fProcessor;
			int32				fCores;
			team_id				fAppServer;
};


#endif	// OVERVIEW_READER_H
