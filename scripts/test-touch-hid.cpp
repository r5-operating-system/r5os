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
#define kKeptReports kKeptMouseReports
#include "MouseProtocolHandler.cpp"
#undef kKeptReports
#define kKeptReports kKeptKeyboardReports
#include "KeyboardProtocolHandler.cpp"
#undef kKeptReports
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
int32 ProtocolHandler::RingBufferReadable() { return 0; }
status_t ProtocolHandler::RingBufferRead(void*, size_t) { return B_ERROR; }
status_t ProtocolHandler::RingBufferWrite(const void*, size_t)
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

	bool Read(tablet_contacts& frame)
	{
		memset(&frame, 0x55, sizeof(frame));
		return touch->Control(&cookie, MS_READ_CONTACTS, &frame,
			sizeof(frame)) == B_OK;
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


static bool
is_at(const tablet_contacts& frame, uint32 index, uint32 id, float x, float y)
{
	return index < frame.count && frame.contacts[index].id == id
		&& close_to(frame.contacts[index].x, x)
		&& close_to(frame.contacts[index].y, y);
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
	CHECK(specs.flags == (B_TABLET_ON_DISPLAY | B_TABLET_IN_RANGE));
	CHECK(screen.touch->Control(&screen.cookie, MS_GET_TABLET_SPECS, &specs,
		sizeof(specs) - 1) == B_BUFFER_OVERFLOW);

	// fingers are read one way, a pen the other
	tablet_movement m;
	tablet_contacts frame;
	CHECK(!screen.Read(screen.touch, m));
	CHECK(screen.pen->Control(&screen.cookie, MS_READ_CONTACTS, &frame,
		sizeof(frame)) == B_NOT_SUPPORTED);
	CHECK(screen.touch->Control(&screen.cookie, MS_READ_CONTACTS, &frame,
		sizeof(frame) - 1) == B_BUFFER_OVERFLOW);
}


static void
test_fingers()
{
	Screen screen;
	tablet_contacts f;
	screen.Send(1, {{3, 2000, 500, true, false}});
	CHECK(screen.Read(f) && f.count == 1 && is_at(f, 0, 3, 0.5, 0.25)
		&& f.contacts[0].flags == 0);

	// each keeps its number, whatever place in the report it has
	screen.Send(2, {{4, 3000, 1000, true, false}, {3, 2000, 600, true, false}});
	CHECK(screen.Read(f) && f.count == 2 && is_at(f, 0, 4, 0.75, 0.5)
		&& is_at(f, 1, 3, 0.5, 0.3));
	screen.Send(2, {{4, 3000, 1000, true, false},
		{3, 2000, 600, false, false}});
	CHECK(screen.Read(f) && f.count == 1 && is_at(f, 0, 4, 0.75, 0.5));
	screen.Send(1, {{4, 0, 0, false, false}});
	CHECK(screen.Read(f) && f.count == 0);

	// nothing more came in
	CHECK(!screen.Read(f));
}


/*!	Reports that come in while nobody waits, and reports of the pen in between:
	the last one says that the finger was lifted and must not be lost.
*/
static void
test_kept()
{
	Screen screen;
	tablet_movement m;
	tablet_contacts f;
	screen.Send(1, {{1, 1000, 1000, true, false}});
	screen.Send(1, {{1, 2000, 1000, true, false}});
	screen.SendPen(0x08, 400, 200);
	screen.Send(1, {{1, 2000, 1000, false, false}});
	screen.SendPen(0x00, 400, 200);

	CHECK(screen.Read(f) && is_at(f, 0, 1, 0.25, 0.5));
	CHECK(screen.Read(f) && is_at(f, 0, 1, 0.5, 0.5));
	CHECK(screen.Read(f) && f.count == 0);
	CHECK(!screen.Read(f));

	CHECK(screen.Read(screen.pen, m) && m.has_contact
		&& close_to(m.xpos, 0.1) && close_to(m.ypos, 0.1));
	CHECK(screen.Read(screen.pen, m) && !m.has_contact);

	// Far more than are kept: the newest ones stay, the lift is there.
	for (int i = 0; i < 200; i++)
		screen.Send(1, {{1, 1000 + i, 1000, true, false}});
	screen.Send(1, {{1, 1199, 1000, false, false}});
	int32 count = 0;
	uint32 down = 1;
	while (screen.Read(f)) {
		count++;
		down = f.count;
	}
	CHECK(count == 32 && down == 0);

	// what was touched before the device was opened is over
	screen.Send(1, {{1, 1000, 1000, true, false}});
	screen.touch->Open(0, &screen.cookie);
	CHECK(!screen.Read(f));
}


/*!	Eight fingers on a screen with five places: two reports, one frame. */
static void
test_hybrid()
{
	Screen screen;
	tablet_contacts f;
	std::vector<Finger> first;
	for (int i = 1; i <= 5; i++)
		first.push_back({i, 1000 + i * 100, 500, true, false});
	screen.Send(8, first);
	screen.Send(0, {{6, 1, 1, true, false}, {7, 1, 1, true, false},
		{8, 800, 1000, true, false}});
	CHECK(screen.Read(f) && f.count == 8 && is_at(f, 0, 1, 0.275, 0.25)
		&& is_at(f, 7, 8, 0.2, 0.5));
	CHECK(!screen.Read(f));

	// half a frame, and then a new one
	screen.Send(8, first);
	screen.Send(1, {{8, 1200, 1000, true, false}});
	CHECK(screen.Read(f) && f.count == 1 && is_at(f, 0, 8, 0.3, 0.5));

	// more than are kept
	first.clear();
	for (int i = 0; i < 5; i++)
		first.push_back({10 + i, 100, 100, true, false});
	screen.Send(200, first);
	CHECK(!screen.Read(f));
	for (int i = 0; i < 39; i++) {
		for (int j = 0; j < 5; j++)
			first[j].id = (15 + i * 5 + j) & 0x3f;
		screen.Send(0, first);
		CHECK(screen.Read(f) == (i == 38));
	}
	CHECK(f.count == kMaxTabletContacts);
}


static void
test_palm()
{
	Screen screen(kSlots, true);
	tablet_contacts f;
	screen.Send(2, {{1, 1000, 1000, true, false}, {2, 2000, 1000, true, true}});
	CHECK(screen.Read(f) && f.count == 2
		&& f.contacts[0].flags == B_TABLET_CONTACT_PALM
		&& f.contacts[1].flags == 0);
	// said only as it leaves
	screen.Send(2, {{1, 1000, 1000, false, false},
		{2, 2000, 1000, false, true}});
	CHECK(screen.Read(f) && f.count == 1 && f.contacts[0].id == 1
		&& f.contacts[0].flags
			== (B_TABLET_CONTACT_PALM | B_TABLET_CONTACT_LIFTED));

	// the places that are not used are zero, and no palm with the number 0
	screen.Send(1, {{0, 1000, 1000, true, true}});
	CHECK(screen.Read(f) && f.count == 1 && f.contacts[0].flags == 0);
	screen.Send(1, {{0, 1000, 1000, false, true}});
	CHECK(screen.Read(f) && f.count == 0);
}


/*!	fSwitches has room for five. Ten fingers have ten tip switches in one
	report, which were all written to it.
*/
static void
test_many_switches()
{
	Screen screen(10);
	tablet_contacts f;
	CHECK(screen.touch->fFingerSlots == 10);
	CHECK(screen.touch->fWheel == NULL && screen.touch->fPressure == NULL
		&& screen.touch->fInRange == NULL);
	screen.Send(1, {{1, 1000, 1000, true, false}});
	CHECK(screen.Read(f) && f.count == 1 && is_at(f, 0, 1, 0.25, 0.5));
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


/*!	A second tap right after the first one went down is a double click. One
	right after a long press is not.
*/
static void
test_clicks()
{
	Screen screen;
	tablet_movement m;
	gNow += 5000000;
	screen.SendPen(0x09, 1000, 1000);
	CHECK(screen.Read(screen.pen, m) && m.clicks == 1);
	gNow += 50000;
	screen.SendPen(0x08, 1000, 1000);
	CHECK(screen.Read(screen.pen, m));
	gNow += 50000;
	screen.SendPen(0x09, 1000, 1000);
	CHECK(screen.Read(screen.pen, m) && m.clicks == 2);
	for (int i = 0; i < 100; i++) {
		gNow += 10000;
		screen.SendPen(0x09, 1000, 1000 + i);
		CHECK(screen.Read(screen.pen, m) && m.clicks == 2);
	}
	gNow += 10000;
	screen.SendPen(0x08, 1000, 1000);
	CHECK(screen.Read(screen.pen, m) && m.clicks == 0);
	gNow += 50000;
	screen.SendPen(0x09, 1000, 1000);
	CHECK(screen.Read(screen.pen, m) && m.clicks == 1);
}


/*!	A keyboard and a mouse on one input: a report that comes in while nobody
	waits is there at the next read, in the order that they came.
*/
static void
test_keyboard_mouse()
{
	Bytes d;
	// report 1: eight modifiers and two keys
	add(d, {0x05, 0x01, 0x09, 0x06, 0xa1, 0x01, 0x85, 0x01, 0x05, 0x07,
		0x19, 0xe0, 0x29, 0xe7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08,
		0x81, 0x02, 0x95, 0x02, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x19, 0x00,
		0x29, 0x65, 0x81, 0x00, 0xc0});
	// report 2: a button, x and y
	add(d, {0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x85, 0x02, 0x05, 0x09,
		0x19, 0x01, 0x29, 0x01, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01,
		0x81, 0x02, 0x95, 0x07, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31,
		0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xc0});
	HIDDevice device;
	CHECK(device.Parser().ParseReportDescriptor(d.data(), d.size()) == B_OK);
	HIDCollection* root = device.Parser().RootCollection();
	ProtocolHandler* first = NULL;
	ProtocolHandler* second = NULL;
	KeyboardProtocolHandler::AddHandlers(device,
		*root->ChildAtFlat(COLLECTION_APPLICATION, 0), first);
	MouseProtocolHandler::AddHandlers(device,
		*root->ChildAtFlat(COLLECTION_APPLICATION, 1), second);
	if (first == NULL || second == NULL) {
		printf("FAIL: no keyboard or no mouse\n");
		exit(1);
	}
	KeyboardProtocolHandler* keyboard
		= static_cast<KeyboardProtocolHandler*>(first);
	MouseProtocolHandler* mouse = static_cast<MouseProtocolHandler*>(second);
	uint32 cookie;
	uint32 mouseCookie;

	uint8 down[] = {1, 0, 4, 0};
	uint8 up[] = {1, 0, 0, 0};
	uint8 press[] = {2, 1, 5, 0};
	uint8 release[] = {2, 0, 0, 7};

	// typed before anybody reads: not for the new reader
	device.Parser().SetReport(B_OK, down, sizeof(down));
	device.Parser().SetReport(B_OK, press, sizeof(press));
	CHECK(keyboard->Open(0, &cookie) == B_OK);
	CHECK(mouse->Open(0, &mouseCookie) == B_OK);
	CHECK(keyboard->_ReadReport(0, &cookie) == B_INTERRUPTED);
	mouse_movement m;
	CHECK(mouse->_ReadReport(&m, &mouseCookie) == B_INTERRUPTED);

	device.Parser().SetReport(B_OK, down, sizeof(down));
	device.Parser().SetReport(B_OK, press, sizeof(press));
	device.Parser().SetReport(B_OK, up, sizeof(up));
	device.Parser().SetReport(B_OK, release, sizeof(release));

	CHECK(keyboard->_ReadReport(0, &cookie) == B_OK);
	CHECK(keyboard->fLastKeys[0] != 0);
	CHECK(keyboard->_ReadReport(0, &cookie) == B_OK);
	CHECK(keyboard->fLastKeys[0] == 0);
	CHECK(keyboard->_ReadReport(0, &cookie) == B_INTERRUPTED);

	CHECK(mouse->_ReadReport(&m, &mouseCookie) == B_OK);
	CHECK(m.buttons == 1 && m.xdelta == 5);
	CHECK(mouse->_ReadReport(&m, &mouseCookie) == B_OK);
	CHECK(m.buttons == 0 && m.ydelta == -7);
	CHECK(mouse->_ReadReport(&m, &mouseCookie) == B_INTERRUPTED);

	// A second handler for the same report: none of them takes it away from
	// the other.
	ProtocolHandler* third = NULL;
	MouseProtocolHandler::AddHandlers(device,
		*root->ChildAtFlat(COLLECTION_APPLICATION, 1), third);
	CHECK(third != NULL && mouse->fReport.fKept == NULL);
	device.Parser().SetReport(B_OK, press, sizeof(press));
	CHECK(mouse->fReport.CurrentReport() != NULL);

	delete third;
	delete keyboard;
	delete mouse;
}


int
main()
{
	test_specs();
	test_fingers();
	test_kept();
	test_hybrid();
	test_palm();
	test_many_switches();
	test_pen();
	test_clicks();
	test_keyboard_mouse();
	printf(sFailures == 0 ? "touch HID: all passed\n"
		: "touch HID: %d failed\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
