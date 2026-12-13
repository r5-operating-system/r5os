// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

layout(location = 0) in vec4 inColor;

layout(location = 0) out vec4 outColor;

void main()
{
	// An sRGB swapchain encodes by itself; then hand it linear values.
	vec3 color = scene.extra.w > 0.5 ? inColor.rgb : srgb_to_linear(inColor.rgb);
	outColor = vec4(color, 1.0);
}
