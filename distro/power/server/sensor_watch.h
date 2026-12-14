/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The power service's side of BSensorRoster::StartWatching()
 * (docs/design/GPU-SENSORS.md, decision 8b).
 */
#ifndef _SENSOR_WATCH_H
#define _SENSOR_WATCH_H


#include <Messenger.h>
#include <String.h>

#include <vector>


class BMessageRunner;


class SensorWatch {
public:
								SensorWatch();
								~SensorWatch();

	// Watchers of kMsgSensorChanged. The first one starts a reading once a
	// second, sent as kMsgSensorTick to \a self; the last one stops it.
			void				Add(BMessenger target, BMessenger self);
			void				Remove(BMessenger target);

	// On kMsgSensorTick: reads the sensors and tells every watcher what
	// changed.
			void				Tick();

private:
			void				_Read(BString& list,
									std::vector<uint32>& throttle);
			void				_Send(BMessage& message);

			std::vector<BMessenger> fWatchers;
			BMessageRunner*		fRunner;
			BString				fList;
			std::vector<uint32>	fThrottle;
};


const uint32 kMsgSensorTick = 'r5st';


#endif	// _SENSOR_WATCH_H
