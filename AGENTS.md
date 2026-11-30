# AGENTS.md - Vibedillo Browser

## Project Overview
Vibedillo is a fork of Dillo 3.x - a lightweight, fast web browser written in C++ using FLTK.

### Key Changes from Dillo
- **Package name**: `vibedillo` (was `dillo`)
- **Config dir**: `~/.config/vibedillo` (XDG standard, was `~/.dillo`)
- **Config file**: `vibedillorc` (was `dillorc`)
- **Version**: 3.3.4
- **Window title**: "vibedillo:" (was "Dillo:")

## Major Features Implemented

1. **CSS Grid Layout** - Full support:
   - `display: grid`, `grid-template-columns/rows`, `grid-column/row`, `grid-gap`
   - Named lines, `minmax()`, `repeat()`, `fr` units
   - Negative line numbers, auto-placement algorithm

2. **Dark Mode** - Complete implementation:
   - Config option `color_scheme` in vibedillorc (`auto`/`light`/`dark`)
   - `<meta name="color-scheme" content="dark light">` parsing in `html.cc`
Do NOT change user config, ask user if you need change

3. **about: protocol** - Complete implementation:
   - Supported URLs: `about:about`, `about:vibedillo`, `about:settings`, `about:config`, `about:cache`, `about:dicache`, `about:splash`, `about:cookies`
   - `about:settings/apply` - form handler for settings
   - Implemented in `src/cache.c`:
     - `a_Cache_open_url()` detects `about:` scheme and marks as internal
     - `Cache_internal_url()` dispatches to handlers based on URL path
     - Various `About_*()` functions generate HTML content:
       - `About_splash()` - welcome page
       - `About_about()` - lists all about: URLs
       - `About_dillo()` - version info
       - `About_config()` - raw config values
       - `About_settings_page()` - settings UI with form
       - `About_settings_apply()` - form handler
       - `About_cookies()` - stored cookies list
       - `Cache_stats()` / `a_Dicache_stats()` - statistics
   - Generated HTML injected via `a_Cache_entry_inject()` with `text/html` type
   - No DPI plugin needed - handled internally

4. **file: protocol** - Complete implementation (no DPI daemon needed):
   - Implemented in `src/IO/file.c`:
     - Handles `file:` URLs directly without dpid daemon
     - Supports directory listings with HTML output
     - Supports file downloads with proper MIME types
     - Handles tilde expansion (`~/path`)
     - Supports percent-encoded paths
     - Proper Content-Type detection based on file extension
   - `src/capi.c`: Handles `file:` scheme without dpid
     - Treats `file:` as internal protocol (like `about:`)
     - Creates CCC chains directly to file handler
     - Bypasses dpid entirely for `file:` URLs
   - `src/IO/Makefile.am`: Added `file.c` to build

5. **All dillo references renamed** to vibedillo in strings/UI

## Key Source Locations

| Feature | Files |
|---------|-------|
| **User Agent Stylesheet / Dark Mode CSS** | `src/styleengine.cc` - `StyleEngine::init()` |
| **Meta tag parsing (color-scheme)** | `src/html.cc` - `Html_tag_open_meta()` |
| **Body/Layout dark background** | `src/html.cc` - `Html_tag_open_body()` |
| **Color scheme state** | `src/html_common.hh` - `DilloHtmlState.color_scheme` |
| **Media query evaluation** | `src/cssparser.cc` - `parseMediaExpression()` (prefers-color-scheme) |
| **Config option (color_scheme)** | `src/prefs.h`, `src/prefs.c`, `src/prefsparser.cc` |
| **Config directory (XDG)** | `src/paths.cc`, `src/paths.hh` |
| **Version / Package name** | `configure.ac` |
| **about: protocol handlers** | `src/cache.c` - `Cache_internal_url()`, `About_*()` functions |
| **about: URL detection** | `src/capi.c` - `a_Capi_open_url()` |
| **file: protocol handler** | `src/IO/file.c` - file: protocol implementation |
| **file: URL detection** | `src/capi.c` - `a_Capi_open_url()` |
| **Documentation** | `doc/user_help.html`, `doc/install.md`, `doc/vibedillo.1.in` |

## Build

```bash
cd /home/walley/git/vibedillo
./configure && make
```


Options: `auto` (default), `light`, `dark`

## Architecture Notes

- **Style Engine**: Parses user agent, user, and author stylesheets with cascade
- **CSS Parser**: Handles @media rules, media queries, selectors, properties
- **HTML Parser**: Tokenizes HTML, builds DOM, handles meta tags
- **Layout Engine**: `dw::core::Layout` (in `../dw/libDw-core.a`) - handles box model, grid, flexbox
- **Rendering**: Cairo-based via FLTK widgets
- **about: protocol**: Internal URL scheme handled entirely in cache module - no DPI plugin needed. URL detected in `capi.c` by scheme, marked as internal, routed to `Cache_internal_url()` in `cache.c` which generates HTML content and injects into cache entry with `text/html` type for HTML parser processing.
- **file: protocol**: Internal URL scheme handled in `src/IO/file.c` - no DPI plugin needed. URL detected in `capi.c` by scheme, routed directly to file handler in `src/IO/file.c` which serves files and directory listings with proper MIME types.
- **Debug output**: Set `VIBEDILLO_DEBUG=1` environment variable to enable debug output (`_MSG()`, `MSG()`, `DBG()` macros). Controlled by `vibedillo_debug_enabled` in `src/prefs.c` and checked in `src/msg.h`.
