// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Stand-in for scripts/test-pdf-shapes.sh. PDFWriter with the members
// that the shape code uses, and a PDF that writes its path down.
#pragma once
#include "InterfaceDefs.h"
#include "PDFSystem.h"
#include "Report.h"
#include "SubPath.h"

#include <string>
#include <vector>


// A BShape with only the parts the test draws.
struct BShape {
	struct Op {
		char	kind;		// m, l, c, h
		BPoint	points[3];
	};
	std::vector<Op> ops;

	void MoveTo(BPoint p) { ops.push_back({'m', {p}}); }
	void LineTo(BPoint p) { ops.push_back({'l', {p}}); }
	void BezierTo(BPoint a, BPoint b, BPoint c)
		{ ops.push_back({'c', {a, b, c}}); }
	void Close() { ops.push_back({'h', {}}); }
};


class BShapeIterator {
public:
	virtual ~BShapeIterator() {}
	virtual status_t IterateMoveTo(BPoint*) { return B_OK; }
	virtual status_t IterateLineTo(int32, BPoint*) { return B_OK; }
	virtual status_t IterateBezierTo(int32, BPoint*) { return B_OK; }
	virtual status_t IterateClose() { return B_OK; }

	status_t Iterate(BShape* shape)
	{
		for (BShape::Op& op : shape->ops) {
			if (op.kind == 'm')
				IterateMoveTo(op.points);
			else if (op.kind == 'l')
				IterateLineTo(1, op.points);
			else if (op.kind == 'c')
				IterateBezierTo(1, op.points);
			else
				IterateClose();
		}
		return B_OK;
	}
};


struct PDF {
	std::string page;

	void Add(const char* op, std::initializer_list<float> values)
	{
		char text[32];
		for (float value : values) {
			snprintf(text, sizeof(text), "%.2f ", value);
			page += text;
		}
		page += op;
		page += "\n";
	}
};

inline void PDF_moveto(PDF* p, float x, float y) { p->Add("m", {x, y}); }
inline void PDF_lineto(PDF* p, float x, float y) { p->Add("l", {x, y}); }
inline void PDF_curveto(PDF* p, float a, float b, float c, float d, float e,
	float f) { p->Add("c", {a, b, c, d, e, f}); }
inline void PDF_closepath(PDF* p) { p->Add("h", {}); }
inline void PDF_fill(PDF* p) { p->Add("f", {}); }
inline void PDF_stroke(PDF* p) { p->Add("S", {}); }


struct BFont {
	float shear = 90;
	float rotation = 0;
	void SetShear(float value) { shear = value; }
	void SetRotation(float value) { rotation = value; }
};


class PDFWriter {
public:
	struct State {
		State*		prev = NULL;
		BFont		beFont;
		PDFSystem	pdfSystem;
		float		penX = 0;
		float		penY = 0;

		State() {}
		State(State* from) { *this = *from; prev = from; }
	};

	PDFWriter(float height)
	{
		fState = new State;
		fState->pdfSystem.SetHeight(height);
		PushInternalState();
	}
	~PDFWriter()
	{
		while (PopInternalState())
			;
		delete fState;
	}
	PDFWriter(const PDFWriter&) = delete;
	PDFWriter& operator=(const PDFWriter&) = delete;

	void	PushInternalState();
	bool	PopInternalState();
	void	SetOrigin(BPoint pt);
	void	SetPenLocation(BPoint pt);
	void	SetScale(float scale);
	void	SetFontShear(float shear);
	void	SetFontRotate(float rotation);
	void	StrokeOrClip();
	void	FillOrClip();
	void	StrokeShape(BShape* shape);
	void	FillShape(BShape* shape);
	void	DrawShapeAtPen(BShape* shape, bool stroke);

	void	SetColor() {}
	void	BeginTransparency() {}
	void	EndTransparency() {}
	bool	MakesPDF() { return true; }
	bool	IsDrawing() const { return !clipping; }
	bool	IsClipping() const { return clipping; }
	float	PenSize() const { return 1; }
	cap_mode	LineCapMode() const { return B_BUTT_CAP; }
	join_mode	LineJoinMode() const { return B_MITER_JOIN; }
	float	LineMiterLimit() const { return 10; }
	PDFSystem*	pdfSystem() { return &fState->pdfSystem; }
	float	tx(float x) { return fState->pdfSystem.tx(x); }
	float	ty(float y) { return fState->pdfSystem.ty(y); }
	float	scale(float f) { return fState->pdfSystem.scale(f); }

	PDF		pdf;
	PDF*	fPdf = &pdf;
	FILE*	fLog = NULL;
	int		fPage = 1;
	int		fStateDepth = 0;
	State*	fState;
	bool	clipping = false;
};
