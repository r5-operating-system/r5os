// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// A picture of a video. The colors come from the matrix that the decoder gave
// with it (DecodedPicture.cpp of the FFmpeg add-on), so there is no rule for
// colors here.

layout(location = 0) in vec2 place;
layout(location = 0) out vec4 color;

layout(set = 0, binding = 0) uniform sampler2D planes[3];

#ifdef WITH_TABLE
// An HDR film: the matrix gives the place of the color in this table.
layout(set = 0, binding = 2) uniform sampler3D table;
layout(constant_id = 0) const float tableScale = 1.0;
#endif

layout(push_constant) uniform Constants {
	vec4 red;
	vec4 green;
	vec4 blue;
	vec4 source;		// left, top, width, height in samples of plane 0
	vec4 chroma;		// step and offset of the other planes
	vec2 footprint;		// samples of plane 0 for one pixel of the screen
	int planeCount;
	int smoothly;
} c;

// "at" is in samples of plane 0; the middle of the first one is 0.5.
vec3 sample_picture(vec2 at)
{
	at = clamp(at, c.source.xy + 0.5, c.source.xy + c.source.zw - 0.5);
	if (c.smoothly == 0)
		at = floor(at) + 0.5;
	vec4 first = textureLod(planes[0], at / vec2(textureSize(planes[0], 0)),
		0.0);
	if (c.planeCount == 1)
		return first.rgb;

	vec2 other = (at - 0.5 - c.chroma.zw) / c.chroma.xy + 0.5;
	vec2 low = floor(c.source.xy / c.chroma.xy) + 0.5;
	vec2 high = ceil((c.source.xy + c.source.zw) / c.chroma.xy) - 0.5;
	other = clamp(other, low, high) / vec2(textureSize(planes[1], 0));
	vec2 colors = textureLod(planes[1], other, 0.0).rg;
	if (c.planeCount == 3)
		colors.y = textureLod(planes[2], other, 0.0).r;
	return vec3(first.r, colors);
}

void main()
{
	vec2 at = c.source.xy + place * c.source.zw;
	// A smaller picture: the mean of what is under the pixel. One look gives
	// two samples in each direction.
	ivec2 looks = ivec2(1);
	if (c.smoothly != 0)
		looks = clamp(ivec2(ceil(c.footprint / 2.0 - 0.01)), 1, 8);
	vec3 sum = vec3(0.0);
	for (int y = 0; y < looks.y; y++) {
		for (int x = 0; x < looks.x; x++) {
			vec2 step = (vec2(x, y) + 0.5) / vec2(looks) - 0.5;
			sum += sample_picture(at + (looks.x * looks.y > 1
				? step * c.footprint : vec2(0.0)));
		}
	}
	vec4 numbers = vec4(sum / float(looks.x * looks.y), 1.0);
	color = vec4(dot(c.red, numbers), dot(c.green, numbers),
		dot(c.blue, numbers), 1.0);
#ifdef WITH_TABLE
	const vec3 size = vec3(textureSize(table, 0));
	color.rgb = textureLod(table, (color.rgb * (size - 1.0) + 0.5) / size,
		0.0).bgr * tableScale;
#endif
}
