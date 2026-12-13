// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

layout(location = 0) in vec2 inLocal;
layout(location = 1) in vec2 inLook;

layout(location = 0) out vec4 outColor;

void main()
{
	float distance = length(inLocal);
	float softness = inLook.x;
	float alpha = inLook.y * (1.0 - smoothstep(1.0 - softness, 1.0 + softness, distance));
	outColor = vec4(0.0, 0.0, 0.0, alpha);
}
