#ifndef __SVG_H__
#define __SVG_H__

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#include "url.h"
#include "image.hh"


void *a_Svg_new(DilloImage *Image, DilloUrl *url, int version);
void a_Svg_callback(int Op, CacheClient_t *Client);

/*
 * Rasterize an inline SVG string to an Imgbuf.
 * Returns NULL on failure. Caller must unref the returned buffer.
 * width/height are set to the rasterized dimensions.
 * fg_color is the CSS 'color' of the embedding context (0xRRGGBB),
 * used to resolve fill="currentColor" etc.
 */
void *a_Svg_rasterize_inline(void *layout, const char *svg_data, int len,
                             int *out_width, int *out_height,
                             int32_t fg_color);

#ifdef __cplusplus
}
#endif /* __cplusplus */
#endif /* !__SVG_H__ */
