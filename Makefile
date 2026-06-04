obj-m += led_gpio_irq_driver.o

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)

all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

insmod: all
	@echo "Inserting module..."
	sudo insmod $(PWD)/led_gpio_irq_driver.ko
	@echo "Done. Check dmesg for messages."

rmmod:
	@echo "Removing module..."
	sudo rmmod led_gpio_irq_driver || true
	@echo "Done."
