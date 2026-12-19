/*
 * File: proto_about.cc
 *
 * Copyright (C) 1999-2007 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright (C) 2024-2025 Rodrigo Arias Mallo <rodarima@gmail.com>
 * Copyright (C) 2026-2027 Michal Grezl <michal@grezl.eu>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include "config.h"
#include "cache.h"
#include "prefs.h"
#include "settings.hh"
#include "msg.h"
#include "url.h"
#include "IO/Url.h"
#include "web.hh"
#include "dlib/dlib.h"
#include "cookies_store.h"
#include "cookies.h"
#include "dicache.h"
#include "decode.h"
#include "proto_about.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declaration for cookies_row_cb matching cookies_store_iter_cb */
static void cookies_row_cb(const char *domain, const char *path,
                          const char *name, const char *value,
                          bool_t host_only, bool_t secure,
                          bool_t session_only, time_t expires_at,
                          void *userdata);

/**
 * \file proto_about.cc
 * \brief about: protocol implementation - content generators
 *
 * Handles about: URLs like about:about, about:splash, about:cookies, etc.
 * about:config and about:settings(/apply) also live here and go through
 * the unified Settings class (src/settings.hh). Only cache/dicache stats
 * remain in cache.c.
 */

Dstr *About_splash(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>Welcome to " PACKAGE_NAME "</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body {\n"
      "      background: light-dark(white, #111111);\n"
      "      color: light-dark(black, #eeeeee);\n"
      "      margin: 3em;\n"
      "      font-size: 16px;\n"
      "      font-family: sans-serif;\n"
      "      line-height: 1.4em;\n"
      "    }\n"
      "    .main { max-width: 40em; }\n"
      "    p { margin-top: 1em; }\n"
      "    ul { margin-left: 1em; }\n"
      "    li { margin-top: 0.5em; }\n"
      "    kbd {\n"
      "      display: inline-block;\n"
      "      border: solid 1px light-dark(#999999, #666666);\n"
      "      padding: 1px 3px;\n"
      "    }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<div class=\"main\">\n"

      "<h1>Welcome to " PACKAGE_NAME "</h1>\n"

      "<p>Welcome to " PACKAGE_NAME " " VERSION ", a small and fast graphical web browser. To\n"
      "access the help click the question mark button <code><kbd>?</kbd></code> in the top\n"
      "right corner at any time. Here are some tips to get you started:</p>\n"

      "<ul>\n"
      "  <li>The main configuration file is at <code>~/.config/" PACKAGE_NAME "/" PACKAGE_NAME "rc</code>.</li>\n"
      "  <li>Most actions can also be done by using the <a href='about:keys'>keyboard</a>.</li>\n"
      "  <li>Cookies are <em>disabled by default</em>.</li>\n"
      "  <li>Several " PACKAGE_NAME " plugins are available.</li>\n"
      "</ul>\n"

      "<p>See more details in the\n"
      " <a href=\"https://walley.org/\">" PACKAGE_NAME " website</a>.</p>\n"

      "</div>\n"
      "</body>\n"
      "</html>\n");
   return s;
}

Dstr *About_about(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>about:about - " PACKAGE_NAME "</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body { margin: 3em; font-family: sans-serif; }\n"
      "    h1 { margin-top: 0; }\n"
      "    ul { margin-left: 1em; }\n"
      "    li { margin-top: 0.5em; }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>Supported about: URLs</h1>\n"
      "<ul>\n"
      "  <li><a href=\"about:about\">about:about</a> - This list</li>\n"
      "  <li><a href=\"about:" PACKAGE_NAME "\">about:" PACKAGE_NAME "</a> - " PACKAGE_NAME " version info</li>\n"
      "  <li><a href=\"about:settings\">about:settings</a> - Settings UI (change proxy etc.)</li>\n"
      "  <li><a href=\"about:config\">about:config</a> - Raw configuration values</li>\n"
      "  <li><a href=\"about:cache\">about:cache</a> - Cache statistics</li>\n"
      "  <li><a href=\"about:dicache\">about:dicache</a> - Dicache statistics</li>\n"
      "  <li><a href=\"about:splash\">about:splash</a> - Welcome page</li>\n"
      "  <li><a href=\"about:cookies\">about:cookies</a> - Stored cookies</li>\n"
      "</ul>\n"
      "</body>\n"
      "</html>\n");
   return s;
}

Dstr *About_dillo(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>about:" PACKAGE_NAME " - " PACKAGE_NAME " version info</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body { margin: 3em; font-family: sans-serif; }\n"
      "    h1 { margin-top: 0; }\n"
      "    p { margin-top: 1em; }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>" PACKAGE_NAME " " VERSION "</h1>\n"
      "<p>A small and fast graphical web browser.</p>\n"
      "<p>Copyright (C) 1999-2007 Jorge Arellano Cid <jcid@dillo.org></p>\n"
      "<p>Copyright (C) 2024-2025 Rodrigo Arias Mallo <rodarima@gmail.com></p>\n"
      "<p>This program is free software; you can redistribute it and/or modify\n"
      "it under the terms of the GNU General Public License as published by\n"
      "the Free Software Foundation; either version 3 of the License, or\n"
      "(at your option) any later version.</p>\n"
      "</body>\n"
      "</html>\n");
   return s;
}

Dstr *About_forbidden(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>403 Forbidden - " PACKAGE_NAME "</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body { margin: 3em; font-family: sans-serif; }\n"
      "    h1 { margin-top: 0; color: #cc0000; }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>403 Forbidden</h1>\n"
      "<p>Access to this resource is forbidden.</p>\n"
      "</body>\n"
      "</html>\n");
   return s;
}

Dstr *About_cookies(void)
{
   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>about:cookies - " PACKAGE_NAME "</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "  <style>\n"
      "    body { margin: 3em; font-family: sans-serif; }\n"
      "    h1 { margin-top: 0; }\n"
      "    table { border-collapse: collapse; }\n"
      "    th, td { border: 1px solid light-dark(#cccccc, #444444); "
      "padding: 4px 10px; text-align: left; vertical-align: top; }\n"
      "    th { background: light-dark(#f0f0f0, #1a1a1a); }\n"
      "  </style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>Stored cookies</h1>\n");

   dStr_append(s, "<table>\n<tr>\n");
   dStr_append(s, "<th>Name</th><th>Value</th><th>Domain</th>"
                  "<th>Path</th><th>Expires</th><th>Secure</th>\n");
   dStr_append(s, "</tr>\n");

   cookies_store_iterate(cookies_row_cb, s);

   dStr_append(s, "</table>\n");

   dStr_append(s,
      "</body>\n"
      "</html>\n");
   return s;
}

/* Callback for cookies_store_iterate() matching cookies_store_iter_cb */
static void cookies_row_cb(const char *domain, const char *path,
                          const char *name, const char *value,
                          bool_t host_only, bool_t secure,
                          bool_t session_only, time_t expires_at,
                          void *userdata)
{
   Dstr *s = (Dstr *)userdata;

   char expires[64];
   if (expires_at)
      snprintf(expires, sizeof(expires), "%ld", (long)expires_at);
   else
      strcpy(expires, "Session");

   dStr_append(s, "<tr>\n");
   dStr_append(s, "<td>");
   dStr_append(s, domain);
   dStr_append(s, "</td><td>");
   dStr_append(s, value);
   dStr_append(s, "</td><td>");
   dStr_append(s, domain);
   dStr_append(s, "</td><td>");
   dStr_append(s, path);
   dStr_append(s, "</td><td>");
   dStr_append(s, expires);
   dStr_append(s, "</td><td>");
   dStr_append(s, secure ? "Yes" : "No");
   dStr_append(s, "</td>\n</tr>\n");
}

/* --- about:config — raw configuration values --------------------------
 * All code for this page lives in this file (moved from cache.c) and
 * reads the settings through the unified Settings class: current values
 * from Settings::prefs(), defaults from a temporary DilloPrefs filled by
 * Settings::initDefaults(). */

/* Helper to format a setting value for display */
static const char *setting_str_bool(bool_t v) { return v ? "true" : "false"; }
static const char *setting_str_int(int32_t v) {
   static char buf[32];
   snprintf(buf, sizeof(buf), "%d", v);
   return buf;
}
static const char *setting_str_double(double v) {
   static char buf[32];
   snprintf(buf, sizeof(buf), "%.2f", v);
   return buf;
}
static const char *setting_str_color(int32_t v) {
   static char buf[32];
   if (v == -1) return "default";
   snprintf(buf, sizeof(buf), "#%06x", v & 0xffffff);
   return buf;
}
static const char *setting_str_string(const char *v) { return v ? v : ""; }
static const char *setting_str_url(const DilloUrl *v) { return v ? URL_STR(v) : ""; }
static const char *setting_str_geometry(const DilloPrefs *p) {
   static char buf[64];
   snprintf(buf, sizeof(buf), "%dx%d%+d%+d",
            p->width, p->height, p->xpos, p->ypos);
   return buf;
}

Dstr *About_config(void)
{
   const DilloPrefs *cur = Settings::prefs();
   DilloPrefs def;
   Settings::initDefaults(&def);

   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>About Config</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n"
      "<style>\n"
      "body { font-family: sans-serif; margin: 20px; "
      "background-color: light-dark(#ffffff, #111111); "
      "color: light-dark(#111111, #eeeeee); }\n"
      "table { border-collapse: collapse; width: 100%; }\n"
      "th, td { border: 1px solid light-dark(#cccccc, #555555); "
      "padding: 8px; text-align: left; }\n"
      "th { background: light-dark(#f0f0f0, #2a2a2a); }\n"
      "tr:nth-child(even) { background: light-dark(#f9f9f9, #1a1a1a); }\n"
      ".changed { font-weight: bold; color: light-dark(#cc0000, #ff6666); }\n"
      ".default { color: light-dark(#888888, #aaaaaa); font-size: 0.9em; }\n"
      ".category { background: light-dark(#e8e8e8, #333333); font-weight: bold; }\n"
      "a { color: light-dark(#0066cc, #88aaff); }\n"
      "</style>\n"
      "</head>\n"
      "<body>\n"
      "<h1>" PACKAGE_NAME " Config</h1>\n"
      "<p>Current configuration (bold = changed from default). "
      "Edit <a href=\"file:~/.config/vibedillo/vibedillorc\">~/.config/vibedillo/vibedillorc</a> to change settings.</p>\n"
      "<p>Version: " VERSION "</p>\n"
      "<table>\n"
      "<tr><th>Setting</th><th>Current Value</th><th>Default</th><th>Description</th></tr>\n");

   /* Geometry */
   dStr_append(s,
      "<tr class=\"category\"><td colspan=\"4\">Geometry & Window</td></tr>\n");
   {
      bool_t ch = cur->width != def.width || cur->height != def.height ||
                  cur->xpos != def.xpos || cur->ypos != def.ypos;
      dStr_sprintfa(s,
         "<tr%s><td>geometry</td><td%s>%s</td><td class=\"default\">%dx%d%+d%+d</td><td>Window size and position</td></tr>\n",
         ch ? " class=\"changed\"" : "",
         ch ? " class=\"changed\"" : "",
         setting_str_geometry(cur),
         def.width, def.height, def.xpos, def.ypos);
   }

   /* UI Settings */
   dStr_append(s,
      "<tr class=\"category\"><td colspan=\"4\">User Interface</td></tr>\n");

   #define ADD_BOOL(name, desc) \
      do { \
         bool_t ch = cur->name != def.name; \
         dStr_sprintfa(s, \
            "<tr%s><td>%s</td><td%s>%s</td><td class=\"default\">%s</td><td>%s</td></tr>\n", \
            ch ? " class=\"changed\"" : "", \
            #name, \
            ch ? " class=\"changed\"" : "", \
            setting_str_bool(cur->name), \
            setting_str_bool(def.name), \
            desc); \
      } while(0)

   #define ADD_INT(name, desc) \
      do { \
         bool_t ch = cur->name != def.name; \
         dStr_sprintfa(s, \
            "<tr%s><td>%s</td><td%s>%s</td><td class=\"default\">%d</td><td>%s</td></tr>\n", \
            ch ? " class=\"changed\"" : "", \
            #name, \
            ch ? " class=\"changed\"" : "", \
            setting_str_int(cur->name), \
            (int)def.name, \
            desc); \
      } while(0)

   #define ADD_DOUBLE(name, desc) \
      do { \
         bool_t ch = cur->name != def.name; \
         dStr_sprintfa(s, \
            "<tr%s><td>%s</td><td%s>%s</td><td class=\"default\">%.2f</td><td>%s</td></tr>\n", \
            ch ? " class=\"changed\"" : "", \
            #name, \
            ch ? " class=\"changed\"" : "", \
            setting_str_double(cur->name), \
            def.name, \
            desc); \
      } while(0)

   #define ADD_STRING(name, desc) \
      do { \
         bool_t ch = (!cur->name && !def.name) ? FALSE : \
                     (!cur->name || !def.name || \
                      strcmp(cur->name, def.name) != 0); \
         dStr_sprintfa(s, \
            "<tr%s><td>%s</td><td%s>%s</td><td class=\"default\">%s</td><td>%s</td></tr>\n", \
            ch ? " class=\"changed\"" : "", \
            #name, \
            ch ? " class=\"changed\"" : "", \
            setting_str_string(cur->name), \
            setting_str_string(def.name), \
            desc); \
      } while(0)

   #define ADD_COLOR(name, desc) \
      do { \
         bool_t ch = cur->name != def.name; \
         dStr_sprintfa(s, \
            "<tr%s><td>%s</td><td%s>%s</td><td class=\"default\">%s</td><td>%s</td></tr>\n", \
            ch ? " class=\"changed\"" : "", \
            #name, \
            ch ? " class=\"changed\"" : "", \
            setting_str_color(cur->name), \
            setting_str_color(def.name), \
            desc); \
      } while(0)

   #define ADD_URL(name, desc) \
      do { \
         const char *cs_ = cur->name ? URL_STR(cur->name) : ""; \
         const char *ds_ = def.name ? URL_STR(def.name) : ""; \
         bool_t ch = strcmp(cs_, ds_) != 0; \
         dStr_sprintfa(s, \
            "<tr%s><td>%s</td><td%s>%s</td><td class=\"default\">%s</td><td>%s</td></tr>\n", \
            ch ? " class=\"changed\"" : "", \
            #name, \
            ch ? " class=\"changed\"" : "", \
            setting_str_url(cur->name), \
            ds_, \
            desc); \
      } while(0)

   ADD_BOOL(show_back, "Show back button");
   ADD_BOOL(show_forw, "Show forward button");
   ADD_BOOL(show_home, "Show home button");
   ADD_BOOL(show_reload, "Show reload button");
   ADD_BOOL(show_save, "Show save button");
   ADD_BOOL(show_stop, "Show stop button");
   ADD_BOOL(show_bookmarks, "Show bookmarks button");
   ADD_BOOL(show_tools, "Show tools button");
   ADD_BOOL(show_filemenu, "Show file menu");
   ADD_BOOL(show_clear_url, "Show clear URL button");
   ADD_BOOL(show_url, "Show URL bar");
   ADD_BOOL(show_search, "Show search button");
   ADD_BOOL(show_help, "Show help button");
   ADD_BOOL(show_progress_box, "Show progress box");
   ADD_BOOL(show_quit_dialog, "Show quit confirmation dialog");
   ADD_BOOL(show_tooltip, "Show tooltips");
   ADD_BOOL(show_ui_tooltip, "Show UI tooltips");
   ADD_BOOL(show_msg, "Show messages");
   ADD_BOOL(show_extra_warnings, "Show extra warnings");
   ADD_BOOL(fullwindow_start, "Start in full-window mode");
   ADD_BOOL(small_icons, "Use small icons");
   ADD_BOOL(contrast_visited_color, "Contrast visited link color");
   ADD_BOOL(allow_white_bg, "Allow white background");
   ADD_INT(panel_size, "Panel size (0=tiny, 1=small, 2=medium)");
   ADD_STRING(theme, "UI theme");
   ADD_STRING(color_scheme, "Color scheme (light, dark, auto)");

   /* Colors */
   dStr_append(s,
      "<tr class=\"category\"><td colspan=\"4\">Colors</td></tr>\n");
   ADD_COLOR(bg_color, "Page background color");
   ADD_COLOR(white_bg_replacement, "White background replacement");
   ADD_COLOR(ui_button_highlight_color, "Button highlight");
   ADD_COLOR(ui_fg_color, "UI foreground");
   ADD_COLOR(ui_main_bg_color, "UI main background");
   ADD_COLOR(ui_selection_color, "Selection color");
   ADD_COLOR(ui_tab_active_bg_color, "Active tab background");
   ADD_COLOR(ui_tab_bg_color, "Tab background");
   ADD_COLOR(ui_tab_active_fg_color, "Active tab foreground");
   ADD_COLOR(ui_tab_fg_color, "Tab foreground");
   ADD_COLOR(ui_text_bg_color, "Text background");
   ADD_INT(ui_tab_height, "Tab height");

   /* Fonts */
   dStr_append(s,
      "<tr class=\"category\"><td colspan=\"4\">Fonts</td></tr>\n");
   ADD_STRING(font_serif, "Serif font");
   ADD_STRING(font_sans_serif, "Sans-serif font");
   ADD_STRING(font_monospace, "Monospace font");
   ADD_STRING(font_cursive, "Cursive font");
   ADD_STRING(font_fantasy, "Fantasy font");
   ADD_DOUBLE(font_factor, "Font size factor");
   ADD_INT(font_min_size, "Minimum font size");
   ADD_INT(font_max_size, "Maximum font size");

   /* Network */
   dStr_append(s,
      "<tr class=\"category\"><td colspan=\"4\">Network</td></tr>\n");
   ADD_STRING(http_user_agent, "User agent string");
   ADD_STRING(http_language, "HTTP language");
   ADD_URL(http_proxy, "HTTP proxy URL");
   ADD_STRING(http_proxyuser, "Proxy user:pass");
   ADD_BOOL(http_persistent_conns, "Persistent HTTP connections");
   ADD_INT(http_max_conns, "Max concurrent connections");
   ADD_BOOL(http_strict_transport_security, "Strict transport security (HSTS)");
   ADD_BOOL(http_force_https, "Force HTTPS");
   ADD_BOOL(https_first, "HTTPS-first (upgrade scheme-less URLs)");
   ADD_STRING(http_referer, "Referer policy");
   ADD_STRING(no_proxy, "No-proxy hosts");

   /* Behavior */
   dStr_append(s,
      "<tr class=\"category\"><td colspan=\"4\">Behavior</td></tr>\n");
   ADD_BOOL(load_images, "Load images");
   ADD_BOOL(load_background_images, "Load background images");
   ADD_BOOL(load_stylesheets, "Load stylesheets");
   ADD_BOOL(parse_embedded_css, "Parse embedded CSS");
   ADD_STRING(ignore_image_formats, "Ignore image formats");
   ADD_BOOL(mark_unloaded_images, "Mark unloaded images");
   ADD_BOOL(limit_text_width, "Limit text width");
   ADD_BOOL(adjust_min_width, "Adjust minimum width");
   ADD_BOOL(adjust_table_min_width, "Adjust table minimum width");
   ADD_BOOL(middle_click_drags_page, "Middle-click drags page");
   ADD_BOOL(middle_click_opens_new_tab, "Middle-click opens new tab");
   ADD_BOOL(right_click_closes_tab, "Right-click closes tab");
   ADD_BOOL(scroll_switches_tabs, "Scroll wheel switches tabs");
   ADD_BOOL(scroll_switches_tabs_reverse, "Reverse tab scroll direction");
   ADD_BOOL(enterpress_forces_submit, "Enter forces form submit");
   ADD_BOOL(focus_new_tab, "Focus new tab");
   ADD_BOOL(show_quit_dialog, "Show quit dialog");
   ADD_INT(scroll_step, "Scroll step (pixels)");
   ADD_INT(scroll_page_overlap, "Page scroll overlap (pixels)");
   ADD_BOOL(scrollbar_on_left, "Scrollbar on left");
   ADD_BOOL(scrollbar_page_mode, "Scrollbar page mode");
   ADD_DOUBLE(zoom_factor, "Default zoom factor");

   /* Advanced */
   dStr_append(s,
      "<tr class=\"category\"><td colspan=\"4\">Advanced</td></tr>\n");
   ADD_URL(home, "Home page");
   ADD_URL(start_page, "Start page");
   ADD_URL(new_tab_page, "New tab page");
   ADD_STRING(save_dir, "Save directory");
   ADD_BOOL(trace_http, "Trace HTTP");
   ADD_BOOL(buffered_drawing, "Buffered drawing");
   ADD_INT(buffered_drawing, "Buffered drawing level");
   ADD_INT(stretchability_factor, "Stretchability factor");
   ADD_INT(penalty_hyphen, "Hyphen penalty");
   ADD_INT(penalty_hyphen_2, "Hyphen penalty 2");
   ADD_INT(penalty_em_dash_left, "Em-dash left penalty");
   ADD_INT(penalty_em_dash_right, "Em-dash right penalty");
   ADD_INT(penalty_em_dash_right_2, "Em-dash right penalty 2");

   dStr_append(s,
      "</table>\n"
      "</body>\n"
      "</html>\n");

   Settings::freePrefs(&def);
   _MSG("About_config: page generated from Settings\n");
   return s;
}

/* --- about:settings — friendly, form-based settings UI -----------------
 * Also lives in this file (moved from cache.c); reads and writes the
 * settings through the unified Settings class. While the legacy prefs
 * store still exists, the three form fields are mirrored into it too so
 * the running app (which still reads prefs) picks up the change. */

/* Append HTML-escaped text to a Dstr */
static void about_html_escape(Dstr *s, const char *text)
{
   if (!text)
      return;
   for (; *text; text++) {
      switch (*text) {
      case '&': dStr_append(s, "&amp;"); break;
      case '<': dStr_append(s, "&lt;"); break;
      case '>': dStr_append(s, "&gt;"); break;
      case '"': dStr_append(s, "&quot;"); break;
      default:  dStr_append_c(s, *text);
      }
   }
}

/* Shared stylesheet for the settings UI (adapts via light-dark()) */
static const char *settings_css =
   "<style>\n"
   "body { font-family: sans-serif; margin: 0; "
   "background-color: light-dark(#ffffff, #111111); "
   "color: light-dark(#111111, #eeeeee); }\n"
   "table.layout { width: 100%; border-collapse: collapse; }\n"
   "td.menu { width: 160px; vertical-align: top; padding: 12px; "
   "background: light-dark(#f0f0f0, #1a1a1a); "
   "border-right: 1px solid light-dark(#cccccc, #444444); }\n"
   "td.content { vertical-align: top; padding: 16px; }\n"
   "td.menu a { display: block; padding: 6px 8px; text-decoration: none; "
   "color: light-dark(#0066cc, #88aaff); }\n"
   "td.menu a.selected { background: light-dark(#d0d0d0, #333333); "
   "font-weight: bold; color: light-dark(#111111, #eeeeee); }\n"
   "h1 { font-size: 1.3em; margin-top: 0; }\n"
   "table.form td { padding: 4px 8px 4px 0; }\n"
   "input.text { width: 320px; }\n"
   "a { color: light-dark(#0066cc, #88aaff); }\n"
   "</style>\n";

/* Build one section of the settings page: "networking", "home" or "theme". */
static Dstr *about_settings_page_section(const char *section)
{
   const DilloPrefs *cur = Settings::prefs();
   bool home = (strcmp(section, "home") == 0);
   bool theme = (strcmp(section, "theme") == 0);

   Dstr *s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>" PACKAGE_NAME " Settings</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n");
   dStr_append(s, settings_css);
   dStr_sprintfa(s,
      "</head>\n"
      "<body>\n"
      "<table class=\"layout\"><tr>\n"
      "<td class=\"menu\">\n"
      "  <a%s href=\"about:settings\">Networking</a>\n"
      "  <a%s href=\"about:settings/home\">Home &amp; Startup</a>\n"
      "  <a%s href=\"about:settings/theme\">Theme</a>\n"
      "</td>\n"
      "<td class=\"content\">\n",
      (home || theme) ? "" : " class=\"selected\"",
      home ? " class=\"selected\"" : "",
      theme ? " class=\"selected\"" : "");

   /* One form, one Apply button per section: GET submit encodes all
    * fields into about:settings/apply?... and the handler applies every
    * pair. */
   dStr_append(s, "<form action=\"about:settings/apply\" method=\"get\">\n");

   if (theme) {
      const char *scheme = cur->color_scheme ? cur->color_scheme : "auto";
      bool dark = (dStrAsciiCasecmp(scheme, "dark") == 0);
      bool light = (dStrAsciiCasecmp(scheme, "light") == 0);
      bool automatic = (!dark && !light);
      dStr_append(s,
         "<h1>Theme</h1>\n"
         "<p>Choose the color scheme used for web pages and internal pages.</p>\n"
         "<table class=\"form\">\n");
      dStr_sprintfa(s,
         "<tr><td><input type=\"radio\" name=\"color_scheme\" value=\"auto\"%s>"
         " Auto (follow system theme)</td></tr>\n"
         "<tr><td><input type=\"radio\" name=\"color_scheme\" value=\"light\"%s>"
         " Light</td></tr>\n"
         "<tr><td><input type=\"radio\" name=\"color_scheme\" value=\"dark\"%s>"
         " Dark</td></tr>\n",
         automatic ? " checked" : "",
         light ? " checked" : "",
         dark ? " checked" : "");
      dStr_append(s,
         "<tr><td>Reload pages to apply the selected theme to content "
         "that is already open.</td></tr>\n");
   } else if (!home) {
      const char *hp = cur->http_proxy ? URL_STR(cur->http_proxy) : "";
      const char *hpu = cur->http_proxyuser ? cur->http_proxyuser : "";
      const char *np = cur->no_proxy ? cur->no_proxy : "";
      dStr_append(s,
         "<h1>Networking</h1>\n"
         "<table class=\"form\">\n"
         "<tr><td>HTTP proxy:</td><td>"
         "<input class=\"text\" type=\"text\" name=\"http_proxy\" value=\"");
      about_html_escape(s, hp);
      dStr_append(s, "\"></td></tr>\n"
         "<tr><td>Proxy user:pass:</td><td>"
         "<input class=\"text\" type=\"text\" name=\"http_proxyuser\" value=\"");
      about_html_escape(s, hpu);
      dStr_append(s, "\"></td></tr>\n"
         "<tr><td>No-proxy hosts:</td><td>"
         "<input class=\"text\" type=\"text\" name=\"no_proxy\" value=\"");
      about_html_escape(s, np);
      dStr_append(s, "\"></td></tr>\n");
      /* hidden false + checkbox yes: when checked both are sent and
       * the later (yes) wins; when unchecked only false is sent */
      dStr_sprintfa(s,
         "<tr><td>HTTPS-first:</td><td>"
         "<input type=\"hidden\" name=\"https_first\" value=\"false\">"
         "<input type=\"checkbox\" name=\"https_first\" value=\"yes\"%s>"
         "</td></tr>\n",
         cur->https_first ? " checked" : "");
   } else {
      const char *home_url = cur->home ? URL_STR(cur->home) : "";
      const char *start_url = cur->start_page ? URL_STR(cur->start_page) : "";
      const char *newtab_url = cur->new_tab_page ? URL_STR(cur->new_tab_page) : "";
      dStr_append(s,
         "<h1>Home &amp; Startup</h1>\n"
         "<table class=\"form\">\n"
         "<tr><td>Home page:</td><td>"
         "<input class=\"text\" type=\"text\" name=\"home\" value=\"");
      about_html_escape(s, home_url);
      dStr_append(s, "\"></td></tr>\n"
         "<tr><td>Start page:</td><td>"
         "<input class=\"text\" type=\"text\" name=\"start_page\" value=\"");
      about_html_escape(s, start_url);
      dStr_append(s, "\"></td></tr>\n"
         "<tr><td>New tab page:</td><td>"
         "<input class=\"text\" type=\"text\" name=\"new_tab_page\" value=\"");
      about_html_escape(s, newtab_url);
      /* hidden false + checkbox yes: when checked both are sent and
       * the later (yes) wins; when unchecked only false is sent */
      dStr_sprintfa(s, "\"></td></tr>\n"
         "<tr><td>Start in full-window mode:</td><td>"
         "<input type=\"hidden\" name=\"fullwindow_start\" value=\"false\">"
         "<input type=\"checkbox\" name=\"fullwindow_start\" value=\"yes\"%s>"
         "</td></tr>\n",
         cur->fullwindow_start ? " checked" : "");
   }

   dStr_append(s,
      "</table>\n"
      "<p><input type=\"submit\" value=\"Apply\"></p>\n"
      "</form>\n"
      "<p>Raw configuration values: <a href=\"about:config\">about:config</a></p>\n"
      "</td>\n"
      "</tr></table>\n"
      "</body>\n"
      "</html>\n");
   _MSG("About_settings_page: section '%s' generated from Settings\n", section);
   return s;
}

Dstr *About_settings_page(void)
{
   return about_settings_page_section("networking");
}

/* about:settings/home — the "Home & Startup" section */
Dstr *About_settings_page_home(void)
{
   return about_settings_page_section("home");
}

/* about:settings/theme — light/dark/automatic color scheme */
Dstr *About_settings_page_theme(void)
{
   return about_settings_page_section("theme");
}

/* Refresh the runtime color scheme after changing it in about:settings.
 * The explicit choices are immediate. Auto uses the desktop preference
 * already detected at startup, or dark if none was available. */
static void about_settings_update_color_scheme(void)
{
   const char *scheme = prefs.color_scheme ? prefs.color_scheme : "auto";

   if (dStrAsciiCasecmp(scheme, "dark") == 0) {
      prefs.effective_color_scheme = 2;
   } else if (dStrAsciiCasecmp(scheme, "light") == 0) {
      prefs.effective_color_scheme = 1;
   } else if (prefs.detected_desktop_theme == 1 ||
              prefs.detected_desktop_theme == 2) {
      prefs.effective_color_scheme = prefs.detected_desktop_theme;
   } else {
      prefs.effective_color_scheme = 2;
   }
   _MSG("About_settings: color_scheme=%s, effective=%s\n", scheme,
        prefs.effective_color_scheme == 1 ? "light" : "dark");
}

/* Apply settings submitted from the about:settings form (GET query):
 * update Settings::data, persist into the vibedillorc via
 * Settings::writeValue(), and mirror the form fields into the legacy
 * prefs store while it still exists. */
Dstr *About_settings_apply(const DilloUrl *url)
{
   Dstr *s;
   const char *query = URL_QUERY(url);
   char *qcopy, *saveptr = NULL, *pair;
   int changed = 0;

   if (query && *query) {
      qcopy = dStrdup(query);
      for (pair = strtok_r(qcopy, "&", &saveptr); pair;
           pair = strtok_r(NULL, "&", &saveptr)) {
         char *eq = strchr(pair, '=');
         char *name, *value, *p, *dname, *dvalue;

         if (!eq)
            continue;
         *eq = '\0';
         name = pair;
         value = eq + 1;
         /* form url-encoding uses '+' for space */
         for (p = value; *p; p++)
            if (*p == '+')
               *p = ' ';
         dname = a_Url_decode_hex_str(name);
         dvalue = a_Url_decode_hex_str(value);
         if (dname && dvalue) {
            if (Settings::setValue(dname, dvalue) == 0) {
               Settings::writeValue(dname, dvalue);
               /* mirror into the legacy store (coexistence phase) */
               if (strcmp(dname, "http_proxy") == 0) {
                  a_Url_free(prefs.http_proxy);
                  prefs.http_proxy = dvalue[0] ? a_Url_new(dvalue, NULL) : NULL;
               } else if (strcmp(dname, "http_proxyuser") == 0) {
                  dFree(prefs.http_proxyuser);
                  prefs.http_proxyuser = dStrdup(dvalue);
               } else if (strcmp(dname, "no_proxy") == 0) {
                  dFree(prefs.no_proxy);
                  prefs.no_proxy = dStrdup(dvalue);
               } else if (strcmp(dname, "color_scheme") == 0) {
                  dFree(prefs.color_scheme);
                  prefs.color_scheme = dStrdup(dvalue);
                  about_settings_update_color_scheme();
               } else if (strcmp(dname, "https_first") == 0) {
                  /* mirror into the legacy store (already parsed
                   * by Settings::setValue into Settings::data) */
                  prefs.https_first = Settings::data.https_first;
               }
               changed++;
               _MSG("About_settings_apply: %s=%s applied via Settings\n",
                    dname, dvalue);
            }
         }
         dFree(dname);
         dFree(dvalue);
      }
      dFree(qcopy);
   }

   s = dStr_new(
      "<!DOCTYPE HTML>\n"
      "<html>\n"
      "<head>\n"
      "  <title>" PACKAGE_NAME " Settings</title>\n"
      "  <meta name=\"color-scheme\" content=\"dark light\">\n");
   dStr_append(s, settings_css);
   dStr_sprintfa(s,
      "</head>\n"
      "<body>\n"
      "<h1>Settings saved</h1>\n"
      "<p>%d setting(s) updated and written to "
      "<code>~/.config/vibedillo/vibedillorc</code>.</p>\n"
      "<p><a href=\"about:settings\">Back to settings</a></p>\n"
      "</body>\n"
      "</html>\n", changed);
   return s;
}

/**
 * \brief Dispatch about: URLs to their handlers
 *
 * Routes about:* URLs to the appropriate content generator and injects
 * the result into the cache entry as text/html.
 */
int proto_about_dispatcher(CacheEntry_t *entry, DilloWeb *web)
{
   Dstr *s = NULL;
   const char *path = URL_PATH(entry->Url);

   if (strcmp(path, "cache") == 0) {
      s = Cache_stats();
   } else if (strcmp(path, "dicache") == 0) {
      s = a_Dicache_stats();
   } else if (strcmp(path, "about") == 0) {
      s = About_about();
   } else if (strcmp(path, PACKAGE_NAME) == 0) {
      s = About_dillo();
   } else if (strcmp(path, "config") == 0) {
      s = About_config();
   } else if (strcmp(path, "settings") == 0) {
      s = About_settings_page();
   } else if (strcmp(path, "settings/home") == 0) {
      s = About_settings_page_home();
   } else if (strcmp(path, "settings/theme") == 0) {
      s = About_settings_page_theme();
   } else if (strcmp(path, "settings/apply") == 0) {
      s = About_settings_apply(entry->Url);
   } else if (strcmp(path, "splash") == 0) {
      s = About_splash();
   } else if (strcmp(path, "forbidden") == 0) {
      s = About_forbidden();
   } else if (strcmp(path, "cookies") == 0) {
      s = About_cookies();
   }

   if (s != NULL) {
      a_Cache_entry_inject(entry->Url, s->str, s->len,
            CA_GotHeader | CA_GotLength);
      /* Ensure text/html content type so the HTML parser is invoked */
      a_Cache_set_content_type(entry->Url, "text/html", "h");
      dStr_free(s, 1);
   }

   return 0;
}

#ifdef __cplusplus
}
#endif