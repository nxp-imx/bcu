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

#ifdef _WIN32
EEPROM_DATA epdata = { 0 };
#endif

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

	epdata.verify1 = 0x00000000;
	epdata.verify2 = 0xffffffff;
	epdata.ver = 0x4;
	epdata.vid = 0x0403;
	epdata.pid = 0x6011;
	epdata.mfr = "";
	epdata.mfrid = "";
	epdata.desc = "FT4232H";
	epdata.sn = "123456";
	epdata.max_p = 100;
	epdata.pnp = 1;
	epdata.r_wakeup = 0;
	epdata.snen8 = 1;
	epdata.a_vcp8 = 1;
	epdata.b_vcp8 = 1;
	epdata.c_vcp8 = 1;
	epdata.d_vcp8 = 1;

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
#else
	status = ftdi_tcioflush(ftdi->ftdi);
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
	usleep(duration * 1000);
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
		ftdi->module_detach_mode = AUTO_DETACH_REATACH_SIO_MODULE;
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

int ft_erase_eeprom(struct ftdi_info* ftdi)
{
#ifdef _WIN32
	int status = 0;

	status = ftdi->FT_EEPROM_erase(ftdi->ftdi);
	return 0;
#else
	struct ftdi_context* ftdic = ftdi->ftdi;

	return ftdi_erase_eeprom(ftdic);
#endif
}

/*write 'size' byte of data store in 'buffer' to the ftdi chip*/
int ft_write_eeprom(struct ftdi_info* ftdi, unsigned int startaddr, unsigned char* buffer, int size, unsigned char* sn_buf)
{
#ifdef _WIN32
	EEPROM_DATA ep_data;
	int status = 0;
	char temp[64];
	char sn[64] = { 0 };
	ep_data.verify1 = 0x00000000;
	ep_data.verify2 = 0xffffffff;
	ep_data.ver = 0x4;
	ep_data.mfr = temp;
	ep_data.mfrid = temp;
	ep_data.desc = temp;
	ep_data.sn = sn;

	status = ftdi->FT_EEPROM_read(ftdi->ftdi, &ep_data);
	if (!status)
	{
		strcpy(ep_data.sn, sn_buf);
		status = ftdi->FT_EEPROM_program(ftdi->ftdi, &ep_data);
		status = ftdi->FT_EE_uawrite(ftdi->ftdi, buffer, size);
	}
	else
	{
		epdata.sn = sn_buf;
		int a = sizeof(epdata);
		status = ftdi->FT_EEPROM_program(ftdi->ftdi, &epdata);
		status = ftdi->FT_EE_uawrite(ftdi->ftdi, buffer, size);
	}

	return status;
#else
	int f;
	int value;
	int retval = 0;
	struct ftdi_context* ftdic = ftdi->ftdi;

	ftdic->type = TYPE_4232H;

	ftdi_eeprom_initdefaults(ftdic, NULL, NULL, (char *)sn_buf);//--------------------------------------------------
	f = ftdi_erase_eeprom(ftdic);
	if (ftdi_set_eeprom_value(ftdic, MAX_POWER, 100) < 0)
	{
		fprintf(stdout, "ftdi_set_eeprom_value: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
	}

	f = ftdi_erase_eeprom(ftdic);/* needed to determine EEPROM chip type */
	if (ftdi_get_eeprom_value(ftdic, CHIP_TYPE, &value) < 0)
	{
		fprintf(stdout, "ftdi_get_eeprom_value: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
	}
	if (value == -1)
		fprintf(stdout, "No EEPROM\n");

	if (ftdi_set_eeprom_value(ftdic, USER_DATA_ADDR, startaddr) < 0)
	{
		fprintf(stdout, "ftdi_set_eeprom_value: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
	}

	if (ftdi_set_eeprom_value(ftdic, CHANNEL_A_DRIVER, DRIVER_VCP) < 0)
	{
		fprintf(stdout, "ftdi_set_eeprom_value: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
	}
	
	if (ftdi_set_eeprom_value(ftdic, CHANNEL_B_DRIVER, DRIVER_VCP) < 0)
	{
		fprintf(stdout, "ftdi_set_eeprom_value: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
	}

	if (ftdi_set_eeprom_value(ftdic, CHANNEL_C_DRIVER, DRIVER_VCP) < 0)
	{
		fprintf(stdout, "ftdi_set_eeprom_value: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
	}

	if (ftdi_set_eeprom_value(ftdic, CHANNEL_D_DRIVER, DRIVER_VCP) < 0)
	{
		fprintf(stdout, "ftdi_set_eeprom_value: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
	}

	if (ftdi_set_eeprom_user_data(ftdic, (const char *)buffer, size) < 0)
	{
		fprintf(stdout, "ftdi_get_eeprom_value: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
	}

	f = ftdi_eeprom_build(ftdic);
	if (f < 0)
	{
		fprintf(stdout, "Erase failed: %s",
			ftdi_get_error_string(ftdic));
		retval = -2;
		return retval;
	}

	f = ftdi_write_eeprom(ftdic);
	if (f < 0)
	{
		fprintf(stdout, "ftdi_eeprom_decode: %d (%s)\n",
			f, ftdi_get_error_string(ftdic));
		retval = 1;
		return retval;
	}

	return 0;
#endif
}

int ft_read_eeprom(struct ftdi_info* ftdi, unsigned int startaddr, unsigned char* data_buf, int data_size, unsigned char* sn_buf)
{
#ifdef _WIN32
	EEPROM_DATA ep_data;
	int status = 0;
	char temp[64];
	ep_data.verify1 = 0x00000000;
	ep_data.verify2 = 0xffffffff;
	ep_data.ver = 0x4; // EEPROM structure with FT4232H extensions
	ep_data.mfr = temp;
	ep_data.mfrid = temp;
	ep_data.desc = temp;
	ep_data.sn = sn_buf;

	status = ftdi->FT_EEPROM_read(ftdi->ftdi, &ep_data);

	if (!status)
	{
		unsigned long EEUA_Size;
		status = ftdi->FT_EE_uasize(ftdi->ftdi, &EEUA_Size);

		unsigned char buf[256] = { 0 };
		unsigned long BytesRead = 0;
		status = ftdi->FT_EE_uaread(ftdi->ftdi, buf, EEUA_Size, &BytesRead);

		memcpy(data_buf, buf, data_size);
	}

	return status;
#else
	int f;
	int value;
	int eeprom_size;
	unsigned char buf[256];
	struct ftdi_context* ftdic = ftdi->ftdi;

	f = ftdi_read_eeprom(ftdic);
	if (f < 0)
	{
		fprintf(stderr, "ftdi_read_eeprom: %d (%s)\n",
				f, ftdi_get_error_string(ftdic));
		return -1;
	}

	f = ftdi_eeprom_decode(ftdic, 0);
	if (f < 0)
	{
		fprintf(stderr, "ftdi_eeprom_decode: %d (%s)\n",
				f, ftdi_get_error_string(ftdic));
		return -1;
	}

	ftdi_get_eeprom_value(ftdic, CHIP_SIZE, &value);
	if (value < 0)
	{
		fprintf(stderr, "No EEPROM found or EEPROM empty\n");
		fprintf(stderr, "On empty EEPROM, use -w option to write default values\n");
		return -1;
	}

	ftdi_eeprom_get_strings(ftdic, NULL, 0, NULL, 0, (char *)sn_buf, 7);
	if (sn_buf[0] == 0)
	{
		fprintf(stderr, "Invalid Serial Number\n");
		fprintf(stderr, "Please use -w option to write default values\n");
		return -1;
	}

	// fprintf(stderr, "Chip type %d ftdi_eeprom_size: %d\n", ftdic->type, value);
	if (ftdic->type == TYPE_R)
		eeprom_size = 0xa0;
	else
		eeprom_size = value;
	ftdi_get_eeprom_buf(ftdic, buf, eeprom_size);

	memcpy(data_buf, &buf[startaddr], data_size);

	return 0;
#endif
}
