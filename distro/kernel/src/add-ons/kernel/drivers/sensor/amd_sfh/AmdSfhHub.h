/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The AMD Sensor Fusion Hub, PCI 1022:15e4: its registers, its commands, and
 * how its accelerometer is started and stopped. Written from
 * docs/specs/AMD-SFH-SPEC.md only ("the facts" below; clean room,
 * docs/LICENSING.md). Nothing here needs the kernel, so
 * scripts/test-amd-sfh.sh runs it with a hub that is played.
 */
#ifndef AMD_SFH_HUB_H
#define AMD_SFH_HUB_H


#include <OS.h>


// Registers in BAR 2 (facts, 2.1)
enum {
	kSfhCommand				= 0x10500,
	kSfhAddress				= 0x10504,	// 64 bit
	kSfhV1Parameter			= 0x10504,	// 32 bit
	kSfhV1Address			= 0x10508,	// 64 bit
	kSfhAnswer				= 0x10680,
	kSfhDiscovery			= 0x10684,
	kSfhCapabilities		= 0x1068c,
	kSfhInterruptStatus		= 0x10690,
	kSfhInterruptAcknowledge = 0x10694
};

static const uint32 kSfhMinRegistersSize = 0x20000;
static const uint32 kSfhNothingThere = 0xffffffff;
	// what a read gives when the device does not answer

static const uint32 kSfhAccelerometer = 0;
static const uint32 kSfhPeriod = 200;
	// ms; the only one that was seen to work (facts, 4.3)
static const uint32 kSfhBufferLength = 16;

static const uint32 kSfhEnableSensor = 0x1;
static const uint32 kSfhDisableSensor = 0x2;
static const uint32 kSfhStopAll = 0x8;
static const uint32 kSfhNoInterrupts = 1 << 4;

static const uint32 kSfhEnabled = 0x4;
static const uint32 kSfhDisabled = 0x5;

static const bigtime_t kSfhPollInterval = 500;

/*	1 g in the numbers of the hub. The facts leave two possibilities, 9807
	(mm/s^2) and 10000 (0.1 mg). At rest they were always 9 after a division by
	1000, never 10, which fits 9807 better: 10000 with a little noise is above
	10000 half of the time. That is a choice and no proof: nobody has seen the
	digits below 1000. The difference is 2 %.
*/
static const int32 kSfhRawPerG = 9807;

static const uint32 kSfhNoValue = 0x80000000;
	// written to the page before a start: 200000 g, so not a measurement


//	#pragma mark - commands (facts, 2.2)


static inline bool
sfh_is_v2(uint32 capabilities)
{
	return (capabilities & 0xf) == 2;
}


static inline uint32
sfh_sensors(uint32 capabilities)
{
	return capabilities >> 4;
}


static inline uint32
sfh_enable_command(bool v2, uint32 sensor, uint32 period)
{
	if (!v2)
		return (period << 16) | (sensor << 8) | kSfhEnableSensor;
	return (period << 24) | (sensor << 16) | (kSfhBufferLength << 8)
		| kSfhNoInterrupts | kSfhEnableSensor;
}


static inline uint32
sfh_disable_command(bool v2, uint32 sensor)
{
	if (!v2)
		return (sensor << 8) | kSfhDisableSensor;
	return (sensor << 16) | (kSfhBufferLength << 8) | kSfhNoInterrupts
		| kSfhDisableSensor;
}


static inline uint32
sfh_stop_all_command(bool v2)
{
	return v2 ? kSfhNoInterrupts | kSfhStopAll : kSfhStopAll;
}


static inline uint32
sfh_v1_parameter()
{
	return (kSfhBufferLength << 2) | 1;
}


/*!	Whether \a answer says that \a sensor reached \a state. The hub also puts
	answers for its other sensors in the register, on the way (facts, 3.2).
*/
static inline bool
sfh_is_answer(uint32 answer, uint32 sensor, uint32 state)
{
	return (answer & 0x3) == 0 && ((answer >> 4) & 0xf) == state
		&& ((answer >> 16) & 0x3f) == sensor;
}


static inline bool
sfh_found_sensors(uint32 discovery)
{
	return discovery != kSfhNothingThere && ((discovery >> 3) & 0x7) != 0;
}


//	#pragma mark - values (facts, 5 and 6.1)


static inline void
sfh_clear_page(volatile uint32* page)
{
	for (int i = 0; i < 8; i++)
		page[i] = kSfhNoValue;
}


/*!	Copies the last measurement. Returns false when the hub has not written one
	since sfh_clear_page(). The hub has no counter that says whether it is
	writing, so it is read until two reads are the same.
*/
static inline bool
sfh_read_page(const volatile uint32* page, int32 raw[3])
{
	uint32 value[3] = { page[0], page[1], page[2] };
	for (int tries = 0; tries < 4; tries++) {
		bool same = true;
		for (int i = 0; i < 3; i++) {
			uint32 again = page[i];
			same = same && again == value[i];
			value[i] = again;
		}
		if (same)
			break;
	}
	for (int i = 0; i < 3; i++) {
		if (value[i] == kSfhNoValue)
			return false;
	}
	for (int i = 0; i < 3; i++)
		raw[i] = (int32)value[i];
	return true;
}


/*!	Thousandths of 1 g, in the axes of <accelerometer.h>. Those are the axes of
	the hub, but the hub gives the direction things fall in, and the interface
	wants the force that holds them up.
*/
static inline int32
sfh_to_mg(int32 raw)
{
	int64 value = -(int64)raw * 1000;
	value += value < 0 ? -kSfhRawPerG / 2 : kSfhRawPerG / 2;
	return (int32)(value / kSfhRawPerG);
}


//	#pragma mark - starting and stopping


/*!	Starts and stops the accelerometer, and knows whether the hub may still
	write to memory. The caller keeps others away meanwhile.

	Access gives:
		uint32 Read(uint32 offset)
		void Write(uint32 offset, uint32 value)
		void WriteAddress(uint32 offset, uint64 address)
		void AllowMemory(bool allow)
			whether the device may use memory at all (PCI bus mastering)
		status_t Wait(bigtime_t time, bool canInterrupt)
		bigtime_t Now()
*/
template<typename Access>
class AmdSfhHub {
public:
	AmdSfhHub(Access& access)
		:
		fAccess(access),
		fCapabilities(0),
		fMayWrite(false),
		fStopUnanswered(false)
	{
	}

	/*!	Reads what the hub has. Changes nothing in it. */
	status_t Init()
	{
		fCapabilities = fAccess.Read(kSfhCapabilities);
		return fCapabilities == kSfhNothingThere ? B_DEV_NOT_READY : B_OK;
	}

	uint32 Capabilities() const
	{
		return fCapabilities;
	}

	bool IsV2() const
	{
		return sfh_is_v2(fCapabilities);
	}

	/*!	From just before a start until a stop that the hub answered. While this
		is true the page belongs to the hub. After one stop without an answer
		it stays true for good: a later "disabled" can be the late answer to
		that one, while the hub still has to do a newer start.
	*/
	bool MayWrite() const
	{
		return fMayWrite;
	}

	/*!	Whether the hub is there: it does not answer with all ones, and speaks
		the protocol that it did at Init().
	*/
	bool IsThere()
	{
		uint32 capabilities = fAccess.Read(kSfhCapabilities);
		return capabilities != kSfhNothingThere
			&& (capabilities & 0xf) == (fCapabilities & 0xf);
	}

	/*!	Has the hub write the accelerometer to \a address. Waits for the answer
		for at most \a limit, which a signal can interrupt, and stops again
		(within \a stopLimit) when that did not work.
		V1 has no answers; whether it works shows in the page.
	*/
	status_t Start(uint64 address, bigtime_t limit, bigtime_t stopLimit)
	{
		if (!IsThere())
			return B_DEV_NOT_READY;

		fMayWrite = true;
		fAccess.AllowMemory(true);

		const uint32 command = sfh_enable_command(IsV2(), kSfhAccelerometer,
			kSfhPeriod);
		if (!IsV2()) {
			fAccess.WriteAddress(kSfhV1Address, address);
			fAccess.Write(kSfhV1Parameter, sfh_v1_parameter());
			fAccess.Write(kSfhCommand, command);
			return B_OK;
		}

		// The register keeps the last answer. After a stop without an answer it
		// can already say "enabled", and then it says nothing about this
		// start. That does no harm: only the page tells whether the start
		// worked, and it has no value until the hub writes one.
		fAccess.WriteAddress(kSfhAddress, address);
		fAccess.Write(kSfhCommand, command);
		status_t status = _WaitForAnswer(kSfhEnabled, limit, true);
		if (status == B_OK
			&& !sfh_found_sensors(fAccess.Read(kSfhDiscovery))) {
			status = B_DEV_NOT_READY;
		}
		if (status != B_OK) {
			Stop(stopLimit);
			return status;
		}
		_ClearInterrupt();
		return B_OK;
	}

	/*!	Stops the accelerometer. Returns B_OK when the hub said so, and when
		that was the answer to this stop and not to an earlier one. With any
		other result MayWrite() stays true. Either way the device may not use
		memory any more afterwards.
	*/
	status_t Stop(bigtime_t limit)
	{
		if (!fMayWrite)
			return B_OK;

		status_t status = IsThere() ? _Stop(limit) : B_DEV_NOT_READY;
		fAccess.AllowMemory(false);
		if (status == B_OK)
			fMayWrite = false;
		else
			fStopUnanswered = true;
		return status;
	}

private:
	status_t _Stop(bigtime_t limit)
	{
		if (!IsV2()) {
			fAccess.WriteAddress(kSfhV1Address, 0);
			fAccess.Write(kSfhCommand,
				sfh_disable_command(false, kSfhAccelerometer));
			fAccess.Write(kSfhCommand, sfh_stop_all_command(false));
			return B_NOT_SUPPORTED;
				// no answers, so nobody knows
		}

		// "Disabled" can be the answer to an earlier stop: it is still in the
		// register, or it comes late.
		const bool isOld = fStopUnanswered
			|| sfh_is_answer(fAccess.Read(kSfhAnswer), kSfhAccelerometer,
				kSfhDisabled);

		fAccess.WriteAddress(kSfhAddress, 0);
		fAccess.Write(kSfhCommand,
			sfh_disable_command(true, kSfhAccelerometer));
		status_t status = _WaitForAnswer(kSfhDisabled, limit, false);
		if (status == B_OK && isOld)
			status = B_TIMED_OUT;
		if (status != B_OK)
			fAccess.Write(kSfhCommand, sfh_stop_all_command(true));
		_ClearInterrupt();
		return status;
	}

	status_t _WaitForAnswer(uint32 state, bigtime_t limit, bool canInterrupt)
	{
		const bigtime_t end = fAccess.Now() + limit;
		while (true) {
			// the time first: whoever was held up longer than the limit still
			// looks once
			const bool isLast = fAccess.Now() >= end;
			const uint32 answer = fAccess.Read(kSfhAnswer);
			if (answer == kSfhNothingThere)
				return B_DEV_NOT_READY;
			if (sfh_is_answer(answer, kSfhAccelerometer, state))
				return B_OK;
			if (isLast)
				return B_TIMED_OUT;
			status_t status = fAccess.Wait(kSfhPollInterval, canInterrupt);
			if (status != B_OK)
				return status;
		}
	}

	void _ClearInterrupt()
	{
		uint32 pending = fAccess.Read(kSfhInterruptStatus);
		if (pending != 0 && pending != kSfhNothingThere) {
			fAccess.Write(kSfhInterruptStatus, 0);
			fAccess.Write(kSfhInterruptAcknowledge, 0xf);
		}
	}

	Access&		fAccess;
	uint32		fCapabilities;
	bool		fMayWrite;
	bool		fStopUnanswered;
};


#endif	// AMD_SFH_HUB_H
