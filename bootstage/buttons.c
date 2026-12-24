/* The unit's five keys as its first input device, pressed from the PC.
 * Reads lines from a virtio serial port: "<key> <1 down | 0 up>", key 1..4 or p (power). */
#include <dirent.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

static const int codes[] = { KEY_POWER, BTN_1, BTN_2, BTN_3, BTN_4 };

static void emit(int fd, int type, int code, int value)
{
	struct input_event e = { .type = type, .code = code, .value = value };

	if (write(fd, &e, sizeof(e)) != sizeof(e))
		perror("buttons: event");
}

int main(int argc, char **argv)
{
	struct uinput_setup s = { .id = { .bustype = BUS_HOST, .vendor = 1, .product = 1 }, .name = "gpio-keys" };
	int fd = open("/dev/uinput", O_WRONLY);
	char b[1], line[8];
	unsigned int i, len = 0;
	int port, n;

	if (fd < 0)
		return perror("buttons: uinput"), 1;
	ioctl(fd, UI_SET_EVBIT, EV_KEY);
	for (i = 0; i < 5; i++)
		ioctl(fd, UI_SET_KEYBIT, codes[i]);
	if (ioctl(fd, UI_DEV_SETUP, &s) || ioctl(fd, UI_DEV_CREATE))
		return perror("buttons: create"), 1;
	port = open(argc > 1 ? argv[1] : "", O_RDONLY | O_NONBLOCK);
	if (port < 0)
		return perror("buttons: port"), 1;
	if (fork())		/* the caller goes on once the device exists */
		return 0;
	/* the port stays open: its path is gone once the unit's system has started */
	for (;;) {
		n = read(port, b, 1);
		if (n != 1) {	/* nobody connected, or nothing sent */
			usleep(20000);
			continue;
		}
		if (*b == '\n' && len >= 3) {
			i = line[0] == 'p' ? 0 : (unsigned int)(line[0] - '0');
			if (i <= 4) {
				emit(fd, EV_KEY, codes[i], line[2] == '1');
				emit(fd, EV_SYN, SYN_REPORT, 0);
			}
		}
		if (*b == '\n')
			len = 0;
		else if (len < sizeof(line))
			line[len++] = *b;
	}
}
