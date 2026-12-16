// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Doubles: one instanced quad per tile, light, pixel or picture
// (Scene.h, struct Quad). Six vertices, no vertex buffer of their own.

layout(location = 0) in vec4 inRect;
	// left, top, width, height in pixels
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec4 inShape;
	// corner radius, kind, turn in radians, param
layout(location = 3) in vec4 inUV;

layout(push_constant) uniform Push {
	vec2 viewport;
} push;

layout(location = 0) out vec2 vLocal;
	// pixels from the centre, before the turn
layout(location = 1) flat out vec4 vColor;
layout(location = 2) flat out vec4 vShape;
layout(location = 3) flat out vec4 vUV;
layout(location = 4) flat out vec2 vHalf;
layout(location = 5) out vec2 vTexture;

const vec2 kCorners[6] = vec2[6](vec2(0.0, 0.0), vec2(1.0, 0.0),
	vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(1.0, 1.0), vec2(0.0, 1.0));

void main()
{
	vec2 corner = kCorners[gl_VertexIndex];
	vec2 halfSize = max(inRect.zw * 0.5, vec2(0.5));
	int kind = int(inShape.y + 0.5);
	// Room around the rectangle for what is drawn outside it.
	float margin = 1.0;
	if (kind == KIND_SHADOW)
		margin = inShape.w * 2.0 + 1.0;
	else if (kind == KIND_RING)
		margin = inShape.w * 4.0 + 2.0;
	else if (kind == KIND_GLOW)
		margin = inShape.w * 4.0 + 2.0;
	vec2 local = (corner * 2.0 - 1.0) * (halfSize + margin);

	vTexture = mix(inUV.xy, inUV.zw, local / halfSize * 0.5 + 0.5);

	float c = cos(inShape.z);
	float s = sin(inShape.z);
	vec2 turned = vec2(c * local.x - s * local.y, s * local.x + c * local.y);
	vec2 position = inRect.xy + halfSize + turned;
	gl_Position = vec4(position / push.viewport * 2.0 - 1.0, 0.0, 1.0);

	vLocal = local;
	vColor = inColor;
	vShape = inShape;
	vUV = inUV;
	vHalf = halfSize;
}
