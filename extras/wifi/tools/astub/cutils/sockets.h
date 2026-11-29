/* stub for a static musl build: init passes control sockets as ANDROID_SOCKET_<name>=fd */
#ifndef ASTUB_SOCKETS_H
#define ASTUB_SOCKETS_H
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#define ANDROID_SOCKET_ENV_PREFIX "ANDROID_SOCKET_"
#define ANDROID_SOCKET_DIR "/dev/socket"
static inline int android_get_control_socket(const char *name)
{
	char key[128]; const char *v; long fd; char *end;
	snprintf(key, sizeof(key), ANDROID_SOCKET_ENV_PREFIX "%s", name);
	v = getenv(key);
	if (!v) return -1;
	errno = 0; fd = strtol(v, &end, 10);
	if (errno || *end) return -1;
	return (int)fd;
}
#endif
