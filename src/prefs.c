/*
 * Preferences
 *
 * Copyright (C) 2006-2009 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright (C) 2024-2026 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include <ctype.h>
#include <string.h>
#include <stdlib.h>

#include "prefs.h"

#define PREFS_START_PAGE      "about:splash"
#define PREFS_HOME            "https://walley.org/"
#define PREFS_NEW_TAB_PAGE    "about:blank"
#define PREFS_FONT_SERIF      "DejaVu Serif"
#define PREFS_FONT_SANS_SERIF "DejaVu Sans"
#define PREFS_FONT_CURSIVE    "DejaVu Sans"
#define PREFS_FONT_FANTASY    "DejaVu Sans" /* TODO: find good default */
#define PREFS_FONT_MONOSPACE  "DejaVu Sans Mono"
#define PREFS_SEARCH_URL      "dd http://duckduckgo.com/lite/?kp=-1&kd=-1&q=%s"
#define PREFS_NO_PROXY        "localhost 127.0.0.1"
#define PREFS_SAVE_DIR        "/tmp/"
#define PREFS_HTTP_REFERER    "host"
#define PREFS_HTTP_USER_AGENT "vibedillo/{version} (Linux; GNU) walley/1.0"
#define PREFS_THEME           "none"
#define PREFS_COLOR_SCHEME    "auto"

/*-----------------------------------------------------------------------------
 * Global Data
 *---------------------------------------------------------------------------*/
DilloPrefs prefs;
int vibedillo_debug_enabled = 0;

/**
 * Sets the default settings.
 */

void a_Prefs_init(void)
{
   prefs.allow_white_bg = TRUE;
   prefs.white_bg_replacement = 0xe0e0a3; // 0xdcd1ba;
   prefs.bg_color = 0xdcd1ba;
   prefs.buffered_drawing = 1;
   prefs.contrast_visited_color = TRUE;
   prefs.enterpress_forces_submit = FALSE;
   prefs.focus_new_tab = FALSE;
   prefs.font_cursive = dStrdup(PREFS_FONT_CURSIVE);
   prefs.font_factor = 1.0;
   prefs.zoom_factor = 1.0;
   prefs.font_max_size = 100;
   prefs.font_min_size = 6;
   prefs.font_fantasy = dStrdup(PREFS_FONT_FANTASY);
   prefs.font_monospace = dStrdup(PREFS_FONT_MONOSPACE);
   prefs.font_sans_serif = dStrdup(PREFS_FONT_SANS_SERIF);
   prefs.font_serif = dStrdup(PREFS_FONT_SERIF);
   prefs.fullwindow_start = FALSE;

   /* these four constitute the geometry */
   prefs.width = PREFS_GEOMETRY_DEFAULT_WIDTH;
   prefs.height = PREFS_GEOMETRY_DEFAULT_HEIGHT;
   prefs.xpos = PREFS_GEOMETRY_DEFAULT_XPOS;
   prefs.ypos = PREFS_GEOMETRY_DEFAULT_YPOS;

   prefs.home = a_Url_new(PREFS_HOME, NULL);
   prefs.http_language = NULL;
   prefs.http_proxy = NULL;
   prefs.http_max_conns = 6;
   prefs.http_persistent_conns = TRUE;
   prefs.http_proxyuser = NULL;
   prefs.http_referer = dStrdup(PREFS_HTTP_REFERER);
   prefs.http_strict_transport_security = TRUE;
   prefs.http_force_https = FALSE;
   prefs.https_first = TRUE;
   prefs.http_user_agent = a_Prefs_expand_template(PREFS_HTTP_USER_AGENT);
   prefs.limit_text_width = FALSE;
   prefs.adjust_min_width = TRUE;
   prefs.adjust_table_min_width = TRUE;
   prefs.load_images=TRUE;
   prefs.ignore_image_formats = NULL;
   prefs.mark_unloaded_images=FALSE;
   prefs.load_background_images=TRUE;
   prefs.load_stylesheets=TRUE;
   prefs.middle_click_drags_page = TRUE;
   prefs.middle_click_opens_new_tab = TRUE;
   prefs.right_click_closes_tab = TRUE;
   prefs.scroll_switches_tabs = TRUE;
   prefs.scroll_switches_tabs_reverse = FALSE;
   prefs.no_proxy = dStrdup(PREFS_NO_PROXY);
   prefs.link_actions = dList_new(16);
   prefs.page_actions = dList_new(16);
   prefs.panel_size = P_medium;
   prefs.parse_embedded_css=TRUE;
   prefs.save_dir = dStrdup(PREFS_SAVE_DIR);
   prefs.scroll_step = 100;
   prefs.scroll_page_overlap = 50;
   prefs.search_urls = dList_new(16);
   dList_append(prefs.search_urls, dStrdup(PREFS_SEARCH_URL));
   prefs.search_url_idx = 0;
   prefs.scrollbar_on_left = FALSE;
   prefs.scrollbar_page_mode = FALSE;
   prefs.show_back = TRUE;
   prefs.show_bookmarks = TRUE;
   prefs.show_clear_url = TRUE;
   prefs.show_extra_warnings = FALSE;
   prefs.show_filemenu=TRUE;
   prefs.show_forw = TRUE;
   prefs.show_help = TRUE;
   prefs.show_home = TRUE;
   {
       const char *dbg = getenv("VIBEDILLO_DEBUG");
       prefs.show_msg = dbg ? atoi(dbg) >= 1 : 0;
    }
   prefs.show_progress_box = TRUE;
   prefs.show_quit_dialog = FALSE;
   prefs.show_reload = TRUE;
   prefs.show_save = TRUE;
   prefs.show_url = TRUE;
   prefs.show_search = TRUE;
   prefs.show_stop = TRUE;
   prefs.show_tools = TRUE;
   prefs.show_tooltip = TRUE;
   prefs.show_ui_tooltip = TRUE;
   prefs.small_icons = FALSE;
   prefs.trace_http = FALSE;
   prefs.start_page = a_Url_new(PREFS_START_PAGE, NULL);
   prefs.new_tab_page = a_Url_new(PREFS_NEW_TAB_PAGE, NULL);
   prefs.theme = dStrdup(PREFS_THEME);
   prefs.color_scheme = dStrdup(PREFS_COLOR_SCHEME);
   prefs.detected_desktop_theme = 0;
   prefs.effective_color_scheme = 0;
   prefs.ui_button_highlight_color = -1;
   prefs.ui_fg_color = -1;
   prefs.ui_main_bg_color = -1;
   prefs.ui_selection_color = -1;
   prefs.ui_tab_active_bg_color = -1;
   prefs.ui_tab_bg_color = -1;
   prefs.ui_tab_active_fg_color = -1;
   prefs.ui_tab_height = 20;
   prefs.ui_tab_fg_color = -1;
   prefs.ui_text_bg_color = -1;

   prefs.penalty_hyphen = 100;
   prefs.penalty_hyphen_2 = 800;
   prefs.penalty_em_dash_left = 800;
   prefs.penalty_em_dash_right = 100;
   prefs.penalty_em_dash_right_2 = 800;
   prefs.stretchability_factor = 100;
}

/**
 * Expand template keywords in a preference string. Currently only
 * "{version}" (case-insensitive) is recognized and replaced with the
 * actual VERSION. Returns a newly allocated string.
 */
char *a_Prefs_expand_template(const char *str)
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

/**
 *  memory-deallocation.
 *  (Call this one at exit time)
 */
void a_Prefs_freeall(void)
{
   int i;

   dFree(prefs.font_cursive);
   dFree(prefs.font_fantasy);
   dFree(prefs.font_monospace);
   dFree(prefs.font_sans_serif);
   dFree(prefs.font_serif);
   a_Url_free(prefs.home);
   dFree(prefs.http_language);
   a_Url_free(prefs.http_proxy);
   dFree(prefs.http_proxyuser);
   dFree(prefs.http_referer);
   dFree(prefs.http_user_agent);
   dFree(prefs.no_proxy);
   dFree(prefs.save_dir);
   for (i = 0; i < dList_length(prefs.search_urls); ++i)
      dFree(dList_nth_data(prefs.search_urls, i));
   dList_free(prefs.search_urls);
   a_Url_free(prefs.start_page);
   a_Url_free(prefs.new_tab_page);
   dFree(prefs.theme);
   dFree(prefs.color_scheme);
}
