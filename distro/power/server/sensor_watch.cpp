/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The power service reads the sensors once a second while a program
 * watches, and sends kMsgSensorChanged when a GPU starts or stops
 * throttling, or a sensor comes or goes. A new temperature is no message:
 * a graph reads the value itself.
 */


#include "sensor_watch.h"

#include <new>

#include <Message.h>
#include <MessageRunner.h>
#include <SensorRoster.h>


static const bigtime_t kSensorInterval = 1000000;


SensorWatch::SensorWatch()
	:
	fRunner(NULL)
{
}


SensorWatch::~SensorWatch()
{
	delete fRunner;
}


void
SensorWatch::Add(BMessenger target, BMessenger self)
{
	for (size_t i = 0; i < fWatchers.size(); i++) {
		if (fWatchers[i] == target)
			return;
	}
	fWatchers.push_back(target);
	if (fRunner != NULL)
		return;
	// The state now, so the first tick reports only a real change.
	_Read(fList, fThrottle);
	BMessage tick(kMsgSensorTick);
	fRunner = new(std::nothrow) BMessageRunner(self, &tick, kSensorInterval);
}


void
SensorWatch::Remove(BMessenger target)
{
	for (size_t i = 0; i < fWatchers.size(); i++) {
		if (fWatchers[i] == target) {
			fWatchers.erase(fWatchers.begin() + i);
			break;
		}
	}
	if (fWatchers.empty()) {
		delete fRunner;
		fRunner = NULL;
	}
}


void
SensorWatch::Tick()
{
	if (fWatchers.empty())
		return;
	BString list;
	std::vector<uint32> throttle;
	_Read(list, throttle);
	if (list != fList) {
		BMessage message(kMsgSensorChanged);
		message.AddInt32("change", B_SENSOR_LIST_CHANGED);
		_Send(message);
	}
	for (size_t gpu = 0; gpu < throttle.size(); gpu++) {
		uint32 before = gpu < fThrottle.size() ? fThrottle[gpu] : 0;
		if (throttle[gpu] == before)
			continue;
		BMessage message(kMsgSensorChanged);
		message.AddInt32("change", B_SENSOR_THROTTLE_CHANGED);
		message.AddInt32("index", (int32)gpu);
		message.AddUInt32("throttle", throttle[gpu]);
		_Send(message);
	}
	fList = list;
	fThrottle = throttle;
}


/*!	The list as one string (device and label of each sensor), and the
	throttle flags of each GPU.
*/
void
SensorWatch::_Read(BString& list, std::vector<uint32>& throttle)
{
	list.Truncate(0);
	throttle.clear();
	BSensorRoster roster;
	r5_sensor_info info;
	for (int32 i = 0; i < roster.CountSensors(); i++) {
		if (roster.GetSensorInfo(i, &info) != B_OK)
			continue;
		list << info.device << ":" << info.label << "\n";
		if (info.source != B_SENSOR_SOURCE_GPU)
			continue;
		if (throttle.size() <= info.index)
			throttle.resize(info.index + 1, 0);
		throttle[info.index] |= info.throttle;
	}
}


void
SensorWatch::_Send(BMessage& message)
{
	for (size_t i = 0; i < fWatchers.size();) {
		if (fWatchers[i].SendMessage(&message, (BHandler*)NULL, 0) == B_OK
			|| fWatchers[i].IsValid()) {
			i++;
			continue;
		}
		// The program is gone.
		fWatchers.erase(fWatchers.begin() + i);
	}
	if (fWatchers.empty()) {
		delete fRunner;
		fRunner = NULL;
	}
}
