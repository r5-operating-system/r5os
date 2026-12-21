/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Drawing on Haiku's floor axes in Icon-O-Matic. The numbers are those of
 * scripts/floor_icon.py, which writes R5's icons: the floor axes U and V,
 * the outline 2 units outside each part, the shadow's reach and rise.
 */


#include "FloorTools.h"

#include <math.h>
#include <new>

#include <Catalog.h>
#include <List.h>
#include <Locale.h>

#include "AddPathsCommand.h"
#include "AddShapesCommand.h"
#include "AddStylesCommand.h"
#include "CompoundCommand.h"
#include "Container.h"
#include "ContourTransformer.h"
#include "GradientTransformable.h"
#include "Icon.h"
#include "PathSourceShape.h"
#include "SetGradientCommand.h"
#include "Style.h"
#include "VectorPath.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Icon-O-Matic-FloorTools"


using std::nothrow;


// One unit along U is drawn up and to the left, one along V up and to the
// right (Haiku's floor, the BeOS three-quarter view).
static const BPoint kAxisU(-2.0 / sqrt(5.0), -1.0 / sqrt(5.0));
static const BPoint kAxisV(1.0 / sqrt(2.0), -1.0 / sqrt(2.0));

static const float kOutline = 2.0;			// units outside each part
static const float kShadowReach = 0.3;		// right shift per unit of height
static const float kShadowRise = 0.14;		// the floor's perspective
static const uint8 kShadowAlpha = 104;
static const float kBezierCircle = 0.5523;	// a quarter circle as a curve
static const float kSnapDegrees = 8.0;


namespace {


struct Floor {
	BPoint front;

	BPoint P(float u, float v, float h) const
	{
		return BPoint(front.x + u * kAxisU.x + v * kAxisV.x,
			front.y + u * kAxisU.y + v * kAxisV.y - h);
	}
};


BPoint
scaled(BPoint point, float factor)
{
	return BPoint(point.x * factor, point.y * factor);
}


uint8
mix(uint8 from, uint8 to, float amount)
{
	return (uint8)(from + (to - from) * amount + 0.5);
}


rgb_color
lighter(rgb_color c, float amount)
{
	return make_color(mix(c.red, 255, amount), mix(c.green, 255, amount),
		mix(c.blue, 255, amount), 255);
}


rgb_color
darker(rgb_color c, float amount)
{
	return make_color(mix(c.red, 0, amount), mix(c.green, 0, amount),
		mix(c.blue, 0, amount), 255);
}


// A linear gradient from `first` to `last` over `bounds`, top to bottom or
// left to right. A gradient runs along x from -64 to 64 in its own space.
Gradient*
light_gradient(BRect bounds, rgb_color first, rgb_color last, bool vertical)
{
	Gradient* gradient = new(nothrow) Gradient(true);
	if (gradient == NULL)
		return NULL;
	gradient->AddColor(first, 0.0);
	gradient->AddColor(last, 1.0);
	gradient->SetType(GRADIENT_LINEAR);

	BPoint center((bounds.left + bounds.right) / 2,
		(bounds.top + bounds.bottom) / 2);
	double matrix[6];
	if (vertical) {
		double step = bounds.Height() / 128.0;
		matrix[0] = 0.0; matrix[1] = step; matrix[2] = -step; matrix[3] = 0.0;
	} else {
		double step = bounds.Width() / 128.0;
		matrix[0] = step; matrix[1] = 0.0; matrix[2] = 0.0; matrix[3] = step;
	}
	matrix[4] = center.x;
	matrix[5] = center.y;
	gradient->LoadFrom(matrix);
	return gradient;
}


Gradient*
face_gradient(BRect bounds, rgb_color base, uint32 face)
{
	switch (face) {
		case FLOOR_LIGHT_TOP:
			return light_gradient(bounds, lighter(base, 0.45),
				lighter(base, 0.1), false);
		case FLOOR_LIGHT_RIGHT:
			return light_gradient(bounds, darker(base, 0.25),
				darker(base, 0.45), true);
		case FLOOR_LIGHT_FRONT:
		default:
			return light_gradient(bounds, lighter(base, 0.25), base, true);
	}
}


Style*
face_style(BRect bounds, rgb_color base, uint32 face, const char* name)
{
	Style* style = new(nothrow) Style(base);
	if (style == NULL)
		return NULL;
	Gradient* gradient = face_gradient(bounds, base, face);
	if (gradient != NULL) {
		style->SetGradient(gradient);
		delete gradient;
	}
	style->SetName(name);
	return style;
}


VectorPath*
polygon(const BPoint* points, int32 count, const char* name)
{
	VectorPath* path = new(nothrow) VectorPath();
	if (path == NULL)
		return NULL;
	for (int32 i = 0; i < count; i++)
		path->AddPoint(points[i]);
	path->SetClosed(true);
	path->SetName(name);
	return path;
}


// The pieces of one new object: its styles, paths and shapes, added in one
// command so that one Undo takes them away.
struct Pieces {
	BList styles;
	BList paths;
	BList shapes;

	~Pieces()
	{
		// only what was not handed to a command
		for (int32 i = 0; Shape* s = (Shape*)shapes.ItemAt(i); i++)
			s->ReleaseReference();
		for (int32 i = 0; VectorPath* p = (VectorPath*)paths.ItemAt(i); i++)
			p->ReleaseReference();
		for (int32 i = 0; Style* s = (Style*)styles.ItemAt(i); i++)
			s->ReleaseReference();
	}

	bool AddShape(Style* style, VectorPath* path, const char* name)
	{
		if (style == NULL || path == NULL)
			return false;
		PathSourceShape* shape = new(nothrow) PathSourceShape(style);
		if (shape == NULL)
			return false;
		shape->Paths()->AddItem(path);
		shape->SetName(name);
		return shapes.AddItem(shape);
	}

	Command* Make(Icon* icon, int32 shapeIndex, const char* name)
	{
		// Each add command takes over the reference of what it adds.
		::Command** list = new(nothrow) ::Command*[3];
		if (list == NULL)
			return NULL;
		int32 count = 0;
		bool ok = true;
		if (!styles.IsEmpty()) {
			list[count] = new(nothrow) AddStylesCommand(icon->Styles(),
				(Style**)styles.Items(), styles.CountItems(),
				icon->Styles()->CountItems());
			ok = list[count] != NULL;
			if (ok) {
				styles.MakeEmpty();
				count++;
			}
		}
		if (ok && !paths.IsEmpty()) {
			list[count] = new(nothrow) AddPathsCommand(icon->Paths(),
				(VectorPath**)paths.Items(), paths.CountItems(), true,
				icon->Paths()->CountItems());
			ok = list[count] != NULL;
			if (ok) {
				paths.MakeEmpty();
				count++;
			}
		}
		if (ok) {
			list[count] = new(nothrow) AddShapesCommand(icon->Shapes(),
				(Shape**)shapes.Items(), shapes.CountItems(), shapeIndex);
			ok = list[count] != NULL;
			if (ok) {
				shapes.MakeEmpty();
				count++;
			}
		}
		CompoundCommand* command = ok
			? new(nothrow) CompoundCommand(list, count, name, -1) : NULL;
		if (command == NULL) {
			for (int32 i = 0; i < count; i++)
				delete list[i];
			delete[] list;
		}
		return command;
	}
};


// Every path drawn by a shape of the icon, each once.
void
all_paths(Icon* icon, BList& paths)
{
	for (int32 i = 0; i < icon->Shapes()->CountItems(); i++) {
		PathSourceShape* shape
			= dynamic_cast<PathSourceShape*>(icon->Shapes()->ItemAtFast(i));
		if (shape == NULL)
			continue;
		for (int32 j = 0; j < shape->Paths()->CountItems(); j++) {
			VectorPath* path = shape->Paths()->ItemAtFast(j);
			if (!paths.HasItem(path))
				paths.AddItem(path);
		}
	}
}


BRect
paths_bounds(const BList& paths)
{
	BRect bounds;
	for (int32 i = 0; VectorPath* p = (VectorPath*)paths.ItemAt(i); i++)
		bounds = bounds.IsValid() ? bounds | p->Bounds() : p->Bounds();
	return bounds;
}


// The black line round a path: kOutline units out, with round corners, so
// that a sharp corner of one face does not poke out past the outline of the
// whole object.
bool
add_contour(PathSourceShape* shape)
{
	ContourTransformer* contour
		= new(nothrow) ContourTransformer(shape->VertexSource());
	if (contour == NULL)
		return false;
	// agg's contour moves the edge out by half its width
	contour->width(kOutline * 2);
	contour->line_join(agg::round_join);
	contour->inner_join(agg::inner_round);
	return shape->Transformers()->AddItem(contour);
}


// Twice the signed area of a path's polygon of points.
double
signed_area(const VectorPath* path)
{
	double area = 0;
	int32 count = path->CountPoints();
	BPoint a;
	BPoint b;
	for (int32 i = 0; i < count; i++) {
		if (!path->GetPointAt(i, a) || !path->GetPointAt((i + 1) % count, b))
			return 0;
		area += a.x * b.y - b.x * a.y;
	}
	return area;
}


Style*
new_flat_style(Pieces& pieces, rgb_color colour, const char* name)
{
	Style* style = new(nothrow) Style(colour);
	if (style == NULL)
		return NULL;
	if (!pieces.styles.AddItem(style)) {
		style->ReleaseReference();
		return NULL;
	}
	style->SetName(name);
	return style;
}


}	// namespace


Command*
floor_add_box_command(Icon* icon, rgb_color base)
{
	if (icon == NULL)
		return NULL;

	const float W = 20, L = 20, H = 18;
	Floor fl = { BPoint(34, 54) };
	BPoint front[4] = { fl.P(0, 0, 0), fl.P(W, 0, 0), fl.P(W, 0, H),
		fl.P(0, 0, H) };
	BPoint right[4] = { fl.P(0, 0, 0), fl.P(0, L, 0), fl.P(0, L, H),
		fl.P(0, 0, H) };
	BPoint top[4] = { fl.P(0, 0, H), fl.P(W, 0, H), fl.P(W, L, H),
		fl.P(0, L, H) };

	Pieces pieces;
	const BPoint* faces[3] = { front, right, top };
	const uint32 light[3] = { FLOOR_LIGHT_FRONT, FLOOR_LIGHT_RIGHT,
		FLOOR_LIGHT_TOP };
	const char* names[3] = { B_TRANSLATE("Box front"),
		B_TRANSLATE("Box right"), B_TRANSLATE("Box top") };
	for (int32 i = 0; i < 3; i++) {
		VectorPath* path = polygon(faces[i], 4, names[i]);
		if (path == NULL || !pieces.paths.AddItem(path)) {
			delete path;
			return NULL;
		}
		Style* style = face_style(path->Bounds(), base, light[i], names[i]);
		if (style == NULL || !pieces.styles.AddItem(style)) {
			if (style != NULL)
				style->ReleaseReference();
			return NULL;
		}
		if (!pieces.AddShape(style, path, names[i]))
			return NULL;
	}
	return pieces.Make(icon, icon->Shapes()->CountItems(),
		B_TRANSLATE("Add box"));
}


Command*
floor_add_cylinder_command(Icon* icon, rgb_color base)
{
	if (icon == NULL)
		return NULL;

	const float R = 11, H = 20;
	Floor fl = { BPoint(32, 56) };

	// A circle on the floor becomes an ellipse; four points 90 degrees
	// apart with their tangents draw it exactly as curves. The first is
	// the ellipse's rightmost point, so the side ends there and opposite.
	float t0 = atan2f(kAxisV.x, kAxisU.x);
	struct Arc {
		BPoint point;
		BPoint tangent;
	};
	Arc ring[2][4];
	for (int32 level = 0; level < 2; level++) {
		for (int32 i = 0; i < 4; i++) {
			float t = t0 + i * M_PI / 2;
			float u = R + R * cosf(t), v = R + R * sinf(t);
			ring[level][i].point = fl.P(u, v, level * H);
			float du = -R * sinf(t), dv = R * cosf(t);
			ring[level][i].tangent = BPoint(
				kBezierCircle * (du * kAxisU.x + dv * kAxisV.x),
				kBezierCircle * (du * kAxisU.y + dv * kAxisV.y));
		}
	}
	// the lower of the two middle points is on the visible side
	int32 mid = ring[0][1].point.y > ring[0][3].point.y ? 1 : 3;
	float s = mid == 1 ? 1 : -1;

	VectorPath* side = new(nothrow) VectorPath();
	VectorPath* top = new(nothrow) VectorPath();
	if (side == NULL || top == NULL) {
		delete side;
		delete top;
		return NULL;
	}
	const Arc* b = ring[0];
	const Arc* u = ring[1];
	side->AddPoint(b[0].point, b[0].point, b[0].point + scaled(b[0].tangent, s),
		false);
	side->AddPoint(b[mid].point, b[mid].point - scaled(b[mid].tangent, s),
		b[mid].point + scaled(b[mid].tangent, s), true);
	side->AddPoint(b[2].point, b[2].point - scaled(b[2].tangent, s), b[2].point,
		false);
	side->AddPoint(u[2].point, u[2].point, u[2].point - scaled(u[2].tangent, s),
		false);
	side->AddPoint(u[mid].point, u[mid].point + scaled(u[mid].tangent, s),
		u[mid].point - scaled(u[mid].tangent, s), true);
	side->AddPoint(u[0].point, u[0].point + scaled(u[0].tangent, s), u[0].point,
		false);
	side->SetClosed(true);
	for (int32 i = 0; i < 4; i++) {
		top->AddPoint(u[i].point, u[i].point - u[i].tangent,
			u[i].point + u[i].tangent, true);
	}
	top->SetClosed(true);

	const char* sideName = B_TRANSLATE("Cylinder side");
	const char* topName = B_TRANSLATE("Cylinder top");
	side->SetName(sideName);
	top->SetName(topName);

	Pieces pieces;
	if (!pieces.paths.AddItem(side)) {
		delete side;
		delete top;
		return NULL;
	}
	if (!pieces.paths.AddItem(top)) {
		delete top;
		return NULL;
	}

	// the side: light at the left, dark at the right
	Style* sideStyle = new(nothrow) Style(base);
	if (sideStyle == NULL || !pieces.styles.AddItem(sideStyle)) {
		if (sideStyle != NULL)
			sideStyle->ReleaseReference();
		return NULL;
	}
	Gradient* gradient = light_gradient(side->Bounds(), lighter(base, 0.2),
		darker(base, 0.35), false);
	if (gradient != NULL) {
		sideStyle->SetGradient(gradient);
		delete gradient;
	}
	sideStyle->SetName(sideName);

	Style* topStyle = face_style(top->Bounds(), base, FLOOR_LIGHT_TOP,
		topName);
	if (topStyle == NULL || !pieces.styles.AddItem(topStyle)) {
		if (topStyle != NULL)
			topStyle->ReleaseReference();
		return NULL;
	}

	if (!pieces.AddShape(sideStyle, side, sideName)
		|| !pieces.AddShape(topStyle, top, topName)) {
		return NULL;
	}
	return pieces.Make(icon, icon->Shapes()->CountItems(),
		B_TRANSLATE("Add cylinder"));
}


Command*
floor_add_outline_command(Icon* icon)
{
	if (icon == NULL)
		return NULL;
	BList paths;
	all_paths(icon, paths);
	if (paths.IsEmpty())
		return NULL;

	// One black shape per path, each with its own contour: overlapping
	// black shapes make the outline of the whole, whichever way each path
	// runs, and each follows later edits of its path.
	const char* name = B_TRANSLATE("Outline");
	Pieces pieces;
	Style* style = new_flat_style(pieces, make_color(0, 0, 0, 255), name);
	if (style == NULL)
		return NULL;
	for (int32 i = 0; VectorPath* p = (VectorPath*)paths.ItemAt(i); i++) {
		if (!pieces.AddShape(style, p, name))
			return NULL;
		PathSourceShape* shape = (PathSourceShape*)pieces.shapes.LastItem();
		if (!add_contour(shape))
			return NULL;
	}

	// under everything, but over a shadow that is already there
	int32 index = 0;
	PathSourceShape* first
		= dynamic_cast<PathSourceShape*>(icon->Shapes()->ItemAt(0));
	if (first != NULL && first->Style() != NULL
		&& first->Style()->Gradient() == NULL) {
		rgb_color colour = first->Style()->Color();
		if (colour.red == 0 && colour.green == 0 && colour.blue == 0
			&& colour.alpha == kShadowAlpha) {
			index = 1;
		}
	}
	return pieces.Make(icon, index, B_TRANSLATE("Add outline"));
}


Command*
floor_add_shadow_command(Icon* icon)
{
	if (icon == NULL)
		return NULL;
	BList paths;
	all_paths(icon, paths);
	if (paths.IsEmpty())
		return NULL;

	// One translucent shape, so overlaps do not darken. Its paths are
	// copies that all run the same way, so the non-zero fill makes their
	// union with no holes; Add shadow again after the parts change.
	const char* name = B_TRANSLATE("Shadow");
	Pieces pieces;
	Style* style = new_flat_style(pieces, make_color(0, 0, 0, kShadowAlpha),
		name);
	if (style == NULL)
		return NULL;
	PathSourceShape* shape = new(nothrow) PathSourceShape(style);
	if (shape == NULL)
		return NULL;
	if (!pieces.shapes.AddItem(shape)) {
		shape->ReleaseReference();
		return NULL;
	}
	shape->SetName(name);
	for (int32 i = 0; VectorPath* p = (VectorPath*)paths.ItemAt(i); i++) {
		VectorPath* copy = new(nothrow) VectorPath(*p);
		if (copy == NULL)
			return NULL;
		if (!pieces.paths.AddItem(copy)) {
			copy->ReleaseReference();
			return NULL;
		}
		if (signed_area(copy) < 0)
			copy->Reverse();
		copy->SetName(name);
		shape->Paths()->AddItem(copy);
	}
	if (!add_contour(shape))
		return NULL;

	// Each point's height is taken over the lowest point of the icon; the
	// shadow of a point at height h falls kShadowReach h to the right and
	// kShadowRise h above that floor line:
	//   x' = x + kShadowReach (b - y),  y' = b - kShadowRise (b - y)
	double b = paths_bounds(paths).bottom + kOutline;
	double matrix[6] = { 1.0, 0.0, -kShadowReach, kShadowRise,
		kShadowReach * b, (1.0 - kShadowRise) * b };
	shape->LoadFrom(matrix);

	return pieces.Make(icon, 0, B_TRANSLATE("Add shadow"));
}


Command*
floor_light_command(Icon* icon, Style* style, uint32 face)
{
	if (icon == NULL || style == NULL)
		return NULL;

	// the light covers the paths of every shape that has this style
	BList paths;
	for (int32 i = 0; i < icon->Shapes()->CountItems(); i++) {
		PathSourceShape* shape
			= dynamic_cast<PathSourceShape*>(icon->Shapes()->ItemAtFast(i));
		if (shape == NULL || shape->Style() != style)
			continue;
		for (int32 j = 0; j < shape->Paths()->CountItems(); j++)
			paths.AddItem(shape->Paths()->ItemAtFast(j));
	}
	BRect bounds = paths_bounds(paths);
	if (!bounds.IsValid())
		bounds.Set(0, 0, 64, 64);

	rgb_color base = style->Color();
	if (style->Gradient() != NULL) {
		BGradient::ColorStop* stop = style->Gradient()->ColorAt(0);
		if (stop != NULL)
			base = stop->color;
	}

	Gradient* gradient = face_gradient(bounds, base, face);
	if (gradient == NULL)
		return NULL;
	SetGradientCommand* command = new(nothrow) SetGradientCommand(style,
		gradient);
	delete gradient;
	return command;
}


BPoint
floor_constrain(BPoint from, BPoint to)
{
	// one step along each axis, from one grid point to the next
	static const BPoint kSteps[4] = { BPoint(1, 0.5), BPoint(1, -1),
		BPoint(0, 1), BPoint(1, 0) };

	BPoint delta = to - from;
	float length = sqrtf(delta.x * delta.x + delta.y * delta.y);
	if (length < 0.5)
		return to;

	int32 best = -1;
	float bestSine = sinf(kSnapDegrees * M_PI / 180);
	for (int32 i = 0; i < 4; i++) {
		BPoint step = kSteps[i];
		float stepLength = sqrtf(step.x * step.x + step.y * step.y);
		float sine = fabsf(delta.x * step.y - delta.y * step.x)
			/ (length * stepLength);
		if (sine < bestSine) {
			bestSine = sine;
			best = i;
		}
	}
	if (best < 0)
		return to;

	BPoint step = kSteps[best];
	float steps = roundf((delta.x * step.x + delta.y * step.y)
		/ (step.x * step.x + step.y * step.y));
	return BPoint(from.x + steps * step.x, from.y + steps * step.y);
}


static bool
clip_line(BPoint& a, BPoint& b)
{
	// Liang-Barsky against the canvas, 0 to 64
	float t0 = 0, t1 = 1;
	float dx = b.x - a.x, dy = b.y - a.y;
	float p[4] = { -dx, dx, -dy, dy };
	float q[4] = { a.x, 64 - a.x, a.y, 64 - a.y };
	for (int32 i = 0; i < 4; i++) {
		if (p[i] == 0) {
			if (q[i] < 0)
				return false;
			continue;
		}
		float t = q[i] / p[i];
		if (p[i] < 0)
			t0 = t > t0 ? t : t0;
		else
			t1 = t < t1 ? t : t1;
	}
	if (t0 >= t1)
		return false;
	BPoint start(a.x + t0 * dx, a.y + t0 * dy);
	b = BPoint(a.x + t1 * dx, a.y + t1 * dy);
	a = start;
	return true;
}


void
floor_grid_lines(float step, BPoint* starts, BPoint* ends, int32* count,
	int32 maxCount)
{
	*count = 0;
	if (step <= 0)
		return;
	for (int32 family = 0; family < 3; family++) {
		// U lines: y = x / 2 + c; V lines: x + y = c; verticals: x = c
		float first = family == 0 ? -32 : 0;
		float last = family == 1 ? 128 : 64;
		for (float c = first; c <= last && *count < maxCount; c += step) {
			BPoint a, b;
			if (family == 0) {
				a = BPoint(0, c);
				b = BPoint(64, c + 32);
			} else if (family == 1) {
				a = BPoint(0, c);
				b = BPoint(c, 0);
				if (c == 0)
					continue;
			} else {
				a = BPoint(c, 0);
				b = BPoint(c, 64);
				if (c == 0 || c == 64)
					continue;
			}
			if (!clip_line(a, b))
				continue;
			starts[*count] = a;
			ends[*count] = b;
			(*count)++;
		}
	}
}
