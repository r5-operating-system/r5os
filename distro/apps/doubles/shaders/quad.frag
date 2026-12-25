// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Doubles: the look of each kind of quad (Scene.h, enum QuadKind), as a
// distance to a rounded rectangle. The output is premultiplied.

layout(binding = 0) uniform sampler2D atlas;

layout(location = 0) in vec2 vLocal;
layout(location = 1) flat in vec4 vColor;
layout(location = 2) flat in vec4 vShape;
layout(location = 3) flat in vec4 vUV;
layout(location = 4) flat in vec2 vHalf;
layout(location = 5) in vec2 vTexture;

layout(location = 0) out vec4 outColor;

float roundedBox(vec2 p, vec2 halfSize, float radius)
{
	vec2 q = abs(p) - halfSize + radius;
	return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

void main()
{
	int kind = int(vShape.y + 0.5);
	float radius = min(vShape.x, min(vHalf.x, vHalf.y));
	float d = roundedBox(vLocal, vHalf, radius);
	float inside = clamp(0.5 - d, 0.0, 1.0);
	vec3 rgb = vColor.rgb;
	float a;

	if (kind == KIND_GLASS) {
		// Light over the upper half, and a thin light edge just inside.
		float top = clamp(-vLocal.y / vHalf.y, 0.0, 1.0);
		rgb = mix(rgb, vec3(1.0), 0.22 * top * top);
		// One unit wide: vUV.x is the display scale, 0 at 1.
		float line = max(vUV.x, 1.0);
		float edge = clamp(0.5 + 0.5 * line - abs(d + 0.75 * line), 0.0, 1.0);
		rgb = mix(rgb, vec3(1.0), 0.35 * edge * vShape.w);
		a = vColor.a * inside;
	} else if (kind == KIND_SHADOW) {
		float blur = max(vShape.w, 0.5);
		a = vColor.a * (1.0 - smoothstep(-blur, blur, d));
	} else if (kind == KIND_RING) {
		float width = max(vShape.w, 0.5);
		float ring = clamp(width * 0.5 - abs(d - width * 0.5) + 0.5, 0.0, 1.0);
		float glow = d > width ? exp(-(d - width) / (width * 2.0)) * 0.6 : 0.0;
		a = vColor.a * max(ring, glow);
	} else if (kind == KIND_GLOW) {
		a = vColor.a * exp(-max(d, 0.0) / max(vShape.w, 1.0));
	} else if (kind == KIND_STREAK) {
		float along = vUV.y < 0.5 ? vLocal.x / vHalf.x : vLocal.y / vHalf.y;
		along = along * 0.5 + 0.5;
		float band = max(0.0, 1.0 - abs(along - vUV.x) / (vUV.z * 0.5));
		a = vColor.a * band * band * inside;
	} else if (kind == KIND_IMAGE) {
		// A picture of the atlas (straight alpha), cut at its own edge.
		vec4 texel = texture(atlas, vTexture);
		float box = clamp(0.5 - roundedBox(vLocal, vHalf, 0.0), 0.0, 1.0);
		rgb = texel.rgb;
		a = texel.a * vColor.a * box;
	} else {
		a = vColor.a * inside;
	}
	outColor = vec4(rgb * a, a);
}
