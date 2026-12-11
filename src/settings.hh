/*
 * Unified settings/configuration handler (vibedillo)
 *
 * Copyright (C) 2006-2009 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright (C) 2024-2026 Rodrigo Arias Mallo <rodarima@gmail.com>
 * Copyright (C) 2026 Joe Unknown
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef __SETTINGS_HH__
#define __SETTINGS_HH__

#include <stdio.h>
#include "prefs.h"

/**
 * Settings — the single place that holds all settings and configuration.
 *
 * Loading (from the user vibedillorc), parsing, and every access/change
 * of a setting go through this class. It is declared in this public
 * header so the rest of the project can use it via #include "settings.hh".
 *
 * For now this coexists with the legacy handlers (the global `prefs`
 * plus a_Prefs_init()/PrefsParser::parse()); both hold identical data
 * (same DilloPrefs layout, same defaults, same rc syntax) until the old
 * one is removed.
 */
class Settings {
public:
   /** The settings store; identical layout to the legacy global `prefs`. */
   static DilloPrefs data;

   /** Optional override of the rc file name/path (used by tests only;
    *  NULL = the default ~/.config/vibedillo/vibedillorc). */
   static const char *rcFileOverride;

   /* --- lifecycle ------------------------------------------------- */
   /** Set all defaults (mirrors a_Prefs_init, operates on data). */
   static void init(void);
   /** Fill an arbitrary DilloPrefs with the defaults (allocates the
    *  owned strings/urls/lists; release with freePrefs). */
   static void initDefaults(DilloPrefs *p);
   /** Release all owned strings/urls/lists (mirrors a_Prefs_freeall). */
   static void freeAll(void);
   /** Release the owned strings/urls/lists of an arbitrary DilloPrefs
    *  previously filled with initDefaults(). */
   static void freePrefs(DilloPrefs *p);
   /** Parse the user vibedillorc into data. Returns true if a file was
    *  found and parsed. */
   static bool load(void);
   /** Like load(), but from an explicit file path (mainly for tests;
    *  never touches the user's real config unless path says so). */
   static bool loadFrom(const char *path);
   /** Parse an open rc file into data; closes fp (mirrors
    *  PrefsParser::parse). */
   static void parse(FILE *fp);

   /* --- access ---------------------------------------------------- */
   /** Direct access to the store (same as the legacy global `prefs`). */
   static DilloPrefs *prefs(void) { return &data; }
   /** Look up a setting by its rc name. Returns a pointer to the field
    *  inside data (NULL for "geometry" and unknown names); when typeOut
    *  is non-NULL it receives the setting's type (SettingsType). */
   static void *field(const char *name, int *typeOut = 0);
   static bool_t getBool(const char *name, bool_t fallback);
   static int32_t getInt(const char *name, int32_t fallback);
   static double getDouble(const char *name, double fallback);
   static const char *getString(const char *name);
   static int32_t getColor(const char *name, int32_t fallback);
   static DilloUrl *getUrl(const char *name);

   /* --- change ---------------------------------------------------- */
   /** Apply one rc-style "name=value" pair to data. Returns 0 on
    *  success, -1 for an unknown name. Warns (never aborts) on bad
    *  input. */
   static int setValue(const char *name, const char *value);
   static void setBool(const char *name, bool_t v);
   static void setInt(const char *name, int32_t v);
   static void setDouble(const char *name, double v);
   static void setString(const char *name, const char *v);
   static void setColor(const char *name, int32_t v);
   static void setUrl(const char *name, const char *v);

   /* --- persistence ----------------------------------------------- */
   /** Persist one "name=value" line into the rc file, replacing the
    *  existing (uncommented) entry and preserving comments. path==NULL
    *  uses the default user vibedillorc. Returns 0 on success. */
   static int writeValue(const char *name, const char *value,
                         const char *path = 0);

   /* --- helpers --------------------------------------------------- */
   /** Expand template keywords in a string: {version} -> VERSION.
    *  Returns a newly allocated string. */
   static char *expandTemplate(const char *str);
};

/** Setting types (rc syntax), used by Settings::field(). */
enum SettingsType {
   SETTINGS_BOOL = 0,
   SETTINGS_COLOR,
   SETTINGS_STRING,
   SETTINGS_STRINGS,      /* list of strings (search_url, *_action) */
   SETTINGS_URL,
   SETTINGS_INT32,
   SETTINGS_DOUBLE,
   SETTINGS_FRACTION_100, /* stored as 100 * value */
   SETTINGS_GEOMETRY,
   SETTINGS_PANEL_SIZE
};

#endif /* __SETTINGS_HH__ */
