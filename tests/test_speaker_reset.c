// SPDX-License-Identifier: GPL-2.0-only
/*
 * Reviews 70 and 71, disposable VM only. See docs/build-validation.md for codec.h.
 * The two mock devices stay bound until the VM shuts down.
 */
#include <linux/gpio/consumer.h>
#include <linux/gpio/driver.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/reset.h>

struct wsa884x_priv {
	struct device *dev;
	struct gpio_desc *sd_n;
	struct reset_control *sd_reset;
};

#include "codec.h"

static int level, writes;
static enum { NORMAL, FAIL_HIGH, FAIL_LOW, DROP_LOW, DROP_HIGH, BAD_READ, STALE_LOW } fault;

static int line_set(struct gpio_chip *gc, unsigned int pin, int value)
{
	if (pin != 12)
		return -EINVAL;
	writes++;
	if (fault == (value ? FAIL_HIGH : FAIL_LOW))
		return -EIO;
	if (value ? fault != DROP_HIGH : fault != DROP_LOW && fault != STALE_LOW)
		level = value;
	return 0;
}

static int line_get(struct gpio_chip *gc, unsigned int pin)
{
	if (pin != 12)
		return -EINVAL;
	if (fault == BAD_READ && level)
		return -ETIMEDOUT;
	return fault == STALE_LOW ? 0 : level;
}

static int line_direction(struct gpio_chip *gc, unsigned int pin)
{
	return GPIO_LINE_DIRECTION_OUT;
}

static int lpi_probe(struct platform_device *pd)
{
	static struct gpio_chip gc = {
		.label = "6e80000.pinctrl",
		.owner = THIS_MODULE,
		.base = -1,
		.ngpio = 23,
		.can_sleep = true,
		.get_direction = line_direction,
		.direction_output = line_set,
		.set = line_set,
		.get = line_get,
	};

	gc.parent = &pd->dev;
	return devm_gpiochip_add_data(&pd->dev, &gc, NULL);
}

/* Return success only if the three known failure modes are reproduced. */
static int test_errors(struct reset_control *a, struct reset_control *b)
{
	int before = writes, ret;

	fault = FAIL_HIGH;
	ret = reset_control_deassert(a);
	fault = NORMAL;
	if (ret != -EIO || reset_control_deassert(b) || level || writes != before + 1 ||
	    reset_control_status(b) != 1)
		return -EINVAL;
	if (reset_control_assert(a) || reset_control_assert(b))
		return -EINVAL;

	for (fault = FAIL_LOW; fault <= DROP_LOW; fault++) {
		if (reset_control_deassert(a) || reset_control_deassert(b) || !level)
			return -EINVAL;
		before = writes;
		if (reset_control_assert(a))
			return -EINVAL;
		ret = reset_control_assert(b);
		if (ret != (fault == FAIL_LOW ? -EIO : 0) || !level ||
		    writes != before + 1 || reset_control_status(b) != 0)
			return -EINVAL;
	}
	fault = NORMAL;
	if (reset_control_deassert(a) || reset_control_assert(a) || level)
		return -EINVAL;
	pr_info("LINE reproduced failed start, rejected stop and silent lost stop\n");
	return 0;
}

#ifdef TEST_CHECKED_RESET
static int scenario;
module_param(scenario, int, 0400);

static int test_checked(struct wsa884x_priv *a, struct wsa884x_priv *b)
{
	int before, ret;
	int starts[] = { FAIL_HIGH, DROP_HIGH, BAD_READ };

	for (int i = 0; i < ARRAY_SIZE(starts); i++) {
		fault = starts[i];
		ret = wsa884x_reset_deassert(a);
		fault = NORMAL;
		if (ret != (starts[i] == BAD_READ ? -ETIMEDOUT : -EIO) ||
		    level || pz13_users || pz13_reset || pz13_reset_fault)
			return -EINVAL;
		before = writes;
		if (wsa884x_reset_deassert(b) || !level || writes != before + 1)
			return -EINVAL;
		fault = BAD_READ;
		ret = wsa884x_reset_deassert(a);
		fault = NORMAL;
		if (ret != -ETIMEDOUT || !level || pz13_users != 1 || writes != before + 1)
			return -EINVAL;
		wsa884x_reset_powerdown(b);
		if (level || pz13_users || pz13_reset || pz13_reset_fault)
			return -EINVAL;
	}
	pr_info("LINE checked startup and balanced votes\n");
	if (wsa884x_reset_deassert(a) || wsa884x_reset_deassert(b))
		return -EINVAL;
	if (scenario == 1)
		fault = BAD_READ;
	wsa884x_reset_powerdown(a);
	if (!level || pz13_users != 1 || pz13_reset_fault != (scenario == 1))
		return -EINVAL;
	switch (scenario) {
	case 1:
		fault = NORMAL;
		break;
	case 2:
		fault = FAIL_LOW;
		break;
	case 3:
		fault = DROP_LOW;
		break;
	case 4:
		fault = STALE_LOW;
		break;
	default:
		return -EINVAL;
	}
	wsa884x_reset_powerdown(b);
	fault = NORMAL;
	if (pz13_users || pz13_reset || level != (scenario != 1))
		return -EINVAL;
	if (scenario == 4) {
		if (pz13_reset_fault)
			return -EINVAL;
		pr_info("LINE stale read hid lost stop\n");
	} else if (!pz13_reset_fault) {
		return -EINVAL;
	}
	before = writes;
	if (wsa884x_reset_deassert(a) != -EIO || writes != before)
		return -EINVAL;
	pr_info("LINE checked scenario %d blocked restart\n", scenario);
	return 0;
}
#endif

static DEFINE_MUTEX(amp_lock);

static int amp_probe(struct platform_device *pd)
{
	static struct wsa884x_priv amp[2];
	static bool ready[2];
	struct device *dev = &pd->dev;
	int id = of_node_name_eq(dev->of_node, "test-right");
	struct wsa884x_priv *a = &amp[id], *b = &amp[!id];
	int ret;

	a->dev = dev;
	ret = wsa884x_get_reset(dev, a);
	if (ret)
		return ret;
	guard(mutex)(&amp_lock);
	if (!ready[!id] && (a->sd_reset || a->sd_n) && (level || writes != 1))
		return -EINVAL;
	wsa884x_reset_deassert(a);
	ready[id] = true;
	if (!ready[!id])
		return 0;

	if (!amp[0].sd_reset) {
		if (!amp[0].sd_n || amp[1].sd_n || amp[1].sd_reset || !level)
			return -EINVAL;
		wsa884x_reset_powerdown(&amp[0]);
		if (level || writes != 3)
			return -EINVAL;
		wsa884x_reset_powerdown(&amp[1]);
		if (level || writes != 3)
			return -EINVAL;
		pr_info("LINE legacy left alone controls pin\n");
		return 0;
	}
	if (a->sd_reset != b->sd_reset || !level || writes != 2)
		return -EINVAL;
	wsa884x_reset_powerdown(a);
	if (!level || writes != 2)
		return -EINVAL;
	wsa884x_reset_deassert(a);
	wsa884x_reset_powerdown(b);
	if (!level || writes != 2)
		return -EINVAL;
	wsa884x_reset_powerdown(a);
	if (level || writes != 3)
		return -EINVAL;
	pr_info("LINE shared last release verified\n");
	ret = test_errors(a->sd_reset, b->sd_reset);
#ifdef TEST_CHECKED_RESET
	if (!ret && of_machine_is_compatible("asus,proart-pz13"))
		return test_checked(a, b);
#endif
	return ret;
}

static const struct of_device_id lpi_match[] = {
	{ .compatible = "asus,test-lpi" }, {}
};

static const struct of_device_id amp_match[] = {
	{ .compatible = "asus,test-amp" }, {}
};

static struct platform_driver lpi = {
	.driver = { .name = "test-lpi", .of_match_table = lpi_match },
	.probe = lpi_probe,
};

static struct platform_driver amp = {
	.driver = { .name = "test-amp", .of_match_table = amp_match },
	.probe = amp_probe,
};

static int __init test_init(void)
{
	struct platform_driver *drivers[] = { &lpi, &amp };

	if (!of_machine_is_compatible("linux,dummy-virt"))
		return -ENODEV;
	return platform_register_drivers(drivers, ARRAY_SIZE(drivers));
}
module_init(test_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("VM test of shared speaker reset ownership");
