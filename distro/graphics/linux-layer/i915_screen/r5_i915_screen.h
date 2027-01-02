/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What i915's screen code uses and nothing else of the layer needs. Written from
 * how the MIT files of i915 use it. r5_i915_config.h brings it into every file of
 * the i915 that has the screens.
 */
#ifndef R5_I915_SCREEN_H
#define R5_I915_SCREEN_H


#include <linux/backlight.h>
#include <linux/i2c.h>
#include <linux/pci.h>
#include <linux/seq_file.h>
#include <linux/sort.h>
#include <linux/uaccess.h>


/* The headers of the screen code are for two drivers, and this is i915. */
#define I915

/* the firmware's tables, among them the one that describes the panel */
#define CONFIG_ACPI	1
#define CONFIG_BACKLIGHT_CLASS_DEVICE	1
#define CONFIG_DRM_PANEL	1

/* start_card() gives some of the settings another value than Linux does */
#undef module_param_named_unsafe
#define module_param_named_unsafe(name, variable, type, perm) \
	__typeof__(variable)* const r5_i915_setting_##name = &(variable)

#define EREMOTE		66
#define KERN_CONT	""


/* #pragma mark - numbers */

#define U64_C(number)	number##ULL
#define abs_diff(a, b)	((a) > (b) ? (a) - (b) : (b) - (a))
#define in_range(value, start, count) \
	((u64)(value) - (u64)(start) < (u64)(count))
#define in_range32(value, start, count) \
	((u32)((u32)(value) - (u32)(start)) < (u32)(count))
#define DIV64_U64_ROUND_CLOSEST(n, d) \
	(((u64)(n) + (u64)(d) / 2) / (u64)(d))
#define WARN_RATELIMIT(condition, ...)	WARN_ONCE(condition, __VA_ARGS__)


/* the largest number whose square is not more than "value" */
static inline unsigned long
int_sqrt(unsigned long value)
{
	unsigned long root = 0;
	int bit;

	for (bit = BITS_PER_LONG / 2 - 1; bit >= 0; bit--) {
		const unsigned long next = root | 1ul << bit;

		if (next * next <= value)
			root = next;
	}
	return root;
}


/* "times" times itself */
static inline u64
int_pow(u64 base, unsigned int times)
{
	u64 result = 1;

	while (times-- > 0)
		result *= base;
	return result;
}


/* The logarithm with base 10, in 1/2^24. i915 only asks how many digits a number
 * has, so what comes after the point is 0. */
static inline unsigned int
intlog10(u32 value)
{
	unsigned int digits = 0;

	for (; value >= 10; value /= 10)
		digits++;
	return digits << 24;
}


/* whether "a" has no bit that "b" does not have */
static inline bool
bitmap_subset(const unsigned long* a, const unsigned long* b, unsigned int bits)
{
	unsigned int bit;

	for_each_set_bit(bit, a, bits) {
		if (!test_bit(bit, b))
			return false;
	}
	return true;
}


/* the bits of "a" that "b" does not have; whether there are any */
static inline bool
bitmap_andnot(unsigned long* to, const unsigned long* a, const unsigned long* b,
	unsigned int bits)
{
	unsigned int bit;
	bool any = false;

	for (bit = 0; bit < bits; bit++) {
		const bool one = test_bit(bit, a) && !test_bit(bit, b);

		__assign_bit(bit, to, one);
		any |= one;
	}
	return any;
}


/* linux/sort.h; the lists that i915 sorts are short */
static inline void
sort_r(void* base, size_t count, size_t size,
	int (*compare)(const void* a, const void* b, const void* data),
	void (*swap)(void* a, void* b, int size, const void* data),
	const void* data)
{
	u8* list = base;
	size_t i, j, k;

	for (i = 1; i < count; i++) {
		for (j = i; j > 0; j--) {
			u8* one = list + (j - 1) * size;
			u8* two = one + size;

			if (compare(one, two, data) <= 0)
				break;
			for (k = 0; k < size; k++) {
				const u8 byte = one[k];

				one[k] = two[k];
				two[k] = byte;
			}
		}
	}
}


#define str_plural(count)	((count) == 1 ? "" : "s")
#define seq_buf_puts(buffer, text)	seq_buf_printf(buffer, "%s", text)


/* The words of a person who turns something on or off in a file of debugfs, and
 * there are no such files. */
#define kstrtobool(text, _value)	((void)(text), (void)(_value), -EINVAL)
#define kstrtobool_from_user(text, size, _value) \
	((void)(text), (void)(size), (void)(_value), -EINVAL)
#define DEFINE_SHOW_STORE_ATTRIBUTE(name) \
	static ssize_t __maybe_unused \
	name##_lx_write(struct file* file, const char __user* text, size_t size, \
		loff_t* _place) \
	{ \
		return name##_write(file, text, size, _place); \
	} \
	DEFINE_SHOW_ATTRIBUTE(name)
#define DEFINE_DEBUGFS_ATTRIBUTE	DEFINE_SIMPLE_ATTRIBUTE
#define debugfs_create_file_unsafe	debugfs_create_file
#define seq_buf_clear(buffer) \
	((void)((buffer)->lx_used = 0, (buffer)->lx_text[0] = '\0'))


/* the last user goes while "lock" is held; "release" lets go of it */
static inline int
kref_put_lock(struct kref* kref, void (*release)(struct kref* kref),
	spinlock_t* lock)
{
	if (!atomic_dec_and_lock(&kref->refcount.refs, lock))
		return 0;
	release(kref);
	return 1;
}


/* Only for Valleyview, which this driver does not start. */
#define cpu_latency_qos_request_active(request)	((void)(request), false)


/* #pragma mark - other devices on the bus */

#define PCI_CLASS_BRIDGE_HOST	0x0600
#define PCI_CLASS_BRIDGE_ISA	0x0601
#define PCI_BRIDGE_CONTROL	0x3e
#define PCI_BRIDGE_CTL_VGA	0x08
/* the computer that QEMU makes up */
#define PCI_SUBVENDOR_ID_REDHAT_QUMRANET	0x1af4
#define PCI_SUBDEVICE_ID_QEMU	0x1100

#define LX_PCI_BUS_ACCESS(name, type, call) \
static inline int \
pci_bus_##name(struct pci_bus* bus, unsigned int function, int where, \
	type value) \
{ \
	struct pci_dev* device = pci_get_domain_bus_and_slot(bus->domain_nr, \
		bus->number, function); \
	int status = -ENODEV; \
\
	if (device != NULL) \
		status = call(device, where, value); \
	pci_dev_put(device); \
	return status; \
}


LX_PCI_BUS_ACCESS(read_config_byte, u8*, pci_read_config_byte)
LX_PCI_BUS_ACCESS(read_config_word, u16*, pci_read_config_word)
LX_PCI_BUS_ACCESS(write_config_byte, u8, pci_write_config_byte)
#undef LX_PCI_BUS_ACCESS


/* whether one of these is in the computer */
static inline int
pci_dev_present(const struct pci_device_id* list)
{
	for (; list->vendor != 0; list++) {
		struct pci_dev* device = pci_get_device(list->vendor, list->device,
			NULL);

		if (device != NULL) {
			pci_dev_put(device);
			return 1;
		}
	}
	return 0;
}


/* The old ports of VGA. Outside the kernel there are none. */
#ifdef _KERNEL_MODE
static inline u8
inb(u16 port)
{
	u8 value;

	__asm__ volatile("inb %w1, %b0" : "=a" (value) : "Nd" (port));
	return value;
}


static inline void
outb(u8 value, u16 port)
{
	__asm__ volatile("outb %b0, %w1" : : "a" (value), "Nd" (port));
}


#else
#	define inb(port)			((void)(port), (u8)0xff)
#	define outb(value, port)	((void)(value), (void)(port))
#endif

/* video/vga.h: the ports of VGA and their bits that i915 uses */
#define VGA_IS0_R		0x3c2
#define VGA_MIS_R		0x3cc
#define VGA_MIS_W		0x3c2
#define VGA_MIS_COLOR	0x01
#define VGA_MIS_ENB_MEM_ACCESS	0x02
#define VGA_SEQ_I		0x3c4
#define VGA_SEQ_D		0x3c5
#define VGA_SR01_SCREEN_OFF	0x20

/* #pragma mark - sound (r5_i915_sound.c) */

/*	Only i915's part for sound is used. The others, for protected films, have nobody
	to talk to, and i915 goes on without them. */
struct device;
struct component_ops;
int r5_i915_sound_add(struct device* device, const struct component_ops* part);
void r5_i915_sound_remove(struct device* device, const struct component_ops* part);
#undef component_add_typed
#define component_add_typed(device, operations, type) \
	((type) == I915_COMPONENT_AUDIO ? r5_i915_sound_add(device, operations) : -ENODEV)
#undef component_del
#define component_del(device, operations)	r5_i915_sound_remove(device, operations)

/*	IntelScreen.cpp tells the sound driver when the card sleeps, and Haiku has no order
	between two drivers. What this gives is only compared with NULL. */
#undef device_link_add
#define device_link_add(user, supplier, flags)	((void)(user), (void*)(supplier))
#define device_link_remove(user, supplier)	((void)(user), (void)(supplier))


/* #pragma mark - a bus of two wires */

/* go on without a new start; only for screens of laptops from before 2005 */
#define I2C_M_NOSTART	0x4000

static inline void
i2c_lock_bus(struct i2c_adapter* bus, unsigned int flags)
{
	if (bus->lock_ops != NULL)
		bus->lock_ops->lock_bus(bus, flags);
	else
		mutex_lock(&bus->lx_lock);
}


static inline int
i2c_trylock_bus(struct i2c_adapter* bus, unsigned int flags)
{
	return bus->lock_ops != NULL ? bus->lock_ops->trylock_bus(bus, flags)
		: mutex_trylock(&bus->lx_lock);
}


static inline void
i2c_unlock_bus(struct i2c_adapter* bus, unsigned int flags)
{
	if (bus->lock_ops != NULL)
		bus->lock_ops->unlock_bus(bus, flags);
	else
		mutex_unlock(&bus->lx_lock);
}


/* no other driver has a light behind a panel */
#define backlight_device_get_by_name(name) \
	((void)(name), (struct backlight_device*)NULL)

#define I2C_NAME_SIZE	sizeof(((struct i2c_adapter*)NULL)->name)
/* the caller has the lock of the bus; SDVO, cards from before 2013 */
#define __i2c_transfer(bus, messages, count) \
	(bus)->algo->master_xfer(bus, messages, count)


/* #pragma mark - the names of the computer (r5_system.h: never read) */

#define DMI_BOARD_VENDOR	8
#define DMI_BOARD_NAME		9
#define DMI_PRODUCT_VERSION	6
#define DMI_PRODUCT_SKU		10
#define DMI_BIOS_DATE		11
#define DMI_EXACT_MATCH		DMI_MATCH


/* #pragma mark - what the firmware tells about lids and keys (acpi/video.h) */

/*	R5 has these from its own ACPI drivers, and does not hand them to i915. */
struct acpi_bus_event {
	const char* device_class;
	u32 type;
	u32 data;
};
#define ACPI_VIDEO_CLASS	"video"
#define register_acpi_notifier(block)	((void)(block), 0)
#define unregister_acpi_notifier(block)	((void)(block), 0)
enum acpi_backlight_type {
	acpi_backlight_native = 1
};
/* i915 sets the light behind the panel itself */
#define acpi_video_get_backlight_type()	acpi_backlight_native
#define acpi_video_unregister()	do { } while (0)


/* #pragma mark - a light behind the panel on a chip beside the card (pwm.h) */

/*	Only on tablets with a panel on DSI, which are left out (r5_i915_absent.c). */
struct pwm_device;
struct pwm_state {
	u64 period;
	bool enabled;
};
#define pwm_get(device, name) \
	((void)(device), (struct pwm_device*)ERR_PTR(-ENODEV))
#define pwm_is_enabled(light)	((void)(light), false)
#define pwm_put(light)	((void)(light))
#define pwm_get_state(light, state) \
	((void)(light), (void)memset(state, 0, sizeof(*(state))))
#define pwm_get_relative_duty_cycle(state, scale) \
	((void)(state), (void)(scale), 0)
#define pwm_set_relative_duty_cycle(state, duty, scale) \
	((void)(state), (void)(duty), (void)(scale), 0)
#define pwm_apply_might_sleep(light, state) \
	((void)(light), (void)(state), -ENODEV)


/* #pragma mark - left out: panels on DSI (drm/drm_mipi_dsi.h) */

/*	The types that intel_dsi.h names. No such panel starts (r5_i915_absent.c). */
enum mipi_dsi_pixel_format {
	MIPI_DSI_FMT_RGB888
};
struct mipi_dsi_device;
struct mipi_dsi_host_ops;
struct mipi_dsi_host {
	int lx_unused;
};
#define mipi_dsi_picture_parameter_set(panel, set) \
	((void)(panel), (void)(set))
#define mipi_dsi_compression_mode(panel, on)	((void)(panel), (void)(on))


/* #pragma mark - left out: protected films (drm/intel/i915_hdcp_interface.h) */

enum hdcp_wired_protocol {
	HDCP_PROTOCOL_HDMI = 1
};
struct hdcp_port_data {
	void* streams;		/* always NULL; intel_ddi.c frees it */
};


#endif	/* R5_I915_SCREEN_H */
