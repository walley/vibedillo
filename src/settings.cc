/*
 * Unified settings/configuration handler (vibedillo)
 *
 * Copyright (C) 2006-2009 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright (C) 2024-2026 Rodrigo Arias Mallo <rodarima@gmail.com>
 * Copyright (C) 2026-2027 Michal Grezl (michal@grezl.eu)
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

/**
 * @file
 * Settings — holds all settings and configuration; loading, parsing and
 * access/changes are handled here.
 *
 * This file now exclusively owns the settings store (the global `prefs`,
 * aliased as Settings::data): the legacy handlers prefs.c/prefsparser.cc
 * were removed after this file was verified to mirror them field by
 * field (defaults, rc keyword table, parser, persistence).
 */

#include <sys/types.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <locale.h>            /* for setlocale */
#include <math.h>              /* for HUGE_VAL */
#include <limits.h>

#include "config.h"
#include "prefs.h"
#include "misc.h"
#include "msg.h"
#include "colors.h"
#include "paths.hh"
#include "../dlib/dlib.h"

#include "settings.hh"

#define SETTINGS_START_PAGE      "about:splash"
#define SETTINGS_HOME            "https://walley.org/"
#define SETTINGS_NEW_TAB_PAGE    "about:blank"
#define SETTINGS_FONT_SERIF      "DejaVu Serif"
#define SETTINGS_FONT_SANS_SERIF "DejaVu Sans"
#define SETTINGS_FONT_CURSIVE    "DejaVu Sans"
#define SETTINGS_FONT_FANTASY    "DejaVu Sans" /* TODO: find good default */
#define SETTINGS_FONT_MONOSPACE  "DejaVu Sans Mono"
#define SETTINGS_SEARCH_URL      "dd http://duckduckgo.com/lite/?kp=-1&kd=-1&q=%s"
#define SETTINGS_NO_PROXY        "localhost 127.0.0.1"
#define SETTINGS_SAVE_DIR        "/tmp/"
#define SETTINGS_HTTP_REFERER    "host"
#define SETTINGS_HTTP_USER_AGENT "vibedillo/{version} (Linux; GNU) walley/1.0"
#define SETTINGS_THEME           "none"
#define SETTINGS_COLOR_SCHEME    "auto"

/*-----------------------------------------------------------------------------
 * Global Data
 *---------------------------------------------------------------------------*/
/* The single settings store. prefs.h declares it with C linkage so C
 * sources keep using `prefs` directly; Settings::data (settings.hh)
 * aliases the same storage for C++ code. Defined here since prefs.c
 * was removed. */
DilloPrefs prefs;
DilloPrefs &Settings::data = ::prefs;
const char *Settings::rcFileOverride = 0;

typedef struct {
   const char *name;
   void *pref;             /* pointer to the field inside prefs */
   int type;               /* SettingsType */
   int count;
} SymNode_t;

/* Symbol table, sorted alphabetically (same names/types as the legacy
 * rc keyword table, pointing into the prefs store). */
static SymNode_t symbols[] = {
   { "allow_white_bg", &prefs.allow_white_bg, SETTINGS_BOOL, 0 },
   { "white_bg_replacement", &prefs.white_bg_replacement,
     SETTINGS_COLOR, 0 },
   { "bg_color", &prefs.bg_color, SETTINGS_COLOR, 0 },
   { "buffered_drawing", &prefs.buffered_drawing, SETTINGS_INT32, 0 },
   { "contrast_visited_color", &prefs.contrast_visited_color,
     SETTINGS_BOOL, 0 },
   { "enterpress_forces_submit", &prefs.enterpress_forces_submit,
     SETTINGS_BOOL, 0 },
   { "focus_new_tab", &prefs.focus_new_tab, SETTINGS_BOOL, 0 },
   { "font_cursive", &prefs.font_cursive, SETTINGS_STRING, 0 },
   { "font_factor", &prefs.font_factor, SETTINGS_DOUBLE, 0 },
   { "font_fantasy", &prefs.font_fantasy, SETTINGS_STRING, 0 },
   { "font_max_size", &prefs.font_max_size, SETTINGS_INT32, 0 },
   { "font_min_size", &prefs.font_min_size, SETTINGS_INT32, 0 },
   { "font_monospace", &prefs.font_monospace, SETTINGS_STRING, 0 },
   { "font_sans_serif", &prefs.font_sans_serif, SETTINGS_STRING, 0 },
   { "font_serif", &prefs.font_serif, SETTINGS_STRING, 0 },
   { "fullwindow_start", &prefs.fullwindow_start, SETTINGS_BOOL, 0 },
   { "geometry", NULL, SETTINGS_GEOMETRY, 0 },
   { "home", &prefs.home, SETTINGS_URL, 0 },
   { "new_tab_page", &prefs.new_tab_page, SETTINGS_URL, 0 },
   { "http_language", &prefs.http_language, SETTINGS_STRING, 0 },
   { "http_max_conns", &prefs.http_max_conns, SETTINGS_INT32, 0 },
   { "http_persistent_conns", &prefs.http_persistent_conns,
     SETTINGS_BOOL, 0 },
   { "http_proxy", &prefs.http_proxy, SETTINGS_URL, 0 },
   { "http_proxyuser", &prefs.http_proxyuser, SETTINGS_STRING, 0 },
   { "http_referer", &prefs.http_referer, SETTINGS_STRING, 0 },
   { "http_strict_transport_security",
     &prefs.http_strict_transport_security, SETTINGS_BOOL, 0 },
   { "http_force_https", &prefs.http_force_https, SETTINGS_BOOL, 0 },
   { "http_user_agent", &prefs.http_user_agent, SETTINGS_STRING, 0 },
   { "https_first", &prefs.https_first, SETTINGS_BOOL, 0 },
   { "limit_text_width", &prefs.limit_text_width, SETTINGS_BOOL, 0 },
   { "adjust_min_width", &prefs.adjust_min_width, SETTINGS_BOOL, 0 },
   { "adjust_table_min_width", &prefs.adjust_table_min_width,
     SETTINGS_BOOL, 0 },
   { "load_images", &prefs.load_images, SETTINGS_BOOL, 0 },
   { "mark_unloaded_images", &prefs.mark_unloaded_images,
     SETTINGS_BOOL, 0 },
   { "ignore_image_formats", &prefs.ignore_image_formats,
     SETTINGS_STRING, 0 },
   { "load_background_images", &prefs.load_background_images,
     SETTINGS_BOOL, 0 },
   { "load_stylesheets", &prefs.load_stylesheets, SETTINGS_BOOL, 0 },
   { "middle_click_drags_page", &prefs.middle_click_drags_page,
     SETTINGS_BOOL, 0 },
   { "middle_click_opens_new_tab",
     &prefs.middle_click_opens_new_tab, SETTINGS_BOOL, 0 },
   { "right_click_closes_tab", &prefs.right_click_closes_tab,
     SETTINGS_BOOL, 0 },
   { "scroll_switches_tabs", &prefs.scroll_switches_tabs,
     SETTINGS_BOOL, 0 },
   { "scroll_switches_tabs_reverse",
     &prefs.scroll_switches_tabs_reverse, SETTINGS_BOOL, 0 },
   { "no_proxy", &prefs.no_proxy, SETTINGS_STRING, 0 },
   { "panel_size", &prefs.panel_size, SETTINGS_PANEL_SIZE, 0 },
   { "parse_embedded_css", &prefs.parse_embedded_css,
     SETTINGS_BOOL, 0 },
   { "save_dir", &prefs.save_dir, SETTINGS_STRING, 0 },
   { "scroll_step", &prefs.scroll_step, SETTINGS_INT32, 0 },
   { "scroll_page_overlap", &prefs.scroll_page_overlap,
     SETTINGS_INT32, 0 },
   { "scrollbar_on_left", &prefs.scrollbar_on_left, SETTINGS_BOOL, 0 },
   { "scrollbar_page_mode", &prefs.scrollbar_page_mode,
     SETTINGS_BOOL, 0 },
   { "search_url", &prefs.search_urls, SETTINGS_STRINGS, 0 },
   { "show_back", &prefs.show_back, SETTINGS_BOOL, 0 },
   { "show_bookmarks", &prefs.show_bookmarks, SETTINGS_BOOL, 0 },
   { "show_clear_url", &prefs.show_clear_url, SETTINGS_BOOL, 0 },
   { "show_extra_warnings", &prefs.show_extra_warnings,
     SETTINGS_BOOL, 0 },
   { "show_filemenu", &prefs.show_filemenu, SETTINGS_BOOL, 0 },
   { "show_forw", &prefs.show_forw, SETTINGS_BOOL, 0 },
   { "show_help", &prefs.show_help, SETTINGS_BOOL, 0 },
   { "show_home", &prefs.show_home, SETTINGS_BOOL, 0 },
   { "show_msg", &prefs.show_msg, SETTINGS_BOOL, 0 },
   { "show_progress_box", &prefs.show_progress_box, SETTINGS_BOOL, 0 },
   { "show_quit_dialog", &prefs.show_quit_dialog, SETTINGS_BOOL, 0 },
   { "show_reload", &prefs.show_reload, SETTINGS_BOOL, 0 },
   { "show_save", &prefs.show_save, SETTINGS_BOOL, 0 },
   { "show_url", &prefs.show_url, SETTINGS_BOOL, 0 },
   { "show_search", &prefs.show_search, SETTINGS_BOOL, 0 },
   { "show_stop", &prefs.show_stop, SETTINGS_BOOL, 0 },
   { "show_tools", &prefs.show_tools, SETTINGS_BOOL, 0 },
   { "show_tooltip", &prefs.show_tooltip, SETTINGS_BOOL, 0 },
   { "show_ui_tooltip", &prefs.show_ui_tooltip, SETTINGS_BOOL, 0 },
   { "trace_http", &prefs.trace_http, SETTINGS_BOOL, 0 },
   { "small_icons", &prefs.small_icons, SETTINGS_BOOL, 0 },
   { "start_page", &prefs.start_page, SETTINGS_URL, 0 },
   { "theme", &prefs.theme, SETTINGS_STRING, 0 },
   { "color_scheme", &prefs.color_scheme, SETTINGS_STRING, 0 },
   { "ui_button_highlight_color",
     &prefs.ui_button_highlight_color, SETTINGS_COLOR, 0 },
   { "ui_fg_color", &prefs.ui_fg_color, SETTINGS_COLOR, 0 },
   { "ui_main_bg_color", &prefs.ui_main_bg_color, SETTINGS_COLOR, 0 },
   { "ui_selection_color", &prefs.ui_selection_color,
     SETTINGS_COLOR, 0 },
   { "ui_tab_active_bg_color", &prefs.ui_tab_active_bg_color,
     SETTINGS_COLOR, 0 },
   { "ui_tab_bg_color", &prefs.ui_tab_bg_color, SETTINGS_COLOR, 0 },
   { "ui_tab_active_fg_color", &prefs.ui_tab_active_fg_color,
     SETTINGS_COLOR, 0 },
   { "ui_tab_fg_color", &prefs.ui_tab_fg_color, SETTINGS_COLOR, 0 },
   { "ui_tab_height", &prefs.ui_tab_height, SETTINGS_INT32, 0 },
   { "ui_text_bg_color", &prefs.ui_text_bg_color, SETTINGS_COLOR, 0 },
   { "penalty_hyphen", &prefs.penalty_hyphen,
     SETTINGS_FRACTION_100, 0 },
   { "penalty_hyphen_2", &prefs.penalty_hyphen_2,
     SETTINGS_FRACTION_100, 0 },
   { "penalty_em_dash_left", &prefs.penalty_em_dash_left,
     SETTINGS_FRACTION_100, 0 },
   { "penalty_em_dash_right", &prefs.penalty_em_dash_right,
     SETTINGS_FRACTION_100, 0 },
   { "penalty_em_dash_right_2", &prefs.penalty_em_dash_right_2,
     SETTINGS_FRACTION_100, 0 },
   { "stretchability_factor", &prefs.stretchability_factor,
     SETTINGS_FRACTION_100, 0 },
   { "link_action", &prefs.link_actions, SETTINGS_STRINGS, 0 },
   { "page_action", &prefs.page_actions, SETTINGS_STRINGS, 0 },
   { "zoom_factor", &prefs.zoom_factor, SETTINGS_DOUBLE, 0 }
};

static const int n_symbols = sizeof(symbols) / sizeof(symbols[0]);

static SymNode_t *findSymbol(const char *name)
{
   for (int i = 0; i < n_symbols; i++)
      if (!strcmp(symbols[i].name, name))
         return &symbols[i];
   return NULL;
}

/**
 * Apply one name/value pair to prefs. Never aborts on bad
 * input; unknown names and bad values produce a warning.
 */
static int applyOption(const char *name, char *value)
{
   SymNode_t *node = findSymbol(name);
   int st;

   if (!node) {
      _MSG_WARN("Settings: {%s} is not a recognized token.\n", name);
      return -1;
   }

   switch (node->type) {
   case SETTINGS_BOOL:
      *(bool_t *)node->pref = (!dStrAsciiCasecmp(value, "yes") ||
                               !dStrAsciiCasecmp(value, "true"));
      break;
   case SETTINGS_COLOR:
      *(int32_t *)node->pref = a_Color_parse(value, *(int32_t*)node->pref, &st);
      if (st == 1)
         _MSG_WARN("Settings: Color '%s' not recognized.\n", value);
      break;
   case SETTINGS_STRING:
      dFree(*(char **)node->pref);
      /* expand template keywords (e.g. {version} in http_user_agent) */
      if (node->pref == &prefs.http_user_agent)
         *(char **)node->pref = Settings::expandTemplate(value);
      else
         *(char **)node->pref = dStrdup(value);
      break;
   case SETTINGS_STRINGS:
   {
      Dlist *lp = *(Dlist **)node->pref;
      if (node->count == 0) {
         /* override the default */
         for (int i = 0; i < dList_length(lp); i++) {
            void *d = dList_nth_data(lp, i);
            dList_remove(lp, d);
            dFree(d);
         }
      }
      dList_append(lp, dStrdup(value));
      break;
   }
   case SETTINGS_URL:
      a_Url_free(*(DilloUrl **)node->pref);
      *(DilloUrl **)node->pref = a_Url_new(value, NULL);
      break;
   case SETTINGS_INT32:
      *(int32_t *)node->pref = strtol(value, NULL, 10);
      break;
   case SETTINGS_DOUBLE:
      *(double *)node->pref = strtod(value, NULL);
      break;
   case SETTINGS_FRACTION_100:
   {
      double d = strtod(value, NULL);
      if (d == HUGE_VAL)
         *(int*)node->pref = INT_MAX;
      else if (d == -HUGE_VAL)
         *(int*)node->pref = INT_MIN;
      else
         *(int*)node->pref = 100 * d;
      break;
   }
   case SETTINGS_GEOMETRY:
      a_Misc_parse_geometry(value, &prefs.xpos, &prefs.ypos,
                            &prefs.width, &prefs.height);
      break;
   case SETTINGS_PANEL_SIZE:
      if (!dStrAsciiCasecmp(value, "tiny"))
         prefs.panel_size = P_tiny;
      else if (!dStrAsciiCasecmp(value, "small"))
         prefs.panel_size = P_small;
      else /* default to "medium" */
         prefs.panel_size = P_medium;
      break;
   default:
      _MSG_WARN("Settings: {%s} IS recognized but not handled!\n", name);
      break;   /* Not reached */
   }
   node->count++;

   return 0;
}

/*-----------------------------------------------------------------------------
 * Lifecycle
 *---------------------------------------------------------------------------*/

/**
 * Sets the default settings on the store.
 */
void Settings::init(void)
{
   initDefaults(&data);
   _MSG("Settings::init: defaults set\n");
}

/**
 * Fills *p with the default settings (allocates owned strings/urls/lists;
 * release with freePrefs()).
 */
void Settings::initDefaults(DilloPrefs *p)
{
   DilloPrefs &data = *p;
   data.allow_white_bg = TRUE;
   data.white_bg_replacement = 0xe0e0a3; // 0xdcd1ba;
   data.bg_color = 0xdcd1ba;
   data.buffered_drawing = 1;
   data.contrast_visited_color = TRUE;
   data.enterpress_forces_submit = FALSE;
   data.focus_new_tab = FALSE;
   data.font_cursive = dStrdup(SETTINGS_FONT_CURSIVE);
   data.font_factor = 1.0;
   data.zoom_factor = 1.0;
   data.font_max_size = 100;
   data.font_min_size = 6;
   data.font_fantasy = dStrdup(SETTINGS_FONT_FANTASY);
   data.font_monospace = dStrdup(SETTINGS_FONT_MONOSPACE);
   data.font_sans_serif = dStrdup(SETTINGS_FONT_SANS_SERIF);
   data.font_serif = dStrdup(SETTINGS_FONT_SERIF);
   data.fullwindow_start = FALSE;

   /* these four constitute the geometry */
   data.width = PREFS_GEOMETRY_DEFAULT_WIDTH;
   data.height = PREFS_GEOMETRY_DEFAULT_HEIGHT;
   data.xpos = PREFS_GEOMETRY_DEFAULT_XPOS;
   data.ypos = PREFS_GEOMETRY_DEFAULT_YPOS;

   data.home = a_Url_new(SETTINGS_HOME, NULL);
   data.http_language = NULL;
   data.http_proxy = NULL;
   data.http_max_conns = 6;
   data.http_persistent_conns = TRUE;
   data.http_proxyuser = NULL;
   data.http_referer = dStrdup(SETTINGS_HTTP_REFERER);
   data.http_strict_transport_security = TRUE;
   data.http_force_https = FALSE;
   data.https_first = TRUE;
   data.http_user_agent = Settings::expandTemplate(SETTINGS_HTTP_USER_AGENT);
   data.limit_text_width = FALSE;
   data.adjust_min_width = TRUE;
   data.adjust_table_min_width = TRUE;
   data.load_images = TRUE;
   data.ignore_image_formats = NULL;
   data.mark_unloaded_images = FALSE;
   data.load_background_images = TRUE;
   data.load_stylesheets = TRUE;
   data.middle_click_drags_page = TRUE;
   data.middle_click_opens_new_tab = TRUE;
   data.right_click_closes_tab = TRUE;
   data.scroll_switches_tabs = TRUE;
   data.scroll_switches_tabs_reverse = FALSE;
   data.no_proxy = dStrdup(SETTINGS_NO_PROXY);
   data.link_actions = dList_new(16);
   data.page_actions = dList_new(16);
   data.panel_size = P_medium;
   data.parse_embedded_css = TRUE;
   data.save_dir = dStrdup(SETTINGS_SAVE_DIR);
   data.scroll_step = 100;
   data.scroll_page_overlap = 50;
   data.search_urls = dList_new(16);
   dList_append(data.search_urls, dStrdup(SETTINGS_SEARCH_URL));
   data.search_url_idx = 0;
   data.scrollbar_on_left = FALSE;
   data.scrollbar_page_mode = FALSE;
   data.show_back = TRUE;
   data.show_bookmarks = TRUE;
   data.show_clear_url = TRUE;
   data.show_extra_warnings = FALSE;
   data.show_filemenu = TRUE;
   data.show_forw = TRUE;
   data.show_help = TRUE;
   data.show_home = TRUE;
   {
      const char *dbg = getenv("VIBEDILLO_DEBUG");
      data.show_msg = dbg ? atoi(dbg) >= 1 : 0;
   }
   data.show_progress_box = TRUE;
   data.show_quit_dialog = FALSE;
   data.show_reload = TRUE;
   data.show_save = TRUE;
   data.show_url = TRUE;
   data.show_search = TRUE;
   data.show_stop = TRUE;
   data.show_tools = TRUE;
   data.show_tooltip = TRUE;
   data.show_ui_tooltip = TRUE;
   data.small_icons = FALSE;
   data.trace_http = FALSE;
   data.start_page = a_Url_new(SETTINGS_START_PAGE, NULL);
   data.new_tab_page = a_Url_new(SETTINGS_NEW_TAB_PAGE, NULL);
   data.theme = dStrdup(SETTINGS_THEME);
   data.color_scheme = dStrdup(SETTINGS_COLOR_SCHEME);
   data.detected_desktop_theme = 0;
   data.effective_color_scheme = 0;
   data.ui_button_highlight_color = -1;
   data.ui_fg_color = -1;
   data.ui_main_bg_color = -1;
   data.ui_selection_color = -1;
   data.ui_tab_active_bg_color = -1;
   data.ui_tab_bg_color = -1;
   data.ui_tab_active_fg_color = -1;
   data.ui_tab_height = 20;
   data.ui_tab_fg_color = -1;
   data.ui_text_bg_color = -1;

   data.penalty_hyphen = 100;
   data.penalty_hyphen_2 = 800;
   data.penalty_em_dash_left = 800;
   data.penalty_em_dash_right = 100;
   data.penalty_em_dash_right_2 = 800;
   data.stretchability_factor = 100;
}

/**
 * Parses the user vibedillorc (or rcFileOverride) into data.
 */
bool Settings::load(void)
{
   const char *rc = rcFileOverride ? rcFileOverride : PATHS_RC_PREFS;
   FILE *fp = Paths::getPrefsFP(rc);
   if (!fp) {
      _MSG("Settings::load: no %s found, defaults kept\n", rc);
      return false;
   }
   _MSG("Settings::load: parsing %s\n", rc);
   parse(fp);
   return true;
}

/**
 * Like load(), but from an explicit path (tests; does not touch the
 * user's real config unless path points at it).
 */
bool Settings::loadFrom(const char *path)
{
   FILE *fp = fopen(path, "r");
   if (!fp) {
      _MSG_WARN("Settings::loadFrom: cannot open %s: %s\n", path,
                dStrerror(errno));
      return false;
   }
   _MSG("Settings::loadFrom: parsing %s\n", path);
   parse(fp);
   return true;
}

/**
 * Parses an rc file into data and sets the values (mirror of
 * Parses an rc file into the store. Closes fp.
 */
void Settings::parse(FILE *fp)
{
   char *line, *name, *value, *oldLocale;
   int st, line_number = 1, n_options = 0;

   /* changing the LC_NUMERIC locale (temporarily) to C avoids parsing
    * problems with float numbers */
   oldLocale = dStrdup(setlocale(LC_NUMERIC, NULL));
   setlocale(LC_NUMERIC, "C");

   /* scan the file line by line */
   while ((line = dGetline(fp)) != NULL) {
      st = dParser_parse_rc_line(&line, &name, &value);

      if (st == 0) {
         _MSG_VERBOSE("Settings::parse: name=%s, value=%s\n", name, value);
         if (applyOption(name, value) == 0)
            n_options++;
      } else if (st == 1) {
         /* Comment or blank line - skip */
      } else if (st < 0) {
         _MSG_WARN("Settings: syntax error in rc line %d:"
                   " name=\"%s\" value=\"%s\"\n", line_number, name, value);
      }
      dFree(line);
      line_number++;
   }
   fclose(fp);

   /* restore the old numeric locale */
   setlocale(LC_NUMERIC, oldLocale);
   dFree(oldLocale);

   _MSG("Settings::parse: done, %d lines, %d options applied\n",
        line_number - 1, n_options);
}

/**
 * memory-deallocation of the store. Call at exit time.
 * Call at exit time.
 */
void Settings::freeAll(void)
{
   freePrefs(&data);
   _MSG("Settings::freeAll: released\n");
}

/**
 * Releases the owned strings/urls/lists of *p.
 */
void Settings::freePrefs(DilloPrefs *p)
{
   int i;
   DilloPrefs &data = *p;

   dFree(data.font_cursive);
   dFree(data.font_fantasy);
   dFree(data.font_monospace);
   dFree(data.font_sans_serif);
   dFree(data.font_serif);
   a_Url_free(data.home);
   dFree(data.http_language);
   a_Url_free(data.http_proxy);
   dFree(data.http_proxyuser);
   dFree(data.http_referer);
   dFree(data.http_user_agent);
   dFree(data.no_proxy);
   dFree(data.save_dir);
   for (i = 0; i < dList_length(data.search_urls); ++i)
      dFree(dList_nth_data(data.search_urls, i));
   dList_free(data.search_urls);
   a_Url_free(data.start_page);
   a_Url_free(data.new_tab_page);
   dFree(data.theme);
   dFree(data.color_scheme);
}

/*-----------------------------------------------------------------------------
 * Access
 *---------------------------------------------------------------------------*/

void *Settings::field(const char *name, int *typeOut)
{
   SymNode_t *node = findSymbol(name);
   if (!node)
      return NULL;
   if (typeOut)
      *typeOut = node->type;
   return node->pref;   /* NULL for "geometry" */
}

bool_t Settings::getBool(const char *name, bool_t fallback)
{
   SymNode_t *node = findSymbol(name);
   if (!node || node->type != SETTINGS_BOOL)
      return fallback;
   return *(bool_t *)node->pref;
}

int32_t Settings::getInt(const char *name, int32_t fallback)
{
   SymNode_t *node = findSymbol(name);
   if (!node || (node->type != SETTINGS_INT32 && node->type != SETTINGS_PANEL_SIZE))
      return fallback;
   return *(int32_t *)node->pref;
}

double Settings::getDouble(const char *name, double fallback)
{
   SymNode_t *node = findSymbol(name);
   if (!node || node->type != SETTINGS_DOUBLE)
      return fallback;
   return *(double *)node->pref;
}

const char *Settings::getString(const char *name)
{
   SymNode_t *node = findSymbol(name);
   if (!node || node->type != SETTINGS_STRING)
      return NULL;
   return *(const char **)node->pref;
}

int32_t Settings::getColor(const char *name, int32_t fallback)
{
   SymNode_t *node = findSymbol(name);
   if (!node || node->type != SETTINGS_COLOR)
      return fallback;
   return *(int32_t *)node->pref;
}

DilloUrl *Settings::getUrl(const char *name)
{
   SymNode_t *node = findSymbol(name);
   if (!node || node->type != SETTINGS_URL)
      return NULL;
   return *(DilloUrl **)node->pref;
}

/*-----------------------------------------------------------------------------
 * Change
 *---------------------------------------------------------------------------*/

int Settings::setValue(const char *name, const char *value)
{
   return applyOption(name, (char *)value);
}

void Settings::setBool(const char *name, bool_t v)
{
   SymNode_t *node = findSymbol(name);
   if (node && node->type == SETTINGS_BOOL)
      *(bool_t *)node->pref = v;
}

void Settings::setInt(const char *name, int32_t v)
{
   SymNode_t *node = findSymbol(name);
   if (node && (node->type == SETTINGS_INT32 || node->type == SETTINGS_PANEL_SIZE))
      *(int32_t *)node->pref = v;
}

void Settings::setDouble(const char *name, double v)
{
   SymNode_t *node = findSymbol(name);
   if (node && node->type == SETTINGS_DOUBLE)
      *(double *)node->pref = v;
}

void Settings::setString(const char *name, const char *v)
{
   SymNode_t *node = findSymbol(name);
   if (node && node->type == SETTINGS_STRING) {
      dFree(*(char **)node->pref);
      *(char **)node->pref = dStrdup(v);
   }
}

void Settings::setColor(const char *name, int32_t v)
{
   SymNode_t *node = findSymbol(name);
   if (node && node->type == SETTINGS_COLOR)
      *(int32_t *)node->pref = v;
}

void Settings::setUrl(const char *name, const char *v)
{
   SymNode_t *node = findSymbol(name);
   if (node && node->type == SETTINGS_URL) {
      a_Url_free(*(DilloUrl **)node->pref);
      *(DilloUrl **)node->pref = a_Url_new(v, NULL);
   }
}

/*-----------------------------------------------------------------------------
 * Persistence
 *---------------------------------------------------------------------------*/

/**
 * Persist one "name=value" line into the rc file, replacing the existing
 * uncommented entry (comments are left untouched) or appending it at the
 * end. The file is created if missing. The update is done via a temp
 * file + rename so a crash cannot truncate the config.
 */
int Settings::writeValue(const char *name, const char *value,
                         const char *path)
{
   char *rcpath, *tmp;
   FILE *in = NULL, *out = NULL;
   char *line;
   int found = 0, ret = -1;
   size_t namelen = strlen(name);

   if (path)
      rcpath = dStrdup(path);
   else
      rcpath = dStrconcat(dGethomedir(), "/.config/vibedillo/",
                          PATHS_RC_PREFS, NULL);
   tmp = dStrconcat(rcpath, ".tmp", NULL);

   in = fopen(rcpath, "r");
   if (in == NULL && errno != ENOENT) {
      _MSG_WARN("Settings::writeValue: cannot read %s: %s\n", rcpath,
                dStrerror(errno));
      goto done;
   }
   out = fopen(tmp, "w");
   if (!out) {
      _MSG_WARN("Settings::writeValue: cannot write %s: %s\n", tmp,
                dStrerror(errno));
      goto done;
   }

   if (in) {
      while ((line = dGetline(in)) != NULL) {
         char *p = line;
         while (*p == ' ' || *p == '\t')
            p++;
         if (strncmp(p, name, namelen) == 0 &&
             (p[namelen] == '=' || p[namelen] == ' ' || p[namelen] == '\t')) {
            fprintf(out, "%s=%s\n", name, value);
            found = 1;
         } else {
            fputs(line, out);
         }
         dFree(line);
      }
   } else {
      fprintf(out, "# vibedillorc (created by vibedillo)\n");
   }
   if (!found)
      fprintf(out, "%s=%s\n", name, value);

   fclose(out);
   out = NULL;
   if (rename(tmp, rcpath) != 0) {
      _MSG_WARN("Settings::writeValue: cannot rename %s -> %s: %s\n",
                tmp, rcpath, dStrerror(errno));
      goto done;
   }
   ret = 0;
   _MSG("Settings::writeValue: %s=%s written to %s\n", name, value, rcpath);

done:
   if (in)
      fclose(in);
   if (out)
      fclose(out);
   dFree(rcpath);
   dFree(tmp);
   return ret;
}

/*-----------------------------------------------------------------------------
 * Helpers
 *---------------------------------------------------------------------------*/

/**
 * Expand template keywords in a preference string. Currently only
 * "{version}" (case-insensitive) is recognized and replaced with the
 * actual VERSION. Returns a newly allocated string.
 */
char *Settings::expandTemplate(const char *str)
{
   static const char kw[] = "{version}";
   const size_t kwlen = sizeof(kw) - 1;
   const char *p, *hit = NULL;
   char *out, *d;
   size_t i, n_hits = 0, len;

   if (!str)
      return NULL;

   /* find all case-insensitive occurrences of the keyword */
   for (p = str; *p; p++) {
      for (i = 0; i < kwlen; i++)
         if (!p[i] ||
             tolower((unsigned char)p[i]) != tolower((unsigned char)kw[i]))
            break;
      if (i == kwlen) {
         if (!hit)
            hit = p;
         n_hits++;
         p += kwlen - 1;
      }
   }
   if (!hit)
      return dStrdup(str);

   len = strlen(str) + n_hits * (strlen(VERSION) - kwlen);
   out = dNew(char, len + 1);
   d = out;
   for (p = str; *p; ) {
      for (i = 0; i < kwlen; i++)
         if (!p[i] ||
             tolower((unsigned char)p[i]) != tolower((unsigned char)kw[i]))
            break;
      if (i == kwlen) {
         memcpy(d, VERSION, strlen(VERSION));
         d += strlen(VERSION);
         p += kwlen;
      } else {
         *d++ = *p++;
      }
   }
   *d = '\0';
   return out;
}
