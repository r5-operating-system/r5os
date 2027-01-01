/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	#6503: app_server's own ServerPicture with pictures nested in it. Run by
	scripts/test-server-picture.sh, which links the real ServerPicture.cpp:
	  test-server-picture <case>
	A case that uses a missing list of pictures ends with SIGSEGV.
*/


#include "Canvas.h"
#include "DrawState.h"
#include "ServerApp.h"
#include "ServerPicture.h"
#include "ServerTokenSpace.h"

#include <new>


// The C library here is the host's; only calls that are the same in both.
extern "C" int printf(const char* format, ...);
extern "C" int atoi(const char* string);
extern "C" void* calloc(size_t count, size_t size);


static int32 sPictures;
static int32 sPlayed;


//	#pragma mark - what ServerPicture needs of the rest of app_server


// Only their addresses are used, and Add- and RemovePicture() below.
static char sTokenSpace[sizeof(BTokenSpace)];
extern BTokenSpace gTokenSpace __attribute__((alias("_ZL11sTokenSpace")));


int32
BTokenSpace::NewToken(int16 type, void* object)
{
	return ++sPictures;
}


bool
BTokenSpace::RemoveToken(int32 token)
{
	sPictures--;
	return true;
}


bool
ServerApp::AddPicture(ServerPicture* picture)
{
	return true;
}


void
ServerApp::RemovePicture(ServerPicture* picture)
{
}


//!	As in ServerApp.cpp.
ServerPicture*
ServerApp::CreatePicture(const ServerPicture* original)
{
	BReference<ServerPicture> picture;
	if (original != NULL) {
		picture.SetTo(new(std::nothrow) ServerPicture(*original), true);
#ifdef HAS_NEST_COPIES
		if (picture != NULL && !picture->NestCopies(*original, this))
			return NULL;
#endif
	} else
		picture.SetTo(new(std::nothrow) ServerPicture(), true);

	if (picture != NULL && !picture->SetOwner(this))
		return NULL;

	return picture.Detach();
}


Canvas::Canvas()
{
}


Canvas::~Canvas()
{
}


void
Canvas::PushState()
{
	sPlayed++;
}


void
Canvas::PopState()
{
}


void
Canvas::SetDrawingOrigin(BPoint origin)
{
}


class TestCanvas : public Canvas {
public:
	virtual IntRect Bounds() const { return IntRect(); }
	virtual DrawingEngine* GetDrawingEngine() const { return NULL; }
	virtual void RebuildClipping(bool deep) {}

protected:
	virtual void _LocalToScreenTransform(SimpleTransform&) const {}
	virtual void _ScreenToLocalTransform(SimpleTransform&) const {}
};


//	#pragma mark -


static int
Check(const char* what, bool ok)
{
	printf("%s %s\n", ok ? "ok" : "FAILED", what);
	return ok ? 0 : 1;
}


//!	How many nested pictures were played.
static int32
Play(ServerPicture* picture)
{
	TestCanvas canvas;
	sPlayed = 0;
	picture->Play(&canvas);
	return sPlayed / 2;
}


static void
Drop(ServerPicture* picture)
{
	if (picture == NULL)
		return;
	picture->SetOwner(NULL);
	picture->ReleaseReference();
}


/*!	Each level holds the one below it \a times times. Returns the top, or NULL
	when a level could not be nested.
*/
static ServerPicture*
Nested(ServerApp* app, int32 levels, int32 times)
{
	ServerPicture* below = app->CreatePicture();
	for (int32 i = 0; i < levels; i++) {
		ServerPicture* picture = app->CreatePicture();
		for (int32 j = 0; j < times; j++) {
			int32 index = picture->NestPicture(below);
			if (index < 0) {
				Drop(picture);
				Drop(below);
				return NULL;
			}
			picture->WriteDrawPicture(BPoint(0, 0), index);
		}
		below->ReleaseReference();
		below = picture;
	}
	return below;
}


int
main(int argc, char** argv)
{
	ServerApp* app = (ServerApp*)calloc(1, sizeof(ServerApp));
	int failed = 0;

	switch (argc > 1 ? atoi(argv[1]) : -1) {
		case 0:
		{
			ServerPicture* picture = app->CreatePicture();
			picture->WriteDrawPicture(BPoint(0, 0), 0);
			picture->WriteClipToPicture(0, BPoint(0, 0), false);
			failed += Check("a nested picture that is not there is skipped",
				Play(picture) == 0);
			Drop(picture);
			break;
		}

		case 1:
		{
			ServerPicture* original = Nested(app, 3, 2);
			failed += Check("the original plays 2 + 4 + 8 pictures",
				Play(original) == 14);
			ServerPicture* copy = app->CreatePicture(original);
			failed += Check("a copy plays the same", Play(copy) == 14);
			Drop(original);
			failed += Check("also when the original is gone",
				Play(copy) == 14);
			Drop(copy);
			break;
		}

		case 2:
		{
			ServerPicture* picture = Nested(app, 64, 1);
			failed += Check("64 levels can be nested", picture != NULL);
			Drop(picture);
			picture = Nested(app, 65, 1);
			failed += Check("65 levels cannot", picture == NULL);
			Drop(picture);
			break;
		}

		case 3:
		{
			// a full copy would have 2^40 pictures
			ServerPicture* original = Nested(app, 40, 2);
			failed += Check("a copy that gets too large is refused",
				original != NULL && app->CreatePicture(original) == NULL);
			Drop(original);
			break;
		}

		default:
			return 1;
	}

	failed += Check("nothing is left over", sPictures == 0);
	return failed != 0;
}
