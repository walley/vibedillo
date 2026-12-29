/*
 * File: html.cc
 *
 * Copyright (C) 2005-2007 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright (C) 2024-2026 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

/** @file
 * Dillo HTML parsing routines
 */

/*-----------------------------------------------------------------------------
 * Includes
 *---------------------------------------------------------------------------*/
#include <string.h>     /* for memcpy and memmove */
#include <stdlib.h>
#include <stdio.h>      /* for sprintf */
#include <errno.h>
#include <string>
#include <vector>

#include "bw.h"         /* for BrowserWindow */
#include "msg.h"
#include "binaryconst.h"
#include "colors.h"
#include "html_charrefs.h"
#include "utf8.hh"
#include "dlib/dlib.h"  /* dIsxdigit */

#include "misc.h"
#include "uicmd.hh"
#include "history.h"
#include "menu.hh"
#include "settings.hh"
#include "capi.h"
#include "proto_data.hh"
#include "html.hh"
#include "html_common.hh"
#include "form.hh"
#include "table.hh"

#include "dw/textblock.hh"
#include "dw/bullet.hh"
#include "dw/listitem.hh"
#include "dw/image.hh"
#include "dw/ruler.hh"
#include "dw/table.hh"
#include "dw/simpletablecell.hh"
#include "dw/flex.hh"
#include "dsvg.h"
#include "imgbuf.hh"

/*-----------------------------------------------------------------------------
 * Defines
 *---------------------------------------------------------------------------*/

/* Define to 1 to ignore white space immediately after an open tag,
 * and immediately before a close tag. */
#define SGML_SPCDEL 0

#define TAB_SIZE 8

/*-----------------------------------------------------------------------------
 * Name spaces
 *---------------------------------------------------------------------------*/
using namespace lout;
using namespace dw;
using namespace dw::core;
using namespace dw::core::ui;
using namespace dw::core::style;

/*-----------------------------------------------------------------------------
 * Typedefs
 *---------------------------------------------------------------------------*/
class DilloHtml;
typedef void (*TagOpenFunct) (DilloHtml *html, const char *tag, int tagsize);
typedef void (*TagCloseFunct) (DilloHtml *html);

typedef enum {
   SEEK_ATTR_START,
   MATCH_ATTR_NAME,
   SEEK_TOKEN_START,
   SEEK_VALUE_START,
   SKIP_VALUE,
   GET_VALUE,
   FINISHED
} DilloHtmlTagParsingState;

typedef enum {
   HTML_LeftTrim      = 1 << 0,
   HTML_RightTrim     = 1 << 1,
   HTML_ParseEntities = 1 << 2
} DilloHtmlTagParsingFlags;


/*
 * Exported function with C linkage.
 */
extern "C" {
void *a_Html_text(const char *type, void *P, CA_Callback_t *Call,void **Data);
}

/* Forward declaration: used by Html_process_word() (defined above the
 * grid helpers) for anonymous grid items. */
static void Html_grid_ensure_anon_cell(DilloHtml *html);
static void Html_flex_ensure_anon_item(DilloHtml *html, int contIdx);

/*-----------------------------------------------------------------------------
 * Forward declarations
 *---------------------------------------------------------------------------*/
static int Html_write_raw(DilloHtml *html, char *buf, int bufsize, int Eof);
static bool Html_load_image(BrowserWindow *bw, DilloUrl *url,
                            const DilloUrl *requester, DilloImage *image);
static void Html_callback(int Op, CacheClient_t *Client);
static void Html_tag_cleanup_at_close(DilloHtml *html, int TagIdx);
int a_Html_tag_index(const char *tag);

/*-----------------------------------------------------------------------------
 * Local Data
 *---------------------------------------------------------------------------*/
/** Parsing table structure */
typedef struct {
   const char *name;      /* element name */
   unsigned char Flags;   /* flags (explained near the table data) */
   char EndTag;           /* Is it Required, Optional or Forbidden */
   TagOpenFunct open;     /* Open function */
   TagOpenFunct content;  /* Content function */
   TagCloseFunct close;   /* Close function */
} TagInfo;

/* Some element indexes required in scattered places */
static int
   i_A = a_Html_tag_index("a"),
   i_BODY = a_Html_tag_index("body"),
   i_BUTTON = a_Html_tag_index("button"),
   i_DD = a_Html_tag_index("dd"),
   i_DT = a_Html_tag_index("dt"),
   i_HTML = a_Html_tag_index("html"),
   i_HR = a_Html_tag_index("hr"),
   i_LI = a_Html_tag_index("li"),
   i_OPTGROUP = a_Html_tag_index("optgroup"),
   i_OPTION = a_Html_tag_index("option"),
   i_P  = a_Html_tag_index("p"),
   i_SELECT = a_Html_tag_index("select"),
   i_TEXTAREA = a_Html_tag_index("textarea"),
   i_TD = a_Html_tag_index("td"),
   i_TR = a_Html_tag_index("tr"),
   i_TBODY = a_Html_tag_index("tbody"),
   i_TH = a_Html_tag_index("th");


/*-----------------------------------------------------------------------------
 *-----------------------------------------------------------------------------
 * Main Code
 *-----------------------------------------------------------------------------
 *---------------------------------------------------------------------------*/

/**
 * Collect HTML error strings.
 */
void DilloHtml::bugMessage(const char *format, ... )
{
   va_list argp;

   if (bw->num_page_bugs)
      dStr_append_c(bw->page_bugs, '\n');
   dStr_sprintfa(bw->page_bugs,
                 "HTML warning: line %d, ",
                 getCurrLineNumber());
   va_start(argp, format);
   dStr_vsprintfa(bw->page_bugs, format, argp);
   va_end(argp);
   a_UIcmd_set_bug_prog(bw, ++bw->num_page_bugs);
}

/**
 * Wrapper for a_Url_new that adds an error detection message.
 * If use_base_url is TRUE, it uses base_url. Otherwise it uses html->base_url.
 */
DilloUrl *a_Html_url_new(DilloHtml *html,
                         const char *url_str, const char *base_url,
                         int use_base_url)
{
   if (!url_str) {
      MSG("a_Html_url_new: URL is NULL\n");
      return NULL;
   }

   DilloUrl *url = a_Url_new(url_str,
                   (use_base_url) ? base_url : URL_STR_(html->base_url));

   if (!url) {
      BUG_MSG("URL is not valid '%s'.", url_str);
      return NULL;
   }

   int n_ic, n_ic_spc;
   if ((n_ic = URL_ILLEGAL_CHARS(url)) != 0) {
      const char *suffix = (n_ic) > 1 ? "s" : "";
      n_ic_spc = URL_ILLEGAL_CHARS_SPC(url);
      if (n_ic == n_ic_spc) {
         BUG_MSG("URL has %d illegal space%s ('%s').", n_ic, suffix, url_str);
      } else if (n_ic_spc == 0) {
         BUG_MSG("URL has %d illegal byte%s in {00-1F, 7F-FF} range ('%s').",
                 n_ic, suffix, url_str);
      } else {
         BUG_MSG("URL has %d illegal byte%s: "
                 "%d space%s and %d in {00-1F, 7F-FF} range ('%s').",
                 n_ic, suffix,
                 n_ic_spc, n_ic_spc > 1 ? "s" : "", n_ic-n_ic_spc, url_str);
      }
   }
   return url;
}

/**
 * Set callback function and callback data for the "html/text" MIME type.
 */
void *a_Html_text(const char *Type, void *P, CA_Callback_t *Call, void **Data)
{
   DilloWeb *web = (DilloWeb*)P;
   DilloHtml *html = new DilloHtml(web->bw, web->url, Type);

   *Data = (void*)html;
   *Call = (CA_Callback_t)Html_callback;

   return (void*)html->dw;
}

static void Html_free(void *data)
{
   delete ((DilloHtml*)data);
}

/**
 * Used by the "Load images" page menuitem.
 */
void a_Html_load_images(void *v_html, DilloUrl *pattern)
{
   DilloHtml *html = (DilloHtml*)v_html;

   html->loadImages(pattern);
}

/**
 * Search for form
 */
static bool Html_contains_form(DilloHtml *html, void *v_form)
{
   for (int i = 0; i < html->forms->size(); i++) {
      if (html->forms->get(i) == v_form) {
         return true;
      }
   }
   return false;
}

/**
 * Used by the "Submit form" form menuitem.
 */
void a_Html_form_submit(void *v_html, void *v_form)
{
   DilloHtml *html = (DilloHtml*)v_html;

   if (Html_contains_form(html, v_form)) {
      /* it's still valid */
     a_Html_form_submit2(v_form);
   }
}

/**
 * Used by the "Reset form" form menuitem.
 */
void a_Html_form_reset(void *v_html, void *v_form)
{
   DilloHtml *html = (DilloHtml*)v_html;

   if (Html_contains_form(html, v_form)) {
      /* it's still valid */
     a_Html_form_reset2(v_form);
   }
}

/**
 * Used by the "Show/Hide hiddens" form menuitem.
 */
void a_Html_form_display_hiddens(void *v_html, void *v_form, bool_t display)
{
   DilloHtml *html = (DilloHtml*)v_html;

   if (Html_contains_form(html, v_form)) {
      /* it's still valid */
      a_Html_form_display_hiddens2(v_form, (display != 0));
   }
}

/**
 * Set the URL data for image maps.
 */
static void Html_set_link_coordinates(DilloHtml *html, int link, int x, int y)
{
   char data[64];

   if (x != -1) {
      snprintf(data, 64, "?%d,%d", x, y);
      a_Url_set_ismap_coords(html->links->get(link), data);
   }
}

/**
 * Create a new link, set it as the url's parent
 * and return the index.
 */
static int Html_set_new_link(DilloHtml *html, DilloUrl **url)
{
   int nl = html->links->size();
   html->links->increase();
   html->links->set(nl, (*url) ? *url : NULL);
   return nl;
}

/**
 * Evaluates the ALIGN attribute (left|center|right|justify) and
 * sets the style at the top of the stack.
 */
void a_Html_tag_set_align_attr(DilloHtml *html, const char *tag, int tagsize)
{
   const char *align;

   if ((align = a_Html_get_attr(html, tag, tagsize, "align"))) {
      TextAlignType textAlignType = TEXT_ALIGN_LEFT;

      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("The align attribute is obsolete in HTML5.");

      if (dStrAsciiCasecmp (align, "left") == 0)
         textAlignType = TEXT_ALIGN_LEFT;
      else if (dStrAsciiCasecmp (align, "right") == 0)
         textAlignType = TEXT_ALIGN_RIGHT;
      else if (dStrAsciiCasecmp (align, "center") == 0)
         textAlignType = TEXT_ALIGN_CENTER;
      else if (dStrAsciiCasecmp (align, "justify") == 0)
         textAlignType = TEXT_ALIGN_JUSTIFY;
#if 0
      else if (dStrAsciiCasecmp (align, "char") == 0) {
         /* TODO: Actually not supported for <p> etc. */
         v.textAlign = TEXT_ALIGN_STRING;
         if ((charattr = a_Html_get_attr(html, tag, tagsize, "char"))) {
            if (charattr[0] == 0)
               /* TODO: ALIGN=" ", and even ALIGN="&32;" will result in
                * an empty string (don't know whether the latter is
                * correct, has to be clarified with the specs), so
                * that for empty strings, " " is assumed. */
               style_attrs.textAlignChar = ' ';
            else
               style_attrs.textAlignChar = charattr[0];
         } else
            /* TODO: Examine LANG attr of <html>. */
            style_attrs.textAlignChar = '.';
      }
#endif
      html->styleEngine->setNonCssHint(CSS_PROPERTY_TEXT_ALIGN, CSS_TYPE_ENUM,
                                       textAlignType);
   }
}

/**
 * Evaluates the VALIGN attribute (top|bottom|middle|baseline) and
 * sets the style in style_attrs. Returns true when set.
 */
bool a_Html_tag_set_valign_attr(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attr;
   VAlignType valign;

   if ((attr = a_Html_get_attr(html, tag, tagsize, "valign"))) {
      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("The valign attribute is obsolete in HTML5.");

      if (dStrAsciiCasecmp (attr, "top") == 0)
         valign = VALIGN_TOP;
      else if (dStrAsciiCasecmp (attr, "bottom") == 0)
         valign = VALIGN_BOTTOM;
      else if (dStrAsciiCasecmp (attr, "baseline") == 0)
         valign = VALIGN_BASELINE;
      else
         valign = VALIGN_MIDDLE;

      html->styleEngine->setNonCssHint (CSS_PROPERTY_VERTICAL_ALIGN,
                                        CSS_TYPE_ENUM, valign);
      return true;
   } else
      return false;
}


/**
 * Create a widget style derived from a base style (usually the current
 * element style), with `modify` applied to the copied attributes.
 *
 * The CSS :hover variant of the base style (computed by the style
 * engine when :hover rules match the element) is derived with the same
 * modification and attached to the result, so that widgets switching
 * to their hover style on mouse enter/leave (Widget::enterNotifyImpl)
 * keep working for derived styles. Without this, Style::create(&attrs)
 * copies silently lose the hoverStyle — it is a Style member and not
 * part of StyleAttrs — which left e.g. the walley.org project buttons
 * (<a> with display:inline-flex, derived in Html_display_flex_container)
 * without their :hover background.
 *
 * Returns a new reference.
 */
template <typename Modify>
static Style *Html_derive_style (Style *base, Modify modify)
{
   StyleAttrs attrs = *base;
   modify (&attrs);
   Style *s = Style::create (&attrs);
   if (base->hoverStyle) {
      StyleAttrs hattrs = *(base->hoverStyle);
      modify (&hattrs);
      Style *hs = Style::create (&hattrs);
      if (hs != s)
         s->setHoverStyle (hs);
      hs->unref ();
   }
   return s;
}

/**
 * Create and add a new Textblock to the current Textblock. Typically
 * only one of addBreaks and addBreakOpt is true.
 */
static void Html_add_textblock(DilloHtml *html, bool addBreaks, int breakSpace,
                               bool addBreakOpt)
{
   Textblock *textblock;
   Style *style;

   /* An element gets only one textblock: when its open handler has
    * already created one (e.g. for <dd> or <blockquote>), the generic
    * display handling must not add a second one, which would render a
    * doubled box. */
   if (S_TOP(html)->textblock !=
       html->stack->getRef(html->stack->size() - 2)->textblock)
      return;

   textblock = new Textblock (prefs.limit_text_width);
   a_Html_set_widget_label (html, textblock);

   bool blockify = addBreaks ||
      html->style ()->vloat != FLOAT_NONE ||
      html->style ()->position == POSITION_ABSOLUTE ||
      html->style ()->position == POSITION_FIXED;
   if (blockify) {
      style = Html_derive_style (html->style (), [] (StyleAttrs *a) {
         a->display = DISPLAY_BLOCK;
      });
   } else {
      style = html->style ();
      style->ref ();
   }

   {
      Style *firstLine = html->styleEngine->firstLineStyle (html->bw);
      if (firstLine) {
         textblock->setFirstLineStyle (firstLine);
         firstLine->unref ();
      }
   }

   {
      Style *firstLetter = html->styleEngine->firstLetterStyle (html->bw);
      if (firstLetter) {
         textblock->setFirstLetterStyle (firstLetter);
         firstLetter->unref ();
      }
   }

   if (addBreaks)
      HT2TB(html)->addParbreak (breakSpace, html->wordStyle ());

   HT2TB(html)->addWidget (textblock, style); /* Works also for floats etc. */
   if (addBreakOpt)
      HT2TB(html)->addBreakOption (html->style (), false);

   if (addBreaks)
      HT2TB(html)->addParbreak (breakSpace, html->wordStyle ());
   S_TOP(html)->textblock = html->dw = textblock;
   if (addBreaks)
      S_TOP(html)->hand_over_break = true;

   style->unref ();
}

/**
 * Insert generated content (:before/:after) for the current element, if a
 * matching CSS rule with a "content" property exists. Only block-level
 * originating elements are handled; the generated box becomes a block-level
 * child widget of the element's own text block.
 */
static void Html_add_generated_content(DilloHtml *html, const char *pseudo)
{
   if (S_TOP(html)->display_none)
      return;
   if (html->style ()->display != DISPLAY_BLOCK)
      return;

   bool hasContent = false;
   Style *pstyle = html->styleEngine->pseudoStyle (html->bw, pseudo,
                                                   &hasContent);
   if (!hasContent) {
      pstyle->unref ();
      return;
   }

   Textblock *textblock = new Textblock (prefs.limit_text_width);
   a_Html_set_widget_label (html, textblock);
   /* Keep "width: auto": a block-level generated box fills the
    * containing block, so its border box spans the parent's content
    * width (plus its own borders/margins). */
   Style *style = Html_derive_style (pstyle, [] (StyleAttrs *a) {
      a->display = DISPLAY_BLOCK;
      a->width = LENGTH_AUTO;
   });
   HT2TB(html)->addWidget (textblock, style);
   style->unref ();
   pstyle->unref ();
}

static bool Html_must_add_breaks(DilloHtml *html)
{
   return HT2TB(html)->mustAddBreaks (html->style ());
}

/**
 * Create and initialize a new DilloHtml class
 */
DilloHtml::DilloHtml(BrowserWindow *p_bw, const DilloUrl *url,
                     const char *content_type)
{
   /* Init main variables */
   bw = p_bw;
   page_url = a_Url_dup(url);
   base_url = a_Url_dup(url);
   dw = NULL;

   /* Init event receiver */
   linkReceiver.html = this;
   HT2LT(this)->connectLink (&linkReceiver);

   a_Bw_add_doc(p_bw, this);

   /* Init for-parsing variables */
   Start_Buf = NULL;
   Start_Ofs = 0;

   _MSG("DilloHtml(): content type: %s\n", content_type);
   this->content_type = dStrdup(content_type);

   /* get charset */
   a_Misc_parse_content_type(content_type, NULL, NULL, &charset);

   stop_parser = false;
   templateDepth = 0;

   CurrOfs = OldOfs = 0;
   OldLine = 1;

   DocType = DT_NONE;    /* assume Tag Soup 0.0!   :-) */
   DocTypeVersion = 0.0f;

   styleEngine = new StyleEngine (HT2LT (this), page_url, base_url, bw->zoom);

   cssUrls = new misc::SimpleVector <DilloUrl*> (1);
   cssUrlOrders = new misc::SimpleVector <int> (1);
   cssSheetCounter = 0;

   stack = new misc::SimpleVector <DilloHtmlState> (16);
   stack->increase();
   stack->getRef(0)->parse_mode = DILLO_HTML_PARSE_MODE_INIT;
   stack->getRef(0)->table_mode = DILLO_HTML_TABLE_MODE_NONE;
   stack->getRef(0)->table_border_mode = DILLO_HTML_TABLE_BORDER_SEPARATE;
   stack->getRef(0)->cell_text_align_set = false;
   stack->getRef(0)->display_none = false;
   stack->getRef(0)->object_is_image = false;
   stack->getRef(0)->list_type = HTML_LIST_NONE;
   stack->getRef(0)->list_number = 0;
   stack->getRef(0)->tag_idx = -1;               /* MUST not be used */
   stack->getRef(0)->textblock = NULL;
   stack->getRef(0)->table = NULL;
   stack->getRef(0)->flex = NULL;
   stack->getRef(0)->grid_template_areas = NULL;
   stack->getRef(0)->ref_list_item = NULL;
   stack->getRef(0)->hand_over_break = false;
   stack->getRef(0)->flex_container = false;
   stack->getRef(0)->flex_anon = false;
   stack->getRef(0)->grid_container = false;
   stack->getRef(0)->color_scheme = 0;

   InFlags = IN_NONE;

   Stash = dStr_new("");
   StashSpace = false;

   pre_column = 0;
   PreFirstChar = false;
   PrevWasCR = false;
   InVisitedLink = false;
   ReqTagClose = false;
   TagSoup = true;
   loadCssFromStash = false;
   PrevWasBodyClose = false;
   PrevWasHtmlClose = false;

   Num_HTML = Num_HEAD = Num_BODY = Num_TITLE = 0;

   attr_data = dStr_sized_new(1024);

   non_css_link_color = -1;
   non_css_visited_color = -1;
   visited_color = -1;

   /* Init page-handling variables */
   forms = new misc::SimpleVector <DilloHtmlForm*> (1);
   inputs_outside_form = new misc::SimpleVector <DilloHtmlInput*> (1);
   links = new misc::SimpleVector <DilloUrl*> (64);
   images = new misc::SimpleVector <DilloHtmlImage*> (16);

   /* Initialize the main widget */
   initDw();
   /* Hook destructor to the dw delete call */
   dw->setDeleteCallback(Html_free, this);
}

/**
 * Miscellaneous initializations for Dw
 */
void DilloHtml::initDw()
{
   dReturn_if_fail (dw == NULL);

   /* Create the main widget */
   dw = stack->getRef(0)->textblock =  new Textblock (prefs.limit_text_width);
   a_Html_set_widget_label (this, dw);

   bw->num_page_bugs = 0;
   dStr_truncate(bw->page_bugs, 0);
}

/**
 * Free memory used by the DilloHtml class.
 */
DilloHtml::~DilloHtml()
{
   _MSG("::~DilloHtml(this=%p)\n", (void *) this);

   freeParseData();

   a_Bw_remove_doc(bw, this);

   a_Url_free(page_url);
   a_Url_free(base_url);

   for (int i = 0; i < cssUrls->size(); i++)
      a_Url_free(cssUrls->get(i));
   delete (cssUrls);
   delete (cssUrlOrders);

   for (int i = 0; i < forms->size(); i++)
      a_Html_form_delete (forms->get(i));
   delete(forms);

   for (int i = 0; i < inputs_outside_form->size(); i++)
      a_Html_input_delete(inputs_outside_form->get(i));
   delete(inputs_outside_form);

   for (int i = 0; i < links->size(); i++)
      a_Url_free(links->get(i));
   delete (links);

   for (int i = 0; i < images->size(); i++) {
      DilloHtmlImage *img = images->get(i);
      a_Url_free(img->url);
      a_Image_unref(img->image);
      dFree(img);
   }
   delete (images);

   delete styleEngine;
}

/**
 * Process the newly arrived html and put it into the page structure.
 * (This function is called by Html_callback whenever there's new data)
 */
void DilloHtml::write(char *Buf, int BufSize, int Eof)
{
   int token_start;
   char *buf = Buf + Start_Ofs;
   int bufsize = BufSize - Start_Ofs;

   _MSG("DilloHtml::write BufSize=%d Start_Ofs=%d\n", BufSize, Start_Ofs);
#if 0
   char *aux = dStrndup(Buf, BufSize);
   MSG(" {%s}\n", aux);
   dFree(aux);
#endif

   /* Update Start_Buf. It may be used after the parser is stopped */
   Start_Buf = Buf;

   dReturn_if (dw == NULL);
   dReturn_if (stop_parser == true);

   token_start = Html_write_raw(this, buf, bufsize, Eof);
   Start_Ofs += token_start;
}

/**
 * Return the line number of the tag/word being processed by the parser.
 * Also update the offsets.
 */
int DilloHtml::getCurrLineNumber()
{
   int i, ofs, line;
   const char *p = Start_Buf;

   dReturn_val_if_fail(p != NULL, -1);
   /* Disable line counting for META hack. Buffers differ. */
   dReturn_val_if((InFlags & IN_META_HACK), -1);

   ofs = CurrOfs;
   line = OldLine;
   for (i = OldOfs; i < ofs; ++i)
      if (p[i] == '\n' || (p[i] == '\r' && p[i+1] != '\n'))
         ++line;
   OldOfs = CurrOfs;
   OldLine = line;
   return line;
}

/**
 * Free parsing data.
 */
void DilloHtml::freeParseData()
{
   delete(stack);

   dStr_free(Stash, TRUE);
   dStr_free(attr_data, TRUE);
   dFree(content_type);
   dFree(charset);
}

/**
 * Finish parsing a HTML page. Close the parser and close the client.
 * The class is not deleted here, it remains until the widget is destroyed.
 */
void DilloHtml::finishParsing(int ClientKey)
{
   int si;

   dReturn_if (stop_parser == true);

   /* flag we've already parsed up to the last byte */
   InFlags |= IN_EOF;

   /* force the close of elements left open (TODO: not for XHTML) */
   while ((si = stack->size() - 1)) {
      if (stack->getRef(si)->tag_idx != -1) {
         Html_tag_cleanup_at_close(this, stack->getRef(si)->tag_idx);
      }
   }

   /* Nothing left to do with the parser. Clear all flags, except EOF. */
   InFlags = IN_EOF;

   /* Remove this client from our active list */
   a_Bw_close_client(bw, ClientKey);
}

/**
 * Allocate and insert form information.
 */
int DilloHtml::formNew(DilloHtmlMethod method, const DilloUrl *action,
                       DilloHtmlEnc enc, const char *charset)
{
   // avoid data loss on repush after CSS stylesheets have been loaded
   bool enabled = bw->NumPendingStyleSheets == 0;
   DilloHtmlForm *form = a_Html_form_new (this, method, action,
                                          enc, charset, enabled);
   int nf = forms->size ();
   forms->increase ();
   forms->set (nf, form);
   _MSG("Html formNew: action=%s nform=%d\n", URL_STR(action), nf);
   return forms->size();
}

/**
 * Get the current form.
 */
DilloHtmlForm *DilloHtml::getCurrentForm ()
{
   return forms->get (forms->size() - 1);
}

bool_t DilloHtml::unloadedImages()
{
   for (int i = 0; i < images->size(); i++) {
      if (images->get(i)->image != NULL) {
         return TRUE;
      }
   }
   return FALSE;
}

/**
 * Load images if they were disabled.
 */
void DilloHtml::loadImages (const DilloUrl *pattern)
{
   dReturn_if (a_Bw_expecting(bw));

   /* If the user asked for a specific image, the user (NULL) is the requester,
    * and the domain mechanism will always permit the request. But if the user
    * just asked for all images (clicking "Load images"), use the page URL as
    * the requester so that the domain mechanism can act as a filter.
    * If the possible patterns become more complex, it might be good to have
    * the caller supply the requester instead.
    */
   const DilloUrl *requester = pattern ? NULL : this->page_url;

   for (int i = 0; i < images->size(); i++) {
      DilloHtmlImage *hi = images->get(i);

      if (hi->image) {
         assert(hi->url);
         if ((!pattern) || (!a_Url_cmp(hi->url, pattern))) {
            if (Html_load_image(bw, hi->url, requester, hi->image)) {
               a_Image_unref (hi->image);
               hi->image = NULL;  // web owns it now
            }
         }
      }
   }
}

/**
 * Save URL in a vector (may be loaded later).
 */
void DilloHtml::addCssUrl(const DilloUrl *url, int order)
{
   int nu = cssUrls->size();
   cssUrls->increase();
   cssUrls->set(nu, a_Url_dup(url));
   cssUrlOrders->increase();
   cssUrlOrders->set(nu, order);
}

bool DilloHtml::HtmlLinkReceiver::enter (Widget *widget, int link, int img,
                                         int x, int y)
{
   BrowserWindow *bw = html->bw;

   _MSG_VERBOSE(" ** ");
   if (link == -1) {
      _MSG_VERBOSE(" Link  LEAVE  notify...\n");
      a_UIcmd_set_msg(bw, "");
   } else {
      _MSG_VERBOSE(" Link  ENTER  notify...\n");
      Html_set_link_coordinates(html, link, x, y);
      a_UIcmd_set_msg(bw, "%s", URL_STR(html->links->get(link)));
   }
   return true;
}

/**
 * Handle the "press" signal.
 */
bool DilloHtml::HtmlLinkReceiver::press (Widget *widget, int link, int img,
                                         int x, int y, EventButton *event)
{
   BrowserWindow *bw = html->bw;
   int ret = false;
   DilloUrl *linkurl = NULL;

   _MSG("pressed button %d\n", event->button);
   if (event->button == 3) {
      // popup menus
      if (img != -1) {
         // image menu
         if (link != -1)
            linkurl = html->links->get(link);
         const bool_t loaded_img = (html->images->get(img)->image == NULL);
         a_UIcmd_image_popup(bw, html->images->get(img)->url, loaded_img,
                             html->page_url, linkurl);
         ret = true;
      } else {
         if (link == -1) {
            a_UIcmd_page_popup(bw, bw->num_page_bugs != 0, html->cssUrls);
            ret = true;
         } else {
            a_UIcmd_link_popup(bw, html->links->get(link), html->page_url);
            ret = true;
         }
      }
   }
   return ret;
}

/**
 * Handle the "click" signal.
 */
bool DilloHtml::HtmlLinkReceiver::click (Widget *widget, int link, int img,
                                         int x, int y, EventButton *event)
{
   BrowserWindow *bw = html->bw;

   if ((img != -1) && (html->images->get(img)->image)) {
      // clicked an image that has not already been loaded
      if (event->button == 1){
         // load all instances of this image
         DilloUrl *pattern = html->images->get(img)->url;
         html->loadImages(pattern);
         return true;
      }
   }

   if (link != -1) {
      DilloUrl *url = html->links->get(link);
      _MSG("clicked on URL %d: %s\n", link, a_Url_str (url));

      Html_set_link_coordinates(html, link, x, y);

      if (event->button == 1) {
         if (event->state & CONTROL_MASK) {
            if (prefs.middle_click_opens_new_tab) {
               int focus = prefs.focus_new_tab ? 1 : 0;
               if (event->state & SHIFT_MASK) focus = !focus;
               a_UIcmd_open_url_nt(bw, url, focus);
            } else {
               a_UIcmd_open_url_nw(bw, url);
            }
         } else {
            a_UIcmd_open_url(bw, url);
         }
      } else if (event->button == 2) {
         if (prefs.middle_click_opens_new_tab) {
            int focus = prefs.focus_new_tab ? 1 : 0;
            if (event->state & SHIFT_MASK) focus = !focus;
            a_UIcmd_open_url_nt(bw, url, focus);
         } else
            a_UIcmd_open_url_nw(bw, url);
      } else {
         return false;
      }

      /* Change the link color to "visited" as visual feedback */
      for (Widget *w = widget; w; w = w->getParent()) {
         _MSG("  ->%s\n", w->getClassName());
         if (w->instanceOf(dw::Textblock::CLASS_ID)) {
            ((Textblock*)w)->changeLinkColor (link, html->visited_color);
            break;
         }
      }
   }
   return true;
}

/**
 * Initialize the stash buffer
 */
void a_Html_stash_init(DilloHtml *html)
{
   S_TOP(html)->parse_mode = DILLO_HTML_PARSE_MODE_STASH;
   html->StashSpace = false;
   dStr_truncate(html->Stash, 0);
}

/**
 * This is M$ non-standard "smart quotes" (w1252). Now even deprecated by them!
 *
 * SGML for HTML4.01 defines c >= 128 and c <= 159 as UNUSED.
 * TODO: Probably I should remove this hack. --Jcid
 */
static int Html_ms_stupid_quotes_2ucs(int codepoint)
{
   int ret;
   switch (codepoint) {
   case 145:
   case 146: ret = '\''; break;
   case 147:
   case 148: ret = '"'; break;
   case 149: ret = 176; break;
   case 150:
   case 151: ret = '-'; break;
   default:  ret = codepoint; break;
   }
   return ret;
}

/**
 * Parse a numeric character reference (e.g., "&#47;" or "&#x2F;").
 * The "&#" has already been consumed.
 */
static const char *Html_parse_numeric_charref(DilloHtml *html, char *tok,
                                              bool_t is_attr, int *entsize)
{
   static char buf[5];
   char *s = tok;
   int n, codepoint = -1;

   errno = 0;

   if (*s == 'x' || *s == 'X') {
      if (dIsxdigit(*++s)) {
         /* strtol with base 16 accepts leading "0x" - we don't */
         if (*s == '0' && s[1] == 'x') {
            s++;
            codepoint = 0;
         } else {
            codepoint = strtol(s, &s, 16);
         }
      }
   } else if (dIsdigit(*s)) {
      codepoint = strtol(s, &s, 10);
   }
   if (errno)
      codepoint = -1;

   if (*s == ';')
      s++;
   else {
      if (prefs.show_extra_warnings && (html->DocType == DT_XHTML ||
          (html->DocType == DT_HTML && html->DocTypeVersion <= 4.01f))) {
         char c = *s;
         *s = '\0';
         BUG_MSG("Character reference '&#%s' lacks ';'.", tok);
         *s = c;
      }
      /* Don't require ';' for old HTML, except that our current heuristic
       * is to require it in attributes to avoid cases like "&copy=1" found
       * in URLs.
       */
      if (is_attr || html->DocType == DT_XHTML ||
          (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)) {
         return NULL;
      }

   }
   if ((codepoint < 0x20 && codepoint != '\t' && codepoint != '\n' &&
        codepoint != '\f') ||
       (codepoint >= 0x7f && codepoint <= 0x9f) ||
       (codepoint >= 0xd800 && codepoint <= 0xdfff) || codepoint > 0x10ffff ||
       ((codepoint & 0xfffe) == 0xfffe) ||
       (!(html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f) &&
        codepoint > 0xffff)) {
      /* this catches null bytes, errors, codes out of range, disallowed
       * control chars, permanently undefined chars, and surrogates.
       */
      char c = *s;
      *s = '\0';
      BUG_MSG("Numeric character reference '&#%s' is not valid.", tok);
      *s = c;

      codepoint = (codepoint >= 145 && codepoint <= 151) ?
                  Html_ms_stupid_quotes_2ucs(codepoint) : -1;
   }
   if (codepoint != -1) {
      if (codepoint >= 128) {
         n = a_Utf8_encode(codepoint, buf);
      } else {
         n = 1;
         buf[0] = (char) codepoint;
      }
      assert(n < 5);
      buf[n] = '\0';
      *entsize = s-tok+2;
      return buf;
   } else {
      return NULL;
   }
}

/**
 * Comparison function for binary search
 */
static int Html_charref_comp(const void *a, const void *b)
{
   return strcmp(((Charref_t *)a)->ref, ((Charref_t *)b)->ref);
}

/**
 * Binary search of 'key' in charref list
 */
static Charref_t *Html_charref_search(char *key)
{
   Charref_t RefKey;

   RefKey.ref = key;
   return (Charref_t*) bsearch(&RefKey, Charrefs, NumRef,
                       sizeof(Charref_t), Html_charref_comp);
}

/**
 * Parse a named character reference (e.g., "&amp;" or "&hellip;").
 * The "&" has already been consumed.
 */
static const char *Html_parse_named_charref(DilloHtml *html, char *tok,
                                            bool_t is_attr, int *entsize)
{
   Charref_t *p;
   char c;
   char *s = tok;
   const char *ret = NULL;

   while (*++s && (dIsalnum(*s) || strchr(":_.-", *s))) ;
   c = *s;
   *s = '\0';
   if (c != ';') {
      if (prefs.show_extra_warnings && (html->DocType == DT_XHTML ||
          (html->DocType == DT_HTML && html->DocTypeVersion <= 4.01f)))
         BUG_MSG("Character reference '&%s' lacks ';'.", tok);

      /* Don't require ';' for old HTML, except that our current heuristic
       * is to require it in attributes to avoid cases like "&copy=1" found
       * in URLs.
       */
      if (is_attr || html->DocType == DT_XHTML ||
          (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)) {
         return ret;
      }
   }

   if ((p = Html_charref_search(tok))) {
      ret = (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f) ?
            p->html5_str : p->html4_str;
   }

   if (!ret && html->DocType == DT_XHTML && !strcmp(tok, "apos"))
      ret = "'";

   *s = c;
   if (c == ';')
      s++;

   if (!ret) {
      c = *s;
      *s = '\0';
      BUG_MSG("Undefined character reference '&%s'.", tok);
      *s = c;
   }
   *entsize = s-tok+1;
   return ret;
}

/**
 * Given an entity, return the corresponding string.
 * Returns NULL if not a valid entity.
 *
 * The first character *token is assumed to be == '&'
 *
 * For valid entities, *entsize is set to the length of the parsed entity.
 */
static const char *Html_parse_entity(DilloHtml *html, const char *token,
                                     int toksize, int *entsize, bool_t is_attr)
{
   const char *ret = NULL;
   char *tok;

   if (toksize > 50) {
      /* In pathological cases, attributes can be megabytes long and filled
       * with character references. As of HTML5, the longest defined character
       * reference is about 32 bytes long.
       */
      toksize = 50;
   }

   token++;
   tok = dStrndup(token, (uint_t)toksize);

   if (*tok == '#') {
      ret = Html_parse_numeric_charref(html, tok+1, is_attr, entsize);
   } else if (dIsalpha(*tok)) {
      ret = Html_parse_named_charref(html, tok, is_attr, entsize);
   } else if (prefs.show_extra_warnings &&
       (!(html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f))) {
      // HTML5 doesn't mind literal '&'s.
      BUG_MSG("Literal '&'.");
   }
   dFree(tok);

   return ret;
}

/**
 * Parse all the entities in a token. Takes the token and its length, and
 * returns a newly allocated string.
 */
char *a_Html_parse_entities(DilloHtml *html, const char *token, int toksize)
{
   const char *esc_set = "&";
   int i, s, entsize;
   char *str;

   s = strcspn(token, esc_set);
   if (s >= toksize) {
      /* no ampersands */
      str = dStrndup(token, toksize);
   } else {
      Dstr *ds = dStr_sized_new(toksize);

      dStr_append_l(ds, token, s);

      for (i = s; i < toksize; i++) {
         const char *entstr;
         const bool_t is_attr = FALSE;

         if (token[i] == '&' &&
             (entstr = Html_parse_entity(html, token+i, toksize-i, &entsize,
                                         is_attr))) {
            dStr_append(ds, entstr);
            i += entsize-1;
         } else {
            dStr_append_c(ds, token[i]);
         }
      }
      str = ds->str;
      dStr_free(ds, 0);
   }
   return str;
}

/**
 * For white-space: pre-line, we must break the line if encountering a newline.
 * Otherwise, collapse whitespace as usual.
 */
static void Html_process_space_pre_line(DilloHtml *html, const char *space,
                                        int spacesize)
{
   int i, breakCnt = 0;

   for (i = 0; i < spacesize; i++) {
      /* Support for "\r", "\n" and "\r\n" line breaks */
      if (space[i] == '\r' || (space[i] == '\n' && !html->PrevWasCR)) {
         breakCnt++;
         html->PrevWasCR = (space[i] == '\r');

         HT2TB(html)->addLinebreak (html->wordStyle ());
      }
   }
   if (breakCnt == 0) {
      HT2TB(html)->addSpace(html->wordStyle ());
   }
}

/**
 * Parse spaces
 */
static void Html_process_space(DilloHtml *html, const char *space,
                               int spacesize)
{
   char *spc;
   int i, offset;
   DilloHtmlParseMode parse_mode = S_TOP(html)->parse_mode;

   if (S_TOP(html)->display_none) {
      /* do nothing */
   } else if (S_TOP(html)->grid_container &&
              S_TOP(html)->textblock ==
                 html->stack->getRef(html->stack->size()-2)->textblock) {
      /* whitespace directly between grid items: ignore */
   } else if (parse_mode == DILLO_HTML_PARSE_MODE_STASH) {
      html->StashSpace = (html->Stash->len > 0);

   } else if (parse_mode == DILLO_HTML_PARSE_MODE_VERBATIM) {
      dStr_append_l(html->Stash, space, spacesize);

   } else if (parse_mode == DILLO_HTML_PARSE_MODE_PRE) {
      int spaceCnt = 0;

      /* re-scan the string for characters that cause line breaks */
      for (i = 0; i < spacesize; i++) {
         /* Support for "\r", "\n" and "\r\n" line breaks (skips the first) */
         if (!html->PreFirstChar &&
             (space[i] == '\r' || (space[i] == '\n' && !html->PrevWasCR))) {

            if (spaceCnt) {
               spc = dStrnfill(spaceCnt, ' ');
               HT2TB(html)->addText (spc, spaceCnt, html->wordStyle ());
               dFree(spc);
               spaceCnt = 0;
            }
            HT2TB(html)->addLinebreak (html->wordStyle ());
            html->pre_column = 0;
         }
         html->PreFirstChar = false;

         /* cr and lf should not be rendered -- they appear as a break */
         switch (space[i]) {
         case '\r':
         case '\n':
            break;
         case '\t':
            if (prefs.show_extra_warnings)
               BUG_MSG("TAB character inside <pre>.");
            offset = TAB_SIZE - html->pre_column % TAB_SIZE;
            spaceCnt += offset;
            html->pre_column += offset;
            break;
         default:
            spaceCnt++;
            html->pre_column++;
            break;
         }

         html->PrevWasCR = (space[i] == '\r');
      }

      if (spaceCnt) {
         // add break possibility for the white-space:pre-wrap case
         HT2TB(html)->addBreakOption (html->wordStyle (), false);
         spc = dStrnfill(spaceCnt, ' ');
         HT2TB(html)->addText (spc, spaceCnt, html->wordStyle ());
         dFree(spc);
      }

   } else {
      if (SGML_SPCDEL) {
         /* SGML_SPCDEL ignores white space immediately after an open tag */
      } else if (html->wordStyle ()->whiteSpace == WHITE_SPACE_PRE_LINE) {
         Html_process_space_pre_line(html, space, spacesize);
      } else {
         HT2TB(html)->addSpace(html->wordStyle ());
      }

      if (parse_mode == DILLO_HTML_PARSE_MODE_STASH_AND_BODY)
         html->StashSpace = (html->Stash->len > 0);
   }
}

/**
 * Handles putting the word into its proper place
 *  - STASH and VERBATIM --> html->Stash
 *  - otherwise it goes through addText()
 *
 * Entities are parsed (or not) according to parse_mode.
 * 'word' is a '\0'-terminated string.
 */
static void Html_process_word(DilloHtml *html, const char *word, int size)
{
   int i, j, start;
   char *Pword;
   DilloHtmlParseMode parse_mode = S_TOP(html)->parse_mode;

   if (S_TOP(html)->display_none)
      return;
   /* Text directly inside a grid container goes into an anonymous grid
    * item (a table cell at the next auto position). */
   if (S_TOP(html)->grid_container)
      Html_grid_ensure_anon_cell(html);
   /* Text that ends up directly inside a flex container (possibly
    * through inline elements) goes into an anonymous flex item. */
   for (int k = html->stack->size() - 1; k > 0; k--) {
      DilloHtmlState *st = html->stack->getRef(k);
      if (st->flex) {
         _MSG_VERBOSE("Html_process_word: direct text in flex %s -> anon item\n",
              st->flex->getDebugLabel ());
         Html_flex_ensure_anon_item(html, k);
         break;
      }
      if (st->textblock != html->stack->getRef(k - 1)->textblock)
         break; /* a box (flex item etc.) was created at this level */
   }
   if ((i = html->PrevWasHtmlClose ? 1 : html->PrevWasBodyClose ? 2 : 0)) {
      BUG_MSG("Content after </%s> tag.", i == 1 ? "html" : "body");
      html->PrevWasHtmlClose = html->PrevWasBodyClose = false;
   }

   if (parse_mode == DILLO_HTML_PARSE_MODE_STASH ||
       parse_mode == DILLO_HTML_PARSE_MODE_STASH_AND_BODY) {
      if (html->StashSpace) {
         dStr_append_c(html->Stash, ' ');
         html->StashSpace = false;
      }
      Pword = a_Html_parse_entities(html, word, size);
      dStr_append(html->Stash, Pword);
      dFree(Pword);

   } else if (parse_mode == DILLO_HTML_PARSE_MODE_VERBATIM) {
      /* word goes in untouched, it is not processed here. */
      dStr_append_l(html->Stash, word, size);
   }

   if (parse_mode == DILLO_HTML_PARSE_MODE_STASH ||
       parse_mode == DILLO_HTML_PARSE_MODE_VERBATIM) {
      /* skip until the closing instructions */

   } else if (parse_mode == DILLO_HTML_PARSE_MODE_PRE) {
      /* all this overhead is to catch white-space entities */
      Pword = a_Html_parse_entities(html, word, size);
      for (start = i = 0; Pword[i]; start = i)
         if (dIsspace(Pword[i])) {
            while (Pword[++i] && dIsspace(Pword[i])) ;
            Html_process_space(html, Pword + start, i - start);
         } else {
            while (Pword[++i] && !dIsspace(Pword[i])) ;
            HT2TB(html)->addText(Pword + start, i - start, html->wordStyle ());
            html->pre_column += i - start;
            html->PreFirstChar = false;
         }
      dFree(Pword);

   } else {
      const char *word2, *beyond_word2;

      Pword = NULL;
      if (!memchr(word,'&', size)) {
         /* No entities */
         word2 = word;
         beyond_word2 = word + size;
      } else {
         /* Collapse white-space entities inside the word (except &nbsp;) */
         Pword = a_Html_parse_entities(html, word, size);
         /* Collapse adjacent " \t\f\n\r" characters into a single space */
         for (i = j = 0; (Pword[i] = Pword[j]); ++i, ++j) {
            if (strchr(" \t\f\n\r", Pword[i])) {
               if (i == 0 || (i > 0 && Pword[i-1] != ' '))
                  Pword[i] = ' ';
               else
                  for (--i; Pword[j+1] && strchr(" \t\f\n\r", Pword[j+1]); ++j)
                     ;
            }
         }
         word2 = Pword;
         beyond_word2 = word2 + strlen(word2);
      }
      for (start = i = 0; word2[i]; start = i) {
         int len;

         if (dIsspace(word2[i])) {
            while (word2[++i] && dIsspace(word2[i])) ;
            Html_process_space(html, word2 + start, i - start);
         } else if (!strncmp(word2+i, utf8_zero_width_space, 3)) {
            i += 3;
            HT2TB(html)->addBreakOption(html->wordStyle (), false);
         } else if (a_Utf8_ideographic(word2+i, beyond_word2, &len)) {
            i += len;
            HT2TB(html)->addText(word2 + start, i - start, html->wordStyle ());
            HT2TB(html)->addBreakOption(html->wordStyle (), false);
         } else {
            do {
               i += len;
            } while (word2[i] && !dIsspace(word2[i]) &&
                     strncmp(word2+i, utf8_zero_width_space, 3) &&
                     (!a_Utf8_ideographic(word2+i, beyond_word2, &len)));
            HT2TB(html)->addText(word2 + start, i - start, html->wordStyle ());
         }
      }
      if (Pword == word2)
         dFree(Pword);
   }
}

/**
 * Does the tag in tagstr (e.g. "p") match the tag in the tag, tagsize
 * structure, with the initial < skipped over (e.g. "P align=center>")?
 */
static bool Html_match_tag(const char *tagstr, char *tag, int tagsize)
{
   int i;

   for (i = 0; i < tagsize && tagstr[i] != '\0'; i++) {
      if (D_ASCII_TOLOWER(tagstr[i]) != D_ASCII_TOLOWER(tag[i]))
         return false;
   }
   /* The test for '/' is for xml compatibility: "empty/>" will be matched. */
   if (i < tagsize && (dIsspace(tag[i]) || tag[i] == '>' || tag[i] == '/'))
      return true;
   return false;
}

/**
 * This function is called after popping the stack, to
 * handle nested Textblock widgets.
 */
static void Html_eventually_pop_dw(DilloHtml *html, bool hand_over_break)
{
   if (html->dw != S_TOP(html)->textblock) {
      if (hand_over_break)
         HT2TB(html)->handOverBreak (html->style ());
      HT2TB(html)->flush ();
      html->dw = S_TOP(html)->textblock;
   }
}

/**
 * Push the tag (copying attributes from the top of the stack)
 */
static void Html_push_tag(DilloHtml *html, int tag_idx)
{
   int n_items;

   n_items = html->stack->size ();
   html->stack->increase ();
   /* We'll copy the former stack item and just change the tag and its index
    * instead of copying all fields except for tag.  --Jcid */
   *html->stack->getRef(n_items) = *html->stack->getRef(n_items - 1);
   html->stack->getRef(n_items)->tag_idx = tag_idx;
    html->stack->getRef(n_items)->flex_container = false;
    html->stack->getRef(n_items)->flex_anon = false;
    html->stack->getRef(n_items)->flex = NULL;
    html->stack->getRef(n_items)->grid_container = false;
    html->stack->getRef(n_items)->grid_template_areas = NULL;
    html->stack->getRef(n_items)->css_table_role = CSS_TABLE_NONE;
    html->stack->getRef(n_items)->css_anon_row_open = false;
    html->stack->getRef(n_items)->css_table_deferred = false;
   html->dw = S_TOP(html)->textblock;
}

/**
 * Push the tag (used to force en element with optional open into the stack).
 * Note: now it's the same as Html_push_tag(), but things may change...
 */
static void Html_force_push_tag(DilloHtml *html, int tag_idx)
{
   html->startElement (tag_idx);
   Html_push_tag(html, tag_idx);
}

/* Forward declaration: flush a deferred CSS table widget */
static void Html_css_flush_deferred_table(DilloHtml *html, int fromIndex);

/**
 * Pop the top tag in the stack
 */
static void Html_real_pop_tag(DilloHtml *html)
{
   bool hand_over_break;

   Html_add_generated_content (html, "after");
   /* If this element was a deferred CSS table with no rows added,
    * flush the table widget now so it still renders. */
   if (S_TOP(html)->css_table_role == CSS_TABLE_CONTAINER &&
       S_TOP(html)->css_table_deferred && S_TOP(html)->table)
      Html_css_flush_deferred_table(html, html->stack->size() - 1);
   html->styleEngine->endElement (S_TOP(html)->tag_idx);
   hand_over_break = S_TOP(html)->hand_over_break;
   html->stack->setSize (html->stack->size() - 1);
   Html_eventually_pop_dw(html, hand_over_break);
}



/*
 * Some parsing routines.
 */

/*
 * Used by a_Html_parse_length
 */
static CssLength Html_parse_length_or_multi_length (const char *attr,
                                                    char **endptr)
{
   CssLength l;
   double v;
   char *end;

   v = strtod (attr, &end);
   switch (*end) {
   case '%':
      end++;
      l = CSS_CREATE_LENGTH (v / 100, CSS_LENGTH_TYPE_PERCENTAGE);
      break;

   case '*':
      end++;
      l = CSS_CREATE_LENGTH (v, CSS_LENGTH_TYPE_RELATIVE);
      break;
/*
   The "px" suffix seems not allowed by HTML4.01 SPEC.
   case 'p':
      if (end[1] == 'x')
         end += 2;
*/
   default:
      l = CSS_CREATE_LENGTH (v, CSS_LENGTH_TYPE_PX);
      break;
   }

   if (endptr)
      *endptr = end;
   return l;
}


/**
 * Returns a length or a percentage, or UNDEF_LENGTH in case
 * of an error, or if attr is NULL.
 */
CssLength a_Html_parse_length (DilloHtml *html, const char *attr)
{
   CssLength l;
   char *end;

   l = Html_parse_length_or_multi_length (attr, &end);
   if (CSS_LENGTH_TYPE (l) == CSS_LENGTH_TYPE_RELATIVE)
      /* not allowed as &Length; */
      l = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);
   else {
      /* allow only whitespaces */
      if (*end && !dIsspace (*end)) {
         BUG_MSG("Garbage after length: '%s'.", attr);
         l = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);
      }
   }

   _MSG("a_Html_parse_length: \"%s\" %d\n", attr, (int) CSS_LENGTH_VALUE(l));
   return l;
}

/**
 * Parse a color attribute.
 * Return value: parsed color, or default_color (+ error msg) on error.
 */
int32_t a_Html_color_parse(DilloHtml *html, const char *str,
                           int32_t default_color)
{
   int err = 1;
   int32_t color = a_Color_parse(str, default_color, &err);

   if (err) {
      BUG_MSG("Color \"%s\" is not in \"#RRGGBB\" format.", str);
   }
   return color;
}

/**
 * Check that 'val' is composed of characters inside [A-Za-z0-9:_.-].
 * Note: ID can't have entities, but this check is enough (no '&').
 * Return value: 1 if OK, 0 otherwise.
 */
static int
 Html_check_name_val(DilloHtml *html, const char *val, const char *attrname)
{
   if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f) {
      bool valid = *val && !strchr(val, ' ');

      if (!valid) {
         BUG_MSG("'%s' value \"%s\" must not be empty and must not contain "
                 "spaces.", attrname, val);
      }
      return valid ? 1 : 0;
   } else {
      int i;

      for (i = 0; val[i]; ++i)
         if (!dIsascii(val[i]) || !(dIsalnum(val[i]) || strchr(":_.-", val[i])))
            break;

      if (val[i] || !(dIsascii(val[0]) && dIsalpha(val[0])))
         BUG_MSG("%s attribute value \"%s\" is not of the form "
                 "'[A-Za-z][A-Za-z0-9:_.-]*'.", attrname, val);

      return !(val[i]);
   }
}

/**
 * Handle DOCTYPE declaration
 *
 * Follows the convention that HTML 4.01
 * doctypes which include a full w3c DTD url are treated as
 * standards-compliant, but 4.01 without the url and HTML 4.0 and
 * earlier are not. XHTML doctypes are always standards-compliant
 * whether or not an url is present.
 *
 * Note: I'm not sure about this convention. The W3C validator
 * recognizes the "HTML Level" with or without the URL. The convention
 * comes from mozilla (see URLs below), but Dillo doesn't have the same
 * rendering modes, so it may be better to chose another behaviour. --Jcid
 *
 * http://www.mozilla.org/docs/web-developer/quirks/doctypes.html
 * http://lists.dillo.org/pipermail/dillo-dev/2004-October/002300.html
 *
 * This is not a full DOCTYPE parser, just enough for what Dillo uses.
 */
static void Html_parse_doctype(DilloHtml *html, const char *tag, int tagsize)
{
   static const char HTML_SGML_sig [] = "<!DOCTYPE HTML PUBLIC ";
   static const char HTML20     [] = "-//IETF//DTD HTML";
   static const char HTML32     [] = "-//W3C//DTD HTML 3.2";
   static const char HTML40     [] = "-//W3C//DTD HTML 4.0";
   static const char HTML401    [] = "-//W3C//DTD HTML 4.01";
   static const char HTML401_url[] = "http://www.w3.org/TR/html4/";
   static const char XHTML1     [] = "-//W3C//DTD XHTML 1.0";
   static const char XHTML1_url [] = "http://www.w3.org/TR/xhtml1/DTD/";
   static const char XHTML11    [] = "-//W3C//DTD XHTML 1.1";
   static const char XHTML11_url[] = "http://www.w3.org/TR/xhtml11/DTD/";

   size_t i;
   int quote;
   char *p, *ntag = dStrndup(tag, tagsize);

   /* Tag sanitization: Collapse whitespace between tokens
    * and replace '\n' and '\r' with ' ' inside quoted strings. */
   for (i = 0, p = ntag; *p; ++p) {
      if (dIsspace(*p)) {
         for (ntag[i++] = ' '; dIsspace(p[1]); ++p) ;
      } else if ((quote = *p) == '"' || *p == '\'') {
         for (ntag[i++] = *p++; (ntag[i] = *p) && ntag[i++] != quote; ++p) {
            if (*p == '\n' || *p == '\r')
               ntag[i - 1] = ' ';
            p += (p[0] == '\r' && p[1] == '\n') ? 1 : 0;
         }
      } else {
         ntag[i++] = *p;
      }
      if (!*p)
         break;
   }
   ntag[i] = 0;

   _MSG("New: {%s}\n", ntag);

   if (html->DocType != DT_NONE)
      BUG_MSG("Multiple DOCTYPE declarations.");

   /* The default DT_NONE type is TagSoup */
   if (i > strlen(HTML_SGML_sig) && // avoid out of bounds reads!
       !dStrnAsciiCasecmp(ntag, HTML_SGML_sig, strlen(HTML_SGML_sig))) {
      p = ntag + strlen(HTML_SGML_sig) + 1;
      if (!strncmp(p, HTML401, strlen(HTML401)) &&
          dStriAsciiStr(p + strlen(HTML401), HTML401_url)) {
         html->DocType = DT_HTML;
         html->DocTypeVersion = 4.01f;
      } else if (!strncmp(p, XHTML1, strlen(XHTML1)) &&
                 dStriAsciiStr(p + strlen(XHTML1), XHTML1_url)) {
         html->DocType = DT_XHTML;
         html->DocTypeVersion = 1.0f;
      } else if (!strncmp(p, XHTML11, strlen(XHTML11)) &&
                 dStriAsciiStr(p + strlen(XHTML11), XHTML11_url)) {
         html->DocType = DT_XHTML;
         html->DocTypeVersion = 1.1f;
      } else if (!strncmp(p, HTML40, strlen(HTML40))) {
         html->DocType = DT_HTML;
         html->DocTypeVersion = 4.0f;
      } else if (!strncmp(p, HTML32, strlen(HTML32))) {
         html->DocType = DT_HTML;
         html->DocTypeVersion = 3.2f;
      } else if (!strncmp(p, HTML20, strlen(HTML20))) {
         html->DocType = DT_HTML;
         html->DocTypeVersion = 2.0f;
      }
   } else if (!dStrAsciiCasecmp(ntag, "<!DOCTYPE html>") ||
              !dStrAsciiCasecmp(ntag, "<!DOCTYPE html >") ||
              !dStrAsciiCasecmp(ntag,
                           "<!DOCTYPE html SYSTEM \"about:legacy-compat\">") ||
              !dStrAsciiCasecmp(ntag,
                             "<!DOCTYPE html SYSTEM 'about:legacy-compat'>")) {
      html->DocType = DT_HTML;
      html->DocTypeVersion = 5.0f;
   }
   if (html->DocType == DT_NONE) {
      html->DocType = DT_UNRECOGNIZED;
      BUG_MSG("DOCTYPE not recognized: ('%s').", ntag);
   }
   dFree(ntag);
}

/**
 * Handle open HTML element
 */
static void Html_tag_open_html(DilloHtml *html, const char *tag, int tagsize)
{
   /* The IN_HTML flag will be kept set until at IN_EOF condition.
    * This allows to handle pages with multiple or uneven HTML tags */

   if (!(html->InFlags & IN_HTML))
      html->InFlags |= IN_HTML;
   if (html->Num_HTML < UCHAR_MAX)
      ++html->Num_HTML;

   if (html->Num_HTML > 1) {
      BUG_MSG("<html> was already open.");
      html->ReqTagClose = true;
   }
}

/**
 * Handle close HTML element.
 */
static void Html_tag_close_html(DilloHtml *html)
{
   _MSG("Html_tag_close_html: Num_HTML=%d\n", html->Num_HTML);

  /* As some Tag soup pages use multiple HTML tags, this function
   * gets called only on EOF and upon and extra HTML open.
   * Also, we defer clearing the IN_HTML flag until IN_EOF */
}

/**
 * Handle open HEAD element.
 */
static void Html_tag_open_head(DilloHtml *html, const char *tag, int tagsize)
{
   if (html->InFlags & IN_BODY) {
      BUG_MSG("<head> must go before the BODY section.");
      html->ReqTagClose = true;
      return;
   }

   if (html->Num_HEAD < UCHAR_MAX)
      ++html->Num_HEAD;
   if (html->InFlags & IN_HEAD) {
      BUG_MSG("<head> was already open.");
      html->ReqTagClose = true;
   } else if (html->Num_HEAD > 1) {
      BUG_MSG("<head> already finished -- ignoring.");
      html->ReqTagClose = true;
   } else {
      html->InFlags |= IN_HEAD;
   }
}

/**
 * Handle close HEAD element.
 * Note: HEAD is parsed once completely got.
 */
static void Html_tag_close_head(DilloHtml *html)
{
   if (html->InFlags & IN_HEAD) {
      if (html->Num_HEAD == 1) {
         /* match for the well formed start of HEAD section */
         if (html->Num_TITLE == 0)
            BUG_MSG("<head> lacks <title>.");

         html->InFlags &= ~IN_HEAD;

         /* charset is already set, load remote stylesheets now */
         for (int i = 0; i < html->cssUrls->size(); i++) {
            a_Html_load_stylesheet(html, html->cssUrls->get(i),
                                   html->cssUrlOrders->get(i));
         }
      } else if (html->Num_HEAD > 1) {
         --html->Num_HEAD;
      }
   } else {
      /* not reached, see Html_tag_cleanup_at_close() */
   }
}

/**
 * Handle open TITLE.
 * calls stash init, where the title string will be stored
 */
static void Html_tag_open_title(DilloHtml *html, const char *tag, int tagsize)
{
   /* fill the stash buffer so TITLE content can be ignored
    * when not valid, redundant or outside HEAD section */
   a_Html_stash_init(html);

   if (html->InFlags & IN_HEAD) {
      if (html->Num_TITLE < UCHAR_MAX)
         ++html->Num_TITLE;
      if (html->Num_TITLE > 1)
         BUG_MSG("Redundant <title>.");
   } else {
      BUG_MSG("<title> must be inside <head> -- ignoring.");
   }
}

/**
 * Handle close TITLE.
 * set page-title in the browser window and in the history.
 */
static void Html_tag_close_title(DilloHtml *html)
{
   /* title is only valid inside HEAD */
   if (html->InFlags & IN_HEAD && html->Num_TITLE == 1) {
      /* Ignore empty titles: <title></title> */
      char *title = html->Stash->str;
      if (!title || title[0] == '\0')
         return;
      a_UIcmd_set_page_title(html->bw, title);
      a_History_set_title_by_url(html->page_url, title);
   }
}

/**
 * Handle open SCRIPT.
 * initializes stash, where the embedded code will be stored.
 * MODE_VERBATIM is used because MODE_STASH catches entities.
 */
static void Html_tag_open_script(DilloHtml *html, const char *tag, int tagsize)
{
   a_Html_stash_init(html);
   S_TOP(html)->parse_mode = DILLO_HTML_PARSE_MODE_VERBATIM;
}

/**
 * Handle close SCRIPT
 */
static void Html_tag_close_script(DilloHtml *html)
{
   /* eventually the stash will be sent to an interpreter for parsing */
}

/**
 * Handle open STYLE.
 * Store contents in the stash where the style sheet interpreter can get it.
 */
static void Html_tag_open_style(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;

   html->loadCssFromStash = true;

   if (!(attrbuf = a_Html_get_attr(html, tag, tagsize, "type"))) {
      if (html->DocType != DT_HTML || html->DocTypeVersion <= 4.01f)
         BUG_MSG("<style> requires type attribute.");
   } else if (dStrAsciiCasecmp(attrbuf, "text/css")) {
      html->loadCssFromStash = false;
   }
   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "media")) &&
       dStrAsciiCasecmp(attrbuf, "all") && !dStriAsciiStr(attrbuf, "screen")) {
      /* HTML 4.01 sec. 6.13 says that media descriptors are case-sensitive,
       * but sec. 14.2.3 says that the attribute is case-insensitive.
       * TODO can be a comma-separated list.
       * TODO handheld.
       */
      html->loadCssFromStash = false;
   }

   a_Html_stash_init(html);
   S_TOP(html)->parse_mode = DILLO_HTML_PARSE_MODE_VERBATIM;
}

/**
 * Handle close STYLE.
 */
static void Html_tag_close_style(DilloHtml *html)
{
   if (prefs.parse_embedded_css && html->loadCssFromStash)
      html->styleEngine->parse(html, html->base_url, html->Stash->str,
                               html->Stash->len, CSS_ORIGIN_AUTHOR,
                               html->cssSheetCounter++);
}

/*
 * <BODY>
 */
static void Html_tag_open_body(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;
   int32_t color;
   style::Color *bgColor;
   style::StyleImage *bgImage;
   style::BackgroundRepeat bgRepeat;
   style::BackgroundAttachment bgAttachment;
   style::Length bgPositionX, bgPositionY;
   style::Length bgSizeX, bgSizeY;
   int bgSizeKeyword;

   _MSG("Html_tag_open_body Num_BODY=%d\n", html->Num_BODY);
   if (!(html->InFlags & IN_BODY))
      html->InFlags |= IN_BODY;
   if (html->Num_BODY < UCHAR_MAX)
      ++html->Num_BODY;

   if (html->Num_BODY > 1) {
      BUG_MSG("<body> was already open.");
      html->ReqTagClose = true;
      return;
   }

   if (html->InFlags & IN_HEAD) {
      /* if we're here, it's bad XHTML, no need to recover */
      BUG_MSG("Unclosed <head>.");
   }

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "bgcolor"))) {
      color = a_Html_color_parse(html, attrbuf, -1);

      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("<body> bgcolor attribute is obsolete.");

      if (color != -1)
         html->styleEngine->setNonCssHint (CSS_PROPERTY_BACKGROUND_COLOR,
                                           CSS_TYPE_COLOR, color);
   }

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "text"))) {
      color = a_Html_color_parse(html, attrbuf, -1);

      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("<body> text attribute is obsolete.");

      if (color != -1)
         html->styleEngine->setNonCssHint (CSS_PROPERTY_COLOR,
                                           CSS_TYPE_COLOR, color);
   }

   html->restyle ();

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "link"))) {
      html->non_css_link_color = a_Html_color_parse(html, attrbuf, -1);
      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("<body> link attribute is obsolete.");
   }

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "vlink"))) {
      html->non_css_visited_color = a_Html_color_parse(html, attrbuf, -1);
      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("<body> vlink attribute is obsolete.");
   }

   html->dw->setStyle (html->style ());

   bgColor = html->styleEngine->backgroundColor ();

bgColor = html->styleEngine->backgroundColor ();

   /* If no explicit background color is set, check if page prefers dark mode */
   int effective_cs = prefs.effective_color_scheme;

   /* Fallback to meta tag if not resolved (shouldn't happen, but safe) */
   if (effective_cs == 0) {
      if (S_TOP(html)->color_scheme != 0) {
         if (S_TOP(html)->color_scheme & 2)  /* dark is preferred */
            effective_cs = 2;
         else if (S_TOP(html)->color_scheme & 1)
            effective_cs = 1;
      } else {
         effective_cs = 2;  /* default to dark */
      }
   }
   if (effective_cs == 2) {
      /* Dark mode preferred - use black background */
      bgColor = Color::create (HT2LT(html), 0x000000);
   }

   if (bgColor)
      HT2LT(html)->setBgColor(bgColor);
   bgImage = html->styleEngine->backgroundImage (&bgRepeat, &bgAttachment,
                                                 &bgPositionX, &bgPositionY,
                                                 &bgSizeX, &bgSizeY,
                                                 &bgSizeKeyword);
   if (bgImage)
      HT2LT(html)->setBgImage(bgImage, bgRepeat, bgAttachment, bgPositionX,
                              bgPositionY, bgSizeX, bgSizeY, bgSizeKeyword);

   /* Also set body element's background to transparent in dark mode,
 * so the layout's dark background shows through the body element */
   if (effective_cs == 2) {
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BACKGROUND_COLOR,
                                        CSS_TYPE_ENUM,
                                        0);  /* 0 = transparent */
   }

   /* Determine a color for visited links.
    * This color is computed once per page and used for immediate feedback
    * when clicking a link.
    * On reload style including color for visited links is computed properly
    * according to CSS.
    */
   html->startElement (i_A);
   html->styleEngine->setPseudoVisited ();
   if (html->non_css_visited_color != -1) {
      html->styleEngine->setNonCssHint (CSS_PROPERTY_COLOR, CSS_TYPE_COLOR,
                                        html->non_css_visited_color);
   }
   html->visited_color = html->style ()->color->getColor ();
   html->styleEngine->endElement (i_A);

   if (prefs.contrast_visited_color) {
      /* get a color that has a "safe distance" from text, link and bg */
      html->visited_color =
         a_Color_vc(html->visited_color,
            html->style ()->color->getColor(),
            html->non_css_link_color,
            html->backgroundStyle()->backgroundColor->getColor());
   }


   S_TOP(html)->parse_mode = DILLO_HTML_PARSE_MODE_BODY;
}

/*
 * BODY
 */
static void Html_tag_close_body(DilloHtml *html)
{
   _MSG("Html_tag_close_body: Num_BODY=%d\n", html->Num_BODY);

  /* As some Tag soup pages use multiple BODY tags, this function
   * gets called only on EOF and upon and extra BODY open.
   * Also, we defer clearing the IN_BODY flag until IN_EOF */
}

/*
 * <P>
 * TODO: what's the point between adding the parbreak before and
 *       after the push?
 */
static void Html_tag_open_p(DilloHtml *html, const char *tag, int tagsize)
{
   CssPropertyList props;

   a_Html_tag_set_align_attr (html, tag, tagsize);
}

/*
 * <FRAME>, <IFRAME>
 * TODO: This is just a temporary fix while real frame support
 *       isn't finished. Imitates lynx/w3m's frames.
 */
static void Html_tag_open_frame (DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;
   DilloUrl *url;
   CssPropertyList props;

   if (!(attrbuf = a_Html_get_attr(html, tag, tagsize, "src")))
      return;

   if (!(url = a_Html_url_new(html, attrbuf, NULL, 0)))
      return;

   if (a_Capi_get_flags_with_redirection(url) & CAPI_IsCached) {
      /* visited frame */
      html->styleEngine->setPseudoVisited ();
   } else {
      /* unvisited frame */
      html->styleEngine->setPseudoLink ();
   }

   html->styleEngine->setNonCssHint (PROPERTY_X_LINK, CSS_TYPE_INTEGER,
                                     Html_set_new_link(html,&url));
}

static void
 Html_tag_content_frame (DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;
   char *src;
   Textblock *textblock;
   Widget *bullet;

   textblock = HT2TB(html);

   if (!(attrbuf = a_Html_get_attr(html, tag, tagsize, "src")))
      return;

   src = dStrdup(attrbuf);

   textblock->addParbreak (5, html->wordStyle ());

   bullet = new Bullet();
   textblock->addWidget(bullet, html->wordStyle ());
   textblock->addSpace(html->wordStyle ());

   if (D_ASCII_TOLOWER(tag[1]) == 'i') {
      /* IFRAME usually comes with very long advertising/spying URLS,
       * to not break rendering we will force name="IFRAME" */
      textblock->addText ("IFRAME", html->wordStyle ());

   } else {
      /* FRAME:
       * If 'name' tag is present use it, if not use 'src' value */
      if (!(attrbuf = a_Html_get_attr(html, tag, tagsize, "name"))) {
         textblock->addText (src, html->wordStyle ());
      } else {
         textblock->addText (attrbuf, html->wordStyle ());
      }
   }

   textblock->addParbreak (5, html->wordStyle ());

   dFree(src);
}

/*
 * <FRAMESET>
 * TODO: This is just a temporary fix while real frame support
 *       isn't finished. Imitates lynx/w3m's frames.
 */
static void Html_tag_content_frameset (DilloHtml *html,
                                    const char *tag, int tagsize)
{
   HT2TB(html)->addParbreak (9, html->wordStyle ());
   HT2TB(html)->addText("--FRAME--", html->wordStyle ());
   Html_add_textblock(html, true, 5, false);
}

/*
 * <H1> | <H2> | <H3> | <H4> | <H5> | <H6>
 */
static void Html_tag_open_h(DilloHtml *html, const char *tag, int tagsize)
{
   a_Html_tag_set_align_attr (html, tag, tagsize);

   a_Html_stash_init(html);
   S_TOP(html)->parse_mode =
      DILLO_HTML_PARSE_MODE_STASH_AND_BODY;
}

/*
 * <BR>
 */
static void Html_tag_content_br(DilloHtml *html, const char *tag, int tagsize)
{
   HT2TB(html)->addLinebreak (html->wordStyle ());
}

/*
 * <FONT>
 */
static void Html_tag_open_font(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;
   char *fontFamily = NULL;
   int32_t color;

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "color"))) {
      if (prefs.contrast_visited_color && html->InVisitedLink) {
         color = html->visited_color;
      } else {
         /* use the tag-specified color */
         color = a_Html_color_parse(html, attrbuf, -1);
      }
      if (color != -1)
         html->styleEngine->setNonCssHint (CSS_PROPERTY_COLOR,
                                           CSS_TYPE_COLOR, color);
   }

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "face"))) {
      fontFamily = dStrdup(attrbuf);
       html->styleEngine->setNonCssHint (CSS_PROPERTY_FONT_FAMILY,
                                         CSS_TYPE_SYMBOL, fontFamily);
   }

   dFree(fontFamily);
}

/*
 * <ABBR>
 */
static void Html_tag_open_abbr(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;

   html->styleEngine->inheritBackgroundColor ();

   if (prefs.show_tooltip &&
       (attrbuf = a_Html_get_attr(html, tag, tagsize, "title"))) {

      html->styleEngine->setNonCssHint (PROPERTY_X_TOOLTIP, CSS_TYPE_STRING,
                                        attrbuf);
   }
}

/**
 * Read image-associated tag attributes and create new image.
 */
void a_Html_common_image_attrs(DilloHtml *html, const char *tag, int tagsize)
{
   char *width_ptr, *height_ptr;
   const char *attrbuf;
   CssLength l_w = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);
   CssLength l_h = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);
   int w = 0, h = 0;

   if (prefs.show_tooltip &&
       (attrbuf = a_Html_get_attr(html, tag, tagsize, "title"))) {
      html->styleEngine->setNonCssHint(PROPERTY_X_TOOLTIP, CSS_TYPE_STRING,
                                       attrbuf);
   }
   width_ptr = a_Html_get_attr_wdef(html, tag, tagsize, "width", NULL);
   height_ptr = a_Html_get_attr_wdef(html, tag, tagsize, "height", NULL);
   // Check for malicious values
   // TODO: the same for percentage and relative lengths.
   if (width_ptr) {
      l_w = a_Html_parse_length (html, width_ptr);
      w = (int) (CSS_LENGTH_TYPE(l_w) == CSS_LENGTH_TYPE_PX ?
                 CSS_LENGTH_VALUE(l_w) : 0);
   }
   if (height_ptr) {
      l_h = a_Html_parse_length (html, height_ptr);
      h = (int) (CSS_LENGTH_TYPE(l_h) == CSS_LENGTH_TYPE_PX ?
                 CSS_LENGTH_VALUE(l_h) : 0);
   }
   /* Check for suspicious image size request that would cause
    * an excessive amount of memory to be allocated for the
    * image buffer.
    * Be careful to avoid integer overflows during the checks.
    * There is an additional check in dw/image.cc to catch cases
    * where only one dimension is given and the image is scaled
    * preserving its original aspect ratio.
    * Size requests passed via CSS are also checked there.
    */
   if (w < 0 || h < 0 ||
       w > IMAGE_MAX_AREA || h > IMAGE_MAX_AREA ||
       (h > 0 && w > IMAGE_MAX_AREA / h)) {
      dFree(width_ptr);
      dFree(height_ptr);
      width_ptr = height_ptr = NULL;
      MSG("a_Html_common_image_attrs: suspicious image size request %d x %d\n",
          w, h);
   } else {
      if (CSS_LENGTH_TYPE(l_w) != CSS_LENGTH_TYPE_AUTO)
         html->styleEngine->setNonCssHint (CSS_PROPERTY_WIDTH,
                                           CSS_TYPE_LENGTH_PERCENTAGE, l_w);
      if (CSS_LENGTH_TYPE(l_h) != CSS_LENGTH_TYPE_AUTO)
         html->styleEngine->setNonCssHint (CSS_PROPERTY_HEIGHT,
                                           CSS_TYPE_LENGTH_PERCENTAGE, l_h);
   }

   /* TODO: we should scale the image respecting its ratio.
    *       As the image size is not known at this time, maybe a flag
    *       can be set to scale it later.
   if ((width_ptr && !height_ptr) || (height_ptr && !width_ptr))
      [...]
   */

   /* x_img is an index to a list of {url,image} pairs.
    * We know a_Html_image_new() will use size() as its next index */
   html->styleEngine->setNonCssHint (PROPERTY_X_IMG, CSS_TYPE_INTEGER,
                                     html->images->size());


   dFree(width_ptr);
   dFree(height_ptr);
}

DilloImage *a_Html_image_new(DilloHtml *html, const char *tag, int tagsize)
{
   return a_Html_image_new2(html, tag, tagsize, "src");
}

DilloImage *a_Html_image_new2(DilloHtml *html, const char *tag, int tagsize,
                              const char *attr)
{
   bool load_now;
   char *alt_ptr;
   const char *attrbuf;
   DilloUrl *url;
   DilloImage *image;

   if (!(attrbuf = a_Html_get_attr(html, tag, tagsize, attr)) ||
       !(url = a_Html_url_new(html, attrbuf, NULL, 0)))
      return NULL;

   alt_ptr = a_Html_get_attr_wdef(html, tag, tagsize, "alt", NULL);
   if (!alt_ptr || !*alt_ptr) {
      dFree(alt_ptr);
      alt_ptr = dStrdup("[IMG]");
   } else if (alt_ptr) {
      char *new_alt = dStrconcat("[IMG] ", alt_ptr, NULL);
      dFree(alt_ptr);
      alt_ptr = new_alt;
   }

   dw::Image *dw = new dw::Image(alt_ptr, prefs.mark_unloaded_images);
   a_Html_set_widget_label (html, dw);
   image =
      a_Image_new(html->dw->getLayout(), (void*)(dw::core::ImgRenderer*)dw, 0, 0);
   
   a_Image_ref(image);

   if (HT2TB(html)->getBgColor())
      image->bg_color = HT2TB(html)->getBgColor()->getColor();

   if (HT2TB(html)->getFgColor())
      image->fg_color = HT2TB(html)->getFgColor()->getColor();

   DilloHtmlImage *hi = dNew(DilloHtmlImage, 1);
   hi->url = url;
   html->images->increase();
   html->images->set(html->images->size() - 1, hi);

   load_now = prefs.load_images ||
              !dStrAsciiCasecmp(URL_SCHEME(url), "data") ||
              (a_Capi_get_flags_with_redirection(url) & CAPI_IsCached);

   if (load_now && Html_load_image(html->bw, url, html->page_url, image)) {
      // hi->image is NULL if dillo tries to load the image immediately
      hi->image = NULL;
      a_Image_unref(image);
   } else {
      // otherwise a reference is kept in html->images
      hi->image = image;
   }

   dFree(alt_ptr);
   return image;
}

/**
 * Tell cache to retrieve image
 */
static bool Html_load_image(BrowserWindow *bw, DilloUrl *url,
                            const DilloUrl *requester, DilloImage *Image)
{
   DilloWeb *Web;
   int ClientKey;
   /* Fill a Web structure for the cache query */
   Web = a_Web_new(bw, url, requester);
   Web->Image = Image;
   a_Image_ref(Image);
   Web->flags |= WEB_Image;
   /* Request image data from the cache */
   if ((ClientKey = a_Capi_open_url(Web, NULL, NULL)) != 0) {
      a_Bw_add_client(bw, ClientKey, 0);
      a_Bw_add_url(bw, url);
   }
   return ClientKey != 0;
}

/*
 * Add an inline-level widget (e.g. an image). When it appears directly
 * inside a flex container, it becomes a flex item of that container
 * instead of inline content of the current textblock.
 */
static void Html_add_inline_widget(DilloHtml *html, dw::core::Widget *widget)
{
   /* Inside a display:none subtree nothing may render. display_none is
    * inherited down the stack (Html_push_tag copies the whole state), so
    * checking the top state covers every depth. All current callers
    * pre-check (img/object content functions are guarded at dispatch,
    * Html_tag_close_svg checks before creating the widget), so ownership
    * stays with the caller here. */
   if (!a_Html_should_display(html)) {
      _MSG("Html_add_inline_widget: skipping %s[%s] inside display:none subtree\n",
           widget->getClassName (), widget->getDebugLabel ());
      return;
   }
   for (int k = html->stack->size() - 1; k > 0; k--) {
      DilloHtmlState *st = html->stack->getRef(k);
      if (st->flex) {
         widget->setStyle (html->style ());
         _MSG("Html_add_inline_widget: %s[%s] -> flex item of %s\n",
              widget->getClassName (), widget->getDebugLabel (),
              st->flex->getDebugLabel ());
         ((dw::Flex*)st->flex)->add (widget);
         return;
      }
      if (st->textblock != html->stack->getRef(k - 1)->textblock)
         break; /* a box (flex item etc.) was created at this level */
   }
   HT2TB(html)->addWidget (widget, html->style ());
   HT2TB(html)->addBreakOption (html->style (), false);
}

/*
 * <CANVAS>
 * Without JavaScript a canvas never paints anything, but it is still a
 * replaced element whose intrinsic dimensions come from the width/height
 * content attributes (default 300x150, per HTML spec). This makes the
 * widespread aspect-ratio-holder pattern work: root.cz gallery tiles use
 * <canvas width="160" height="90"> styled with display:block;
 * visibility:hidden; width:100%; height:auto to hold the 16:9 shape of
 * the tile while the actual image is lazy-loaded via data-src (which
 * needs JS), and pin the photo-count badge to its bottom-right corner.
 * Note: unlike <img>, a_Html_common_image_attrs() must not be called
 * here -- it sets the PROPERTY_X_IMG hint with html->images->size() as
 * index, which would corrupt the image list indexing (canvas loads no
 * image).
 */
static void Html_tag_open_canvas(DilloHtml *html, const char *tag, int tagsize)
{
   char *width_ptr, *height_ptr;
   CssLength l_w = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);
   CssLength l_h = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);

   width_ptr = a_Html_get_attr_wdef(html, tag, tagsize, "width", NULL);
   height_ptr = a_Html_get_attr_wdef(html, tag, tagsize, "height", NULL);

   /* Like <img>, the attributes are presentational hints: CSS overrides
    * them (e.g. width:100%;height:auto keeps the attribute ratio). */
   if (width_ptr) {
      l_w = a_Html_parse_length (html, width_ptr);
      if (CSS_LENGTH_TYPE(l_w) != CSS_LENGTH_TYPE_AUTO)
         html->styleEngine->setNonCssHint (CSS_PROPERTY_WIDTH,
                                           CSS_TYPE_LENGTH_PERCENTAGE, l_w);
   }
   if (height_ptr) {
      l_h = a_Html_parse_length (html, height_ptr);
      if (CSS_LENGTH_TYPE(l_h) != CSS_LENGTH_TYPE_AUTO)
         html->styleEngine->setNonCssHint (CSS_PROPERTY_HEIGHT,
                                           CSS_TYPE_LENGTH_PERCENTAGE, l_h);
   }

   dFree(width_ptr);
   dFree(height_ptr);
}

static void Html_tag_content_canvas(DilloHtml *html, const char *tag,
                                    int tagsize)
{
   char *width_ptr, *height_ptr;
   int w = 300, h = 150; /* HTML spec default intrinsic dimensions */
   CssLength l;

   width_ptr = a_Html_get_attr_wdef(html, tag, tagsize, "width", NULL);
   height_ptr = a_Html_get_attr_wdef(html, tag, tagsize, "height", NULL);
   if (width_ptr) {
      l = a_Html_parse_length (html, width_ptr);
      if (CSS_LENGTH_TYPE(l) == CSS_LENGTH_TYPE_PX && CSS_LENGTH_VALUE(l) > 0)
         w = (int) CSS_LENGTH_VALUE(l);
   }
   if (height_ptr) {
      l = a_Html_parse_length (html, height_ptr);
      if (CSS_LENGTH_TYPE(l) == CSS_LENGTH_TYPE_PX && CSS_LENGTH_VALUE(l) > 0)
         h = (int) CSS_LENGTH_VALUE(l);
   }

   /* A canvas without scripting is a replaced element that never paints:
    * dw::Image without a buffer draws only its widget box (background,
    * borders), and visibility:hidden (the usual holder styling) skips
    * even that while keeping the layout space. */
   dw::Image *dwi = new dw::Image (NULL, false);
   a_Html_set_widget_label (html, dwi);
   dwi->setIntrinsicSize (w, h);
   Html_add_inline_widget (html, dwi);

   /* Fallback content inside <canvas> must not render: vibedillo
    * supports canvas as a replaced element, and per the HTML spec the
    * fallback content is only shown by browsers WITHOUT canvas
    * support. display_none suppresses everything created until
    * </canvas> pops this state (text, spaces, widgets, generated
    * content); nested fallback tags inherit the flag through
    * Html_push_tag's state copy. The canvas widget itself was already
    * added above and is unaffected. Note this runs after the display
    * switch, so e.g. display:block canvases still get their block
    * box. */
   S_TOP(html)->display_none = true;

   dFree(width_ptr);
   dFree(height_ptr);
}

static void Html_tag_open_img(DilloHtml *html, const char *tag, int tagsize)
{
   int border;
   const char *attrbuf;

   a_Html_common_image_attrs(html, tag, tagsize);

   /* Spacing to the left and right */
   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "hspace"))) {
      int space = strtol(attrbuf, NULL, 10);
      if (space > 0) {
         CssLength len = CSS_CREATE_LENGTH(space, CSS_LENGTH_TYPE_PX);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_MARGIN_LEFT,
                                           CSS_TYPE_LENGTH_PERCENTAGE, len);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_MARGIN_RIGHT,
                                           CSS_TYPE_LENGTH_PERCENTAGE, len);
      }
   }

   /* Spacing at the top and bottom */
   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "vspace"))) {
      int space = strtol(attrbuf, NULL, 10);
      if (space > 0) {
         CssLength len = CSS_CREATE_LENGTH(space, CSS_LENGTH_TYPE_PX);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_MARGIN_TOP,
                                           CSS_TYPE_LENGTH_PERCENTAGE, len);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_MARGIN_BOTTOM,
                                           CSS_TYPE_LENGTH_PERCENTAGE, len);
      }
   }

   /* Border */
   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "border"))) {
      border = strtol(attrbuf, NULL, 10);
      if (border >= 0) {
         CssLength b = CSS_CREATE_LENGTH(border, CSS_LENGTH_TYPE_PX);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_TOP_WIDTH,
                                           CSS_TYPE_LENGTH_PERCENTAGE, b);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_BOTTOM_WIDTH,
                                           CSS_TYPE_LENGTH_PERCENTAGE, b);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_LEFT_WIDTH,
                                           CSS_TYPE_LENGTH_PERCENTAGE, b);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_RIGHT_WIDTH,
                                           CSS_TYPE_LENGTH_PERCENTAGE, b);

         html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_TOP_STYLE,
                                           CSS_TYPE_ENUM, BORDER_SOLID);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_BOTTOM_STYLE,
                                           CSS_TYPE_ENUM, BORDER_SOLID);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_LEFT_STYLE,
                                           CSS_TYPE_ENUM, BORDER_SOLID);
         html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_RIGHT_STYLE,
                                           CSS_TYPE_ENUM, BORDER_SOLID);
      }
   }

}

/**
 * Create a new Image struct and request the image-url to the cache.
 * (If it either hits or misses, is not relevant here; that's up to the
 *  cache functions)
 */
static void Html_tag_content_img(DilloHtml *html, const char *tag, int tagsize)
{
   DilloImage *Image;
   DilloUrl *usemap_url;
   const char *attrbuf;

   /* This avoids loading images. Useful for viewing suspicious HTML email. */
   if (URL_FLAGS(html->base_url) & URL_SpamSafe)
      return;

   Image = a_Html_image_new(html, tag, tagsize);
   if (!Image)
      return;

   usemap_url = NULL;
   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "usemap")))
      /* TODO: usemap URLs outside of the document are not used. */
      usemap_url = a_Html_url_new(html, attrbuf, NULL, 0);

   // At this point, we know that Image->ir represents an image
   // widget. Notice that the order of the casts matters, because of
   // multiple inheritance.
   dw::Image *dwi = (dw::Image*)(dw::core::ImgRenderer*)Image->img_rndr;
   Html_add_inline_widget(html, dwi);

   /* Image maps */
   if (a_Html_get_attr(html, tag, tagsize, "ismap")) {
      dwi->setIsMap();
      _MSG("  Html_tag_open_img: server-side map (ISMAP)\n");
   } else if (html->style ()->x_link != -1 &&
              usemap_url == NULL) {
      /* For simple links, we have to suppress the "image_pressed" signal.
       * This is overridden for USEMAP images. */
//    a_Dw_widget_set_button_sensitive (IM2DW(Image->dw), FALSE);
   }

   if (usemap_url) {
      dwi->setUseMap(&html->maps, new ::object::String(URL_STR(usemap_url)));
      a_Url_free (usemap_url);
   }
}

/*
 * <map>
 */
static void Html_tag_content_map(DilloHtml *html, const char *tag, int tagsize)
{
   char *hash_name;
   const char *attrbuf;
   DilloUrl *url;

   if (html->InFlags & IN_MAP) {
      BUG_MSG("Nested <map>.");
   } else {
      if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "name"))) {
         html->InFlags |= IN_MAP;
         hash_name = dStrconcat("#", attrbuf, NULL);
         url = a_Html_url_new(html, hash_name, NULL, 0);
         html->maps.startNewMap(new ::object::String(URL_STR(url)));
         a_Url_free (url);
         dFree(hash_name);
      } else {
         BUG_MSG("<map> requires name attribute.");
      }
   }
}

/**
 * Handle close <MAP>.
 */
static void Html_tag_close_map(DilloHtml *html)
{
   /* This is a hack for the perhaps frivolous feature of drawing image map
    * shapes when there is no image to display. If this map is defined after
    * an image that has not been loaded (img != NULL), tell the image to
    * redraw. (It will only do so if it uses a map.)
    */
   for (int i = 0; i < html->images->size(); i++) {
      DilloImage *img = html->images->get(i)->image;

      if (img) {
         // At this point, we know that img->ir represents an image
         // widget. (Really? Is this assumption safe?) Notice that the
         // order of the casts matters, because of multiple
         // inheritance.
         dw::Image *dwi = (dw::Image*)(dw::core::ImgRenderer*)img->img_rndr;
         dwi->forceMapRedraw();
      }
   }
   html->InFlags &= ~IN_MAP;
}

/**
 * Read coords in a string, returning a vector of ints.
 */
static
misc::SimpleVector<int> *Html_read_coords(DilloHtml *html, const char *str)
{
   int coord;
   const char *tail = str;
   char *newtail = NULL;
   misc::SimpleVector<int> *coords = new misc::SimpleVector<int> (4);

   while (1) {
      coord = strtol(tail, &newtail, 10);
      if (coord == 0 && newtail == tail)
         break;
      coords->increase();
      coords->set(coords->size() - 1, coord);
      while (dIsspace(*newtail))
         newtail++;
      if (!*newtail)
         break;
      if (*newtail != ',') {
         BUG_MSG("<area> coords must be integers separated by commas.");
      }
      tail = newtail + 1;
   }

   return coords;
}

/*
 * <AREA>
 */
static void
 Html_tag_content_area(DilloHtml *html, const char *tag, int tagsize)
{
   enum types {UNKNOWN, RECTANGLE, CIRCLE, POLYGON, BACKGROUND};
   types type;
   misc::SimpleVector<int> *coords = NULL;
   DilloUrl* url;
   const char *attrbuf;
   int link = -1;
   Shape *shape = NULL;

   if (!(html->InFlags & IN_MAP)) {
      BUG_MSG("<area> not inside <map>.");
      return;
   }
   attrbuf = a_Html_get_attr(html, tag, tagsize, "shape");

   if (!attrbuf || !*attrbuf || !dStrAsciiCasecmp(attrbuf, "rect")) {
      /* the default shape is a rectangle */
      type = RECTANGLE;
   } else if (dStrAsciiCasecmp(attrbuf, "default") == 0) {
      /* "default" is the background */
      type = BACKGROUND;
   } else if (dStrAsciiCasecmp(attrbuf, "circle") == 0) {
      type = CIRCLE;
   } else if (dStrnAsciiCasecmp(attrbuf, "poly", 4) == 0) {
      type = POLYGON;
   } else {
      BUG_MSG("<area> unknown shape: '%s'.", attrbuf);
      type = UNKNOWN;
   }
   if (type == RECTANGLE || type == CIRCLE || type == POLYGON) {
      if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "coords"))) {
         coords = Html_read_coords(html, attrbuf);

         if (type == RECTANGLE) {
            if (coords->size() != 4)
               BUG_MSG("<area> rectangle must have four coordinate values.");
            if (coords->size() >= 4)
               shape = new Rectangle(coords->get(0),
                                     coords->get(1),
                                     coords->get(2) - coords->get(0),
                                     coords->get(3) - coords->get(1));
         } else if (type == CIRCLE) {
            if (coords->size() != 3)
               BUG_MSG("<area> circle must have three coordinate values.");
            if (coords->size() >= 3)
               shape = new Circle(coords->get(0), coords->get(1),
                                  coords->get(2));
         } else if (type == POLYGON) {
            Polygon *poly;
            int i;
            if (coords->size() % 2)
               BUG_MSG("<area> polygon with odd number of coordinates.");
            shape = poly = new Polygon();
            for (i = 0; i < (coords->size() / 2); i++)
               poly->addPoint(coords->get(2*i), coords->get(2*i + 1));
         }
         delete(coords);
      }
   }
   if (shape != NULL || type == BACKGROUND) {
      if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "href"))) {
         url = a_Html_url_new(html, attrbuf, NULL, 0);
         dReturn_if_fail ( url != NULL );

         link = Html_set_new_link(html, &url);
      }
      if (type == BACKGROUND)
         html->maps.setCurrentMapDefaultLink(link);
      else
         html->maps.addShapeToCurrentMap(shape, link);
   }
}

/*
 * <OBJECT>
 * Simply provide a link if the object is something downloadable.
 */
static void Html_tag_open_object(DilloHtml *html, const char *tag, int tagsize)
{
   DilloUrl *url, *base_url = NULL;
   const char *attrbuf;

   S_TOP(html)->object_is_image = false;

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "codebase"))) {
      base_url = a_Html_url_new(html, attrbuf, NULL, 0);
   }

   /* NB: a_Html_get_attr() returns a pointer into a shared buffer, so
    * "type" must be queried before "data" (which is used below). */
   const char *type = a_Html_get_attr(html, tag, tagsize, "type");
   bool typeIsImage = type && strncasecmp(type, "image/", 6) == 0;

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "data"))) {
      /* An <object> is rendered as an image when its type is an image
       * type (or the data: URL says so); otherwise its nested content is
       * the fallback and gets rendered normally. */
      bool isImage = typeIsImage ||
                     strncasecmp(attrbuf, "data:image/", 11) == 0;

      if (isImage) {
         S_TOP(html)->object_is_image = true;
         a_Html_common_image_attrs(html, tag, tagsize);
      } else {
         url = a_Html_url_new(html, attrbuf,
                              URL_STR(base_url), (base_url != NULL));
         dReturn_if_fail ( url != NULL );

         if (a_Capi_get_flags_with_redirection(url) & CAPI_IsCached) {
            html->styleEngine->setPseudoVisited ();
         } else {
            html->styleEngine->setPseudoLink ();
         }

         html->styleEngine->setNonCssHint(PROPERTY_X_LINK, CSS_TYPE_INTEGER,
                                          Html_set_new_link(html, &url));
      }
   }
   a_Url_free(base_url);
}

static void Html_tag_content_object(DilloHtml *html, const char *tag,
                                    int tagsize)
{
   if (S_TOP(html)->object_is_image) {
      DilloImage *Image;

      /* This avoids loading images (e.g. for suspicious HTML email). */
      if (URL_FLAGS(html->base_url) & URL_SpamSafe)
         return;

      Image = a_Html_image_new2(html, tag, tagsize, "data");
      if (!Image)
         return;

      dw::Image *dwi = (dw::Image*)(dw::core::ImgRenderer*)Image->img_rndr;
      Html_add_inline_widget(html, dwi);

      /* The image is the object's content; skip the nested fallback
       * content (nested <object>/text), as in real fallback handling. */
      S_TOP(html)->display_none = true;
   }
   /* Non-image objects render their nested fallback content normally. */
}

/*
 * <VIDEO>
 * Provide a link to the video.
 */
static void Html_tag_open_video(DilloHtml *html, const char *tag, int tagsize)
{
   DilloUrl *url;
   const char *attrbuf;

   if (html->InFlags & IN_MEDIA) {
      MSG("<video> not handled when already inside a media element.\n");
      return;
   }
   /* TODO: poster attr */

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "src"))) {
      url = a_Html_url_new(html, attrbuf, NULL, 0);
      dReturn_if_fail ( url != NULL );

      if (a_Capi_get_flags_with_redirection(url) & CAPI_IsCached) {
         html->styleEngine->setPseudoVisited ();
      } else {
         html->styleEngine->setPseudoLink ();
      }

      html->styleEngine->setNonCssHint(PROPERTY_X_LINK, CSS_TYPE_INTEGER,
                                       Html_set_new_link(html, &url));

      HT2TB(html)->addText("[VIDEO]", html->wordStyle ());
   }
   html->InFlags |= IN_MEDIA;
}

/*
 * <AUDIO>
 * Provide a link to the audio.
 */
static void Html_tag_open_audio(DilloHtml *html, const char *tag, int tagsize)
{
   DilloUrl *url;
   const char *attrbuf;

   if (html->InFlags & IN_MEDIA) {
      MSG("<audio> not handled when already inside a media element.\n");
      return;
   }

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "src"))) {
      url = a_Html_url_new(html, attrbuf, NULL, 0);
      dReturn_if_fail ( url != NULL );

      if (a_Capi_get_flags_with_redirection(url) & CAPI_IsCached) {
         html->styleEngine->setPseudoVisited ();
      } else {
         html->styleEngine->setPseudoLink ();
      }

      html->styleEngine->setNonCssHint(PROPERTY_X_LINK, CSS_TYPE_INTEGER,
                                       Html_set_new_link(html, &url));

      HT2TB(html)->addText("[AUDIO]", html->wordStyle ());
   }
   html->InFlags |= IN_MEDIA;
}

/*
 * <SOURCE>
 * Media resource; provide a link to its address.
 */
static void Html_tag_open_source(DilloHtml *html, const char *tag,
                                    int tagsize)
{
   const char *attrbuf;

   if (!(html->InFlags & IN_MEDIA)) {
      // Can also be inside a picture element.
      // BUG_MSG("<source> not inside a media element.");
      return;
   }
   if (!(attrbuf = a_Html_get_attr(html, tag, tagsize, "src"))) {
      BUG_MSG("<source> requires src attribute.");
      return;
   } else {
      DilloUrl *url = a_Html_url_new(html, attrbuf, NULL, 0);

      dReturn_if_fail ( url != NULL );

      if (a_Capi_get_flags_with_redirection(url) & CAPI_IsCached) {
         html->styleEngine->setPseudoVisited ();
      } else {
         html->styleEngine->setPseudoLink ();
      }
      html->styleEngine->setNonCssHint(PROPERTY_X_LINK, CSS_TYPE_INTEGER,
                                       Html_set_new_link(html, &url));
   }
}

static void Html_tag_content_source(DilloHtml *html, const char *tag,
                                    int tagsize)
{
   if ((html->InFlags & IN_MEDIA) && a_Html_get_attr(html, tag, tagsize,"src"))
      HT2TB(html)->addText("[MEDIA SOURCE]", html->wordStyle ());
}

/**
 * Media (AUDIO/VIDEO) close function.
 */
static void Html_tag_close_media(DilloHtml *html)
{
   html->InFlags &= ~IN_MEDIA;
}

/*
 * <EMBED>
 * Provide a link to embedded content.
 */
static void Html_tag_open_embed(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "src"))) {
      DilloUrl *url = a_Html_url_new(html, attrbuf, NULL, 0);

      dReturn_if_fail ( url != NULL );

      if (a_Capi_get_flags_with_redirection(url) & CAPI_IsCached) {
         html->styleEngine->setPseudoVisited ();
      } else {
         html->styleEngine->setPseudoLink ();
      }

      html->styleEngine->setNonCssHint(PROPERTY_X_LINK, CSS_TYPE_INTEGER,
                                       Html_set_new_link(html, &url));
   }
}

static void Html_tag_content_embed(DilloHtml *html,const char *tag,int tagsize)
{
   if (a_Html_get_attr(html, tag, tagsize, "src"))
      HT2TB(html)->addText("[EMBED]", html->wordStyle ());
}

/**
 * Test and extract the link from a javascript instruction.
 */
static const char* Html_get_javascript_link(DilloHtml *html)
{
   size_t i;
   char ch, *p1, *p2;
   Dstr *Buf = html->attr_data;

   if (dStrnAsciiCasecmp("javascript", Buf->str, 10) == 0) {
      i = strcspn(Buf->str, "'\"");
      ch = Buf->str[i];
      if ((ch == '"' || ch == '\'') &&
          (p2 = strchr(Buf->str + i + 1 , ch))) {
         p1 = Buf->str + i;
         BUG_MSG("Link depends on javascript().");
         dStr_truncate(Buf, p2 - Buf->str);
         dStr_erase(Buf, 0, p1 - Buf->str + 1);
      }
   }
   return Buf->str;
}

/**
 * Register an anchor for this page.
 */
static void Html_add_anchor(DilloHtml *html, const char *name)
{
   _MSG("Registering ANCHOR: %s\n", name);
   if (!HT2TB(html)->addAnchor (name, html->style ()))
      BUG_MSG("Anchor names must be unique within the document (\"%s\").",
              name);
   /*
    * According to Sec. 12.2.1 of the HTML 4.01 spec, "anchor names that
    * differ only in case may not appear in the same document", but
    * "comparisons between fragment identifiers and anchor names must be
    * done by exact (case-sensitive) match." We ignore the case issue and
    * always test for exact matches. Moreover, what does uppercase mean
    * for Unicode characters outside the ASCII range?
    */
}

/*
 * <A>
 */
static void Html_tag_open_a(DilloHtml *html, const char *tag, int tagsize)
{
   DilloUrl *url;
   const char *attrbuf;

   /* TODO: add support for MAP with A HREF */
   html->InFlags |= IN_A;
   if (html->InFlags & IN_MAP)
      Html_tag_content_area(html, tag, tagsize);

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "href"))) {
      /* if it's a javascript link, extract the reference. */
      if (D_ASCII_TOLOWER(attrbuf[0]) == 'j')
         attrbuf = Html_get_javascript_link(html);

      url = a_Html_url_new(html, attrbuf, NULL, 0);
      dReturn_if_fail ( url != NULL );

      if (a_Capi_get_flags_with_redirection(url) & CAPI_IsCached) {
         html->InVisitedLink = true;
         html->styleEngine->setPseudoVisited ();
         if (html->non_css_visited_color != -1)
            html->styleEngine->setNonCssHint(CSS_PROPERTY_COLOR,
                                             CSS_TYPE_COLOR,
                                             html->non_css_visited_color);
      } else {
         html->styleEngine->setPseudoLink ();
         if (html->non_css_link_color != -1)
            html->styleEngine->setNonCssHint(CSS_PROPERTY_COLOR,
                                             CSS_TYPE_COLOR,
                                             html->non_css_link_color);
      }

      html->styleEngine->setNonCssHint (PROPERTY_X_LINK, CSS_TYPE_INTEGER,
                                        Html_set_new_link(html, &url));
   }
   if (prefs.show_tooltip &&
       (attrbuf = a_Html_get_attr(html, tag, tagsize, "title"))) {
      html->styleEngine->setNonCssHint (PROPERTY_X_TOOLTIP, CSS_TYPE_STRING,
                                        attrbuf);
   }

   html->styleEngine->inheritBackgroundColor ();

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "name"))) {
      char *nameVal;
      const char *id = html->styleEngine->getId ();

      if (prefs.show_extra_warnings)
         Html_check_name_val(html, attrbuf, "name");

      nameVal = a_Url_decode_hex_str(attrbuf);

      if (nameVal) {
         /* We compare the "id" value with the url-decoded "name" value */
         if (!id || strcmp(nameVal, id)) {
            if (id)
               BUG_MSG("In <a>, id ('%s') and name ('%s') attributes differ.",
                        id, nameVal);
            Html_add_anchor(html, nameVal);
         }

         dFree(nameVal);
      }
   }
}

/*
 * <A> close function
 */
static void Html_tag_close_a(DilloHtml *html)
{
   html->InFlags &= ~IN_A;
   html->InVisitedLink = false;
}

/*
 * <BLOCKQUOTE>
 */
static void Html_tag_open_blockquote(DilloHtml *html,
                                     const char *tag, int tagsize)
{
   /* Flex items get their textblock from Html_display_flex_item(). */
   if (html->stack->getRef(html->stack->size() - 2)->flex_container)
      return;
   /* Out-of-flow elements (e.g. floated) get their textblock, without
    * extra breaks, from the generic display handling. */
   Html_add_textblock(html, Html_must_add_breaks(html), 9, false);
}

/*
 * <Q>
 */
static void Html_tag_open_q(DilloHtml *html, const char *tag, int tagsize)
{
   /*
    * Left Double Quotation Mark, which is wrong in many cases, but
    * should at least be widely recognized.
    */
   const char *U201C = "\xe2\x80\x9c";

   html->styleEngine->inheritBackgroundColor ();
   HT2TB(html)->addText (U201C, html->wordStyle ());
}

/*
 * </Q>
 */
static void Html_tag_close_q(DilloHtml *html)
{
   /* Right Double Quotation Mark */
   const char *U201D = "\xe2\x80\x9d";

   HT2TB(html)->addText (U201D, html->wordStyle ());
}

/*
 * Handle the <UL> tag.
 */
static void Html_tag_open_ul(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;
   ListStyleType list_style_type;

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "type"))) {

      /* list_style_type explicitly defined */
      if (dStrAsciiCasecmp(attrbuf, "disc") == 0)
         list_style_type = LIST_STYLE_TYPE_DISC;
      else if (dStrAsciiCasecmp(attrbuf, "circle") == 0)
         list_style_type = LIST_STYLE_TYPE_CIRCLE;
      else if (dStrAsciiCasecmp(attrbuf, "square") == 0)
         list_style_type = LIST_STYLE_TYPE_SQUARE;
      else
         /* invalid value */
         list_style_type = LIST_STYLE_TYPE_DISC;

      html->styleEngine->setNonCssHint (CSS_PROPERTY_LIST_STYLE_TYPE,
                                        CSS_TYPE_ENUM, list_style_type);
      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("<ul> type attribute is obsolete.");
   }

   S_TOP(html)->list_type = HTML_LIST_UNORDERED;
   S_TOP(html)->list_number = 0;
   S_TOP(html)->ref_list_item = NULL;
}

/*
 * Handle the <DIR> or <MENU> tag.
 * (Deprecated and almost the same as <UL>)
 */
static void Html_tag_open_dir(DilloHtml *html, const char *tag, int tagsize)
{
   html->styleEngine->inheritBackgroundColor ();
   if (Html_must_add_breaks(html))
      HT2TB(html)->addParbreak (9, html->wordStyle ());

   S_TOP(html)->list_type = HTML_LIST_UNORDERED;
   S_TOP(html)->list_number = 0;
   S_TOP(html)->ref_list_item = NULL;

   if (prefs.show_extra_warnings)
      BUG_MSG("Obsolete list type; use <ul> instead.");
}

/*
 * Handle the <MENU> tag.
 */
static void Html_tag_open_menu(DilloHtml *html, const char *tag, int tagsize)
{
   /* <menu> is semantically an unordered list, like <ul>/<dir>.
    * It can contain LI and inline content, so treat it the same way.
    */
   Html_tag_open_dir(html, tag, tagsize);
}

/*
 * Handle the <OL> tag.
 */
static void Html_tag_open_ol(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;
   int n = 1;

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "type"))) {
      ListStyleType listStyleType = LIST_STYLE_TYPE_DECIMAL;

      if (*attrbuf == '1')
         listStyleType = LIST_STYLE_TYPE_DECIMAL;
      else if (*attrbuf == 'a')
         listStyleType = LIST_STYLE_TYPE_LOWER_ALPHA;
      else if (*attrbuf == 'A')
         listStyleType = LIST_STYLE_TYPE_UPPER_ALPHA;
      else if (*attrbuf == 'i')
         listStyleType = LIST_STYLE_TYPE_LOWER_ROMAN;
      else if (*attrbuf == 'I')
         listStyleType = LIST_STYLE_TYPE_UPPER_ROMAN;

      html->styleEngine->setNonCssHint (CSS_PROPERTY_LIST_STYLE_TYPE,
                                        CSS_TYPE_ENUM, listStyleType);
   }

   S_TOP(html)->list_type = HTML_LIST_ORDERED;

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "start")) &&
       (n = (int) strtol(attrbuf, NULL, 10)) < 0) {
      BUG_MSG("Illegal '-' character in START attribute; Starting from 0.");
      n = 0;
   }
   S_TOP(html)->list_number = n;
   S_TOP(html)->ref_list_item = NULL;
}

/*
 * Handle the <LI> tag.
 */
static void Html_tag_open_li(DilloHtml *html, const char *tag, int tagsize)
{
   Style *style = html->style ();
   int *list_number;
   const char *attrbuf;

   if (S_TOP(html)->list_type == HTML_LIST_NONE &&
       !(html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)) {
      /* In WHATWG's HTML5 and W3C's HTML 5.1, LI can appear within MENUs
       * of the toolbar type.
       */
      BUG_MSG("<li> outside <ul> or <ol>.");
   }

   html->InFlags |= IN_LI;

   /* Get our parent tag's variables (used as state storage) */
   list_number = &html->stack->getRef(html->stack->size()-2)->list_number;

   if (style->listStyleType >= LIST_STYLE_TYPE_DECIMAL) {
      // ordered
      if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "value")) &&
          (*list_number = strtol(attrbuf, NULL, 10)) < 0) {
         BUG_MSG("Illegal negative list value attribute; Starting from 0.");
         *list_number = 0;
      }
   }
}

/*
 * Close <LI>.
 */
static void Html_tag_close_li(DilloHtml *html)
{
   html->InFlags &= ~IN_LI;
   ((ListItem *)html->dw)->flush ();
}

/*
 * <HR>
 */
static void Html_tag_open_hr(DilloHtml *html, const char *tag, int tagsize)
{
   char *width_ptr;
   const char *attrbuf;
   int32_t size = 0;

   width_ptr = a_Html_get_attr_wdef(html, tag, tagsize, "width", NULL);
   if (width_ptr) {
      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("<hr> width attribute is obsolete.");
      html->styleEngine->setNonCssHint (CSS_PROPERTY_WIDTH,
                                        CSS_TYPE_LENGTH_PERCENTAGE,
                                        a_Html_parse_length (html, width_ptr));
      dFree(width_ptr);
   }

   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "size"))) {
      size = strtol(attrbuf, NULL, 10);
      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("<hr> size attribute is obsolete.");
   }

   a_Html_tag_set_align_attr(html, tag, tagsize);

   /* TODO: evaluate attribute */
   if (a_Html_get_attr(html, tag, tagsize, "noshade")) {
      if (html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
         BUG_MSG("<hr> noshade attribute is obsolete.");
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_TOP_STYLE,
                                        CSS_TYPE_ENUM, BORDER_SOLID);
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_BOTTOM_STYLE,
                                        CSS_TYPE_ENUM, BORDER_SOLID);
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_LEFT_STYLE,
                                        CSS_TYPE_ENUM, BORDER_SOLID);
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_RIGHT_STYLE,
                                        CSS_TYPE_ENUM, BORDER_SOLID);

      if (size <= 0)
         size = 1;
   }

   if (size > 0) {
      CssLength size_top = CSS_CREATE_LENGTH ((size+1)/2, CSS_LENGTH_TYPE_PX);
      CssLength size_bottom = CSS_CREATE_LENGTH (size / 2, CSS_LENGTH_TYPE_PX);
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_TOP_WIDTH,
                                        CSS_TYPE_LENGTH_PERCENTAGE, size_top);
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_LEFT_WIDTH,
                                        CSS_TYPE_LENGTH_PERCENTAGE, size_top);
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_BOTTOM_WIDTH,
                                        CSS_TYPE_LENGTH_PERCENTAGE,
                                        size_bottom);
      html->styleEngine->setNonCssHint (CSS_PROPERTY_BORDER_RIGHT_WIDTH,
                                        CSS_TYPE_LENGTH_PERCENTAGE,
                                        size_bottom);
   }

}

static void Html_tag_content_hr(DilloHtml *html, const char *tag, int tagsize)
{
   Widget *hruler;
   bool add_breaks = Html_must_add_breaks(html);

   if (add_breaks)
      HT2TB(html)->addParbreak (5, html->wordStyle ());

   hruler = new Ruler();
   hruler->setStyle (html->style ());
   HT2TB(html)->addWidget (hruler, html->style ());
   if (add_breaks)
      HT2TB(html)->addParbreak (5, html->wordStyle ());
}

/*
 * <DL>
 */
static void Html_tag_open_dl(DilloHtml *html, const char *tag, int tagsize)
{
   /* may want to actually do some stuff here. */
   html->styleEngine->inheritBackgroundColor ();
   if (Html_must_add_breaks(html))
      HT2TB(html)->addParbreak (9, html->wordStyle ());
}

/*
 * <DT>
 */
static void Html_tag_open_dt(DilloHtml *html, const char *tag, int tagsize)
{
   html->styleEngine->inheritBackgroundColor ();
   if (Html_must_add_breaks(html))
      HT2TB(html)->addParbreak (9, html->wordStyle ());
}

/*
 * <DD>
 */
static void Html_tag_open_dd(DilloHtml *html, const char *tag, int tagsize)
{
   /* Flex items get their textblock from Html_display_flex_item(). */
   if (html->stack->getRef(html->stack->size() - 2)->flex_container)
      return;
   /* Out-of-flow elements (e.g. floated) get their textblock, without
    * extra breaks, from the generic display handling: a break before the
    * widget would push the float's anchor onto the next line. */
   Html_add_textblock(html, Html_must_add_breaks(html), 9, false);
}

/*
 * <PRE>
 */
static void Html_tag_open_pre(DilloHtml *html, const char *tag, int tagsize)
{
   html->styleEngine->inheritBackgroundColor ();
   if (Html_must_add_breaks(html))
      HT2TB(html)->addParbreak (9, html->wordStyle ());

   html->InFlags |= IN_PRE;
}

/*
 * Custom close for <PRE>
 */
static void Html_tag_close_pre(DilloHtml *html)
{
   html->InFlags &= ~IN_PRE;
}

/**
 * Check whether a tag is in the "excluding" element set for PRE.
 * Excl. Set = {IMG, OBJECT, APPLET, BIG, SMALL, SUB, SUP, FONT, BASEFONT}
 */
static int Html_tag_pre_excludes(DilloHtml *html, int tag_idx)
{
   if (!(html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)) {
      /* HTML5 doesn't say anything about excluding elements */
      const char *es_set[] = {"img", "object", "applet", "big", "small", "sub",
                              "sup", "font", "basefont", NULL};
      static int ei_set[10], i;

      /* initialize array */
      if (!ei_set[0])
         for (i = 0; es_set[i]; ++i)
            ei_set[i] = a_Html_tag_index(es_set[i]);

      for (i = 0; ei_set[i]; ++i)
         if (tag_idx == ei_set[i])
            return 1;
   }
   return 0;
}

/**
 * Update the document's content type information based on meta tag data.
 */
static void Html_update_content_type(DilloHtml *html, const char *content)
{
   const char *new_content = a_Capi_set_content_type(html->page_url, content,
                                                     "meta");
   /* Cannot ask cache whether the content type was changed, as
    * this code in another bw might have already changed it for us.
    */
   if (a_Misc_content_type_cmp(html->content_type, new_content)) {
      html->stop_parser = true; /* The cache buffer is no longer valid */
      a_UIcmd_repush(html->bw);
   }
}

/**
 * Handle META
 * We do not support http-equiv=refresh with delay>0 because it's
 * non standard, (the HTML 4.01 SPEC recommends explicitly to avoid it).
 * More info at:
 *   http://lists.w3.org/Archives/Public/www-html/2000Feb/thread.html#msg232
 * Instant client-side redirects (delay=0) are supported:
 *   http://www.w3.org/TR/2008/NOTE-WCAG20-TECHS-20081211/H76.html
 *
 * TODO: Note that we're sending custom HTML while still IN_HEAD. This
 * is a hackish way to put the message. A much cleaner approach is to
 * build a custom widget for it.
 */
static void Html_tag_open_meta(DilloHtml *html, const char *tag, int tagsize)
{
   const char meta_template[] =
"<table width='100%%'><tr><td bgcolor='#ee0000'>Warning:</td>\n"
" <td bgcolor='#8899aa' width='100%%'>\n"
" This page uses the NON-STANDARD meta refresh tag.<br> The HTML 4.01 SPEC\n"
" (sec 7.4.4) recommends explicitly to avoid it.</td></tr>\n"
" <tr><td bgcolor='#a0a0a0' colspan='2'>The author wanted you to go\n"
" <a href='%s'>here</a>%s</td></tr></table><br>\n";

   const char *p, *equiv, *charset, *content;
   char delay_str[64], *mr_url;
   DilloUrl *new_url;
   int delay;

   /* only valid inside HEAD */
   if (!(html->InFlags & IN_HEAD)) {
      if (!((html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f) &&
            a_Html_get_attr(html, tag, tagsize, "itemprop"))) {
         /* With the HTML 5.1 draft spec, meta with itemprop may appear
          * in the body.
          */
         BUG_MSG("This <meta> element must be inside the HEAD section.");
      }
      return;
   }

   if ((equiv = a_Html_get_attr(html, tag, tagsize, "http-equiv"))) {
      if (!dStrAsciiCasecmp(equiv, "refresh") &&
          (content = a_Html_get_attr(html, tag, tagsize, "content"))) {

         /* Get delay, if present, and make a message with it */
         if ((delay = strtol(content, NULL, 0))) {
            snprintf(delay_str, 64, " after %d second%s.",
                     delay, (delay > 1) ? "s" : "");
         } else {
            sprintf(delay_str, ".");
         }
         /* Skip to anything after "URL=" or ";" if "URL=" is not found */
         int has_url = 1;
         if ((p = dStriAsciiStr(content, "url=")))
            content = p + strlen("url=");
         else if ((p = strstr(content, ";")))
            content = p + strlen(";");
         else
            has_url = 0;

         if (has_url) {
            /* Handle the case of a quoted URL */
            if (*content == '"' || *content == '\'') {
               if ((p = strchr(content + 1, *content)))
                  mr_url = dStrndup(content + 1, p - content - 1);
               else
                  mr_url = dStrdup(content + 1);
            } else {
               mr_url = dStrdup(content);
            }
         } else {
            mr_url = dStrdup("");
         }

         new_url = a_Html_url_new(html, mr_url, NULL, 0);

         if (a_Url_cmp(html->base_url, new_url) == 0) {
            /* redirection loop, or empty url string: ignore */
            BUG_MSG("<meta> refresh: %s.",
                    *mr_url ? "redirection loop" : "no target URL");
         } else if (delay == 0) {
            /* zero-delay redirection */
            html->stop_parser = true;
            if (URL_FLAGS(html->base_url) & URL_SpamSafe) {
               a_UIcmd_set_msg(html->bw,
                  "WARNING: local URL with META refresh.  Aborting.");
            } else if (a_Capi_dpi_verify_request(html->bw, new_url)) {
               a_UIcmd_redirection0((void*)html->bw, new_url);
            }
         } else {
            /* Send a custom HTML message.
             * TODO: This is a hairy hack,
             *       It'd be much better to build a widget. */
            Dstr *ds_msg = dStr_sized_new(256);
            dStr_sprintf(ds_msg, meta_template, URL_STR(new_url), delay_str);
            {
               int o_InFlags = html->InFlags;
               int o_TagSoup = html->TagSoup;
               html->InFlags = IN_BODY + IN_META_HACK;
               html->TagSoup = false;
               Html_write_raw(html, ds_msg->str, ds_msg->len, 0);
               html->TagSoup = o_TagSoup;
               html->InFlags = o_InFlags;
            }
            dStr_free(ds_msg, 1);
         }
         a_Url_free(new_url);
         dFree(mr_url);

      } else if (!dStrAsciiCasecmp(equiv, "content-type") &&
                 (content = a_Html_get_attr(html, tag, tagsize, "content"))) {
         _MSG("Html_tag_open_meta: content={%s}\n", content);
         Html_update_content_type(html, content);
      }
   } else if (html->DocType == DT_HTML && html->DocTypeVersion == 5.0f &&
              (charset = a_Html_get_attr(html, tag, tagsize, "charset"))) {
      char *content = dStrconcat("text/html; charset=", charset, NULL);

      Html_update_content_type(html, content);
      dFree(content);
   } else if ((content = a_Html_get_attr(html, tag, tagsize, "name")) &&
              !dStrAsciiCasecmp(content, "color-scheme")) {
      /* <meta name="color-scheme" content="..."> */
      const char *scheme = a_Html_get_attr(html, tag, tagsize, "content");
      int cs = 0;
      if (scheme) {
         if (dStriAsciiStr(scheme, "dark"))
            cs |= 2;
         if (dStriAsciiStr(scheme, "light"))
            cs |= 1;
      }
      if (cs && html->stack->size() >= 2) {
         /* Set on parent stack item (head), since meta is a void tag
          * and its stack item will be replaced by the next tag. */
         html->stack->getRef(html->stack->size() - 2)->color_scheme = cs;
      }
   }
}

/**
 * Called by the network engine when a stylesheet has new data.
 */
static void Html_css_load_callback(int Op, CacheClient_t *Client)
{
   _MSG("Html_css_load_callback: Op=%d\n", Op);
   if (Op) { /* EOF */
      BrowserWindow *bw = ((DilloWeb *)Client->Web)->bw;
      /* Repush when we've got them all */
      if (--bw->NumPendingStyleSheets == 0)
         a_UIcmd_repush(bw);
   }
}

/**
 * Decode a data: URL (RFC 2397) into its content. Returns a newly
 * allocated string, or NULL when the URL is not a valid data: URL.
 */
static char *Html_data_url_content(const DilloUrl *url, int *len)
{
   char *mime = NULL;
   unsigned char *data = NULL;
   size_t size = 0;

   if (dStrAsciiCasecmp(URL_SCHEME(url), "data") ||
       !proto_data_decode_url(URL_STR(url), &mime, &data, &size)) {
      dFree(mime);
      dFree(data);
      return NULL;
   }
   dFree(mime);
   *len = (int)size;
   return (char *)data;
}

/**
 * Tell cache to retrieve a stylesheet
 */
void a_Html_load_stylesheet(DilloHtml *html, DilloUrl *url, int sheetOrder)
{
   char *data;
   int len;

   dReturn_if (url == NULL || ! prefs.load_stylesheets);

   /* data: URLs are decoded inline, without going through the cache */
   if (!dStrAsciiCasecmp(URL_SCHEME(url), "data")) {
      if ((data = Html_data_url_content(url, &len))) {
         html->styleEngine->parse(html, url, data, len, CSS_ORIGIN_AUTHOR,
                                  sheetOrder);
         dFree(data);
      }
      return;
   }

   _MSG("Html_load_stylesheet: ");
   if ((a_Capi_get_flags_with_redirection(url) & CAPI_Completed) &&
       a_Capi_get_buf(url, &data, &len)) {
      _MSG("cached URL=%s len=%d", URL_STR(url), len);
      if (strncmp("@charset \"", data, 10) == 0) {
         char *endq = strchr(data+10, '"');

         if (endq && (endq - data <= 51)) {
            /* IANA limits charset names to 40 characters */
            char *content_type;

            *endq = '\0';
            content_type = dStrconcat("text/css; charset=", data+10, NULL);
            *endq = '"';
            a_Capi_unref_buf(url);
            a_Capi_set_content_type(url, content_type, "meta");
            dFree(content_type);
            a_Capi_get_buf(url, &data, &len);
         }
      }
      html->styleEngine->parse(html, url, data, len, CSS_ORIGIN_AUTHOR,
                               sheetOrder);
      a_Capi_unref_buf(url);
   } else {
      /* Fill a Web structure for the cache query */
      int ClientKey;
      DilloWeb *Web = a_Web_new(html->bw, url, html->page_url);
      Web->flags |= WEB_Stylesheet;
      if ((ClientKey = a_Capi_open_url(Web, Html_css_load_callback, NULL))) {
         ++html->bw->NumPendingStyleSheets;
         a_Bw_add_client(html->bw, ClientKey, 0);
         a_Bw_add_url(html->bw, url);
         MSG("NumPendingStyleSheets=%d\n", html->bw->NumPendingStyleSheets);
      }
   }
   _MSG("\n");
}

/**
 * Parse the LINK element (Only CSS stylesheets by now).
 * (If it either hits or misses, is not relevant here; that's up to the
 *  cache functions)
 *
 * TODO: How will we know when to use "handheld"? Ask the html->bw->ui for
 * screen dimensions, or a dillorc preference.
 */
static void Html_tag_open_link(DilloHtml *html, const char *tag, int tagsize)
{
   DilloUrl *url;
   const char *attrbuf;

   //char *tag_str = dStrndup(tag, tagsize);
   //MSG("Html_tag_open_link(): %s\n", tag_str);
   //dFree(tag_str);

   /* When viewing suspicious HTML email, don't load LINK */
   dReturn_if (URL_FLAGS(html->base_url) & URL_SpamSafe);

   /* Remote stylesheets enabled? */
   dReturn_if_fail (prefs.load_stylesheets);

   /* CSS stylesheet link? */
   bool isStylesheet = false;
   if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "rel")) &&
       dStriAsciiStr(attrbuf, "stylesheet")) /* rel is a token list */
      isStylesheet = true;

   /* Ignore LINK outside HEAD - except stylesheets: HTML5 allows
    * rel=stylesheet in the body (github.com puts module stylesheets
    * inside <react-partial> elements there), and link with itemprop
    * may appear in the body per the HTML 5.1 draft. */
   if (!(html->InFlags & IN_HEAD) && !isStylesheet) {
      if (!((html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f) &&
            a_Html_get_attr(html, tag, tagsize, "itemprop"))) {
         BUG_MSG("This <link> element must be inside the HEAD section.");
      }
      return;
   }
   if (!isStylesheet)
      return;

   /* IMPLIED attributes? */
   if (((attrbuf = a_Html_get_attr(html, tag, tagsize, "type")) &&
        dStrAsciiCasecmp(attrbuf, "text/css")) ||
       ((attrbuf = a_Html_get_attr(html, tag, tagsize, "media")) &&
        !dStriAsciiStr(attrbuf, "screen") && dStrAsciiCasecmp(attrbuf, "all")))
      return;

   if (!(attrbuf = a_Html_get_attr(html, tag, tagsize, "href")) ||
       !(url = a_Html_url_new(html, attrbuf, NULL, 0)))
      return;

   if (html->InFlags & IN_HEAD) {
      _MSG("  Html_tag_open_link(): addCssUrl %s\n", URL_STR(url));
      html->addCssUrl(url, html->cssSheetCounter++);
   } else {
      /* Stylesheet link in the body: HEAD was already closed, so load
       * it right away. The pending-stylesheet counter makes the UI
       * repush the document once it arrives, and the re-parse then
       * picks it up from the cache like a HEAD stylesheet. */
      _MSG("  Html_tag_open_link(): body stylesheet, loading now %s\n",
           URL_STR(url));
      a_Html_load_stylesheet(html, url, html->cssSheetCounter++);
   }
   a_Url_free(url);
}

/**
 * Set the Document Base URI
 */
static void Html_tag_open_base(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;
   DilloUrl *BaseUrl;

   if (html->InFlags & IN_HEAD) {
      if ((attrbuf = a_Html_get_attr(html, tag, tagsize, "href"))) {
         bool_t html5 = html->DocType == DT_HTML &&
                        html->DocTypeVersion >= 5.0f;

         BaseUrl = html5 ? a_Html_url_new(html, attrbuf, NULL, 0) :
                           a_Html_url_new(html, attrbuf, "", 1);

         if (html5 || URL_SCHEME_(BaseUrl)) {
            /* Pass the URL_SpamSafe flag to the new base url */
            a_Url_set_flags(
               BaseUrl, URL_FLAGS(html->base_url) & URL_SpamSafe);
            a_Url_free(html->base_url);
            html->base_url = BaseUrl;
         } else {
            BUG_MSG("<base> URI is relative (it MUST be absolute).");
            a_Url_free(BaseUrl);
         }
      }
   } else {
      BUG_MSG("<base> not inside HEAD section.");
   }
}

static void Html_tag_open_default(DilloHtml *html,const char *tag,int tagsize)
{
   html->styleEngine->inheritBackgroundColor();
}

/*
 * <SPAN>
 */
static void Html_tag_open_span(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;

   html->styleEngine->inheritBackgroundColor();

   if (prefs.show_tooltip &&
       (attrbuf = a_Html_get_attr(html, tag, tagsize, "title"))) {

      html->styleEngine->setNonCssHint (PROPERTY_X_TOOLTIP, CSS_TYPE_STRING,
                                        attrbuf);
   }
}

/*
 * html5 sectioning stuff: article aside nav section header footer
 */
static void Html_tag_open_sectioning(DilloHtml *html, const char *tag,
                                     int tagsize)
{
   const char *attrbuf;

   if (prefs.show_tooltip &&
       (attrbuf = a_Html_get_attr(html, tag, tagsize, "title"))) {

      html->styleEngine->setNonCssHint (PROPERTY_X_TOOLTIP, CSS_TYPE_STRING,
                                        attrbuf);
   }
}

/*
 * <DIV> (TODO: make a complete implementation)
 */
static void Html_tag_open_div(DilloHtml *html, const char *tag, int tagsize)
{
   a_Html_tag_set_align_attr (html, tag, tagsize);
   Html_tag_open_sectioning(html, tag, tagsize);
}

/*
 * Inline SVG image whose fill="currentColor" follows the CSS color of
 * its context. The SVG source is kept and re-rasterized whenever the
 * effective color changes, so the icon reverses colors along with the
 * text when an ancestor widget switches to its :hover style (e.g. the
 * walley.org project buttons: on hover the button background becomes
 * solid accent and the icon must turn dark like the label).
 *
 * The tint color is taken from the parent widget chain, starting at
 * the parent: the image's own style belongs to the <svg> element and
 * never switches, while the flex container of an enclosing link
 * switches to its hover style (carrying the hover color) when the
 * link is hovered.
 */
class HtmlSvgImage : public dw::Image
{
private:
   char *svgData;
   int svgLen;
   int lastTint;

   int computeTint ()
   {
      /* Walk the parent chain. Intermediate wrappers (e.g. the flex
       * item Textblock created for the <svg> element itself) carry a
       * static copy of the inherited color and never switch styles,
       * so prefer the nearest ancestor whose style belongs to a
       * :hover pair (hoverCapable, set on both variants by
       * setHoverStyle): that ancestor switches on :hover and its
       * current color is the dynamic one (e.g. the flex container of
       * an enclosing link). */
      int fallback = -1;
      for (dw::core::Widget *w = getParent (); w; w = w->getParent ()) {
         dw::core::style::Style *s = w->getStyle ();
         if (!s || !s->color)
            continue;
         int c = s->color->getColor () & 0xffffff;
         if (fallback < 0)
            fallback = c;
         if (s->hoverCapable)
            return c;
      }
      if (fallback >= 0)
         return fallback;
      if (getStyle () && getStyle ()->color)
         return getStyle ()->color->getColor () & 0xffffff;
      return lastTint;
   }

protected:
   void draw (dw::core::View *view, dw::core::Rectangle *area,
              dw::core::DrawingContext *context)
   {
      int tint = computeTint ();
      if (tint != lastTint) {
         int w = 0, h = 0;
         void *imgbuf = a_Svg_rasterize_inline (layout, svgData, svgLen,
                                                &w, &h, tint);
         if (imgbuf && w > 0 && h > 0) {
            _MSG ("HtmlSvgImage::draw: re-tint 0x%06x -> 0x%06x (%dx%d)\n",
                  lastTint, tint, w, h);
            lastTint = tint;
            replaceBuffer ((dw::core::Imgbuf *) imgbuf);
         }
         if (imgbuf)
            a_Imgbuf_unref (imgbuf);
      }
      dw::Image::draw (view, area, context);
   }

public:
   HtmlSvgImage (const char *alt, const char *svg, int len, int initialTint)
      : dw::Image (alt, false)
   {
      svgData = dStrndup (svg, len);
      svgLen = len;
      lastTint = initialTint & 0xffffff;
      _MSG ("HtmlSvgImage: created tint=0x%06x len=%d\n", lastTint, len);
   }

   ~HtmlSvgImage ()
   {
      dFree (svgData);
   }
};

/*
 * <SVG> — inline SVG element.
 * Collect the raw SVG markup (opening tag + children + closing tag) into
 * the stash, then rasterize with lunasvg on close and display as image.
 */
static void Html_tag_open_svg(DilloHtml *html, const char *tag, int tagsize)
{
   const char *attrbuf;
   a_Html_stash_init(html);
   /* Save the opening tag itself so the SVG parser sees <svg ...> ... </svg> */
   dStr_append_l(html->Stash, tag, tagsize);
   dStr_append_c(html->Stash, '\n');
   S_TOP(html)->parse_mode = DILLO_HTML_PARSE_MODE_VERBATIM;

   if (!(attrbuf = a_Html_get_attr(html, tag, tagsize, "width"))) {
      CssLength l = CSS_CREATE_LENGTH(1.0, CSS_LENGTH_TYPE_PERCENTAGE);
      html->styleEngine->setNonCssHint(CSS_PROPERTY_WIDTH,
                                       CSS_TYPE_LENGTH_PERCENTAGE, l);
   }
}


/* ------------------------------------------------------------------------- *
 * Inline SVG with external resources (<image href="http...">)
 *
 * lunasvg loads <image> resources only from data: URIs and local files,
 * so external (http/https) images are loaded through the vibedillo cache
 * asynchronously and substituted into the SVG text as data: URIs; the
 * SVG is re-rendered as each resource arrives.
 * ------------------------------------------------------------------------- */

static char *svg_base64_encode (const unsigned char *data, int len)
{
   static const char tbl[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
   char *out = dNew (char, 4 * ((len + 2) / 3) + 1);
   int i, o = 0;

   for (i = 0; i < len; i += 3) {
      unsigned v = data[i] << 16;
      if (i + 1 < len) v |= data[i + 1] << 8;
      if (i + 2 < len) v |= data[i + 2];
      out[o++] = tbl[(v >> 18) & 63];
      out[o++] = tbl[(v >> 12) & 63];
      out[o++] = (i + 1 < len) ? tbl[(v >> 6) & 63] : '=';
      out[o++] = (i + 2 < len) ? tbl[v & 63] : '=';
   }
   out[o] = '\0';
   return out;
}

static const char *svg_sniff_mime (const unsigned char *data, int len)
{
   if (len >= 8 && !memcmp (data, "\x89PNG\r\n\x1a\n", 8))
      return "image/png";
   if (len >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF)
      return "image/jpeg";
   if (len >= 4 && !memcmp (data, "GIF8", 4))
      return "image/gif";
   if (len >= 12 && !memcmp (data, "RIFF", 4) && !memcmp (data + 8, "WEBP", 4))
      return "image/webp";
   return "application/octet-stream";
}

class HtmlSvgResourceImage;

struct SvgResourceLoad {
   HtmlSvgResourceImage *widget; /* NULL once the widget is destroyed */
   std::string url;              /* original href, for substitution */
   std::string accum;            /* raw response bytes */
};

class HtmlSvgResourceImage : public dw::Image
{
private:
   std::string svgText;                  /* preprocessed SVG template */
   std::vector<SvgResourceLoad *> loads; /* pending resource loads */
   int lastW, lastH;

   void render ()
   {
      int w = 0, h = 0;
      void *imgbuf = a_Svg_render_text (svgText.c_str (), layout, &w, &h);
      if (imgbuf && w > 0 && h > 0) {
         if (w != lastW || h != lastH) {
            /* Intrinsic size changed (it may depend on a resource):
             * setBuffer() updates the layout requisition. */
            setBuffer ((dw::core::Imgbuf *)imgbuf, true);
            lastW = w;
            lastH = h;
         } else {
            replaceBuffer ((dw::core::Imgbuf *)imgbuf);
         }
         queueDraw ();
      }
      if (imgbuf)
         a_Imgbuf_unref (imgbuf);
   }

   void forgetLoad (SvgResourceLoad *load)
   {
      for (std::vector<SvgResourceLoad *>::iterator it = loads.begin ();
           it != loads.end (); ++it) {
         if (*it == load) {
            loads.erase (it);
            break;
         }
      }
   }

public:
   HtmlSvgResourceImage (const char *alt, const std::string &text,
                         int w, int h)
      : dw::Image (alt, false), svgText (text), lastW (w), lastH (h)
   { }

   ~HtmlSvgResourceImage ()
   {
      /* Detach pending loads so their callbacks become no-ops. */
      for (size_t i = 0; i < loads.size (); i++)
         loads[i]->widget = NULL;
   }

   void addLoad (SvgResourceLoad *load)
   {
      loads.push_back (load);
      load->widget = this;
   }

   void resourceArrived (SvgResourceLoad *load, const char *dataURI)
   {
      std::string::size_type pos = 0;
      size_t uriLen = strlen (dataURI);

      /* Substitute the original URL with the data: URI and re-render. */
      while ((pos = svgText.find (load->url, pos)) != std::string::npos) {
         svgText.replace (pos, load->url.length (), dataURI);
         pos += uriLen;
      }
      forgetLoad (load);
      render ();
   }

   void loadAborted (SvgResourceLoad *load)
   {
      forgetLoad (load);
   }
};

static void svg_resource_callback (int Op, CacheClient_t *Client)
{
   SvgResourceLoad *load = (SvgResourceLoad *)Client->CbData;

   if (Op == CA_Send) {
      /* The cache hands over the whole buffer received so far on every
       * CA_Send (Client->BufSize = entry data length), so assign rather
       * than append. */
      load->accum.assign ((const char *)Client->Buf, Client->BufSize);
   } else if (Op == CA_Close) {
      if (load->widget) {
         const char *mime = svg_sniff_mime (
            (const unsigned char *)load->accum.data (), load->accum.size ());
         char *b64 = svg_base64_encode (
            (const unsigned char *)load->accum.data (), load->accum.size ());
         std::string dataURI = std::string ("data:") + mime + ";base64," + b64;
         dFree (b64);
         _MSG ("svg_resource_callback: %s arrived (%d bytes)\n",
               load->url.c_str (), (int)load->accum.size ());
         load->widget->resourceArrived (load, dataURI.c_str ());
      }
      delete load;
   } else if (Op == CA_Abort) {
      if (load->widget)
         load->widget->loadAborted (load);
      delete load;
   }
}

/* Collect the hrefs of <image> elements that point outside the document
 * (http/https); data: URIs and fragment references need no loading. */
static void svg_find_external_images (const std::string &text,
                                      std::vector<std::string> &urls)
{
   std::string::size_type pos = 0;

   while ((pos = text.find ("<image", pos)) != std::string::npos) {
      std::string::size_type tagEnd = text.find ('>', pos);
      if (tagEnd == std::string::npos)
         break;
      std::string tag = text.substr (pos, tagEnd - pos);
      const char *keys[] = { "xlink:href=", "href=" };
      for (int k = 0; k < 2; k++) {
         std::string::size_type h = tag.find (keys[k]);
         if (h == std::string::npos)
            continue;
         h += strlen (keys[k]);
         if (h >= tag.size ())
            continue;
         char q = tag[h];
         if (q != '"' && q != '\'')
            continue;
         std::string::size_type e = tag.find (q, h + 1);
         if (e == std::string::npos)
            continue;
         std::string val = tag.substr (h + 1, e - h - 1);
         if (val.compare (0, 7, "http://") == 0 ||
             val.compare (0, 8, "https://") == 0)
            urls.push_back (val);
         break;
      }
      pos = tagEnd + 1;
   }
}

static void svg_start_resource_load (DilloHtml *html,
                                     HtmlSvgResourceImage *widget,
                                     const std::string &urlStr)
{
   DilloUrl *url = a_Url_new (urlStr.c_str (), URL_STR (html->page_url));
   SvgResourceLoad *load;
   DilloWeb *Web;
   int ClientKey;

   if (!url) {
      MSG_WARN ("svg_start_resource_load: bad URL '%s'\n", urlStr.c_str ());
      return;
   }
   load = new SvgResourceLoad;
   load->widget = NULL;
   load->url = urlStr;

   Web = a_Web_new (html->bw, url, html->page_url);
   Web->flags |= WEB_Image;
   ClientKey = a_Capi_open_url (Web, svg_resource_callback, load);
   if (ClientKey) {
      widget->addLoad (load);
      a_Bw_add_client (html->bw, ClientKey, 0);
      a_Bw_add_url (html->bw, url);
      _MSG ("svg_start_resource_load: loading '%s'\n", urlStr.c_str ());
   } else {
      delete load;
   }
   a_Url_free (url);
}

static void Html_tag_close_svg(DilloHtml *html)
{
#ifdef ENABLE_SVG
   dStr_append(html->Stash, "</svg>");

   /* Close-tag dispatch is not guarded by display_none (unlike content
    * functions), so an <svg> inside a display:none subtree (e.g. the
    * GitHub header's mobile toggle, hidden by a desktop media query)
    * would still rasterize and attach its widget to an ancestor flex
    * container. Skip rendering entirely in that case; the stashed
    * markup is discarded with the stash. */
   if (!a_Html_should_display(html)) {
      _MSG("Html_tag_close_svg: skipping svg inside display:none subtree\n");
      return;
   }

   /* Resolve fill="currentColor" etc. against the CSS 'color' of the
    * embedding context (the <svg> element inherits it from its parent,
    * e.g. the link color of an enclosing <a>). At close-tag time
    * html->style() is still the <svg> element's style (or its parent's,
    * which carries the same inherited color). */
   int32_t fg_color = 0;
   if (html->style () && html->style ()->color)
      fg_color = html->style ()->color->getColor () & 0xffffff;
   _MSG("Html_tag_close_svg: currentColor fg=0x%06x\n", fg_color);

   int w = 0, h = 0;
   char *svgText = a_Svg_preprocess_text (html->Stash->str,
                                          html->Stash->len, fg_color);
   std::vector<std::string> extUrls;
   void *imgbuf;
   size_t i;

   svg_find_external_images (svgText, extUrls);
   _MSG ("Html_tag_close_svg: %d external image resources\n",
         (int)extUrls.size ());

   imgbuf = a_Svg_render_text (svgText, html->dw->getLayout (), &w, &h);
   if (imgbuf && w > 0 && h > 0) {
      dw::Image *dwi;
      HtmlSvgResourceImage *rimg = NULL;

      if (!extUrls.empty ()) {
         /* lunasvg cannot fetch http(s) resources itself; they are
          * loaded through the cache and substituted as data: URIs
          * as they arrive (see HtmlSvgResourceImage). */
         rimg = new HtmlSvgResourceImage ("[SVG]", svgText, w, h);
         dwi = rimg;
      } else if (strstr (html->Stash->str, "currentColor"))
         /* Keep the source and follow the context color (see
          * HtmlSvgImage), so the icon reverses on :hover. */
         dwi = new HtmlSvgImage ("[SVG]", html->Stash->str,
                                 html->Stash->len, fg_color);
      else
         dwi = new dw::Image ("[SVG]", false);
      a_Html_set_widget_label (html, dwi);
      dwi->setBuffer((dw::core::Imgbuf*)imgbuf, true);
      Html_add_inline_widget(html, dwi);
      if (rimg)
         for (i = 0; i < extUrls.size (); i++)
            svg_start_resource_load (html, rimg, extUrls[i]);
   } else {
      /* Fallback: show the text content inside <svg> */
      HT2TB(html)->addParbreak(0, html->style());
   }
   dFree (svgText);
   if (imgbuf)
      a_Imgbuf_unref(imgbuf);
#else
   /* SVG not enabled: show fallback text content */
   HT2TB(html)->addParbreak(0, html->style());
#endif
}

/**
 * Default close for paragraph tags - pop the stack and break.
 */
static void Html_tag_close_par(DilloHtml *html)
{
   /* No break after out-of-flow elements: it would push the anchor of a
    * following float onto the next line (e.g. the <dd> after a floated
    * <dt> in the CSS1 test suite). */
   if (Html_must_add_breaks(html))
      HT2TB(html)->addParbreak (9, html->wordStyle ());
}

/*
 * <WBR> "The wbr element represents a line break opportunity."
 */
static void Html_tag_content_wbr(DilloHtml *html, const char *tag, int tagsize)
{
   HT2TB(html)->addBreakOption(html->wordStyle (), true);
}


/**
 * Function index for the open, content, and close functions for each tag.
 * (Alphabetically sorted for a binary search).
 * The open and close functions are always called. They are used for style
 * handling and HTML bug reporting.
 * Content creation (e.g. adding new widgets or text) is done in the content
 * function, which is not called in the display:none case.
 * Note: many tags don't need a content function (e.g. `<div>`, `<span>`, ...).
 *
 * Explanation for the 'Flags' field:
 *
 * @verbatim
 *   {"address", B8(01110), ...}
 *                  |||||
 *                  ||||`-- inline/block element (1/0 resp.)
 *                  |||`--- inline container
 *                  ||`---- block container
 *                  |`----- body element
 *                  `------ head element
 * @endverbatim
 *
 *   Notes:
 *     - The upper two bits are not used yet.
 *     - Empty elements have both inline and block container clear.
 *       (flow have both set)
 */

static const TagInfo Tags[] = {
 {"a", B8(01011),'R', Html_tag_open_a, NULL, Html_tag_close_a},
 {"abbr", B8(01011),'R', Html_tag_open_abbr, NULL, NULL},
 /* acronym 010101 -- obsolete in HTML5 */
 {"address", B8(01110),'R', Html_tag_open_default, NULL, Html_tag_close_par},
 {"area", B8(01001),'F', Html_tag_open_default, Html_tag_content_area, NULL},
 {"article", B8(01110),'R', Html_tag_open_sectioning, NULL, NULL},
 {"aside", B8(01110),'R', Html_tag_open_sectioning, NULL, NULL},
 {"audio", B8(01111),'R', Html_tag_open_audio, NULL, Html_tag_close_media},
 {"b", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"base", B8(10001),'F', Html_tag_open_base, NULL, NULL},
 /* basefont 010001 -- obsolete in HTML5 */
 /* bdo 010101 */
 {"big", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"blockquote", B8(01110),'R', Html_tag_open_blockquote, NULL, NULL},
 {"body", B8(01110),'O', Html_tag_open_body, NULL, Html_tag_close_body},
 {"br", B8(01001),'F', Html_tag_open_default, Html_tag_content_br, NULL},
 {"button", B8(01111),'R', Html_tag_open_button,NULL,Html_tag_close_button},
/* canvas: body element, inline element, inline AND block container
 * (transparent content model: fallback flow content). The container
 * bits keep fallback tags from triggering bad-nesting bugs that would
 * close the canvas early; the fallback itself is never rendered (see
 * Html_tag_content_canvas). */
 {"canvas", B8(01111),'R', Html_tag_open_canvas, Html_tag_content_canvas, NULL},
 /* caption */
 {"center", B8(01110),'R', Html_tag_open_default, NULL, NULL},
 {"cite", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"code", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 /* col 010010 'F' */
 /* colgroup */
 {"dd", B8(01110),'O', Html_tag_open_dd, NULL, NULL},
 {"del", B8(01111),'R', Html_tag_open_default, NULL, NULL},
 {"dfn", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"dir", B8(01100),'R', Html_tag_open_dir, NULL, Html_tag_close_par},
 /* TODO: complete <div> support! */
 {"div", B8(01110),'R', Html_tag_open_div, NULL, NULL},
 {"dl", B8(01100),'R', Html_tag_open_dl, NULL, Html_tag_close_par},
 {"dt", B8(01010),'O', Html_tag_open_dt, NULL, Html_tag_close_par},
 {"em", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"embed", B8(01001),'F', Html_tag_open_embed, Html_tag_content_embed, NULL},
 /* fieldset */
 {"figcaption", B8(01110),'R', Html_tag_open_default, NULL, NULL},
 {"figure", B8(01110),'R', Html_tag_open_default, NULL, NULL},
 {"font", B8(01011),'R', Html_tag_open_font, NULL, NULL},
 {"footer", B8(01110),'R', Html_tag_open_sectioning, NULL, NULL},
 {"form", B8(01110),'R', Html_tag_open_form, NULL, Html_tag_close_form},
 {"frame", B8(01000),'F', Html_tag_open_frame, Html_tag_content_frame, NULL},
 {"frameset", B8(01110),'R', Html_tag_open_default, Html_tag_content_frameset,
                             NULL},
 {"h1", B8(01010),'R', Html_tag_open_h, NULL, NULL},
 {"h2", B8(01010),'R', Html_tag_open_h, NULL, NULL},
 {"h3", B8(01010),'R', Html_tag_open_h, NULL, NULL},
 {"h4", B8(01010),'R', Html_tag_open_h, NULL, NULL},
 {"h5", B8(01010),'R', Html_tag_open_h, NULL, NULL},
 {"h6", B8(01010),'R', Html_tag_open_h, NULL, NULL},
 {"head", B8(10111),'O', Html_tag_open_head, NULL, Html_tag_close_head},
 {"header", B8(01110),'R', Html_tag_open_sectioning, NULL, NULL},
 {"hr", B8(01000),'F', Html_tag_open_hr, Html_tag_content_hr, NULL},
 {"html", B8(00110),'O', Html_tag_open_html, NULL, Html_tag_close_html},
 {"i", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"iframe", B8(01111),'R', Html_tag_open_frame, Html_tag_content_frame, NULL},
 {"img", B8(01001),'F', Html_tag_open_img, Html_tag_content_img, NULL},
 {"input", B8(01001),'F', Html_tag_open_input, NULL, NULL},
 {"ins", B8(01111),'R', Html_tag_open_default, NULL, NULL},
 {"isindex", B8(11001),'F', Html_tag_open_isindex, NULL, NULL},
 {"kbd", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"label", B8(01010),'R', Html_tag_open_default, NULL, NULL},
 /* legend 01?? */
 {"li", B8(01110),'O', Html_tag_open_li, NULL, Html_tag_close_li},
 {"link", B8(10001),'F', Html_tag_open_link, NULL, NULL},
 {"main", B8(01110),'R', Html_tag_open_sectioning, NULL, NULL},
 {"map", B8(01101),'R', Html_tag_open_default, Html_tag_content_map,
                        Html_tag_close_map},
 {"mark", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 /* menu: unordered list, like ul/dir; can contain LI and inline */
 {"menu", B8(01100),'R', Html_tag_open_menu, NULL, Html_tag_close_par},
 {"meta", B8(11001),'F', Html_tag_open_meta, NULL, NULL},
 {"nav", B8(01110),'R', Html_tag_open_sectioning, NULL, NULL},
 /* noframes 1011 -- obsolete in HTML5 */
 /* noscript 1011 */
 {"object", B8(11111),'R', Html_tag_open_object, Html_tag_content_object,NULL},
 {"ol", B8(01100),'R', Html_tag_open_ol, NULL, NULL},
 {"optgroup", B8(01011),'O', Html_tag_open_optgroup, NULL,
                             Html_tag_close_optgroup},
 {"option", B8(01001),'O', Html_tag_open_option, NULL, Html_tag_close_option},
 {"p", B8(01010),'O', Html_tag_open_p, NULL, NULL},
 /* param 010001 'F' */
 {"pre", B8(01010),'R', Html_tag_open_pre, NULL, Html_tag_close_pre},
 {"q", B8(01011),'R', Html_tag_open_q, NULL, Html_tag_close_q},
 {"s", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"samp", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"script", B8(11101),'R', Html_tag_open_script,NULL,Html_tag_close_script},
 {"section", B8(01110),'R', Html_tag_open_sectioning, NULL, NULL},
 {"select", B8(01011),'R', Html_tag_open_select,NULL,Html_tag_close_select},
 {"small", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"source", B8(01001),'F', Html_tag_open_source, Html_tag_content_source,NULL},
 {"span", B8(01011),'R', Html_tag_open_span, NULL, NULL},
 {"strike", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"strong", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"style", B8(10011),'R', Html_tag_open_style, NULL, Html_tag_close_style},
 {"sub", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"sup", B8(01011),'R', Html_tag_open_default, NULL, NULL},
  /* svg is phrasing content in HTML5 (inline element, like span/a), not
   * a block element: flagging it block made <p> auto-close when an
   * inline <svg> opened inside it, so the svg inherited the color of
   * the wrong parent. */
  {"svg", B8(01011),'R', Html_tag_open_svg, NULL, Html_tag_close_svg},
 {"table", B8(01100),'R', Html_tag_open_table, Html_tag_content_table, NULL},
 {"tbody", B8(01010),'O', Html_tag_open_default, NULL, NULL},
 {"td", B8(01110),'O', Html_tag_open_td, Html_tag_content_td, NULL},
 {"textarea", B8(01011),'R', Html_tag_open_textarea, Html_tag_content_textarea,
                             Html_tag_close_textarea},
 {"tfoot", B8(01010),'O', Html_tag_open_default, NULL, NULL},
 {"th", B8(01110),'O', Html_tag_open_th, Html_tag_content_th, NULL},
 {"thead", B8(01010),'O', Html_tag_open_default, NULL, NULL},
 {"title", B8(10011),'R', Html_tag_open_title, NULL, Html_tag_close_title},
 {"tr", B8(01100),'O', Html_tag_open_tr, Html_tag_content_tr, NULL},
 {"tt", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"u", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"ul", B8(01100),'R', Html_tag_open_ul, NULL, NULL},
 {"var", B8(01011),'R', Html_tag_open_default, NULL, NULL},
 {"video", B8(01111),'R', Html_tag_open_video, NULL, Html_tag_close_media},
 {"wbr", B8(01011),'F', Html_tag_open_default, Html_tag_content_wbr, NULL}
};
#define NTAGS (sizeof(Tags)/sizeof(Tags[0]))

/* Only available in C++11 and up */
#if __cpp_static_assert
static_assert(NTAGS == HTML_NTAGS,
   "Mismatch between number of tags in Tags and HTML_NTAGS");
#endif

/*
 * Compares tag from buffer ('/' or '>' or space-ended string) [p1]
 * with tag from taglist (lowercase, zero ended string) [p2]
 * Return value: as strcmp()
 */
static int Html_tag_compare(const char *p1, const char *p2)
{
   while ( *p2 ) {
      if (D_ASCII_TOLOWER(*p1) != *p2)
         return(D_ASCII_TOLOWER(*p1) - *p2);
      ++p1;
      ++p2;
   }
   return !strchr(" >/\n\r\t", *p1);
}

/**
 * Get 'tag' index.
 * return -1 if tag is not handled yet
 */
int a_Html_tag_index(const char *tag)
{
   int low, high, mid, cond;

   /* Binary search */
   low = 0;
   high = NTAGS - 1;          /* Last tag index */
   while (low <= high) {
      mid = (low + high) / 2;
      if ((cond = Html_tag_compare(tag, Tags[mid].name)) < 0 )
         high = mid - 1;
      else if (cond > 0)
         low = mid + 1;
      else
         return mid;
   }
   return -1;
}

/*
 * Build a short page-element label ("tag#id.class1.class2", truncated to
 * 159 chars) for the element currently being parsed. Returns a dStrdup'd
 * string, or NULL if there is no current element.
 */
char *a_Html_widget_label(DilloHtml *html)
{
   DoctreeNode *dn = html->styleEngine->currentDoctreeNode ();
   if (!dn)
      return NULL;

   const char *tag = (dn->element >= 0 && dn->element < (int) NTAGS) ?
                     Tags[dn->element].name : "?";
   char buf[160];
   int n = snprintf (buf, sizeof (buf), "%s", tag);
   if (n >= (int) sizeof (buf))
      n = sizeof (buf) - 1;
   if (dn->id && n > 0 && n < (int) sizeof (buf) - 1)
      n += snprintf (buf + n, sizeof (buf) - n, "#%s", dn->id);
   if (n >= (int) sizeof (buf))
      n = sizeof (buf) - 1;
   if (dn->klass) {
      for (int i = 0; i < dn->klass->size (); i++) {
         if (n <= 0 || n >= (int) sizeof (buf) - 2)
            break;
         n += snprintf (buf + n, sizeof (buf) - n, ".%s",
                        (const char *) dn->klass->get (i));
         if (n >= (int) sizeof (buf))
            n = sizeof (buf) - 1;
      }
   }
   return dStrdup (buf);
}

/*
 * Attach the page-element label of the current element to a dw widget,
 * for use in debug output (draw, queueDrawArea, event handling).
 */
void a_Html_set_widget_label(DilloHtml *html, dw::core::Widget *widget)
{
   if (!widget)
      return;
   char *label = a_Html_widget_label (html);
   widget->setDebugLabel (label);
   dFree (label);
}

/* Same, for a form-control resource (its FLTK widget is created later). */
void a_Html_set_resource_label(DilloHtml *html, dw::core::ui::Resource *res)
{
   if (!res)
      return;
   char *label = a_Html_widget_label (html);
   res->setDebugLabel (label);
   dFree (label);
}

/**
 * For elements with optional close, check whether is time to close,
 * by also following Firefox's de facto rules.
 * Called at open time.
 *
 * Return value: (1: Close, 0: Don't close)
 * --tuned for speed.
 */
static int Html_triggers_optional_close(int old_idx, int cur_idx)
{
   int Flags = Tags[cur_idx].Flags;
   if (old_idx == i_P || old_idx == i_DT) {
      /* P and DT are closed by block elements (i.e. non inline)*/
      return (!(Flags & 1));
   } else if (old_idx == i_LI) {
      /* LI closes LI
       * Note: non-flow should also close it, but FF does not. */
      return (cur_idx == i_LI);
   } else if (old_idx == i_TD || old_idx == i_TH) {
      /* TD and TH are closed by: TD, TH and TR.
       * Note: non-flow should also close it, but FF does not. */
      return (cur_idx == i_TD || cur_idx == i_TH || cur_idx == i_TR || cur_idx == i_TBODY);
   } else if (old_idx == i_TR) {
      /* TR closes TR */
      return (cur_idx == i_TR || cur_idx == i_TBODY);
   } else if (old_idx == i_DD) {
      /* DD is closed by DD and DT */
      return (cur_idx == i_DD || cur_idx == i_DT);
   } else if (old_idx == i_OPTGROUP) {
      /* i_OPTGROUP can only contain OPTION */
      return (cur_idx != i_OPTION);
   } else if (old_idx == i_OPTION) {
      return 1;  // OPTION always needs close
   }

   /* Don't close HTML, HEAD and BODY. They're handled by Html_test_section().
    * TODO: TBODY is pending */
   return 0;
}

/**
 * Check nesting and cross-nesting between BUTTON, SELECT, TEXTAREA and A.
 * The cleanup process will close any of them before opening another.
 * This is not an HTML SPEC restriction , but it avoids lots of trouble
 * inside dillo (concurrent inputs), and makes almost no sense to have.
 * return: index of the open element, -1 if none.
 */
static inline int Html_forbids_cross_nesting(const int InFlags,
                                             const int new_idx)
{
   int f = InFlags, ni = new_idx, oi = -1;
   if (f & (IN_A | IN_BUTTON | IN_SELECT | IN_TEXTAREA) &&
       (ni == i_A || ni == i_BUTTON || ni == i_SELECT || ni == i_TEXTAREA))
      oi = (f & IN_A ? i_A : f & IN_BUTTON ? i_BUTTON : f & IN_SELECT ?
            i_SELECT : f & IN_TEXTAREA ? i_TEXTAREA : 0);
   return oi;
}

/**
 * Cleanup the stack to a given index.
 *
 * 's_idx' stack index to clean up to.
 * 'new_idx' is the tag index that triggered the cleanup.
 * 'fi' forbidden tag index. -1 if allowed (most of the time).
 * 'op' cleanup operation. {'o' =  open, 'c' = close}.
 */
static void Html_tag_cleanup_to_idx(DilloHtml *html, int s_idx,
                                    int new_idx, int fi, char op)
{
   int s_top, ni = new_idx;
   while ((s_top = html->stack->size() - 1) >= s_idx) {
      int toptag_idx = S_TOP(html)->tag_idx;
      TagInfo toptag = Tags[toptag_idx];

      if (fi >= 0) {
         // forbidden nesting
         if (toptag_idx != fi)
            BUG_MSG("   Nesting cleanup - forcing close of open tag: <%s>.",
                    toptag.name);
      } else if (s_top == s_idx && op == 'c') {
         // target tag, no bug when closing.
      } else if (toptag.EndTag == 'O') {
         // optional close, that's OK
      } else if ((!(toptag.Flags & 4) &&
                  (Tags[ni].Flags & 4 || !(Tags[ni].Flags & 1))) ||
                 (Tags[ni].Flags & 1 && !(toptag.Flags & 2))) {
         // block {element, container} in non block container or
         // inline element in non inline container
         BUG_MSG((op == 'o') ?
            "Bad nesting:  <%s> can't contain <%s>.  -- closing <%s>." :
            "<%s> needs to be closed before </%s>.  -- closing <%s>.",
            toptag.name, Tags[ni].name, toptag.name);
      } else {
         BUG_MSG(
            "<%s> should have been closed before </%s>.  -- closing <%s>.",
            toptag.name, Tags[ni].name, toptag.name);
      }
      _MSG("op(%c): %s s_top=%d s_idx=%d\n", op, toptag.name, s_top, s_idx);
      if (toptag_idx == i_BODY &&
          !((html->InFlags & IN_EOF) || html->ReqTagClose)) {
         (s_idx == 1 ? html->PrevWasHtmlClose : html->PrevWasBodyClose) = true;
         break; // only pop {BODY,HTML} upon EOF or redundancy
      }
      if (toptag.close)
         toptag.close(html);
      Html_real_pop_tag(html);
   }
}

/**
 * Conditional cleanup of the stack (at open time). Handles:
 *  - Forbidden cross nesting (a BUG).
 *  - Block elements inside non block containers (a BUG).
 *  - Elements with "optional" close tag (OK).
 *
 * This function is called before opening/pushing a new tag into the stack.
 * 'ni' is the new tag's index in Tags[].
 */
static void Html_stack_cleanup_at_open(DilloHtml *html, int ni)
{
   if (!html->TagSoup)
      return;

   int s_top = html->stack->size() - 1, s_idx;
   int fi = Html_forbids_cross_nesting(html->InFlags, ni);
   for (s_idx = s_top;  s_idx > 0;  --s_idx) {
      int ti = html->stack->getRef(s_idx)->tag_idx;

      if (fi >= 0) {
         // forbidden cross nesting found
         if (ti != fi)
            continue; // don't allow, close
         --s_idx;
         BUG_MSG("Forbidden nesting: <%s> can't contain <%s>.  -- closing "
                 "<%s>.", Tags[fi].name, Tags[ni].name, Tags[fi].name);

      } else if ((html->InFlags & IN_PRE) && ni == i_HR) {
         break;   // allow Apache's bad HTML directory listings...

      } else if (Tags[ti].EndTag == 'O') {    // Element with optional close
         if (Html_triggers_optional_close(ti, ni))
            continue;   // close
      } else if (!(Tags[ni].Flags & 1) && !(Tags[ti].Flags & 4)) {
         // Block element over a NON block container
         if (ti == i_A && html->DocTypeVersion >= 5.0f)
            break;
         continue;   // close
      }

      break;
   }

   if (s_idx < s_top)
      Html_tag_cleanup_to_idx(html, s_idx + 1, ni, fi, 'o');
}

/**
 * Conditional cleanup of the stack, called before closing any tag.
 *
 * There are several ways of doing it. Considering the HTML 4.01 spec
 * which defines optional close tags, and the will to deliver useful diagnose
 * messages for bad-formed HTML, it'll go as follows:
 *
 *   1. Search the stack for a matching tag by closing elements that:
 *      have optional close | are inline in a block container | force closing.
 *   2. If it exists, clean all the tags in between.
 *   3. Cleanup the matching tag. (on error, give a warning message)
 */
static void Html_tag_cleanup_at_close(DilloHtml *html, int new_idx)
{
   int stack_idx, tag_idx, matched = 0, expected = 0;
   TagInfo new_tag = Tags[new_idx];

   /* Look for the candidate tag to close */
   stack_idx = html->stack->size();
   while (--stack_idx) {
      tag_idx = html->stack->getRef(stack_idx)->tag_idx;
      if (tag_idx == new_idx) {
         /* matching tag found */
         matched = 1;
         break;
      } else if (Tags[tag_idx].EndTag == 'O') {
         /* close elements with optional close */
         continue;
      } else if ((new_idx == i_A && html->InFlags & IN_A) ||
                 (new_idx == i_BUTTON && html->InFlags & IN_BUTTON) ||
                 (new_idx == i_SELECT && html->InFlags & IN_SELECT) ||
                 (new_idx == i_TEXTAREA && html->InFlags & IN_TEXTAREA)) {
         /* Let these elements close anything left open inside them */
         continue;
      } else if (Tags[new_idx].Flags & 4 &&   // Block container
                 Tags[new_idx].Flags & 3) { // Inline element or container
         /* Let a block container close inline elements left open inside it. */
         continue;
      } else {
         /* this is the tag that should have been closed */
         expected = 1;
         break;
      }
   }

   if (matched) {
      Html_tag_cleanup_to_idx(html, stack_idx, new_idx, -1, 'c');
   } else if (expected) {
      BUG_MSG("Unexpected closing tag: </%s> -- expected </%s>.",
              new_tag.name, Tags[tag_idx].name);
   } else {
      BUG_MSG("Unexpected closing tag: </%s>.", new_tag.name);
   }
}

/**
 * HTML, HEAD and BODY elements have optional open and close tags.
 * Handle this "magic" here.
 */
static void Html_test_section(DilloHtml *html, int new_idx, int IsCloseTag)
{
   const char *tag;
   int tag_idx;

   if (!(html->InFlags & IN_HTML) && html->DocType == DT_NONE)
      BUG_MSG("The required DOCTYPE declaration is missing. "
              "Handling as HTML4.");

   if (!(html->InFlags & IN_HTML)) {
      tag = "<html>";
      tag_idx = a_Html_tag_index(tag + 1);
      if (tag_idx != new_idx || IsCloseTag) {
         /* implicit open */
         Html_force_push_tag(html, tag_idx);
         _MSG("Open : %*s%s\n", html->stack->size()," ",Tags[tag_idx].name);
         Tags[tag_idx].open (html, tag, strlen(tag));
      }
   }

   if (Tags[new_idx].Flags & 16) {
      /* head element */
      if (!(html->InFlags & IN_HEAD) && html->Num_HEAD == 0) {
         tag = "<head>";
         tag_idx = a_Html_tag_index(tag + 1);
         if (tag_idx != new_idx || IsCloseTag) {
            /* implicit open of the head element */
            Html_force_push_tag(html, tag_idx);
            _MSG("Open : %*s%s\n", html->stack->size()," ",Tags[tag_idx].name);
            Tags[tag_idx].open (html, tag, strlen(tag));
         }
      }

   } else if (Tags[new_idx].Flags & 8) {
      /* body element */
      if (html->InFlags & IN_HEAD) {
         tag = "</head>";
         tag_idx = a_Html_tag_index(tag + 2);
         Html_tag_cleanup_at_close(html, tag_idx);
      }
      tag = "<body>";
      tag_idx = a_Html_tag_index(tag + 1);
      if (tag_idx != new_idx || IsCloseTag) {
         /* implicit open */
         Html_force_push_tag(html, tag_idx);
         _MSG("Open : %*s%s\n", html->stack->size()," ",Tags[tag_idx].name);
         Tags[tag_idx].open (html, tag, strlen(tag));
      }
   }
}

/**
 * Parse attributes that can appear on any tag.
 */
static void Html_parse_common_attrs(DilloHtml *html, char *tag, int tagsize)
{
   const char *attrbuf;
   char lang[3];

   /* Store all attributes in the doctree node, for CSS attribute
    * selectors ([attr], [attr=v], ...). */
   if (tagsize >= 2 && (prefs.parse_embedded_css || prefs.load_stylesheets)) {
      const char *p = tag + 1, *end = tag + tagsize;
      char namebuf[64], valbuf[256];
      while (p < end && *p != '>' && *p != '/') {
         while (p < end && dIsspace (*p)) p++;
         if (p >= end || *p == '>' || *p == '/')
            break;
         const char *nstart = p;
         while (p < end && *p != '=' && *p != '>' && *p != '/' &&
                !dIsspace (*p))
            p++;
         int nlen = p - nstart;
         if (nlen <= 0)
            break;
         if (nlen > (int) sizeof (namebuf) - 1)
            nlen = sizeof (namebuf) - 1;
         memcpy (namebuf, nstart, nlen);
         namebuf[nlen] = '\0';
         for (int i = 0; namebuf[i]; i++)
            namebuf[i] = D_ASCII_TOLOWER (namebuf[i]);
         while (p < end && dIsspace (*p)) p++;
         const char *vstart = p;
         int vlen = 0;
         if (p < end && *p == '=') {
            p++;
            while (p < end && dIsspace (*p)) p++;
            if (p < end && (*p == '"' || *p == '\'')) {
               char q = *p++;
               vstart = p;
               while (p < end && *p != q && *p != '>') p++;
               vlen = p - vstart;
               if (p < end && *p == q) p++;
            } else {
               vstart = p;
               while (p < end && *p != '>' && !dIsspace (*p)) p++;
               vlen = p - vstart;
            }
         }
         if (vlen > (int) sizeof (valbuf) - 1)
            vlen = sizeof (valbuf) - 1;
         memcpy (valbuf, vstart, vlen);
         valbuf[vlen] = '\0';
         html->styleEngine->setAttr (namebuf, valbuf);
      }
   }

   if (tagsize >= 8 &&        /* length of "<t id=i>" */
       (attrbuf = a_Html_get_attr(html, tag, tagsize, "id"))) {
      /* According to the SGML declaration of HTML 4, all NAME values
       * occurring outside entities must be converted to uppercase
       * (this is what "NAMECASE GENERAL YES" says). But the HTML 4
       * spec states in Sec. 7.5.2 that anchor ids are case-sensitive.
       * So we don't do it and hope for better specs in the future ...
       */
      Html_check_name_val(html, attrbuf, "id");

      html->styleEngine->setId(attrbuf);
   }

   if (tagsize >= 11 && (prefs.parse_embedded_css || prefs.load_stylesheets)) {
      /* length of "<t class=i>" or "<t style=i>" */
      attrbuf = a_Html_get_attr(html, tag, tagsize, "class");
      if (attrbuf)
         html->styleEngine->setClass (attrbuf);

      attrbuf = a_Html_get_attr(html, tag, tagsize, "style");
      if (attrbuf)
         html->styleEngine->setStyle (attrbuf);
   }

   /* handle "xml:lang" and "lang" attributes
    * We use only the first two chars of the value to deal with
    * extended language tags (see http://www.rfc-editor.org/rfc/bcp/bcp47.txt)
    */
   memset(lang, 0, sizeof(lang));
   if (tagsize >= 14) {
      /* length of "<t xml:lang=i>" */
      attrbuf = a_Html_get_attr(html, tag, tagsize, "xml:lang");
      if (attrbuf)
         strncpy(lang, attrbuf, 2);
   }
   if (!lang[0] && tagsize >= 10) { /* 'xml:lang' prevails over 'lang' */
      /* length of "<t lang=i>" */
      attrbuf = a_Html_get_attr(html, tag, tagsize, "lang");
      if (attrbuf)
         strncpy(lang, attrbuf, 2);
   }
   if (lang[0])
      html->styleEngine->setNonCssHint(PROPERTY_X_LANG, CSS_TYPE_STRING, lang);

   /* HTML "hidden" attribute: per HTML spec it maps to display:none
    * at UA level (rendering section: "[hidden] { display: none }").
    * Implemented as a non-CSS hint, which CssContext::apply applies
    * after the UA/user sheets but before author rules, so author CSS
    * can still override it (e.g. .foo {display:flex} on a hidden
    * element wins, as in real browsers). A UA-sheet attribute
    * selector rule would not work: attribute selectors are parsed
    * and stored in the doctree but never matched (SELECT_ATTRIBUTE
    * is unused in the matcher). GitHub relies on hidden="" heavily
    * (flash messages, dropdowns, responsive variants). */
   if (tagsize >= 10 && /* length of "<t hidden>" */
       a_Html_get_attr(html, tag, tagsize, "hidden")) {
      html->styleEngine->setNonCssHint(CSS_PROPERTY_DISPLAY,
                                       CSS_TYPE_ENUM, DISPLAY_NONE);
      _MSG("Html_parse_common_attrs: hidden attribute -> display:none\n");
   }
}

/**
 * Warn when encountering elements that are obsolete in HTML5. This list
 * was from the "W3C Candidate Recommendation 6 August 2013".
 */
static void Html_check_html5_obsolete(DilloHtml *html, int ni)
{
   static int indexes[9] = {-1};

   if (indexes[0] == -1) {
      indexes[0] = a_Html_tag_index("dir");
      indexes[1] = a_Html_tag_index("frame");
      indexes[2] = a_Html_tag_index("frameset");
      indexes[3] = a_Html_tag_index("isindex");
      indexes[4] = a_Html_tag_index("strike");
      indexes[5] = a_Html_tag_index("big");
      indexes[6] = a_Html_tag_index("center");
      indexes[7] = a_Html_tag_index("font");
      indexes[8] = a_Html_tag_index("tt");
   }
   for (int i = 0; i < 9; i++) {
      if (indexes[i] == ni) {
         BUG_MSG("<%s> is obsolete in HTML5.", Tags[ni].name);
         break;
      }
   }
}

static void Html_display_block(DilloHtml *html)
{
   _MSG_VERBOSE("Html_display_block: style width=0x%x height=0x%x disp=%d\n", (int) html->style()->width, (int) html->style()->height, (int) html->style()->display);
   Html_add_textblock(html, Html_must_add_breaks (html), 0,
                      false /* Perhaps true for widgets oof? */);
}

static void Html_display_inline_block(DilloHtml *html)
{
   Html_add_textblock(html, false, 0, true);
}

/*-----------------------------------------------------------------------------
 * CSS grid support (display: grid)
 *
 * A grid container becomes a dw::Table whose columns are the grid tracks
 * (grid-template-columns); grid items are placed into cells with
 * addCellAt() according to grid-column / grid-row (or auto-placement).
 *---------------------------------------------------------------------------*/

/* Resolve a dw Length to pixels in the current context. */
static int Html_grid_len_px(DilloHtml *html, Length l)
{
   if (l == LENGTH_AUTO)
      return 0;
   if (isAbsLength(l))
      return absLengthVal(l);
   if (isPerLength(l))
      return multiplyWithPerLength(HT2LT(html)->getWidthViewport(), l);
   return multiplyWithRelLength(html->style()->font->size, l);
}

/* Read a "word" (up to a separator) from *p into buf; returns advanced p. */
static const char *Html_grid_word(const char *p, char *buf, int bufsize)
{
   int i = 0;
   while (*p && *p != ' ' && *p != ',' && *p != '(' && *p != ')' &&
          *p != '[' && *p != ']')
      if (i < bufsize - 1)
         buf[i++] = *p++;
      else
         p++;
   buf[i] = '\0';
   return p;
}

/* Parse a single track size (length, %, Nfr, auto, min/max-content). */
static void Html_grid_parse_size(DilloHtml *html, const char **pp,
                                 GridTrack *t)
{
   char word[64];
   const char *p = *pp;

   t->minLen = t->maxLen = LENGTH_AUTO;
   t->fr = 0;
   t->minContent = t->maxContent = t->isAuto = false;
   t->minCalc = t->maxCalc = false;
   t->minCalcPer = t->maxCalcPer = 0;
   t->minCalcAbs = t->maxCalcAbs = 0;

   while (*p == ' ' || *p == ',')
      p++;
   p = Html_grid_word(p, word, sizeof(word));
   *pp = p;
   if (!word[0])
      return;

   if (dStrAsciiCasecmp(word, "auto") == 0)
      t->isAuto = true;
   else if (dStrAsciiCasecmp(word, "min-content") == 0)
      t->minContent = true;
   else if (dStrAsciiCasecmp(word, "max-content") == 0)
      t->maxContent = true;
   else if (dStrAsciiCasecmp(word, "calc") == 0 && *p == '(') {
      /* calc() track size, e.g. minmax(0, calc(100% - 296px - 16px))
       * from github.com's .Layout grid. Capture the balanced
       * parenthesized expression and evaluate it into percentage +
       * absolute components. */
      const char *start = ++p;   /* skip '(' */
      int depth = 1;
      while (*p && depth > 0) {
         if (*p == '(')
            depth++;
         else if (*p == ')')
            depth--;
         if (depth > 0)
            p++;
      }
      int len = (int)(p - start);
      if (depth == 0 && len > 0 && len < 512) {
         char expr[512];
         memcpy(expr, start, len);
         expr[len] = '\0';
         double calPer, calAbs;
         if (html->styleEngine->evalCalcComponents(expr, html->style()->font,
                                                   &calPer, &calAbs)) {
            if (calPer == 0.0) {
               CssLength cl = CSS_CREATE_LENGTH ((float) calAbs,
                                                 CSS_LENGTH_TYPE_PX);
               Length l;
               if (html->styleEngine->computeLength (&l, cl,
                                                     html->style()->font))
                  t->minLen = t->maxLen = l;
            } else if (calAbs == 0.0) {
               t->minLen = t->maxLen = createPerLength (calPer);
            } else {
               /* Mixed percentage + absolute: a dw Length cannot
                * represent the combination, so store the components in
                * the track and resolve them at layout time against the
                * grid container width (dw::Table::resolveGridTrackBound).
                * The absolute component is scaled by the zoom factor,
                * matching what computeLength() does for plain lengths. */
               float zoom = html->styleEngine->getZoom ();
               t->minCalc = t->maxCalc = true;
               t->minCalcPer = t->maxCalcPer = calPer;
               t->minCalcAbs = t->maxCalcAbs = (int) (calAbs * zoom);
               _MSG ("grid: calc track '%s' -> per=%.4f abs=%dpx\n",
                     expr, calPer, t->minCalcAbs);
            }
         } else
            _MSG_WARN ("grid: ignoring unsupported calc() track '%s'\n",
                       expr);
      }
      if (*p == ')')
         p++;
      *pp = p;
      return;
   } else {
      char *end;
      double v = strtod(word, &end);
      if (end == word)
         return; /* unknown token */
      CssLength cl;
      bool ok = true;
      if (*end == '\0')
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_PX); /* unitless (0) */
      else if (strcmp(end, "px") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_PX);
      else if (strcmp(end, "mm") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_MM);
      else if (strcmp(end, "cm") == 0)
         cl = CSS_CREATE_LENGTH(v * 10, CSS_LENGTH_TYPE_MM);
      else if (strcmp(end, "in") == 0)
         cl = CSS_CREATE_LENGTH(v * 25.4, CSS_LENGTH_TYPE_MM);
      else if (strcmp(end, "pt") == 0)
         cl = CSS_CREATE_LENGTH(v * (25.4 / 72), CSS_LENGTH_TYPE_MM);
      else if (strcmp(end, "pc") == 0)
         cl = CSS_CREATE_LENGTH(v * (25.4 / 6), CSS_LENGTH_TYPE_MM);
      else if (strcmp(end, "em") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_EM);
      else if (strcmp(end, "ex") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_EX);
      else if (strcmp(end, "ch") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_CH);
      else if (strcmp(end, "rem") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_REM);
      else if (strcmp(end, "vw") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_VW);
      else if (strcmp(end, "vh") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_VH);
      else if (strcmp(end, "vmin") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_VMIN);
      else if (strcmp(end, "vmax") == 0)
         cl = CSS_CREATE_LENGTH(v, CSS_LENGTH_TYPE_VMAX);
      else if (strcmp(end, "%") == 0)
         cl = CSS_CREATE_LENGTH(v / 100, CSS_LENGTH_TYPE_PERCENTAGE);
      else if (strcmp(end, "fr") == 0) {
         t->fr = v;
         return;
      } else
         ok = false;

      if (ok) {
         Length l;
         if (html->styleEngine->computeLength(&l, cl, html->style()->font)) {
            t->minLen = t->maxLen = l;
         }
      }
   }
}

/* Parse one item of a track list (line name, repeat(), minmax(), size).
 * autoWidth > 0 enables repeat(auto-fit/auto-fill, ...): the repetition
 * count is computed from autoWidth (estimated available width of the
 * grid container) and gapPx (track gap), instead of a fixed count. */
static void Html_grid_parse_track(DilloHtml *html, const char **pp,
                                  lout::misc::SimpleVector<GridTrack> *tracks,
                                  lout::misc::SimpleVector<GridLineName> *names,
                                  int autoWidth, int gapPx);

static void Html_grid_parse_tracks(DilloHtml *html, const char *str,
   lout::misc::SimpleVector<GridTrack> *tracks,
   lout::misc::SimpleVector<GridLineName> *names,
   int autoWidth, int gapPx)
{
   const char *p = str;
   if (!p)
      return;
   while (*p) {
      while (*p == ' ' || *p == ',')
         p++;
      if (!*p)
         break;
      const char *before = p;
      Html_grid_parse_track(html, &p, tracks, names, autoWidth, gapPx);
      if (p == before && *p)   /* guarantee progress */
         p++;
   }
}

static void Html_grid_parse_track(DilloHtml *html, const char **pp,
   lout::misc::SimpleVector<GridTrack> *tracks,
   lout::misc::SimpleVector<GridLineName> *names,
   int autoWidth, int gapPx)
{
   const char *p = *pp;
   const char *trackStart = p; /* where this track begins, for the
                                 * plain-size re-parse below (multi-token
                                 * constructs like calc(...) need it) */
   char word[64];

   if (*p == '[') {
      /* named line: refers to the line before the next track */
      char name[64];
      int i = 0;
      p++;
      while (*p && *p != ']')
         if (i < 63) name[i++] = *p++; else p++;
      name[i] = '\0';
      if (*p == ']')
         p++;
      GridLineName ln;
      ln.name = dStrdup(name);
      ln.line = tracks->size() + 1;
      names->increase();
      names->setLast(ln);
      *pp = p;
      return;
   }

   p = Html_grid_word(p, word, sizeof(word));
   *pp = p;

   if (dStrAsciiCasecmp(word, "repeat") == 0) {
      while (*p == ' ')
         p++;
      if (*p == '(') {
         char num[16];
         p = Html_grid_word(p + 1, num, sizeof(num));
         bool autoRepeat = (dStrAsciiCasecmp(num, "auto-fit") == 0 ||
                            dStrAsciiCasecmp(num, "auto-fill") == 0);
         int n = 0;
         if (!autoRepeat) {
            n = atoi(num);
            if (n < 1) n = 1;
            if (n > 1000) n = 1000;
         }
         while (*p == ' ' || *p == ',')
            p++;
         lout::misc::SimpleVector<GridTrack> inner(4);
         while (*p && *p != ')') {
            while (*p == ' ' || *p == ',')
               p++;
            if (!*p || *p == ')')
               break;
            const char *before_p = p;
            int before = tracks->size();
            Html_grid_parse_track(html, &p, tracks, names, autoWidth, gapPx);
            /* Guarantee progress (like the outer track loop does):
             * an unparseable construct (e.g. an unresolved var() inside
             * repeat(), as on github.com) must not spin forever here --
             * that froze the whole browser since parsing runs inside the
             * FLTK main loop. */
            if (p == before_p && *p)
               p++;
            if (tracks->size() > before) {
               inner.increase();
               inner.setLast(tracks->get(tracks->size() - 1));
               tracks->setSize(tracks->size() - 1, tracks->get(tracks->size()-1));
            }
         }
         if (*p == ')')
            p++;
         if (autoRepeat) {
            /* Compute how many repetitions fit into the available
             * width: n = floor((W + gap) / (unit + gap)), where unit
             * is the sum of the inner tracks' minimum sizes (the
             * repeat unit). Tracks whose minimum cannot be resolved
             * at parse time (percentages, content-based sizing) make
             * the count unreliable, so fall back to a single
             * repetition. */
            int unit = 0;
            bool resolvable = true;
            for (int j = 0; j < inner.size(); j++) {
               GridTrack *t = inner.getRef(j);
               Length l = (t->minLen != LENGTH_AUTO) ? t->minLen : t->maxLen;
               if (l == LENGTH_AUTO) {
                  resolvable = false;
                  break;
               }
               if (isAbsLength(l))
                  unit += absLengthVal(l);
               else if (isPerLength(l)) {
                  resolvable = false;
                  break;
               } else
                  unit += multiplyWithRelLength(html->style()->font->size, l);
            }
            if (resolvable && unit > 0 && autoWidth > 0) {
               n = (autoWidth + gapPx) / (unit + gapPx);
               if (n < 1) n = 1;
               if (n > 1000) n = 1000;
            } else {
               n = 1;
            }
            _MSG ("grid: repeat(%s, ...) unit=%d width=%d gap=%d -> n=%d\n",
                  num, unit, autoWidth, gapPx, n);
         }
         for (int k = 0; k < n; k++)
            for (int j = 0; j < inner.size(); j++) {
               tracks->increase();
               tracks->setLast(inner.get(j));
            }
         *pp = p;
      }
      return;
   }

   if (dStrAsciiCasecmp(word, "minmax") == 0) {
      GridTrack a, b, t;
      while (*p == ' ')
         p++;
      if (*p == '(') {
         p++;
         Html_grid_parse_size(html, &p, &a);
         Html_grid_parse_size(html, &p, &b); /* skips the ',' */
         if (*p == ')')
            p++;
         t.minLen = a.minLen;
         t.minContent = a.minContent;
         /* isAuto must consider BOTH bounds: minmax(0, auto) has a
          * non-auto min but an auto max, and the track sizing in
          * dw::Table::calcGridColumnWidths() only uses the column's
          * max-content width when isAuto is set. Taking the flag from
          * the min bound alone made minmax(0, auto) tracks collapse
          * to their min bound (0), e.g. the label column of GitHub's
          * repo button grid (grid-template-columns: min-content
          * minmax(0, auto) min-content), which left the star/fork
          * counter with zero width. */
         t.isAuto = a.isAuto || b.isAuto;
         t.minCalc = a.minCalc;
         t.minCalcPer = a.minCalcPer;
         t.minCalcAbs = a.minCalcAbs;
         t.fr = b.fr;
         t.maxLen = b.maxLen;
         t.maxContent = b.maxContent;
         t.maxCalc = b.maxCalc;
         t.maxCalcPer = b.maxCalcPer;
         t.maxCalcAbs = b.maxCalcAbs;
         tracks->increase();
         tracks->setLast(t);
         *pp = p;
      }
      return;
   }

   /* plain track size; re-parse from the track start so that
    * multi-token constructs like calc(100% - 20px) are seen whole.
    * Skip empty words (a delimiter the word scanner could not consume,
    * e.g. '('): adding a bogus track for them made the repeat() loop
    * above spin forever. */
   if (word[0]) {
      GridTrack t;
      const char *wp = trackStart;
      Html_grid_parse_size(html, &wp, &t);
      tracks->increase();
      tracks->setLast(t);
      *pp = wp;
   }
}

/* Parse a grid-column / grid-row value into a 1-based start line (-1 =
 * auto) and a span. */
static void Html_grid_parse_placement(const char *str, int numLines,
   lout::misc::SimpleVector<GridLineName> *names, int *start, int *span)
{
   *start = -1;
   *span = 1;
   if (!str)
      return;

   char buf[128];
   strncpy(buf, str, sizeof(buf) - 1);
   buf[sizeof(buf) - 1] = '\0';

   char *slash = strchr(buf, '/');
   if (slash)
      *slash = '\0';

   /* start part */
   char *s = buf;
   while (*s == ' ') s++;
   if (dStrAsciiCasecmp(s, "auto") == 0 || !*s) {
      *start = -1;
   } else if (strncmp(s, "span", 4) == 0) {
      *start = -1;
      *span = MAX(1, atoi(s + 4));
   } else if (isdigit(s[0]) || s[0] == '-') {
      int v = atoi(s);
      if (v < 0)
         v = numLines + 1 + v;
      *start = v;
   } else {
      /* named line */
      for (int i = 0; i < names->size(); i++)
         if (dStrAsciiCasecmp(s, names->get(i).name) == 0) {
            *start = names->get(i).line;
            break;
         }
      if (*start == -1)
         MSG_WARN("grid: unknown line name \"%s\"\n", s);
   }

   /* end part */
   if (slash) {
      char *e = slash + 1;
      while (*e == ' ') e++;
      if (dStrAsciiCasecmp(e, "auto") == 0 || !*e) {
         /* span stays 1 */
      } else if (strncmp(e, "span", 4) == 0) {
         *span = MAX(1, atoi(e + 4));
      } else {
         int v;
         if (isdigit(e[0]) || e[0] == '-') {
            v = atoi(e);
            if (v < 0)
               v = numLines + 1 + v;
         } else {
            v = -1;
            for (int i = 0; i < names->size(); i++)
               if (dStrAsciiCasecmp(e, names->get(i).name) == 0) {
                  v = names->get(i).line;
                  break;
               }
         }
         if (v > 0 && *start > 0) {
            *span = v - *start;
            if (*span < 1)
               *span = 1;
         }
      }
   }
}

/* Grow the occupancy map of a grid container. */
static void Html_grid_ensure(DilloHtmlState *st, int cols, int rows)
{
   if (cols <= st->grid_num_cols && rows <= st->grid_num_rows)
      return;
   int nc = MAX(cols, st->grid_num_cols);
   int nr = MAX(rows, st->grid_num_rows);
   lout::misc::SimpleVector<char> *occ =
      new lout::misc::SimpleVector<char>(16);
   occ->setSize(nc * nr, 0);
   for (int r = 0; r < st->grid_num_rows; r++)
      for (int c = 0; c < st->grid_num_cols; c++)
         occ->set(r * nc + c, st->grid_occupied->get(r * st->grid_num_cols + c));
   delete st->grid_occupied;
   st->grid_occupied = occ;
   st->grid_num_cols = nc;
   st->grid_num_rows = nr;
}

static bool Html_grid_area_free(DilloHtmlState *st, int col, int row,
                                int cs, int rs)
{
   Html_grid_ensure(st, col + cs, row + rs);
   for (int r = row; r < row + rs; r++)
      for (int c = col; c < col + cs; c++)
         if (st->grid_occupied->get(r * st->grid_num_cols + c))
            return false;
   return true;
}

static void Html_grid_mark(DilloHtmlState *st, int col, int row,
                           int cs, int rs)
{
   Html_grid_ensure(st, col + cs, row + rs);
   for (int r = row; r < row + rs; r++)
      for (int c = col; c < col + cs; c++)
         st->grid_occupied->set(r * st->grid_num_cols + c, 1);
}

/* Find the rectangle of a named area in a raw grid-template-areas value,
 * e.g. "\"sidebar top\" \"sidebar main\"" (the parser re-quotes the row
 * strings). Returns true and sets 0-based col/row + spans when the area
 * exists; false when the name is not present (caller then falls back to
 * normal placement). Non-rectangular areas are placed by their bounding
 * box (per spec such a declaration is invalid; we are lenient). */
static bool Html_grid_find_area(const char *areas, const char *name,
                                int *col, int *cs, int *row, int *rs)
{
   if (!areas || !name || !*name)
      return false;

   int minC = INT_MAX, maxC = -1, minR = INT_MAX, maxR = -1;
   int r = 0;
   const char *p = areas;

   while (*p) {
      /* Each row is a quoted string; tolerate unquoted content as a row. */
      const char *rowStart, *rowEnd;
      if (*p == '"') {
         rowStart = ++p;
         while (*p && *p != '"')
            p++;
         rowEnd = p;
         if (*p == '"')
            p++;
      } else {
         rowStart = p;
         while (*p && *p != '"')
            p++;
         rowEnd = p;
      }
      /* Split the row into whitespace-separated cells. */
      const char *c = rowStart;
      int cellCol = 0;
      while (c < rowEnd) {
         while (c < rowEnd && (*c == ' ' || *c == '\t'))
            c++;
         const char *cellStart = c;
         while (c < rowEnd && *c != ' ' && *c != '\t')
            c++;
         int cellLen = c - cellStart;
         if (cellLen > 0 && cellLen < 64) {
            char cellBuf[64];
            memcpy(cellBuf, cellStart, cellLen);
            cellBuf[cellLen] = '\0';
            if (dStrAsciiCasecmp(cellBuf, name) == 0) {
               if (cellCol < minC) minC = cellCol;
               if (cellCol > maxC) maxC = cellCol;
               if (r < minR) minR = r;
               if (r > maxR) maxR = r;
            }
            cellCol++;
         }
      }
      r++;
      while (*p == ' ' || *p == '\t')
         p++;
   }

   if (maxC < 0)
      return false; /* area name not present in the template */

   *col = minC;
   *cs = maxC - minC + 1;
   *row = minR;
   *rs = maxR - minR + 1;
   return true;
}

/* Determine the grid area (0-based col/row + spans) for a grid item with
 * the given style, inside container state st. */
static void Html_grid_item_area(DilloHtml *html, DilloHtmlState *st,
                                Style *style, int *col, int *cs,
                                int *row, int *rs)
{
   int numColLines = st->grid_col_tracks->size() + 1;
   int numRowLines = st->grid_row_tracks->size() + 1;
   int c0, cspan, r0, rspan;

   /* grid-area: <ident> places the item at the named area of the
    * container's grid-template-areas (root.cz index page: "sidebar top"
    * / "sidebar main" puts the zpravicky sidebar in the left column and
    * the articles on the right). Line-based grid-area forms (the
    * row/column shorthand) are not supported and fall through to the
    * gridColumn/gridRow handling below. */
   if (style->gridArea && st->grid_container && st->grid_template_areas &&
       (isalpha((unsigned char) style->gridArea[0]) ||
        style->gridArea[0] == '-' || style->gridArea[0] == '_') &&
       Html_grid_find_area(st->grid_template_areas, style->gridArea,
                           col, cs, row, rs)) {
      Html_grid_mark(st, *col, *row, *cs, *rs);
      char *label = a_Html_widget_label (html);
      _MSG ("grid: item place %s area='%s' col=%d/%d row=%d/%d\n",
            label, style->gridArea, *col, *cs, *row, *rs);
      dFree (label);
      return;
   }

   Html_grid_parse_placement(style->gridColumn, numColLines,
                             st->grid_col_names, &c0, &cspan);
   Html_grid_parse_placement(style->gridRow, numRowLines,
                             st->grid_row_names, &r0, &rspan);

   int ncols = MAX(st->grid_num_cols, 1);
   int c = c0 > 0 ? c0 - 1 : -1;
   int r = r0 > 0 ? r0 - 1 : -1;

   if (c < 0 && r < 0) {
      /* fully auto: place at the cursor, scanning forward */
      r = st->grid_auto_row;
      c = st->grid_auto_col;
      if (c + cspan > ncols) { /* wrap before scanning */
         c = 0;
         r++;
      }
      while (!Html_grid_area_free(st, c, r, cspan, rspan)) {
         c++;
         if (c + cspan > ncols) {
            c = 0;
            r++;
         }
      }
      st->grid_auto_row = r;
      st->grid_auto_col = c + cspan;
      if (st->grid_auto_col >= MAX(st->grid_num_cols, 1)) {
         st->grid_auto_row++;
         st->grid_auto_col = 0;
      }
   } else if (c < 0) {
      /* row given, column auto */
      c = 0;
      while (!Html_grid_area_free(st, c, r, cspan, rspan))
         c++;
   } else if (r < 0) {
      /* column given, row auto. Per the CSS grid auto-placement
       * algorithm the cursor keeps its row unless the item's column
       * start is before the cursor's previous column position (then
       * it wraps to the next row); the row is then scanned forward
       * until the item fits, and the cursor's column is left at the
       * item's column start. Previously the row cursor advanced past
       * the placed item unconditionally, which pushed e.g. github.com's
       * .Layout-main (grid-column: 2/span 2) into the row below
       * .Layout-sidebar (grid-column: 1) instead of beside it. */
      if (c < st->grid_auto_col)
         st->grid_auto_row++;
      r = st->grid_auto_row;
      while (!Html_grid_area_free(st, c, r, cspan, rspan))
         r++;
      st->grid_auto_row = r;
      st->grid_auto_col = c;
   } else {
      /* both given; if occupied, scan forward */
      while (!Html_grid_area_free(st, c, r, cspan, rspan)) {
         c++;
         if (c + cspan > ncols) {
            c = 0;
            r++;
         }
      }
   }

   Html_grid_mark(st, c, r, cspan, rspan);
   *col = c;
   *cs = cspan;
   *row = r;
   *rs = rspan;
   {
      char *label = a_Html_widget_label (html);
      _MSG ("grid: item place %s col=%d/%d row=%d/%d (gridColumn='%s' "
            "gridRow='%s' tracks=%d)\n", label, c, cspan, r, rspan,
            style->gridColumn ? style->gridColumn : "-",
            style->gridRow ? style->gridRow : "-",
            st->grid_num_cols);
      dFree (label);
   }
}

/* Create the grid container: a dw::Table with the track columns. */
static void Html_display_grid_container(DilloHtml *html)
{
   DilloHtmlState *cont = html->stack->getRef(html->stack->size() - 2);
   bool flex_parent = cont->flex_container && cont->flex;

   dw::Table *table = new dw::Table(prefs.limit_text_width);
   a_Html_set_widget_label (html, table);

   int colGapPx = Html_grid_len_px(html, html->style()->gridColumnGap);
   int rowGapPx = Html_grid_len_px(html, html->style()->gridRowGap);
   if (flex_parent) {
      /* A grid container nested directly inside a flex container is
       * itself a blockified flex item (CSS Flexbox §4): add the table
       * straight to the parent dw::Flex. Previously it was added to the
       * enclosing textblock instead, leaving the flex container with no
       * items and the grid rendered outside the button (GitHub's repo
       * Fork/Star buttons: <a display:flex> > <span display:grid>). */
      Style *tstyle = Html_derive_style (html->style(), [=] (StyleAttrs *a) {
         a->display = DISPLAY_BLOCK;
         a->vloat = FLOAT_NONE;
         a->hBorderSpacing = colGapPx;
         a->vBorderSpacing = rowGapPx;
      });
      table->setStyle (tstyle);
      tstyle->unref();
      html->styleEngine->setBlockifiedItem ();
      ((dw::Flex*)cont->flex)->add (table);
      _MSG("Html_display_grid_container: grid as flex item %s\n",
           table->getDebugLabel ());
   } else {
      HT2TB(html)->addParbreak(0, html->wordStyle());
      Style *tstyle = Html_derive_style (html->style(), [=] (StyleAttrs *a) {
         a->display = DISPLAY_BLOCK;
         a->hBorderSpacing = colGapPx;
         a->vBorderSpacing = rowGapPx;
      });
      HT2TB(html)->addWidget(table, tstyle);
      HT2TB(html)->addParbreak(0, html->wordStyle());
      tstyle->unref();
   }

   DilloHtmlState *st = S_TOP(html);
   st->grid_container = true;
   st->table = (Widget*) table;
   /* Remember grid-template-areas for grid-area item placement
    * (Html_grid_item_area() parses it on demand). */
   st->grid_template_areas = html->style()->gridTemplateAreas ?
      dStrdup (html->style()->gridTemplateAreas) : NULL;
   st->grid_col_tracks = new lout::misc::SimpleVector<GridTrack>(4);
   st->grid_row_tracks = new lout::misc::SimpleVector<GridTrack>(4);
   st->grid_col_names = new lout::misc::SimpleVector<GridLineName>(4);
   st->grid_row_names = new lout::misc::SimpleVector<GridLineName>(4);
   st->grid_occupied = new lout::misc::SimpleVector<char>(16);
   st->grid_num_cols = st->grid_num_rows = 0;
   st->grid_auto_row = st->grid_auto_col = 0;

   /* Column tracks may use repeat(auto-fit/auto-fill, ...): pass the
    * estimated available width and the column gap so the repetition
    * count can be computed. Row tracks keep the fixed-count behavior
    * (the container height is indefinite at parse time). */
   int autoWidth = html->styleEngine->estimateAvailWidth ();
   Html_grid_parse_tracks(html, html->style()->gridTemplateColumns,
                          st->grid_col_tracks, st->grid_col_names,
                          autoWidth, colGapPx);
   Html_grid_parse_tracks(html, html->style()->gridTemplateRows,
                          st->grid_row_tracks, st->grid_row_names,
                          0, rowGapPx);
   st->grid_num_cols = st->grid_col_tracks->size();
   st->grid_num_rows = st->grid_row_tracks->size();
   st->grid_occupied->setSize(st->grid_num_cols * st->grid_num_rows, 0);

   table->setGridColTracks(st->grid_col_tracks);

   /* pre-create the explicit rows, so that grid-row placements (including
    * negative line numbers) have a defined grid */
   for (int i = 0; i < st->grid_num_rows; i++)
      table->addRow(NULL);
}

/* Render a block-level child of a grid container as a grid item: a table
 * cell at the item's grid area. */
static void Html_display_grid_item(DilloHtml *html)
{
   /* Only one cell per element (see Html_add_textblock). */
   if (S_TOP(html)->textblock !=
       html->stack->getRef(html->stack->size() - 2)->textblock)
      return;

   /* The cell box paints the element's background and border itself;
    * tell the style engine so word styles derived from this element do
    * not paint them again per word (same as flex items). */
   html->styleEngine->setBlockifiedItem ();

   DilloHtmlState *cont = html->stack->getRef(html->stack->size() - 2);
   dw::Table *table = (dw::Table*) cont->table;
   int col, cs, row, rs;
   Html_grid_item_area(html, cont, html->style(), &col, &cs, &row, &rs);

   SimpleTableCell *cell = new SimpleTableCell(prefs.limit_text_width);
   Style *cstyle = Html_derive_style (html->style(), [] (StyleAttrs *a) {
      a->display = DISPLAY_BLOCK;
      a->margin.setVal(0); /* like table cells: no margins */
   });
   cell->setStyle(cstyle);
   cstyle->unref();

   table->addCellAt(cell, col, row, cs, rs);
   S_TOP(html)->textblock = html->dw = cell;
}

/* If text appears directly inside a grid container, put it into an
 * anonymous grid item (cell) at the next auto position. */
static void Html_grid_ensure_anon_cell(DilloHtml *html)
{
   DilloHtmlState *st = S_TOP(html);
   if (st->textblock !=
       html->stack->getRef(html->stack->size() - 2)->textblock)
      return; /* already has a cell */

   dw::Table *table = (dw::Table*) st->table;
   int col, cs, row, rs;
   Html_grid_item_area(html, st, html->style(), &col, &cs, &row, &rs);

   SimpleTableCell *cell = new SimpleTableCell(prefs.limit_text_width);
   Style *cstyle = Html_derive_style (html->style(), [] (StyleAttrs *a) {
      a->display = DISPLAY_BLOCK;
      a->margin.setVal(0);
   });
   cell->setStyle(cstyle);
   cstyle->unref();

   table->addCellAt(cell, col, row, cs, rs);
   st->textblock = html->dw = cell;
}

/**
 * Render an element as a flex item: like inline-block, so that it is
 * laid out side by side with its siblings inside a flex container.
 */
static void Html_display_flex_item(DilloHtml *html)
{
   DilloHtmlState *cont = html->stack->getRef(html->stack->size() - 2);

   /* Only one textblock per element (see Html_add_textblock). */
   if (S_TOP(html)->textblock != cont->textblock)
      return;

   /* The element is blockified into a box that draws its own background
    * and border via the widget; tell the style engine so that word styles
    * derived from this element do not paint them again per word. */
   html->styleEngine->setBlockifiedItem ();

   /* Without a real dw::Flex parent (old fallback), keep the item inline
    * in the parent textblock. */
   if (!cont->flex) {
      Textblock *textblock = new Textblock (prefs.limit_text_width);
      a_Html_set_widget_label (html, textblock);
      Style *style = Html_derive_style (html->style (), [] (StyleAttrs *a) {
         a->display = DISPLAY_INLINE_BLOCK;
      });
      HT2TB(html)->addWidget (textblock, style);
      HT2TB(html)->addBreakOption (html->style (), false);
      S_TOP(html)->textblock = html->dw = textblock;
      style->unref ();
      _MSG("Html_display_flex_item (fallback, no flex parent): %s\n",
           textblock->getDebugLabel ());
      return;
   }

   /* Flex item: a blockified box added as a direct child of the flex
    * container widget. Its style (margins, flex-grow/shrink/basis, order,
    * align-self) is read by dw::Flex from the widget's style. */
   Textblock *textblock = new Textblock (prefs.limit_text_width);
   a_Html_set_widget_label (html, textblock);
   /* CSS flex items cannot float. Keeping FLOAT_LEFT/RIGHT here would
    * make Flex::add() treat the item as out-of-flow, leaving the flex
    * container empty and collapsing its height. */
   Style *style = Html_derive_style (html->style (), [] (StyleAttrs *a) {
      a->display = DISPLAY_BLOCK;
      a->vloat = FLOAT_NONE;
   });

   {
      Style *firstLine = html->styleEngine->firstLineStyle (html->bw);
      if (firstLine) {
         textblock->setFirstLineStyle (firstLine);
         firstLine->unref ();
      }
   }

   {
      Style *firstLetter = html->styleEngine->firstLetterStyle (html->bw);
      if (firstLetter) {
         textblock->setFirstLetterStyle (firstLetter);
         firstLetter->unref ();
      }
   }

   textblock->setStyle (style);
   style->unref ();
   _MSG("Html_display_flex_item: %s -> item of flex %s (grow=%g shrink=%g order=%d alignSelf=%d)\n",
        textblock->getDebugLabel (), cont->flex->getDebugLabel (),
        style->flexGrow, style->flexShrink, style->order, style->alignSelf);
   _MSG_VERBOSE("Html_display_flex_item style: %s width=0x%x flexBasis=0x%x flexBasisContent=%d minWidth=0x%x maxWidth=0x%x overflow=%d\n",
        textblock->getDebugLabel (), (int) style->width, (int) style->flexBasis,
        (int) style->flexBasisContent, (int) style->minWidth,
        (int) style->maxWidth, (int) style->overflow);
   ((dw::Flex*)cont->flex)->add (textblock);
   S_TOP(html)->textblock = html->dw = textblock;
}

/*
 * Create the dw::Flex widget for a display:flex / inline-flex element and
 * add it to the current textblock. The element's flex properties
 * (flex-direction, wrap, justify-content, align-*, gap) are read by
 * dw::Flex from the widget style, which is a copy of the element style.
 */
static void Html_display_flex_container(DilloHtml *html, bool inlineFlex)
{
   DilloHtmlState *cont = html->stack->getRef(html->stack->size() - 2);
   bool flex_parent = cont->flex_container && cont->flex;

   dw::Flex *flex = new dw::Flex ();
   a_Html_set_widget_label (html, flex);

   /* A flex container nested directly inside another flex container is
    * itself a blockified flex item and is added straight to the parent
    * dw::Flex (without an intermediate wrapper Textblock, which would
    * duplicate its border/padding/margin/background). */
   Style *fstyle = Html_derive_style (html->style (), [=] (StyleAttrs *a) {
      if (flex_parent) {
         a->display = DISPLAY_BLOCK;
         a->vloat = FLOAT_NONE;
      } else {
         a->display = inlineFlex ? DISPLAY_INLINE_BLOCK : DISPLAY_BLOCK;
      }
   });
   _MSG("Html_display_flex_container %s: %s width=0x%x dir=%d wrap=%d justify=%d alignItems=%d alignContent=%d gap=%d/%d\n",
        S_TOP(html)->tag_idx >= 0 ? Tags[S_TOP(html)->tag_idx].name : "?",
        flex->getDebugLabel (), (int) fstyle->width, fstyle->flexDirection,
        fstyle->flexWrap, fstyle->justifyContent, fstyle->alignItems,
        fstyle->alignContent, (int) fstyle->gapRow, (int) fstyle->gapColumn);
   _MSG_VERBOSE("Html_display_flex_container %s: fstyle position=%d display=%d flex_parent=%d inlineFlex=%d HT2TB=%s[%s]\n",
        S_TOP(html)->tag_idx >= 0 ? Tags[S_TOP(html)->tag_idx].name : "?",
        (int) fstyle->position, (int) fstyle->display, (int) flex_parent,
        (int) inlineFlex, HT2TB(html)->getClassName (),
        HT2TB(html)->getDebugLabel ());

   if (flex_parent) {
      flex->setStyle (fstyle);
      ((dw::Flex*)cont->flex)->add (flex);
   } else if (inlineFlex) {
      HT2TB(html)->addWidget (flex, fstyle);
      HT2TB(html)->addBreakOption (html->style (), false);
   } else {
      HT2TB(html)->addParbreak (0, html->wordStyle ());
      HT2TB(html)->addWidget (flex, fstyle);
      HT2TB(html)->addParbreak (0, html->wordStyle ());
   }
   fstyle->unref ();

   S_TOP(html)->flex = (dw::core::Widget*) flex;
   S_TOP(html)->flex_container = true;
}

/*
 * If text appears directly inside a flex container, put it into an
 * anonymous flex item.
 */
static void Html_flex_ensure_anon_item(DilloHtml *html, int contIdx)
{
   DilloHtmlState *cont = html->stack->getRef(contIdx);
   if (!cont->flex || cont->flex_anon)
      return;
   cont->flex_anon = true;

   _MSG("Html_flex_ensure_anon_item: anon item for flex %s\n",
        cont->flex->getDebugLabel ());

   core::Widget *dwBefore = html->dw;

   Textblock *textblock = new Textblock (prefs.limit_text_width);
   textblock->setDebugLabel ("(anon flex item)");
   /* Anonymous flex items only inherit inheritable CSS properties;
    * non-inherited box properties (border, border-radius, padding,
    * background, sizing, positioning, etc.) belong on the flex
    * container and must not be duplicated here. */
   Style *style = Html_derive_style (html->style (), [] (StyleAttrs *a) {
      a->resetValues ();
      a->display = DISPLAY_BLOCK;
      a->zIndex = Z_INDEX_AUTO;
   });
   textblock->setStyle (style);
   style->unref ();
   ((dw::Flex*)cont->flex)->add (textblock);

   /* Redirect the container and all inline descendants still pointing at
    * the old textblock, so following words land in the anon item. */
   for (int k = contIdx; k < html->stack->size(); k++) {
      DilloHtmlState *st = html->stack->getRef(k);
      if (st->textblock == dwBefore)
         st->textblock = textblock;
   }
   html->dw = textblock;
}

/*-----------------------------------------------------------------------------
 * CSS table support, phase 2 (display: table / table-row / table-cell +
 * anonymous box generation)
 *
 * A display:table element becomes a dw::Table widget. Its display:table-row
 * children call addRow(), and display:table-cell children become cells via
 * addCell(). Anonymous table-rows are generated when cells appear directly
 * inside a table (consecutive cells share one anonymous row). Anonymous
 * tables are generated when a row/cell appears outside any table context.
 *---------------------------------------------------------------------------*/

/* Find the enclosing dw::Table by walking up the stack from the parent.
 * Handles table > row-group > row > cell nesting (phase 3). */
static dw::Table *Html_css_find_table(DilloHtml *html, int fromIndex)
{
   for (int i = fromIndex; i >= 0; i--) {
      DilloHtmlState *st = html->stack->getRef(i);
      if (st->table &&
          (st->css_table_role == CSS_TABLE_CONTAINER ||
           st->css_table_role == CSS_TABLE_ROW))
         return (dw::Table*) st->table;
   }
   return NULL;
}

/* If the nearest CSS table container has a deferred dw::Table (not yet
 * added to the parent textblock), add it now. This ensures captions
 * rendered before the first row appear above the table. */
static void Html_css_flush_deferred_table(DilloHtml *html, int fromIndex)
{
   for (int i = fromIndex; i >= 0; i--) {
      DilloHtmlState *st = html->stack->getRef(i);
      if (st->css_table_role == CSS_TABLE_CONTAINER && st->table &&
          st->css_table_deferred) {
         dw::Table *table = (dw::Table*) st->table;
         HT2TB(html)->addParbreak(0, html->wordStyle());
         Style *tstyle = table->getStyle();
         tstyle->ref();
         HT2TB(html)->addWidget(table, tstyle);
         HT2TB(html)->addParbreak(0, html->wordStyle());
         tstyle->unref();
         st->css_table_deferred = false;
         return;
      }
   }
}

/* display: table — create a dw::Table widget, but defer adding it to the
 * parent textblock so that a table-caption can render before it. */
static void Html_display_css_table(DilloHtml *html)
{
   dw::Table *table = new dw::Table(prefs.limit_text_width);
   a_Html_set_widget_label (html, table);

   Style *tstyle = Html_derive_style (html->style(), [] (StyleAttrs *a) {
      a->display = DISPLAY_BLOCK;
   });
   table->setStyle(tstyle);
   tstyle->unref();

   S_TOP(html)->css_table_role = CSS_TABLE_CONTAINER;
   S_TOP(html)->css_anon_row_open = false;
   S_TOP(html)->css_table_deferred = true;
   S_TOP(html)->table = (Widget*) table;
}

/* display: table-row-group / header-group / footer-group — pass-through
 * container. Rows and cells inside will find the table by walking up
 * the stack (phase 3). */
static void Html_display_css_table_row_group(DilloHtml *html)
{
   Html_css_flush_deferred_table(html, html->stack->size() - 2);
   S_TOP(html)->css_table_role = CSS_TABLE_ROW_GROUP;
}

/* display: table-row — start a new row on the enclosing table. If no
 * table is found, wrap in an anonymous table first (phase 2). */
static void Html_display_css_table_row(DilloHtml *html)
{
   Html_css_flush_deferred_table(html, html->stack->size() - 2);
   dw::Table *table = Html_css_find_table(html, html->stack->size() - 2);

   if (table) {
      /* Reset anon-row tracking on the nearest table container */
      for (int i = html->stack->size() - 2; i >= 0; i--) {
         DilloHtmlState *st = html->stack->getRef(i);
         if (st->css_table_role == CSS_TABLE_CONTAINER) {
            st->css_anon_row_open = false;
            break;
         }
      }
      table->addRow(html->style());
      S_TOP(html)->css_table_role = CSS_TABLE_ROW;
      return;
   }

   /* Phase 2: anonymous table wrapper. Create a dw::Table, add a row,
    * and mark this element as both container and row. */
   HT2TB(html)->addParbreak(0, html->wordStyle());
   table = new dw::Table(prefs.limit_text_width);
   a_Html_set_widget_label (html, table);
   Style *tstyle = Html_derive_style (html->style(), [] (StyleAttrs *a) {
      a->display = DISPLAY_BLOCK;
   });
   HT2TB(html)->addWidget(table, tstyle);
   HT2TB(html)->addParbreak(0, html->wordStyle());
   tstyle->unref();

   table->addRow(html->style());
   S_TOP(html)->css_table_role = CSS_TABLE_ROW;
   /* Also act as the table container for our cell children */
   S_TOP(html)->table = (Widget*) table;
}

/* display: table-cell — add a cell to the containing table. If the parent
 * is a table (not a row), generate an anonymous row first; consecutive
 * cells share one anonymous row (phase 2). */
static void Html_display_css_table_cell(DilloHtml *html)
{
   int parentIdx = html->stack->size() - 2;
   DilloHtmlState *parent = html->stack->getRef(parentIdx);
   Html_css_flush_deferred_table(html, parentIdx);
   dw::Table *table = NULL;
   bool needAnonRow = false;

   if (parent->css_table_role == CSS_TABLE_ROW) {
      /* Row carries the table (explicit or anonymous) */
      table = Html_css_find_table(html, parentIdx);
   } else if (parent->css_table_role == CSS_TABLE_CONTAINER && parent->table) {
      /* Phase 2: cell directly inside table — generate anonymous row.
       * Consecutive cells share the same anonymous row. */
      table = (dw::Table*) parent->table;
      needAnonRow = true;
   } else if (parent->css_table_role == CSS_TABLE_ROW_GROUP) {
      /* Phase 3: cell inside row-group (no row) — find table, anon row */
      table = Html_css_find_table(html, parentIdx);
      needAnonRow = true;
   } else {
      /* Phase 2: cell outside any table — generate anonymous table + row. */
      HT2TB(html)->addParbreak(0, html->wordStyle());
      table = new dw::Table(prefs.limit_text_width);
      a_Html_set_widget_label (html, table);
      Style *tstyle = Html_derive_style (html->style(), [] (StyleAttrs *a) {
         a->display = DISPLAY_BLOCK;
      });
      HT2TB(html)->addWidget(table, tstyle);
      HT2TB(html)->addParbreak(0, html->wordStyle());
      tstyle->unref();
      table->addRow(NULL);
      /* Store the table on this element so children can find it */
      S_TOP(html)->table = (Widget*) table;
   }

   if (!table)
      return;

   if (needAnonRow) {
      /* Find the nearest container to track anon-row state */
      for (int i = parentIdx; i >= 0; i--) {
         DilloHtmlState *st = html->stack->getRef(i);
         if (st->css_table_role == CSS_TABLE_CONTAINER ||
             st->css_table_role == CSS_TABLE_ROW_GROUP) {
            if (!st->css_anon_row_open) {
               table->addRow(NULL);
               st->css_anon_row_open = true;
            }
            break;
         }
      }
   }

   SimpleTableCell *cell = new SimpleTableCell(prefs.limit_text_width);
   bool collapse = html->style()->borderCollapse == BORDER_MODEL_COLLAPSE;
   int collapseBw = collapse ? html->style()->borderWidth.top : 0;

   /* Phase 4: border-collapse: collapse — mimic collapsing model by
    * zeroing left/top cell borders and border-spacing, putting the
    * border on right/bottom and on the table itself. */
   if (collapse) {
      /* Also set the table style to collapsing model */
      Style *tstyle = Html_derive_style (table->getStyle(),
                                        [] (StyleAttrs *a) {
         a->hBorderSpacing = 0;
         a->vBorderSpacing = 0;
         a->padding.setVal(0);
      });
      table->setStyle(tstyle);
      tstyle->unref();
   }

   Style *cstyle = Html_derive_style (html->style(), [=] (StyleAttrs *a) {
      a->display = DISPLAY_BLOCK;
      a->margin.setVal(0); /* table cells have no margins */
      if (collapse) {
         a->borderWidth.left = 0;
         a->borderWidth.top = 0;
         a->borderWidth.right = collapseBw;
         a->borderWidth.bottom = collapseBw;
         a->hBorderSpacing = 0;
         a->vBorderSpacing = 0;
      }
   });
   cell->setStyle(cstyle);
   cstyle->unref();

   table->addCell(cell, 1, 1);
   S_TOP(html)->textblock = html->dw = cell;
   S_TOP(html)->css_table_role = CSS_TABLE_CELL;
}

/* display: table-caption — render as a full-width cell in the first row
 * of the table, so it is constrained to the table width and appears on
 * top (before other rows). */
static void Html_display_css_table_caption(DilloHtml *html)
{
   int parentIdx = html->stack->size() - 2;
   dw::Table *table = Html_css_find_table(html, parentIdx);

   if (!table) {
      Html_display_block(html);
      return;
   }

   /* Flush the deferred table widget so it renders in the parent */
   Html_css_flush_deferred_table(html, parentIdx);

   /* Add a row and put the caption in a cell spanning all columns */
   table->addRow(NULL);

   SimpleTableCell *cell = new SimpleTableCell(prefs.limit_text_width);
   Style *cstyle = Html_derive_style (html->style(), [] (StyleAttrs *a) {
      a->display = DISPLAY_BLOCK;
      a->margin.setVal(0);
   });
   cell->setStyle(cstyle);
   cstyle->unref();

   /* Large colspan so it spans the full table width */
   table->addCell(cell, 999, 1);
   S_TOP(html)->textblock = html->dw = cell;
}

/* display: table-column / table-column-group — no visual rendering,
 * just skip (column widths are not yet supported from these elements). */
static void Html_display_css_table_column(DilloHtml *html)
{
   S_TOP(html)->display_none = true;
}

static void Html_display_listitem(DilloHtml *html)
{
   Style *style = html->style ();
   Style *wordStyle = html->wordStyle ();
   Widget **ref_list_item;
   ListItem *list_item;
   int *list_number;
   char buf[16];
   /* Check if parent element (e.g. <menu>) is a flex container */
   bool flex_parent = html->stack->getRef(html->stack->size()-2)->flex_container;

   /* Get our parent tag's variables (used as state storage) */
   list_number = &html->stack->getRef(html->stack->size()-2)->list_number;
   ref_list_item = &html->stack->getRef(html->stack->size()-2)->ref_list_item;

   /* No breaks for flex items or out-of-flow (e.g. floated) list items:
    * they would push the float anchors onto separate lines. */
   if (!flex_parent && Html_must_add_breaks(html))
      HT2TB(html)->addParbreak (0, wordStyle);

   list_item = new ListItem ((ListItem*)*ref_list_item,prefs.limit_text_width);
   a_Html_set_widget_label (html, list_item);
   HT2TB(html)->addWidget (list_item, style);

   {
      Style *firstLine = NULL;
      /* The first formatted line of a list may live in its first list item
       * (CSS 2.1, 5.12.1). */
      if (*ref_list_item == NULL)
         firstLine = html->styleEngine->parentFirstLineStyle (html->bw);
      if (!firstLine)
         firstLine = html->styleEngine->firstLineStyle (html->bw);
      if (firstLine) {
         list_item->setFirstLineStyle (firstLine);
         firstLine->unref ();
      }
   }

   {
      Style *firstLetter = NULL;
      /* Likewise for the first letter (CSS 2.1, 5.12.2). */
      if (*ref_list_item == NULL)
         firstLetter = html->styleEngine->parentFirstLetterStyle (html->bw);
      if (!firstLetter)
         firstLetter = html->styleEngine->firstLetterStyle (html->bw);
      if (firstLetter) {
         list_item->setFirstLetterStyle (firstLetter);
         firstLetter->unref ();
      }
   }
   if (!flex_parent && Html_must_add_breaks(html))
      HT2TB(html)->addParbreak (0, wordStyle);
   *ref_list_item = list_item;
   S_TOP(html)->textblock = html->dw = list_item;

   if (style->listStyleType == LIST_STYLE_TYPE_NONE) {
      // none
   } else if (style->listStyleType >= LIST_STYLE_TYPE_DECIMAL) {
      // ordered
      numtostr((*list_number)++, buf, 16, style->listStyleType);
      list_item->initWithText (buf, wordStyle);
   } else {
      // unordered
      list_item->initWithWidget (new Bullet(), wordStyle);
   }
}

bool a_Html_should_display(DilloHtml *html)
{
   if (S_TOP(html)->display_none)
      return false;

   if (html->style()->display == DISPLAY_NONE)
      return false;

   return true;
}

/**
 * Process a tag, given as 'tag' and 'tagsize'. -- tagsize is [1 based]
 * ('tag' must include the enclosing angle brackets)
 * This function calls the right open or close function for the tag.
 */
static void Html_process_tag(DilloHtml *html, char *tag, int tagsize)
{
   int ti, ni;           /* stack tag index and new tag index */
   char *start = tag + 1; /* discard the '<' */
   int IsCloseTag = (*start == '/');

   dReturn_if (html->stop_parser == true);

   ni = a_Html_tag_index(start + IsCloseTag);
   if (ni == -1) {
      /* TODO: doctype parsing is a bit fuzzy, but enough for the time being */
      if (!(html->InFlags & IN_HTML)) {
         if (tagsize > 9 && !dStrnAsciiCasecmp(tag, "<!doctype", 9))
            Html_parse_doctype(html, tag, tagsize);
      }
      /* Ignore unknown tags */
      return;
   }
   _MSG("Html_process_tag: %s%s\n", IsCloseTag ? "/" : "", Tags[ni].name);

   if (!IsCloseTag && html->DocType == DT_HTML && html->DocTypeVersion >= 5.0f)
      Html_check_html5_obsolete(html, ni);

   int i = html->PrevWasHtmlClose ? 1 : html->PrevWasBodyClose ? 2 : 0;
   if (i == 1 || (i == 2 && ni != i_HTML))
      BUG_MSG("Content after </%s> tag.", i == 1 ? "html" : "body");
   html->PrevWasHtmlClose = html->PrevWasBodyClose = false;

   /* Handle HTML, HEAD and BODY. Elements with optional open and close */
   if (!(html->InFlags & IN_BODY) /* && parsing HTML */)
      Html_test_section(html, ni, IsCloseTag);

   /* Tag processing */
   ti = S_TOP(html)->tag_idx;
   switch (IsCloseTag) {
   case 0:
      /* Open function */

      /* Cleanup before opening a new tag */
      if (ti != -1)
         Html_stack_cleanup_at_open(html, ni);

      /* TODO: this is only raising a warning, but allows the element.
       * Note: Apache uses IMG inside PRE. */
      if ((html->InFlags & IN_PRE) && Html_tag_pre_excludes(html, ni))
         BUG_MSG("<pre> is not allowed to contain <%s>.", Tags[ni].name);

      /* Push the tag into the stack */
      Html_push_tag(html, ni);

      html->startElement (ni);
      _MSG("Open : %*s%s\n", html->stack->size(), " ", Tags[ni].name);

      /* Parse attributes that can appear on any tag */
      Html_parse_common_attrs(html, tag, tagsize);

      /* Call the open function for this tag */
      _MSG("Html_process_tag Open : %s\n", Tags[ni].name);
      Tags[ni].open (html, tag, tagsize);

      if (! S_TOP(html)->display_none) {
         DilloHtmlState *parent_st =
            html->stack->getRef(html->stack->size()-2);
         bool flex_parent = parent_st->flex_container;
         bool grid_parent = parent_st->grid_container;
         DisplayType disp = html->style ()->display;
         /* Phase 2/3: when a non-cell child appears inside a CSS table
          * container or row-group, close the anonymous row so the next
          * cell starts a new one. */
         if ((parent_st->css_table_role == CSS_TABLE_CONTAINER ||
              parent_st->css_table_role == CSS_TABLE_ROW_GROUP) &&
             disp != DISPLAY_TABLE_CELL)
            parent_st->css_anon_row_open = false;
         /* Children of a grid container become grid items. CSS Grid §6
          * blockifies them, so inline elements (e.g. the <span> cells
          * github.com uses) become items too — skip void tags like <img>,
          * whose widget is added directly in content(). Inline-block
          * children are blockified to block and become items as well
          * (root.cz index: .content-flex-top/.content-flex-main are
          * display:inline-block and must land in their grid areas). */
         bool grid_item = grid_parent &&
            (disp == DISPLAY_BLOCK || disp == DISPLAY_LIST_ITEM ||
             disp == DISPLAY_INLINE_BLOCK ||
             disp == DISPLAY_TABLE || disp == DISPLAY_TABLE_ROW_GROUP ||
             disp == DISPLAY_TABLE_HEADER_GROUP ||
             disp == DISPLAY_TABLE_FOOTER_GROUP ||
             disp == DISPLAY_FLEX || disp == DISPLAY_INLINE_FLEX ||
             disp == DISPLAY_GRID || disp == DISPLAY_INLINE_GRID ||
             (disp == DISPLAY_INLINE && Tags[ni].EndTag != 'F'));
         if (grid_item)
            Html_display_grid_item(html);
         else
         switch (html->style ()->display) {
            case DISPLAY_BLOCK:
               /* Inside a flex container, block children become flex
                * items and are laid out side by side (row direction) */
               if (flex_parent)
                  Html_display_flex_item(html);
               else
                  Html_display_block(html);
               break;
            case DISPLAY_INLINE_BLOCK:
               if (flex_parent)
                  Html_display_flex_item(html);
               else
                  Html_display_inline_block(html);
               break;
            case DISPLAY_LIST_ITEM:
               /* Inside a flex container, list items become flex items
                * (blockified, laid out side by side in row direction) */
               if (flex_parent)
                  Html_display_flex_item(html);
               else
                  Html_display_listitem(html);
               break;
            case DISPLAY_NONE:
               S_TOP(html)->display_none = true;
               break;
            case DISPLAY_INLINE:
               /* CSS Flexbox §4: every in-flow child of a flex container
                * is blockified and becomes a flex item — including inline
                * elements such as <span> (skip void tags like <img>,
                * whose widget is added directly in content()). */
               if (flex_parent && Tags[ni].EndTag != 'F') {
                  _MSG("Html_process_tag: inline <%s> blockified into flex item\n",
                       Tags[ni].name);
                  Html_display_flex_item(html);
                  break;
               }
               /* CSS 2.1 §9.7: floats and absolutely/fixed positioned
                * inline elements are blockified (skip void replaced tags
                * like <img>, whose widget is added directly in content()). */
               if (html->style()->vloat != FLOAT_NONE ||
                   ((html->style()->position == POSITION_ABSOLUTE ||
                     html->style()->position == POSITION_FIXED) &&
                    Tags[ni].EndTag != 'F')) {
                  if (flex_parent)
                     Html_display_flex_item(html);
                  else
                     Html_display_block(html);
               }
               break;
            case DISPLAY_FLEX:
            case DISPLAY_INLINE_FLEX:
               Html_display_flex_container(html,
                                           disp == DISPLAY_INLINE_FLEX);
               break;
            case DISPLAY_GRID:
            case DISPLAY_INLINE_GRID:
               /* CSS grid: the container becomes a dw::Table whose columns
                * are the grid tracks; children are placed as cells */
               Html_display_grid_container(html);
               break;
            case DISPLAY_INLINE_TABLE:
               /* Phase 3: inline-table — create dw::Table but add it as
                * inline-block so it flows with surrounding inline content */
               {
                  dw::Table *table = new dw::Table(prefs.limit_text_width);
                  a_Html_set_widget_label (html, table);
                  Style *tstyle = Html_derive_style (html->style(),
                     [] (StyleAttrs *a) {
                        a->display = DISPLAY_INLINE_BLOCK;
                     });
                  HT2TB(html)->addWidget(table, tstyle);
                  HT2TB(html)->addBreakOption(html->style(), false);
                  tstyle->unref();
                  S_TOP(html)->css_table_role = CSS_TABLE_CONTAINER;
                  S_TOP(html)->css_anon_row_open = false;
                  S_TOP(html)->table = (Widget*) table;
               }
               break;
            case DISPLAY_RUN_IN:
               Html_display_block(html);
               break;
            case DISPLAY_CONTENTS:
               /* Element disappears; children render directly. Inherit
                * the parent's flex/grid context so children become items
                * of the grandparent flex/grid container (CSS
                * display:contents semantics) instead of falling back to
                * an ancestor textblock, which would put them on their
                * own line. */
               S_TOP(html)->flex = parent_st->flex;
               S_TOP(html)->flex_container = parent_st->flex_container;
               S_TOP(html)->grid_container = parent_st->grid_container;
               break;
            case DISPLAY_TABLE:
               /* CSS table: create a dw::Table widget */
               Html_display_css_table(html);
               break;
            case DISPLAY_TABLE_ROW:
               /* CSS table row: addRow() on parent table */
               Html_display_css_table_row(html);
               break;
            case DISPLAY_TABLE_CELL:
               /* CSS table cell: addCell() on grandparent table */
               Html_display_css_table_cell(html);
               break;
            case DISPLAY_TABLE_ROW_GROUP:
            case DISPLAY_TABLE_HEADER_GROUP:
            case DISPLAY_TABLE_FOOTER_GROUP:
               /* Phase 3: row groups are pass-through containers;
                * rows/cells inside find the table via stack walk */
               Html_display_css_table_row_group(html);
               break;
            case DISPLAY_TABLE_CAPTION:
               /* table-caption renders as block before the (deferred) table */
               Html_display_css_table_caption(html);
               break;
            case DISPLAY_TABLE_COLUMN:
            case DISPLAY_TABLE_COLUMN_GROUP:
               /* Columns have no visual box; skip content */
               Html_display_css_table_column(html);
               break;
            default:
               break;
         }

         if (! S_TOP(html)->display_none)
            Html_add_generated_content (html, "before");

         if (Tags[ni].content && ! S_TOP(html)->display_none) {
            Tags[ni].content (html, tag, tagsize);
         }
      }

      if (html->stop_parser)
         break;

      if (S_TOP(html)->parse_mode == DILLO_HTML_PARSE_MODE_VERBATIM) {
         /* don't change anything */
      } else if (S_TOP(html)->parse_mode != DILLO_HTML_PARSE_MODE_PRE &&
          (html->style ()->whiteSpace == WHITE_SPACE_PRE ||
           html->style ()->whiteSpace == WHITE_SPACE_PRE_WRAP)) {
         S_TOP(html)->parse_mode = DILLO_HTML_PARSE_MODE_PRE;
         html->pre_column = 0;
         html->PreFirstChar = true;
      }

      if (html->styleEngine->getId ())
         Html_add_anchor(html, html->styleEngine->getId ());

      /* Request immediate close for elements with forbidden close tag. */
      /* TODO: XHTML always requires close tags. A simple implementation
       * of the commented clause below will make it work. */
      if (/* parsing HTML && */ Tags[ni].EndTag == 'F')
         html->ReqTagClose = true;

      /* Don't break! Open tags may also close themselves */
      /* fallthrough */

   default:
      /* Close function */

      /* Test for </x>, ReqTagClose, <x /> and <x/> */
      if (*start == '/' ||                                      /* </x>    */
          html->ReqTagClose ||                                  /* request */
          (tag[tagsize-2] == '/' &&                             /* XML:    */
           (strchr(" \"'", tag[tagsize-3]) ||                   /* [ "']/> */
            (size_t)tagsize == strlen(Tags[ni].name) + 3))) {   /*  <x/>   */

         _MSG("Html_process_tag Close: %s\n", Tags[ni].name);
         Html_tag_cleanup_at_close(html, ni);
         /* This was a close tag */
         html->ReqTagClose = false;
      }
   }
}

/**
 * Get attribute value for 'attrname' and return it.
 *  Tags start with '<' and end with a '>' (Ex: "<P align=center>")
 *  tagsize = strlen(tag) from '<' to '>', inclusive.
 *
 * Returns one of the following:
 *    * The value of the attribute.
 *    * An empty string if the attribute exists but has no value.
 *    * NULL if the attribute doesn't exist.
 */
static const char *Html_get_attr2(DilloHtml *html,
                                  const char *tag,
                                  int tagsize,
                                  const char *attrname,
                                  int tag_parsing_flags)
{
   int i, entsize, Found = 0, delimiter = 0, attr_pos = 0;
   Dstr *Buf = html->attr_data;
   DilloHtmlTagParsingState state = SEEK_ATTR_START;

   dReturn_val_if_fail(*attrname, NULL);

   dStr_truncate(Buf, 0);

   for (i = 1; i < tagsize; ++i) {
      switch (state) {
      case SEEK_ATTR_START:
         if (dIsspace(tag[i]))
            state = SEEK_TOKEN_START;
         else if (tag[i] == '=')
            state = SEEK_VALUE_START;
         break;

      case MATCH_ATTR_NAME:
         if (!attrname[attr_pos] &&
             (tag[i] == '=' || dIsspace(tag[i]) || tag[i] == '>')) {
            Found = 1;
            state = SEEK_TOKEN_START;
            --i;
         } else if (!tag[i]) {
            state = SEEK_ATTR_START; // NULL byte is not allowed
         } else {
            if (D_ASCII_TOLOWER(tag[i]) != D_ASCII_TOLOWER(attrname[attr_pos]))
               state = SEEK_ATTR_START;
            attr_pos++;
         }
         break;

      case SEEK_TOKEN_START:
         if (tag[i] == '=') {
            state = SEEK_VALUE_START;
         } else if (!dIsspace(tag[i])) {
            attr_pos = 0;
            state = (Found) ? FINISHED : MATCH_ATTR_NAME;
            --i;
         }
         break;
      case SEEK_VALUE_START:
         if (!dIsspace(tag[i])) {
            delimiter = (tag[i] == '"' || tag[i] == '\'') ? tag[i] : ' ';
            i -= (delimiter == ' ');
            state = (Found) ? GET_VALUE : SKIP_VALUE;
         }
         break;

      case SKIP_VALUE:
         if ((delimiter == ' ' && dIsspace(tag[i])) || tag[i] == delimiter)
            state = SEEK_TOKEN_START;
         break;
      case GET_VALUE:
         if ((delimiter == ' ' && (dIsspace(tag[i]) || tag[i] == '>')) ||
             tag[i] == delimiter) {
            state = FINISHED;
         } else if (tag[i] == '&' &&
                    (tag_parsing_flags & HTML_ParseEntities)) {
            const char *entstr;
            const bool_t is_attr = TRUE;

            if ((entstr = Html_parse_entity(html, tag+i, tagsize-i, &entsize,
                                            is_attr))) {
               dStr_append(Buf, entstr);
               i += entsize-1;
            } else {
               dStr_append_c(Buf, tag[i]);
            }
         } else if (tag[i] == '\r' || tag[i] == '\t' || tag[i] == '\n' ||
                    tag[i] == '\f') {
            /* Whitespace inside a quoted attribute value (TAB, LF, FF,
             * CR) is normalized to a space. In particular the class
             * attribute is a list of space-separated tokens where any
             * ASCII whitespace separates the tokens: <ul class="...">
             * with newlines between the class names (root.cz gallery
             * tiles) must keep the tokens separate -- dropping LF
             * glued the class names together, so no class selector
             * matched and the ul missed display:flex (tiles stacked
             * vertically instead of side by side). */
            dStr_append_c(Buf, ' ');
         } else {
            dStr_append_c(Buf, tag[i]);
         }
         break;

      case FINISHED:
         i = tagsize;
         break;
      }
   }

   if (tag_parsing_flags & HTML_LeftTrim)
      while (dIsspace(Buf->str[0]))
         dStr_erase(Buf, 0, 1);
   if (tag_parsing_flags & HTML_RightTrim)
      while (Buf->len && dIsspace(Buf->str[Buf->len - 1]))
         dStr_truncate(Buf, Buf->len - 1);

   return (Found) ? Buf->str : NULL;
}

/**
 * Call Html_get_attr2 telling it to parse entities and strip the result
 */
const char *a_Html_get_attr(DilloHtml *html,
                            const char *tag,
                            int tagsize,
                            const char *attrname)
{
   return Html_get_attr2(html, tag, tagsize, attrname,
                         HTML_LeftTrim | HTML_RightTrim | HTML_ParseEntities);
}

/**
 * "a_Html_get_attr with default"
 * Call a_Html_get_attr() and dStrdup() the returned string.
 * If the attribute isn't found a copy of 'def' is returned.
 */
char *a_Html_get_attr_wdef(DilloHtml *html,
                           const char *tag,
                           int tagsize,
                           const char *attrname,
                           const char *def)
{
   const char *attrbuf = a_Html_get_attr(html, tag, tagsize, attrname);

   return attrbuf ? dStrdup(attrbuf) : dStrdup(def);
}

/**
 * Dispatch the appropriate function for 'Op'.
 * This function is a Cache client and gets called whenever new data arrives
 * @param Op      operation to perform.
 * @param CbData  a pointer to a DilloHtml structure
 * @param Buf     a pointer to new data
 * @param BufSize new data size (in bytes)
 */
static void Html_callback(int Op, CacheClient_t *Client)
{
   DilloHtml *html = (DilloHtml*)Client->CbData;

   if (Op) { /* EOF */
      html->write((char*)Client->Buf, Client->BufSize, 1);
      html->finishParsing(Client->Key);
   } else {
      html->write((char*)Client->Buf, Client->BufSize, 0);
   }
}

/**
 * Check whether a complete tag token is <template...> or </template...>.
 * Returns 1 for an open tag, 2 for a close tag, 0 otherwise.
 * The token includes the leading '<' and the trailing '>'.
 */
static int Html_is_template_tag(const char *tag, int tagsize)
{
   int i = 1, close = 0;
   char c;

   if (tagsize < 2 || tag[0] != '<')
      return 0;
   if (tag[i] == '/') {
      close = 1;
      i++;
   }
   if (i + 8 > tagsize)
      return 0;
   if (dStrnAsciiCasecmp(tag + i, "template", 8) != 0)
      return 0;
   i += 8;
   if (i >= tagsize)
      return close ? 2 : 1;
   c = tag[i];
   if (c == '>' || c == '/' || dIsspace(c))
      return close ? 2 : 1;
   return 0;
}

/**
 * Here's where we parse the html and put it into the Textblock structure.
 * Return value: number of bytes parsed
 */
static int Html_write_raw(DilloHtml *html, char *buf, int bufsize, int Eof)
{
   char ch = 0, *p, *text;
   int token_start, buf_index;

   /* Now, 'buf' and 'bufsize' define a buffer aligned to start at a token
    * boundary. Iterate through tokens until end of buffer is reached. */
   buf_index = 0;
   token_start = buf_index;
   while ((buf_index < bufsize) && !html->stop_parser) {
      /* invariant: buf_index == bufsize || token_start == buf_index */

      if (S_TOP(html)->parse_mode ==
          DILLO_HTML_PARSE_MODE_VERBATIM) {
         /* Non HTML code here, let's skip until closing tag */
         do {
            const char *tag = Tags[S_TOP(html)->tag_idx].name;
            buf_index += strcspn(buf + buf_index, "<");
            if (buf_index + (int)strlen(tag) + 3 > bufsize) {
               buf_index = bufsize;
            } else if (strncmp(buf + buf_index, "</", 2) == 0 &&
                       Html_match_tag(tag, buf+buf_index+2, strlen(tag)+1)) {
               /* copy VERBATIM text into the stash buffer */
               text = dStrndup(buf + token_start, buf_index - token_start);
               dStr_append(html->Stash, text);
               dFree(text);
               token_start = buf_index;
               break;
            } else
               ++buf_index;
         } while (buf_index < bufsize);

         if (buf_index == bufsize)
            break;
      }

      if (dIsspace(buf[buf_index])) {
         /* whitespace: group all available whitespace */
         while (++buf_index < bufsize && dIsspace(buf[buf_index])) ;
         if (html->templateDepth == 0)
            Html_process_space(html, buf + token_start, buf_index - token_start);
         token_start = buf_index;

      } else if (buf[buf_index] == '<' && buf_index + 1 < bufsize &&
                 (ch = buf[buf_index + 1]) &&
                 (dIsalpha(ch) || strchr("/!?", ch)) ) {
         /* Tag */
         if (buf_index + 3 < bufsize && !strncmp(buf + buf_index, "<!--", 4)) {
            /* Comment: search for close of comment, skipping over
             * everything except a matching "-->" tag. */
            while ( (p = (char*) memchr(buf + buf_index, '>',
                                        bufsize - buf_index)) ){
               buf_index = p - buf + 1;
               if (p[-1] == '-' && p[-2] == '-') break;
            }
            if (p) {
               /* Got the whole comment. Let's throw it away! :) */
               token_start = buf_index;
            } else
               buf_index = bufsize;
                  } else {
            /* Tag: search end of tag (skipping over quoted strings) */
            html->CurrOfs = html->Start_Ofs + token_start;

            while ( buf_index < bufsize ) {
               buf_index++;
               /* Scan until we hit a special character: > " ' <
                * We need to track quote state to handle attributes like
                * srcdoc="<script>...</script>" correctly.
                */
               while (buf_index < bufsize) {
                  char c = buf[buf_index];
                  if (c == '>' || c == '"' || c == '\'' || c == '<')
                     break;
                  buf_index++;
               }
               if (buf_index >= bufsize)
                  /* Tag continues past the end of the buffer: wait for
                   * more data instead of reading past the buffer. */
                  break;
               if ((ch = buf[buf_index]) == '>') {
                  break;
               } else if (ch == 34 || ch == 39) {
                  /* Skip over quoted string */
                  buf_index++;
                  /* Scan for the closing quote, tracking nested same quotes */
                  char quote = ch;
                  /* Scan for the closing quote ONLY.
                   * Do NOT break on '>' or '<' inside quotes - they're part of
                   * the attribute value (e.g., srcdoc="<script>...</script>") */
                  while (buf_index < bufsize) {
                     char c = buf[buf_index];
                     if (c == quote)
                        break;
                     buf_index++;
                  }
                  if (buf_index >= bufsize) {
                     /* Unclosed quote at the end of the buffer: the tag
                      * continues in the next chunk, so wait for more data
                      * instead of reading past the buffer. (At EOF the
                      * incomplete tag is simply dropped below.) */
                     if (Eof)
                        BUG_MSG("Attribute lacks closing quote.");
                     break;
                  }
                  /* Found closing quote - do not increment here,
                   * the main loop's buf_index++ will advance past it */
                  continue;
               }
            }
            if (buf_index < bufsize) {
               buf_index++;
               /* <template> content is inert per HTML5: never dispatch
                * it to the tag/word handlers. Only track nested
                * <template> opens and </template> closes so the depth
                * stays correct; everything else inside is skipped. */
               int tt = Html_is_template_tag(buf + token_start,
                                             buf_index - token_start);
               if (tt == 1) {
                  html->templateDepth++;
                  _MSG("Html_write_raw: enter <template>, depth=%d\n",
                       html->templateDepth);
               } else if (tt == 2) {
                  if (html->templateDepth > 0)
                     html->templateDepth--;
                  _MSG("Html_write_raw: leave </template>, depth=%d\n",
                       html->templateDepth);
               } else if (html->templateDepth == 0) {
                  Html_process_tag(html, buf + token_start,
                                   buf_index - token_start);
               }
               token_start = buf_index;
            }
         }
      } else {
         /* A Word: search for whitespace or tag open */
         html->CurrOfs = html->Start_Ofs + token_start;

         while (++buf_index < bufsize) {
            buf_index += strcspn(buf + buf_index, " <\n\r\t\f\v");
            if (buf_index >= bufsize)
               break;   /* word continues past the end of the buffer */
            if (buf[buf_index] == '<' && buf_index + 1 < bufsize &&
                (ch = buf[buf_index + 1]) &&
                !dIsalpha(ch) && !strchr("/!?", ch))
               continue;
            break;
         }
         if (buf_index < bufsize || Eof) {
            /* successfully found end of token */
            if (html->templateDepth > 0) {
               /* inside <template>: skip the word */
            } else if (buf_index < bufsize) {
               ch = buf[buf_index];
               buf[buf_index] = 0;
               Html_process_word(html, buf + token_start,
                                 buf_index - token_start);
               buf[buf_index] = ch;
            } else {
               /* The word runs to the very end of the buffer at EOF.
                * a_Html_parse_entities() scans with strcspn() and needs a
                * NUL terminator, so work on a bounded copy instead of
                * writing past the end of the buffer. */
               char *word = dStrndup(buf + token_start,
                                     buf_index - token_start);
               Html_process_word(html, word, buf_index - token_start);
               dFree(word);
            }
            token_start = buf_index;
         }
      }
   }/*while*/

   HT2TB(html)->flush ();

   return token_start;
}


