#ifndef __MSG_H__
#define __MSG_H__

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <ctype.h>
#include <unistd.h>

#define prefs_show_msg    1

#define D_STMT_START      do
#define D_STMT_END        while (0)

/*
 * Debug prints (_MSG/_MSG_WARN/_MSG_VERBOSE) are kept in the code and
 * enabled at runtime by setting the VIBEDILLO_DEBUG environment variable.
 * Levels:
 *   VIBEDILLO_DEBUG=1  -> _MSG, _MSG_WARN (important debug)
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

#define _MSG_VERBOSE(...)                              \
   D_STMT_START {                                      \
      if (_MSG_DEBUG_LEVEL() >= 2) {                  \
         printf(__VA_ARGS__);                          \
         fflush (stdout);                              \
      }                                                \
   } D_STMT_END

/*
 * _MSG_CRIT: critical diagnostics that must never be silenced (no
 * VIBEDILLO_DEBUG gate). Used where an assert() would otherwise abort
 * the whole app on malformed page CSS: instead of killing the app, the
 * condition is reported loudly and execution continues with a safe
 * fallback. Printed to stderr (so it shows on the terminal even when
 * stdout is redirected to a log file), uppercased, and in red bold
 * when stderr is a terminal.
 */
static inline void _msg_crit_print (const char *fmt, ...)
{
   char buf[1024];
   va_list ap;
   va_start (ap, fmt);
   vsnprintf (buf, sizeof (buf), fmt, ap);
   va_end (ap);
   for (char *p = buf; *p; p++)
      *p = (char) toupper ((unsigned char) *p);
   if (isatty (2))
      fprintf (stderr, "\033[1;31m!!! %s !!!\033[0m\n", buf);
   else
      fprintf (stderr, "!!! %s !!!\n", buf);
   fflush (stderr);
}

#define _MSG_CRIT(...)                              \
   D_STMT_START {                                   \
      _msg_crit_print (__VA_ARGS__);                \
   } D_STMT_END


#define MSG(...)                                   \
   D_STMT_START {                                  \
      if (prefs_show_msg){                         \
         printf(__VA_ARGS__);                      \
         fflush (stdout);                          \
      }                                            \
   } D_STMT_END

#define MSG_WARN(...)                              \
   D_STMT_START {                                  \
      if (prefs_show_msg)                          \
         printf("** WARNING **: " __VA_ARGS__);    \
   } D_STMT_END

#define MSG_ERR(...)                               \
   D_STMT_START {                                  \
      if (prefs_show_msg)                          \
         printf("** ERROR **: " __VA_ARGS__);      \
   } D_STMT_END

#endif /* __MSG_H__ */
