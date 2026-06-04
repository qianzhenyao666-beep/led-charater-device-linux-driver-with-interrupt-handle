/*
 * Character device (misc) LED GPIO driver with button IRQ handling
 * - Registers a misc character device `/dev/led_gpio` for user interaction
 * - Read returns an unsigned int: number of IRQ events since last read
 * - Supports poll/select to wait for IRQ events
 * - IRQ handler toggles the LED GPIO and signals waiting readers
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/errno.h>
#include <linux/slab.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/wait.h>
#include <linux/poll.h>
#include <linux/atomic.h>

static int led_gpio = 21;     /* default LED GPIO number */
static int button_gpio = 20;  /* default button GPIO number */
module_param(led_gpio, int, 0444);
MODULE_PARM_DESC(led_gpio, "GPIO number connected to LED");
module_param(button_gpio, int, 0444);
MODULE_PARM_DESC(button_gpio, "GPIO number connected to button (IRQ)");

static unsigned int button_irq = 0;
static atomic_t irq_count;
static atomic_t data_available;
static wait_queue_head_t irq_wq;
static bool led_state = false;

static irqreturn_t button_irq_handler(int irq, void *dev_id)
{
    led_state = !led_state;
    gpio_set_value(led_gpio, led_state);
    atomic_inc(&irq_count);
    atomic_set(&data_available, 1);
    wake_up_interruptible(&irq_wq);
    pr_info("led_gpio: IRQ %u fired, led=%d, count=%d\n", irq, led_state, atomic_read(&irq_count));
    return IRQ_HANDLED;
}

static ssize_t led_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
    unsigned int events;
    int ret;

    if (count < sizeof(unsigned int))
        return -EINVAL;

    if (!(file->f_flags & O_NONBLOCK)) {
        ret = wait_event_interruptible(irq_wq, atomic_read(&data_available));
        if (ret)
            return ret;
    }

    events = atomic_xchg(&irq_count, 0);
    atomic_set(&data_available, 0);

    if (copy_to_user(buf, &events, sizeof(events)))
        return -EFAULT;

    return sizeof(events);
}

static ssize_t led_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
    char kbuf[16];
    unsigned long val = 0;

    if (count == 0 || count >= sizeof(kbuf))
        return -EINVAL;

    if (copy_from_user(kbuf, buf, count))
        return -EFAULT;
    kbuf[count] = '\0';

    if (kstrtoul(kbuf, 0, &val) < 0)
        return -EINVAL;

    /* set LED state: 0 = off, non-zero = on */
    led_state = (val != 0);
    gpio_set_value(led_gpio, led_state);

    pr_info("led_gpio_chr: userspace set led=%lu\n", val);
    return count;
}

static unsigned int led_poll(struct file *file, poll_table *wait)
{
    poll_wait(file, &irq_wq, wait);
    if (atomic_read(&data_available))
        return POLLIN | POLLRDNORM;
    return 0;
}

static int led_open(struct inode *inode, struct file *file)
{
    return 0;
}

static int led_release(struct inode *inode, struct file *file)
{
    return 0;
}

static const struct file_operations led_fops = {
    .owner = THIS_MODULE,
    .read = led_read,
    .write = led_write,
    .poll = led_poll,
    .open = led_open,
    .release = led_release,
};

static struct miscdevice led_misc = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "led_gpio",
    .fops = &led_fops,
};

static int __init led_gpio_irq_init(void)
{
    int ret;

    pr_info("led_gpio: init (led=%d button=%d)\n", led_gpio, button_gpio);

    atomic_set(&irq_count, 0);
    atomic_set(&data_available, 0);
    init_waitqueue_head(&irq_wq);

    ret = gpio_request(led_gpio, "led_gpio");
    if (ret) {
        pr_err("led_gpio: failed to request LED GPIO %d: %d\n", led_gpio, ret);
        return ret;
    }
    ret = gpio_direction_output(led_gpio, 0);
    if (ret) {
        pr_err("led_gpio: failed to set LED GPIO %d as output: %d\n", led_gpio, ret);
        gpio_free(led_gpio);
        return ret;
    }

    ret = gpio_request(button_gpio, "button_gpio");
    if (ret) {
        pr_err("led_gpio: failed to request button GPIO %d: %d\n", button_gpio, ret);
        gpio_free(led_gpio);
        return ret;
    }
    ret = gpio_direction_input(button_gpio);
    if (ret) {
        pr_err("led_gpio: failed to set button GPIO %d as input: %d\n", button_gpio, ret);
        gpio_free(button_gpio);
        gpio_free(led_gpio);
        return ret;
    }

    button_irq = gpio_to_irq(button_gpio);
    if ((int)button_irq < 0) {
        pr_err("led_gpio: gpio_to_irq failed for %d: %d\n", button_gpio, (int)button_irq);
        gpio_free(button_gpio);
        gpio_free(led_gpio);
        return (int)button_irq;
    }

    ret = request_irq(button_irq,
                      button_irq_handler,
                      IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING,
                      "led_gpio_button_irq",
                      NULL);
    if (ret) {
        pr_err("led_gpio: request_irq failed %u: %d\n", button_irq, ret);
        gpio_free(button_gpio);
        gpio_free(led_gpio);
        return ret;
    }

    ret = misc_register(&led_misc);
    if (ret) {
        pr_err("led_gpio: misc_register failed: %d\n", ret);
        free_irq(button_irq, NULL);
        gpio_free(button_gpio);
        gpio_free(led_gpio);
        return ret;
    }

    pr_info("led_gpio: registered misc device /dev/%s and IRQ %u\n", led_misc.name, button_irq);
    return 0;
}

static void __exit led_gpio_irq_exit(void)
{
    pr_info("led_gpio: exit\n");
    misc_deregister(&led_misc);
    free_irq(button_irq, NULL);
    gpio_set_value(led_gpio, 0);
    gpio_free(button_gpio);
    gpio_free(led_gpio);
}

module_init(led_gpio_irq_init);
module_exit(led_gpio_irq_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Generated by assistant");
MODULE_DESCRIPTION("Character device LED GPIO driver with IRQ handler");
