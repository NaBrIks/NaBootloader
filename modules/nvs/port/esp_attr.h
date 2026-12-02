#pragma once
#ifdef __cplusplus
#define IDF_DEPRECATED(message) [[deprecated(message)]]
#else
#define IDF_DEPRECATED(message)
#endif
