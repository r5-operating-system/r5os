// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The back wall is dark (#0b0f17), lit just enough by the sun that a shadow
// shows on it.

layout(location = 0) out vec4 outColor;

void main()
{
	vec3 base = srgb_to_linear(vec3(11.0, 15.0, 23.0) / 255.0);
	float sun = max(dot(vec3(0.0, 0.0, 1.0), normalize(scene.light.xyz)), 0.0);
	outColor = finish(base * (0.9 + 2.2 * sun / PI));
}
