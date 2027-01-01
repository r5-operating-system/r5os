// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// One square of the pixel counter, in screen pixels.

layout(location = 0) in vec4 inRect;	// x, y, width, height in pixels
layout(location = 1) in vec4 inColor;	// sRGB

layout(location = 0) out vec4 outColor;

const vec2 kCorners[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(1, 1),
	vec2(0, 0), vec2(1, 1), vec2(0, 1));

void main()
{
	vec2 pixel = inRect.xy + kCorners[gl_VertexIndex] * inRect.zw;
	outColor = inColor;
	gl_Position = vec4(pixel / scene.extra.xy * 2.0 - 1.0, 0.0, 1.0);
}
