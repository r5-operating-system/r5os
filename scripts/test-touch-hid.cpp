/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host test of the HID touch screen driver: the real parser, reports and
 * TabletProtocolHandler, with made-up reports of the kind touch screens send
 * (docs/design/TOUCH.md, 1.1): five fingers in one report, more of them in
 * two, and a pen with a report of its own.
 */


#define private public
// R5's headers first: Haiku's HIDCollection.h includes the ones beside it.
#include "Driver.h"
#include "HIDParser.h"
#include "HIDReport.h"
#include "HIDReportItem.h"
#include "HIDParser.cpp"
#include "HIDCollection.cpp"
#include "HIDReportItem.cpp"
#include "HIDReport.cpp"
#include "TabletProtocolHandler.cpp"
#undef private


bigtime_t gNow = 1000000;
static int sFailures;

#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("FAIL line %d: %s\n", __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


// #pragma mark - what ProtocolHandler.cpp has


ProtocolHandler::ProtocolHandler(HIDDevice* device, const char* path, size_t)
	:
	fStatus(B_OK),
	fDevice(device),
	fBasePath(path),
	fPublishPath(NULL),
	fRingBuffer(NULL),
	fNextHandler(NULL)
{
}


ProtocolHandler::~ProtocolHandler()
{
}


status_t ProtocolHandler::Open(uint32, uint32* cookie)
	{ *cookie = 0; return B_OK; }
status_t ProtocolHandler::Close(uint32*) { return B_OK; }
status_t ProtocolHandler::Read(uint32*, off_t, void*, size_t*)
	{ return B_ERROR; }
status_t ProtocolHandler::Write(uint32*, off_t, const void*, size_t*)
	{ return B_ERROR; }
status_t ProtocolHandler::Control(uint32*, uint32, void*, size_t)
	{ return B_ERROR; }
void ProtocolHandler::SetNextHandler(ProtocolHandler* next)
	{ fNextHandler = next; }
status_t ProtocolHandler::IOGetDeviceName(const char*, void*, size_t)
	{ return B_OK; }


// #pragma mark - a made-up touch screen


static const int32 kSlots = 5;
static const int32 kSlotSize = 11;
static const int32 kMaxX = 4000;
static const int32 kMaxY = 2000;

typedef std::vector<uint8> Bytes;


static void
add(Bytes& to, std::initializer_list<int> bytes)
{
	for (int byte : bytes)
		to.push_back((uint8)byte);
}


static void
add_axis(Bytes& d, int usage, int32 max, int millimeters, int count)
{
	add(d, {0x05, 0x01, 0x09, usage, 0x15, 0x00, 0x26, max & 0xff, max >> 8,
		0x35, 0x00, 0x46, millimeters & 0xff, millimeters >> 8,
		0x55, 0x0f, 0x65, 0x11, 0x75, 0x10, 0x95, count, 0x81, 0x02,
		0x45, 0x00, 0x65, 0x00, 0x55, 0x00, 0x05, 0x0d});
}


static Bytes
descriptor(int slots, bool confidence)
{
	Bytes d;
	add(d, {0x05, 0x0d, 0x09, 0x04, 0xa1, 0x01, 0x85, 0x01});
	for (int i = 0; i < slots; i++) {
		add(d, {0x09, 0x22, 0xa1, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
			0x95, 0x01, 0x09, 0x42, 0x81, 0x02});
		if (confidence)
			add(d, {0x09, 0x47, 0x81, 0x02});
		else
			add(d, {0x81, 0x03});
		add(d, {0x25, 0x3f, 0x75, 0x06, 0x09, 0x51, 0x81, 0x02});
		add(d, {0x26, 0xff, 0x00, 0x75, 0x08, 0x09, 0x48, 0x81, 0x02,
			0x09, 0x49, 0x81, 0x02});
		add_axis(d, 0x30, kMaxX, 344, 2);
		add_axis(d, 0x31, kMaxY, 194, 2);
		add(d, {0xc0});
	}
	add(d, {0x09, 0x54, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x01,
		0x81, 0x02, 0xc0});

	// the pen
	add(d, {0x05, 0x0d, 0x09, 0x02, 0xa1, 0x01, 0x85, 0x07, 0x09, 0x20, 0xa1,
		0x00, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01,
		0x09, 0x42, 0x81, 0x02, 0x09, 0x44, 0x81, 0x02, 0x09, 0x45, 0x81, 0x02,
		0x09, 0x32, 0x81, 0x02, 0x95, 0x04, 0x81, 0x03});
	add_axis(d, 0x30, kMaxX, 344, 1);
	add_axis(d, 0x31, kMaxY, 194, 1);
	add(d, {0xc0, 0xc0});
	return d;
}


struct Finger {
	int		id;
	int		x;
	int		y;
	bool	down;
	bool	confident;
};


struct Screen {
	Screen(int slots = kSlots, bool confidence = false)
		:
		slots(slots),
		handlers(NULL),
		touch(NULL),
		pen(NULL)
	{
		Bytes d = descriptor(slots, confidence);
		CHECK(device.Parser().ParseReportDescriptor(d.data(), d.size())
			== B_OK);
		HIDCollection* root = device.Parser().RootCollection();
		uint32 count = root->CountChildrenFlat(COLLECTION_APPLICATION);
		for (uint32 i = 0; i < count; i++) {
			TabletProtocolHandler::AddHandlers(device,
				*root->ChildAtFlat(COLLECTION_APPLICATION, i), handlers);
		}
		for (ProtocolHandler* next = handlers; next != NULL;
				next = next->NextHandler()) {
			TabletProtocolHandler* handler
				= static_cast<TabletProtocolHandler*>(next);
			if ((handler->fSpecs.flags & B_TABLET_TOUCH_SCREEN) != 0)
				touch = handler;
			else
				pen = handler;
		}
		if (touch == NULL || pen == NULL) {
			printf("FAIL: no touch screen or no pen\n");
			exit(1);
		}
		touch->Open(0, &cookie);
		pen->Open(0, &cookie);
	}

	~Screen()
	{
		while (handlers != NULL) {
			ProtocolHandler* next = handlers->NextHandler();
			delete handlers;
			handlers = next;
		}
	}

	void Send(int count, const std::vector<Finger>& fingers)
	{
		// exactly as long as the report, so that the sanitizer sees a read
		// past its end
		Bytes report(1 + slots * kSlotSize + 1);
		report[0] = 1;
		for (size_t i = 0; i < fingers.size(); i++) {
			const Finger& f = fingers[i];
			uint8* slot = &report[1 + i * kSlotSize];
			slot[0] = (f.down ? 1 : 0) | (f.confident ? 2 : 0) | f.id << 2;
			for (int j = 0; j < 2; j++) {
				slot[3 + j * 2] = f.x & 0xff;
				slot[4 + j * 2] = f.x >> 8;
				slot[7 + j * 2] = f.y & 0xff;
				slot[8 + j * 2] = f.y >> 8;
			}
		}
		report[1 + slots * kSlotSize] = count;
		device.Parser().SetReport(B_OK, report.data(), report.size());
	}

	void SendPen(int bits, int x, int y)
	{
		Bytes report(6);
		report[0] = 7;
		report[1] = bits;
		report[2] = x & 0xff;
		report[3] = x >> 8;
		report[4] = y & 0xff;
		report[5] = y >> 8;
		device.Parser().SetReport(B_OK, report.data(), report.size());
	}

	bool Read(TabletProtocolHandler* handler, tablet_movement& movement)
	{
		memset(&movement, 0x55, sizeof(movement));
		return handler->Control(&cookie, MS_READ, &movement,
			sizeof(movement)) == B_OK;
	}

	int						slots;
	HIDDevice				device;
	ProtocolHandler*		handlers;
		// all of them; the two below are among them
	TabletProtocolHandler*	touch;
	TabletProtocolHandler*	pen;
	uint32					cookie;
};


static bool
close_to(float a, float b)
{
	return fabsf(a - b) < 0.001f;
}


// #pragma mark - the tests


static void
test_specs()
{
	Screen screen;
	tablet_specs specs;
	CHECK(screen.touch->Control(&screen.cookie, MS_GET_TABLET_SPECS, &specs,
		sizeof(specs)) == B_OK);
	CHECK(specs.flags == (B_TABLET_ON_DISPLAY | B_TABLET_TOUCH_SCREEN));
	CHECK(close_to(specs.width, 344) && close_to(specs.height, 194));
	CHECK(screen.touch->fFingerSlots == 5);
	CHECK(screen.pen->Control(&screen.cookie, MS_GET_TABLET_SPECS, &specs,
		sizeof(specs)) == B_OK);
	CHECK(specs.flags == B_TABLET_ON_DISPLAY);
	CHECK(screen.touch->Control(&screen.cookie, MS_GET_TABLET_SPECS, &specs,
		sizeof(specs) - 1) == B_BUFFER_OVERFLOW);
}


static void
test_tap()
{
	Screen screen;
	tablet_movement m;
	screen.Send(1, {{3, 2000, 500, true, false}});
	CHECK(screen.Read(screen.touch, m));
	CHECK(m.has_contact && (m.switches & B_TIP_SWITCH) != 0);
	CHECK(close_to(m.xpos, 0.5) && close_to(m.ypos, 0.25));
	CHECK(m.clicks == 1);

	// lifted: the place stays that of the finger
	gNow += 50000;
	screen.Send(1, {{3, 0, 0, false, false}});
	CHECK(screen.Read(screen.touch, m));
	CHECK((m.switches & B_TIP_SWITCH) == 0);
	CHECK(close_to(m.xpos, 0.5) && close_to(m.ypos, 0.25));

	// nothing more came in
	CHECK(!screen.Read(screen.touch, m));

	gNow += 50000;
	screen.Send(1, {{4, 2000, 500, true, false}});
	CHECK(screen.Read(screen.touch, m) && m.clicks == 2);
}


/*!	Reports that come in while nobody waits, and reports of the pen in between:
	the last one says that the finger was lifted and must not be lost.
*/
static void
test_kept()
{
	Screen screen;
	tablet_movement m;
	screen.Send(1, {{1, 1000, 1000, true, false}});
	screen.Send(1, {{1, 2000, 1000, true, false}});
	screen.SendPen(0x08, 400, 200);
	screen.Send(1, {{1, 2000, 1000, false, false}});
	screen.SendPen(0x00, 400, 200);

	CHECK(screen.Read(screen.touch, m) && close_to(m.xpos, 0.25));
	CHECK(screen.Read(screen.touch, m) && close_to(m.xpos, 0.5));
	CHECK(screen.Read(screen.touch, m) && (m.switches & 1) == 0);
	CHECK(!screen.Read(screen.touch, m));

	CHECK(screen.Read(screen.pen, m) && m.has_contact
		&& close_to(m.xpos, 0.1) && close_to(m.ypos, 0.1));
	CHECK(screen.Read(screen.pen, m) && !m.has_contact);

	// Far more than are kept: the newest ones stay, the lift is there.
	for (int i = 0; i < 200; i++)
		screen.Send(1, {{1, 1000 + i, 1000, true, false}});
	screen.Send(1, {{1, 1199, 1000, false, false}});
	int32 count = 0;
	bool down = true;
	while (screen.Read(screen.touch, m)) {
		count++;
		down = (m.switches & 1) != 0;
	}
	CHECK(count == 32 && !down);

	// what was touched before the device was opened is over
	screen.Send(1, {{1, 1000, 1000, true, false}});
	screen.touch->Open(0, &screen.cookie);
	CHECK(!screen.Read(screen.touch, m));
}


/*!	The finger that came down first is followed, whatever place in the report
	it has, and no other takes over once it is lifted.
*/
static void
test_follow()
{
	Screen screen;
	tablet_movement m;
	screen.Send(1, {{1, 1000, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && close_to(m.xpos, 0.25));
	screen.Send(2, {{2, 3000, 1000, true, false}, {1, 1100, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && close_to(m.xpos, 0.275));
	screen.Send(2, {{2, 3000, 1000, true, false},
		{1, 1100, 1000, false, false}});
	CHECK(screen.Read(screen.touch, m) && (m.switches & 1) == 0);
	screen.Send(1, {{2, 3100, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && (m.switches & 1) == 0);
	screen.Send(1, {{2, 3100, 1000, false, false}});
	CHECK(screen.Read(screen.touch, m) && (m.switches & 1) == 0);
	screen.Send(1, {{3, 400, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && (m.switches & 1) != 0
		&& close_to(m.xpos, 0.1));
}


/*!	Eight fingers on a screen with five places: two reports, one movement; the
	followed finger is in the second one.
*/
static void
test_hybrid()
{
	Screen screen;
	tablet_movement m;
	screen.Send(1, {{8, 400, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && close_to(m.xpos, 0.1));

	std::vector<Finger> first;
	for (int i = 1; i <= 5; i++)
		first.push_back({i, 1000 + i * 100, 500, true, false});
	screen.Send(8, first);
	screen.Send(0, {{6, 1, 1, true, false}, {7, 1, 1, true, false},
		{8, 800, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && (m.switches & 1) != 0
		&& close_to(m.xpos, 0.2));
	CHECK(screen.touch->fContactTotal == 8);
	CHECK(!screen.Read(screen.touch, m));

	// half a frame, and then a new one
	screen.Send(8, first);
	screen.Send(1, {{8, 1200, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && close_to(m.xpos, 0.3));

	// more than are kept
	first.clear();
	for (int i = 0; i < 5; i++)
		first.push_back({10 + i, 100, 100, true, false});
	screen.Send(200, first);
	CHECK(!screen.Read(screen.touch, m));
	for (int i = 0; i < 39; i++) {
		for (int j = 0; j < 5; j++)
			first[j].id = (15 + i * 5 + j) & 0x3f;
		screen.Send(0, first);
		CHECK(screen.Read(screen.touch, m) == (i == 38));
	}
	CHECK(screen.touch->fContactTotal == kMaxTabletContacts);
}


static void
test_palm()
{
	Screen screen(kSlots, true);
	tablet_movement m;
	screen.Send(1, {{1, 1000, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && (m.switches & 1) == 0);
	screen.Send(2, {{1, 1000, 1000, true, false}, {2, 2000, 1000, true, true}});
	CHECK(screen.Read(screen.touch, m) && (m.switches & 1) != 0
		&& close_to(m.xpos, 0.5));
}


/*!	fSwitches has room for five. Ten fingers have ten tip switches in one
	report, which were all written to it.
*/
static void
test_many_switches()
{
	Screen screen(10);
	tablet_movement m;
	CHECK(screen.touch->fFingerSlots == 10);
	CHECK(screen.touch->fWheel == NULL && screen.touch->fPressure == NULL
		&& screen.touch->fInRange == NULL);
	screen.Send(1, {{1, 1000, 1000, true, false}});
	CHECK(screen.Read(screen.touch, m) && close_to(m.xpos, 0.25)
		&& m.buttons == 0);
}


static void
test_pen()
{
	Screen screen;
	tablet_movement m;
	screen.SendPen(0x08, 1000, 1000);
	CHECK(screen.Read(screen.pen, m) && m.has_contact && m.switches == 0);
	screen.SendPen(0x09, 1000, 1000);
	CHECK(screen.Read(screen.pen, m) && (m.switches & B_TIP_SWITCH) != 0
		&& m.clicks == 1);
	screen.SendPen(0x0a, 1000, 1000);
	CHECK(screen.Read(screen.pen, m) && (m.switches & B_BARREL_SWITCH) != 0);
	screen.SendPen(0x00, 1000, 1000);
	CHECK(screen.Read(screen.pen, m) && !m.has_contact);
}


int
main()
{
	test_specs();
	test_tap();
	test_kept();
	test_follow();
	test_hybrid();
	test_palm();
	test_many_switches();
	test_pen();
	printf(sFailures == 0 ? "touch HID: all passed\n"
		: "touch HID: %d failed\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
