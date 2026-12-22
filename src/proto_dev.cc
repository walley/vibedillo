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
#include "msg.h"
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

typedef struct {
   DilloUrl *url;
   DilloUrl *link;
   int cached;
} ProtoDevImageInfo;

static int proto_dev_space(char c)
{
   return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

static int proto_dev_tag_is(const char *html, size_t start, size_t len,
                            const char *name)
{
   return len == strlen(name) && dStrnAsciiCasecmp(html + start, name, len) == 0;
}

static size_t proto_dev_find_tag_end(const char *html, size_t start, size_t size)
{
   size_t i;
   char quote = 0;

   for (i = start; i < size; ++i) {
      if (quote) {
         if (html[i] == quote)
            quote = 0;
      } else if (html[i] == '"' || html[i] == '\'') {
         quote = html[i];
      } else if (html[i] == '>') {
         return i;
      }
   }
   return size;
}

static int proto_dev_entity_value(const char *s, size_t len, int *value)
{
   size_t i;
   unsigned int v = 0;
   int base = 10;

   if (len == 3 && memcmp(s, "amp", 3) == 0) { *value = '&'; return 1; }
   if (len == 2 && memcmp(s, "lt", 2) == 0) { *value = '<'; return 1; }
   if (len == 2 && memcmp(s, "gt", 2) == 0) { *value = '>'; return 1; }
   if (len == 4 && memcmp(s, "quot", 4) == 0) { *value = '"'; return 1; }
   if (len == 4 && memcmp(s, "apos", 4) == 0) { *value = '\''; return 1; }
   if (len < 2 || s[0] != '#')
      return 0;

   i = 1;
   if (i < len && (s[i] == 'x' || s[i] == 'X')) {
      base = 16;
      ++i;
   }
   if (i >= len)
      return 0;
   for (; i < len; ++i) {
      int digit;
      if (s[i] >= '0' && s[i] <= '9')
         digit = s[i] - '0';
      else if (base == 16 && s[i] >= 'a' && s[i] <= 'f')
         digit = s[i] - 'a' + 10;
      else if (base == 16 && s[i] >= 'A' && s[i] <= 'F')
         digit = s[i] - 'A' + 10;
      else
         return 0;
      if (v > 255U / (unsigned int)base)
         return 0;
      v = v * (unsigned int)base + (unsigned int)digit;
      if (v > 255)
         return 0;
   }
   if (v == 0 || (v < 32 && v != 9 && v != 10 && v != 13))
      return 0;
   *value = (int)v;
   return 1;
}

static char *proto_dev_decode_html(const char *s, size_t len)
{
   Dstr *out = dStr_sized_new((int)len + 1);
   size_t i = 0;
   char *result;

   while (i < len) {
      if (s[i] == '&') {
         size_t j = i + 1;
         while (j < len && j - i <= 16 && s[j] != ';' && s[j] != '&' &&
                !proto_dev_space(s[j]))
            ++j;
         if (j < len && s[j] == ';') {
            int value;
            if (proto_dev_entity_value(s + i + 1, j - i - 1, &value)) {
               dStr_append_c(out, value);
               i = j + 1;
               continue;
            }
         }
      }
      dStr_append_c(out, (unsigned char)s[i]);
      ++i;
   }
   result = dStrndup(out->str, out->len);
   dStr_free(out, 1);
   return result;
}

static char *proto_dev_attr_value(const char *html, size_t start, size_t end,
                                  const char *wanted)
{
   size_t p = start;
   size_t wanted_len = strlen(wanted);

   while (p < end) {
      size_t name_start, name_len, value_start, value_len;

      while (p < end && (proto_dev_space(html[p]) || html[p] == '/'))
         ++p;
      name_start = p;
      while (p < end && !proto_dev_space(html[p]) && html[p] != '=' &&
             html[p] != '/')
         ++p;
      name_len = p - name_start;
      while (p < end && proto_dev_space(html[p]))
         ++p;
      if (p >= end || html[p] != '=')
         continue;

      ++p;
      while (p < end && proto_dev_space(html[p]))
         ++p;
      if (p < end && (html[p] == '"' || html[p] == '\'')) {
         char quote = html[p++];
         value_start = p;
         while (p < end && html[p] != quote)
            ++p;
         value_len = p - value_start;
         if (p < end)
            ++p;
      } else {
         value_start = p;
         while (p < end && !proto_dev_space(html[p]))
            ++p;
         value_len = p - value_start;
      }

      if (name_len == wanted_len &&
          dStrnAsciiCasecmp(html + name_start, wanted, wanted_len) == 0)
         return proto_dev_decode_html(html + value_start, value_len);
   }
   return NULL;
}

static DilloUrl *proto_dev_resolve_url(const DilloUrl *base, const char *value)
{
   if (!value || !*value)
      return NULL;
   return a_Url_new(value, base ? URL_STR(base) : NULL);
}

static size_t proto_dev_find_raw_close(const char *html, size_t pos, size_t size,
                                       const char *tag)
{
   size_t len = strlen(tag);
   size_t j;

   for (j = pos; j + 2 + len < size; ++j) {
      if (html[j] == '<' && html[j + 1] == '/' &&
          dStrnAsciiCasecmp(html + j + 2, tag, len) == 0 &&
          (proto_dev_space(html[j + 2 + len]) || html[j + 2 + len] == '>'))
         return j;
   }
   return size;
}

static void proto_dev_free_image_list(Dlist *images)
{
   int i;

   for (i = 0; i < dList_length(images); ++i) {
      ProtoDevImageInfo *info = (ProtoDevImageInfo *)dList_nth_data(images, i);
      a_Url_free(info->url);
      a_Url_free(info->link);
      dFree(info);
   }
   dList_free(images);
}

static Dlist *proto_dev_collect_images(const char *html, int html_size,
                                       const DilloUrl *page_url)
{
   Dlist *images = dList_new(16);
   DilloUrl *base = a_Url_dup(page_url);
   DilloUrl *current_link = NULL;
   size_t size = html_size > 0 ? (size_t)html_size : 0;
   size_t pos = 0;

   while (pos < size) {
      const char *lt = (const char *)memchr(html + pos, '<', size - pos);
      size_t start, end, p, name_start, name_len, attrs_start, q;
      int closing = 0, self_closing = 0;

      if (!lt)
         break;
      start = (size_t)(lt - html);

      /* Ignore markup inside HTML comments. */
      if (start + 3 < size && html[start + 1] == '!' &&
          html[start + 2] == '-' && html[start + 3] == '-') {
         size_t j = start + 4;
         while (j + 2 < size &&
                !(html[j] == '-' && html[j + 1] == '-' && html[j + 2] == '>'))
            ++j;
         if (j + 2 >= size)
            break;
         pos = j + 3;
         continue;
      }

      end = proto_dev_find_tag_end(html, start + 1, size);
      if (end >= size)
         break;

      p = start + 1;
      while (p < end && proto_dev_space(html[p]))
         ++p;
      if (p < end && html[p] == '/') {
         closing = 1;
         ++p;
      }
      while (p < end && proto_dev_space(html[p]))
         ++p;
      name_start = p;
      while (p < end && (dIsalnum((unsigned char)html[p]) ||
                         html[p] == '-' || html[p] == ':'))
         ++p;
      name_len = p - name_start;
      attrs_start = p;

      q = end;
      while (q > attrs_start && proto_dev_space(html[q - 1]))
         --q;
      self_closing = q > attrs_start && html[q - 1] == '/';

      if (name_len) {
         if (closing && proto_dev_tag_is(html, name_start, name_len, "a")) {
            a_Url_free(current_link);
            current_link = NULL;
         } else if (!closing && !self_closing &&
                    proto_dev_tag_is(html, name_start, name_len, "a")) {
            char *href;
            a_Url_free(current_link);
            current_link = NULL;
            href = proto_dev_attr_value(html, attrs_start, end, "href");
            if (href) {
               current_link = proto_dev_resolve_url(base, href);
               dFree(href);
            }
         } else if (!closing &&
                    proto_dev_tag_is(html, name_start, name_len, "base")) {
            char *href = proto_dev_attr_value(html, attrs_start, end, "href");
            if (href) {
               DilloUrl *new_base = proto_dev_resolve_url(base, href);
               if (new_base) {
                  a_Url_free(base);
                  base = new_base;
               }
               dFree(href);
            }
         } else if (!closing &&
                    proto_dev_tag_is(html, name_start, name_len, "img")) {
            char *src = proto_dev_attr_value(html, attrs_start, end, "src");
            if (src) {
               DilloUrl *image_url = proto_dev_resolve_url(base, src);
               if (image_url) {
                  ProtoDevImageInfo *info = dNew0(ProtoDevImageInfo, 1);
                  info->url = image_url;
                  info->link = current_link ? a_Url_dup(current_link) : NULL;
                  dList_append(images, info);
               }
               dFree(src);
            }
         } else if (!closing && !self_closing &&
                    (proto_dev_tag_is(html, name_start, name_len, "script") ||
                     proto_dev_tag_is(html, name_start, name_len, "style"))) {
            const char *raw_tag = proto_dev_tag_is(html, name_start, name_len,
                                                   "script") ? "script" : "style";
            pos = proto_dev_find_raw_close(html, end + 1, size, raw_tag);
            continue;
         }
      }
      pos = end + 1;
   }

   a_Url_free(base);
   a_Url_free(current_link);
   return images;
}

static void proto_dev_append_escaped(Dstr *out, const char *text)
{
   const char *p = text ? text : "";

   for (; *p; ++p) {
      switch (*p) {
      case '&': dStr_append(out, "&amp;"); break;
      case '<': dStr_append(out, "&lt;"); break;
      case '>': dStr_append(out, "&gt;"); break;
      case '"': dStr_append(out, "&quot;"); break;
      default: dStr_append_c(out, (unsigned char)*p); break;
      }
   }
}

static void proto_dev_append_url(Dstr *out, const DilloUrl *url)
{
   if (!url) {
      dStr_append(out, "-");
      return;
   }
   dStr_append(out, "<a href=\"");
   proto_dev_append_escaped(out, URL_STR(url));
   dStr_append(out, "\">");
   proto_dev_append_escaped(out, URL_STR(url));
   dStr_append(out, "</a>");
}

static Dstr *proto_dev_page_info_html(const DilloUrl *page_url,
                                      const char *data, int data_size)
{
   Dlist *images = proto_dev_collect_images(data, data_size, page_url);
   Dstr *out = dStr_sized_new(4096);
   int i;

   _MSG("proto_dev: page-info '%s': %d image(s)\n",
        URL_STR(page_url), dList_length(images));

   dStr_append(out,
      "<!DOCTYPE HTML>\n"
      "<html><head><title>Page info</title>\n"
      "<style>\n"
      "  body { font-family: sans-serif; }\n"
      "  table { border-collapse: collapse; }\n"
      "  th, td { border: 1px solid #999999; padding: 0.4em; vertical-align: top; }\n"
      "  img.preview { max-width: 160px; max-height: 120px; }\n"
      "</style>\n"
      "</head><body>\n<h1>Page info</h1>\n<p>Page: ");
   proto_dev_append_url(out, page_url);
   dStr_append(out,
      "</p>\n<table><thead><tr><th>Preview</th><th>Image</th>"
      "<th>Containing link</th><th>Cache</th></tr></thead><tbody>\n");

   if (dList_length(images) == 0)
      dStr_append(out, "<tr><td colspan='4'>No images found.</td></tr>\n");

   for (i = 0; i < dList_length(images); ++i) {
      ProtoDevImageInfo *info = (ProtoDevImageInfo *)dList_nth_data(images, i);
      char *buf = NULL;
      int buf_size = 0;
      const char *type;

      info->cached = a_Cache_get_buf(info->url, &buf, &buf_size);
      if (info->cached) {
         type = a_Cache_get_content_type(info->url);
         if (!type || dStrnAsciiCasecmp(type, "image/", 6) != 0)
            info->cached = 0;
         a_Cache_unref_buf(info->url);
      }

      dStr_append(out, "<tr><td>");
      if (info->cached) {
         dStr_append(out, "<img class='preview' src=\"");
         proto_dev_append_escaped(out, URL_STR(info->url));
         dStr_append(out, "\" alt=\"Cached preview\">");
      } else {
         dStr_append(out, "Not cached");
      }
      dStr_append(out, "</td><td>");
      proto_dev_append_url(out, info->url);
      dStr_append(out, "</td><td>");
      proto_dev_append_url(out, info->link);
      dStr_append(out, "</td><td>");
      dStr_append(out, info->cached ? "Cached" : "Not cached");
      dStr_append(out, "</td></tr>\n");
   }

   dStr_append(out, "</tbody></table>\n</body></html>\n");
   proto_dev_free_image_list(images);
   return out;
}

static Dstr *proto_dev_page_info_error_page(void)
{
   return dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html><head><title>Page info</title></head>\n"
      "<body><h1>Page info not available</h1>\n"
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
   int page_info = 0;

   (void)web;

   if (dStrnAsciiCasecmp(url_str, "page-info:", 10) == 0) {
      page_info = 1;
      target = url_str + 10;
   } else if (dStrnAsciiCasecmp(url_str, "view-source:", 12) == 0) {
      target = url_str + 12;
   } else if (dStrnAsciiCasecmp(url_str, "dpi:/vsource/:", 14) == 0) {
      target = url_str + 14;
   }

   if (target && *target) {
      target_url = proto_dev_target_url(target);
      if (target_url && a_Cache_get_buf(target_url, &buf, &buf_size)) {
         if (page_info)
            html = proto_dev_page_info_html(target_url, buf, buf_size);
         else
            html = proto_dev_format_source(URL_STR(target_url), buf, buf_size);
         a_Cache_unref_buf(target_url);
      }
   }

   if (!html)
      html = page_info ? proto_dev_page_info_error_page() : proto_dev_error_page();

   a_Cache_entry_inject(entry->Url, html->str, html->len,
                        CA_GotHeader | CA_GotLength | CA_InternalUrl);
   a_Cache_set_content_type(entry->Url, "text/html", "h");
   dStr_free(html, 1);
   a_Url_free(target_url);
   return 0;
}

}
