// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The back wall: one large plane that fills the picture, so there is no line
// anywhere (owner, 13 Dec 2026).

const vec2 kCorners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1),
	vec2(-1, -1), vec2(1, 1), vec2(-1, 1));

void main()
{
	vec2 corner = kCorners[gl_VertexIndex];
	vec3 world = vec3(corner.x * 80.0, corner.y * 60.0 + 20.0, scene.extra.z);
	gl_Position = scene.viewProj * vec4(world, 1.0);
}
