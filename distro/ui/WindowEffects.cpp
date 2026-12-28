/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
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


#include <WindowEffects.h>

#include <View.h>
#include <Window.h>

#include <AppServerLink.h>
#include <ServerProtocol.h>
#include <AppMisc.h>


namespace BAppearanceKit {


/*!	The user's choice of B_WINDOW_SHADOW, B_WINDOW_FROSTED_GLASS and
	B_WINDOW_ANIMATIONS, from app_server. All three when it cannot be asked,
	the default of a new system.
*/
uint32
window_effects()
{
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_GET_WINDOW_EFFECTS);
	int32 code;
	uint32 effects = B_WINDOW_SHADOW | B_WINDOW_FROSTED_GLASS
		| B_WINDOW_ANIMATIONS;
	if (link.FlushWithReply(code) == B_OK && code == B_OK)
		link.Read<uint32>(&effects);
	return effects;
}


status_t
set_window_effects(uint32 effects)
{
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_WINDOW_EFFECTS);
	link.Attach<int32>((int32)effects);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}


static status_t
send_glass(int32 what, int32 token, bool glass)
{
	BPrivate::AppServerLink link;
	link.StartMessage(what);
	link.Attach<int32>(token);
	link.Attach<bool>(glass);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}


status_t
set_window_glass(BWindow* window, bool glass)
{
	if (window == NULL)
		return B_BAD_VALUE;
	// The window's top view is made on the window's link too. Without the
	// Sync(), app_server may not know it yet, and the glass is refused.
	window->Sync();
	return send_glass(AS_R5_SET_WINDOW_GLASS, _get_object_token_(window),
		glass);
}


status_t
set_view_glass(BView* view, bool glass)
{
	if (view == NULL || view->Window() == NULL)
		return B_BAD_VALUE;
	// The view is made on the window's link; this call goes on the
	// application's. Sync() lets app_server know the view first.
	view->Sync();
	return send_glass(AS_R5_SET_VIEW_GLASS, _get_object_token_(view), glass);
}


enum window_effect_strength
window_effect_strength()
{
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_GET_WINDOW_EFFECT_STRENGTH);
	int32 code;
	int32 strength = B_WINDOW_EFFECTS_BALANCED;
	if (link.FlushWithReply(code) == B_OK && code == B_OK)
		link.Read<int32>(&strength);
	if (strength < B_WINDOW_EFFECTS_QUIET || strength > B_WINDOW_EFFECTS_GLASSY)
		strength = B_WINDOW_EFFECTS_BALANCED;
	return (enum window_effect_strength)strength;
}


status_t
set_window_effect_strength(enum window_effect_strength strength)
{
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_WINDOW_EFFECT_STRENGTH);
	link.Attach<int32>((int32)strength);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}


bool
gpu_draws_text()
{
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_GPU_DRAWS_TEXT);
	int32 code;
	bool gpu = false;
	if (link.FlushWithReply(code) == B_OK && code == B_OK)
		link.Read<bool>(&gpu);
	return gpu;
}


status_t
set_window_corner_radius(BWindow* window, float radius)
{
	return set_window_corner_radii(window, radius, radius, radius, radius);
}


status_t
set_window_shadow(BWindow* window, enum window_shadow_kind kind)
{
	if (window == NULL || kind < B_WINDOW_SHADOW_DEFAULT
		|| kind > B_WINDOW_SHADOW_EDGE) {
		return B_BAD_VALUE;
	}
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_WINDOW_SHADOW);
	link.Attach<int32>(_get_object_token_(window));
	link.Attach<int32>((int32)kind);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}


bool
window_effects_active()
{
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_WINDOW_EFFECTS_ACTIVE);
	int32 code;
	bool active = false;
	if (link.FlushWithReply(code) == B_OK && code == B_OK)
		link.Read<bool>(&active);
	return active;
}


status_t
set_window_edge_line(BWindow* window, rgb_color color, float width)
{
	if (window == NULL || !(width >= 0.0f && width <= 4.0f))
		return B_BAD_VALUE;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_WINDOW_EDGE_LINE);
	link.Attach<int32>(_get_object_token_(window));
	link.Attach<rgb_color>(color);
	link.Attach<float>(width);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}


status_t
set_window_transition(BWindow* window, enum window_slide_edge edge,
	float distance, bigtime_t showDuration, bigtime_t hideDuration)
{
	if (window == NULL || edge < B_SLIDE_NONE || edge > B_SLIDE_FROM_BOTTOM
		|| !(distance >= 0.0f && distance <= 64.0f)
		|| showDuration < 0 || showDuration > 1000000
		|| hideDuration < 0 || hideDuration > 1000000) {
		return B_BAD_VALUE;
	}
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_WINDOW_TRANSITION);
	link.Attach<int32>(_get_object_token_(window));
	link.Attach<int32>((int32)edge);
	link.Attach<float>(distance);
	link.Attach<bigtime_t>(showDuration);
	link.Attach<bigtime_t>(hideDuration);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}


status_t
set_window_corner_radii(BWindow* window, float leftTop, float rightTop,
	float leftBottom, float rightBottom)
{
	if (window == NULL || !(leftTop >= 0.0f) || !(rightTop >= 0.0f)
		|| !(leftBottom >= 0.0f) || !(rightBottom >= 0.0f)) {
		return B_BAD_VALUE;
	}
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_WINDOW_CORNER_RADII);
	link.Attach<int32>(_get_object_token_(window));
	link.Attach<float>(leftTop);
	link.Attach<float>(rightTop);
	link.Attach<float>(leftBottom);
	link.Attach<float>(rightBottom);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}


status_t
get_window_frame_radii(BWindow* window, float* leftTop, float* rightTop,
	float* leftBottom, float* rightBottom)
{
	if (window == NULL)
		return B_BAD_VALUE;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_GET_WINDOW_FRAME_RADII);
	link.Attach<int32>(_get_object_token_(window));
	int32 code;
	status_t status = link.FlushWithReply(code);
	if (status == B_OK)
		status = code;
	float radii[4];
	for (int32 i = 0; i < 4 && status == B_OK; i++)
		status = link.Read<float>(&radii[i]);
	if (status != B_OK)
		return status;
	float* const targets[4] = { leftTop, rightTop, leftBottom, rightBottom };
	for (int32 i = 0; i < 4; i++) {
		if (targets[i] != NULL)
			*targets[i] = radii[i];
	}
	return B_OK;
}


status_t
set_window_tab_button(BWindow* window, uint32 what)
{
	if (window == NULL)
		return B_BAD_VALUE;
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_SET_WINDOW_TAB_BUTTON);
	link.Attach<int32>(_get_object_token_(window));
	link.Attach<uint32>(what);
	int32 code;
	status_t status = link.FlushWithReply(code);
	return status == B_OK ? code : status;
}


}	// namespace BAppearanceKit
