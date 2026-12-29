/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What only code for a screen asks of Linux. Written from how the MIT files of
 * DRM and of AMD's Display Core use it.
 */
#ifndef R5_SCREEN_H
#define R5_SCREEN_H


struct drm_connector;


/* #pragma mark - the light behind a built-in panel (linux/backlight.h) */

/*	Linux shows it in sysfs. R5 has no such file: the driver makes the device, and
	R5's part of the driver calls its functions. */
enum backlight_type {
	BACKLIGHT_RAW = 1
};

enum backlight_scale {
	BACKLIGHT_SCALE_LINEAR = 1,
	BACKLIGHT_SCALE_NON_LINEAR
};

#define BACKLIGHT_POWER_ON	0
#define BACKLIGHT_POWER_OFF	4

struct backlight_properties {
	int brightness;
	int max_brightness;
	int power;
	enum backlight_type type;
	enum backlight_scale scale;
};

struct backlight_device;

struct backlight_ops {
	/* the driver is called when the computer sleeps; see "Sleep" in the design */
	unsigned int options;
#define BL_CORE_SUSPENDRESUME	1
	int (*update_status)(struct backlight_device* light);
	int (*get_brightness)(struct backlight_device* light);
};

struct backlight_device {
	struct backlight_properties props;
	struct device dev;		/* only for its counter; nothing is in it */
	const struct backlight_ops* ops;
	void* lx_data;
};

#define bl_get_data(light)	((light)->lx_data)


static inline struct backlight_device*
backlight_device_register(const char* name, struct device* parent, void* data,
	const struct backlight_ops* ops, const struct backlight_properties* props)
{
	struct backlight_device* light = kzalloc(sizeof(*light), GFP_KERNEL);

	if (light == NULL)
		return ERR_PTR(-ENOMEM);
	light->props = *props;
	light->ops = ops;
	light->lx_data = data;
	return light;
}


static inline void
backlight_device_unregister(struct backlight_device* light)
{
	kfree(light);
}


static inline int
backlight_update_status(struct backlight_device* light)
{
	return light->ops->update_status(light);
}


static inline bool
backlight_is_blank(const struct backlight_device* light)
{
	return light->props.power != BACKLIGHT_POWER_ON;
}


static inline int
backlight_get_brightness(const struct backlight_device* light)
{
	return backlight_is_blank(light) ? 0 : light->props.brightness;
}


static inline int
backlight_set_power(struct backlight_device* light, int power)
{
	if (light == NULL)
		return 0;
	light->props.power = power;
	return backlight_update_status(light);
}


#define backlight_enable(light) \
	backlight_set_power(light, BACKLIGHT_POWER_ON)
#define backlight_disable(light) \
	backlight_set_power(light, BACKLIGHT_POWER_OFF)
/* only drivers for a panel alone use this one */
#define devm_backlight_device_register(device, name, parent, data, ops, props) \
	((void)(ops), (void)(props), (struct backlight_device*)ERR_PTR(-ENODEV))

/* the graphics driver sets the light itself, not the firmware through ACPI */
#define acpi_video_backlight_use_native()	true
#define acpi_video_register_backlight()		do { } while (0)
#define ACPI_VIDEO_DISPLAY_LCD	2
#define acpi_video_get_edid(device, type, id, _edid) \
	((void)(device), (void)(_edid), -ENODEV)


/* #pragma mark - how a chip between the card and the screen wants the picture */

/*	linux/media-bus-format.h. R5 has no driver for such a chip (drm_bridge.c), so
	these numbers never leave DRM and only have to differ. */
enum {
	MEDIA_BUS_FMT_FIXED = 1,
	MEDIA_BUS_FMT_RGB888_1X24,
	MEDIA_BUS_FMT_RGB101010_1X30,
	MEDIA_BUS_FMT_RGB121212_1X36,
	MEDIA_BUS_FMT_RGB161616_1X48,
	MEDIA_BUS_FMT_YUV8_1X24,
	MEDIA_BUS_FMT_YUV10_1X30,
	MEDIA_BUS_FMT_YUV12_1X36,
	MEDIA_BUS_FMT_YUV16_1X48,
	MEDIA_BUS_FMT_UYVY8_1X16,
	MEDIA_BUS_FMT_VYUY8_1X16,
	MEDIA_BUS_FMT_YUYV8_1X16,
	MEDIA_BUS_FMT_YVYU8_1X16,
	MEDIA_BUS_FMT_UYVY10_1X20,
	MEDIA_BUS_FMT_YUYV10_1X20,
	MEDIA_BUS_FMT_VYUY10_1X20,
	MEDIA_BUS_FMT_YVYU10_1X20,
	MEDIA_BUS_FMT_UYVY12_1X24,
	MEDIA_BUS_FMT_VYUY12_1X24,
	MEDIA_BUS_FMT_YUYV12_1X24,
	MEDIA_BUS_FMT_YVYU12_1X24,
	MEDIA_BUS_FMT_UYYVYY8_0_5X24,
	MEDIA_BUS_FMT_UYYVYY10_0_5X30,
	MEDIA_BUS_FMT_UYYVYY12_0_5X36,
	MEDIA_BUS_FMT_UYYVYY16_0_5X48
};


/*	The time of one dot of a clock in kHz, in picoseconds (linux/fb.h). DRM only
	compares two of them. */
#define KHZ2PICOS(clock)	(1000000000ul / (clock))


/* #pragma mark - text in a piece of memory (linux/seq_buf.h) */

struct seq_buf {
	char* lx_text;
	size_t lx_size;
	size_t lx_used;
};

#define DECLARE_SEQ_BUF(name, size) \
	char name##_lx_text[size] = ""; \
	struct seq_buf name = { name##_lx_text, size, 0 }
#define seq_buf_str(buffer)		((const char*)(buffer)->lx_text)
#define seq_buf_has_overflowed(buffer) \
	((buffer)->lx_used >= (buffer)->lx_size)
#define seq_buf_printf(buffer, ...) do { \
	struct seq_buf* __buffer = (buffer); \
	if (!seq_buf_has_overflowed(__buffer)) { \
		__buffer->lx_used += snprintf(__buffer->lx_text + __buffer->lx_used, \
			__buffer->lx_size - __buffer->lx_used, __VA_ARGS__); \
	} \
} while (0)


/* #pragma mark - not here */

/* a television tells other devices to turn on (media/cec-notifier.h) */
struct cec_notifier;
struct cec_connector_info;
#define cec_notifier_phys_addr_invalidate(notifier)	((void)(notifier))
#define cec_notifier_set_phys_addr(notifier, address) \
	((void)(notifier), (void)(address))
#define cec_notifier_conn_unregister(notifier)	((void)(notifier))
#define cec_notifier_conn_register(device, port, info) \
	((void)(device), (void)(info), (struct cec_notifier*)NULL)
#define cec_fill_conn_info_from_drm(info, connector) \
	((void)(connector), memset(info, 0, sizeof(*(info))))

/* a screen described by the firmware, and its driver for sound */
struct fwnode_handle {
	struct fwnode_handle* secondary;
};
#define fwnode_handle_put(node)		((void)(node))
/* the firmware describes no screen of a graphics card (drm_panel.c) */
#define fwnode_find_reference(node, name, index) \
	((void)(node), (void)(index), (struct fwnode_handle*)ERR_PTR(-ENOENT))
#define fwnode_device_is_available(node)	((void)(node), false)
#define device_property_present(device, name)	((void)(device), false)
#define platform_device_unregister(device)	((void)(device))

/* Linux's own tests of a driver see more of it (kunit/visibility.h) */
#define EXPORT_SYMBOL_IF_KUNIT(name)	EXPORT_SYMBOL(name)
#define VISIBLE_IF_KUNIT				static

/* a trace of the start of a picture (drm_trace.h) */
#define trace_drm_vblank_event(pipe, number, time, precise) \
	((void)(precise))
#define trace_drm_vblank_event_queued(file, pipe, number)	do { } while (0)
#define trace_drm_vblank_event_delivered(file, pipe, number)	do { } while (0)

#define usleep_range_state(min, max, state) \
	((void)(state), usleep_range(min, max))

/* the words that a person can give Linux at its start, for one screen */
#define video_get_options(name)		((void)(name), (const char*)NULL)
/* Linux is writing why it stopped; R5's kernel does that without the driver */
#define oops_in_progress		0
#define might_fault()			might_sleep()


#endif	/* R5_SCREEN_H */
