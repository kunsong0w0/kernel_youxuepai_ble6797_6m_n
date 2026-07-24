#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/err.h>

#define DIO5632_I2C_NAME "dio5632"
#define DIO5632_RETRY_MAX 3
#define DIO5632_RETRY_DELAY_MS 5

struct dio5632_data
{
	struct i2c_client *client;
	struct mutex lock;
};

static struct dio5632_data *g_dio_data;

int dio5632_write_byte(u8 reg, u8 val)
{
	int i, ret = -ENODEV;
	u8 buf[2];
	struct dio5632_data *data = g_dio_data;

	if (!data || !data->client) {
		pr_warn_once("%s: driver is not ready\n", DIO5632_I2C_NAME);
		return -ENODEV;
	}

	buf[0] = reg;
	buf[1] = val;

	mutex_lock(&data->lock);
	for (i = 0; i < DIO5632_RETRY_MAX; i++) {
		ret = i2c_master_send(data->client, buf, sizeof(buf));
		if (ret == sizeof(buf)) {
			ret = 0;
			break;
		}

		if (ret >= 0)
			ret = -EIO;
		usleep_range(DIO5632_RETRY_DELAY_MS * 1000,
			     (DIO5632_RETRY_DELAY_MS + 1) * 1000);
	}
	mutex_unlock(&data->lock);
	return ret;
}
EXPORT_SYMBOL(dio5632_write_byte);

int dio5632_read_byte(u8 reg)
{
	int i;
	int ret = -ENODEV;
	u8 val = 0;
	struct dio5632_data *data = g_dio_data;

	if (!data || !data->client)
		return -ENODEV;

	mutex_lock(&data->lock);
	for (i = 0; i < DIO5632_RETRY_MAX; i++) {
		ret = i2c_master_send(data->client, &reg, 1);
		if (ret != 1) {
			if (ret >= 0)
				ret = -EIO;
			goto retry;
		}

		ret = i2c_master_recv(data->client, &val, 1);
		if (ret == 1) {
			ret = val;
			break;
		}
		if (ret >= 0)
			ret = -EIO;

retry:
		usleep_range(DIO5632_RETRY_DELAY_MS * 1000,
			     (DIO5632_RETRY_DELAY_MS + 1) * 1000);
	}
	mutex_unlock(&data->lock);
	return ret;
}
EXPORT_SYMBOL(dio5632_read_byte);

static int dio5632_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	struct dio5632_data *data;

	pr_info("%s: probing device at addr 0x%02x\n", DIO5632_I2C_NAME, client->addr);

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C)) {
		pr_err("%s: I2C_FUNC_I2C not supported\n", DIO5632_I2C_NAME);
		return -EIO;
	}

	data = devm_kzalloc(&client->dev, sizeof(struct dio5632_data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->client = client;
	mutex_init(&data->lock);
	i2c_set_clientdata(client, data);

	g_dio_data = data;

	pr_info("%s: driver initialized successfully\n", DIO5632_I2C_NAME);
	return 0;
}

static int dio5632_remove(struct i2c_client *client)
{
	struct dio5632_data *data = i2c_get_clientdata(client);

	if (g_dio_data == data)
		g_dio_data = NULL;
	return 0;
}

static const struct i2c_device_id dio5632_id[] = {{DIO5632_I2C_NAME, 0}, {}};
MODULE_DEVICE_TABLE(i2c, dio5632_id);

#ifdef CONFIG_OF
static const struct of_device_id dio5632_of_match[] = {
	{.compatible = "mediatek,dio5632"},
	{.compatible = "dio,dio5632"},
	{}};
MODULE_DEVICE_TABLE(of, dio5632_of_match);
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
