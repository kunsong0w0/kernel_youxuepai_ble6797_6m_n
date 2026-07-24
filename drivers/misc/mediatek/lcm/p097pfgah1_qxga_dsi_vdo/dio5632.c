#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/delay.h>
#include <linux/sysfs.h>
#include <linux/kobject.h>
#include <linux/slab.h>
#include <linux/err.h>

#define DIO5632_I2C_NAME "dio5632"
#define DIO5632_RETRY_MAX 3
#define DIO5632_RETRY_DELAY_MS 5

struct dio5632_data
{
	struct i2c_client *client;
	struct mutex lock;
	struct kobject *kobj;
};

/* Global pointer for direct access from LCM driver */
static struct dio5632_data *g_dio_data = NULL;

/* * dio5632_write_byte - Write a byte to a register */
int dio5632_write_byte(u8 reg, u8 val)
{
	int i, ret = -ENODEV;
	u8 buf[2];
	struct i2c_client *client;

	/* 关键修复：检查驱动是否初始化 */
	if (!g_dio_data || !g_dio_data->client)
	{
		pr_warn_once("%s: driver not ready yet! Skipping write.\n", DIO5632_I2C_NAME);
		return 0; // 返回 0 假装成功，防止 Panic
	}

	client = g_dio_data->client;
	mutex_lock(&g_dio_data->lock);

	buf[0] = reg;
	buf[1] = val;

	for (i = 0; i < DIO5632_RETRY_MAX; i++)
	{
		ret = i2c_master_send(client, buf, 2);
		if (ret == 2)
		{
			ret = 0; /* Success */
			break;
		}
		usleep_range(DIO5632_RETRY_DELAY_MS * 1000, (DIO5632_RETRY_DELAY_MS + 1) * 1000);
	}

	mutex_unlock(&g_dio_data->lock);
	return ret;
}
EXPORT_SYMBOL(dio5632_write_byte);

/* * dio5632_read_byte - Read a byte from a register */
int dio5632_read_byte(u8 reg)
{
	int ret = -ENODEV;
	u8 val = 0;
	struct i2c_client *client;

	if (!g_dio_data || !g_dio_data->client)
	{
		return 0;
	}

	client = g_dio_data->client;
	mutex_lock(&g_dio_data->lock);

	ret = i2c_master_send(client, &reg, 1);
	if (ret < 0)
		goto out;

	ret = i2c_master_recv(client, &val, 1);
	if (ret < 0)
		goto out;

	ret = val;

out:
	mutex_unlock(&g_dio_data->lock);
	return ret;
}
EXPORT_SYMBOL(dio5632_read_byte);

/* Sysfs Interface */
static ssize_t reg_test_show(struct kobject *kobj, struct kobj_attribute *attr, char *buf)
{
	int val = dio5632_read_byte(0x00);
	return scnprintf(buf, PAGE_SIZE, "Reg 0x00 Value: 0x%02x\n", val);
}

static ssize_t reg_test_store(struct kobject *kobj, struct kobj_attribute *attr, const char *buf, size_t count)
{
	unsigned int reg, val;
	if (sscanf(buf, "%x %x", &reg, &val) == 2)
	{
		dio5632_write_byte((u8)reg, (u8)val);
	}
	return count;
}
static struct kobj_attribute dio5632_debug_attr = __ATTR(reg_test, 0664, reg_test_show, reg_test_store);

static int dio5632_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	struct dio5632_data *data;
	int ret; // 定义返回值变量

	pr_info("%s: probing device at addr 0x%02x\n", DIO5632_I2C_NAME, client->addr);

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
	{
		pr_err("%s: I2C_FUNC_I2C not supported\n", DIO5632_I2C_NAME);
		return -EIO;
	}

	data = devm_kzalloc(&client->dev, sizeof(struct dio5632_data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->client = client;
	mutex_init(&data->lock);
	i2c_set_clientdata(client, data);

	/* Initialize Sysfs */
	data->kobj = kobject_create_and_add("dio5632", kernel_kobj);
	if (data->kobj)
	{
		/* 【关键修复】这里必须接收返回值，否则编译器会报错 */
		ret = sysfs_create_file(data->kobj, &dio5632_debug_attr.attr);
		if (ret)
		{
			pr_warn("%s: failed to create sysfs file (%d)\n", DIO5632_I2C_NAME, ret);
		}
	}

	/* Assign global pointer */
	g_dio_data = data;

	pr_info("%s: driver initialized successfully\n", DIO5632_I2C_NAME);
	return 0;
}

static int dio5632_remove(struct i2c_client *client)
{
	struct dio5632_data *data = i2c_get_clientdata(client);

	g_dio_data = NULL;

	if (data->kobj)
	{
		sysfs_remove_file(data->kobj, &dio5632_debug_attr.attr);
		kobject_put(data->kobj);
	}
	return 0;
}

static const struct i2c_device_id dio5632_id[] = {{DIO5632_I2C_NAME, 0}, {}};

#ifdef CONFIG_OF
static const struct of_device_id dio5632_of_match[] = {
	{.compatible = "mediatek,dio5632"},
	{.compatible = "dio,dio5632"},
	{}};
#endif

static struct i2c_driver dio5632_driver = {
	.driver = {
		.name = DIO5632_I2C_NAME,
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(dio5632_of_match),
	},
	.probe = dio5632_probe,
	.remove = dio5632_remove,
	.id_table = dio5632_id,
};

static int __init dio5632_init(void)
{
	return i2c_add_driver(&dio5632_driver);
}
subsys_initcall(dio5632_init);

static void __exit dio5632_exit(void)
{
	i2c_del_driver(&dio5632_driver);
}
module_exit(dio5632_exit);

MODULE_LICENSE("GPL");