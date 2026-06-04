# led-charater-device-linux-driver-with-interrupt-handle

LED GPIO Character Device Driver (led_gpio)

Overview
- This kernel module registers a misc character device `/dev/led_gpio`.
- It controls an LED GPIO (output) and registers an IRQ for a button GPIO (input).
- On button IRQ the driver toggles the LED and notifies user-space readers.

Files
- led_gpio_irq_driver.c: kernel module source
- Makefile: builds the module

Build
```
make
```

Install
```
sudo insmod led_gpio_irq_driver.ko led_gpio=21 button_gpio=20
# check dmesg for messages
dmesg | tail -n 20
# device node created under /dev/led_gpio (misc device)
ls -l /dev/led_gpio
```

Basic test
- Blocking read (returns 1 byte when an IRQ occurs):
```
# as root or with sudo
cat /dev/led_gpio
# will block until button is pressed/released
```

- Non-blocking read:
```
# open in non-blocking mode from C or using dd
dd if=/dev/led_gpio of=- bs=1 count=1 iflag=nonblock
```

- Poll/select example (Python):
```python
import os, select
fd = os.open('/dev/led_gpio', os.O_RDONLY)
p = select.poll()
p.register(fd, select.POLLIN)
while True:
    events = p.poll()
    for fd, flag in events:
        b = os.read(fd, 1)
        print('event:', b)
```

Unload
```
sudo rmmod led_gpio_irq_driver
```

Notes and safety
- Use correct GPIO numbers for your board.
- Run only on systems where you have kernel headers and permission to load modules.
- This example is for learning and needs adaptation for production (error handling, concurrency, device tree integration, etc.).

Control LED from userspace
- Turn LED on:
```
# write '1' (no newline) to device
echo -n 1 > /dev/led_gpio
```
- Turn LED off:
```
echo -n 0 > /dev/led_gpio
```
You can also use `printf` if your shell's `echo` appends a newline:
```
printf '\x01' > /dev/led_gpio  # on
printf '\x00' > /dev/led_gpio  # off
```

Build and helper targets
```
make        # build module
make insmod # build then insmod (asks for sudo)
make rmmod  # remove module (needs sudo)
```
