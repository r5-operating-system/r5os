/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * r5accel: what the accelerometers of the computer measure, and which edge
 * of the screen is down. For testing (docs/design/TOUCH.md, 4.4).
 *
 *	r5accel [<device>]
 *		one line for each accelerometer, or for this one
 *	r5accel --watch [<device>]
 *		a line twice a second, until Ctrl-C
 *
 * Exit status: 0, 1 when there is no accelerometer, 2 when one of them does
 * not answer or the arguments are wrong.
 */


#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <OS.h>

#include <r5_accelerometer.h>


static const int kMaxDevices = 8;
static const bigtime_t kWatchInterval = 500000;

static const char* const kDownNames[] = {
	"no edge is down (tilted, or moving)",
	"bottom edge down",
	"left edge down",
	"top edge down",
	"right edge down",
	"flat, picture up",
	"flat, picture down"
};

static const char* const kLocationNames[] = {
	"place unknown", "behind the screen", "under the keyboard"
};


struct accelerometer {
	char	path[B_PATH_NAME_LENGTH];
	int		fd;
};


static double
length(double x, double y, double z)
{
	return sqrt(x * x + y * y + z * z);
}


static bool
print_info(const accelerometer& device)
{
	accelerometer_info info;
	if (ioctl(device.fd, ACCELEROMETER_GET_INFO, &info, sizeof(info)) != 0) {
		fprintf(stderr, "r5accel: %s: %s\n", device.path, strerror(errno));
		return false;
	}
	info.name[sizeof(info.name) - 1] = '\0';
	printf("%s: %s, %s\n", device.path, info.name,
		info.location < B_COUNT_OF(kLocationNames)
			? kLocationNames[info.location] : kLocationNames[0]);
	return true;
}


static bool
print_sample(const accelerometer& device)
{
	accelerometer_sample sample;
	if (ioctl(device.fd, ACCELEROMETER_GET_SAMPLE, &sample, sizeof(sample))
			!= 0) {
		fprintf(stderr, "r5accel: %s: %s\n", device.path, strerror(errno));
		return false;
	}
	printf("mg %5" B_PRId32 " %5" B_PRId32 " %5" B_PRId32 "  ", sample.x,
		sample.y, sample.z);

	// (a moment later, so it can be the next measurement)
	r5_accelerometer_raw raw;
	if (ioctl(device.fd, R5_ACCELEROMETER_GET_RAW, &raw, sizeof(raw)) == 0) {
		printf("raw %6" B_PRId32 " %6" B_PRId32 " %6" B_PRId32
			", length %5.0f of %" B_PRId32 "  ", raw.x, raw.y, raw.z,
			length(raw.x, raw.y, raw.z), raw.per_g);
	}
	printf("%s\n", kDownNames[r5_accelerometer_down(sample.x, sample.y,
		sample.z)]);
	fflush(stdout);
	return true;
}


static bool
open_device(accelerometer& device)
{
	device.fd = open(device.path, O_RDONLY | O_CLOEXEC);
	if (device.fd < 0) {
		fprintf(stderr, "r5accel: %s: %s\n", device.path, strerror(errno));
		return false;
	}
	return true;
}


int
main(int argc, char** argv)
{
	bool watch = false;
	const char* path = NULL;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--watch") == 0 || strcmp(argv[i], "-w") == 0)
			watch = true;
		else if (argv[i][0] != '-' && path == NULL)
			path = argv[i];
		else {
			fprintf(stderr, "Usage: r5accel [--watch] [<device>]\n");
			return 2;
		}
	}

	accelerometer devices[kMaxDevices];
	int count = 0;
	bool failed = false;
	if (path != NULL) {
		strlcpy(devices[0].path, path, sizeof(devices[0].path));
		if (!open_device(devices[0]))
			return 2;
		count = 1;
	} else {
		// Looking into the folder makes the system look for sensors.
		DIR* sensors = opendir("/dev/sensor");
		if (sensors != NULL)
			closedir(sensors);
		DIR* directory = opendir(ACCELEROMETER_DEVICE_DIRECTORY);
		while (directory != NULL && count < kMaxDevices) {
			struct dirent* entry = readdir(directory);
			if (entry == NULL)
				break;
			if (entry->d_name[0] == '.')
				continue;
			accelerometer& device = devices[count];
			snprintf(device.path, sizeof(device.path), "%s/%s",
				ACCELEROMETER_DEVICE_DIRECTORY, entry->d_name);
			if (open_device(device))
				count++;
			else
				failed = true;
		}
		if (directory != NULL)
			closedir(directory);
		if (count == 0 && !failed) {
			fprintf(stderr, "r5accel: this computer has no accelerometer "
				"that R5 knows\n");
			return 1;
		}
	}

	for (int i = 0; i < count; i++)
		failed = !print_info(devices[i]) || failed;
	while (count > 0) {
		for (int i = 0; i < count; i++) {
			if (count > 1)
				printf("%d: ", i);
			failed = !print_sample(devices[i]) || failed;
		}
		if (!watch)
			break;
		snooze(kWatchInterval);
	}

	for (int i = 0; i < count; i++)
		close(devices[i].fd);
	return failed ? 2 : 0;
}
