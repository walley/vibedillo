#ifndef __MSG_H__
#define __MSG_H__

#include <stdio.h>
#include <stdlib.h>
#include "prefs.h"

/*
 * Debug prints (_MSG/_MSG_WARN/_MSG_HTTP/_MSG_VERBOSE) are kept in the
 * code and enabled at runtime by setting the VIBEDILLO_DEBUG environment
 * variable. Levels:
 *   VIBEDILLO_DEBUG=1  -> _MSG, _MSG_WARN, _MSG_HTTP (important debug)
 *   VIBEDILLO_DEBUG=2  -> _MSG_VERBOSE (excessive: mouse moves, etc.)
 * (Self-contained via getenv() so no extra symbols need to be linked.)
 * Implemented as a static inline function rather than a GNU statement
 * expression macro so that -pedantic builds stay warning-free.
 */
static inline int _msg_debug_level (void)
{
   static int lvl = -1;
   if (lvl < 0) {
      const char *e = getenv ("VIBEDILLO_DEBUG");
      lvl = e ? atoi (e) : 0;
   }
   return lvl;
}

#define _MSG_DEBUG_LEVEL() _msg_debug_level ()

#define _MSG(...)                                      \
   D_STMT_START {                                      \
      if (_MSG_DEBUG_LEVEL() >= 1) {                  \
         printf(__VA_ARGS__);                          \
         fflush (stdout);                              \
      }                                                \
   } D_STMT_END

#define _MSG_WARN(...)                                 \
   D_STMT_START {                                      \
      if (_MSG_DEBUG_LEVEL() >= 1) {                  \
         printf("** WARNING **: ");                    \
         printf(__VA_ARGS__);                          \
         fflush (stdout);                              \
      }                                                \
   } D_STMT_END

#define _MSG_HTTP(...)                                 \
   D_STMT_START {                                      \
      if (_MSG_DEBUG_LEVEL() >= 1) {                  \
         printf("HTTP warning: ");                     \
         printf(__VA_ARGS__);                          \
         fflush (stdout);                              \
      }                                                \
   } D_STMT_END

#define _MSG_VERBOSE(...)                              \
   D_STMT_START {                                      \
      if (_MSG_DEBUG_LEVEL() >= 2) {                  \
         printf(__VA_ARGS__);                          \
         fflush (stdout);                              \
      }                                                \
   } D_STMT_END

#define MSG_INNARDS(prefix, ...)                   \
   D_STMT_START {                                  \
      if (prefs.show_msg){                         \
         printf(prefix __VA_ARGS__);               \
         fflush (stdout);                          \
      }                                            \
   } D_STMT_END

#define MSG(...) MSG_INNARDS("", __VA_ARGS__)
#define MSG_WARN(...) MSG_INNARDS("** WARNING **: ", __VA_ARGS__)
#define MSG_ERR(...) MSG_INNARDS("** ERROR **: ", __VA_ARGS__)
#define MSG_HTTP(...) MSG_INNARDS("HTTP warning: ", __VA_ARGS__)

/*
 * Debug output controlled by VIBEDILLO_DEBUG env var.
 * Set VIBEDILLO_DEBUG=1 to see debug messages, =2 for verbose.
 */
extern int vibedillo_debug_enabled;

#define DBG(...)                                  \
   D_STMT_START {                                  \
      if (vibedillo_debug_enabled) {               \
         printf(__VA_ARGS__);                      \
         fflush(stdout);                           \
      }                                            \
   } D_STMT_END

#define DBG_VERBOSE(...)                           \
   D_STMT_START {                                  \
      if (vibedillo_debug_enabled >= 2) {          \
         printf(__VA_ARGS__);                      \
         fflush(stdout);                           \
      }                                            \
   } D_STMT_END

#endif /* __MSG_H__ */
