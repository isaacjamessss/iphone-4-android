/* stub: no access to the bionic property area from a static musl binary -> defaults */
#ifndef ASTUB_PROPERTIES_H
#define ASTUB_PROPERTIES_H
#include <string.h>
#define PROPERTY_KEY_MAX 32
#define PROPERTY_VALUE_MAX 92
static inline int property_get(const char *key, char *value, const char *def)
{
	(void)key;
	if (!def) { value[0] = 0; return 0; }
	strncpy(value, def, PROPERTY_VALUE_MAX - 1); value[PROPERTY_VALUE_MAX - 1] = 0;
	return strlen(value);
}
#endif
