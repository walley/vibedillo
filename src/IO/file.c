/*
 * File: file.c
 *
 * Copyright (C) 2024-2026 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

/*
 * In-process file: protocol handler.
 * Reads local files/directories and injects them into the cache,
 * eliminating the need for the file.dpi plugin.
 */

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <string.h>
#include <strings.h>
#include <limits.h>
#include <stdlib.h>

#include "../msg.h"
#include "../url.h"
#include "../cache.h"
#include "dlib/dlib.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* Content type detection based on file extension */
static const char *File_content_type(const char *filename)
{
   const char *ext = strrchr(filename, '.');
   if (!ext) return NULL;
   ext++;

   if (!strcasecmp(ext, "html") || !strcasecmp(ext, "htm") || !strcasecmp(ext, "xhtml"))
      return "text/html";
   if (!strcasecmp(ext, "css"))
      return "text/css";
   if (!strcasecmp(ext, "js"))
      return "application/javascript";
   if (!strcasecmp(ext, "json"))
      return "application/json";
   if (!strcasecmp(ext, "xml"))
      return "application/xml";
   if (!strcasecmp(ext, "txt") || !strcasecmp(ext, "log") ||
       !strcasecmp(ext, "conf") || !strcasecmp(ext, "cfg"))
      return "text/plain; charset=utf-8";
   if (!strcasecmp(ext, "png"))
      return "image/png";
   if (!strcasecmp(ext, "jpg") || !strcasecmp(ext, "jpeg"))
      return "image/jpeg";
   if (!strcasecmp(ext, "gif"))
      return "image/gif";
   if (!strcasecmp(ext, "svg"))
      return "image/svg+xml";
   if (!strcasecmp(ext, "ico"))
      return "image/x-icon";
   if (!strcasecmp(ext, "pdf"))
      return "application/pdf";
   if (!strcasecmp(ext, "zip"))
      return "application/zip";
   if (!strcasecmp(ext, "gz"))
      return "application/gzip";
   if (!strcasecmp(ext, "mp3"))
      return "audio/mpeg";
   if (!strcasecmp(ext, "mp4"))
      return "video/mp4";
   if (!strcasecmp(ext, "woff"))
      return "font/woff";
   if (!strcasecmp(ext, "woff2"))
      return "font/woff2";
   if (!strcasecmp(ext, "ttf"))
      return "font/ttf";

   return "application/octet-stream";
}

/* Normalize a file: URL to a local filesystem path */
static char *File_normalize_path(const char *url)
{
   const char *path;

   if (!url || strncasecmp(url, "file:", 5) != 0)
      return NULL;

   path = url + 5;

   /* Skip //localhost/ or //hostname/ */
   if (strncmp(path, "//localhost/", 12) == 0)
      path += 11;
   else if (strncmp(path, "//", 2) == 0) {
      path += 2;
      const char *p = strchr(path, '/');
      path = p ? p : "/";
   }

   /* Tilde expansion */
   if (path[0] == '~') {
      const char *home = getenv("HOME");
      if (home)
         return dStrconcat(home, path + 1, NULL);
   }

   /* Percent-decode */
   {
      Dstr *ds = dStr_sized_new(strlen(path) + 1);
      for (int i = 0; path[i]; ++i) {
         if (path[i] == '%' && path[i+1] && path[i+2]) {
            char hex[3] = { path[i+1], path[i+2], 0 };
            dStr_append_c(ds, (char)strtol(hex, NULL, 16));
            i += 2;
         } else {
            dStr_append_c(ds, path[i]);
         }
      }
      char *result = ds->str;
      dStr_free(ds, 0);
      return result;
   }
}

/**
 * Read a file: URL and inject its content into the cache.
 * Handles regular files, directory listings, and error pages.
 */
void a_File_inject_url(DilloUrl *url)
{
   const char *url_str = URL_STR(url);
   char *fpath;
   struct stat sb;
   Dstr *content = NULL;
   const char *ctype = "text/html";

   fpath = File_normalize_path(url_str);

   if (!fpath || stat(fpath, &sb) != 0) {
      /* File not found - inject 404 page */
      content = dStr_new(
         "<!DOCTYPE HTML>\n<html>\n<head>\n"
         "  <title>404 Not Found</title>\n"
         "  <meta name=\"color-scheme\" content=\"dark light\">\n"
         "</head>\n<body>\n"
         "<h1>404 Not Found</h1>\n"
         "<p>The requested file could not be found:</p>\n"
         "<p><code>");
      dStr_append(content, url_str);
      dStr_append(content,
         "</code></p>\n"
         "</body>\n</html>\n");
      a_Cache_entry_inject(url, content->str, content->len,
                           CA_GotHeader | CA_GotLength | CA_InternalUrl);
      a_Cache_set_content_type(url, "text/html", "h");
      dStr_free(content, 1);
      dFree(fpath);
      return;
   }

   if (S_ISDIR(sb.st_mode)) {
      /* Directory listing */
      DIR *dir = opendir(fpath);
      if (!dir) {
         dFree(fpath);
         return;
      }
      content = dStr_new(
         "<!DOCTYPE HTML>\n<html>\n<head>\n"
         "  <title>Directory listing: ");
      dStr_append(content, url_str);
      dStr_append(content,
         "</title>\n"
         "  <meta name=\"color-scheme\" content=\"dark light\">\n"
         "  <style>\n"
         "    body { font-family: sans-serif; margin: 2em; }\n"
         "  </style>\n"
         "</head>\n<body>\n"
         "<h1>Directory listing: ");
      dStr_append(content, url_str);
      dStr_append(content, "</h1>\n<hr>\n");

      struct dirent *entry;
      while ((entry = readdir(dir)) != NULL) {
         if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
         char fullpath[PATH_MAX];
         snprintf(fullpath, sizeof(fullpath), "%s/%s", fpath, entry->d_name);
         struct stat esb;
         if (stat(fullpath, &esb) == 0 && S_ISDIR(esb.st_mode)) {
            dStr_sprintfa(content, "<a href=\"file://%s/\">%s/</a> (directory)<br>\n",
                          fullpath, entry->d_name);
         } else {
            dStr_sprintfa(content, "<a href=\"file://%s\">%s</a> (%lld bytes)<br>\n",
                          fullpath, entry->d_name, (long long)esb.st_size);
         }
      }
      closedir(dir);
      dStr_append(content, "<hr>\n</body>\n</html>\n");
      ctype = "text/html";
   } else {
      /* Regular file - read it into memory */
      int fd = open(fpath, O_RDONLY);
      if (fd < 0) {
         dFree(fpath);
         return;
      }
      content = dStr_sized_new(sb.st_size + 1);
      char buf[16384];
      ssize_t n;
      while ((n = read(fd, buf, sizeof(buf))) > 0)
         dStr_append_l(content, buf, n);
      close(fd);
      ctype = File_content_type(fpath);
   }

   a_Cache_entry_inject(url, content->str, content->len,
                        CA_GotHeader | CA_GotLength | CA_InternalUrl);
   a_Cache_set_content_type(url, ctype, "h");
   dStr_free(content, 1);
   dFree(fpath);
}
