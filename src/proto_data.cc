/*
 * File: proto_data.cc
 *
 * Copyright (C) 2026-2027 Michal Grezl <michal@grezl.eu>
 * Copyright (C) 2006-2007 Jorge Arellano Cid <jcid@dillo.org>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include <string.h>

#include "cache.h"
#include "msg.h"
#include "proto_data.hh"

static int proto_data_hex_value(unsigned char c)
{
   if (c >= '0' && c <= '9')
      return c - '0';
   if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
   if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
   return -1;
}

static unsigned char *proto_data_percent_decode(const char *s, size_t len,
                                                 size_t *out_len)
{
   unsigned char *out = dNew(unsigned char, len + 1);
   size_t i = 0, o = 0;

   while (i < len) {
      if (s[i] == '%' && i + 2 < len) {
         int hi = proto_data_hex_value((unsigned char)s[i + 1]);
         int lo = proto_data_hex_value((unsigned char)s[i + 2]);
         if (hi >= 0 && lo >= 0) {
            out[o++] = (unsigned char)((hi << 4) | lo);
            i += 3;
            continue;
         }
      }
      out[o++] = (unsigned char)s[i++];
   }
   out[o] = 0;
   *out_len = o;
   return out;
}

static int proto_data_b64_value(unsigned char c)
{
   if (c >= 'A' && c <= 'Z')
      return c - 'A';
   if (c >= 'a' && c <= 'z')
      return c - 'a' + 26;
   if (c >= '0' && c <= '9')
      return c - '0' + 52;
   if (c == '+')
      return 62;
   if (c == '/')
      return 63;
   return -1;
}

static unsigned char *proto_data_base64_decode(const char *s, size_t len,
                                                size_t *out_len)
{
   unsigned char *out = dNew(unsigned char, len + 1);
   size_t i, o = 0;
   unsigned int acc = 0;
   int nbits = 0;

   for (i = 0; i < len; ++i) {
      int v;
      if (s[i] == '=')
         break;
      v = proto_data_b64_value((unsigned char)s[i]);
      if (v < 0)
         continue;
      acc = (acc << 6) | (unsigned int)v;
      nbits += 6;
      if (nbits >= 8) {
         nbits -= 8;
         out[o++] = (unsigned char)((acc >> nbits) & 0xff);
         if (nbits == 0)
            acc = 0;
         else
            acc &= (1U << nbits) - 1;
      }
   }
   out[o] = 0;
   *out_len = o;
   return out;
}

int proto_data_decode_url(const char *url, char **mime_type,
                          unsigned char **data, size_t *data_size)
{
   const char *p, *comma, *meta_end, *payload;
   char *meta, *mime;
   unsigned char *raw, *decoded;
   size_t meta_len, raw_len = 0, decoded_len = 0;
   int base64 = 0;

   if (!url || !mime_type || !data || !data_size)
      return 0;
   *mime_type = NULL;
   *data = NULL;
   *data_size = 0;

   if (dStrnAsciiCasecmp(url, "data:", 5) != 0)
      return 0;
   p = url + 5;
   comma = strchr(p, ',');
   if (!comma)
      return 0;

   meta_end = comma;
   if ((size_t)(comma - p) >= 7 &&
       dStrnAsciiCasecmp(comma - 7, ";base64", 7) == 0) {
      base64 = 1;
      meta_end = comma - 7;
   }

   meta_len = (size_t)(meta_end - p);
   meta = dStrndup(p, meta_len);
   if (meta_len == 0)
      mime = dStrdup("text/plain;charset=US-ASCII");
   else if (meta[0] == ';')
      mime = dStrconcat("text/plain", meta, NULL);
   else if (dStrnAsciiCasecmp(meta, "charset", 7) == 0)
      mime = dStrconcat("text/plain;", meta, NULL);
   else
      mime = dStrdup(meta);
   dFree(meta);

   payload = comma + 1;
   raw = proto_data_percent_decode(payload, strlen(payload), &raw_len);
   if (base64) {
      decoded = proto_data_base64_decode((const char *)raw, raw_len,
                                         &decoded_len);
      dFree(raw);
   } else {
      decoded = raw;
      decoded_len = raw_len;
   }

   *mime_type = mime;
   *data = decoded;
   *data_size = decoded_len;
   return 1;
}

void proto_data_inject_url(DilloUrl *url)
{
   static const char error_page[] =
      "<!DOCTYPE HTML>\n"
      "<html><head><title>Data URL error</title></head>\n"
      "<body><h1>Can't parse data URL</h1></body></html>\n";
   char *mime = NULL;
   unsigned char *data = NULL;
   size_t data_size = 0;

   if (!url)
      return;

   if (proto_data_decode_url(URL_STR(url), &mime, &data, &data_size)) {
      _MSG("proto_data: decoded %zu byte(s), MIME '%s'\n", data_size, mime);
      a_Cache_entry_inject(url, (const char *)data, data_size,
                           CA_GotHeader | CA_GotLength | CA_InternalUrl);
      a_Cache_set_content_type(url, mime, "h");
   } else {
      _MSG_WARN("proto_data: invalid data URL '%s'\n", URL_STR(url));
      a_Cache_entry_inject(url, error_page, strlen(error_page),
                           CA_GotHeader | CA_GotLength | CA_InternalUrl);
      a_Cache_set_content_type(url, "text/html", "h");
   }

   dFree(mime);
   dFree(data);
}
