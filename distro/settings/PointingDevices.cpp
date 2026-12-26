/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the Mouse, Touchpad and Touch screen pages share (#5670). See
 * PointingDevices.h.
 */


#include "PointingDevices.h"

#include <File.h>
#include <FindDirectory.h>
#include <Input.h>
#include <List.h>
#include <Message.h>
#include <Path.h>

#include <AppServerLink.h>
#include <InputServerTypes.h>
#include <R5ServerProtocol.h>
#include <R5TouchEvents.h>
#include <input_globals.h>


static const char* kPointerScaleFile = "r5_cursor_scale";


/*!	Calls \a use(name, answer) for every running pointing device, with what it
	says about itself (B_R5_GET_POINTING_DEVICE_SUBTYPE).
*/
template<typename Use>
static status_t
for_each_pointing_device(Use use)
{
	BList devices;
	status_t status = get_input_devices(&devices);
	if (status != B_OK)
		return status;

	for (int32 i = 0; i < devices.CountItems(); i++) {
		BInputDevice* device = static_cast<BInputDevice*>(devices.ItemAt(i));
		if (device == NULL)
			continue;
		if (device->Type() == B_POINTING_DEVICE && device->Name() != NULL) {
			BMessage answer;
			if (device->Control(B_R5_GET_POINTING_DEVICE_SUBTYPE, &answer)
					!= B_OK) {
				answer.MakeEmpty();
			}
			use(device->Name(), answer);
		}
		delete device;
	}
	return B_OK;
}


// a finger, or the pen of a display: no wheel and no pointer to set up
static bool
is_digitizer(const BMessage& answer)
{
	return answer.GetBool("be:touch_screen", false)
		|| answer.GetBool(R5_DIGITIZER_FIELD, false);
}


status_t
r5_list_pointing_devices(pointing_kind kind, BStringList& names)
{
	names.MakeEmpty();
	return for_each_pointing_device(
		[&](const char* name, const BMessage& answer) {
			bool touchpad = answer.GetInt32("be:device_subtype",
				B_UNKNOWN_POINTING_DEVICE) == B_TOUCHPAD_POINTING_DEVICE;
			if (!is_digitizer(answer)
				&& touchpad == (kind == kPointingTouchpad)) {
				names.Add(name);
			}
		});
}


status_t
r5_list_digitizers(std::vector<r5_digitizer>& digitizers)
{
	digitizers.clear();
	return for_each_pointing_device(
		[&](const char* name, const BMessage& answer) {
			if (!is_digitizer(answer))
				return;
			r5_digitizer digitizer;
			digitizer.name = name;
			digitizer.pen = !answer.GetBool("be:touch_screen", false);
			digitizer.builtIn = answer.GetBool(R5_DIGITIZER_BUILT_IN_FIELD,
				false);
			digitizer.size = answer.GetPoint(R5_DIGITIZER_SIZE_FIELD,
				BPoint(0, 0));
			digitizers.push_back(digitizer);
		});
}


status_t
r5_get_mouse_wheel(const char* name, int32& speed, bool& reverse)
{
	speed = kR5DefaultWheelSpeed;
	reverse = kR5DefaultWheelReverse;

	BMessage command(IS_R5_GET_MOUSE_WHEEL);
	BMessage reply;
	if (name != NULL)
		command.AddString("mouse_name", name);
	status_t status = _control_input_server_(&command, &reply);
	if (status != B_OK)
		return status;

	speed = reply.GetInt32("r5:wheel_speed", kR5DefaultWheelSpeed);
	reverse = reply.GetBool("r5:wheel_reverse", kR5DefaultWheelReverse);
	return B_OK;
}


status_t
r5_set_mouse_wheel(const char* name, int32 speed, bool reverse)
{
	BMessage command(IS_R5_SET_MOUSE_WHEEL);
	BMessage reply;
	if (name != NULL)
		command.AddString("mouse_name", name);
	command.AddInt32("r5:wheel_speed", speed);
	command.AddBool("r5:wheel_reverse", reverse);
	return _control_input_server_(&command, &reply);
}


float
r5_read_pointer_scale()
{
	float scale = 1.0f;
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK
		&& path.Append(kPointerScaleFile) == B_OK) {
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck() != B_OK
			|| file.Read(&scale, sizeof(scale)) != (ssize_t)sizeof(scale)) {
			scale = 1.0f;
		}
	}
	// As Input's slider: 1 to 2 (app_server takes up to 3).
	if (!(scale >= 1.0f))
		scale = 1.0f;
	if (scale > 2.0f)
		scale = 2.0f;
	return scale;
}


status_t
r5_write_pointer_scale(float scale)
{
	if (!(scale >= 1.0f))
		scale = 1.0f;
	if (scale > 2.0f)
		scale = 2.0f;

	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(kPointerScaleFile);
	if (status != B_OK)
		return status;

	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	if (file.Write(&scale, sizeof(scale)) != (ssize_t)sizeof(scale))
		return B_IO_ERROR;

	// app_server makes the cursors of this desktop again (#5670).
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_CURSOR_SCALE_CHANGED);
	return link.Flush();
}
