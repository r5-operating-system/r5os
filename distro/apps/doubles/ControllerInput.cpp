/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The game controller of a board game, shared by Doubles and Sudoku.
 */


#include "ControllerInput.h"

#include <MessageRunner.h>

#include <GameController.h>

#include <algorithm>
#include <stdlib.h>


using BGameKit::BRumblePlayer;


namespace {

const bigtime_t kPollInterval = 16000;
const int16 kStickOn = 20000;
const int16 kStickOff = 12000;

}	// namespace


ControllerInput::ControllerInput()
	:
	fController(NULL),
	fRumble(NULL),
	fPollRunner(NULL),
	fButtons(0),
	fStickDirection(-1)
{
}


ControllerInput::~ControllerInput()
{
	Close();
}


bool
ControllerInput::Open(BMessenger target, uint32 poll)
{
	if (fController != NULL)
		return true;
	BGameController* controller = new BGameController();
	if (controller->CountDevices() == 0)
		controller->RescanDevices();
	char name[B_OS_NAME_LENGTH];
	bool opened = false;
	for (int32 i = 0; i < controller->CountDevices() && !opened; i++) {
		if (controller->GetDeviceName(i, name, sizeof(name)) == B_OK
			&& controller->Open(name) == B_OK)
			opened = true;
	}
	if (!opened) {
		delete controller;
		return false;
	}
	fController = controller;
	Reset();
	if (fController->CanRumble())
		fRumble = new BRumblePlayer(fController);
	BMessage message(poll);
	fPollRunner = new BMessageRunner(target, &message, kPollInterval);
	return true;
}


void
ControllerInput::Close()
{
	delete fPollRunner;
	fPollRunner = NULL;
	// The player goes before the controller (RumblePlayer.h).
	delete fRumble;
	fRumble = NULL;
	if (fController != NULL)
		fController->Close();
	delete fController;
	fController = NULL;
}


bool
ControllerInput::IsOpen() const
{
	return fController != NULL;
}


const char*
ControllerInput::DeviceName() const
{
	return fController != NULL ? fController->DeviceName() : NULL;
}


void
ControllerInput::Reset()
{
	fButtons = 0;
	fStickDirection = -1;
}


bool
ControllerInput::Poll(uint32& pressed, int32& stick)
{
	pressed = 0;
	stick = -1;
	if (fController == NULL)
		return false;
	if (fController->Update() != B_OK) {
		Close();
		return false;
	}
	uint32 buttons = fController->ButtonValues();
	pressed = buttons & ~fButtons;
	fButtons = buttons;

	// The left stick works like the d-pad: one push per direction.
	int16 stickX = fController->AxisValue(B_CONTROLLER_AXIS_LEFT_X);
	int16 stickY = fController->AxisValue(B_CONTROLLER_AXIS_LEFT_Y);
	int32 direction = -1;
	if (std::max(abs(stickX), abs(stickY)) >= kStickOn) {
		if (abs(stickX) > abs(stickY))
			direction = stickX < 0 ? kStickLeft : kStickRight;
		else
			direction = stickY < 0 ? kStickUp : kStickDown;
	}
	if (direction >= 0 && fStickDirection < 0)
		stick = direction;
	if (direction >= 0)
		fStickDirection = direction;
	else if (std::max(abs(stickX), abs(stickY)) < kStickOff)
		fStickDirection = -1;
	return true;
}


/*static*/ int32
ControllerInput::Direction(uint32 pressed, int32 stick)
{
	static const struct {
		int32	direction;
		int32	button;
	} kPad[] = {
		{ kStickLeft, B_CONTROLLER_BUTTON_DPAD_LEFT },
		{ kStickRight, B_CONTROLLER_BUTTON_DPAD_RIGHT },
		{ kStickUp, B_CONTROLLER_BUTTON_DPAD_UP },
		{ kStickDown, B_CONTROLLER_BUTTON_DPAD_DOWN }
	};
	for (size_t i = 0; i < sizeof(kPad) / sizeof(kPad[0]); i++) {
		if ((pressed & (1u << kPad[i].button)) != 0
			|| stick == kPad[i].direction)
			return kPad[i].direction;
	}
	return -1;
}


void
ControllerInput::Rumble(BGameKit::rumble_pattern pattern, float strength)
{
	if (fRumble != NULL)
		fRumble->Play(pattern, strength);
}


void
ControllerInput::Rumble(const BGameKit::rumble_step* steps, int32 count)
{
	if (fRumble != NULL)
		fRumble->Play(steps, count);
}


void
ControllerInput::StopRumble()
{
	if (fRumble != NULL)
		fRumble->Stop();
}
