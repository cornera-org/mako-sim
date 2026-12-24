/* Attaches Bluetooth's H4 protocol to a serial line and stays. The virtual radio wants a reset first. */
#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#define HCIUARTSETPROTO _IOW('U', 200, int)
#define HCIUARTSETFLAGS _IOW('U', 203, int)
#define HCI_UART_H4 0
#define HCI_UART_RESET_ON_INIT 1

static int fail(const char *what) { perror(what); return 1; }

int main(int argc, char **argv)
{
	int ldisc = 15 /* N_HCI */;
	struct termios t;
	int fd = argc > 1 ? open(argv[1], O_RDWR | O_NOCTTY) : -1;

	if (fd < 0 || tcgetattr(fd, &t))
		return fail("hciat: open");
	cfmakeraw(&t);
	t.c_cflag |= CLOCAL;
	tcsetattr(fd, TCSANOW, &t);
	if (ioctl(fd, TIOCSETD, &ldisc))
		return fail("hciat: line discipline");
	if (ioctl(fd, HCIUARTSETFLAGS, 1 << HCI_UART_RESET_ON_INIT) || ioctl(fd, HCIUARTSETPROTO, HCI_UART_H4))
		return fail("hciat: protocol");
	for (;;)
		pause();
}
