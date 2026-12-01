#ifndef __MSG_H__
#define __MSG_H__

#include <stdio.h>
#include <stdlib.h>
#include "prefs.h"

/*
 * Debug prints (_MSG/_MSG_WARN/_MSG_HTTP) are kept in the code and
 * enabled at runtime by setting the VIBEDILLO_DEBUG environment
 * variable. (Self-contained via getenv() so no extra symbols need to
 * be linked, e.g. by unit tests.)
 */
#define _MSG(...)                                      \
   D_STMT_START {                                      \
      static int _msg_dbg = -1;                        \
      if (_msg_dbg < 0)                                \
         _msg_dbg = getenv("VIBEDILLO_DEBUG") ? 1 : 0; \
      if (_msg_dbg) {                                  \
         printf(__VA_ARGS__);                          \
         fflush (stdout);                              \
      }                                                \
   } D_STMT_END

#define _MSG_WARN(...)                                 \
   D_STMT_START {                                      \
      static int _msg_dbg = -1;                        \
      if (_msg_dbg < 0)                                \
         _msg_dbg = getenv("VIBEDILLO_DEBUG") ? 1 : 0; \
      if (_msg_dbg) {                                  \
         printf("** WARNING **: ");                    \
         printf(__VA_ARGS__);                          \
         fflush (stdout);                              \
      }                                                \
   } D_STMT_END

#define _MSG_HTTP(...)                                 \
   D_STMT_START {                                      \
      static int _msg_dbg = -1;                        \
      if (_msg_dbg < 0)                                \
         _msg_dbg = getenv("VIBEDILLO_DEBUG") ? 1 : 0; \
      if (_msg_dbg) {                                  \
         printf("HTTP warning: ");                     \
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
 * Set VIBEDILLO_DEBUG=1 to see debug messages.
 */
extern int vibedillo_debug_enabled;

#define DBG(...)                                  \
   D_STMT_START {                                  \
      if (vibedillo_debug_enabled) {               \
         printf(__VA_ARGS__);                      \
         fflush(stdout);                           \
      }                                            \
   } D_STMT_END

#endif /* __MSG_H__ */
