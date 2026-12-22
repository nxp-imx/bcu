// SPDX-License-Identifier: BSD-3-Clause
#include <assert.h>

#define ftdi_new mock_ftdi_new
#define ftdi_free mock_ftdi_free
#define ftdi_usb_find_all mock_ftdi_usb_find_all
#define ftdi_list_free mock_ftdi_list_free
#define ftdi_set_interface mock_ftdi_set_interface
#define ftdi_usb_open_dev mock_ftdi_usb_open_dev
#define ftdi_usb_close mock_ftdi_usb_close
#define ftdi_tcioflush mock_ftdi_tcioflush
#define ftdi_usb_purge_buffers mock_ftdi_usb_purge_buffers
#define ftdi_get_library_version mock_ftdi_get_library_version
#define ftdi_get_error_string mock_ftdi_get_error_string
#define ftdi_set_eeprom_value mock_ftdi_set_eeprom_value
#define ftdi_erase_eeprom mock_ftdi_erase_eeprom
#define ftdi_get_eeprom_value mock_ftdi_get_eeprom_value
#define ftdi_eeprom_build mock_ftdi_eeprom_build
#define ftdi_write_eeprom mock_ftdi_write_eeprom
#define ftdi_read_eeprom mock_ftdi_read_eeprom
#define ftdi_get_eeprom_buf mock_ftdi_get_eeprom_buf
#define ftdi_set_eeprom_buf mock_ftdi_set_eeprom_buf
#define ftdi_read_eeprom_location mock_ftdi_read_eeprom_location
#define ftdi_eeprom_decode mock_ftdi_eeprom_decode
#define ftdi_eeprom_get_strings mock_ftdi_eeprom_get_strings
#define libusb_get_port_numbers mock_libusb_get_port_numbers
#define libusb_get_bus_number mock_libusb_get_bus_number
#include <ftdi.h>

/* libftdi headers differ on const for the EEPROM strings. Redirect the call
 * in port.c without renaming the declaration in ftdi.h. */
static int mock_ftdi_eeprom_initdefaults(struct ftdi_context *ftdi, const char *manufacturer,
					const char *product, const char *serial);
#define ftdi_eeprom_initdefaults mock_ftdi_eeprom_initdefaults
#include "../port.c"
#include "../bcu_ftdi_eeprom.h"

static struct ftdi_context mock_context;
static struct ftdi_device_list devices[2];
static char usb_devices[2];
static int live, count, interface_error, open_error, opened;
static int flush_status;

#if defined(__linux__) && !defined(SIO_TCIFLUSH)
static int libftdi_minor = 4;

struct ftdi_version_info mock_ftdi_get_library_version(void)
{
	return (struct ftdi_version_info){.major = 1, .minor = libftdi_minor};
}
#endif

struct ftdi_context *mock_ftdi_new(void)
{
	assert(!live);
	live = 1;
	mock_context.module_detach_mode = AUTO_DETACH_SIO_MODULE;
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

#if defined(SIO_TCIFLUSH)
int mock_ftdi_tcioflush(struct ftdi_context *ftdi)
#else
int mock_ftdi_usb_purge_buffers(struct ftdi_context *ftdi)
#endif
{
	assert(ftdi == &mock_context && live);
	return flush_status;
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

enum eeprom_stage {
	INIT_DEFAULTS, SET_VALUE, SET_IMAGE, ERASE, GET_CHIP, BUILD, WRITE,
	READ, GET_SIZE, GET_IMAGE, DECODE, GET_SERIAL,
};

static struct {
	enum eeprom_stage stages[16];
	int calls, fail_at, fail_status, chip, size;
	int upper_reads, upper_status;
	unsigned short upper_word;
	unsigned char image[FTDI_EEPROM_IMAGE_MAX];
} eeprom_port;

static int eeprom_step(struct ftdi_context *ftdi, enum eeprom_stage stage)
{
	assert(ftdi == &mock_context && eeprom_port.calls < 16);
	eeprom_port.stages[eeprom_port.calls++] = stage;
	return eeprom_port.calls == eeprom_port.fail_at ? eeprom_port.fail_status : 0;
}

static void reset_eeprom_port(int fail_at)
{
	memset(&eeprom_port, 0, sizeof(eeprom_port));
	eeprom_port.fail_at = fail_at;
	eeprom_port.fail_status = -6;
	eeprom_port.chip = 0x46;
	eeprom_port.size = 0x80;
	eeprom_port.upper_word = 0xffff;
	eeprom_port.image[0x18] = 0x46;
	eeprom_port.image[0x12] = 0x40;
	eeprom_port.image[0x13] = 14;
	memset(eeprom_port.image + FTDI_EEPROM_UAREA_START, 0x0d, BCU_FTDI_EEPROM_USE_LEN);
	memcpy(eeprom_port.image + 128, eeprom_port.image, 128);
}

static int mock_ftdi_eeprom_initdefaults(struct ftdi_context *ftdi, const char *manufacturer,
					const char *product, const char *serial)
{
	assert(!manufacturer && !product && strcmp(serial, "AB1234") == 0);
	return eeprom_step(ftdi, INIT_DEFAULTS);
}

int mock_ftdi_set_eeprom_value(struct ftdi_context *ftdi, enum ftdi_eeprom_value key, int value)
{
	assert((key == MAX_POWER && value == 100) ||
	       (key == CHIP_TYPE && value == eeprom_port.chip) ||
	       ((key == CHANNEL_A_DRIVER || key == CHANNEL_B_DRIVER || key == CHANNEL_C_DRIVER ||
		 key == CHANNEL_D_DRIVER) && value == DRIVER_VCP));
	return eeprom_step(ftdi, SET_VALUE);
}

int mock_ftdi_set_eeprom_buf(struct ftdi_context *ftdi, const unsigned char *data, int size)
{
	unsigned int start = data[0x0e] & (size - 1);
	unsigned int serial = data[0x12] & (size - 1);

	assert(size == eeprom_port.size && data[FTDI_EEPROM_UAREA_START] == 0x0d);
	assert(start >= FTDI_EEPROM_UAREA_START + BCU_FTDI_EEPROM_USE_LEN);
	assert(data[start] == 2 && data[start + 1] == 3 && data[serial + 2] == 'A');
	return eeprom_step(ftdi, SET_IMAGE);
}

int mock_ftdi_erase_eeprom(struct ftdi_context *ftdi)
{
	return eeprom_step(ftdi, ERASE);
}

int mock_ftdi_get_eeprom_value(struct ftdi_context *ftdi, enum ftdi_eeprom_value key, int *value)
{
	assert(key == CHIP_TYPE || key == CHIP_SIZE);
	int status = eeprom_step(ftdi, key == CHIP_TYPE ? GET_CHIP : GET_SIZE);
	if (!status)
		*value = key == CHIP_TYPE ? eeprom_port.chip : eeprom_port.size;
	return status;
}

int mock_ftdi_eeprom_build(struct ftdi_context *ftdi)
{
	const unsigned char strings[] = {2, 3, 2, 3, 4, 3, 'A', 0, 2, 3, 0};
	int status = eeprom_step(ftdi, BUILD);
	unsigned int offset = 0x9a & (eeprom_port.size - 1);

	if (!status) {
		eeprom_port.image[0x0e] = 0x9a;
		eeprom_port.image[0x10] = 0x9c;
		eeprom_port.image[0x12] = 0x9e;
		eeprom_port.image[0x13] = 4;
		memcpy(eeprom_port.image + offset, strings, sizeof(strings));
	}
	return status ? status : 42; /* libftdi build has a nonzero success value. */
}

int mock_ftdi_write_eeprom(struct ftdi_context *ftdi)
{
	return eeprom_step(ftdi, WRITE);
}

int mock_ftdi_read_eeprom(struct ftdi_context *ftdi)
{
	return eeprom_step(ftdi, READ);
}

int mock_ftdi_read_eeprom_location(struct ftdi_context *ftdi, int address, unsigned short *value)
{
	assert(ftdi == &mock_context && address == 0x80 + eeprom_port.upper_reads++);
	*value = eeprom_port.upper_word;
	return eeprom_port.upper_status;
}

int mock_ftdi_get_eeprom_buf(struct ftdi_context *ftdi, unsigned char *buf, int size)
{
	int status = eeprom_step(ftdi, GET_IMAGE);

	assert(size == sizeof(eeprom_port.image));
	if (!status)
		memcpy(buf, eeprom_port.image, size);
	return status;
}

int mock_ftdi_eeprom_decode(struct ftdi_context *ftdi, int verbose)
{
	assert(verbose == 0);
	return eeprom_step(ftdi, DECODE);
}

int mock_ftdi_eeprom_get_strings(struct ftdi_context *ftdi, char *manufacturer, int mfr_len,
				 char *product, int prod_len, char *serial, int serial_len)
{
	assert(!manufacturer && !product && mfr_len == 0 && prod_len == 0 && serial_len >= 7);
	strcpy(serial, "AB1234");
	return eeprom_step(ftdi, GET_SERIAL);
}

static void test_eeprom_port(void)
{
	static const enum eeprom_stage write_stages[] = {
		READ, GET_IMAGE, INIT_DEFAULTS, SET_VALUE, SET_VALUE, SET_VALUE, SET_VALUE,
		SET_VALUE, SET_VALUE, BUILD, GET_IMAGE, SET_IMAGE, WRITE,
	};
	static const enum eeprom_stage read_stages[] = {READ, GET_SIZE, GET_IMAGE, DECODE, GET_SERIAL};
	int write_count = sizeof(write_stages) / sizeof(write_stages[0]);
	int read_count = sizeof(read_stages) / sizeof(read_stages[0]);
	struct ftdi_info fi = {.ftdi = &mock_context, .isinit = 1};
	unsigned char data[BCU_FTDI_EEPROM_USE_LEN], serial[BCU_FTDI_EEPROM_SN_LEN];
	unsigned char expected[sizeof(data)];
	const unsigned int addr = FTDI_EEPROM_UAREA_START;

	mock_context.type = TYPE_4232H;
	memset(expected, 0x0d, sizeof(expected));
	for (int failure = 0; failure <= write_count; failure++) {
		int calls = failure ? failure : write_count;

		reset_eeprom_port(failure);
		memcpy(data, expected, sizeof(data));
		memcpy(serial, "AB1234", sizeof(serial));
		assert(ft_write_eeprom(&fi, addr, data, sizeof(data), serial) == (failure ? -6 : 0));
		assert(calls == eeprom_port.calls);
		assert(memcmp(write_stages, eeprom_port.stages, calls * sizeof(write_stages[0])) == 0);
	}
	reset_eeprom_port(0);
	eeprom_port.image[0x18] = 0xff;
	assert(ft_write_eeprom(&fi, addr, data, sizeof(data), serial) < 0 && eeprom_port.calls == 2);
	reset_eeprom_port(0);
	eeprom_port.size = 256;
	eeprom_port.chip = eeprom_port.image[0x18] = 0x66;
	assert(ft_write_eeprom(&fi, addr, data, sizeof(data), serial) == 0);
	assert(!memcmp(write_stages, eeprom_port.stages, sizeof(write_stages)));
	reset_eeprom_port(0);
	memset(eeprom_port.image, 0xff, sizeof(eeprom_port.image));
	eeprom_port.upper_word = 0x0000;
	assert(ft_write_eeprom(&fi, addr, data, sizeof(data), serial) < 0 && eeprom_port.calls == 2);
	reset_eeprom_port(0);
	memset(eeprom_port.image, 0xff, sizeof(eeprom_port.image));
	eeprom_port.upper_status = -6;
	assert(ft_write_eeprom(&fi, addr, data, sizeof(data), serial) == -6 && eeprom_port.calls == 2);
	reset_eeprom_port(0);
	memset(eeprom_port.image, 0xff, sizeof(eeprom_port.image));
	assert(ft_write_eeprom(&fi, addr, data, sizeof(data), serial) == 0);
	assert(eeprom_port.upper_reads == 128 && eeprom_port.stages[2] == ERASE &&
	       eeprom_port.stages[3] == GET_CHIP && eeprom_port.calls == write_count + 2);
	reset_eeprom_port(1);
	assert(ft_erase_eeprom(&fi) == -6 && eeprom_port.calls == 1);
	reset_eeprom_port(0);
	assert(ft_write_eeprom(&fi, 255, data, sizeof(data), serial) < 0 && !eeprom_port.calls);
	for (int failure = 0; failure <= read_count; failure++) {
		int calls = failure ? failure : read_count;

		reset_eeprom_port(failure);
		memset(data, 0xa5, sizeof(data));
		memcpy(serial, "OLD001", sizeof(serial));
		assert(ft_read_eeprom(&fi, addr, data, sizeof(data), serial) == (failure ? -6 : 0));
		assert(calls == eeprom_port.calls);
		assert(memcmp(read_stages, eeprom_port.stages, calls * sizeof(read_stages[0])) == 0);
		assert(strcmp((char *)serial, failure ? "OLD001" : "AB1234") == 0);
		for (size_t i = 0; i < sizeof(data); i++)
			assert(data[i] == (failure ? 0xa5 : expected[i]));
	}
	reset_eeprom_port(0);
	assert(ft_read_eeprom(&fi, 0x7f, data, sizeof(data), serial) < 0 && eeprom_port.calls == 2);
	reset_eeprom_port(0);
	eeprom_port.image[0x13] = 0x50;
	assert(ft_read_eeprom(&fi, addr, data, sizeof(data), serial) == -1 && eeprom_port.calls == 3);
}

static void test_blank_ftdi_eeprom(void)
{
	const int blank_sizes[] = {-1, 0x80};
	const int invalid_sizes[] = {-2, 0, 0x60, 0x101};
	const unsigned int addr = FTDI_EEPROM_UAREA_START;
	struct ftdi_info fi = {.ftdi = &mock_context, .isinit = 1};
	unsigned char data[BCU_FTDI_EEPROM_USE_LEN], serial[BCU_FTDI_EEPROM_SN_LEN] = "OLD001";

	mock_context.type = TYPE_4232H;
	memset(data, 0xa5, sizeof(data));
	for (size_t i = 0; i < sizeof(blank_sizes) / sizeof(blank_sizes[0]); i++) {
		reset_eeprom_port(0);
		eeprom_port.size = blank_sizes[i];
		memset(eeprom_port.image, 0xff, sizeof(eeprom_port.image));
		assert(ft_read_eeprom(&fi, addr, data, sizeof(data), serial) == FTDI_EEPROM_NOT_PROGRAMMED);
		assert(eeprom_port.calls == 3 && eeprom_port.stages[2] == GET_IMAGE);
		/* libftdi's -1 heuristic can hit a nonblank image ending in 0xff. */
		eeprom_port.calls = 0;
		eeprom_port.image[sizeof(eeprom_port.image) - 2] = 0x7f;
		assert(ft_read_eeprom(&fi, addr, data, sizeof(data), serial) == -1 && eeprom_port.calls == 3);
	}
	for (size_t i = 0; i < sizeof(invalid_sizes) / sizeof(invalid_sizes[0]); i++) {
		reset_eeprom_port(0);
		eeprom_port.size = invalid_sizes[i];
		memset(eeprom_port.image, 0xff, sizeof(eeprom_port.image));
		assert(ft_read_eeprom(&fi, addr, data, sizeof(data), serial) == -1 && eeprom_port.calls == 2);
	}
	for (int failure = 1; failure <= 3; failure++) {
		reset_eeprom_port(failure);
		eeprom_port.fail_status = -1;
		eeprom_port.size = -1;
		memset(eeprom_port.image, 0xff, sizeof(eeprom_port.image));
		assert(ft_read_eeprom(&fi, addr, data, sizeof(data), serial) == -1 && eeprom_port.calls == failure);
	}
	assert(strcmp((char *)serial, "OLD001") == 0);
	for (size_t i = 0; i < sizeof(data); i++)
		assert(data[i] == 0xa5);
}

static struct {
	struct eeprom_device device;
	unsigned char bytes[BCU_FTDI_EEPROM_USE_LEN];
	unsigned char serial[BCU_FTDI_EEPROM_SN_LEN];
	int read_status, write_status, writes;
	int corrupt_data, corrupt_serial;
} user_area;

static int user_area_read(void *device, unsigned char *data, unsigned int addr, int size, unsigned char *serial)
{
	assert(device == &user_area.device && addr == FTDI_EEPROM_UAREA_START && size == sizeof(user_area.bytes));
	if (user_area.read_status)
		return user_area.read_status;
	memcpy(data, user_area.bytes, sizeof(user_area.bytes));
	memcpy(serial, user_area.serial, sizeof(user_area.serial));
	if (user_area.corrupt_data)
		data[0] ^= 0x04;
	if (user_area.corrupt_serial)
		serial[0] ^= 0x01;
	return 0;
}

static int user_area_write(void *device, unsigned char *data, unsigned int addr, int size, unsigned char *serial)
{
	assert(device == &user_area.device && addr == FTDI_EEPROM_UAREA_START && size == sizeof(user_area.bytes));
	assert(memchr(serial, '\0', BCU_FTDI_EEPROM_SN_LEN));
	user_area.writes++;
	memcpy(user_area.bytes, data, sizeof(user_area.bytes));
	memcpy(user_area.serial, serial, sizeof(user_area.serial));
	return user_area.write_status;
}

static void test_eeprom_user_area(void)
{
	const struct ftdi_eeprom_user_area defaults = {
		.config_flag = 1, .board_id = 9, .board_rev_c = 1, .board_rev_n = 3, .sn = 123,
	};
	struct ftdi_eeprom_user_area expected_board = defaults;
	unsigned char first_write[BCU_FTDI_EEPROM_USE_LEN];
	unsigned short sn = 555;
	char revision[3] = "xx";
	char model[128];

	user_area.device.eeprom_read = user_area_read;
	user_area.device.eeprom_write = user_area_write;
	user_area.read_status = FTDI_EEPROM_NOT_PROGRAMMED;
	assert(bcu_ftdi_eeprom_read(&user_area.device, ftdi_eeprom_sn, &sn, sizeof(sn)) ==
	       FTDI_EEPROM_NOT_PROGRAMMED && sn == 555);
	assert(bcu_eeprom_checkboard(&user_area.device, &expected_board) == FTDI_EEPROM_NOT_PROGRAMMED);
	assert(bcu_ftdi_eeprom_print(&user_area.device) == FTDI_EEPROM_NOT_PROGRAMMED);
	assert(bcu_ftdi_eeprom_update_usr_sn(&user_area.device, sn) == FTDI_EEPROM_NOT_PROGRAMMED && !user_area.writes);
	/* On an unprogrammed chip the explicit default write does not need a read. */
	user_area.write_status = 12;
	assert(bcu_ftdi_eeprom_write_default(&user_area.device, &defaults, NULL) == 12);
	memcpy(first_write, user_area.bytes, sizeof(first_write));
	user_area.write_status = 0;
	assert(bcu_ftdi_eeprom_write_default(&user_area.device, &defaults, NULL) == FTDI_EEPROM_NOT_PROGRAMMED);
	user_area.read_status = 0;
	user_area.corrupt_data = 1;
	assert(bcu_ftdi_eeprom_write_default(&user_area.device, &defaults, NULL) < 0);
	user_area.corrupt_data = 0;
	user_area.corrupt_serial = 1;
	assert(bcu_ftdi_eeprom_write_default(&user_area.device, &defaults, NULL) < 0);
	user_area.corrupt_serial = 0;
	assert(bcu_ftdi_eeprom_write_default(&user_area.device, &defaults, NULL) == 0);
	assert(user_area.writes == 5 && !memcmp(first_write, user_area.bytes, sizeof(first_write)));
	assert(bcu_eeprom_checkboard(&user_area.device, &expected_board) == 0);
	expected_board.board_rev_n++;
	assert(bcu_eeprom_checkboard(&user_area.device, &expected_board) == -11);
	expected_board.board_id++;
	assert(bcu_eeprom_checkboard(&user_area.device, &expected_board) == BCU_EEPROM_MODEL_MISMATCH);
	assert(bcu_ftdi_eeprom_update_usr_sn(&user_area.device, 555) == 0);
	assert(bcu_ftdi_eeprom_read(&user_area.device, ftdi_eeprom_sn, &sn, sizeof(sn) - 1) < 0);
	assert(bcu_ftdi_eeprom_read(&user_area.device, ftdi_eeprom_sn, &sn, sizeof(sn)) == 0 && sn == 555);
	assert(bcu_ftdi_eeprom_read(&user_area.device, ftdi_eeprom_board_rev,
				   revision, sizeof(revision) - 1) < 0 && !strcmp(revision, "xx"));
	assert(bcu_ftdi_eeprom_read(&user_area.device, ftdi_eeprom_board_rev,
				   revision, sizeof(revision)) == 0 && !strcmp(revision, "B3"));
	assert(bcu_ftdi_eeprom_read(&user_area.device, ftdi_eeprom_board_id, model, 1) < 0);
	assert(bcu_ftdi_eeprom_read(&user_area.device, ftdi_eeprom_board_id,
				   model, sizeof(model)) == 0 && model[0]);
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
#ifdef __linux__
#ifdef SIO_TCIFLUSH
	assert(mock_context.module_detach_mode == AUTO_DETACH_REATACH_SIO_MODULE);
#else
	assert(mock_context.module_detach_mode == AUTO_DETACH_SIO_MODULE);
#endif
#endif
	assert(ft_clear_buffer(&fi) == 0);
	flush_status = -7;
	assert(ft_clear_buffer(&fi) == -7);
	flush_status = 0;
	assert(ft_close(&fi) == 0 && !fi.isinit && !fi.ftdi && !live);
	assert(fi.location_id[0] == '\0');
	assert(ft_close(&fi) == 0 && opened == 2);
#if defined(__linux__) && !defined(SIO_TCIFLUSH)
	libftdi_minor = 5;
	assert(ft_open_channel_by_id(&fi, 2, ids[1]) == 0);
	assert(mock_context.module_detach_mode == 2);
	assert(ft_close(&fi) == 0);
#endif
	test_eeprom_port();
	test_blank_ftdi_eeprom();
	test_eeprom_user_area();
}
