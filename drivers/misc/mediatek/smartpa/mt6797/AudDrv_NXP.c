/*
 * Copyright (C) 2015 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * MT6797 NXP TFA9890 SmartPA userspace I2C bridge.
 */

#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#define AUDDRV_NXPSPK_NAME "TFA98XX"
#define SMARTPA_DEVICE_NAME "smartpa_i2c"

static struct i2c_client *smartpa_client;
static struct pinctrl *smartpa_pinctrl;
static struct pinctrl_state *smartpa_rst_high;
static struct pinctrl_state *smartpa_rst_low;
static struct pinctrl_state *smartpa_pwr_high;
static struct pinctrl_state *smartpa_pwr_low;

extern int AudDrv_GPIO_SMARTPA_Select(int mode);

static int smartpa_select_state(struct pinctrl_state *state)
{
	int ret;

	if (IS_ERR_OR_NULL(smartpa_pinctrl) || IS_ERR_OR_NULL(state))
		return -EINVAL;

	ret = pinctrl_select_state(smartpa_pinctrl, state);
	if (ret)
		pr_err("%s(), error, can not set gpio type\n", __func__);

	return ret;
}

static int nxp_i2c_probe(struct i2c_client *client,
			 const struct i2c_device_id *id)
{
	smartpa_client = client;

	pr_info("NXPExtSpk_i2c_probe\n");
	pr_info("reset and power on tfa9890\n");

	smartpa_select_state(smartpa_rst_low);
	msleep(2);
	smartpa_select_state(smartpa_rst_high);
	msleep(2);
	smartpa_select_state(smartpa_rst_low);
	msleep(10);
	smartpa_select_state(smartpa_pwr_high);

	return 0;
}

static int nxp_i2c_remove(struct i2c_client *client)
{
	smartpa_client = NULL;
	smartpa_select_state(smartpa_pwr_low);
	return 0;
}

static const struct i2c_device_id nxp_i2c_id[] = {
	{ AUDDRV_NXPSPK_NAME, 0 },
	{}
};
MODULE_DEVICE_TABLE(i2c, nxp_i2c_id);

static const struct of_device_id tfa9890_of_match[] = {
	{ .compatible = "mediatek,smart_pa" },
	{}
};
MODULE_DEVICE_TABLE(of, tfa9890_of_match);

static struct i2c_driver nxp_i2c_driver = {
	.probe = nxp_i2c_probe,
	.remove = nxp_i2c_remove,
	.id_table = nxp_i2c_id,
	.driver = {
		.name = AUDDRV_NXPSPK_NAME,
		.of_match_table = tfa9890_of_match,
	},
};

static int nxp_speaker_open(struct inode *inode, struct file *file)
{
	return 0;
}

static long nxp_speaker_ioctl(struct file *file, unsigned int cmd,
			      unsigned long arg)
{
	if (cmd != I2C_SLAVE && cmd != I2C_SLAVE_FORCE)
		return -EINVAL;

	/*
	 * The factory userspace library selects the left TFA9890 at 0x37.
	 * Retain support for 0x36 because this is the exact factory ABI.
	 */
	if (arg != 0x36 && arg != 0x37)
		return -EINVAL;

	if (!smartpa_client)
		return -ENODEV;

	smartpa_client->addr = arg;
	return 0;
}

static ssize_t nxp_speaker_write(struct file *file, const char __user *data,
				 size_t count, loff_t *offset)
{
	struct i2c_msg msg;
	char *buffer;
	int ret;

	if (!smartpa_client)
		return -ENODEV;
	if (!count)
		return 0;

	buffer = memdup_user(data, count);
	if (IS_ERR(buffer))
		return PTR_ERR(buffer);

	msg.addr = smartpa_client->addr;
	msg.flags = 0;
	msg.len = count;
	msg.buf = buffer;

	ret = i2c_transfer(smartpa_client->adapter, &msg, 1);
	kfree(buffer);

	return ret == 1 ? count : ret;
}

static ssize_t nxp_speaker_read(struct file *file, char __user *data,
				size_t count, loff_t *offset)
{
	struct i2c_msg msg;
	char *buffer;
	int ret;

	if (!smartpa_client)
		return -ENODEV;
	if (!count)
		return 0;
	if (count > 8192)
		count = 8192;

	buffer = kmalloc(count, GFP_KERNEL);
	if (!buffer)
		return -ENOMEM;

	msg.addr = smartpa_client->addr;
	msg.flags = I2C_M_RD;
	msg.len = count;
	msg.buf = buffer;

	ret = i2c_transfer(smartpa_client->adapter, &msg, 1);
	if (ret == 1) {
		ret = copy_to_user(data, buffer, count) ? -EFAULT : count;
	} else if (ret >= 0) {
		ret = -EIO;
	}

	kfree(buffer);
	return ret;
}

static const struct file_operations nxp_speaker_fops = {
	.owner = THIS_MODULE,
	.open = nxp_speaker_open,
	.unlocked_ioctl = nxp_speaker_ioctl,
	.write = nxp_speaker_write,
	.read = nxp_speaker_read,
};

static struct miscdevice nxp_speaker_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = SMARTPA_DEVICE_NAME,
	.fops = &nxp_speaker_fops,
};

static struct pinctrl_state *smartpa_lookup_state(const char *name)
{
	struct pinctrl_state *state;

	state = pinctrl_lookup_state(smartpa_pinctrl, name);
	if (IS_ERR(state))
		pr_err("%s pinctrl_lookup_state %s fail %ld\n",
		       __func__, name, PTR_ERR(state));

	return state;
}

static int nxp_speaker_probe(struct platform_device *pdev)
{
	int ret;

	pr_info("AudDrv_nxpspk_probe\n");

	smartpa_pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(smartpa_pinctrl)) {
		pr_err("Cannot find smartpa_pinctrl!\n");
		return PTR_ERR(smartpa_pinctrl);
	}

	smartpa_rst_high = smartpa_lookup_state("smartpa_rst_pullhigh");
	smartpa_rst_low = smartpa_lookup_state("smartpa_rst_pulllow");
	smartpa_pwr_high = smartpa_lookup_state("smartpa_pwr_pullhigh");
	smartpa_pwr_low = smartpa_lookup_state("smartpa_pwr_pulllow");

	/*
	 * The MT6797 audio device owns the shared I2S pinctrl.  It may probe
	 * after this platform node, so defer instead of touching an unprepared
	 * pinctrl state (the legacy helper otherwise deliberately BUGs).
	 */
	ret = AudDrv_GPIO_SMARTPA_Select(2);
	if (ret)
		return ret == -EPROBE_DEFER ? ret : -EINVAL;

	msleep(1);
	ret = i2c_add_driver(&nxp_i2c_driver);
	if (ret)
		pr_err("fail to add device into i2c\n");

	pr_info("-AudDrv_nxpspk_probe\n");

	return ret;
}

static const struct of_device_id mtk_smartpa_of_match[] = {
	{ .compatible = "mediatek,smartpa-tfa9890" },
	{}
};
MODULE_DEVICE_TABLE(of, mtk_smartpa_of_match);

static struct platform_driver nxp_speaker_driver = {
	.probe = nxp_speaker_probe,
	.driver = {
		.name = AUDDRV_NXPSPK_NAME,
		.owner = THIS_MODULE,
		.of_match_table = mtk_smartpa_of_match,
	},
};

static int __init nxp_speaker_init(void)
{
	int ret;

	pr_info("+AudDrv_nxpspk_mod_init\n");

	ret = platform_driver_register(&nxp_speaker_driver);
	if (ret) {
		pr_err("AudDrv Fail:%d - Register DRIVER\n", ret);
		return ret;
	}

	ret = misc_register(&nxp_speaker_device);
	if (ret) {
		pr_err("AudDrv_nxpspk_mod_init misc_register Fail:%d\n", ret);
		platform_driver_unregister(&nxp_speaker_driver);
		return ret;
	}

	pr_info("-AudDrv_nxpspk_mod_init\n");
	return 0;
}

static void __exit nxp_speaker_exit(void)
{
	misc_deregister(&nxp_speaker_device);
	i2c_del_driver(&nxp_i2c_driver);
	platform_driver_unregister(&nxp_speaker_driver);
}

module_init(nxp_speaker_init);
module_exit(nxp_speaker_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek MT6797 NXP TFA9890 SmartPA bridge");
MODULE_AUTHOR("MediaTek Inc.");
