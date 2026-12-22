/*
 * File: proto_dev.cc
 *
 * Copyright (C) 2026-2027 Michal Grezl <michal@grezl.eu>
 * Copyright 2010-2015 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright 2024-2025 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include <stdio.h>
#include <string.h>

#include "cache.h"
#include "capi.h"
#include "proto_dev.hh"

static const char *DOCTYPE =
 "<!DOCTYPE HTML PUBLIC '-//W3C//DTD HTML 4.01 Transitional//EN'>";

extern "C" {

/*
 * Send source as html text with line numbers
 * (handles embedded null chars correctly).
 */
void send_html_text(Dsh *sh, const char *url, int data_size)
{
   int bytes_read = 0, old_line = 0, line = 1, token_size = 0;
   char *p, *q, *token, line_str[128];

   if (dStrnAsciiCasecmp(url, "dpi:", 4) == 0 &&
       strncmp(url+4, "/vsource/:", 10) == 0)
      url += 14;

   /* Send HTTP header for html text MIME type */
   a_Dpip_dsh_write_str(sh, 0, "Content-type: text/html\n\n");

   a_Dpip_dsh_write_str(sh, 0, DOCTYPE);
   a_Dpip_dsh_printf(sh, 0,
                     "\n"
                     "<html><head>\n"
                     "<title>Source for %s</title>\n"
                     "<style type=\"text/css\">\n"
                     "  body {\n"
                     "    white-space: pre-wrap;\n"
                     "    font-family: monospace;\n"
                     "    margin: 0;\n"
                     "    width: 100%%;\n"
                     "  }\n"
                     "  table { border:0 }\n"
                     "  td.num {\n"
                     "    padding-top: 1px;\n"
                     "    padding-bottom: 1px;\n"
                     "    padding-left: 0.5em;\n"
                     "    padding-right: 0.5em;\n"
                     "    text-align: right;\n"
                     "    border-right: 1px solid #999999;\n"
                     "    background-color: #c6c6c6;\n"
                     "  }"
                     "  td.src { padding-left:0.25em; }\n"
                     "  a { color: black; text-decoration:none; }\n"
                     "</style>\n"
                     "</head>\n"
                     "<body id=\"vibedillo_vs\">\n<table cellspacing='0' cellpadding='0'>\n", url);

   while (bytes_read < data_size &&
          (token = a_Dpip_dsh_read_token2(sh, 1, &token_size))) {
      bytes_read += token_size;
      p = q = token;

      while (*p) {
         if (line > old_line) {
            snprintf(line_str, 128,
                     "<tr><td class='num' id='L%d'><a href='#L%d'>%d</a><td class='src'>",
                     line, line, line);
            a_Dpip_dsh_write_str(sh, 0, line_str);
            old_line = line;
         }
         if ((p = strpbrk(q, "\r\n<&"))) {
            if (*p == '\r' || *p == '\n') {
               a_Dpip_dsh_write(sh, 0, q, p - q + 1);
               if (*p == '\r' && p[1] == '\n')
                  p++;
               ++line;
            } else {
               a_Dpip_dsh_write(sh, 0, q, p - q);
               a_Dpip_dsh_write_str(sh, 0, (*p == '<') ? "&lt;" : "&amp;");
            }
         } else { 
            /* send all the rest */
            a_Dpip_dsh_write(sh, 1, q, token_size - (q - token));
            break;
         }
         q = ++p;
      }
      dFree(token);
   }

   a_Dpip_dsh_write_str(sh, 1, "</table></body></html>");
}

/* Return true for the _0001-style suffix used to distinguish POST views. */
static int proto_dev_post_tag(const char *tag)
{
   int i;

   if (tag[0] != '_' || strlen(tag) != 5)
      return 0;
   for (i = 1; i < 5; ++i) {
      if (tag[i] < '0' || tag[i] > '9')
         return 0;
   }
   return 1;
}

/* Accept view-source:httpsexample.com as view-source:https://example.com. */
static int proto_dev_compact_https(const char *url)
{
   const char *p;

   if (strncmp(url, "https", 5) != 0 || url[5] == ':' ||
       url[5] == '/' || url[5] == '.' || url[5] == '\0')
      return 0;
   for (p = url + 5; *p && *p != '/'; ++p) {
      if (*p == '.')
         return 1;
   }
   return 0;
}

static DilloUrl *proto_dev_target_url(const char *target)
{
   const DilloUrl *stored = a_Capi_get_vsource_url();
   DilloUrl *url;
   char *normalized = NULL;
   const char *url_str = target;

   /* A POST view-source URL carries a suffix; use the saved URL so its
    * POST data remains part of the cache lookup. */
   if (stored && (URL_FLAGS(stored) & URL_Post)) {
      const char *stored_str = URL_STR(stored);
      size_t len = strlen(stored_str);
      if (strncmp(target, stored_str, len) == 0 &&
          proto_dev_post_tag(target + len))
         return a_Url_dup(stored);
   }

   if (proto_dev_compact_https(target)) {
      normalized = dStrconcat("https://", target + 5, NULL);
      url_str = normalized;
   }
   url = a_Url_new(url_str, NULL);
   if (normalized)
      dFree(normalized);
   return url;
}

/* Format a cached source buffer as the same numbered HTML used by the DPI. */
static Dstr *proto_dev_format_source(const char *url, const char *data,
                                     int data_size)
{
   Dstr *html = dStr_sized_new(1024);
   int size = (data && data_size > 0) ? data_size : 0;
   const char *p = data ? data : "";
   const char *end = p + size;
   int line = 1, old_line = 0;

   dStr_append(html, DOCTYPE);
   dStr_sprintfa(html,
      "\n"
      "<html><head>\n"
      "<title>Source for %s</title>\n"
      "<style type=\"text/css\">\n"
      "  body {\n"
      "    white-space: pre-wrap;\n"
      "    font-family: monospace;\n"
      "    margin: 0;\n"
      "    width: 100%%;\n"
      "  }\n"
      "  table { border:0 }\n"
      "  td.num {\n"
      "    padding-top: 1px;\n"
      "    padding-bottom: 1px;\n"
      "    padding-left: 0.5em;\n"
      "    padding-right: 0.5em;\n"
      "    text-align: right;\n"
      "    border-right: 1px solid #999999;\n"
      "    background-color: #c6c6c6;\n"
      "  }"
      "  td.src { padding-left:0.25em; }\n"
      "  a { color: black; text-decoration:none; }\n"
      "</style>\n"
      "</head>\n"
      "<body id=\"vibedillo_vs\">\n<table cellspacing='0' cellpadding='0'>\n",
      url ? url : "");

   while (p < end) {
      const char *special = p;
      char line_str[128];

      if (line > old_line) {
         snprintf(line_str, 128,
                  "<tr><td class='num' id='L%d'><a href='#L%d'>%d</a><td class='src'>",
                  line, line, line);
         dStr_append(html, line_str);
         old_line = line;
      }

      while (special < end && *special != '\r' && *special != '\n' &&
             *special != '<' && *special != '&')
         ++special;

      if (special == end) {
         dStr_append_l(html, p, (int)(end - p));
         break;
      }

      if (*special == '\r' || *special == '\n') {
         const char *next = special + 1;
         dStr_append_l(html, p, (int)(next - p));
         if (*special == '\r' && next < end && *next == '\n')
            ++next;
         ++line;
         p = next;
      } else {
         dStr_append_l(html, p, (int)(special - p));
         dStr_append(html, (*special == '<') ? "&lt;" : "&amp;");
         p = special + 1;
      }
   }

   dStr_append(html, "</table></body></html>");
   return html;
}

static Dstr *proto_dev_error_page(void)
{
   return dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html><head><title>View source</title></head>\n"
      "<body><h1>Source not available</h1>\n"
      "<p>The requested page is not cached.</p>\n"
      "</body></html>\n");
}

int proto_dev_dispatcher(CacheEntry_t *entry, DilloWeb *web)
{
   const char *url_str = URL_STR(entry->Url);
   const char *target = NULL;
   DilloUrl *target_url = NULL;
   Dstr *html = NULL;
   char *buf = NULL;
   int buf_size = 0;

   (void)web;

   if (dStrnAsciiCasecmp(url_str, "view-source:", 12) == 0)
      target = url_str + 12;
   else if (dStrnAsciiCasecmp(url_str, "dpi:/vsource/:", 14) == 0)
      target = url_str + 14;

   if (target && *target) {
      target_url = proto_dev_target_url(target);
      if (target_url && a_Cache_get_buf(target_url, &buf, &buf_size)) {
         html = proto_dev_format_source(URL_STR(target_url), buf, buf_size);
         a_Cache_unref_buf(target_url);
      }
   }

   if (!html)
      html = proto_dev_error_page();

   a_Cache_entry_inject(entry->Url, html->str, html->len,
                        CA_GotHeader | CA_GotLength | CA_InternalUrl);
   a_Cache_set_content_type(entry->Url, "text/html", "h");
   dStr_free(html, 1);
   a_Url_free(target_url);
   return 0;
}

}
