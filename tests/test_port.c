// SPDX-License-Identifier: BSD-3-Clause
#include <assert.h>

#define ftdi_new mock_ftdi_new
#define ftdi_free mock_ftdi_free
#define ftdi_usb_find_all mock_ftdi_usb_find_all
#define ftdi_list_free mock_ftdi_list_free
#define ftdi_set_interface mock_ftdi_set_interface
#define ftdi_usb_open_dev mock_ftdi_usb_open_dev
#define ftdi_usb_close mock_ftdi_usb_close
#define ftdi_get_error_string mock_ftdi_get_error_string
#define libusb_get_port_numbers mock_libusb_get_port_numbers
#define libusb_get_bus_number mock_libusb_get_bus_number
#include "../port.c"

static struct ftdi_context mock_context;
static struct ftdi_device_list devices[2];
static char usb_devices[2];
static int live, count, interface_error, open_error, opened;

struct ftdi_context *mock_ftdi_new(void)
{
	assert(!live);
	live = 1;
	return &mock_context;
}

void mock_ftdi_free(struct ftdi_context *ftdi)
{
	assert(ftdi == &mock_context && live);
	live = 0;
}

int mock_ftdi_usb_find_all(struct ftdi_context *ftdi, struct ftdi_device_list **list,
			  int vendor, int product)
{
	assert(ftdi == &mock_context && live && vendor == 0x0403 && product == 0x6011);
	*list = count > 0 ? &devices[0] : NULL;
	for (int i = 0; i < count && i < 2; i++) {
		devices[i].dev = (libusb_device *)&usb_devices[i];
		devices[i].next = i == 0 && count > 1 ? &devices[1] : NULL;
	}
	return count;
}

void mock_ftdi_list_free(struct ftdi_device_list **list)
{
	*list = NULL;
}

int mock_ftdi_set_interface(struct ftdi_context *ftdi, enum ftdi_interface interface)
{
	assert(ftdi == &mock_context && interface == INTERFACE_B);
	return interface_error;
}

int mock_ftdi_usb_open_dev(struct ftdi_context *ftdi, libusb_device *device)
{
	assert(ftdi == &mock_context && device == devices[1].dev);
	opened++;
	return open_error;
}

int mock_ftdi_usb_close(struct ftdi_context *ftdi)
{
	assert(ftdi == &mock_context && live);
	return 0;
}

const char *mock_ftdi_get_error_string(struct ftdi_context *ftdi)
{
	assert(ftdi == &mock_context);
	return "mock failure";
}

int mock_libusb_get_port_numbers(libusb_device *device, uint8_t *ports, int capacity)
{
	assert(capacity >= 7);
	memset(ports, 255, 7);
	ports[6] -= device == devices[0].dev;
	return 7;
}

uint8_t mock_libusb_get_bus_number(libusb_device *device)
{
	(void)device;
	return 255;
}

void test_port_open(void)
{
	struct ftdi_info fi = {0};
	char ids[MAX_NUMBER_OF_USB_DEVICES][MAX_LOCATION_ID_LENGTH];
	int found = 0;

	count = -1;
	assert(ft_open_channel(&fi, 2) != 0 && !fi.isinit && !fi.ftdi && !live);
	count = 2;
	assert(ft_list_devices(ids, &found, LIST_DEVICE_MODE_OUTPUT) == 0);
	assert(found == 2 && !live && strcmp(ids[0], ids[1]));
	assert(strcmp(ids[1], "255-255.255.255.255.255.255.255") == 0);
	assert(ft_open_channel(&fi, 2) != 0 && !live && !opened);
	interface_error = -1;
	assert(ft_open_channel_by_id(&fi, 2, ids[1]) != 0 && !live && !opened);
	interface_error = 0;
	open_error = -1;
	assert(ft_open_channel_by_id(&fi, 2, ids[1]) != 0 && !fi.isinit && !fi.ftdi && !live);
	open_error = 0;
	assert(ft_open_channel_by_id(&fi, 2, ids[1]) == 0 && fi.isinit && live);
	assert(strcmp(fi.location_id, ids[1]) == 0);
	assert(ft_close(&fi) == 0 && !fi.isinit && !fi.ftdi && !live);
	assert(fi.location_id[0] == '\0');
	assert(ft_close(&fi) == 0 && opened == 2);
}
