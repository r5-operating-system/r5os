// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The stone, one instance per pebble.

layout(location = 0) in vec3 inPosition;	// SVG units, centred
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;		// linear
layout(location = 3) in vec4 inModel0;
layout(location = 4) in vec4 inModel1;
layout(location = 5) in vec4 inModel2;
layout(location = 6) in vec4 inModel3;
layout(location = 7) in vec4 inNormal0;
layout(location = 8) in vec4 inNormal1;
layout(location = 9) in vec4 inNormal2;

layout(location = 0) out vec3 outWorld;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec3 outColor;

void main()
{
	mat4 model = mat4(inModel0, inModel1, inModel2, inModel3);
	mat3 normalMatrix = mat3(inNormal0.xyz, inNormal1.xyz, inNormal2.xyz);
	vec4 world = model * vec4(inPosition, 1.0);
	outWorld = world.xyz;
	outNormal = normalMatrix * inNormal;
	outColor = inColor;
	gl_Position = scene.viewProj * world;
}
