// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// A rectangle that fills the viewport. "place" goes from 0 to 1.

layout(location = 0) out vec2 place;

void main()
{
	place = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
	gl_Position = vec4(place * 2.0 - 1.0, 0.0, 1.0);
}
