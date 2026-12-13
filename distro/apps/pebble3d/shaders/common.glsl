// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// WavePebble 3D: what every shader shares. make-shaders.sh puts this file
// in front of each shader before glslangValidator compiles it.

layout(push_constant) uniform Scene {
	mat4 viewProj;
	vec4 camera;	// xyz: the eye
	vec4 light;		// xyz: towards the sun, from the front and the upper left
	vec4 extra;		// x, y: picture size in pixels; z: the back wall's z;
					// w: 1 when the shader writes sRGB itself (UNORM swapchain)
} scene;

const float PI = 3.14159265;

vec3 srgb_to_linear(vec3 c)
{
	return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}

vec3 linear_to_srgb(vec3 c)
{
	c = max(c, vec3(0.0));
	return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}

// Khronos PBR Neutral, the tone mapping the mockup uses (three.js
// NeutralToneMapping): it keeps the brand colours as they are.
vec3 neutral_tone(vec3 color)
{
	const float startCompression = 0.8 - 0.04;
	const float desaturation = 0.15;
	float x = min(color.r, min(color.g, color.b));
	float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
	color -= offset;
	float peak = max(color.r, max(color.g, color.b));
	if (peak < startCompression)
		return color;
	const float d = 1.0 - startCompression;
	float newPeak = 1.0 - d * d / (peak + d - startCompression);
	color *= newPeak / peak;
	float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
	return mix(color, vec3(newPeak), g);
}

// From light in the scene to the value written into the picture.
vec4 finish(vec3 radiance)
{
	vec3 color = neutral_tone(radiance);
	if (scene.extra.w > 0.5)
		color = linear_to_srgb(color);
	return vec4(color, 1.0);
}
