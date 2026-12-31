/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One graphics card, as DRM and its drivers see it. Linux's drm_device.h has no
 * free licence, so this is R5's own: every field is here because an MIT file of
 * Linux 7.3 (i915, amdgpu, TTM or the shared DRM files) uses it, and has the
 * type that those files give it. A new version of Linux can need a new field;
 * the compiler says so.
 */
#ifndef R5_DRM_DEVICE_H
#define R5_DRM_DEVICE_H


#include <drm/drm_mode_config.h>


struct dentry;
struct drm_driver;
struct drm_master;
struct drm_minor;
struct drm_vblank_crtc;
struct drm_vma_offset_manager;


/*	What can help a card that hangs. More than one can be said at once; the
	words for them are in drm_get_wedge_recovery(). */
#define DRM_WEDGE_RECOVERY_NONE			BIT(0)
#define DRM_WEDGE_RECOVERY_REBIND		BIT(1)
#define DRM_WEDGE_RECOVERY_BUS_RESET	BIT(2)
#define DRM_WEDGE_RECOVERY_VENDOR		BIT(3)


/* the program that hung it */
struct drm_wedge_task_info {
	pid_t	pid;
	char	comm[TASK_COMM_LEN];
};


/* of a computer with two cards that turns one off; a new device is on */
enum switch_power_state {
	DRM_SWITCH_POWER_ON = 0,
	DRM_SWITCH_POWER_OFF,
	DRM_SWITCH_POWER_CHANGING,
	DRM_SWITCH_POWER_DYNAMIC_OFF
};


struct drm_device {
	struct kref					ref;
	struct device*				dev;
	/* the one that reaches memory, when that is not dev */
	struct device*				dma_dev;
	const struct drm_driver*	driver;
	/* DRIVER_*: what this card can do of what the driver can */
	u32							driver_features;
	int							if_version;
	char*						unique;
	bool						registered;
	bool						unplugged;
	enum switch_power_state		switch_power_state;

	/* what goes with the device; see drm_managed.h */
	struct {
		struct list_head		resources;
		spinlock_t				lock;
		void*					final_kfree;
	} managed;

	/* the ways in */
	struct drm_minor*			primary;
	struct drm_minor*			render;
	struct drm_minor*			accel;
	struct dentry*				debugfs_root;

	/* who has it open */
	atomic_t					open_count;
	struct mutex				filelist_mutex;
	struct list_head			filelist;
	struct list_head			filelist_internal;
	struct mutex				master_mutex;
	struct drm_master*			master;
	struct mutex				clientlist_mutex;
	struct list_head			clientlist;
	struct list_head			client_sysrq_list;

	/* buffers: their names, their places in mmap() and their pages */
	struct mutex				object_name_lock;
	struct idr					object_name_idr;
	struct drm_vma_offset_manager*	vma_offset_manager;
	struct inode*				anon_inode;
	struct vfsmount*			huge_mnt;
	struct mutex				gem_lru_mutex;

	/* the screen */
	struct drm_mode_config		mode_config;
	unsigned int				num_crtcs;
	struct drm_vblank_crtc*		vblank;
	bool						vblank_disable_immediate;
	u32							max_vblank_count;
	spinlock_t					vbl_lock;
	spinlock_t					vblank_time_lock;
	struct list_head			vblank_event_list;
	/* the events of every open file, too */
	spinlock_t					event_lock;
	/* always NULL: a text console of Linux on the screen */
	struct drm_fb_helper*		fb_helper;
	/* R5's: a screen came or went. Called in a thread that may wait. */
	void						(*lx_screens_changed)(struct drm_device* device);
};


void drm_dev_set_dma_dev(struct drm_device* dev, struct device* dma_dev);


static inline struct device*
drm_dev_dma_dev(struct drm_device* dev)
{
	return dev->dma_dev != NULL ? dev->dma_dev : dev->dev;
}


#endif	/* R5_DRM_DEVICE_H */
