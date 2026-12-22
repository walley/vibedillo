/*
 * File: proto_data.hh
 *
 * Copyright (C) 2026-2027 Michal Grezl <michal@grezl.eu>
 * Copyright (C) 2006-2007 Jorge Arellano Cid <jcid@dillo.org>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef __PROTO_DATA_HH__
#define __PROTO_DATA_HH__

#include <stddef.h>
#include "url.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Decode a data: URL. The caller owns mime_type and data and must dFree them. */
int proto_data_decode_url(const char *url, char **mime_type,
                          unsigned char **data, size_t *data_size);

/* Decode a data: URL and inject its contents into the cache. */
void proto_data_inject_url(DilloUrl *url);

#ifdef __cplusplus
}
#endif

#endif /* __PROTO_DATA_HH__ */
