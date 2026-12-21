/** @file
 * @brief Shared UCI diagnostic options.
 */
#include "options.h"

/** @brief Atomic logging level shared with search and move generation. */
_Atomic(loglevel_t) loglevel = LOGLEVEL_ERROR;
