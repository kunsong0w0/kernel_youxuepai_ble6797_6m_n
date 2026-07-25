/*
 * Copyright (C) 2020 YOUXUEPAI
 *
 * LCM Driver for Innolux P097PFGAH1 QXGA (1536x2048) DSI Video Mode Panel
 * Platform: MT6797 (Helio X27)
 * Kernel: 3.18
 *
 * v4 evolves current_v3. Evidence priority used here:
 *   kernel.elf > lk.bin > DIO5632 V1.3 PDF > current_v3.
 */

#ifndef BUILD_LK
#include <linux/string.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/of_gpio.h>
#include <linux/platform_device.h>
#include <mt-plat/mt_boot_common.h>
#else
#include <platform/mt_gpio.h>
#include <platform/mt_pmic.h>
#include <string.h>
#endif

#include "lcm_drv.h"

#define FRAME_WIDTH  (1536)
#define FRAME_HEIGHT (2048)
#define LCM_ID_NAME "p097pfgah1_qxga_dsi_vdo"

#define REGFLAG_DELAY        0xFC
#define REGFLAG_END_OF_TABLE 0xFD

extern int dio5632_write_byte(u8 reg, u8 val);
extern int dio5632_read_byte(u8 reg);
extern unsigned int upmu_get_rgs_chrdet(void);

/* --------------------------------------------------------------------------- */
/* Local Variables */
/* --------------------------------------------------------------------------- */
static LCM_UTIL_FUNCS lcm_util = {0};

#ifdef mdelay
#undef mdelay
#endif
#ifdef udelay
#undef udelay
#endif

#define SET_RESET_PIN(v)  (lcm_util.set_reset_pin((v)))
#define LCM_UDELAY(n)     (lcm_util.udelay(n))
#define LCM_MDELAY(n)     (lcm_util.mdelay(n))

#define dsi_set_cmdq_V2(cmd, count, ppara, force_update) \
        lcm_util.dsi_set_cmdq_V2(cmd, count, ppara, force_update)

/*
 * GPIO names and use are recovered from the stock kernel platform probe and
 * suspend/resume paths. Keep these signed so a negative DT lookup result
 * cannot turn into a large, apparently valid GPIO number.
 */
static int gpio_lcd_it_rst_en = -EINVAL;
static int gpio_lcd_rst_en = -EINVAL;
static int gpio_lcd_bias_en = -EINVAL;
static int gpio_lcd_pwr_en = -EINVAL;
static bool lcm_is_p097;
static bool lcm_suspended;

/* --------------------------------------------------------------------------- */
/* LCM Setting Table */
/* --------------------------------------------------------------------------- */
struct LCM_setting_table {
    unsigned char cmd;
    unsigned char count;
    unsigned char para_list[128];
};

/*
 * v4: byte-for-byte command payload from kernel.elf VA 0xffffffc00118d1d0, file 0x110d390.
 * The same 107-entry table is present in lk.bin at file 0x72ef4.
 * SHA256 over 107 * 130-byte entries: 773d8454b35654736a5c597170d80b45febccdc72a79a3399effa15fa7ab0c32.
 */
static struct LCM_setting_table lcm_initialization_setting[] = {
	{0xF0, 5, {0x55, 0xAA, 0x52, 0x08, 0x00}},
	{0xB1, 2, {0xE8, 0x11}},
	{0xB2, 2, {0x25, 0x02}},
	{0xB5, 2, {0x08, 0x00}},
	{0xBC, 2, {0x0F, 0x00}},
	{0xB8, 4, {0x03, 0x06, 0x00, 0x00}},
	{0xBD, 4, {0x01, 0x90, 0x14, 0x14}},
	{0x6F, 1, {0x01}},
	{0xC0, 1, {0x03}},
	{0x6F, 1, {0x02}},
	{0xC1, 1, {0x0D}},
	{0xD9, 3, {0x01, 0x09, 0x70}},
	{0xC5, 3, {0x12, 0x21, 0x00}},
	{0xBB, 2, {0x93, 0x93}},
	{0xF0, 5, {0x55, 0xAA, 0x52, 0x08, 0x01}},
	{0xB3, 2, {0x3C, 0x3C}},
	{0xB4, 2, {0x0F, 0x0F}},
	{0xB9, 2, {0x45, 0x45}},
	{0xBA, 2, {0x14, 0x14}},
	{0xCA, 1, {0x02}},
	{0xCE, 1, {0x04}},
	{0xC3, 2, {0x9B, 0x9B}},
	{0xD8, 2, {0xC0, 0x03}},
	{0xBC, 2, {0x82, 0x01}},
	{0xBD, 2, {0x9E, 0x01}},
	{0xF0, 5, {0x55, 0xAA, 0x52, 0x08, 0x02}},
	{0xB0, 1, {0xC0}},
	{0xD1, 16, {0x01, 0x09, 0x01, 0x0F, 0x01, 0x1F, 0x01, 0x2E, 0x01, 0x38, 0x01, 0x50, 0x01, 0x66, 0x01, 0x8C}},
	{0xD2, 16, {0x01, 0xAB, 0x01, 0xDD, 0x02, 0x07, 0x02, 0x49, 0x02, 0x82, 0x02, 0x84, 0x02, 0xBA, 0x02, 0xF6}},
	{0xD3, 16, {0x03, 0x1B, 0x03, 0x4F, 0x03, 0x70, 0x03, 0x9A, 0x03, 0xB4, 0x03, 0xC8, 0x03, 0xD6, 0x03, 0xDC}},
	{0xD4, 4, {0x03, 0xFD, 0x03, 0xFF}},
	{0xD5, 16, {0x01, 0x3F, 0x01, 0x46, 0x01, 0x52, 0x01, 0x5D, 0x01, 0x68, 0x01, 0x7B, 0x01, 0x8C, 0x01, 0xAA}},
	{0xD6, 16, {0x01, 0xC4, 0x01, 0xF1, 0x02, 0x16, 0x02, 0x54, 0x02, 0x8B, 0x02, 0x8C, 0x02, 0xC0, 0x02, 0xFD}},
	{0xD7, 16, {0x03, 0x1F, 0x03, 0x53, 0x03, 0x72, 0x03, 0x9C, 0x03, 0xB6, 0x03, 0xCE, 0x03, 0xD8, 0x03, 0xE0}},
	{0xD8, 4, {0x03, 0xE6, 0x03, 0xFF}},
	{0xD9, 16, {0x00, 0x00, 0x00, 0x46, 0x00, 0x80, 0x00, 0xA6, 0x00, 0xC4, 0x00, 0xF3, 0x01, 0x16, 0x01, 0x4D}},
	{0xDD, 16, {0x01, 0x77, 0x01, 0xB8, 0x01, 0xEB, 0x02, 0x37, 0x02, 0x76, 0x02, 0x78, 0x02, 0xB1, 0x02, 0xF1}},
	{0xDE, 16, {0x03, 0x16, 0x03, 0x4D, 0x03, 0x6D, 0x03, 0x98, 0x03, 0xB4, 0x03, 0xD0, 0x03, 0xDA, 0x03, 0xDE}},
	{0xDF, 4, {0x03, 0xFC, 0x03, 0xFF}},
	{0xE0, 16, {0x01, 0x09, 0x01, 0x0F, 0x01, 0x1F, 0x01, 0x2E, 0x01, 0x38, 0x01, 0x50, 0x01, 0x66, 0x01, 0x8C}},
	{0xE1, 16, {0x01, 0xAB, 0x01, 0xDD, 0x02, 0x07, 0x02, 0x49, 0x02, 0x82, 0x02, 0x84, 0x02, 0xBA, 0x02, 0xF6}},
	{0xE2, 16, {0x03, 0x1B, 0x03, 0x4F, 0x03, 0x70, 0x03, 0x9A, 0x03, 0xB4, 0x03, 0xC8, 0x03, 0xD6, 0x03, 0xDC}},
	{0xE3, 4, {0x03, 0xFD, 0x03, 0xFF}},
	{0xE4, 16, {0x01, 0x3F, 0x01, 0x46, 0x01, 0x52, 0x01, 0x5D, 0x01, 0x68, 0x01, 0x7B, 0x01, 0x8C, 0x01, 0xAA}},
	{0xE5, 16, {0x01, 0xC4, 0x01, 0xF1, 0x02, 0x16, 0x02, 0x54, 0x02, 0x8B, 0x02, 0x8C, 0x02, 0xC0, 0x02, 0xFD}},
	{0xE6, 16, {0x03, 0x1F, 0x03, 0x53, 0x03, 0x72, 0x03, 0x9C, 0x03, 0xB6, 0x03, 0xCE, 0x03, 0xD8, 0x03, 0xE0}},
	{0xE7, 4, {0x03, 0xE6, 0x03, 0xFF}},
	{0xE8, 16, {0x00, 0x00, 0x00, 0x46, 0x00, 0x80, 0x00, 0xA6, 0x00, 0xC4, 0x00, 0xF3, 0x01, 0x16, 0x01, 0x4D}},
	{0xE9, 16, {0x01, 0x77, 0x01, 0xB8, 0x01, 0xEB, 0x02, 0x37, 0x02, 0x76, 0x02, 0x78, 0x02, 0xB1, 0x02, 0xF1}},
	{0xEA, 16, {0x03, 0x16, 0x03, 0x4D, 0x03, 0x6D, 0x03, 0x98, 0x03, 0xB4, 0x03, 0xD0, 0x03, 0xDA, 0x03, 0xDE}},
	{0xEB, 4, {0x03, 0xFC, 0x03, 0xFF}},
	{0xF0, 5, {0x55, 0xAA, 0x52, 0x08, 0x03}},
	{0xB0, 4, {0x00, 0x00, 0x00, 0x00}},
	{0xB1, 4, {0x00, 0x00, 0x00, 0x00}},
	{0xB2, 7, {0x00, 0x00, 0x06, 0x04, 0x01, 0x40, 0x85}},
	{0xB3, 7, {0x10, 0x07, 0xFC, 0x04, 0x01, 0x40, 0x80}},
	{0xB6, 5, {0xF0, 0x08, 0x00, 0x04, 0x00}},
	{0x6F, 1, {0x05}},
	{0xB6, 5, {0x00, 0x00, 0x01, 0x40, 0x80}},
	{0xBA, 7, {0xC5, 0x07, 0x00, 0x04, 0x01, 0xE0, 0x80}},
	{0xBB, 7, {0xC5, 0x07, 0x00, 0x03, 0x01, 0xE0, 0x80}},
	{0xC0, 7, {0x00, 0x3C, 0x00, 0x00, 0x00, 0x80, 0x80}},
	{0xC1, 7, {0x00, 0x3C, 0x00, 0x00, 0x00, 0x80, 0x80}},
	{0xC4, 2, {0x00, 0x00}},
	{0xEF, 1, {0x41}},
	{0xF0, 5, {0x55, 0xAA, 0x52, 0x08, 0x04}},
	{0xEC, 1, {0x4C}},
	{0xF0, 5, {0x55, 0xAA, 0x52, 0x08, 0x05}},
	{0xB0, 4, {0x13, 0x03, 0x03, 0x01}},
	{0xB1, 2, {0x30, 0x00}},
	{0xB2, 3, {0x02, 0x02, 0x00}},
	{0xB3, 4, {0x82, 0x23, 0x82, 0x9D}},
	{0xB4, 4, {0xC5, 0x75, 0x24, 0x57}},
	{0xB5, 7, {0x00, 0xD4, 0x72, 0x11, 0x11, 0xAB, 0x0A}},
	{0xB6, 6, {0x00, 0x00, 0xD5, 0x72, 0x24, 0x56}},
	{0xB7, 4, {0x5C, 0xDC, 0x5C, 0x5C}},
	{0xB9, 5, {0x0C, 0x00, 0x00, 0x01, 0x00}},
	{0xC0, 5, {0x75, 0x11, 0x11, 0x54, 0x05}},
	{0xC6, 4, {0x00, 0x00, 0x00, 0x00}},
	{0xD0, 5, {0x00, 0x48, 0x08, 0x00, 0x00}},
	{0xD1, 5, {0x00, 0x48, 0x09, 0x00, 0x00}},
	{0xF0, 5, {0x55, 0xAA, 0x52, 0x08, 0x06}},
	{0xB0, 5, {0x02, 0x32, 0x32, 0x08, 0x2F}},
	{0xB1, 5, {0x2E, 0x15, 0x14, 0x13, 0x12}},
	{0xB2, 5, {0x11, 0x10, 0x00, 0x3D, 0x3D}},
	{0xB3, 5, {0x3D, 0x3D, 0x3D, 0x3D, 0x3D}},
	{0xB4, 2, {0x3D, 0x32}},
	{0xB5, 5, {0x03, 0x32, 0x32, 0x09, 0x2F}},
	{0xB6, 5, {0x2E, 0x1B, 0x1A, 0x19, 0x18}},
	{0xB7, 5, {0x17, 0x16, 0x01, 0x3D, 0x3D}},
	{0xB8, 5, {0x3D, 0x3D, 0x3D, 0x3D, 0x3D}},
	{0xB9, 2, {0x3D, 0x32}},
	{0xC0, 5, {0x01, 0x32, 0x32, 0x09, 0x2F}},
	{0xC1, 5, {0x2E, 0x1A, 0x1B, 0x16, 0x17}},
	{0xC2, 5, {0x18, 0x19, 0x03, 0x3D, 0x3D}},
	{0xC3, 5, {0x3D, 0x3D, 0x3D, 0x3D, 0x3D}},
	{0xC4, 2, {0x3D, 0x3D}},
	{0xC5, 5, {0x00, 0x32, 0x32, 0x08, 0x2F}},
	{0xC6, 5, {0x2E, 0x14, 0x15, 0x10, 0x11}},
	{0xC7, 5, {0x12, 0x13, 0x02, 0x3D, 0x3D}},
	{0xC8, 5, {0x3D, 0x3D, 0x3D, 0x3D, 0x3D}},
	{0xC9, 2, {0x3D, 0x3D}},
	{0x11, 0, {}},
	{REGFLAG_DELAY, 120, {}},
	{0x29, 0, {}},
	{REGFLAG_DELAY, 20, {}},
	{REGFLAG_END_OF_TABLE, 0x00, {}},
};

/* Suspend sequence */
/*
 * v4: byte-for-byte command payload from kernel.elf VA 0xffffffc00118cf40, file 0x110d100.
 * The same 5-entry table is present in lk.bin at file 0x72c68.
 * SHA256 over 5 * 130-byte entries: 254baa7a6735e8349215c6ed5fbdd67c9c57ff47090f863ea6afb320a3b19974.
 */
static struct LCM_setting_table lcm_suspend_setting[] = {
	{0x28, 0, {}},
	{REGFLAG_DELAY, 50, {}},
	{0x10, 0, {}},
	{REGFLAG_DELAY, 200, {}},
	{REGFLAG_END_OF_TABLE, 0x00, {}},
};

/* --------------------------------------------------------------------------- */
/* Helper Functions */
/* --------------------------------------------------------------------------- */
static void push_table(struct LCM_setting_table *table, unsigned int count, unsigned char force_update)
{
    unsigned int i;
    for (i = 0; i < count; i++) {
        unsigned cmd = table[i].cmd;
        switch (cmd) {
        case REGFLAG_DELAY:
            LCM_MDELAY(table[i].count);
            break;
        case REGFLAG_END_OF_TABLE:
            return;
        default:
            dsi_set_cmdq_V2(cmd, table[i].count, table[i].para_list, force_update);
        }
    }
}

/* --------------------------------------------------------------------------- */
/* Core Functions */
/* --------------------------------------------------------------------------- */
static void lcm_set_util_funcs(const LCM_UTIL_FUNCS *util)
{
    memcpy(&lcm_util, util, sizeof(LCM_UTIL_FUNCS));
}

static void lcm_get_params(LCM_PARAMS *params)
{
    memset(params, 0, sizeof(LCM_PARAMS));

    params->type = LCM_TYPE_DSI;
    params->width = FRAME_WIDTH;
    params->height = FRAME_HEIGHT;
    params->lcm_if = LCM_INTERFACE_DSI_DUAL;
    params->lcm_cmd_if = LCM_INTERFACE_DSI_DUAL;

    /* kernel.elf lcm_get_params direct writes: mode=2, lanes=4. */
    params->dsi.mode = SYNC_EVENT_VDO_MODE;
    params->dsi.LANE_NUM = LCM_FOUR_LANE;

    params->dsi.data_format.color_order = LCM_COLOR_ORDER_RGB;
    params->dsi.data_format.trans_seq = LCM_DSI_TRANS_SEQ_MSB_FIRST;
    params->dsi.data_format.padding = LCM_DSI_PADDING_ON_LSB;
    params->dsi.data_format.format = LCM_DSI_FORMAT_RGB888;

    params->dsi.packet_size = 256;
    params->dsi.PS = LCM_PACKED_PS_24BIT_RGB888;
    params->dsi.word_count = FRAME_WIDTH * 3;

    params->dsi.vertical_sync_active = 4;
    params->dsi.vertical_backporch = 12;
    params->dsi.vertical_frontporch = 14;
    params->dsi.vertical_active_line = FRAME_HEIGHT;

    params->dsi.horizontal_sync_active = 8;
    params->dsi.horizontal_backporch = 200;
    params->dsi.horizontal_frontporch = 200;
    params->dsi.horizontal_active_pixel = FRAME_WIDTH;

    params->dsi.PLL_CLOCK = 400;

    params->physical_width = 147;
    params->physical_height = 197;

    params->dsi.ssc_disable = 1;

    /*
     * The factory kernel writes 1 at LCM_PARAMS offsets 0x2b0 and
     * 0x2bc. Its DSI block starts at 0x1cc, four bytes earlier than
     * this tree's block at 0x1d0. The relative offsets therefore map
     * to ufoe_enable (+0xe4) and ufoe_params.lr_mode_en (+0xf0), not
     * cont_clock/clk_lp_per_line_enable.
     *
     * LR mode splits the 1536-pixel frame between the two DSI ports.
     * Without it, both ports receive the whole frame and the panel
     * shows two identical 768-pixel-wide copies side by side.
     */
    params->dsi.ufoe_enable = 1;
    params->dsi.ufoe_params.lr_mode_en = 1;
}

static void lcm_set_gpio_output(int gpio, int value)
{
    int ret;

    if (!gpio_is_valid(gpio)) {
        pr_err("[Kernel/LCM] invalid GPIO %d\n", gpio);
        return;
    }

    ret = gpio_direction_output(gpio, value);
    if (ret)
        pr_err("[Kernel/LCM] GPIO%d output %d failed: %d\n",
               gpio, value, ret);
}

/* --------------------------------------------------------------------------- */
/* DIO5632 Power Control */
/* --------------------------------------------------------------------------- */
static void lcm_dio5632_enable(void)
{
    int val;
    int ret;

    pr_info("[Kernel/LCM] Enabling DIO5632 bias rails\n");

    /*
     * kernel.elf lcm_resume ensures registers 0x00/0x01 are 0x0f.
     * DIO5632 V1.3 PDF: 0x00 is VPOS, 0x01 is VNEG; 0x0f means +/-5.5V.
     */
    val = dio5632_read_byte(0x00);
    if (val != 0x0F) {
        ret = dio5632_write_byte(0x00, 0x0F);
        if (ret < 0)
            pr_err("dio5632_write_byte(0x00,0x0F) failed: %d\n", ret);
    }

    val = dio5632_read_byte(0x01);
    if (val != 0x0F) {
        ret = dio5632_write_byte(0x01, 0x0F);
        if (ret < 0)
            pr_err("dio5632_write_byte(0x01,0x0F) failed: %d\n", ret);
    }

    LCM_MDELAY(30);
}

/* --------------------------------------------------------------------------- */
/* LCM Initialization */
/* --------------------------------------------------------------------------- */
static void lcm_init(void)
{
    pr_warn("[Kernel/LCM] lcm_init() enter\n");
    /*
     * The bootloader has already initialized the panel. The stock kernel
     * callback only clears its suspend state here.
     */
    lcm_suspended = false;
}

static void lcm_suspend(void)
{
    pr_warn("[Kernel/LCM] lcm_suspend() enter\n");
    lcm_suspended = true;

    if (get_boot_mode() == RECOVERY_BOOT) {
        pr_info("[Kernel/LCM] skip suspend in recovery boot\n");
        return;
    }

    if (upmu_get_rgs_chrdet()) {
        pr_info("[Kernel/LCM] charger detected, skip suspend\n");
        return;
    }

    push_table(lcm_suspend_setting,
               sizeof(lcm_suspend_setting) / sizeof(struct LCM_setting_table),
               1);
    lcm_set_gpio_output(gpio_lcd_rst_en, 0);
    LCM_MDELAY(20);
    lcm_set_gpio_output(gpio_lcd_pwr_en, 0);
    LCM_MDELAY(100);
    lcm_set_gpio_output(gpio_lcd_bias_en, 0);
    LCM_MDELAY(20);
}

static void lcm_resume(void)
{
    pr_warn("[Kernel/LCM] lcm_resume() enter\n");
    lcm_suspended = false;

    if (get_boot_mode() == RECOVERY_BOOT) {
        pr_info("[Kernel/LCM] skip resume in recovery boot\n");
        return;
    }

    lcm_set_gpio_output(gpio_lcd_rst_en, 0);
    LCM_MDELAY(10);
    lcm_set_gpio_output(gpio_lcd_pwr_en, 1);
    LCM_MDELAY(30);
    lcm_set_gpio_output(gpio_lcd_rst_en, 1);
    LCM_MDELAY(10);
    lcm_set_gpio_output(gpio_lcd_rst_en, 0);
    LCM_MDELAY(10);
    lcm_set_gpio_output(gpio_lcd_rst_en, 1);
    LCM_MDELAY(30);
    lcm_set_gpio_output(gpio_lcd_bias_en, 1);
    LCM_MDELAY(10);

    lcm_dio5632_enable();
    push_table(lcm_initialization_setting,
               sizeof(lcm_initialization_setting) /
               sizeof(struct LCM_setting_table),
               1);
}

void open_lcm_pwr_en(void)
{
    if (get_boot_mode() == RECOVERY_BOOT || !lcm_is_p097)
        return;

    lcm_set_gpio_output(gpio_lcd_pwr_en, 1);
    LCM_MDELAY(10);
}
EXPORT_SYMBOL(open_lcm_pwr_en);

static int lcm_request_gpio(struct device *dev, const char *property,
                            const char *label, int *gpio)
{
    int ret;

    *gpio = of_get_named_gpio(dev->of_node, property, 0);
    if (!gpio_is_valid(*gpio)) {
        dev_err(dev, "invalid %s GPIO: %d\n", property, *gpio);
        return *gpio < 0 ? *gpio : -EINVAL;
    }

    ret = devm_gpio_request(dev, *gpio, label);
    if (ret)
        dev_err(dev, "failed to request %s GPIO%d: %d\n",
                property, *gpio, ret);

    return ret;
}

static int p097pfgah1_lcm_probe(struct platform_device *pdev)
{
    int ret;

    ret = lcm_request_gpio(&pdev->dev, "gpio_edp_lcm_rst_en",
                           "GPIO_LCD_IT_RST_EN", &gpio_lcd_it_rst_en);
    if (ret)
        return ret;
    ret = lcm_request_gpio(&pdev->dev, "gpio_lcm_rst_en",
                           "GPIO_LCD_RST_EN", &gpio_lcd_rst_en);
    if (ret)
        return ret;
    ret = lcm_request_gpio(&pdev->dev, "gpio_lcm_bias_en",
                           "GPIO_LCD_BIAS_EN", &gpio_lcd_bias_en);
    if (ret)
        return ret;
    ret = lcm_request_gpio(&pdev->dev, "gpio_lcm_pwr_en",
                           "GPIO_LCD_PWR_EN", &gpio_lcd_pwr_en);
    if (ret)
        return ret;

    lcm_set_gpio_output(gpio_lcd_it_rst_en, 0);
    lcm_is_p097 = true;
    dev_info(&pdev->dev, "P097PFGAH1 panel GPIOs initialized\n");
    return 0;
}

static const struct of_device_id p097pfgah1_lcm_of_match[] = {
    { .compatible = "mediatek,mt6797-lcm" },
    {}
};
MODULE_DEVICE_TABLE(of, p097pfgah1_lcm_of_match);

static struct platform_driver p097pfgah1_lcm_platform_driver = {
    .probe = p097pfgah1_lcm_probe,
    .driver = {
        .name = LCM_ID_NAME,
        .owner = THIS_MODULE,
        .of_match_table = p097pfgah1_lcm_of_match,
    },
};

static int __init p097pfgah1_lcm_platform_init(void)
{
    return platform_driver_register(&p097pfgah1_lcm_platform_driver);
}
late_initcall(p097pfgah1_lcm_platform_init);

/* --------------------------------------------------------------------------- */
/* LCM Driver Structure */
/* --------------------------------------------------------------------------- */
LCM_DRIVER p097pfgah1_qxga_dsi_vdo_lcm_drv = {
    .name = LCM_ID_NAME,
    .set_util_funcs = lcm_set_util_funcs,
    .get_params = lcm_get_params,
    .init = lcm_init,
    .suspend = lcm_suspend,
    .resume = lcm_resume,
};

MODULE_DESCRIPTION("P097PFGAH1 QXGA DSI panel driver");
MODULE_LICENSE("GPL");
