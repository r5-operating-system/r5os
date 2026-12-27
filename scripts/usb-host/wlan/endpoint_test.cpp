// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Which endpoint each transfer of a FreeBSD USB driver gets (#6229). This runs
// the real usb.cpp with the real transfer tables of if_run.c (Ralink) and
// if_zyd.c (ZyDAS). scripts/test-wlan-endpoints.sh builds it.

#include "usb.cpp"

#include <vector>

extern "C" {
extern const struct usb_config* gRunConfig;
extern const int gRunCount;
extern const struct usb_config* gZydConfig;
extern const int gZydCount;
}

struct mtx Giant;

static int sFailures;
static int sConditions;


static void
check(bool ok, const char* what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		sFailures++;
}


// #pragma mark - the rest of the layer


extern "C" {
void mtx_init(struct mtx*, const char*, const char*, int) {}
void mtx_destroy(struct mtx*) {}
void mtx_lock(struct mtx* mutex) { mutex->locks++; }
void mtx_unlock(struct mtx* mutex) { mutex->locks--; }
void mtx_assert(struct mtx*, int) {}
void cv_init(struct cv*, const char*) { sConditions++; }
void cv_destroy(struct cv*) { sConditions--; }
void cv_signal(struct cv*) {}
void cv_wait(struct cv*, struct mtx*) { abort(); }
struct taskqueue* taskqueue_create(const char*, int, void*, void*)
	{ return (struct taskqueue*)&Giant; }
int taskqueue_start_threads(struct taskqueue**, int, int, const char*, ...)
	{ return 0; }
void taskqueue_free(struct taskqueue*) {}
void taskqueue_thread_enqueue(void*) {}
int taskqueue_enqueue(struct taskqueue*, struct task*) { return 0; }
void m_copydata(const struct mbuf*, int, int, caddr_t) {}
void dprintf_(const char*, ...) {}
status_t get_module(const char*, module_info**) { return B_ERROR; }
status_t put_module(const char*) { return B_OK; }
void device_set_ivars(device_t, void*) {}
int device_delete_child(device_t, device_t) { return 0; }
status_t init_root_device(device_t*, int) { return B_ERROR; }
driver_t* __haiku_probe_drivers(device_t, driver_t**) { return NULL; }
void report_probed_device(int, void*, driver_t*, void (*)(void*, device_t),
	void (*)(void*)) {}


void
panic(const char* format, ...)
{
	printf("FAIL: panic: %s\n", format);
	exit(1);
}
}


// #pragma mark - the device


struct Endpoint {
	uint8	address;
	uint8	attributes;
};

static usb_configuration_info sConfiguration;
static usb_interface_list sLists[2];
static usb_interface_info sInterfaces[2];
static usb_endpoint_info sInfos[2][16];
static usb_endpoint_descriptor sDescriptors[2][16];
static struct freebsd_usb_device sDevice;


static const usb_configuration_info*
get_configuration(usb_device)
{
	return &sConfiguration;
}


/*!	The handle of an endpoint is its address, and 0x100 for each interface. */
static void
set_endpoints(int interface, const std::vector<Endpoint>& endpoints)
{
	for (size_t i = 0; i < endpoints.size(); i++) {
		usb_endpoint_descriptor& descriptor = sDescriptors[interface][i];
		descriptor.endpoint_address = endpoints[i].address;
		descriptor.attributes = endpoints[i].attributes;
		descriptor.max_packet_size = 512;
		sInfos[interface][i].descr = &descriptor;
		sInfos[interface][i].handle = 0x100 * interface
			+ endpoints[i].address;
	}
	sInterfaces[interface].endpoint_count = endpoints.size();
	sInterfaces[interface].endpoint = sInfos[interface];
	sLists[interface].active = &sInterfaces[interface];
	sConfiguration.interface = sLists;
}


/*!	Makes the list that the layer keeps of each device, as when it is found. */
static void
set_device(const std::vector<Endpoint>& first,
	const std::vector<Endpoint>& second = std::vector<Endpoint>())
{
	set_endpoints(0, first);
	set_endpoints(1, second);
	sConfiguration.interface_count = second.empty() ? 1 : 2;
	uint32 cookie = 1;
	get_next_usb_device(&cookie, &sDevice);
}


static std::vector<struct usb_xfer*> sTransfers;


static usb_error_t
setup(const struct usb_config* config, int count, uint8_t interface = 0)
{
	static struct mtx mutex;
	// not NULL, to see that it is cleared
	sTransfers.assign(count, (struct usb_xfer*)0x1);
	return usbd_transfer_setup(&sDevice, &interface, &sTransfers[0], config,
		count, NULL, &mutex);
}


static bool
has_pipes(const std::vector<usb_pipe>& pipes)
{
	bool ok = pipes.size() == sTransfers.size();
	for (size_t i = 0; ok && i < pipes.size(); i++) {
		ok = pipes[i] == 0 ? sTransfers[i] == NULL
			: sTransfers[i] != NULL && sTransfers[i]->pipe == pipes[i];
	}
	return ok;
}


static void
unsetup()
{
	usbd_transfer_unsetup(&sTransfers[0], sTransfers.size());
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	static usb_module_info module = {};
	module.get_configuration = get_configuration;
	sUSB = &module;

	const uint8 bulk = UE_BULK;
	const uint8 interrupt = UE_INTERRUPT;

	// The transfers of if_run.c: best effort, background, video, voice, HCCA,
	// priority, and what comes in.
	set_device({{0x81, bulk}, {0x01, bulk}, {0x02, bulk}, {0x03, bulk},
		{0x04, bulk}, {0x05, bulk}, {0x06, bulk}});
	check(setup(gRunConfig, gRunCount) == USB_ERR_NORMAL_COMPLETION
			&& has_pipes({1, 2, 3, 4, 5, 6, 0x81}),
		"Ralink: each priority has its own endpoint");
	unsetup();
	check(sConditions == 0 && sTransfers[0] == NULL, "all of them are gone");

	set_device({{0x81, bulk}, {0x01, bulk}, {0x02, bulk}, {0x03, bulk},
		{0x04, bulk}});
	check(setup(gRunConfig, gRunCount) == USB_ERR_NORMAL_COMPLETION
			&& has_pipes({1, 2, 3, 4, 0, 0, 0x81}),
		"Ralink: the last two may be missing");
	usbd_transfer_start(sTransfers[4]);
	usbd_transfer_drain(sTransfers[4]);
	unsetup();
	unsetup();
	check(sConditions == 0, "and nothing goes wrong without them");

	set_device({{0x81, bulk}, {0x01, bulk}});
	check(setup(gRunConfig, gRunCount) == USB_ERR_NO_PIPE
			&& has_pipes({0, 0, 0, 0, 0, 0, 0}) && sConditions == 0,
		"Ralink: an error when others are missing");
	unsetup();

	// The transfers of if_zyd.c: frames out, frames in, commands, answers.
	set_device({{0x01, bulk}, {0x82, bulk}, {0x83, interrupt},
		{0x04, interrupt}});
	check(setup(gZydConfig, gZydCount) == USB_ERR_NORMAL_COMPLETION
			&& has_pipes({1, 0x82, 4, 0x83})
			&& sTransfers[2]->type == UE_INTERRUPT,
		"ZyDAS: commands do not go where the frames go");
	unsetup();
	set_device({{0x01, bulk}, {0x82, bulk}, {0x83, interrupt}, {0x04, bulk}});
	check(setup(gZydConfig, gZydCount) == USB_ERR_NORMAL_COMPLETION
			&& has_pipes({1, 0x82, 4, 0x83}) && sTransfers[2]->type == UE_BULK,
		"ZyDAS: the same where that is a bulk endpoint");
	unsetup();

	// another function of the device before the network one
	set_device({{0x81, bulk}, {0x01, bulk}}, {{0x82, bulk}, {0x02, bulk},
		{0x03, bulk}});
	struct usb_config configs[2] = {};
	configs[0].callback = configs[1].callback = gRunConfig[0].callback;
	configs[0].type = configs[1].type = UE_BULK;
	configs[0].endpoint = UE_ADDR_ANY;
	configs[0].direction = UE_DIR_OUT;
	configs[1].endpoint = 0x03;
	check(setup(configs, 2, 1) == USB_ERR_NORMAL_COMPLETION
			&& has_pipes({0x102, 0x103}) && sTransfers[0]->max_data_length == 512,
		"the endpoints of the second interface");
	unsetup();

	// The address has the wrong direction bit, as FreeBSD allows, and there is
	// an endpoint with the same number that is no bulk one.
	set_device({{0x03, interrupt}, {0x83, bulk}, {0x03, bulk}});
	configs[0].endpoint = 0x83;
	check(setup(configs, 1) == USB_ERR_NORMAL_COMPLETION
			&& sTransfers[0]->type == UE_BULK && has_pipes({3}),
		"the direction and the type count with an address too");
	unsetup();

	// more endpoints than there is room for, and what is behind the list
	static struct {
		struct freebsd_usb_device device;
		uint8 after[256];
	} guarded;
	memset(guarded.after, 0x5a, sizeof(guarded.after));
	std::vector<Endpoint> many(16, Endpoint{0x81, bulk});
	set_endpoints(0, many);
	set_endpoints(1, many);
	static usb_interface_list lists[4]
		= { sLists[0], sLists[1], sLists[0], sLists[1] };
	sConfiguration.interface = lists;
	sConfiguration.interface_count = 4;
	uint32 cookie = 1;
	get_next_usb_device(&cookie, &guarded.device);
	bool intact = true;
	for (size_t i = 0; i < sizeof(guarded.after); i++)
		intact &= guarded.after[i] == 0x5a;
	check(guarded.device.endpoints_max == USB_MAX_EP_UNITS && intact,
		"a device with 64 endpoints");

	return sFailures == 0 ? 0 : 1;
}
