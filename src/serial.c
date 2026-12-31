/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "serial.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

double buspirate_gpd_monotonic(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

double buspirate_gpd_realtime(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_REALTIME, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static int configure(int fd)
{
	struct termios tio;

	if (!isatty(fd))
		return ENOTTY;
	/* Another program holding the port keeps it. */
	if (flock(fd, LOCK_EX | LOCK_NB) < 0)
		return errno == EWOULDBLOCK ? EBUSY : errno;
	if (ioctl(fd, TIOCEXCL) < 0 || tcgetattr(fd, &tio) < 0)
		return errno;
	cfmakeraw(&tio);
	tio.c_cflag &= ~(tcflag_t)(CSTOPB | PARENB | CRTSCTS | CSIZE);
	tio.c_cflag |= CS8 | CREAD | CLOCAL;
	tio.c_cc[VMIN] = 1;
	tio.c_cc[VTIME] = 0;
	if (cfsetspeed(&tio, B115200) < 0 || tcsetattr(fd, TCSANOW, &tio) < 0)
		return errno;
	tcflush(fd, TCIOFLUSH);
	return 0;
}

int buspirate_gpd_serial_open(const char *path)
{
	int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
	int error;

	if (fd < 0)
		return -errno;
	error = configure(fd);
	if (error) {
		close(fd);
		return -error;
	}
	return fd;
}

int buspirate_gpd_serial_write(int fd, const uint8_t *data, size_t size)
{
	while (size) {
		ssize_t n = write(fd, data, size);

		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 && errno == EAGAIN) {
			struct pollfd waiting = {.fd = fd, .events = POLLOUT};

			if (poll(&waiting, 1, 1000) <= 0)
				return EIO;
			continue;
		}
		if (n <= 0)
			return errno ? errno : EIO;
		data += n;
		size -= (size_t)n;
	}
	return 0;
}

ssize_t buspirate_gpd_serial_read(int fd, uint8_t *data, size_t size,
				  int timeout_ms)
{
	double deadline = buspirate_gpd_monotonic() + timeout_ms / 1000.0;
	size_t got = 0;

	while (got < size) {
		struct pollfd waiting = {.fd = fd, .events = POLLIN};
		double left = deadline - buspirate_gpd_monotonic();
		int ready;
		ssize_t n;

		ready =
		    poll(&waiting, 1, left > 0 ? (int)(left * 1000) + 1 : 0);
		if (ready < 0 && errno == EINTR)
			continue;
		if (ready < 0)
			return -errno;
		if (ready == 0)
			break;
		if (!((unsigned)waiting.revents & (unsigned)POLLIN))
			return -EIO;
		n = read(fd, data + got, size - got);
		if (n < 0 && (errno == EINTR || errno == EAGAIN))
			continue;
		/* A terminal that is readable and gives nothing hung up. */
		if (n <= 0)
			return n < 0 ? -errno : -EIO;
		got += (size_t)n;
	}
	return (ssize_t)got;
}

void buspirate_gpd_serial_flush(int fd)
{
	tcflush(fd, TCIFLUSH);
}

void buspirate_gpd_serial_close(int fd)
{
	if (fd < 0)
		return;
	ioctl(fd, TIOCNXCL);
	close(fd);
}
