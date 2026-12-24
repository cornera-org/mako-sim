/* Joins the unit's own Wi-Fi network as the phone does, and carries the phone's frames.
 *
 * usage: station <cable interface> <Wi-Fi interface> <folder that becomes the unit's root>
 * Runs in its own network, out of the unit's sight. The frames of the phone in the Android emulator
 * arrive on the cable; the Wi-Fi card takes the phone's address and joins with the unit's password.
 * A phone that is silent is asked whether it is still there (ARP). Without an answer the card leaves too.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <linux/if_packet.h>
#include <net/ethernet.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CONF "/run/sim-phone.conf"

static void updown(const char *name, int up)
{
	struct ifreq r = { 0 };
	int s = socket(AF_INET, SOCK_DGRAM, 0);

	strncpy(r.ifr_name, name, IFNAMSIZ - 1);
	ioctl(s, SIOCGIFFLAGS, &r);
	r.ifr_flags = up ? r.ifr_flags | IFF_UP : r.ifr_flags & ~IFF_UP;
	if (ioctl(s, SIOCSIFFLAGS, &r))
		perror("station: up or down");
	close(s);
}

static void address(const char *name, const unsigned char *mac)
{
	struct ifreq r = { 0 };
	int s = socket(AF_INET, SOCK_DGRAM, 0);

	strncpy(r.ifr_name, name, IFNAMSIZ - 1);
	r.ifr_hwaddr.sa_family = ARPHRD_ETHER;
	memcpy(r.ifr_hwaddr.sa_data, mac, 6);
	if (ioctl(s, SIOCSIFHWADDR, &r))
		perror("station: address");
	close(s);
}

static int raw(const char *name)
{
	struct sockaddr_ll a = { .sll_family = AF_PACKET, .sll_protocol = htons(ETH_P_ALL), .sll_ifindex = if_nametoindex(name) };
	int s = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));

	if (s < 0 || !a.sll_ifindex || bind(s, (struct sockaddr *)&a, sizeof(a))) {
		perror(name);
		exit(1);
	}
	/* also the frames for the unit's address: QEMU's card drops them otherwise */
	struct packet_mreq all = { .mr_ifindex = a.sll_ifindex, .mr_type = PACKET_MR_PROMISC };
	if (setsockopt(s, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &all, sizeof(all)))
		perror("station: all frames");
	return s;
}

static int frame(int s, unsigned char *b, size_t n)
{
	struct sockaddr_ll a;
	socklen_t l = sizeof(a);
	int k = recvfrom(s, b, n, MSG_DONTWAIT, (struct sockaddr *)&a, &l);

	return k > 14 && a.sll_pkttype != PACKET_OUTGOING ? k : 0;
}

/* the unit's own settings say which network to join */
static int configure(void)
{
	char line[256], ssid[80] = "", pass[80] = "";
	int mhz = 0;
	FILE *f = fopen("/run/wifi/wpa_supplicant.conf", "r");

	while (f && fgets(line, sizeof(line), f)) {
		sscanf(line, " ssid=\"%79[^\"]\"", ssid);
		sscanf(line, " psk=\"%79[^\"]\"", pass);
		sscanf(line, " frequency=%d", &mhz);
	}
	if (f)
		fclose(f);
	if (!*pass && (f = fopen("/var/lib/wifi/passphrase", "r"))) {
		if (!fgets(pass, sizeof(pass), f))
			*pass = 0;
		pass[strcspn(pass, "\r\n")] = 0;
		fclose(f);
	}
	if (!*ssid || !*pass)
		return 0;
	umask(077);
	f = fopen(CONF, "w");
	if (!f)
		return 0;
	fprintf(f, "network={\nssid=\"%s\"\npsk=\"%s\"\nscan_ssid=1\n", ssid, pass);
	if (mhz)	/* no need to search all the others, which takes long */
		fprintf(f, "scan_freq=%d\n", mhz);
	fprintf(f, "}\n");
	return !fclose(f);
}

static int linked(const char *name)
{
	struct ifreq r = { 0 };
	int s = socket(AF_INET, SOCK_DGRAM, 0);

	strncpy(r.ifr_name, name, IFNAMSIZ - 1);
	ioctl(s, SIOCGIFFLAGS, &r);
	close(s);
	return !!(r.ifr_flags & IFF_RUNNING);
}

/* asks the phone for its address, in the name of the unit */
static void probe(int s, const unsigned char *phone, const unsigned char *ip, const unsigned char *unit, const unsigned char *unitip)
{
	unsigned char b[60] = { 0 };

	memcpy(b, phone, 6);
	memcpy(b + 6, unit, 6);
	memcpy(b + 12, "\x08\x06\0\x01\x08\0\x06\x04\0\x01", 10);
	memcpy(b + 22, unit, 6);
	memcpy(b + 28, unitip, 4);
	memcpy(b + 38, ip, 4);
	send(s, b, sizeof(b), MSG_DONTWAIT);
}

int main(int argc, char **argv)
{
	unsigned char b[65536], phone[6] = { 0 }, ip[4] = { 0 }, unit[6] = { 0 }, unitip[4] = { 0 };
	struct pollfd p[2];
	time_t last = 0, asked = 0, joined = 0;
	pid_t wpa = 0;
	int k;

	if (argc != 4 || chdir(argv[3]))
		return 1;
	/* the unit's system replaces the boot stage around us, then its files are ours too */
	while (access("./run/wifi/wpa_supplicant.conf", R_OK))
		sleep(1);
	if (chroot("."))
		return perror("station: root"), 1;
	updown(argv[1], 1);
	p[0] = (struct pollfd){ .fd = raw(argv[1]), .events = POLLIN };
	p[1] = (struct pollfd){ .fd = raw(argv[2]), .events = POLLIN };
	for (;;) {
		poll(p, 2, 1000);
		while ((k = frame(p[0].fd, b, sizeof(b)))) {
			if (memcmp(phone, b + 6, 6) && !(b[6] & 1)) {	/* another phone, or its new random address */
				if (wpa) {
					kill(wpa, SIGTERM);
					waitpid(wpa, NULL, 0);
					wpa = 0;
				}
				memcpy(phone, b + 6, 6);
			}
			last = time(NULL);
			if (!memcmp(b + 12, "\x08\0", 2) && k >= 34 && memcmp(b + 26, "\0\0\0\0", 4))
				memcpy(ip, b + 26, 4);
			if (!wpa && configure()) {
				joined = last;
				updown(argv[2], 0);
				address(argv[2], phone);
				updown(argv[2], 1);
				wpa = fork();
				if (!wpa) {
					execl("/usr/sbin/wpa_supplicant", "wpa_supplicant", "-i", argv[2], "-c", CONF, (char *)0);
					_exit(1);
				}
			}
			if (send(p[1].fd, b, k, MSG_DONTWAIT) < 0 && errno == ENETDOWN)
				usleep(1000);
		}
		while ((k = frame(p[1].fd, b, sizeof(b)))) {
			if (!memcmp(b + 12, "\x08\0", 2) && k >= 34 && !memcmp(b, phone, 6)) {
				memcpy(unit, b + 6, 6);
				memcpy(unitip, b + 26, 4);
			}
			if (ntohs(*(unsigned short *)(b + 12)) != ETH_P_PAE)
				send(p[0].fd, b, k, MSG_DONTWAIT);
		}
		if (!wpa)
			continue;
		if (linked(argv[2]))
			joined = time(NULL);
		if (time(NULL) - last > 20 && time(NULL) - asked > 4 && *ip && *unitip) {
			asked = time(NULL);
			probe(p[0].fd, phone, ip, unit, unitip);
		}
		/* gone, or the unit has moved to another channel */
		if (time(NULL) - last > 45 || time(NULL) - joined > 8) {
			kill(wpa, SIGTERM);
			waitpid(wpa, NULL, 0);
			wpa = 0;
		}
	}
}
