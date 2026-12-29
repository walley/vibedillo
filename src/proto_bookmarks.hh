/*
 * File: proto_bookmarks.hh
 *
 * Bookmarks protocol handler (bookmarks: URLs served in-process).
 *
 * Copyright 2002-2007 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright 2024 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef __PROTO_BOOKMARKS_HH__
#define __PROTO_BOOKMARKS_HH__

#include "cache.h"
#include "bw.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Generate and inject HTML for bookmarks: internal URLs. */
int proto_bookmarks_dispatcher(CacheEntry_t *entry, DilloWeb *web);

/* Create the bookmarks file on start if missing; load the store. */
void proto_bookmarks_init(void);

/* Save and free the store at exit. */
void proto_bookmarks_free(void);

/* Add a bookmark for url (title from history, else the URL string). */
void a_Bookmarks_add(BrowserWindow *bw, const DilloUrl *url);

#ifdef __cplusplus
}
#endif

#endif /* __PROTO_BOOKMARKS_HH__ */
