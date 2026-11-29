/* Minimal Wireless-Extensions scanner for the iPhone 4 Android port (no iwlist on Gingerbread).
 * usage: wscan [ifname]   (default eth0) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <linux/wireless.h>

int main(int argc, char **argv)
{
	const char *ifn = argc > 1 ? argv[1] : "eth0";
	int s = socket(AF_INET, SOCK_DGRAM, 0), tries, len = 65535;
	struct iwreq w;
	char *buf = malloc(len), *p, *end;

	memset(&w, 0, sizeof(w));
	strncpy(w.ifr_name, ifn, IFNAMSIZ);
	{
		/* bcm4329 CSCAN build: scans are started by the "CSCAN " private command
		 * (what Android's wpa_supplicant sends), broadcast SSID TLV */
		static char cmd[] = { 'C','S','C','A','N',' ', 'S',1,0,0, 'S',0 };
		w.u.data.pointer = cmd; w.u.data.length = sizeof(cmd);
		if (ioctl(s, SIOCSIWPRIV, &w) < 0) { perror("CSCAN (SIOCSIWPRIV)"); return 1; }
	}
	for (tries = 0; tries < 50; tries++) {
		usleep(300000);
		memset(&w, 0, sizeof(w));
		strncpy(w.ifr_name, ifn, IFNAMSIZ);
		w.u.data.pointer = buf; w.u.data.length = len;
		if (ioctl(s, SIOCGIWSCAN, &w) == 0 && w.u.data.length > 0) break;
		if (errno == 0 || w.u.data.length == 0) { errno = EAGAIN; continue; }
		if (errno != EAGAIN) { perror("SIOCGIWSCAN"); return 1; }
	}
	if (tries == 50) { fprintf(stderr, "scan timed out\n"); return 1; }
	printf("%d bytes of scan data\n", w.u.data.length);
	p = buf; end = buf + w.u.data.length;
	while (p + IW_EV_LCP_PK_LEN <= end) {
		struct iw_event ev;
		memcpy(&ev, p, IW_EV_LCP_PK_LEN);
		if (ev.len <= IW_EV_LCP_PK_LEN || p + ev.len > end) break;
		char *d = p + IW_EV_LCP_PK_LEN;
		switch (ev.cmd) {
		case SIOCGIWAP: {
			unsigned char *m = (unsigned char *)d + 2; /* sockaddr sa_data */
			printf("\nBSSID %02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
			break; }
		case SIOCGIWESSID: {
			struct iw_point pt; memcpy(&pt, d, sizeof(pt));
			/* kernel >= 2.6.19 packs iw_point without pointer: length at d[0..1], flags d[2..3], data after */
			unsigned short l = *(unsigned short *)d;
			char ssid[33] = {0};
			if (l > 32) l = 32;
			memcpy(ssid, d + 4, l);
			printf("  ssid \"%s\"", ssid);
			break; }
		case SIOCGIWFREQ: {
			struct iw_freq f; memcpy(&f, d, sizeof(f));
			double v = f.m; int e; for (e = 0; e < f.e; e++) v *= 10;
			if (v < 1000) printf("  ch %g", v); else printf("  %.3f GHz", v / 1e9);
			break; }
		case IWEVQUAL: {
			struct iw_quality q; memcpy(&q, d, sizeof(q));
			printf("  sig %d dBm", (signed char)q.level);
			break; }
		case SIOCGIWENCODE: {
			unsigned short fl = *(unsigned short *)(d + 2);
			printf("  %s", (fl & IW_ENCODE_DISABLED) ? "open" : "encrypted");
			break; }
		}
		p += ev.len;
	}
	printf("\n");
	return 0;
}
