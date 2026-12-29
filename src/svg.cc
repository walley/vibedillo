/*
 * File: svg.cc
 *
 * SVG rendering via lunasvg (https://github.com/sammycage/lunasvg,
 * MIT license, vendored in lunasvg/ together with its plutovg
 * dependency). Replaces the previous nanosvg-based renderer, which
 * could not handle <image>, <use>, <pattern>, <mask>, <clipPath> or
 * <text> elements -- e.g. the linuxfoundation.org hero photo, which
 * is embedded as <image> referenced through <pattern> and <use>.
 *
 * Copyright (C) 2024 Rodrigo Arias Mallo <rodarima@gmail.com>
 * Copyright (C) 2026-2027 Michal Grezl (michal@grezl.eu)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include <config.h>

#ifdef ENABLE_SVG

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <string>

#include "msg.h"
#include "image.hh"
#include "cache.h"
#include "dicache.h"
#include "imgbuf.hh"
#include "dsvg.h"

#include <lunasvg.h>

/* ------------------------------------------------------------------------- *
 * SVG text preprocessing
 *
 * Vibedillo's HTML parser lowercases tag and attribute names, but SVG as
 * XML is case-sensitive and lunasvg expects the canonical camelCase
 * names (a lowercased "viewbox" or "patterncontentunits" would be
 * ignored). Apply the WHATWG SVG tag/attribute name adjustments before
 * parsing. lunasvg also has no "currentColor" keyword, so resolve it
 * against the embedding context color here (this keeps the HtmlSvgImage
 * hover re-tint feature working).
 * ------------------------------------------------------------------------- */

static void replace_all(std::string &s, const std::string &from,
                        const std::string &to)
{
   std::string::size_type pos = 0;
   while ((pos = s.find(from, pos)) != std::string::npos) {
      s.replace(pos, from.length(), to);
      pos += to.length();
   }
}

static void fixup_tag(std::string &s, const char *lower, const char *canon)
{
   replace_all(s, std::string("<") + lower, std::string("<") + canon);
   replace_all(s, std::string("</") + lower, std::string("</") + canon);
}

static void fixup_attr(std::string &s, const char *lower, const char *canon)
{
   replace_all(s, std::string(lower) + "=", std::string(canon) + "=");
}

static const char *svg_tag_names[][2] = {
   { "altglyph", "altGlyph" },
   { "altglyphdef", "altGlyphDef" },
   { "altglyphitem", "altGlyphItem" },
   { "animatecolor", "animateColor" },
   { "animatemotion", "animateMotion" },
   { "animatetransform", "animateTransform" },
   { "clippath", "clipPath" },
   { "feblend", "feBlend" },
   { "fecolormatrix", "feColorMatrix" },
   { "fecomponenttransfer", "feComponentTransfer" },
   { "fecomposite", "feComposite" },
   { "feconvolvematrix", "feConvolveMatrix" },
   { "fediffuselighting", "feDiffuseLighting" },
   { "fedisplacementmap", "feDisplacementMap" },
   { "fedistantlight", "feDistantLight" },
   { "fedropshadow", "feDropShadow" },
   { "feflood", "feFlood" },
   { "fefunca", "feFuncA" },
   { "fefuncb", "feFuncB" },
   { "fefuncg", "feFuncG" },
   { "fefuncr", "feFuncR" },
   { "fegaussianblur", "feGaussianBlur" },
   { "feimage", "feImage" },
   { "femerge", "feMerge" },
   { "femergenode", "feMergeNode" },
   { "femorphology", "feMorphology" },
   { "feoffset", "feOffset" },
   { "fepointlight", "fePointLight" },
   { "fespecularlighting", "feSpecularLighting" },
   { "fespotlight", "feSpotLight" },
   { "fetile", "feTile" },
   { "feturbulence", "feTurbulence" },
   { "foreignobject", "foreignObject" },
   { "glyphref", "glyphRef" },
   { "lineargradient", "linearGradient" },
   { "radialgradient", "radialGradient" },
   { "textpath", "textPath" },
   { NULL, NULL }
};

static const char *svg_attr_names[][2] = {
   { "attributename", "attributeName" },
   { "attributetype", "attributeType" },
   { "basefrequency", "baseFrequency" },
   { "baseprofile", "baseProfile" },
   { "calcmode", "calcMode" },
   { "clippathunits", "clipPathUnits" },
   { "diffuseconstant", "diffuseConstant" },
   { "edgemode", "edgeMode" },
   { "filterunits", "filterUnits" },
   { "glyphref", "glyphRef" },
   { "gradienttransform", "gradientTransform" },
   { "gradientunits", "gradientUnits" },
   { "kernelmatrix", "kernelMatrix" },
   { "kernelunitlength", "kernelUnitLength" },
   { "keypoints", "keyPoints" },
   { "keysplines", "keySplines" },
   { "keytimes", "keyTimes" },
   { "lengthadjust", "lengthAdjust" },
   { "limitingconeangle", "limitingConeAngle" },
   { "markerheight", "markerHeight" },
   { "markerunits", "markerUnits" },
   { "markerwidth", "markerWidth" },
   { "maskcontentunits", "maskContentUnits" },
   { "maskunits", "maskUnits" },
   { "numoctaves", "numOctaves" },
   { "pathlength", "pathLength" },
   { "patterncontentunits", "patternContentUnits" },
   { "patterntransform", "patternTransform" },
   { "patternunits", "patternUnits" },
   { "pointsatx", "pointsAtX" },
   { "pointsaty", "pointsAtY" },
   { "pointsatz", "pointsAtZ" },
   { "preservealpha", "preserveAlpha" },
   { "preserveaspectratio", "preserveAspectRatio" },
   { "primitiveunits", "primitiveUnits" },
   { "refx", "refX" },
   { "refy", "refY" },
   { "repeatcount", "repeatCount" },
   { "repeatdur", "repeatDur" },
   { "requiredextensions", "requiredExtensions" },
   { "requiredfeatures", "requiredFeatures" },
   { "specularconstant", "specularConstant" },
   { "specularexponent", "specularExponent" },
   { "spreadmethod", "spreadMethod" },
   { "startoffset", "startOffset" },
   { "stddeviation", "stdDeviation" },
   { "stitchtiles", "stitchTiles" },
   { "surfacescale", "surfaceScale" },
   { "systemlanguage", "systemLanguage" },
   { "tablevalues", "tableValues" },
   { "targetx", "targetX" },
   { "targety", "targetY" },
   { "textlength", "textLength" },
   { "viewbox", "viewBox" },
   { "viewtarget", "viewTarget" },
   { "xchannelselector", "xChannelSelector" },
   { "ychannelselector", "yChannelSelector" },
   { "zoomandpan", "zoomAndPan" },
   { NULL, NULL }
};

static std::string svg_preprocess(const char *data, int len, uint32_t fg_color)
{
   std::string s(data, len);
   int i;

   for (i = 0; svg_tag_names[i][0]; i++)
      fixup_tag(s, svg_tag_names[i][0], svg_tag_names[i][1]);
   for (i = 0; svg_attr_names[i][0]; i++)
      fixup_attr(s, svg_attr_names[i][0], svg_attr_names[i][1]);

   if (s.find("currentColor") != std::string::npos) {
      char hex[8];
      snprintf(hex, sizeof(hex), "#%06x", fg_color & 0xffffff);
      replace_all(s, "currentColor", hex);
   }
   return s;
}

/* ------------------------------------------------------------------------- *
 * SVG as an image document (<img src="file.svg">), decoded into dicache
 * ------------------------------------------------------------------------- */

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
   if (Buf == NULL || BufSize <= 0)
      return;

   /* The cache hands over the whole buffer received so far on every
    * CA_Send, so wait until the document is complete and parse it. */
   if (!strstr ((const char *)Buf, "</svg>"))
      return;

   std::string text = svg_preprocess ((const char *)Buf, BufSize,
                                      svg->fgcolor);
   auto doc = lunasvg::Document::loadFromData(text);
   if (!doc) {
      MSG_ERR("Svg_write: cannot parse SVG image\n");
      return;
   }

   /* The width and height values can be nonintegral */
   unsigned width = (unsigned)(doc->width() + 0.5f);
   unsigned height = (unsigned)(doc->height() + 0.5f);

   if (width == 0 || height == 0 || width > IMAGE_MAX_AREA / height) {
      MSG_WARN("Svg_write: suspicious image size request %u x %u\n",
               width, height);
      return;
   }

   auto bitmap = doc->renderToBitmap(width, height, 0);
   if (bitmap.isNull()) {
      MSG_WARN("Svg_write: rasterization failed\n");
      return;
   }
   /* lunasvg renders ARGB32 premultiplied; convert to plain RGBA byte
    * order (straight alpha), which is what the compositing below and
    * the RGBA imgbuf path expect. */
   bitmap.convertToRGBA();

   a_Dicache_set_parms(svg->url, svg->version, svg->Image,
                       width, height, DILLO_IMG_TYPE_RGB, 1 / 2.2);

   const uint8_t *data = bitmap.data();
   int stride = bitmap.stride();

   /* Composite onto the parent background color (straight alpha). */
   unsigned bg_blue  = (svg->bgcolor) & 0xFF;
   unsigned bg_green = (svg->bgcolor >> 8) & 0xFF;
   unsigned bg_red   = (svg->bgcolor >> 16) & 0xFF;

   unsigned char *line = dNew(unsigned char, width * 3);
   for (unsigned i = 0; i < height; i++) {
      const uint8_t *row = data + i * stride;
      for (unsigned j = 0; j < width; j++) {
         unsigned r = row[4 * j];
         unsigned g = row[4 * j + 1];
         unsigned b = row[4 * j + 2];
         unsigned alpha = row[4 * j + 3];

         line[3 * j + 0] = (r * alpha + (bg_red   * (0xFF - alpha))) / 0xFF;
         line[3 * j + 1] = (g * alpha + (bg_green * (0xFF - alpha))) / 0xFF;
         line[3 * j + 2] = (b * alpha + (bg_blue  * (0xFF - alpha))) / 0xFF;
      }
      a_Dicache_write(svg->url, svg->version, line, i);
   }
   dFree(line);
}

void a_Svg_callback(int Op, CacheClient_t *Client)
{
   if (Op == CA_Send) {
      Svg_write((DilloSvg *)Client->CbData, Client->Buf, Client->BufSize);
   } else if (Op == CA_Close) {
      Svg_close((DilloSvg *)Client->CbData, Client);
   } else if (Op == CA_Abort) {
      /* Not currently invoked by the cache (see the TODO in
       * cache.c); the old code treated the pointer as the decoder
       * data here. */
      Svg_free((DilloSvg *)Client);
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

/* ------------------------------------------------------------------------- *
 * Inline SVG (<svg> embedded in HTML), rasterized to an Imgbuf
 * ------------------------------------------------------------------------- */

/*
 * Preprocess SVG text for lunasvg: fix tag/attribute names lowercased by
 * the HTML parser and resolve currentColor against fg_color.
 * Returns a newly allocated string (free with dFree).
 */
char *a_Svg_preprocess_text(const char *data, int len, uint32_t fg_color)
{
   std::string s = svg_preprocess(data, len, fg_color);
   return dStrndup(s.c_str(), s.size());
}

/*
 * Render already-preprocessed SVG text to an Imgbuf (RGBA).
 * Used for <svg> elements embedded in HTML.
 * Returns NULL on failure. Caller must unref the returned buffer.
 * width/height are set to the rasterized dimensions.
 */
void *a_Svg_render_text(const char *text, void *layout,
                        int *out_width, int *out_height)
{
   void *imgbuf;
   int i;
   float rasterScale = 1.0f;

   if (!layout || !text)
      return NULL;

   auto doc = lunasvg::Document::loadFromData(text);
   if (!doc) {
      MSG_ERR("a_Svg_render_text: cannot parse SVG\n");
      return NULL;
   }

   unsigned width = (unsigned)(doc->width() + 0.5f);
   unsigned height = (unsigned)(doc->height() + 0.5f);

   /* nanosvg set width/height from viewBox if not explicit; default if
    * still 0 */
   if (width == 0) width = 100;
   if (height == 0) height = 100;

   /* If the <svg> tag has no explicit width/height attributes, lunasvg
    * falls back to the raw viewBox size, which can be huge (e.g. a
    * sprite with viewBox="0 260 1792 1260" rasterizes to 1792x1260).
    * Per CSS, a replaced element without intrinsic size defaults to
    * 300x150, so scale the viewBox down to fit that, preserving the
    * aspect ratio. */
   {
      const char *tagEnd = strchr(text, '>');
      int hasW = 0, hasH = 0;
      if (tagEnd) {
         const char *q = text;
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
         width = (unsigned)(width * rasterScale + 0.5f);
         height = (unsigned)(height * rasterScale + 0.5f);
         if (width == 0) width = 1;
         if (height == 0) height = 1;
      }
   }

   if (width > IMAGE_MAX_AREA / height) {
      MSG_WARN("a_Svg_render_text: suspicious size %u x %u\n",
               width, height);
      return NULL;
   }

   /* renderToBitmap() scales the content to exactly width x height,
    * which matches the old nsvgRasterizeXY(..., rasterScale) behavior
    * because width/height above already include rasterScale. */
   auto bitmap = doc->renderToBitmap(width, height, 0);
   if (bitmap.isNull()) {
      MSG_WARN("a_Svg_render_text: rasterization failed\n");
      return NULL;
   }
   bitmap.convertToRGBA();

   /* Preserve transparency. Inline SVG icons are frequently transparent;
    * compositing them onto white here creates opaque rectangles over the
    * page (especially before their final CSS size is known). */
   imgbuf = a_Imgbuf_new(layout, DILLO_IMG_TYPE_RGBA, width, height, 1 / 2.2);
   {
      const uint8_t *data = bitmap.data();
      int stride = bitmap.stride();
      for (i = 0; i < (int)height; i++)
         a_Imgbuf_update(imgbuf, data + i * stride, DILLO_IMG_TYPE_RGBA,
                         NULL, width, height, i);
   }

   if (out_width) *out_width = width;
   if (out_height) *out_height = height;
   return imgbuf;
}

/*
 * Rasterize an inline SVG string to an Imgbuf (RGBA).
 * Used for <svg> elements embedded in HTML.
 * fg_color (0xRRGGBB) is the CSS 'color' of the embedding context and
 * resolves fill="currentColor" / stroke="currentColor".
 * Returns NULL on failure. Caller must unref the returned buffer.
 */
void *a_Svg_rasterize_inline(void *layout, const char *svg_data, int len,
                             int *out_width, int *out_height,
                             int32_t fg_color)
{
   void *imgbuf;
   char *text;

   if (!layout || !svg_data || len <= 0)
      return NULL;

   text = a_Svg_preprocess_text(svg_data, len, fg_color);
   imgbuf = a_Svg_render_text(text, layout, out_width, out_height);
   dFree(text);
   return imgbuf;
}

#else /* ENABLE_SVG */

void *a_Svg_new(DilloImage *Image, DilloUrl *url, int version) { return 0; }
void a_Svg_callback(int Op, CacheClient_t *Client) { return; }
char *a_Svg_preprocess_text(const char *data, int len, uint32_t fg_color)
{ return NULL; }
void *a_Svg_render_text(const char *text, void *layout,
                        int *out_width, int *out_height)
{ return NULL; }
void *a_Svg_rasterize_inline(void *layout, const char *svg_data, int len,
                             int *out_width, int *out_height,
                             int32_t fg_color)
{ return NULL; }

#endif /* ENABLE_SVG */
