// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The bitmap over the video, with premultiplied alpha.

layout(location = 0) in vec2 place;
layout(location = 0) out vec4 color;

layout(set = 0, binding = 1) uniform sampler2D bitmap;

void main()
{
	color = textureLod(bitmap, place, 0.0);
}
