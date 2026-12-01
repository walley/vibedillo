#ifndef __MSG_H__
#define __MSG_H__

#include <stdio.h>
#include <stdlib.h>

#define prefs_show_msg    1

#define D_STMT_START      do
#define D_STMT_END        while (0)

/*
 * Debug prints (_MSG/_MSG_WARN) are kept in the code and enabled at
 * runtime by setting the VIBEDILLO_DEBUG environment variable.
 * (Self-contained via getenv() so no extra symbols need to be linked.)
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
