#ifndef PJVM_JAR_H
#define PJVM_JAR_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

void    *jar_open(const char *path);
/* returns buffer (pinned heap if pinned, else malloc) or NULL */
uint8_t *jar_read(void *jar, const char *name, uint32_t *len, bool pinned);
/* reads Main-Class from META-INF/MANIFEST.MF into buf (dots); returns false if none */
bool     jar_main_class(void *jar, char *buf, size_t n);

/* raw DEFLATE decode; returns bytes written or -1 */
int      inflate_raw(const uint8_t *src, size_t srclen, uint8_t *dst, size_t dstlen);

#endif
