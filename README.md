# vibedillo

vibedillo is a lightweight graphical web browser forked from
[Dillo](https://dillo-browser.org/): fast, small footprint, and developed
with a focus on personal security and privacy. It is built with the
[FLTK](https://www.fltk.org/) GUI toolkit and renders pages with its own
layout engine — no JavaScript.

Current release: **4.0.0** (see [NEWS](NEWS) for what changed).

![vibedillo rendering its own GitHub repository page](doc/screenshot-github.png)

*Above: vibedillo rendering its own repository page on GitHub.*

## More screenshots

| [news.com](https://www.cnet.com/news/) (CNET) | [linux.com](https://linux.com/) |
|---|---|
| ![news.com rendered in vibedillo](doc/screenshot-news.png) | ![linux.com rendered in vibedillo](doc/screenshot-linux.png) |

The [Dillo website](https://dillo-browser.org/) rendered in vibedillo:
[doc/vibedillo.png](doc/vibedillo.png)

## What this fork adds

On top of upstream Dillo, vibedillo has grown:

- **CSS Grid and Flexbox** layout, `border-radius` (including per-corner
  radii), `opacity`, `visibility`, `box-sizing`
- **CSS custom properties** (`var()` with fallbacks and chained references),
  `calc()`, media queries including `prefers-color-scheme`
- **Dark mode**: `color_scheme` setting plus `<meta name="color-scheme">`
  support
- **Internal `about:` protocol** (`about:config`, `about:settings`,
  `about:cache`, `about:cookies`, ...) — no DPI plugin needed
- **Internal `file:` protocol** handler with directory listings
- **SVG rendering on [lunasvg](https://github.com/sammycage/lunasvg)** —
  shapes, images, patterns, masks and text; external images loaded
  asynchronously; `currentColor` resolution
- **Internal `bookmarks:` protocol** with a Bookmarks menu — no DPI
  plugin needed
- **`<canvas>`** as a replaced element (fallback content is not rendered)
- **`:hover` styles** including descendant propagation
  (`.container:hover .child`), SVG `currentColor` icon re-tinting on
  hover, unified settings handler with XDG config paths, and many
  rendering fixes for real-world sites
  (GitHub, root.cz, CNET/news.com, linux.com, linuxfoundation.org,
  walley.org)

See [ChangeLog](ChangeLog) for the full list of changes.

## Origin

Cloned from <https://github.com/dillo-browser/dillo>, detached, with patches
from <https://git.dillo-browser.org/dillo/> applied; development then
continued in this fork. Dillo is free software licensed under the GPLv3.

## Install

Follow the [installation guide](doc/install.md), or clone the latest version
directly:

- <https://github.com/walley/vibedillo>
