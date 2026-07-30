/*
 * Umix6 magnetic cover and AI accessory Hall sensors.
 *
 * The factory kernel exposes two independent GPIO Hall channels:
 *   - LN4913 on GPIO64: magnetic cover, reported as KEY_POWER
 *   - LN4912 on GPIO65: AI accessory, reported as KEY_F10
 *
 * Userspace also depends on the legacy switch and procfs interfaces, so
 * preserve those names while keeping the implementation device-tree based.
 */

#include <linux/delay.h>
#include <linux/fb.h>
#include <linux/fs.h>
#include <linux/gpio.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeup.h>
#include <linux/proc_fs.h>
#include <linux/slab.h>
#include <linux/switch.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

enum umix6_hall_kind {
	UMIX6_HALL_COVER,
	UMIX6_HALL_AI,
};

struct umix6_hall_config {
	enum umix6_hall_kind kind;
	const char *input_name;
	const char *switch_name;
	const char *pinctrl_state;
	const char *irq_compatible;
	const char *proc_root;
	const char *proc_dir;
	const char *proc_state;
};

struct umix6_hall {
	struct device *dev;
	const struct umix6_hall_config *config;
	struct input_dev *input;
	struct switch_dev switch_dev;
	struct delayed_work work;
	struct notifier_block fb_notifier;
	struct proc_dir_entry *proc_root;
	struct proc_dir_entry *proc_dir;
	int gpio;
	int irq;
	bool attached;
	bool enabled;
	bool screen_on;
	bool irq_wake_enabled;
};

static const struct umix6_hall_config umix6_cover_config = {
	.kind = UMIX6_HALL_COVER,
	.input_name = "ln4913",
	.switch_name = "hall",
	.pinctrl_state = "irq_init",
	.irq_compatible = "mediatek,irq_hall-eint",
	.proc_root = "driver_hall",
	.proc_dir = "hall",
	.proc_state = "hall_switch",
};

static const struct umix6_hall_config umix6_ai_config = {
	.kind = UMIX6_HALL_AI,
	.input_name = "ln4912",
	.switch_name = "ai",
	.pinctrl_state = "irq_ai_init",
	.irq_compatible = "mediatek,irq_ai-eint",
	.proc_root = "driver_ar",
	.proc_dir = "ar",
	.proc_state = "ar_switch",
};

static int umix6_hall_state(const struct umix6_hall *hall)
{
	/* Factory userspace expects 1 for attached and 2 for detached. */
	return READ_ONCE(hall->attached) ? 1 : 2;
}

static void umix6_hall_report_key(struct umix6_hall *hall,
				  unsigned int keycode,
				  unsigned int hold_ms)
{
	input_report_key(hall->input, keycode, 1);
	input_sync(hall->input);
	if (hold_ms)
		msleep(hold_ms);
	input_report_key(hall->input, keycode, 0);
	input_sync(hall->input);
}

static void umix6_hall_set_next_edge(struct umix6_hall *hall, int value)
{
	unsigned int type;
	int ret;

	type = value ? IRQ_TYPE_EDGE_FALLING : IRQ_TYPE_EDGE_RISING;
	ret = irq_set_irq_type(hall->irq, type);
	if (ret)
		dev_warn(hall->dev, "failed to set IRQ edge: %d\n", ret);
}

static int umix6_hall_read_debounced(struct umix6_hall *hall)
{
	unsigned int delay_us;
	unsigned int samples;
	int value;

	value = gpio_get_value(hall->gpio);
	if (value)
		return value;

	/*
	 * Match the factory low-level debounce loops recovered from
	 * kernel.elf:
	 *   LN4913: 50 samples at 550 us (27.5 ms)
	 *   LN4912: 30 samples at 750 us (22.5 ms)
	 * A high level is accepted immediately; an attached state must stay
	 * low throughout the entire sampling window.
	 */
	if (hall->config->kind == UMIX6_HALL_COVER) {
		samples = 50;
		delay_us = 550;
	} else {
		samples = 30;
		delay_us = 750;
	}

	while (samples--) {
		udelay(delay_us);
		value = gpio_get_value(hall->gpio);
		if (value)
			break;
	}

	return value;
}

static void umix6_hall_work(struct work_struct *work)
{
	struct umix6_hall *hall =
		container_of(to_delayed_work(work), struct umix6_hall, work);
	bool screen_on;
	bool attached;
	int value;

	value = umix6_hall_read_debounced(hall);
	attached = !value;
	umix6_hall_set_next_edge(hall, value);

	if (attached == READ_ONCE(hall->attached))
		goto out_enable_irq;

	WRITE_ONCE(hall->attached, attached);
	/*
	 * LN4913 reports the settled GPIO state.  LN4912 instead toggles its
	 * legacy switch value at IRQ entry; Android uses ar_switch and F10 for
	 * the AI accessory, but preserve the factory switch ABI as well.
	 */
	if (hall->config->kind == UMIX6_HALL_COVER)
		switch_set_state(&hall->switch_dev, attached ? 0 : 1);

	if (!READ_ONCE(hall->enabled))
		goto out_enable_irq;

	screen_on = READ_ONCE(hall->screen_on);

	if (hall->config->kind == UMIX6_HALL_COVER) {
		/*
		 * The factory LN4913 driver emits KEY_POWER only when the
		 * display needs to change state: cover close turns it off and
		 * cover open turns it on.
		 */
		if ((attached && screen_on) || (!attached && !screen_on))
			umix6_hall_report_key(hall, KEY_POWER, 100);
	} else {
		/*
		 * PhoneWindowManager consumes F10 and starts
		 * ArDetectorStateService.  When the panel is off, the factory
		 * driver first emits KEY_POWER so the service can run visibly.
		 */
		if (!screen_on) {
			umix6_hall_report_key(hall, KEY_POWER, 100);
			msleep(100);
		}
		umix6_hall_report_key(hall, KEY_F10, 0);
	}

	dev_info(hall->dev, "%s %s\n", hall->config->switch_name,
		 attached ? "attached" : "detached");

out_enable_irq:
	enable_irq(hall->irq);
}

static irqreturn_t umix6_hall_irq(int irq, void *data)
{
	struct umix6_hall *hall = data;

	if (hall->config->kind == UMIX6_HALL_AI)
		switch_set_state(&hall->switch_dev,
				 hall->switch_dev.state == 1 ? 0 : 1);

	disable_irq_nosync(irq);
	pm_wakeup_event(hall->dev, 2000);
	schedule_delayed_work(&hall->work, 0);

	return IRQ_HANDLED;
}

static int umix6_hall_fb_notifier(struct notifier_block *nb,
				  unsigned long event, void *data)
{
	struct umix6_hall *hall =
		container_of(nb, struct umix6_hall, fb_notifier);
	struct fb_event *fb_event = data;
	int blank;

	/*
	 * The framebuffer notifier also delivers registration and mode-change
	 * events whose data is not an integer blanking state.  Ignore those
	 * before dereferencing fb_event->data.
	 */
	if (event != FB_EARLY_EVENT_BLANK && event != FB_EVENT_BLANK)
		return NOTIFY_DONE;

	if (!fb_event || !fb_event->data)
		return NOTIFY_DONE;

	blank = *(int *)fb_event->data;
	if (event == FB_EARLY_EVENT_BLANK && blank != FB_BLANK_UNBLANK)
		WRITE_ONCE(hall->screen_on, false);
	else if (event == FB_EVENT_BLANK && blank == FB_BLANK_UNBLANK)
		WRITE_ONCE(hall->screen_on, true);

	return NOTIFY_OK;
}

static ssize_t umix6_hall_proc_read(struct file *file, char __user *buffer,
				    size_t count, loff_t *position)
{
	struct umix6_hall *hall = PDE_DATA(file_inode(file));
	char value[8];
	int length;

	length = scnprintf(value, sizeof(value), "%d",
			  umix6_hall_state(hall));
	return simple_read_from_buffer(buffer, count, position, value, length);
}

static ssize_t umix6_hall_enable_write(struct file *file,
				       const char __user *buffer, size_t count,
				       loff_t *position)
{
	struct umix6_hall *hall = PDE_DATA(file_inode(file));
	char value[16];
	size_t length;
	int enabled;
	int ret;

	length = min_t(size_t, count, sizeof(value) - 1);
	if (copy_from_user(value, buffer, length))
		return -EFAULT;
	value[length] = '\0';

	ret = kstrtoint(value, 0, &enabled);
	if (ret)
		return ret;

	WRITE_ONCE(hall->enabled, !!enabled);
	return count;
}

static const struct file_operations umix6_hall_state_fops = {
	.owner = THIS_MODULE,
	.read = umix6_hall_proc_read,
	.llseek = default_llseek,
};

static const struct file_operations umix6_hall_enable_fops = {
	.owner = THIS_MODULE,
	.write = umix6_hall_enable_write,
	.llseek = default_llseek,
};

static int umix6_hall_create_procfs(struct umix6_hall *hall)
{
	struct proc_dir_entry *entry;

	hall->proc_root = proc_mkdir(hall->config->proc_root, NULL);
	if (!hall->proc_root)
		return -ENOMEM;

	hall->proc_dir = proc_mkdir(hall->config->proc_dir, hall->proc_root);
	if (!hall->proc_dir)
		goto err_remove_root;

	entry = proc_create_data(hall->config->proc_state,
				 hall->config->kind == UMIX6_HALL_COVER ?
				 0666 : 0644,
				 hall->proc_dir, &umix6_hall_state_fops, hall);
	if (!entry)
		goto err_remove_root;

	if (hall->config->kind == UMIX6_HALL_COVER) {
		entry = proc_create_data("hall_open", 0666,
					 hall->proc_dir,
					 &umix6_hall_enable_fops, hall);
		if (!entry)
			goto err_remove_root;
	}

	return 0;

err_remove_root:
	remove_proc_subtree(hall->config->proc_root, NULL);
	hall->proc_root = NULL;
	hall->proc_dir = NULL;
	return -ENOMEM;
}

static int umix6_hall_find_irq(struct umix6_hall *hall)
{
	struct device_node *irq_node;
	int irq;

	irq_node = of_find_compatible_node(NULL, NULL,
					   hall->config->irq_compatible);
	if (!irq_node)
		return -ENODEV;

	irq = irq_of_parse_and_map(irq_node, 0);
	of_node_put(irq_node);

	return irq > 0 ? irq : -EINVAL;
}

static int umix6_hall_select_pins(struct platform_device *pdev,
				  const char *state_name)
{
	struct pinctrl_state *state;
	struct pinctrl *pinctrl;
	int ret;

	pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(pinctrl))
		return PTR_ERR(pinctrl);

	state = pinctrl_lookup_state(pinctrl, state_name);
	if (IS_ERR(state))
		return PTR_ERR(state);

	ret = pinctrl_select_state(pinctrl, state);
	if (ret)
		return ret;

	usleep_range(900, 1000);
	return 0;
}

static int umix6_hall_probe(struct platform_device *pdev)
{
	const struct of_device_id *match;
	struct umix6_hall *hall;
	u32 gpio;
	unsigned long irq_flags;
	int value;
	int ret;

	match = of_match_device(pdev->dev.driver->of_match_table, &pdev->dev);
	if (!match || !match->data)
		return -ENODEV;

	hall = devm_kzalloc(&pdev->dev, sizeof(*hall), GFP_KERNEL);
	if (!hall)
		return -ENOMEM;

	hall->dev = &pdev->dev;
	hall->config = match->data;
	hall->enabled = true;
	hall->screen_on = true;
	INIT_DELAYED_WORK(&hall->work, umix6_hall_work);

	ret = umix6_hall_select_pins(pdev, hall->config->pinctrl_state);
	if (ret) {
		dev_err(&pdev->dev, "failed to select %s pins: %d\n",
			hall->config->pinctrl_state, ret);
		return ret;
	}

	ret = of_property_read_u32(pdev->dev.of_node, "gpio-irq", &gpio);
	if (ret)
		return ret;
	hall->gpio = gpio;

	if (!gpio_is_valid(hall->gpio))
		return -EINVAL;

	value = gpio_get_value(hall->gpio);
	hall->attached = !value;

	hall->input = devm_input_allocate_device(&pdev->dev);
	if (!hall->input)
		return -ENOMEM;

	hall->input->name = hall->config->input_name;
	hall->input->phys = hall->config->input_name;
	hall->input->dev.parent = &pdev->dev;
	input_set_capability(hall->input, EV_KEY,
			     hall->config->kind == UMIX6_HALL_COVER ?
			     KEY_POWER : KEY_F10);
	if (hall->config->kind == UMIX6_HALL_AI)
		input_set_capability(hall->input, EV_KEY, KEY_POWER);

	ret = input_register_device(hall->input);
	if (ret)
		return ret;

	hall->switch_dev.name = hall->config->switch_name;
	hall->switch_dev.index = 0;
	hall->switch_dev.state = hall->attached ? 0 : 1;
	ret = switch_dev_register(&hall->switch_dev);
	if (ret)
		return ret;
	switch_set_state(&hall->switch_dev, hall->attached ? 0 : 1);

	ret = umix6_hall_create_procfs(hall);
	if (ret)
		goto err_unregister_switch;

	hall->irq = umix6_hall_find_irq(hall);
	if (hall->irq < 0) {
		ret = hall->irq;
		goto err_remove_procfs;
	}

	umix6_hall_set_next_edge(hall, value);
	irq_flags = value ? IRQF_TRIGGER_FALLING : IRQF_TRIGGER_RISING;
	ret = devm_request_irq(&pdev->dev, hall->irq, umix6_hall_irq,
			       irq_flags, hall->config->input_name, hall);
	if (ret)
		goto err_remove_procfs;

	hall->fb_notifier.notifier_call = umix6_hall_fb_notifier;
	ret = fb_register_client(&hall->fb_notifier);
	if (ret)
		goto err_remove_procfs;

	platform_set_drvdata(pdev, hall);
	device_init_wakeup(&pdev->dev, true);

	dev_info(&pdev->dev, "%s on GPIO%d, initial state %d\n",
		 hall->config->input_name, hall->gpio,
		 umix6_hall_state(hall));
	return 0;

err_remove_procfs:
	remove_proc_subtree(hall->config->proc_root, NULL);
	hall->proc_root = NULL;
err_unregister_switch:
	switch_dev_unregister(&hall->switch_dev);
	return ret;
}

static int umix6_hall_remove(struct platform_device *pdev)
{
	struct umix6_hall *hall = platform_get_drvdata(pdev);

	disable_irq(hall->irq);
	cancel_delayed_work_sync(&hall->work);
	fb_unregister_client(&hall->fb_notifier);
	if (hall->proc_root)
		remove_proc_subtree(hall->config->proc_root, NULL);
	switch_dev_unregister(&hall->switch_dev);
	device_init_wakeup(&pdev->dev, false);

	return 0;
}

static int umix6_hall_suspend(struct device *dev)
{
	struct umix6_hall *hall = dev_get_drvdata(dev);
	int ret;

	WRITE_ONCE(hall->screen_on, false);
	if (!device_may_wakeup(dev))
		return 0;

	ret = enable_irq_wake(hall->irq);
	if (!ret)
		hall->irq_wake_enabled = true;
	return ret;
}

static int umix6_hall_resume(struct device *dev)
{
	struct umix6_hall *hall = dev_get_drvdata(dev);

	if (hall->irq_wake_enabled) {
		disable_irq_wake(hall->irq);
		hall->irq_wake_enabled = false;
	}

	return 0;
}

static const struct dev_pm_ops umix6_hall_pm_ops = {
	.suspend = umix6_hall_suspend,
	.resume = umix6_hall_resume,
};

static const struct of_device_id umix6_hall_of_match[] = {
	{
		.compatible = "mediatek,hall-gpio-int",
		.data = &umix6_cover_config,
	},
	{
		.compatible = "mediatek,ai-gpio-int",
		.data = &umix6_ai_config,
	},
	{ }
};
MODULE_DEVICE_TABLE(of, umix6_hall_of_match);

static struct platform_driver umix6_hall_driver = {
	.probe = umix6_hall_probe,
	.remove = umix6_hall_remove,
	.driver = {
		.name = "umix6-hall",
		.of_match_table = umix6_hall_of_match,
		.pm = &umix6_hall_pm_ops,
	},
};
module_platform_driver(umix6_hall_driver);

MODULE_DESCRIPTION("Umix6 cover and AI accessory Hall sensors");
MODULE_LICENSE("GPL v2");
