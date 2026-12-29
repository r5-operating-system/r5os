/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "Painter.h"

#include "SystemLibrary.h"

#include <wincodec.h>

#include <math.h>
#include <wchar.h>


static ID2D1Factory* sFactory = NULL;
static IDWriteFactory* sWriteFactory = NULL;
static IWICImagingFactory* sImaging = NULL;

// Windows' own UI font; R5's Noto Sans is not on Windows.
static const wchar_t* kFontFamily = L"Segoe UI";


static D2D1_COLOR_F
color_of(uint32_t rgb, float alpha = 1)
{
	return D2D1::ColorF(((rgb >> 16) & 0xff) / 255.0f,
		((rgb >> 8) & 0xff) / 255.0f, (rgb & 0xff) / 255.0f, alpha);
}


bool
Painter::Init()
{
	if (sFactory != NULL)
		return true;
	// Not linked: loaded from System32 only. d2d1.h has more functions of
	// this name, so its type is written out.
	typedef HRESULT (WINAPI *CreateFactory)(D2D1_FACTORY_TYPE, REFIID,
		const D2D1_FACTORY_OPTIONS*, void**);
	CreateFactory createFactory = (CreateFactory)r5_system_call(L"d2d1.dll",
		"D2D1CreateFactory");
	if (FAILED(createFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
			__uuidof(ID2D1Factory), NULL, (void**)&sFactory)))
		return false;
	if (FAILED(R5_SYSTEM_CALL("dwrite.dll", DWriteCreateFactory)(
			DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
			reinterpret_cast<IUnknown**>(&sWriteFactory))))
		return false;
	if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, NULL,
			CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sImaging))))
		return false;
	return true;
}


void
Painter::Shutdown()
{
	if (sImaging != NULL)
		sImaging->Release();
	if (sWriteFactory != NULL)
		sWriteFactory->Release();
	if (sFactory != NULL)
		sFactory->Release();
	sImaging = NULL;
	sWriteFactory = NULL;
	sFactory = NULL;
}


Painter::Painter(HDC dc, const RECT& rect, float scale)
	:
	fTarget(NULL),
	fBrush(NULL),
	fScale(scale)
{
	if (sFactory == NULL)
		return;
	D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
		D2D1_RENDER_TARGET_TYPE_DEFAULT,
		D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
			D2D1_ALPHA_MODE_PREMULTIPLIED),
		96 * scale, 96 * scale);
	if (FAILED(sFactory->CreateDCRenderTarget(&properties, &fTarget)))
		return;
	if (FAILED(fTarget->BindDC(dc, &rect))
		|| FAILED(fTarget->CreateSolidColorBrush(color_of(0), &fBrush))) {
		fTarget->Release();
		fTarget = NULL;
		return;
	}
	fTarget->BeginDraw();
	fTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
	fTarget->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
}


Painter::~Painter()
{
	if (fTarget != NULL)
		fTarget->EndDraw();
	if (fBrush != NULL)
		fBrush->Release();
	if (fTarget != NULL)
		fTarget->Release();
}


void
Painter::Fill(float left, float top, float right, float bottom,
	uint32_t color, float alpha)
{
	if (fTarget == NULL)
		return;
	fBrush->SetColor(color_of(color, alpha));
	fTarget->FillRectangle(D2D1::RectF(left, top, right, bottom), fBrush);
}


void
Painter::Frame(float left, float top, float right, float bottom,
	uint32_t color, float width)
{
	// Four filled sides, so the line keeps its width at every scale.
	Fill(left, top, right, top + width, color);
	Fill(left, bottom - width, right, bottom, color);
	Fill(left, top + width, left + width, bottom - width, color);
	Fill(right - width, top + width, right, bottom - width, color);
}


void
Painter::Line(float x1, float y1, float x2, float y2, uint32_t color,
	float width)
{
	if (fTarget == NULL)
		return;
	fBrush->SetColor(color_of(color));
	fTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
	fTarget->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), fBrush,
		width);
	fTarget->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
}


IDWriteTextFormat*
Painter::_Format(const TextStyle& style)
{
	IDWriteTextFormat* format = NULL;
	if (sWriteFactory == NULL
		|| FAILED(sWriteFactory->CreateTextFormat(kFontFamily, NULL,
			(DWRITE_FONT_WEIGHT)style.weight, DWRITE_FONT_STYLE_NORMAL,
			DWRITE_FONT_STRETCH_NORMAL, style.size, L"en-us", &format)))
		return NULL;
	format->SetTextAlignment(style.align);
	format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
	if (style.line > 0) {
		float line = style.size * style.line;
		format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line,
			line * 0.8f);
	}
	return format;
}


IDWriteTextLayout*
Painter::_Layout(const wchar_t* text, const TextStyle& style, float width,
	float height)
{
	IDWriteTextFormat* format = _Format(style);
	if (format == NULL)
		return NULL;
	IDWriteTextLayout* layout = NULL;
	sWriteFactory->CreateTextLayout(text, wcslen(text), format, width, height,
		&layout);
	format->Release();
	return layout;
}


float
Painter::Text(const wchar_t* text, const TextStyle& style, float left,
	float top, float width, float height)
{
	IDWriteTextLayout* layout = _Layout(text, style, width, height);
	if (layout == NULL)
		return 0;
	DWRITE_TEXT_METRICS metrics;
	layout->GetMetrics(&metrics);
	if (fTarget != NULL) {
		fBrush->SetColor(color_of(style.color));
		fTarget->DrawTextLayout(D2D1::Point2F(left, top), layout, fBrush);
	}
	layout->Release();
	return metrics.height;
}


float
Painter::TextWidth(const wchar_t* text, const TextStyle& style)
{
	IDWriteTextLayout* layout = _Layout(text, style, 100000, 100000);
	if (layout == NULL)
		return 0;
	DWRITE_TEXT_METRICS metrics;
	layout->GetMetrics(&metrics);
	layout->Release();
	return ceilf(metrics.widthIncludingTrailingWhitespace);
}


float
Painter::TextHeight(const wchar_t* text, const TextStyle& style, float width)
{
	IDWriteTextLayout* layout = _Layout(text, style, width, 100000);
	if (layout == NULL)
		return 0;
	DWRITE_TEXT_METRICS metrics;
	layout->GetMetrics(&metrics);
	layout->Release();
	return metrics.height;
}


static IWICBitmapSource*
load_picture(int id)
{
	if (sImaging == NULL)
		return NULL;
	// RT_RCDATA (10), as a wide name.
	HRSRC resource = FindResourceW(NULL, MAKEINTRESOURCEW(id),
		MAKEINTRESOURCEW(10));
	HGLOBAL data = resource != NULL ? LoadResource(NULL, resource) : NULL;
	void* bytes = data != NULL ? LockResource(data) : NULL;
	if (bytes == NULL)
		return NULL;
	IWICStream* stream = NULL;
	IWICBitmapDecoder* decoder = NULL;
	IWICBitmapFrameDecode* frame = NULL;
	IWICFormatConverter* converter = NULL;
	bool ok = SUCCEEDED(sImaging->CreateStream(&stream))
		&& SUCCEEDED(stream->InitializeFromMemory((BYTE*)bytes,
			SizeofResource(NULL, resource)))
		&& SUCCEEDED(sImaging->CreateDecoderFromStream(stream, NULL,
			WICDecodeMetadataCacheOnLoad, &decoder))
		&& SUCCEEDED(decoder->GetFrame(0, &frame))
		&& SUCCEEDED(sImaging->CreateFormatConverter(&converter))
		&& SUCCEEDED(converter->Initialize(frame,
			GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0,
			WICBitmapPaletteTypeCustom));
	if (frame != NULL)
		frame->Release();
	if (decoder != NULL)
		decoder->Release();
	if (stream != NULL)
		stream->Release();
	if (!ok && converter != NULL) {
		converter->Release();
		converter = NULL;
	}
	return converter;
}


bool
Painter::PictureSize(int id, UINT& width, UINT& height)
{
	IWICBitmapSource* source = load_picture(id);
	if (source == NULL)
		return false;
	source->GetSize(&width, &height);
	source->Release();
	return true;
}


void
Painter::Picture(int id, float left, float top)
{
	if (fTarget == NULL)
		return;
	IWICBitmapSource* source = load_picture(id);
	if (source == NULL)
		return;
	ID2D1Bitmap* bitmap = NULL;
	if (SUCCEEDED(fTarget->CreateBitmapFromWicBitmap(source, NULL,
			&bitmap))) {
		UINT width;
		UINT height;
		source->GetSize(&width, &height);
		// One picture pixel to one device pixel, on the device grid.
		float x = roundf(left * fScale) / fScale;
		float y = roundf(top * fScale) / fScale;
		fTarget->DrawBitmap(bitmap, D2D1::RectF(x, y, x + width / fScale,
			y + height / fScale), 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
		bitmap->Release();
	}
	source->Release();
}
