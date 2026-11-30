/*
 * File: proto_about.cc
 *
 * Copyright (C) 1999-2007 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright (C) 2024-2025 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include "config.h"
#include "cache.h"
#include "prefs.h"
#include "msg.h"
#include "IO/Url.h"
#include "web.hh"
#include "dlib/dlib.h"
#include "cookies_store.h"
#include "cookies.h"
#include "dicache.h"
#include "decode.h"
#include "proto_about.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declaration for cookies_row_cb matching cookies_store_iter_cb */
static void cookies_row_cb(const char *domain, const char *path,
                          const char *name, const char *value,
                          bool_t host_only, bool_t secure,
                          bool_t session_only, time_t expires_at,
                          void *userdata);

/**
 * \file proto_about.cc
 * \brief about: protocol implementation - simple content generators
 *
 * Handles about: URLs like about:about, about:splash, about:cookies, etc.
 * The complex handlers (about:config, about:settings) remain in cache.c
 * where they can access prefs helper functions.
 */

Dstr *About_splash(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>Welcome to " PACKAGE_NAME "</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body {\n"
      "      background: light-dark(white, #111111);\n"
      "      color: light-dark(black, #eeeeee);\n"
      "      margin: 3em;\n"
      "      font-size: 16px;\n"
      "      font-family: sans-serif;\n"
      "      line-height: 1.4em;\n"
      "    }\n"
      "    .main { max-width: 40em; }\n"
      "    p { margin-top: 1em; }\n"
      "    ul { margin-left: 1em; }\n"
      "    li { margin-top: 0.5em; }\n"
      "    kbd {\n"
      "      display: inline-block;\n"
      "      border: solid 1px light-dark(#999999, #666666);\n"
      "      padding: 1px 3px;\n"
      "    }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<div class=\"main\">\n"

      "<h1>Welcome to " PACKAGE_NAME "</h1>\n"

      "<p>Welcome to " PACKAGE_NAME " " VERSION ", a small and fast graphical web browser. To\n"
      "access the help click the question mark button <code><kbd>?</kbd></code> in the top\n"
      "right corner at any time. Here are some tips to get you started:</p>\n"

      "<ul>\n"
      "  <li>The main configuration file is at <code>~/.config/" PACKAGE_NAME "/" PACKAGE_NAME "rc</code>.</li>\n"
      "  <li>Most actions can also be done by using the <a href='about:keys'>keyboard</a>.</li>\n"
      "  <li>Cookies are <em>disabled by default</em>.</li>\n"
      "  <li>Several " PACKAGE_NAME " plugins are available.</li>\n"
      "</ul>\n"

      "<p>See more details in the\n"
      " <a href=\"https://walley.org/\">" PACKAGE_NAME " website</a>.</p>\n"

      "</div>\n"
      "</body>\n"
      "</html>\n");
   return s;
}

Dstr *About_about(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>about:about - " PACKAGE_NAME "</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body { margin: 3em; font-family: sans-serif; }\n"
      "    h1 { margin-top: 0; }\n"
      "    ul { margin-left: 1em; }\n"
      "    li { margin-top: 0.5em; }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>Supported about: URLs</h1>\n"
      "<ul>\n"
      "  <li><a href=\"about:about\">about:about</a> - This list</li>\n"
      "  <li><a href=\"about:" PACKAGE_NAME "\">about:" PACKAGE_NAME "</a> - " PACKAGE_NAME " version info</li>\n"
      "  <li><a href=\"about:settings\">about:settings</a> - Settings UI (change proxy etc.)</li>\n"
      "  <li><a href=\"about:config\">about:config</a> - Raw configuration values</li>\n"
      "  <li><a href=\"about:cache\">about:cache</a> - Cache statistics</li>\n"
      "  <li><a href=\"about:dicache\">about:dicache</a> - Dicache statistics</li>\n"
      "  <li><a href=\"about:splash\">about:splash</a> - Welcome page</li>\n"
      "  <li><a href=\"about:cookies\">about:cookies</a> - Stored cookies</li>\n"
      "</ul>\n"
      "</body>\n"
      "</html>\n");
   return s;
}

Dstr *About_dillo(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>about:" PACKAGE_NAME " - " PACKAGE_NAME " version info</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body { margin: 3em; font-family: sans-serif; }\n"
      "    h1 { margin-top: 0; }\n"
      "    p { margin-top: 1em; }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>" PACKAGE_NAME " " VERSION "</h1>\n"
      "<p>A small and fast graphical web browser.</p>\n"
      "<p>Copyright (C) 1999-2007 Jorge Arellano Cid <jcid@dillo.org></p>\n"
      "<p>Copyright (C) 2024-2025 Rodrigo Arias Mallo <rodarima@gmail.com></p>\n"
      "<p>This program is free software; you can redistribute it and/or modify\n"
      "it under the terms of the GNU General Public License as published by\n"
      "the Free Software Foundation; either version 3 of the License, or\n"
      "(at your option) any later version.</p>\n"
      "</body>\n"
      "</html>\n");
   return s;
}

Dstr *About_forbidden(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>403 Forbidden - " PACKAGE_NAME "</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body { margin: 3em; font-family: sans-serif; }\n"
      "    h1 { margin-top: 0; color: #cc0000; }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>403 Forbidden</h1>\n"
      "<p>Access to this resource is forbidden.</p>\n"
      "</body>\n"
      "</html>\n");
   return s;
}

Dstr *About_cookies(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>about:cookies - " PACKAGE_NAME "</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body { margin: 3em; font-family: sans-serif; }\n"
      "    h1 { margin-top: 0; }\n"
      "    table { border-collapse: collapse; }\n"
      "    th, td { border: 1px solid light-dark(#cccccc, #444444); "
      "padding: 4px 10px; text-align: left; vertical-align: top; }\n"
      "    th { background: light-dark(#f0f0f0, #1a1a1a); }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>Stored cookies</h1>\n");

   dStr_append(s, "<table>\n<tr>\n");
   dStr_append(s, "<th>Name</th><th>Value</th><th>Domain</th>"
                  "<th>Path</th><th>Expires</th><th>Secure</th>\n");
   dStr_append(s, "</tr>\n");

   cookies_store_iterate(cookies_row_cb, s);

   dStr_append(s, "</table>\n");

   dStr_append(s,
      "</body>\n"
      "</html>\n");
   return s;
}

/* Callback for cookies_store_iterate() matching cookies_store_iter_cb */
static void cookies_row_cb(const char *domain, const char *path,
                          const char *name, const char *value,
                          bool_t host_only, bool_t secure,
                          bool_t session_only, time_t expires_at,
                          void *userdata)
{
   Dstr *s = (Dstr *)userdata;

   char expires[64];
   if (expires_at)
      snprintf(expires, sizeof(expires), "%ld", (long)expires_at);
   else
      strcpy(expires, "Session");

   dStr_append(s, "<tr>\n");
   dStr_append(s, "<td>");
   dStr_append(s, domain);
   dStr_append(s, "</td><td>");
   dStr_append(s, value);
   dStr_append(s, "</td><td>");
   dStr_append(s, domain);
   dStr_append(s, "</td><td>");
   dStr_append(s, path);
   dStr_append(s, "</td><td>");
   dStr_append(s, expires);
   dStr_append(s, "</td><td>");
   dStr_append(s, secure ? "Yes" : "No");
   dStr_append(s, "</td>\n</tr>\n");
}

/**
 * \brief Dispatch about: URLs to their handlers
 *
 * Routes about:* URLs to the appropriate content generator and injects
 * the result into the cache entry as text/html.
 */
int proto_about_dispatcher(CacheEntry_t *entry, DilloWeb *web)
{
   Dstr *s = NULL;
   const char *path = URL_PATH(entry->Url);

   if (strcmp(path, "cache") == 0) {
      s = Cache_stats();
   } else if (strcmp(path, "dicache") == 0) {
      s = a_Dicache_stats();
   } else if (strcmp(path, "about") == 0) {
      s = About_about();
   } else if (strcmp(path, PACKAGE_NAME) == 0) {
      s = About_dillo();
   } else if (strcmp(path, "config") == 0) {
      s = About_config();
   } else if (strcmp(path, "settings") == 0) {
      s = About_settings_page();
   } else if (strcmp(path, "settings/apply") == 0) {
      /* Allow apply from anywhere for now (form submit is broken for about: pages) */
      s = About_settings_apply(entry->Url);
   } else if (strcmp(path, "splash") == 0) {
      s = About_splash();
   } else if (strcmp(path, "forbidden") == 0) {
      s = About_forbidden();
   } else if (strcmp(path, "cookies") == 0) {
      s = About_cookies();
   }

   if (s != NULL) {
      a_Cache_entry_inject(entry->Url, s->str, s->len,
            CA_GotHeader | CA_GotLength);
      /* Ensure text/html content type so the HTML parser is invoked */
      a_Cache_set_content_type(entry->Url, "text/html", "h");
      dStr_free(s, 1);
   }

   return 0;
}

#ifdef __cplusplus
}
#endif