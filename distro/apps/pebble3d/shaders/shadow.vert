// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The soft shadow of one pebble on the back wall: its disc as the sun sees it
// (an ellipse), softer and fainter the farther the pebble is from the wall.

layout(location = 0) in vec4 inShadow;	// centre x and y on the wall, softness, strength
layout(location = 1) in vec4 inAxes;	// the disc's two axes on the wall (x, y each)

layout(location = 0) out vec2 outLocal;
layout(location = 1) out vec2 outLook;	// softness, strength

const vec2 kCorners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1),
	vec2(-1, -1), vec2(1, 1), vec2(-1, 1));

void main()
{
	vec2 local = kCorners[gl_VertexIndex] * 1.8;
	vec2 onWall = inShadow.xy + inAxes.xy * local.x + inAxes.zw * local.y;
	outLocal = local;
	outLook = inShadow.zw;
	gl_Position = scene.viewProj * vec4(onWall, scene.extra.z + 0.002, 1.0);
}
