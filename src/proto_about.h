/*
 * File: proto_about.h
 *
 * Copyright (C) 2024-2025 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef __PROTO_ABOUT_H__
#define __PROTO_ABOUT_H__

#include "cache.h"
#include "web.hh"

#ifdef __cplusplus
extern "C" {
#endif

/* about: content generators defined in proto_about.cc */
Dstr *About_splash(void);
Dstr *About_about(void);
Dstr *About_dillo(void);
Dstr *About_forbidden(void);
Dstr *About_cookies(void);
Dstr *About_config(void);   /* reads settings via the Settings class */
Dstr *About_settings_page(void);            /* Networking section */
Dstr *About_settings_page_home(void);       /* "Home & Startup" section */
Dstr *About_settings_page_theme(void);      /* Theme section */
Dstr *About_settings_apply(const DilloUrl *url);

/* about: cache/dicache stats still defined in cache.c */
Dstr *Cache_stats(void);
Dstr *a_Dicache_stats(void);

/**
 * \brief Dispatch about: URLs to their handlers
 *
 * Routes about:* URLs to the appropriate content generator and injects
 * the result into the cache entry as text/html.
 *
 * \param entry Cache entry to populate
 * \param web DilloWeb context
 * \return 0 on success
 */
int proto_about_dispatcher(CacheEntry_t *entry, DilloWeb *web);

#ifdef __cplusplus
}
#endif

#endif /* __PROTO_ABOUT_H__ */
