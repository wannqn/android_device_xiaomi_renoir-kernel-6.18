// SPDX-License-Identifier: GPL-2.0-only
/*
 * Legacy devfreq sysfs compatibility bridge for Qualcomm bus_dcvs.
 *
 * Older userspace (5.4-era Perf HAL and init.kernel.post_boot-shima.sh)
 * controls DDR, LLCC and L3 frequency floors and bw_hwmon tunables through
 * /sys/devices/platform/soc/<name>/devfreq/<name> (and /sys/class/devfreq).
 * Expose those nodes backed by qcom_dcvs slow-path voting and live bwmon
 * sysfs forwarding so memory boosts and post_boot tuning work natively on 6.18.
 */

#define pr_fmt(fmt) "qcom-dcvs-compat: " fmt

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/devfreq.h>
#include <linux/mutex.h>
#include <linux/pm_opp.h>
#include <linux/slab.h>
#include <linux/sysfs.h>
#include <soc/qcom/dcvs.h>
#include "dcvs_private.h"

struct dcvs_compat_spec {
	const char		*dev_name;
	const char		*voter_name;
	enum dcvs_hw_type	hw_type;
	bool			use_mbps;
	bool			has_bw_hwmon;
};

static const struct dcvs_compat_spec compat_specs[] = {
	{
		.dev_name	= "soc:qcom,cpu-llcc-ddr-bw",
		.voter_name	= "devfreq-ddr-bw",
		.hw_type	= DCVS_DDR,
		.use_mbps	= true,
		.has_bw_hwmon	= true,
	},
	{
		.dev_name	= "soc:qcom,cpu-cpu-llcc-bw",
		.voter_name	= "devfreq-llcc-bw",
		.hw_type	= DCVS_LLCC,
		.use_mbps	= true,
		.has_bw_hwmon	= true,
	},
	{
		.dev_name	= "18590100.qcom,cpu0-cpu-l3-lat",
		.voter_name	= "devfreq-l3-cpu0",
		.hw_type	= DCVS_L3,
		.use_mbps	= false,
		.has_bw_hwmon	= false,
	},
	{
		.dev_name	= "18590100.qcom,cpu4-cpu-l3-lat",
		.voter_name	= "devfreq-l3-cpu4",
		.hw_type	= DCVS_L3,
		.use_mbps	= false,
		.has_bw_hwmon	= false,
	},
	{
		.dev_name	= "18590100.qcom,cpu7-cpu-l3-lat",
		.voter_name	= "devfreq-l3-cpu7",
		.hw_type	= DCVS_L3,
		.use_mbps	= false,
		.has_bw_hwmon	= false,
	},
};

struct dcvs_compat_dev {
	struct device			dev;
	struct devfreq			*df;
	struct devfreq_dev_profile	profile;
	struct dcvs_hw			*hw;
	const char			*voter_name;
	unsigned long			*devfreq_table;
	u32				table_len;
	u32				last_vote_khz;
	bool				use_mbps;
	bool				voter_registered;
};

#define to_dcvs_compat_dev(d) container_of(d, struct dcvs_compat_dev, dev)

static DEFINE_MUTEX(bwmon_kobj_lock);
static struct kobject *bwmon_kobjs[NUM_DCVS_HW_TYPES];

void qcom_dcvs_register_bwmon_kobj(enum dcvs_hw_type hw_type,
				   struct kobject *kobj)
{
	if (hw_type >= NUM_DCVS_HW_TYPES)
		return;

	mutex_lock(&bwmon_kobj_lock);
	bwmon_kobjs[hw_type] = kobj;
	mutex_unlock(&bwmon_kobj_lock);
}
EXPORT_SYMBOL_GPL(qcom_dcvs_register_bwmon_kobj);

static unsigned long khz_to_devfreq_unit(u32 khz, u32 width, bool use_mbps)
{
	if (use_mbps)
		return ((u64)khz * width * 1000ULL) >> 20;

	return (unsigned long)khz * 1000UL;
}

static struct attribute *find_kobj_attr(struct kobject *kobj, const char *name)
{
	const struct attribute_group **groups;
	struct attribute *const *attrs;
	int g, i;

	if (!kobj || !kobj->ktype || !kobj->ktype->default_groups)
		return NULL;

	groups = kobj->ktype->default_groups;
	for (g = 0; groups[g]; g++) {
		attrs = groups[g]->attrs;
		if (!attrs)
			continue;
		for (i = 0; attrs[i]; i++) {
			if (!strcmp(attrs[i]->name, name))
				return attrs[i];
		}
	}

	return NULL;
}

static ssize_t bw_hwmon_attr_show(struct device *dev,
				  struct device_attribute *attr, char *buf)
{
	struct dcvs_compat_dev *cdev = to_dcvs_compat_dev(dev->parent);
	struct kobject *kobj;
	struct attribute *target;
	ssize_t ret = -ENODEV;

	mutex_lock(&bwmon_kobj_lock);
	kobj = bwmon_kobjs[cdev->hw->type];
	if (kobj && kobj->ktype && kobj->ktype->sysfs_ops &&
	    kobj->ktype->sysfs_ops->show) {
		target = find_kobj_attr(kobj, attr->attr.name);
		if (target)
			ret = kobj->ktype->sysfs_ops->show(kobj, target, buf);
	}
	mutex_unlock(&bwmon_kobj_lock);

	return ret;
}

static ssize_t bw_hwmon_attr_store(struct device *dev,
				   struct device_attribute *attr,
				   const char *buf, size_t count)
{
	struct dcvs_compat_dev *cdev = to_dcvs_compat_dev(dev->parent);
	struct kobject *kobj;
	struct attribute *target;
	ssize_t ret = -ENODEV;

	mutex_lock(&bwmon_kobj_lock);
	kobj = bwmon_kobjs[cdev->hw->type];
	if (kobj && kobj->ktype && kobj->ktype->sysfs_ops &&
	    kobj->ktype->sysfs_ops->store) {
		target = find_kobj_attr(kobj, attr->attr.name);
		if (target)
			ret = kobj->ktype->sysfs_ops->store(kobj, target,
							    buf, count);
	}
	mutex_unlock(&bwmon_kobj_lock);

	return ret;
}

#define BW_HWMON_COMPAT_ATTR(_name) \
	static struct device_attribute dev_attr_bw_##_name = \
		__ATTR(_name, 0644, bw_hwmon_attr_show, bw_hwmon_attr_store)

BW_HWMON_COMPAT_ATTR(mbps_zones);
BW_HWMON_COMPAT_ATTR(sample_ms);
BW_HWMON_COMPAT_ATTR(io_percent);
BW_HWMON_COMPAT_ATTR(hist_memory);
BW_HWMON_COMPAT_ATTR(hyst_length);
BW_HWMON_COMPAT_ATTR(hyst_trigger_count);
BW_HWMON_COMPAT_ATTR(down_thres);
BW_HWMON_COMPAT_ATTR(guard_band_mbps);
BW_HWMON_COMPAT_ATTR(up_scale);
BW_HWMON_COMPAT_ATTR(idle_mbps);

static struct attribute *bw_hwmon_compat_attrs[] = {
	&dev_attr_bw_mbps_zones.attr,
	&dev_attr_bw_sample_ms.attr,
	&dev_attr_bw_io_percent.attr,
	&dev_attr_bw_hist_memory.attr,
	&dev_attr_bw_hyst_length.attr,
	&dev_attr_bw_hyst_trigger_count.attr,
	&dev_attr_bw_down_thres.attr,
	&dev_attr_bw_guard_band_mbps.attr,
	&dev_attr_bw_up_scale.attr,
	&dev_attr_bw_idle_mbps.attr,
	NULL,
};

static const struct attribute_group bw_hwmon_compat_group = {
	.name	= "bw_hwmon",
	.attrs	= bw_hwmon_compat_attrs,
};

static const struct attribute_group *bw_hwmon_compat_groups[] = {
	&bw_hwmon_compat_group,
	NULL,
};

static int dcvs_compat_target(struct device *dev, unsigned long *freq, u32 flags)
{
	struct dcvs_compat_dev *cdev = to_dcvs_compat_dev(dev);
	struct dcvs_hw *hw = cdev->hw;
	struct dcvs_freq vote = {
		.hw_type = hw->type,
	};
	u32 target_khz = 0;
	int i, ret;

	if (*freq <= cdev->devfreq_table[0]) {
		*freq = cdev->devfreq_table[0];
		target_khz = 0;
	} else if (flags & DEVFREQ_FLAG_LEAST_UPPER_BOUND) {
		for (i = cdev->table_len - 1; i >= 0; i--) {
			if (cdev->devfreq_table[i] <= *freq)
				break;
		}
		if (i < 0)
			i = 0;
		*freq = cdev->devfreq_table[i];
		target_khz = (i == 0) ? 0 : hw->freq_table[i];
	} else {
		for (i = 0; i < cdev->table_len; i++) {
			if (cdev->devfreq_table[i] >= *freq)
				break;
		}
		if (i >= cdev->table_len)
			i = cdev->table_len - 1;
		*freq = cdev->devfreq_table[i];
		target_khz = (i == 0) ? 0 : hw->freq_table[i];
	}

	if (target_khz == cdev->last_vote_khz)
		return 0;

	vote.ib = target_khz;
	ret = qcom_dcvs_update_votes(cdev->voter_name, &vote, BIT(0),
				     DCVS_SLOW_PATH);
	if (!ret)
		cdev->last_vote_khz = target_khz;

	return ret;
}

static int dcvs_compat_get_cur_freq(struct device *dev, unsigned long *freq)
{
	struct dcvs_compat_dev *cdev = to_dcvs_compat_dev(dev);
	struct dcvs_hw *hw = cdev->hw;
	struct dcvs_path *path;
	u32 cur_khz = 0;
	int i, cpu;

	for (i = 0; i < NUM_DCVS_PATHS; i++) {
		path = hw->dcvs_paths[i];
		if (!path)
			continue;
		if (path->type != DCVS_PERCPU_PATH) {
			cur_khz = max(cur_khz, path->cur_freq.ib);
			continue;
		}
		for_each_possible_cpu(cpu)
			cur_khz = max(cur_khz, path->percpu_cur_freqs[cpu]);
	}

	if (!cur_khz)
		cur_khz = hw->hw_min_freq;

	*freq = khz_to_devfreq_unit(cur_khz, hw->width, cdev->use_mbps);
	return 0;
}

static void dcvs_compat_dev_release(struct device *dev)
{
	struct dcvs_compat_dev *cdev = to_dcvs_compat_dev(dev);

	kfree(cdev->devfreq_table);
	kfree(cdev);
}

static int dcvs_compat_register_one(struct device *soc_dev,
				    struct dcvs_hw *hw,
				    const struct dcvs_compat_spec *spec)
{
	struct dcvs_compat_dev *cdev;
	unsigned long val;
	int i, ret;

	if (!hw || !hw->table_len || !hw->dcvs_paths[DCVS_SLOW_PATH])
		return -ENODEV;

	cdev = kzalloc(sizeof(*cdev), GFP_KERNEL);
	if (!cdev)
		return -ENOMEM;

	cdev->devfreq_table = kcalloc(hw->table_len,
				      sizeof(*cdev->devfreq_table),
				      GFP_KERNEL);
	if (!cdev->devfreq_table) {
		kfree(cdev);
		return -ENOMEM;
	}

	cdev->hw = hw;
	cdev->voter_name = spec->voter_name;
	cdev->use_mbps = spec->use_mbps;
	cdev->table_len = hw->table_len;
	cdev->last_vote_khz = U32_MAX;

	for (i = 0; i < hw->table_len; i++) {
		val = khz_to_devfreq_unit(hw->freq_table[i], hw->width,
					  spec->use_mbps);
		if (!val)
			val = 1;
		cdev->devfreq_table[i] = val;
	}

	cdev->dev.parent = soc_dev;
	cdev->dev.release = dcvs_compat_dev_release;
	dev_set_name(&cdev->dev, "%s", spec->dev_name);

	ret = device_register(&cdev->dev);
	if (ret) {
		pr_err("failed to register %s: %d\n", spec->dev_name, ret);
		put_device(&cdev->dev);
		return ret;
	}

	for (i = 0; i < cdev->table_len; i++) {
		ret = dev_pm_opp_add(&cdev->dev, cdev->devfreq_table[i], 0);
		if (ret && ret != -EEXIST) {
			pr_err("failed to add opp %lu for %s: %d\n",
			       cdev->devfreq_table[i], spec->dev_name, ret);
			goto err_opp;
		}
	}

	ret = qcom_dcvs_register_voter(cdev->voter_name, hw->type,
				       DCVS_SLOW_PATH);
	if (ret) {
		pr_err("failed to register dcvs voter %s: %d\n",
		       cdev->voter_name, ret);
		goto err_opp;
	}
	cdev->voter_registered = true;

	cdev->profile.initial_freq = cdev->devfreq_table[0];
	cdev->profile.polling_ms = 0;
	cdev->profile.target = dcvs_compat_target;
	cdev->profile.get_cur_freq = dcvs_compat_get_cur_freq;
	cdev->profile.freq_table = cdev->devfreq_table;
	cdev->profile.max_state = cdev->table_len;
	if (spec->has_bw_hwmon)
		cdev->profile.dev_groups = bw_hwmon_compat_groups;

	cdev->df = devfreq_add_device(&cdev->dev, &cdev->profile,
				      DEVFREQ_GOV_POWERSAVE, NULL);
	if (IS_ERR(cdev->df)) {
		ret = PTR_ERR(cdev->df);
		pr_err("failed to add devfreq for %s: %d\n",
		       spec->dev_name, ret);
		goto err_voter;
	}

	pr_info("registered compat devfreq %s (%u states, %lu..%lu %s)\n",
		spec->dev_name, cdev->table_len,
		cdev->devfreq_table[0],
		cdev->devfreq_table[cdev->table_len - 1],
		spec->use_mbps ? "MB/s" : "Hz");
	return 0;

err_voter:
	if (cdev->voter_registered)
		qcom_dcvs_unregister_voter(cdev->voter_name, hw->type,
					   DCVS_SLOW_PATH);
err_opp:
	dev_pm_opp_remove_all_dynamic(&cdev->dev);
	device_unregister(&cdev->dev);
	return ret;
}

void qcom_dcvs_devfreq_compat_init(struct device *soc_dev,
				   struct dcvs_hw **hw_devs)
{
	int i;

	if (!IS_ENABLED(CONFIG_PM_DEVFREQ) || !soc_dev || !hw_devs)
		return;

	for (i = 0; i < ARRAY_SIZE(compat_specs); i++) {
		const struct dcvs_compat_spec *spec = &compat_specs[i];
		struct dcvs_hw *hw = hw_devs[spec->hw_type];

		if (!hw)
			continue;
		dcvs_compat_register_one(soc_dev, hw, spec);
	}
}
