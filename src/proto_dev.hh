/*
 * File: proto_dev.hh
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

#ifndef __PROTO_DEV_HH__
#define __PROTO_DEV_HH__

#include "cache.h"
#include "../dpip/dpip.h"

#ifdef __cplusplus
extern "C" {
#endif

void send_html_text(Dsh *sh, const char *url, int data_size);

/* Generate and inject the HTML source view for a view-source: URL. */
int proto_dev_dispatcher(CacheEntry_t *entry, DilloWeb *web);

#ifdef __cplusplus
}
#endif

#endif /* __PROTO_DEV_HH__ */
