/*
* Copyright 2019-2021, 2026 NXP.
*
* Redistribution and use in source and binary forms, with or without modification,
* are permitted provided that the following conditions are met:
*
* Redistributions of source code must retain the above copyright notice, this
* list of conditions and the following disclaimer.
*
* Redistributions in binary form must reproduce the above copyright notice, this
* list of conditions and the following disclaimer in the documentation and/or
* other materials provided with the distribution.
*
* Neither the name of the NXP Semiconductor nor the names of its
* contributors may be used to endorse or promote products derived from this
* software without specific prior written permission.
*
* THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
* AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
* IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
* ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
* LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
* CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
* SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
* INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
* CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
* ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
* POSSIBILITY OF SUCH DAMAGE.
*
*/
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#endif

#if defined(linux) || defined(__APPLE__)
#include <unistd.h>
#include <time.h>
#include <ftdi.h>
#include <libusb.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "port.h"

char GV_LOCATION_ID[MAX_LOCATION_ID_LENGTH] = "";

#define FT4232H_VENDOR_ID  0x0403
#define FT4232H_PRODUCT_ID 0x6011

int ft_init(struct ftdi_info* ftdi)
{
	(void)ftdi;
#ifdef _WIN32
	static HMODULE d2xx;

	if (!d2xx)
		d2xx = LoadLibraryA("ftd2xx.dll");
	if (!d2xx) {
		fprintf(stderr, "Could not load ftd2xx.dll\n");
		return -1;
	}

#define FT_LOAD(member, symbol) do { \
	ftdi->member = (p##member)GetProcAddress(d2xx, symbol); \
	if (!ftdi->member) { \
		fprintf(stderr, "ftd2xx.dll does not export %s\n", symbol); \
		return -1; \
	} \
} while (0)
	FT_LOAD(FT_open_ex, "FT_OpenEx");
	FT_LOAD(FT_set_bitmode, "FT_SetBitMode");
	FT_LOAD(FT_write, "FT_Write");
	FT_LOAD(FT_read, "FT_Read");
	FT_LOAD(FT_close, "FT_Close");
	FT_LOAD(FT_create_device_info_list, "FT_CreateDeviceInfoList");
	FT_LOAD(FT_get_device_info_detail, "FT_GetDeviceInfoDetail");
	FT_LOAD(FT_get_bitmode, "FT_GetBitMode");
	FT_LOAD(FT_set_timeouts, "FT_SetTimeouts");
	FT_LOAD(FT_purge, "FT_Purge");
	FT_LOAD(FT_EEPROM_erase, "FT_EraseEE");
	FT_LOAD(FT_EEPROM_read, "FT_EE_Read");
	FT_LOAD(FT_EEPROM_program, "FT_EE_Program");
	FT_LOAD(FT_EE_uasize, "FT_EE_UASize");
	FT_LOAD(FT_EE_uaread, "FT_EE_UARead");
	FT_LOAD(FT_EE_uawrite, "FT_EE_UAWrite");
#undef FT_LOAD
#endif
	return 0;
}

int ft_open_channel(struct ftdi_info *fi, int channel)
{
	return ft_open_channel_by_id(fi, channel, NULL);
}

int ft_close(struct ftdi_info *fi)
{
	int status;

	if (!fi->isinit)
		return 0;
#ifdef _WIN32
	status = fi->FT_close(fi->ftdi);
#else
	status = ftdi_usb_close(fi->ftdi);
	ftdi_free(fi->ftdi);
#endif
	fi->ftdi = NULL;
	fi->isinit = 0;
	fi->location_id[0] = '\0';
	return status;
}

int ft_set_bitmode(struct ftdi_info* ftdi, int mask, int mode)
{
#ifdef _WIN32
	return ftdi->FT_set_bitmode(ftdi->ftdi, mask, mode);
#else
	return ftdi_set_bitmode(ftdi->ftdi, mask, mode);
#endif
}

/*write 'size' byte of data store in 'buffer' to the ftdi chip*/
int ft_write(struct ftdi_info* ftdi, unsigned char* buffer, int size)
{
#ifdef _WIN32
	DWORD bytes_written = 0;
	int status = ftdi->FT_write(ftdi->ftdi, buffer, size, &bytes_written);
	return (status || bytes_written == 0) ? -1 : (int)bytes_written;
#else
	return ftdi_write_data(ftdi->ftdi, (const unsigned char*)buffer, size);
#endif
}

int ft_read(struct ftdi_info* ftdi, unsigned char* buffer, int size)
{
#ifdef _WIN32
	DWORD bytes_read = 0;
	int status = ftdi->FT_read(ftdi->ftdi, buffer, size, &bytes_read);
	return (status || bytes_read == 0) ? -1 : (int)bytes_read;
#else
	return ftdi_read_data(ftdi->ftdi, (unsigned char*)buffer, size);
#endif
}

int ft_clear_buffer(struct ftdi_info* ftdi)
{
	int status;

#ifdef _WIN32
	status = ftdi->FT_purge(ftdi->ftdi, PURGE_RX | PURGE_TX);
#elif defined(SIO_TCIFLUSH)
	status = ftdi_tcioflush(ftdi->ftdi);
#else
	/* libftdi before 1.5 only provides the legacy purge API. */
	status = ftdi_usb_purge_buffers(ftdi->ftdi);
#endif
	if (status)
		fprintf(stderr, "Could not clear the FTDI buffers: %d\n", status);
	return status;
}

void us_sleep(int duration)
{
	if (duration < 1)
		return;

#ifdef _WIN32
	Sleep(duration / 1000.0);
#endif
#if defined(__linux__) || defined(__APPLE__)
	usleep(duration);
#endif
}

void msleep(int duration)
{
	if (duration < 1)
		return;

#ifdef _WIN32
	Sleep(duration);
#endif
#if defined(__linux__) || defined(__APPLE__)
	struct timespec wait = {duration / 1000, (duration % 1000) * 1000000L};

	nanosleep(&wait, NULL);
#endif
}

#ifdef _WIN32
#define FT_OPEN_BY_LOCATION 4
#define FT4232H_CHANNELS 4

struct ftdi_board_location {
	DWORD base;
	DWORD channel[FT4232H_CHANNELS];
	char serial[16];
	char description[64];
};

static int ftdi_locations(struct ftdi_info *fi, struct ftdi_board_location *boards)
{
	DWORD count = 0;
	int num_boards = 0;

	if (fi->FT_create_device_info_list(&count))
		return -1;
	for (DWORD i = 0; i < count; i++) {
		char serial[16] = {0}, description[64] = {0};
		DWORD flags, type, id, location, base;
		FT_HANDLE handle;
		int channel, board;
		size_t len;

		if (fi->FT_get_device_info_detail(i, &flags, &type, &id, &location,
						 serial, description, &handle))
			return -1;
		if (id != ((FT4232H_VENDOR_ID << 16) | FT4232H_PRODUCT_ID) || !location)
			continue;

		description[sizeof(description) - 1] = '\0';
		len = strlen(description);
		if (!len)
			continue;
		channel = description[len - 1] - 'A';
		if (channel < 0 || channel >= FT4232H_CHANNELS || location <= (DWORD)channel)
			continue;
		/* D2XX assigns consecutive locations to the A through D interfaces. */
		base = location - (DWORD)channel;
		for (board = 0; board < num_boards; board++) {
			if (boards[board].base == base)
				break;
		}
		if (board == num_boards) {
			if (num_boards == MAX_NUMBER_OF_USB_DEVICES)
				return -1;
			boards[num_boards++].base = base;
		}
		boards[board].channel[channel] = location;
		if (!boards[board].description[0]) {
			/* Drop the interface suffix from the display strings. */
			description[len - 1] = '\0';
			if (len > 1 && description[len - 2] == ' ')
				description[len - 2] = '\0';
			serial[sizeof(serial) - 1] = '\0';
			len = strlen(serial);
			if (len && serial[len - 1] == 'A' + channel)
				serial[len - 1] = '\0';
			strcpy(boards[board].serial, serial);
			strcpy(boards[board].description, description);
		}
	}
	return num_boards;
}
#else
static int ftdi_location_id(libusb_device *device, char *id, size_t size)
{
	uint8_t ports[MAX_USB_LAYERS];
	int depth = libusb_get_port_numbers(device, ports, sizeof(ports));
	int n;
	size_t offset;

	if (depth < 1 || depth > MAX_USB_LAYERS)
		return -1;
	n = snprintf(id, size, "%u", (unsigned int)libusb_get_bus_number(device));
	if (n < 0 || (size_t)n >= size)
		return -1;
	offset = (size_t)n;
	for (int i = 0; i < depth; i++) {
		n = snprintf(id + offset, size - offset, "%c%u", i ? '.' : '-',
			     (unsigned int)ports[i]);
		if (n < 0 || (size_t)n >= size - offset)
			return -1;
		offset += n;
	}
	return 0;
}

#ifdef __linux__
static void ftdi_enable_auto_reattach(struct ftdi_context *ftdi)
{
#ifdef SIO_TCIFLUSH
	ftdi->module_detach_mode = AUTO_DETACH_REATACH_SIO_MODULE;
#else
	struct ftdi_version_info version = ftdi_get_library_version();

	/*
	 * Value 2 was added in libftdi 1.5. Keep it when a build with older
	 * headers runs against the newer libftdi1 shared library.
	 */
	if (version.major == 1 && version.minor >= 5) {
		ftdi->module_detach_mode = (enum ftdi_module_detach_mode)2;
	}
#endif
}
#endif
#endif

int ft_list_devices(char ids[][MAX_LOCATION_ID_LENGTH], int *board_num, int mode)
{
	*board_num = 0;
#ifdef _WIN32
	struct ftdi_info fi = {0};
	struct ftdi_board_location boards[MAX_NUMBER_OF_USB_DEVICES] = {0};
	int count;

	if (ft_init(&fi))
		return -1;
	count = ftdi_locations(&fi, boards);
	if (count < 0) {
		fprintf(stderr, "Could not enumerate FTDI boards\n");
		return -1;
	}
	if (mode == LIST_DEVICE_MODE_PRINT)
		printf("number of boards connected through FTDI device found: %d\n", count);
	for (int i = 0; i < count; i++) {
		char id[MAX_LOCATION_ID_LENGTH];

		snprintf(id, sizeof(id), "%lx", (unsigned long)boards[i].base);
		if (mode == LIST_DEVICE_MODE_PRINT)
			printf("board[%d] location_id=%s serial_no: %s product Desc: %s\n", i, id,
			       boards[i].serial[0] ? boards[i].serial : "N/A",
			       boards[i].description[0] ? boards[i].description : "N/A");
		else
			strcpy(ids[i], id);
	}
	*board_num = count;
	return 0;
#else
	struct ftdi_context *ftdi = ftdi_new();
	struct ftdi_device_list *list = NULL;
	int count, i = 0, status = -1;

	if (!ftdi)
		return -1;
	count = ftdi_usb_find_all(ftdi, &list, FT4232H_VENDOR_ID, FT4232H_PRODUCT_ID);
	if (count < 0 || count > MAX_NUMBER_OF_USB_DEVICES) {
		fprintf(stderr, "Could not enumerate FTDI boards: %d\n", count);
		goto out;
	}
	if (mode == LIST_DEVICE_MODE_PRINT)
		printf("number of boards connected through FTDI device found: %d\n", count);
	for (struct ftdi_device_list *dev = list; dev; dev = dev->next, i++) {
		char id[MAX_LOCATION_ID_LENGTH];

		if (i >= count || ftdi_location_id(dev->dev, id, sizeof(id)))
			goto out;
		if (mode == LIST_DEVICE_MODE_PRINT) {
			char serial[33] = {0}, product[128] = {0};

			if (ftdi_usb_get_strings(ftdi, dev->dev, NULL, 0, product,
						 sizeof(product) - 1, serial, sizeof(serial) - 1) < 0) {
				serial[0] = '\0';
				product[0] = '\0';
			}
			printf("board[%d] location_id=%s serial_no: %s product Desc: %s\n", i, id,
			       serial[0] ? serial : "N/A", product[0] ? product : "N/A");
		} else {
			strcpy(ids[i], id);
		}
	}
	*board_num = i;
	status = 0;

out:
	ftdi_list_free(&list);
	ftdi_free(ftdi);
	return status;
#endif
}

int ft_read_pins(struct ftdi_info *ftdi, unsigned char *pins)
{
#ifdef _WIN32
	return ftdi->FT_get_bitmode(ftdi->ftdi, pins);
#else
	return ftdi_read_pins(ftdi->ftdi, pins);
#endif
}

int ft_open_channel_by_id(struct ftdi_info *fi, int channel, const char *id)
{
	if (channel < 1 || channel > 4 || fi->isinit)
		return -1;
#ifdef _WIN32
	struct ftdi_board_location boards[MAX_NUMBER_OF_USB_DEVICES] = {0};
	int count = ftdi_locations(fi, boards);

	if (count < 1)
		return -1;
	if (!id && count != 1) {
		fprintf(stderr, "Multiple FTDI boards found; specify -id= or use -auto.\n");
		return -1;
	}
	for (int i = 0; i < count; i++) {
		FT_HANDLE handle;
		char location[MAX_LOCATION_ID_LENGTH];
		DWORD port = boards[i].channel[channel - 1];
		int status;

		snprintf(location, sizeof(location), "%lx", (unsigned long)boards[i].base);
		if (id && strcmp(id, location))
			continue;
		if (!port)
			return -1;
		status = fi->FT_open_ex((PVOID)(uintptr_t)port, FT_OPEN_BY_LOCATION, &handle);
		if (status)
			return status;
		status = fi->FT_set_timeouts(handle, 300, 300);
		if (status) {
			fi->FT_close(handle);
			return status;
		}
		fi->ftdi = handle;
		fi->isinit = 1;
		strcpy(fi->location_id, location);
		return 0;
	}
	return -1;
#else
	struct ftdi_context *ftdi = ftdi_new();
	struct ftdi_device_list *list = NULL;
	int count, status = -1;

	if (!ftdi)
		return -1;
	count = ftdi_usb_find_all(ftdi, &list, FT4232H_VENDOR_ID, FT4232H_PRODUCT_ID);
	if (count < 1)
		goto out;
	if (!id && count != 1) {
		fprintf(stderr, "Multiple FTDI boards found; specify -id= or use -auto.\n");
		goto out;
	}
	for (struct ftdi_device_list *dev = list; dev; dev = dev->next) {
		char location[MAX_LOCATION_ID_LENGTH];

		if (ftdi_location_id(dev->dev, location, sizeof(location)))
			goto out;
		if (id && strcmp(id, location))
			continue;
#ifdef __linux__
		ftdi_enable_auto_reattach(ftdi);
#endif
		if (ftdi_set_interface(ftdi, channel) || ftdi_usb_open_dev(ftdi, dev->dev)) {
			fprintf(stderr, "FTDI %s: %s\n", location, ftdi_get_error_string(ftdi));
			goto out;
		}
		fi->ftdi = ftdi;
		fi->isinit = 1;
		strcpy(fi->location_id, location);
		status = 0;
		break;
	}

out:
	ftdi_list_free(&list);
	if (status)
		ftdi_free(ftdi);
	return status;
#endif
}

enum { FTDI_EEPROM_IMAGE_MAX = 256 };

static int ft_eeprom_error(struct ftdi_info *ftdi, const char *operation, int status)
{
#ifdef _WIN32
	(void)ftdi;
	fprintf(stderr, "%s failed (D2XX status %d)\n", operation, status);
#else
	fprintf(stderr, "%s failed (%d): %s\n", operation, status,
		ftdi_get_error_string(ftdi->ftdi));
#endif
	return status;
}

static int ft_valid_eeprom_range(unsigned int startaddr, int size, unsigned int capacity)
{
	return size > 0 && startaddr <= capacity && (unsigned int)size <= capacity - startaddr;
}

#ifdef _WIN32
struct d2xx_eeprom {
	EEPROM_DATA program;
	char manufacturer[64], manufacturer_id[64], description[64], serial[64];
};

static int d2xx_eeprom_read_program(struct ftdi_info *ftdi, struct d2xx_eeprom *data)
{
	data->program.verify2 = 0xffffffff;
	data->program.ver = 4; /* FT4232H extensions */
	data->program.mfr = data->manufacturer;
	data->program.mfrid = data->manufacturer_id;
	data->program.desc = data->description;
	data->program.sn = data->serial;
	return ftdi->FT_EEPROM_read(ftdi->ftdi, &data->program);
}

static int d2xx_eeprom_check_user_size(struct ftdi_info *ftdi, int size)
{
	DWORD capacity = 0;
	int status = ftdi->FT_EE_uasize(ftdi->ftdi, &capacity);

	if (status)
		return ft_eeprom_error(ftdi, "FT_EE_UASize", status);
	if ((DWORD)size > capacity) {
		fprintf(stderr, "FTDI EEPROM user area too small (%lu bytes for %d requested)\n",
			(unsigned long)capacity, size);
		return -1;
	}
	return 0;
}
#else
static int libftdi_eeprom_is_erased(const unsigned char *image, size_t size)
{
	for (size_t i = 0; i < size; i++) {
		if (image[i] != 0xff)
			return 0;
	}
	return 1;
}

static int libftdi_eeprom_chip_size(int chip)
{
	switch (chip) {
	case 0x46:
		return 128;
	case 0x56:
	case 0x66:
		return 256;
	default:
		return -1;
	}
}

static int libftdi_eeprom_detect(struct ftdi_info *ftdi, int *chip)
{
	unsigned char image[FTDI_EEPROM_IMAGE_MAX];
	struct ftdi_context *context = ftdi->ftdi;
	int status = ftdi_read_eeprom(context);

	if (status)
		return ft_eeprom_error(ftdi, "ftdi_read_eeprom", status);
	status = ftdi_get_eeprom_buf(context, image, sizeof(image));
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_get_eeprom_buf", status);
	if (!libftdi_eeprom_is_erased(image, sizeof(image))) {
		int size = memcmp(image, image + 128, 128) ? 256 : 128;

		*chip = image[0x18];
		if (libftdi_eeprom_chip_size(*chip) != size) {
			fprintf(stderr, "Could not identify nonblank FTDI EEPROM; refusing to write\n");
			return -1;
		}
		return 0;
	}

	for (int address = 0x80; address < 0x100; address++) {
		unsigned short word;

		status = ftdi_read_eeprom_location(context, address, &word);
		if (status)
			return ft_eeprom_error(ftdi, "ftdi_read_eeprom_location", status);
		if (word != 0xffff) {
			fprintf(stderr, "FTDI EEPROM has data beyond the configuration image\n");
			return -1;
		}
	}
	status = ft_erase_eeprom(ftdi);
	if (status)
		return status;
	status = ftdi_get_eeprom_value(context, CHIP_TYPE, chip);
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_get_eeprom_value(CHIP_TYPE)", status);
	if (libftdi_eeprom_chip_size(*chip) < 0) {
		fprintf(stderr, "No supported FTDI EEPROM detected\n");
		return -1;
	}
	return 0;
}

static int libftdi_eeprom_insert_user_area(unsigned char *image, unsigned int image_size,
					  unsigned int start, const unsigned char *buffer,
					  unsigned int size)
{
	unsigned int mask = image_size - 1;
	unsigned int strings = image[0x0e] & mask;
	unsigned int end = (image[0x12] & mask) + image[0x13] + 3;
	unsigned int user_end = start + size;
	uint16_t checksum = 0xaaaa;

	if (strings < start || end <= strings || end > image_size - 2 ||
	    user_end > image_size - 2 || end - strings > image_size - 2 - user_end)
		return -1;
	if (user_end > strings) {
		memmove(image + user_end, image + strings, end - strings);
		for (unsigned int field = 0x0e; field <= 0x12; field += 2)
			image[field] = ((image[field] & mask) + user_end - strings) | 0x80;
	}
	memcpy(image + start, buffer, size);
	for (unsigned int index = 0; index < image_size - 2; index += 2) {
		checksum ^= image[index] | (image[index + 1] << 8);
		checksum = (checksum << 1) | (checksum >> 15);
	}
	image[image_size - 2] = checksum;
	image[image_size - 1] = checksum >> 8;
	return 0;
}
#endif

int ft_erase_eeprom(struct ftdi_info *ftdi)
{
	int status;

#ifdef _WIN32
	status = ftdi->FT_EEPROM_erase(ftdi->ftdi);
#else
	status = ftdi_erase_eeprom(ftdi->ftdi);
#endif
	return status ? ft_eeprom_error(ftdi, "FTDI EEPROM erase", status) : 0;
}

int ft_write_eeprom(struct ftdi_info *ftdi, unsigned int startaddr, unsigned char *buffer,
		    int size, unsigned char *sn_buf)
{
	int status;

	if (!buffer || !sn_buf || !sn_buf[0] || !memchr(sn_buf, '\0', FTDI_EEPROM_SN_LEN) ||
	    !ft_valid_eeprom_range(startaddr, size, FTDI_EEPROM_IMAGE_MAX)) {
		fprintf(stderr, "Invalid FTDI EEPROM write range or serial number\n");
		return -1;
	}

#ifdef _WIN32
	static const EEPROM_DATA defaults = {
		.verify2 = 0xffffffff, .ver = 4, .vid = FT4232H_VENDOR_ID, .pid = FT4232H_PRODUCT_ID,
		.mfr = "", .mfrid = "", .desc = "FT4232H", .max_p = 100, .pnp = 1, .snen8 = 1,
		.a_vcp8 = 1, .b_vcp8 = 1, .c_vcp8 = 1, .d_vcp8 = 1,
	};
	struct d2xx_eeprom data = {0};

	if (startaddr != FTDI_EEPROM_UAREA_START)
		return -1;
	status = d2xx_eeprom_read_program(ftdi, &data);
	if (status == FTDI_EEPROM_NOT_PROGRAMMED) {
		data.program = defaults;
	} else if (status) {
		return ft_eeprom_error(ftdi, "FT_EE_Read", status);
	} else {
		if (!memchr(data.manufacturer, '\0', sizeof(data.manufacturer)) ||
		    !memchr(data.manufacturer_id, '\0', sizeof(data.manufacturer_id)) ||
		    !memchr(data.description, '\0', sizeof(data.description))) {
			fprintf(stderr, "Invalid FTDI EEPROM descriptor string\n");
			return -1;
		}
		status = d2xx_eeprom_check_user_size(ftdi, size);
		if (status)
			return status;
	}
	strcpy(data.serial, (const char *)sn_buf);
	data.program.sn = data.serial;
	status = ftdi->FT_EEPROM_program(ftdi->ftdi, &data.program);
	if (status)
		return ft_eeprom_error(ftdi, "FT_EE_Program", status);
	/* Programming the descriptors can change the available user-area size. */
	status = d2xx_eeprom_check_user_size(ftdi, size);
	if (status)
		return status;
	status = ftdi->FT_EE_uawrite(ftdi->ftdi, buffer, (DWORD)size);
	return status ? ft_eeprom_error(ftdi, "FT_EE_UAWrite", status) : 0;
#else
	unsigned char image[FTDI_EEPROM_IMAGE_MAX];
	struct ftdi_context *ftdic = ftdi->ftdi;
	const enum ftdi_eeprom_value drivers[] = {
		CHANNEL_A_DRIVER, CHANNEL_B_DRIVER, CHANNEL_C_DRIVER, CHANNEL_D_DRIVER,
	};
	int chip;

	const int descriptor_bytes = 2 + 2 * sizeof("FT4232H") + 2 * FTDI_EEPROM_SN_LEN + 3;

	if (startaddr != FTDI_EEPROM_UAREA_START || !size ||
	    size > 128 - FTDI_EEPROM_UAREA_START - descriptor_bytes - 2) {
		fprintf(stderr, "FTDI EEPROM user data does not fit the configuration layout\n");
		return -1;
	}
	/* The port opens only the FT4232H VID/PID; retain its existing EEPROM layout. */
	ftdic->type = TYPE_4232H;
	status = libftdi_eeprom_detect(ftdi, &chip);
	if (status)
		return status;
	status = ftdi_eeprom_initdefaults(ftdic, NULL, NULL, (char *)sn_buf);
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_eeprom_initdefaults", status);
	status = ftdi_set_eeprom_value(ftdic, CHIP_TYPE, chip);
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_set_eeprom_value(CHIP_TYPE)", status);
	status = ftdi_set_eeprom_value(ftdic, MAX_POWER, 100);
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_set_eeprom_value(MAX_POWER)", status);
	for (size_t i = 0; i < sizeof(drivers) / sizeof(drivers[0]); i++) {
		status = ftdi_set_eeprom_value(ftdic, drivers[i], DRIVER_VCP);
		if (status)
			return ft_eeprom_error(ftdi, "ftdi_set_eeprom_value", status);
	}
	status = ftdi_eeprom_build(ftdic);
	if (status < 0) /* On success libftdi returns the user-area capacity. */
		return ft_eeprom_error(ftdi, "ftdi_eeprom_build", status);
	status = ftdi_get_eeprom_buf(ftdic, image, sizeof(image));
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_get_eeprom_buf", status);
	if (libftdi_eeprom_insert_user_area(image, libftdi_eeprom_chip_size(chip),
					  startaddr, buffer, size)) {
		fprintf(stderr, "FTDI EEPROM user data overlaps USB descriptors\n");
		return -1;
	}
	status = ftdi_set_eeprom_buf(ftdic, image, libftdi_eeprom_chip_size(chip));
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_set_eeprom_buf", status);
	status = ftdi_write_eeprom(ftdic);
	return status ? ft_eeprom_error(ftdi, "ftdi_write_eeprom", status) : 0;
#endif
}

int ft_read_eeprom(struct ftdi_info *ftdi, unsigned int startaddr, unsigned char *data_buf,
		   int data_size, unsigned char *sn_buf)
{
	unsigned char buf[FTDI_EEPROM_IMAGE_MAX] = {0};
	int status;

	if (!data_buf || !sn_buf || !ft_valid_eeprom_range(startaddr, data_size, sizeof(buf))) {
		fprintf(stderr, "Invalid FTDI EEPROM read range\n");
		return -1;
	}

#ifdef _WIN32
	struct d2xx_eeprom data = {0};
	DWORD read_count = 0;

	if (startaddr != FTDI_EEPROM_UAREA_START)
		return -1;
	status = d2xx_eeprom_read_program(ftdi, &data);
	if (status)
		return ft_eeprom_error(ftdi, "FT_EE_Read", status);
	if (!memchr(data.serial, '\0', FTDI_EEPROM_SN_LEN)) {
		fprintf(stderr, "FTDI EEPROM serial number is too long\n");
		return -1;
	}
	status = d2xx_eeprom_check_user_size(ftdi, data_size);
	if (status)
		return status;
	status = ftdi->FT_EE_uaread(ftdi->ftdi, buf, (DWORD)data_size, &read_count);
	if (status)
		return ft_eeprom_error(ftdi, "FT_EE_UARead", status);
	if (read_count != (DWORD)data_size) {
		fprintf(stderr, "FT_EE_UARead returned %lu bytes, expected %d\n",
			(unsigned long)read_count, data_size);
		return -1;
	}
	memcpy(sn_buf, data.serial, FTDI_EEPROM_SN_LEN);
	memcpy(data_buf, buf, data_size);
#else
	struct ftdi_context *ftdic = ftdi->ftdi;
	char serial[FTDI_EEPROM_SN_LEN + 1] = {0};
	int chip_size;

	status = ftdi_read_eeprom(ftdic);
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_read_eeprom", status);
	status = ftdi_get_eeprom_value(ftdic, CHIP_SIZE, &chip_size);
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_get_eeprom_value(CHIP_SIZE)", status);
	if (chip_size == 0x40 || chip_size == 0x80 || chip_size == 0x100) {
		int image_size = ftdic->type == TYPE_R ? 0xa0 : chip_size;

		if (!ft_valid_eeprom_range(startaddr, data_size, image_size)) {
			fprintf(stderr, "FTDI EEPROM read range exceeds the detected image size\n");
			return -1;
		}
	} else if (chip_size != -1) {
		fprintf(stderr, "Invalid FTDI EEPROM size: %d\n", chip_size);
		return -1;
	}
	/* libftdi has read all 256 bytes. Its size=-1 guess isn't proof of erasure. */
	status = ftdi_get_eeprom_buf(ftdic, buf, sizeof(buf));
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_get_eeprom_buf", status);
	if (libftdi_eeprom_is_erased(buf, sizeof(buf)))
		return FTDI_EEPROM_NOT_PROGRAMMED;
	if (chip_size == -1) {
		fprintf(stderr, "Could not determine size of nonblank FTDI EEPROM\n");
		return -1;
	}
	/* libftdi decodes the three USB strings from the offset/length pairs at 0x0e. */
	for (unsigned int field = 0x0e; field <= 0x12; field += 2) {
		unsigned int length = buf[field + 1];
		unsigned int offset = buf[field] & (chip_size - 1);

		if (!length && field != 0x12)
			continue;
		if (length < 2 || length % 2 || length > (unsigned int)chip_size - offset ||
		    (field == 0x12 && length == 2)) {
			fprintf(stderr, "Invalid FTDI EEPROM string descriptor\n");
			return -1;
		}
	}
	status = ftdi_eeprom_decode(ftdic, 0);
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_eeprom_decode", status);
	status = ftdi_eeprom_get_strings(ftdic, NULL, 0, NULL, 0, serial, sizeof(serial));
	if (status)
		return ft_eeprom_error(ftdi, "ftdi_eeprom_get_strings", status);
	if (!serial[0] || !memchr(serial, '\0', FTDI_EEPROM_SN_LEN)) {
		fprintf(stderr, "Invalid FTDI EEPROM serial number\n");
		return -1;
	}
	memcpy(sn_buf, serial, FTDI_EEPROM_SN_LEN);
	memcpy(data_buf, buf + startaddr, data_size);
#endif
	return 0;
}
