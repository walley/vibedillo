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
   - Implemented in `src/proto_about.cc` / `src/proto_about.h`:
     - `a_Cache_open_url()` in `src/cache.c` detects `about:` scheme and calls `proto_about_dispatcher()`
     - `proto_about_dispatcher()` in `src/proto_about.cc` routes by URL path to handlers
     - Content generators in `src/proto_about.cc` (all read/write settings via the `Settings` class, `src/settings.hh`):
       - `About_splash()` - welcome page (normal about: page, not special-cased)
       - `About_about()` - lists all about: URLs
       - `About_dillo()` - version info
       - `About_forbidden()` - 403 page
       - `About_cookies()` - stored cookies list
       - `About_config()` - raw config values (defaults via `Settings::initDefaults()`)
       - `About_settings_page()` / `About_settings_page_home()` - settings UI sections (Networking, Home & Startup; one form + one Apply per section) + `About_settings_apply()` form handler (persist via `Settings::writeValue()`)
     - Only the cache statistics stay outside: `Cache_stats()` in `src/cache.c`, `a_Dicache_stats()` in `src/dicache.c`
   - Generated HTML injected via `a_Cache_entry_inject()` with `text/html` type
   - No DPI plugin needed - handled internally

4. **file: protocol** - Complete implementation (no DPI plugin needed):
   - Implemented in `src/IO/file.c` as `a_File_inject_url()`:
     - Handles `file:` URLs directly without dpid daemon
     - Supports directory listings with HTML output
     - Supports file reads with proper MIME types
     - Handles tilde expansion (`~/path`)
     - Supports percent-encoded paths
     - Proper Content-Type detection based on file extension
   - `src/capi.c`: `a_Capi_open_url()` handles `file:` scheme in-process
     - `Capi_url_uses_dpi()` excludes `file:` from DPI routing
     - Calls `a_File_inject_url()` which reads the file and injects into cache
     - Bypasses dpid entirely for `file:` URLs
   - `src/IO/Makefile.am`: `file.c` in `libDiof_a_SOURCES`
   - `file.dpi` plugin removed from `dpi/Makefile.am` and `dpid/dpidrc.in`

5. **All dillo references renamed** to vibedillo in strings/UI

## Key Source Locations

| Feature | Files |
|---------|-------|
| **User Agent Stylesheet / Dark Mode CSS** | `src/styleengine.cc` - `StyleEngine::init()` |
| **Word style derivation (inline borders, table-cell exclusion)** | `src/styleengine.cc` - `StyleEngine::computeWordStyle()` |
| **Meta tag parsing (color-scheme)** | `src/html.cc` - `Html_tag_open_meta()` |
| **Body/Layout dark background** | `src/html.cc` - `Html_tag_open_body()` |
| **Color scheme state** | `src/html_common.hh` - `DilloHtmlState.color_scheme` |
| **Media query evaluation** | `src/cssparser.cc` - `parseMediaExpression()` (prefers-color-scheme) |
| **Config option (color_scheme)** | `src/prefs.h`, `src/prefs.c`, `src/prefsparser.cc` |
| **Unified settings handler** (coexists with legacy `prefs`/`PrefsParser` until removal; holds all settings, loading/parsing/access/change/persistence) | `src/settings.hh`, `src/settings.cc` — class `Settings`, public header, use via `#include "settings.hh"`; called from `src/dillo.cc` |
| **Config directory (XDG)** | `src/paths.cc`, `src/paths.hh` |
| **Version / Package name** | `configure.ac` |
| **about: protocol dispatcher** | `src/proto_about.cc` - `proto_about_dispatcher()` |
| **about: simple handlers** | `src/proto_about.cc` - `About_splash()`, `About_about()`, `About_dillo()`, `About_forbidden()`, `About_cookies()` |
| **about:config handler** | `src/proto_about.cc` - `About_config()`; all page code lives there and reads settings via the `Settings` class (`src/settings.hh`), defaults via `Settings::initDefaults()` |
| **about: cache stats** | `src/cache.c` (`Cache_stats()`), `src/dicache.c` (`a_Dicache_stats()`) — intentionally kept where the cache internals live |
| **Control socket / vibedilloc** | removed — no remote-control socket, no `vibedilloc` client |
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

- **Style Engine**: Parses user agent, user, and author stylesheets with cascade. `computeWordStyle()` derives word (inline text) styles from element styles: borders propagate to words only for genuinely inline elements — HTML table-internal tags (table/tr/td/th, which default to `display:inline` since tables are tag-driven) are excluded so a bordered cell draws one box via the cell widget, not a box per word. CSS `:hover` on links is applied link-wide (all words sharing `x_link`) in `dw/textblock.cc` (`applyHoverToLink()`).
- **CSS Parser**: Handles @media rules, media queries, selectors, properties
- **HTML Parser**: Tokenizes HTML, builds DOM, handles meta tags
- **Layout Engine**: `dw::core::Layout` (in `../dw/libDw-core.a`) - handles box model, grid, flexbox
- **Rendering**: Cairo-based via FLTK widgets
- **about: protocol**: Internal URL scheme - no DPI plugin needed. URL detected in `capi.c` by scheme, marked as internal in `a_Cache_open_url()` (`cache.c`), routed to `proto_about_dispatcher()` in `src/proto_about.cc` which dispatches by path to content generators (all in `proto_about.cc`, plus cache stats in `cache.c`/`dicache.c`) and injects HTML into cache entry with `text/html` type for HTML parser processing.
- **file: protocol**: Internal URL scheme handled in-process - no DPI plugin needed. `Capi_url_uses_dpi()` in `capi.c` excludes `file:`, then `a_Capi_open_url()` calls `a_File_inject_url()` in `src/IO/file.c` which reads the local file/directory and injects content into cache with proper MIME type. The old `file.dpi` plugin is no longer needed.
- **Debug output** (IMPORTANT convention — keep as much debug output as possible, do NOT remove debug prints): Set `VIBEDILLO_DEBUG` environment variable to enable debug output (levels: `1`=normal, `2`=verbose). `_MSG()`/`_MSG_WARN()`/`_MSG_HTTP()` (level 1) and `_MSG_VERBOSE()` (level 2) are kept in the code and gated at runtime on `VIBEDILLO_DEBUG` (self-contained `getenv()` check in `src/msg.h` and `lout/msg.h`, so no extra link dependencies); `DBG()`/`DBG_VERBOSE()` use `vibedillo_debug_enabled` in `src/prefs.c`. Policy: add debug prints liberally — structural events (widget creation, layout passes, CSS property application, HTML wiring decisions) go to level 1 (`_MSG`), while only EXCESSIVE prints (per-item/per-word/per-pixel/mouse-move spam, repeated per-element property dumps) go to level 2 (`_MSG_VERBOSE`). Never delete existing debug prints when refactoring; at most demote spammy ones from `_MSG` to `_MSG_VERBOSE`. Note: enabling `_MSG` can expose latent NULL derefs inside debug prints themselves (e.g. `a_Image_unref()` was fixed to check for NULL first). Also beware side effects inside macro arguments: `MAX(a,b)` from `dlib/dlib.h` may evaluate `b` twice — never put `idx++` inside `MAX(...)`.
