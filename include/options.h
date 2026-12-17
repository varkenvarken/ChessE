#ifndef OPTIONS_H
#define OPTIONS_H

#include <stdatomic.h>

typedef enum {
    LOGLEVEL_NONE = 0,
    LOGLEVEL_CRITICAL = 1,
    LOGLEVEL_ERROR = 2,
    LOGLEVEL_WARNING = 3,
    LOGLEVEL_INFO = 4,
    LOGLEVEL_DEBUG = 5,
    LOGLEVEL_TRACE = 6,
}loglevel_t;

/* Shared by the command and search threads; it does not synchronize other state. */
extern _Atomic(loglevel_t) loglevel;

#endif
