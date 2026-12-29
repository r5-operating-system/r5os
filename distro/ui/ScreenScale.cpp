/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


// Display scaling (docs/design/SCALING.md): app_server knows the scale of a
// screen and keeps the person's choice.


#include <R5UI.h>

#include <Screen.h>
#include <Window.h>

#include <AppServerLink.h>
#include <R5ServerProtocol.h>


struct screen_scale {
	float	scale;
	int32	chosen;
	int32	recommended;
	int32	steps[16];
	int32	count;
};


static status_t
get_screen_scale(screen_id id, screen_scale& info)
{
	info.scale = 1.0f;
	info.chosen = 0;
	info.recommended = 100;
	info.count = 0;

	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_GET_SCREEN_SCALE);
	link.Attach<int32>(id.id);
	int32 code;
	status_t status = link.FlushWithReply(code);
	if (status != B_OK)
		return status;
	// an app_server without a scale: everything is at 100 %
	if (code == B_ERROR)
		return B_OK;
	if (code != B_OK)
		return code;

	int32 count = 0;
	link.Read<float>(&info.scale);
	link.Read<int32>(&info.chosen);
	link.Read<int32>(&info.recommended);
	status = link.Read<int32>(&count);
	for (int32 i = 0; status == B_OK && i < count; i++) {
		int32 step;
		status = link.Read<int32>(&step);
		if (status == B_OK && info.count < (int32)B_COUNT_OF(info.steps))
			info.steps[info.count++] = step;
	}
	return status;
}


status_t
r5_screen_scale(screen_id id, float* scale)
{
	if (scale == NULL)
		return B_BAD_VALUE;
	screen_scale info;
	status_t status = get_screen_scale(id, info);
	if (status == B_OK)
		*scale = info.scale;
	return status;
}


status_t
r5_window_scale(const BWindow* window, float* scale)
{
	if (window == NULL)
		return B_BAD_VALUE;
	// BScreen only reads the window's token
	return r5_screen_scale(BScreen(const_cast<BWindow*>(window)).ID(),
		scale);
}


status_t
r5_screen_recommended_scale(screen_id id, float* scale)
{
	if (scale == NULL)
		return B_BAD_VALUE;
	screen_scale info;
	status_t status = get_screen_scale(id, info);
	if (status == B_OK)
		*scale = info.recommended / 100.0f;
	return status;
}


status_t
r5_screen_scale_steps(screen_id id, float* scales, int32* count)
{
	if (count == NULL || *count < 0 || (*count > 0 && scales == NULL))
		return B_BAD_VALUE;
	screen_scale info;
	status_t status = get_screen_scale(id, info);
	if (status != B_OK)
		return status;
	for (int32 i = 0; i < *count && i < info.count; i++)
		scales[i] = info.steps[i] / 100.0f;
	*count = info.count;
	return B_OK;
}


status_t
r5_screen_chosen_scale(screen_id id, float* scale)
{
	if (scale == NULL)
		return B_BAD_VALUE;
	screen_scale info;
	status_t status = get_screen_scale(id, info);
	if (status == B_OK)
		*scale = info.chosen / 100.0f;
	return status;
}


status_t
r5_set_screen_scale(screen_id id, float scale)
{
	// app_server knows the steps
	if (!(scale >= 0.0f && scale <= 100.0f))
		return B_BAD_VALUE;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_SCREEN_SCALE);
	link.Attach<int32>(id.id);
	link.Attach<int32>((int32)(scale * 100.0f + 0.5f));
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}
