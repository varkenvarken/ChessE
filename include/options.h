#ifndef OPTIONS_H
#define OPTIONS_H

typedef enum {
    LOGLEVEL_NONE = 0,
    LOGLEVEL_CRITICAL = 1,
    LOGLEVEL_ERROR = 2,
    LOGLEVEL_WARNING = 3,
    LOGLEVEL_INFO = 4,
    LOGLEVEL_DEBUG = 5,
    LOGLEVEL_TRACE = 6,
}loglevel_t;

extern loglevel_t loglevel;

#endif
