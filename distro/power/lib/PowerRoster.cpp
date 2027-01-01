/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * BPowerRoster, the R5 Power Kit (docs/POWER.md, section 3).
 */


#include <PowerRoster.h>

#include <fcntl.h>
#include <new>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include <vector>

#include <Autolock.h>
#include <Looper.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <String.h>

#include <R5Admin.h>
#include <R5AdminWire.h>
#include <r5_power_profile.h>
#include <syscalls.h>

#include "PowerBattery.h"
#include "PowerProtocol.h"
#include "PowerTell.h"


using BPrivate::BatteryReader;
using BPrivate::power_status_battery_info;


static const char* kACDevice = "/dev/power/acpi_ac/0";
static const bigtime_t kServiceTimeout = 2000000;
static const bigtime_t kHoldTimeout = 50000;
	// a hold is taken from a window's thread (MediaPlayer) or between two
	// frames (Godot): never wait long
static const bigtime_t kWatchInterval = 2000000;
	// how often the watcher reads the batteries and AC, as PowerStatus did
static const uint32 kMsgWatcherPoll = 'r5pp';


// #pragma mark - helpers


static bool
read_ac(bool* _onAC)
{
	int fd = open(kACDevice, O_RDONLY);
	if (fd < 0)
		return false;
	uint8 status;
	bool ok = read(fd, &status, 1) == 1;
	close(fd);
	if (ok)
		*_onAC = status != 0;
	return ok;
}


static bool
on_ac(BatteryReader& reader)
{
	bool onAC;
	if (read_ac(&onAC))
		return onAC;

	// No AC device: plugged in unless a battery discharges (as PowerStatus
	// decides)
	reader.Update();
	for (int32 i = 0; i < reader.CountBatteries(); i++) {
		power_status_battery_info info;
		if (reader.GetBatteryInfo(i, &info) == B_OK
			&& (info.state & BATTERY_DISCHARGING) != 0)
			return false;
	}
	return true;
}


static status_t
battery_info(BatteryReader& reader, int32 index, power_battery_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;

	power_status_battery_info status;
	acpi_extended_battery_info extended;
	status_t result = reader.GetBatteryInfo(index, &status);
	if (result == B_OK)
		result = reader.GetExtendedBatteryInfo(index, &extended);
	if (result != B_OK)
		return result;

	memset(info, 0, sizeof(*info));
	info->state = (uint8)status.state;
	info->capacity = status.capacity;
	info->full_capacity = status.full_capacity;
	// ACPI reports 0xffffffff for "unknown"
	info->design_capacity = (int32)extended.design_capacity > 0
		? (int32)extended.design_capacity : -1;
	info->in_mah = extended.power_unit == ACPI_BATTERY_UNIT_MA;
	info->rate = status.current_rate > 0 ? status.current_rate : -1;

	info->percent = status.full_capacity > 0 && status.capacity >= 0
		? (int32)((int64)status.capacity * 100 / status.full_capacity) : -1;
	if (info->percent > 100)
		info->percent = 100;

	info->time_left = -1;
	if ((status.state & BATTERY_DISCHARGING) != 0)
		info->time_left = status.time_left;
	else if ((status.state & BATTERY_CHARGING) != 0
		&& status.current_rate > 0 && status.full_capacity > status.capacity) {
		info->time_left = (bigtime_t)3600
			* (status.full_capacity - status.capacity) / status.current_rate;
	}

	int32 lastFull = (int32)extended.last_full_charge;
	info->health = lastFull > 0 && info->design_capacity > 0
		? (int32)((int64)lastFull * 100 / info->design_capacity) : -1;
	return B_OK;
}


static bool
power_info(r5_power_info& info)
{
	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	return _kern_r5_get_power_info(&info, sizeof(info)) == B_OK;
}


// #pragma mark - before a sleep


/*!	The power service waits for this team while it has the message. The
	targets are told in a thread, so the watcher's looper stays free: a target
	may call StopWatching() while it gets ready.
*/
struct sleep_notice {
	BMessage*				message;
	std::vector<BMessenger>	targets;
};


static thread_id sSleepNoticeThread = -1;
	// only the watcher's looper changes it


static status_t
sleep_notice_thread(void* data)
{
	sleep_notice* notice = (sleep_notice*)data;
	BMessage message(kMsgPowerChanged);
	message.AddInt32("change", B_POWER_WILL_SLEEP);
	power_tell_and_wait(notice->targets, message, kPowerSleepNotice);
	delete notice->message;
		// answers the service
	delete notice;
	return B_OK;
}


static void
wait_for_sleep_notice()
{
	status_t result;
	if (sSleepNoticeThread >= 0)
		wait_for_thread(sSleepNoticeThread, &result);
	sSleepNoticeThread = -1;
}


// #pragma mark - the watcher


/*!	One looper per team, started by the first StartWatching() and quit by
	the last StopWatching(), as BGameController does. It reads the batteries
	and AC every two seconds (the work PowerStatus's thread did) and sends
	kMsgPowerChanged when something changed; it watches the power service
	for the profile and the settings and passes those on. The batteries are
	read in the program itself, so this also works in Safe mode, where the
	service does not run.
*/
class PowerWatcher : public BLooper {
public:
	PowerWatcher()
		:
		BLooper("power watcher"),
		fRunner(NULL),
		fOnAC(true),
		fWatchingService(false)
	{
		fReader.Connect();
		fOnAC = on_ac(fReader);
		fBatteries = _Snapshot();
	}

	virtual ~PowerWatcher()
	{
		delete fRunner;
		if (fWatchingService) {
			BMessenger service(R5_POWER_SERVICE_SIGNATURE);
			BMessage request(kMsgPowerUnwatch);
			request.AddMessenger("target", BMessenger(this));
			service.SendMessage(&request);
		}
	}

	void Start()
	{
		BMessage poll(kMsgWatcherPoll);
		fRunner = new(std::nothrow) BMessageRunner(BMessenger(this), &poll,
			kWatchInterval);
		_WatchService();
	}

	bool HasTargets() const
	{
		return !fTargets.empty();
	}

	void Add(const BMessenger& target)
	{
		fTargets.push_back(target);
	}

	bool Remove(const BMessenger& target)
	{
		for (size_t i = 0; i < fTargets.size(); i++) {
			if (fTargets[i] == target) {
				fTargets.erase(fTargets.begin() + i);
				return true;
			}
		}
		return false;
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgWatcherPoll:
				_Poll();
				break;
			case kMsgPowerChanged:
				// from the service: the profile, the settings or a sleep
				if (message->GetInt32("change", 0) == B_POWER_WILL_SLEEP)
					_TellSleep();
				else
					_Send(*message);
				break;
			default:
				BLooper::MessageReceived(message);
		}
	}

private:
	struct battery_snapshot {
		uint32	state;
		int32	percent;
		int32	minutes;
	};

	std::vector<battery_snapshot> _Snapshot()
	{
		std::vector<battery_snapshot> snapshot;
		fReader.Update();
		for (int32 i = 0; i < fReader.CountBatteries(); i++) {
			power_battery_info info;
			if (battery_info(fReader, i, &info) != B_OK)
				continue;
			battery_snapshot entry;
			entry.state = info.state;
			entry.percent = info.percent;
			entry.minutes = info.time_left < 0 ? -1
				: (int32)(info.time_left / 60);
			snapshot.push_back(entry);
		}
		return snapshot;
	}

	void _Poll()
	{
		// The launch_daemon starts the service again when it crashed; the new
		// one does not know who watches.
		if (!fWatchingService || !fService.IsValid())
			_WatchService();

		std::vector<battery_snapshot> now = _Snapshot();
		bool changed = now.size() != fBatteries.size();
		for (size_t i = 0; !changed && i < now.size(); i++) {
			changed = now[i].state != fBatteries[i].state
				|| now[i].percent != fBatteries[i].percent
				|| now[i].minutes != fBatteries[i].minutes;
		}
		fBatteries = now;
		if (changed) {
			BMessage message(kMsgPowerChanged);
			message.AddInt32("change", B_POWER_BATTERY_CHANGED);
			_Send(message);
		}

		bool onAC = on_ac(fReader);
		if (onAC != fOnAC) {
			fOnAC = onAC;
			BMessage message(kMsgPowerChanged);
			message.AddInt32("change", B_POWER_AC_CHANGED);
			message.AddBool("on ac", onAC);
			_Send(message);
		}
	}

	void _WatchService()
	{
		fWatchingService = false;
		fService = BMessenger(R5_POWER_SERVICE_SIGNATURE);
		if (!fService.IsValid())
			return;
		BMessage request(kMsgPowerWatch);
		request.AddMessenger("target", BMessenger(this));
		fWatchingService = fService.SendMessage(&request) == B_OK;
	}

	void _TellSleep()
	{
		wait_for_sleep_notice();
			// the one of the last sleep, which is done
		sleep_notice* notice = new(std::nothrow) sleep_notice;
		if (notice == NULL)
			return;
		notice->targets = fTargets;
		notice->message = DetachCurrentMessage();
		thread_id thread = spawn_thread(&sleep_notice_thread,
			"power sleep notice", B_NORMAL_PRIORITY, notice);
		if (thread >= 0 && resume_thread(thread) == B_OK) {
			sSleepNoticeThread = thread;
			return;
		}
		if (thread >= 0)
			kill_thread(thread);
		delete notice->message;
		delete notice;
	}

	void _Send(const BMessage& message)
	{
		for (size_t i = 0; i < fTargets.size(); i++)
			fTargets[i].SendMessage(const_cast<BMessage*>(&message));
	}

	BatteryReader					fReader;
	BMessageRunner*					fRunner;
	std::vector<battery_snapshot>	fBatteries;
	bool							fOnAC;
	bool							fWatchingService;
	BMessenger						fService;
	std::vector<BMessenger>			fTargets;
};


static BLocker sWatcherLock("power watcher lock");
static PowerWatcher* sWatcher = NULL;


// Called with sWatcherLock held.
static void
quit_watcher()
{
	if (sWatcher == NULL)
		return;
	PowerWatcher* watcher = sWatcher;
	sWatcher = NULL;
	if (watcher->Lock())
		watcher->Quit();
}


/*!	No looper of this library may outlive its code (Settings unloads its
	add-ons before ~BApplication walks the loopers).
*/
class PowerWatcherCleanup {
public:
	~PowerWatcherCleanup()
	{
		BAutolock locker(sWatcherLock);
		quit_watcher();
		wait_for_sleep_notice();
	}
};


static PowerWatcherCleanup sWatcherCleanup;


// #pragma mark - BPowerRoster


BPowerRoster::BPowerRoster()
	:
	fData(NULL)
{
	BatteryReader* reader = new(std::nothrow) BatteryReader;
	if (reader != NULL)
		reader->Connect();
	fData = reader;
}


BPowerRoster::~BPowerRoster()
{
	delete (BatteryReader*)fData;
}


int32
BPowerRoster::CountBatteries() const
{
	BatteryReader* reader = (BatteryReader*)fData;
	return reader != NULL ? reader->CountBatteries() : 0;
}


status_t
BPowerRoster::GetBatteryInfo(int32 index, power_battery_info* info) const
{
	BatteryReader* reader = (BatteryReader*)fData;
	if (reader == NULL)
		return B_NO_MEMORY;
	reader->Update();
	return battery_info(*reader, index, info);
}


bool
BPowerRoster::IsOnAC() const
{
	BatteryReader* reader = (BatteryReader*)fData;
	if (reader == NULL) {
		bool onAC;
		return read_ac(&onAC) ? onAC : true;
	}
	return on_ac(*reader);
}


power_profile
BPowerRoster::Profile() const
{
	r5_power_info info;
	if (!power_info(info) || info.profile > B_POWER_PROFILE_PERFORMANCE)
		return B_POWER_PROFILE_BALANCED;
	return (power_profile)info.profile;
}


bool
BPowerRoster::CanChangeProfile() const
{
	r5_power_info info;
	return power_info(info) && (info.flags & R5_POWER_F_PROFILES) != 0;
}


bool
BPowerRoster::CanSleep(power_sleep_state* state) const
{
	r5_power_info info;
	bool known = power_info(info);
	if (state != NULL) {
		if (known && (info.flags & R5_POWER_F_S0IX) != 0)
			*state = B_POWER_SLEEP_S0IX;
		else if (known && (info.flags & R5_POWER_F_S3) != 0)
			*state = B_POWER_SLEEP_S3;
		else
			*state = B_POWER_SLEEP_NONE;
	}
	return known && (info.flags & R5_POWER_F_SLEEP_WORKS) != 0;
}


status_t
BPowerRoster::GetSettings(BMessage* settings) const
{
	if (settings == NULL)
		return B_BAD_VALUE;
	BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	if (!service.IsValid())
		return B_NO_INIT;
	BMessage request(kMsgPowerGetSettings);
	status_t status = service.SendMessage(&request, settings,
		kServiceTimeout, kServiceTimeout);
	if (status != B_OK)
		return status;
	return settings->what == kMsgPowerGetSettings ? B_OK : B_ERROR;
}


status_t
BPowerRoster::SetSettings(const BMessage& settings)
{
	BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	if (!service.IsValid())
		return B_NO_INIT;
	BMessage request(settings);
	request.what = kMsgPowerSetSettings;
	BMessage reply;
	status_t status = r5_admin_send(service, &request, &reply,
		kServiceTimeout);
	if (status != B_OK)
		return status;
	return reply.GetInt32("status", B_ERROR);
}


/*static*/ status_t
BPowerRoster::StartWatching(BMessenger target)
{
	if (!target.IsValid())
		return B_BAD_VALUE;
	BAutolock locker(sWatcherLock);
	if (sWatcher == NULL) {
		sWatcher = new(std::nothrow) PowerWatcher();
		if (sWatcher == NULL)
			return B_NO_MEMORY;
		sWatcher->Run();
		if (sWatcher->Lock()) {
			sWatcher->Start();
			sWatcher->Unlock();
		}
	}
	if (!sWatcher->Lock())
		return B_ERROR;
	sWatcher->Add(target);
	sWatcher->Unlock();
	return B_OK;
}


/*static*/ status_t
BPowerRoster::StopWatching(BMessenger target)
{
	BAutolock locker(sWatcherLock);
	if (sWatcher == NULL || !sWatcher->Lock())
		return B_BAD_VALUE;
	bool removed = sWatcher->Remove(target);
	bool empty = !sWatcher->HasTargets();
	sWatcher->Unlock();
	// The last target gone: the looper goes too.
	if (empty)
		quit_watcher();
	return removed ? B_OK : B_BAD_VALUE;
}


// #pragma mark - holds (added 15 Dec 2026)


/*!	docs/design/KEEP-SCREEN-ON.md. Every program may ask: the request goes
	to the power service's admin port, where the kernel names the team and
	the account, so a program can only hold its own screen.
*/
status_t
BPowerRoster::GetHolds(BMessage* holds) const
{
	if (holds == NULL)
		return B_BAD_VALUE;
	BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	if (!service.IsValid())
		return B_NO_INIT;
	BMessage request(kMsgPowerGetHolds);
	status_t status = r5_admin_send(service, &request, holds,
		kServiceTimeout);
	if (status != B_OK)
		return status;
	status = holds->GetInt32("status", B_ERROR);
	holds->RemoveName("status");
	return status;
}


status_t
BPowerRoster::Sleep(uint32 wakeAfter, BString* reason)
{
	BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	if (!service.IsValid())
		return B_NO_INIT;
	BMessage request(kMsgPowerSleep);
	request.AddInt32("wake after", (int32)wakeAfter);
	BMessage reply;
	status_t status = r5_admin_send(service, &request, &reply,
		kServiceTimeout);
	if (status != B_OK)
		return status;
	if (reason != NULL)
		*reason = reply.GetString("reason", "");
	return reply.GetInt32("status", B_ERROR);
}


status_t
BPowerRoster::AllowSleep()
{
	BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	if (!service.IsValid())
		return B_NO_INIT;
	BMessage request(kMsgPowerAllowSleep);
	BMessage reply;
	status_t status = r5_admin_send(service, &request, &reply,
		kServiceTimeout);
	return status == B_OK ? reply.GetInt32("status", B_ERROR) : status;
}


bool
BPowerRoster::WakeFailed() const
{
	r5_power_info info;
	return power_info(info) && (info.flags & R5_POWER_F_WAKE_FAILED) != 0;
}


uint32
BPowerRoster::WakeSources() const
{
	r5_power_info info;
	uint32 sources = 0;
	if (!power_info(info))
		return sources;
	if ((info.flags & R5_POWER_F_WAKE_LID) != 0)
		sources |= B_POWER_WAKE_LID;
	if ((info.flags & R5_POWER_F_WAKE_KEYBOARD) != 0)
		sources |= B_POWER_WAKE_KEYBOARD;
	if ((info.flags & R5_POWER_F_WAKE_POINTER) != 0)
		sources |= B_POWER_WAKE_POINTER;
	return sources;
}


// The service's admin port, kept between the calls: a hold does not ask the
// registrar and the service for it every time (as BMidiRoster).
static int32 sAdminPort = -1;
static int32 sAdminTeam = -1;
static int32 sNextToken;
static pthread_once_t sTokenOnce = PTHREAD_ONCE_INIT;


static void
init_hold_tokens()
{
	// Not 1: a number from before exec() must not come back.
	sNextToken = (int32)((system_time() / 1000) & 0x3fffffff) + 1;
}


/*!	The number of the next hold. This team chooses it, so it can release a
	hold whose reply came too late.
*/
static int32
next_hold_token()
{
	pthread_once(&sTokenOnce, &init_hold_tokens);
	return atomic_add(&sNextToken, 1) & 0x7fffffff;
}


static status_t
hold_service_port(port_id* _port, team_id* _team)
{
	BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	if (!service.IsValid())
		return B_NO_INIT;
	// Not from the service's looper, which may be busy with a display.
	status_t status = r5_admin_wire_find_port_by_name(service,
		R5_POWER_ADMIN_PORT_NAME, _port);
	if (status != B_OK)
		return status == B_NAME_NOT_FOUND ? B_NO_INIT : status;
	*_team = service.Team();
	atomic_set(&sAdminPort, *_port);
	atomic_set(&sAdminTeam, *_team);
	return B_OK;
}


/*!	Sends a hold or a release and waits a moment for the answer. Without an
	answer it is still B_OK (issue #5596): the request is in the service's
	port, which is read in order, so it is carried out, and a release that
	is sent later comes after its hold. Any other result means that nothing
	was sent, or is the service's own.
*/
static status_t
send_hold_request(BMessage* request)
{
	port_id port = atomic_get(&sAdminPort);
	team_id team = atomic_get(&sAdminTeam);
	bool known = port >= 0;
	while (true) {
		if (!known) {
			status_t status = hold_service_port(&port, &team);
			if (status != B_OK)
				return status;
		}
		BMessage reply;
		bool sent;
		status_t status = r5_admin_wire_call(port, team, request, &reply,
			kHoldTimeout, NULL, &sent);
		if (status == B_OK)
			return reply.GetInt32("status", B_ERROR);
		if (sent)
			return B_OK;
		// The service started again since the last call: look once more.
		if (!known || status != B_BAD_PORT_ID)
			return status;
		known = false;
	}
}


extern "C" status_t
r5_power_hold(uint32 flags, const char* reason, int32* _token)
{
	if (_token == NULL || reason == NULL || flags == 0
		|| (flags & ~(uint32)(B_HOLD_DISPLAY_ON | B_HOLD_SYSTEM_AWAKE)) != 0)
		return B_BAD_VALUE;
	*_token = -1;
	int32 token = next_hold_token();
	BMessage request(kMsgPowerHold);
	request.AddInt32("flags", (int32)flags);
	request.AddString("reason", reason);
	request.AddInt32("token", token);
	status_t status = send_hold_request(&request);
	if (status == B_OK)
		*_token = token;
	return status;
}


extern "C" status_t
r5_power_release(int32 token)
{
	if (token < 0)
		return B_BAD_VALUE;
	BMessage request(kMsgPowerRelease);
	request.AddInt32("token", token);
	return send_hold_request(&request);
}


namespace BPowerKit {


BPowerHold::BPowerHold(uint32 flags, const char* reason)
	:
	fToken(-1),
	fFlags(flags)
{
	fStatus = r5_power_hold(flags, reason, &fToken);
}


BPowerHold::~BPowerHold()
{
	if (fStatus == B_OK)
		r5_power_release(fToken);
}


status_t
BPowerHold::InitCheck() const
{
	return fStatus;
}


uint32
BPowerHold::Flags() const
{
	return fFlags;
}


void
BPowerHold::_ReservedPowerHold1()
{
}


void
BPowerHold::_ReservedPowerHold2()
{
}


void
BPowerHold::_ReservedPowerHold3()
{
}


void
BPowerHold::_ReservedPowerHold4()
{
}


}	// namespace BPowerKit


// #pragma mark - the chassis


extern "C" status_t
r5_get_chassis_type(uint8* _type)
{
	if (_type == NULL)
		return B_BAD_VALUE;
	// The kernel reads the smbios module once (_user_r5_get_chassis_type()).
	const int32 type = _kern_r5_get_chassis_type();
	if (type < 0)
		return type;
	*_type = (uint8)type;
	return B_OK;
}
