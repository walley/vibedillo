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

#include "proto_cache_types.h"
#include "web.hh"

#ifdef __cplusplus
extern "C" {
#endif

/* Simple about: content generators */
Dstr *About_splash(void);
Dstr *About_about(void);
Dstr *About_dillo(void);
Dstr *About_forbidden(void);
Dstr *About_cookies(void);

/**
 * \brief Dispatch about: URLs to their handlers
 * \param entry Cache entry to populate
 * \param web DilloWeb context
 * \return 0 on success
 */
int proto_about_dispatcher(CacheEntry_t *entry, struct _DilloWeb *web);

#ifdef __cplusplus
}
#endif

#endif /* __PROTO_ABOUT_H__ */