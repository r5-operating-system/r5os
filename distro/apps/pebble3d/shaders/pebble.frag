// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Glass in the colours of the flat pebble, with a glossy coat on top
// (docs/design/PEBBLE-3D.md, "Drawing"). The sun as a GGX light for the
// glass and for the coat, and a small studio that the coat reflects. The
// GGX terms are the standard ones (Walter et al. 2007; the height-correlated
// Smith term as in the Khronos glTF PBR reference). The image-based light
// and the transmission of the design come in a later step; here a little
// of the dark room behind is mixed in for the "a little see-through" look.

layout(location = 0) in vec3 inWorld;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec3 inColor;

layout(location = 0) out vec4 outColor;

const float kSun = 2.2;
const float kRoughness = 0.18;
const float kCoatRoughness = 0.06;
const float kSpecular = 0.6;
const float kTransmission = 0.18;

float ggx(float NdotH, float a)
{
	float a2 = a * a;
	float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
	return a2 / (PI * d * d);
}

float smith(float NdotV, float NdotL, float a)
{
	float a2 = a * a;
	float v = NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2);
	float l = NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
	return 0.5 / max(v + l, 1e-5);
}

float schlick(float f0, float cosine)
{
	return f0 + (1.0 - f0) * pow(1.0 - cosine, 5.0);
}

// What the glossy coat reflects: a dim room, a large soft light at the upper
// left front (where the sun is), a strip above and a fill at the right.
vec3 studio(vec3 d)
{
	float up = clamp(d.y * 0.5 + 0.5, 0.0, 1.0);
	vec3 room = mix(vec3(0.06, 0.065, 0.08), vec3(0.28, 0.29, 0.31), up);
	float key = smoothstep(0.86, 0.95, dot(d, normalize(scene.light.xyz)));
	float top = smoothstep(0.90, 0.97, d.y);
	float fill = smoothstep(0.82, 0.93, dot(d, normalize(vec3(0.8, 0.15, 0.55))));
	return room + key * vec3(5.0) + top * vec3(2.5) + fill * vec3(1.4, 1.5, 1.6);
}

// The same room as light falling on a rough surface.
vec3 ambient(vec3 n)
{
	float up = n.y * 0.5 + 0.5;
	return mix(vec3(0.10, 0.105, 0.12), vec3(0.40, 0.41, 0.43), up)
		+ 0.25 * max(dot(n, normalize(vec3(0.8, 0.15, 0.55))), 0.0);
}

void main()
{
	vec3 N = normalize(inNormal);
	vec3 V = normalize(scene.camera.xyz - inWorld);
	if (dot(N, V) < 0.0)
		N = -N;
	vec3 L = normalize(scene.light.xyz);
	vec3 H = normalize(L + V);
	float NdotL = max(dot(N, L), 0.0);
	float NdotV = max(dot(N, V), 1e-4);
	float NdotH = max(dot(N, H), 0.0);
	float VdotH = max(dot(V, H), 0.0);
	vec3 albedo = inColor;

	vec3 diffuse = albedo * (ambient(N) * 0.9 + NdotL * kSun / PI);
	vec3 behind = albedo * srgb_to_linear(vec3(11.0, 15.0, 23.0) / 255.0) * 2.0;
	vec3 body = mix(diffuse, behind, kTransmission);

	float a = kRoughness * kRoughness;
	float base = ggx(NdotH, a) * smith(NdotV, NdotL, a) * schlick(0.04, VdotH)
		* kSpecular;
	float c = kCoatRoughness * kCoatRoughness;
	float coatFresnel = schlick(0.04, VdotH);
	float coat = ggx(NdotH, c) * smith(NdotV, NdotL, c) * coatFresnel;
	vec3 sunlight = vec3((base + coat) * NdotL * kSun);

	vec3 R = reflect(-V, N);
	float viewFresnel = schlick(0.04, NdotV);
	vec3 reflection = studio(R) * viewFresnel;

	// The coat lets through what it does not reflect.
	vec3 radiance = body * (1.0 - viewFresnel) + sunlight + reflection;
	outColor = finish(radiance);
}
