// Picks what to start, by the rules of the unit's boot loader (awboot, main.c and lib/bootconf.c):
// boot.cfg names the slots, a slot with too many unconfirmed starts or marked bad is skipped,
// and every start counts until the running system confirms it (slotctl boot-ok).
// usage: slots <boot folder> [R]     prints: <rootfs slot> <master slot or -> <kernel arguments>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define PAGE 0x07090000 // the page with the T113's RTC backup registers
#define FIRST 0x100
#define MAX_TRIES 2
#define say(...) fprintf(stderr, "BOOT: " __VA_ARGS__)

static const char *dir;
static char text[512];

static int load(const char *name) {
	char path[256];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "r");
	size_t n = f ? fread(text, 1, sizeof text - 1, f) : 0;
	if (f) fclose(f);
	text[n] = 0;
	return n > 0;
}

// The value of the first line that begins with this name, as long as fits.
static int value(const char *name, char *to, size_t size) {
	for (char *line = text; line && *line; line = strchr(line, '\n'), line = line ? line + 1 : 0) {
		while (*line == ' ') line++;
		if (strncmp(line, name, strlen(name))) continue;
		char *from = line + strcspn(line, "=\r\n");
		if (*from != '=') return 0;
		from += 1 + strspn(from + 1, " \t");
		snprintf(to, size, "%.*s", (int)strcspn(from, "\r\n"), from);
		return 1;
	}
	return 0;
}

static char named(const char *key, char otherwise) {
	char v[2] = "";
	if (!load("boot.cfg")) say("boot.cfg is missing or empty\n");
	return value(key, v, sizeof v) && *v ? *v : otherwise;
}

static int usable(char slot, uint32_t starts) {
	char name[] = "?.state", *line = text;
	*name = slot;
	if (starts > MAX_TRIES) return say("slot %c has %u failures, ignored\n", slot, starts), 0;
	if (!load(name)) return 1;
	for (; line && *line; line = strchr(line, '\n'), line = line ? line + 1 : 0) {
		while (*line == ' ') line++;
		if (!strncmp(line, "bad", 3)) return say("slot %c is marked bad\n", slot), 0;
		if (!strncmp(line, "good", 4)) return 1;
	}
	return 1;
}

static int has(const char *key, long at, uint32_t magic) {
	char name[32] = "", path[256];
	uint32_t found = 0;
	value(key, name, sizeof name);
	snprintf(path, sizeof path, "%s/%s", dir, name);
	int f = open(path, O_RDONLY);
	int ok = *name && f >= 0 && pread(f, &found, 4, at) == 4 && found == magic;
	if (f >= 0) close(f);
	if (!ok) say("no %s in %s\n", key, path);
	return ok;
}

int main(int argc, char **argv) {
	if (argc < 2) return 2;
	dir = argv[1];
	int mem = open("/dev/mem", O_RDWR | O_SYNC);
	void *page = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, mem, PAGE);
	if (page == MAP_FAILED) return say("no registers: %s\n", strerror(errno)), 1;
	volatile uint32_t *starts = (volatile uint32_t *)((char *)page + FIRST);

	int good[5];
	for (int i = 0; i < 3; i++) good[i] = usable("RAB"[i], starts[i]);
	char slot = argc > 2 ? 'R' : named("slot", 'R');
	int n = slot == 'A' ? 1 : slot == 'B' ? 2 : 0;
	if (n && !good[n]) {
		n = good[3 - n] ? 3 - n : 0;
		say("switch to slot %c\n", "RAB"[n]);
	}
	slot = "RAB"[n];

	// awboot goes on calling it by the first name if it has to take the settings of another one
	char cfg[] = "?.cfg", args[128] = "";
	cfg[0] = slot;
	if (!load(cfg)) {
		cfg[0] = n && good[3 - n] ? "RAB"[3 - n] : 'R';
		say("no settings for slot %c, taking those of %c\n", slot, cfg[0]);
		if (!load(cfg) && (cfg[0] == 'R' || !load("R.cfg"))) return say("no settings for the recovery\n"), 1;
	}
	value("args", args, sizeof args);
	if (!has("kernel", 0x24, 0x016f2818) || !has("dtb", 0, 0xedfe0dd0)) return 1;

	char master = '-';
	int m = 0;
	if (n) {
		for (int i = 3; i < 5; i++) good[i] = usable("MN"[i - 3], starts[i]);
		m = named("master", 'M') == 'N' ? 4 : 3;
		if (!good[m] && good[7 - m]) say("switch master slot to %c\n", "MN"[(m = 7 - m) - 3]);
		master = "MN"[m - 3];
	}
	starts[n] += 1;
	if (m) starts[m] += 1;
	say("slot %c, master %c\n", slot, master);
	printf("%c %c %s\n", slot, master, args);
	return 0;
}
