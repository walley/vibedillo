/*
 * File: domain.hh
 *
 * Cross-domain request permission control (the domainrc mechanism):
 * parse domainrc rules and answer whether a page at one host may
 * request a resource from another host. Implementation in domain.cc.
 *
 * Copyright (C) 2006-2009 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright (C) 2026-2027 Michal Grezl (michal@grezl.eu)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef __DOMAIN_HH__
#define __DOMAIN_HH__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>
#include "url.h"

void a_Domain_parse(FILE *fp);
void a_Domain_freeall(void);
bool_t a_Domain_permit(const DilloUrl *source, const DilloUrl *dest);

#ifdef __cplusplus
}
#endif

#endif
