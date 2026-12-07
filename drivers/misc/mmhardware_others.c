// SPDX-License-Identifier: GPL-2.0-only
#include <linux/init.h>
#include <linux/module.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/string.h>
#include <linux/mmhardware_others.h>

static ssize_t mm_register_show(struct kobject *dev,
				struct kobj_attribute *a, char *buf)
{
	struct mm_other_info *mi = container_of(a, struct mm_other_info, k_attr);

	switch (mi->mm_id) {
	case MM_HW_HAPTIC_1:
	case MM_HW_HAPTIC_2:
	case MM_HW_AS:
		if (!mi->on_register)
			pr_info("%s: 0x%x is not registered\n", __func__, mi->mm_id);
		return sysfs_emit(buf, "%d\n", mi->on_register);
	default:
		break;
	}
	return 0;
}

static ssize_t mm_register_store(struct kobject *dev,
				 struct kobj_attribute *a,
				 const char *buf, size_t count)
{
	return count;
}

MM_OTHER_INFO(MM_HW_HAPTIC_1, haptic1);
MM_OTHER_INFO(MM_HW_HAPTIC_2, haptic2);
MM_OTHER_INFO(MM_HW_AS, audioswitch);

static struct attribute *mm_attrs[] = {
	&haptic1_info.k_attr.attr,
	&haptic2_info.k_attr.attr,
	&audioswitch_info.k_attr.attr,
	NULL,
};

static const struct attribute_group mm_attr_group = {
	.attrs = mm_attrs,
};

static struct kobject *mm_sysfs_kobj;

static int __init mmhardware_others_init(void)
{
	int err;

	/* create /sys/others */
	mm_sysfs_kobj = kobject_create_and_add(MM_HARDWARE_SYSFS_OTHERS_FOLDER,
					       kernel_kobj->parent);
	if (!mm_sysfs_kobj) {
		pr_err("mmhardware_others: failed to create kobj\n");
		return -ENOMEM;
	}

	err = sysfs_create_group(mm_sysfs_kobj, &mm_attr_group);
	if (err) {
		pr_err("mmhardware_others: failed to create sysfs group: %d\n", err);
		kobject_put(mm_sysfs_kobj);
		mm_sysfs_kobj = NULL;
		return err;
	}

	return 0;
}

static void __exit mmhardware_others_exit(void)
{
	if (mm_sysfs_kobj) {
		sysfs_remove_group(mm_sysfs_kobj, &mm_attr_group);
		kobject_put(mm_sysfs_kobj);
		mm_sysfs_kobj = NULL;
	}
}

int register_otherkobj_under_mmsysfs(enum mm_other_hardware_id mm_id,
				     const char *name)
{
	int iter = 0;
	struct attribute *a;

	if (!name) {
		pr_err("%s: device_name is empty\n", __func__);
		return -2;
	}

	while ((a = mm_attrs[iter++]) != NULL) {
		struct kobj_attribute *mi_attr =
			container_of(a, struct kobj_attribute, attr);
		struct mm_other_info *mi =
			container_of(mi_attr, struct mm_other_info, k_attr);

		if (mm_id == mi->mm_id) {
			if (mi->on_register) {
				pr_info("%s: device(id:%d name:%s) has already registered\n",
					__func__, mi->mm_id, name);
				return -4;
			}
			mi->on_register = 1;
			return 0;
		}
	}

	pr_err("%s: Can't find correct hardware_id: 0x%x\n", __func__, mm_id);
	return -3;
}
EXPORT_SYMBOL(register_otherkobj_under_mmsysfs);

module_init(mmhardware_others_init);
module_exit(mmhardware_others_exit);
MODULE_DESCRIPTION("Xiaomi mmhardware others sysfs detection");
MODULE_LICENSE("GPL");
