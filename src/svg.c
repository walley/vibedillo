/*
 * File: svg.c
 *
 * Copyright (C) 2024 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include <config.h>

#ifdef ENABLE_SVG

#include <stdlib.h> /* For abort() */
#include <string.h>
#include <strings.h>

#include "msg.h"
#include "image.hh"
#include "cache.h"
#include "dicache.h"
#include "imgbuf.hh"

#define NANOSVG_ALL_COLOR_KEYWORDS
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

typedef struct {
   DilloImage *Image;           /* Image meta data */
   DilloUrl *url;               /* Primary Key for the dicache */
   int version;                 /* Secondary Key for the dicache */
   int bgcolor;                 /* Parent widget background color */
   int fgcolor;                 /* Parent widget foreground color */
} DilloSvg;

/*
 * Free up the resources for this image.
 */
static void Svg_free(DilloSvg *svg)
{
   _MSG("Svg_free: svg=%p\n", (void *) svg);

   dFree(svg);
}

/*
 * Finish the decoding process (and free the memory)
 */
static void Svg_close(DilloSvg *svg, CacheClient_t *Client)
{
   _MSG("Svg_close\n");
   /* Let dicache know decoding is over */
   a_Dicache_close(svg->url, svg->version, Client);
   Svg_free(svg);
}

/*
 * Receive and process new chunks of SVG image data
 */
static void Svg_write(DilloSvg *svg, void *Buf, uint_t BufSize)
{
   static NSVGrasterizer *rasterizer = NULL;

   if (!rasterizer)
      rasterizer = nsvgCreateRasterizer();

   if (Buf == NULL || BufSize <= 0)
      return;

   /* SVG image not finished yet */
   if (strstr(Buf, "</svg>") == NULL)
      return;

   /* Use foreground as the current color, but transform to
    * nanosvg color format (BGR). */
   unsigned fg_r = (svg->fgcolor >> 16) & 0xff;
   unsigned fg_g = (svg->fgcolor >>  8) & 0xff;
   unsigned fg_b = (svg->fgcolor >>  0) & 0xff;
   unsigned curcolor = NSVG_RGB(fg_r, fg_g, fg_b);

   /* NULL-terminate Buf */
   char *str = dStrndup(Buf, BufSize);
   NSVGimage *nimg = nsvgParse(str, "px", svg->Image->dpi, curcolor);
   dFree(str);

   if (nimg == NULL) {
      MSG_ERR("Svg_write: cannot parse SVG image\n");
      return;
   }

   /* The height and width values can be nonintegral */
   unsigned width = nimg->width;
   unsigned height = nimg->height;

   if (width == 0 || height == 0 || width > IMAGE_MAX_AREA / height) {
      MSG_WARN("Svg_write: suspicious image size request %u x %u\n", width, height);
      nsvgDelete(nimg);
      return;
   }

   DilloImgType type = DILLO_IMG_TYPE_RGB;
   unsigned stride = width * 4;

   a_Dicache_set_parms(svg->url, svg->version, svg->Image,
         width, height, type, 1 / 2.2);

   unsigned char *dest = dNew(unsigned char, height * stride);

   nsvgRasterizeXY(rasterizer, nimg, 0, 0, 1, 1, dest, width, height, stride);

   unsigned bg_blue  = (svg->bgcolor) & 0xFF;
   unsigned bg_green = (svg->bgcolor >> 8) & 0xFF;
   unsigned bg_red   = (svg->bgcolor >> 16) & 0xFF;

   unsigned char *line = dNew(unsigned char, width * 3);
   for (unsigned i = 0; i < height; i++) {
      for (unsigned j = 0; j < width; j++) {
         unsigned r = dest[i * stride + 4 * j];
         unsigned g = dest[i * stride + 4 * j + 1];
         unsigned b = dest[i * stride + 4 * j + 2];
         unsigned alpha = dest[i * stride + 4 * j + 3];

         line[3 * j + 0] = (r * alpha + (bg_red   * (0xFF - alpha))) / 0xFF;
         line[3 * j + 1] = (g * alpha + (bg_green * (0xFF - alpha))) / 0xFF;
         line[3 * j + 2] = (b * alpha + (bg_blue  * (0xFF - alpha))) / 0xFF;
      }
      a_Dicache_write(svg->url, svg->version, line, i);
   }
   dFree(dest);
   dFree(line);
   nsvgDelete(nimg);
}

void a_Svg_callback(int Op, void *data)
{
   if (Op == CA_Send) {
      CacheClient_t *Client = data;
      Svg_write(Client->CbData, Client->Buf, Client->BufSize);
   } else if (Op == CA_Close) {
      CacheClient_t *Client = data;
      Svg_close(Client->CbData, Client);
   } else if (Op == CA_Abort) {
      Svg_free(data);
   }
}

/*
 * Create the image state data that must be kept between calls
 */
void *a_Svg_new(DilloImage *Image, DilloUrl *url, int version)
{
   DilloSvg *svg = dNew0(DilloSvg, 1);
   _MSG("a_Svg_new: svg=%p\n", (void *) svg);

   svg->Image = Image;
   svg->url = url;
   svg->version = version;
   svg->bgcolor = Image->bg_color;
   svg->fgcolor = Image->fg_color;

   return svg;
}

/*
 * Rasterize an inline SVG string to an Imgbuf (RGB type).
 * Used for <svg> elements embedded in HTML.
 * fg_color (0xRRGGBB) is the CSS 'color' of the embedding context and
 * resolves fill="currentColor" / stroke="currentColor".
 */
void *a_Svg_rasterize_inline(void *layout, const char *svg_data, int len,
                             int *out_width, int *out_height,
                             int32_t fg_color)
{
   static NSVGrasterizer *rasterizer = NULL;
   NSVGimage *nimg;
   char *str;
   unsigned width, height, stride;
   unsigned char *dest;
   void *imgbuf;
   int i;
   float rasterScale = 1.0f;

   if (!layout || !svg_data || len <= 0)
      return NULL;

   if (!rasterizer)
      rasterizer = nsvgCreateRasterizer();
   if (!rasterizer)
      return NULL;

   str = dStrndup(svg_data, len);
   /* Use the context foreground as the current color, transformed to
    * nanosvg color format (same as Svg_write() does for <img>). */
   unsigned fg_r = (fg_color >> 16) & 0xff;
   unsigned fg_g = (fg_color >>  8) & 0xff;
   unsigned fg_b = (fg_color >>  0) & 0xff;
   unsigned curcolor = NSVG_RGB(fg_r, fg_g, fg_b);
   nimg = nsvgParse(str, "px", 96, curcolor);
   dFree(str);

   if (!nimg) {
      MSG_ERR("a_Svg_rasterize_inline: cannot parse SVG\n");
      return NULL;
   }

   width = (unsigned)nimg->width;
   height = (unsigned)nimg->height;

   /* nanosvg sets width/height from viewBox if not explicit; default if still 0 */
   if (width == 0) width = 100;
   if (height == 0) height = 100;

   /* If the <svg> tag has no explicit width/height attributes, nanosvg
    * falls back to the raw viewBox size, which can be huge (e.g. a sprite
    * with viewBox="0 260 1792 1260" rasterizes to 1792x1260). Per CSS, a
    * replaced element without intrinsic size defaults to 300x150, so
    * scale the viewBox down to fit that, preserving the aspect ratio. */
   {
      const char *tagEnd = strchr(svg_data, '>');
      int hasW = 0, hasH = 0;
      if (tagEnd) {
         const char *q = svg_data;
         while (q < tagEnd) {
            if ((tagEnd - q >= 5 && strncasecmp(q, "width", 5) == 0) ||
                (tagEnd - q >= 6 && strncasecmp(q, "height", 6) == 0)) {
               const char *e = q + (strncasecmp(q, "width", 5) == 0 ? 5 : 6);
               while (e < tagEnd && (*e == ' ' || *e == '\t')) e++;
               if (e < tagEnd && *e == '=') {
                  if (strncasecmp(q, "width", 5) == 0) hasW = 1;
                  else hasH = 1;
               }
               q = e;
            } else {
               q++;
            }
         }
      }
      if (!hasW && width > 300)
         rasterScale = 300.0f / (float)width;
      if (!hasH && (float)height * rasterScale > 150.0f) {
         float s2 = 150.0f / (float)height;
         if (s2 < rasterScale) rasterScale = s2;
      }
      if (rasterScale < 1.0f) {
         width = (unsigned)(nimg->width * rasterScale + 0.5f);
         height = (unsigned)(nimg->height * rasterScale + 0.5f);
         if (width == 0) width = 1;
         if (height == 0) height = 1;
      }
   }

   if (width > IMAGE_MAX_AREA / height) {
      MSG_WARN("a_Svg_rasterize_inline: suspicious size %u x %u\n",
               width, height);
      nsvgDelete(nimg);
      return NULL;
   }

   stride = width * 4;
   dest = dNew(unsigned char, height * stride);
   nsvgRasterizeXY(rasterizer, nimg, 0, 0, rasterScale, rasterScale,
                   dest, width, height, stride);
   nsvgDelete(nimg);

   /* Preserve transparency. Inline SVG icons are frequently transparent;
    * compositing them onto white here creates opaque rectangles over the
    * page (especially before their final CSS size is known). */
   imgbuf = a_Imgbuf_new(layout, DILLO_IMG_TYPE_RGBA, width, height, 1/2.2);
   for (i = 0; i < (int)height; i++)
      a_Imgbuf_update(imgbuf, dest + i * stride, DILLO_IMG_TYPE_RGBA,
                      NULL, width, height, i);
   dFree(dest);

   if (out_width) *out_width = width;
   if (out_height) *out_height = height;
   return imgbuf;
}

#else /* ENABLE_SVG */

void *a_Svg_new() { return 0; }
void a_Svg_callback() { return; }
void *a_Svg_rasterize_inline(void *layout, const char *svg_data, int len,
                             int *out_width, int *out_height,
                             int32_t fg_color)
{ return NULL; }

#endif /* ENABLE_SVG */
