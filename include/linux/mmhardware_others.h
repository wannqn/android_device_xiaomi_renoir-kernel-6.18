/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __MMHARDWARE_OTHERS_H__
#define __MMHARDWARE_OTHERS_H__

#include <linux/kobject.h>
#include <linux/stringify.h>

#define MM_HARDWARE_SYSFS_OTHERS_FOLDER           "others"
#define MM_HARDWARE_SYSFS_AUDIOSWITCH_FOLDER      "audioswitch"
#define MM_HARDWARE_SYSFS_HAPTIC_1_FOLDER         "haptic1"
#define MM_HARDWARE_SYSFS_HAPTIC_2_FOLDER         "haptic2"

enum mm_other_hardware_id {
	MM_HW_AS            = 0x800,
	MM_HW_HAPTIC_1      = 0x1000,
	MM_HW_HAPTIC_2      = 0x2000
};

struct mm_other_info {
	struct kobj_attribute k_attr;
	enum mm_other_hardware_id mm_id;
	int on_register;
};

#define __MMHW_OTHER(_id, _mm_name) {				\
	.k_attr = {						\
		.attr = {					\
			.name = __stringify(_mm_name),		\
			.mode = 0644,				\
		},						\
		.show  = mm_register_show,			\
		.store = mm_register_store,			\
	},							\
	.mm_id = _id,						\
	.on_register = 0,					\
}

#define MM_OTHER_INFO(_id, _mm_name)				\
	static struct mm_other_info _mm_name##_info = __MMHW_OTHER(_id, _mm_name)

#if IS_ENABLED(CONFIG_MMHARDWARE_OTHER_DETECTION)
int register_otherkobj_under_mmsysfs(enum mm_other_hardware_id mm_id,
				     const char *name);
#else
static inline int register_otherkobj_under_mmsysfs(
		enum mm_other_hardware_id mm_id, const char *name)
{
	return 0;
}
#endif

#endif /* __MMHARDWARE_OTHERS_H__ */
