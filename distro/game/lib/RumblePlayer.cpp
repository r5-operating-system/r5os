/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BRumblePlayer (docs/LIBR5.md, "Game Kit"). One thread per
 * player waits on a semaphore; Play() and Stop() wake it, so a new pattern
 * replaces the one that plays at once.
 */


#include "RumblePlayer.h"

#include <GameController.h>
#include <Locker.h>

#include <math.h>
#include <new>
#include <string.h>


namespace BGameKit {


struct BRumblePlayer::Data {
	BGameController*	controller;
	sem_id				wake;
	thread_id			thread;
	status_t			status;

	// Under lock: the pattern to play, and a number that grows with every
	// Play(), Stop() and the end of the player.
	BLocker				lock;
	rumble_step			steps[B_RUMBLE_MAX_STEPS];
	int32				count;
	uint32				generation;
	bool				quit;
	bool				playing;

	Data()
		:
		controller(NULL),
		wake(-1),
		thread(-1),
		status(B_NO_INIT),
		lock("rumble player"),
		count(0),
		generation(0),
		quit(false),
		playing(false)
	{
		memset(steps, 0, sizeof(steps));
	}
};


static rumble_step
make_step(float strong, float weak, bigtime_t duration)
{
	rumble_step step;
	step.strong = strong;
	step.weak = weak;
	step.duration = duration;
	return step;
}


static float
clamp_unit(float value)
{
	if (value < 0 || value != value)
		return 0;
	return value > 1 ? 1 : value;
}


BRumblePlayer::BRumblePlayer(BGameController* controller)
	:
	fData(new(std::nothrow) Data)
{
	memset(_reserved, 0, sizeof(_reserved));
	if (fData == NULL)
		return;
	fData->controller = controller;
	fData->count = 0;
	fData->generation = 0;
	fData->quit = false;
	fData->playing = false;
	fData->thread = -1;
	fData->wake = create_sem(0, "rumble wake");
	fData->status = controller == NULL ? B_BAD_VALUE : B_OK;
	if (fData->wake < 0 || fData->lock.InitCheck() != B_OK) {
		fData->status = B_NO_MORE_SEMS;
		return;
	}
	if (fData->status != B_OK)
		return;
	fData->thread = spawn_thread(_ThreadEntry, "rumble player",
		B_NORMAL_PRIORITY, this);
	if (fData->thread < 0) {
		fData->status = fData->thread;
		return;
	}
	resume_thread(fData->thread);
}


BRumblePlayer::~BRumblePlayer()
{
	if (fData == NULL)
		return;
	if (fData->thread >= 0) {
		fData->lock.Lock();
		fData->quit = true;
		fData->generation++;
		fData->lock.Unlock();
		release_sem(fData->wake);
		status_t result;
		wait_for_thread(fData->thread, &result);
	}
	if (fData->controller != NULL && fData->status == B_OK)
		fData->controller->StopRumble();
	if (fData->wake >= 0)
		delete_sem(fData->wake);
	delete fData;
}


status_t
BRumblePlayer::InitCheck() const
{
	return fData != NULL ? fData->status : B_NO_MEMORY;
}


status_t
BRumblePlayer::Play(rumble_pattern pattern, float strength)
{
	rumble_step steps[B_RUMBLE_MAX_STEPS];
	int32 count = GetPattern(pattern, strength, steps, B_RUMBLE_MAX_STEPS);
	if (count == 0)
		return B_BAD_VALUE;
	return Play(steps, count);
}


status_t
BRumblePlayer::Play(const rumble_step* steps, int32 count)
{
	status_t status = InitCheck();
	if (status != B_OK)
		return status;
	if (steps == NULL || count < 1 || count > B_RUMBLE_MAX_STEPS)
		return B_BAD_VALUE;
	if (!fData->controller->CanRumble())
		return B_NOT_SUPPORTED;

	fData->lock.Lock();
	for (int32 i = 0; i < count; i++) {
		fData->steps[i].strong = clamp_unit(steps[i].strong);
		fData->steps[i].weak = clamp_unit(steps[i].weak);
		fData->steps[i].duration = steps[i].duration > 0
			? steps[i].duration : 1000;
	}
	fData->count = count;
	fData->generation++;
	fData->playing = true;
	fData->lock.Unlock();
	release_sem(fData->wake);
	return B_OK;
}


status_t
BRumblePlayer::Stop()
{
	status_t status = InitCheck();
	if (status != B_OK)
		return status;
	fData->lock.Lock();
	fData->count = 0;
	fData->generation++;
	fData->playing = false;
	fData->lock.Unlock();
	release_sem(fData->wake);
	return fData->controller->StopRumble();
}


bool
BRumblePlayer::IsPlaying() const
{
	if (InitCheck() != B_OK)
		return false;
	fData->lock.Lock();
	bool playing = fData->playing;
	fData->lock.Unlock();
	return playing;
}


/*static*/ status_t
BRumblePlayer::_ThreadEntry(void* data)
{
	static_cast<BRumblePlayer*>(data)->_Run();
	return B_OK;
}


void
BRumblePlayer::_Run()
{
	while (true) {
		if (acquire_sem(fData->wake) == B_INTERRUPTED)
			continue;
		// Several wakes may have come together; take them all.
		int32 extra;
		if (get_sem_count(fData->wake, &extra) == B_OK && extra > 0)
			acquire_sem_etc(fData->wake, extra, 0, 0);

		fData->lock.Lock();
		if (fData->quit) {
			fData->lock.Unlock();
			return;
		}
		rumble_step steps[B_RUMBLE_MAX_STEPS];
		int32 count = fData->count;
		memcpy(steps, fData->steps, sizeof(rumble_step) * count);
		uint32 generation = fData->generation;
		fData->lock.Unlock();

		if (count == 0) {
			// Stopped: Stop() turned the motors off, but a step that was
			// just being sent may have turned them on again.
			fData->controller->StopRumble();
			continue;
		}

		bool replaced = false;
		for (int32 i = 0; i < count && !replaced; i++) {
			fData->controller->SetRumble(steps[i].strong, steps[i].weak, 0);
			// Wait for the step, or wake early for a new pattern.
			status_t status = acquire_sem_etc(fData->wake, 1,
				B_RELATIVE_TIMEOUT, steps[i].duration);
			if (status == B_OK || status == B_INTERRUPTED) {
				// Give the wake back so the loop above sees it.
				release_sem_etc(fData->wake, 1, B_DO_NOT_RESCHEDULE);
				replaced = true;
			}
		}
		if (replaced)
			continue;

		fData->lock.Lock();
		bool current = fData->generation == generation;
		if (current) {
			fData->playing = false;
			fData->count = 0;
		}
		fData->lock.Unlock();
		if (current)
			fData->controller->StopRumble();
	}
}


/*static*/ int32
BRumblePlayer::GetPattern(rumble_pattern pattern, float strength,
	rumble_step* steps, int32 maxCount)
{
	strength = clamp_unit(strength);
	rumble_step out[B_RUMBLE_MAX_STEPS];
	int32 count = 0;
	switch (pattern) {
		case B_RUMBLE_TICK:
			out[count++] = make_step(0, 0.25f + 0.35f * strength,
				40000);
			break;
		case B_RUMBLE_BUMP:
			out[count++] = make_step(0.35f * strength, 0, 60000);
			break;
		case B_RUMBLE_HIT:
			out[count++] = make_step(0.8f * strength, 0.6f * strength,
				120000);
			break;
		case B_RUMBLE_WAVE:
		{
			// 16 steps of 50 ms: up and down like one wave
			for (int32 i = 0; i < 16; i++) {
				float wave = sinf((i + 0.5f) / 16 * M_PI);
				out[count++] = make_step(0.7f * wave * strength,
					0.5f * wave * strength, 50000);
			}
			break;
		}
		case B_RUMBLE_DOUBLE_PULSE:
			out[count++] = make_step(0.3f * strength, 0, 250000);
			out[count++] = make_step(0, 0, 200000);
			out[count++] = make_step(0.3f * strength, 0, 250000);
			break;
		default:
			return 0;
	}
	if (steps != NULL) {
		for (int32 i = 0; i < count && i < maxCount; i++)
			steps[i] = out[i];
	}
	return count;
}


}	// namespace BGameKit
