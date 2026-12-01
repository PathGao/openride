/* The SDK's cJSON.c allocates through RT-Thread; on the PC that is the C library. */
#include <stdlib.h>
#include <string.h>
#define rt_malloc malloc
#define rt_free free
#define rt_realloc realloc
#define rt_memcpy memcpy
#define rt_memset memset
