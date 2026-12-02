#pragma once
#define ESP_LOGD(...) ((void)0)

#if defined(_MSC_VER)
#include <string.h>
/* The MSVC C runtime lacks strlcpy. */
static inline size_t strlcpy(char *dst, const char *src, size_t capacity)
{
    const size_t size = strlen(src);
    if (capacity) {
        const size_t count = size < capacity ? size : capacity - 1;
        memcpy(dst, src, count);
        dst[count] = '\0';
    }
    return size;
}
#endif
