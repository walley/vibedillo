/*
 * File: html_common.hh
 *
 * Copyright (C) 2008-2016 Jorge Arellano Cid <jcid@dillo.org>
 * Copyright (C) 2008-2014 Johannes Hofmann <Johannes.Hofmann@gmx.de>
 * Copyright (C) 2024-2025 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef __HTML_COMMON_HH__
#define __HTML_COMMON_HH__

#include "url.h"
#include "bw.h"

#include "lout/misc.hh"
#include "dw/core.hh"
#include "dw/image.hh"
#include "dw/style.hh"
#include "dw/ui.hh"

#include "image.hh"

#include "form.hh"

#include "styleengine.hh"

/*
 * Macros
 */

/** "html struct" to Textblock */
#define HT2TB(html)  ((Textblock*)(html->dw))
/** "html struct" to "Layout" */
#define HT2LT(html)  ((Layout*)html->bw->render_layout)
/** "Image" to "Dw Widget" */
#define IM2DW(Image)  ((Widget*)Image->dw)
/** Top of the parsing stack */
#define S_TOP(html)  (html->stack->getRef(html->stack->size()-1))

/** Add a bug-meter message. */
#define BUG_MSG(...)                               \
   D_STMT_START {                                  \
         html->bugMessage(__VA_ARGS__);            \
   } D_STMT_END


/*
 * Typedefs
 */

typedef enum {
   DT_NONE,
   DT_UNRECOGNIZED,
   DT_HTML,
   DT_XHTML
} DilloHtmlDocumentType;

typedef enum {
   DILLO_HTML_PARSE_MODE_INIT = 0,
   DILLO_HTML_PARSE_MODE_STASH,
   DILLO_HTML_PARSE_MODE_STASH_AND_BODY,
   DILLO_HTML_PARSE_MODE_VERBATIM,
   DILLO_HTML_PARSE_MODE_BODY,
   DILLO_HTML_PARSE_MODE_PRE
} DilloHtmlParseMode;

typedef enum {
   DILLO_HTML_TABLE_MODE_NONE,  /**< no table at all */
   DILLO_HTML_TABLE_MODE_TOP,   /**< outside of <tr> */
   DILLO_HTML_TABLE_MODE_TR,    /**< inside of <tr>, outside of <td> */
   DILLO_HTML_TABLE_MODE_TD     /**< inside of <td> */
} DilloHtmlTableMode;

typedef enum {
   DILLO_HTML_TABLE_BORDER_SEPARATE,
   DILLO_HTML_TABLE_BORDER_COLLAPSE
} DilloHtmlTableBorderMode;

/** CSS table display role of the current element (display: table/row/cell) */
typedef enum {
   CSS_TABLE_NONE,       /**< not a CSS table element */
   CSS_TABLE_CONTAINER,  /**< display: table */
   CSS_TABLE_ROW_GROUP,  /**< display: table-row-group / header-group / footer-group */
   CSS_TABLE_ROW,        /**< display: table-row */
   CSS_TABLE_CELL        /**< display: table-cell */
} CssTableRole;

typedef enum {
   HTML_LIST_NONE,
   HTML_LIST_UNORDERED,
   HTML_LIST_ORDERED
} DilloHtmlListMode;

typedef enum {
   IN_NONE        = 0,
   IN_HTML        = 1 << 0,
   IN_HEAD        = 1 << 1,
   IN_BODY        = 1 << 2,
   IN_FORM        = 1 << 3,
   IN_SELECT      = 1 << 4,
   IN_OPTION      = 1 << 5,
   IN_OPTGROUP    = 1 << 6,
   IN_TEXTAREA    = 1 << 7,
   IN_BUTTON      = 1 << 8,
   IN_MAP         = 1 << 9,
   IN_PRE         = 1 << 10,
   IN_LI          = 1 << 11,
   IN_MEDIA       = 1 << 12,
   IN_META_HACK   = 1 << 13,
   IN_A           = 1 << 14,
   IN_EOF         = 1 << 15
} DilloHtmlProcessingState;

/*
 * Data Structures
 */

typedef struct {
   DilloUrl *url;
   DilloImage *image;
} DilloHtmlImage;

typedef struct {
   DilloHtmlParseMode parse_mode;
   DilloHtmlTableMode table_mode;
   DilloHtmlTableBorderMode table_border_mode;
   bool cell_text_align_set;
   bool display_none;

   /** True if the current <object> is rendered as an image (its nested
       fallback content must then be skipped). */
   bool object_is_image;
   DilloHtmlListMode list_type;
   int list_number;

   /** True if current element is a flex container (e.g. <menu> with display:flex) */
   bool flex_container;

   /** True when an anonymous flex item has already been created for this
       flex container */
   bool flex_anon;

   /** True if current element is a CSS grid container (display: grid) */
   bool grid_container;

   /** CSS table role of this element (display: table/row/cell), phase 1 */
   CssTableRole css_table_role;

   /** True when an anonymous table-row has been opened for direct
    *  table-cell children of this table container (phase 2) */
   bool css_anon_row_open;

   /** True when the dw::Table widget has not yet been added to the parent
    *  textblock (deferred so table-caption can render before it) */
   bool css_table_deferred;

   /** Column tracks of the grid container (parsed grid-template-columns) */
   lout::misc::SimpleVector<dw::core::style::GridTrack> *grid_col_tracks;
   /** Row tracks of the grid container (parsed grid-template-rows) */
   lout::misc::SimpleVector<dw::core::style::GridTrack> *grid_row_tracks;
   /** Named grid lines per axis: columns, then rows */
   lout::misc::SimpleVector<dw::core::style::GridLineName> *grid_col_names;
   lout::misc::SimpleVector<dw::core::style::GridLineName> *grid_row_names;
   /** Occupancy map of the grid (row * grid_num_cols + col), for placement */
   lout::misc::SimpleVector<char> *grid_occupied;
   int grid_num_cols, grid_num_rows;
   /** Auto-placement cursor */
   int grid_auto_row, grid_auto_col;

   /** Raw grid-template-areas value of this grid container (owned copy,
    * NULL when the container has none or this is not a grid container).
    * Parsed on demand by Html_grid_item_area() for grid-area placement. */
   char *grid_template_areas;

   /** TagInfo index for the tag that's being processed */
   int tag_idx;

   dw::core::Widget *textblock, *table;

   /** The dw::Flex widget when this element is a flex container
       (display: flex / inline-flex), NULL otherwise */
   dw::core::Widget *flex;

   /** This is used to align list items (especially in enumerated lists) */
   dw::core::Widget *ref_list_item;

   /** This is used for list items etc. If it is set to TRUE, breaks
      have to be "handed over" (see Html_add_indented and
      Html_eventually_pop_dw). */
   bool hand_over_break;

   /** Color scheme declared by <meta name="color-scheme">.
       0 = none/auto, 1 = light, 2 = dark, 3 = both (dark and light) */
   int color_scheme;
} DilloHtmlState;

/*
 * Classes
 */

class DilloHtml {
private:
   class HtmlLinkReceiver: public dw::core::Layout::LinkReceiver {
   public:
      DilloHtml *html;

      bool enter (dw::core::Widget *widget, int link, int img, int x, int y);
      bool press (dw::core::Widget *widget, int link, int img, int x, int y,
                  dw::core::EventButton *event);
      bool click (dw::core::Widget *widget, int link, int img, int x, int y,
                  dw::core::EventButton *event);
   };
   HtmlLinkReceiver linkReceiver;

public:  //BUG: for now everything is public

   BrowserWindow *bw;
   DilloUrl *page_url, *base_url;
   dw::core::Widget *dw;    /* this is duplicated in the stack */

   /* -------------------------------------------------------------------*/
   /* Variables required at parsing time                                 */
   /* -------------------------------------------------------------------*/
   char *Start_Buf;
   int Start_Ofs;
   char *content_type, *charset;
   bool stop_parser;
   int templateDepth; /**< >0 while inside <template>; its content is
                       *   inert per HTML5 and must not be rendered */

   size_t CurrOfs, OldOfs, OldLine;

   DilloHtmlDocumentType DocType; /* as given by DOCTYPE tag */
   float DocTypeVersion;          /* HTML or XHTML version number */

   /* vector of remote CSS resources, as given by the LINK element */
   lout::misc::SimpleVector<DilloUrl*> *cssUrls;
   /* document order of each entry in cssUrls, used for cascade positions */
   lout::misc::SimpleVector<int> *cssUrlOrders;
   /* counter assigning a document order to each style sheet (LINK or
    * STYLE element) */
   int cssSheetCounter;

   lout::misc::SimpleVector<DilloHtmlState> *stack;
   StyleEngine *styleEngine;

   int InFlags; /**< tracks which elements we are in */

   Dstr *Stash;
   bool StashSpace;

   int pre_column;        /**< current column, used in PRE tags with tabs */
   bool PreFirstChar;     /**< used to skip the first CR or CRLF in PRE tags */
   bool PrevWasCR;        /**< Flag to help parsing of "\r\n" in PRE tags */
   bool PrevWasOpenTag;   /**< Flag to help deferred parsing of white space */
   bool InVisitedLink;    /**< used to 'contrast_visited_colors' */
   bool ReqTagClose;      /**< Flag to close the stack's top tag */
   bool TagSoup;          /**< Flag to enable the parser's cleanup functions */
   bool loadCssFromStash; /**< current stash content should be loaded as CSS */
   bool PrevWasBodyClose; /**< set when </body> is found */
   bool PrevWasHtmlClose; /**< set when </html> is found */

   /** element counters: used for validation purposes.
    * ATM they're used as three state flags {0,1,>1} */
   uchar_t Num_HTML, Num_HEAD, Num_BODY, Num_TITLE;

   Dstr *attr_data;       /**< Buffer for attribute value */

   int32_t non_css_link_color; /**< as provided by link attribute in BODY */
   int32_t non_css_visited_color; /**< as provided by vlink attribute in BODY */
   int32_t visited_color; /**< as computed according to CSS */

   /* -------------------------------------------------------------------*/
   /* Variables required after parsing (for page functionality)          */
   /* -------------------------------------------------------------------*/
   lout::misc::SimpleVector<DilloHtmlForm*> *forms;
   lout::misc::SimpleVector<DilloHtmlInput*> *inputs_outside_form;
   lout::misc::SimpleVector<DilloUrl*> *links;
   lout::misc::SimpleVector<DilloHtmlImage*> *images;
   dw::ImageMapsList maps;

private:
   void freeParseData();
   void initDw();  /* Used by the constructor */

public:
   DilloHtml(BrowserWindow *bw, const DilloUrl *url, const char *content_type);
   ~DilloHtml();
   void bugMessage(const char *format, ... );
   void connectSignals(dw::core::Widget *dw);
   void write(char *Buf, int BufSize, int Eof);
   int getCurrLineNumber();
   void finishParsing(int ClientKey);
   int formNew(DilloHtmlMethod method, const DilloUrl *action,
               DilloHtmlEnc enc, const char *charset);
   DilloHtmlForm *getCurrentForm ();
   bool_t unloadedImages();
   void loadImages (const DilloUrl *pattern);
   void addCssUrl(const DilloUrl *url, int order);

   // useful shortcuts
   inline void startElement (int tag)
   { styleEngine->startElement (tag, bw); }
   inline void startElement (const char *tagname)
   { styleEngine->startElement (tagname, bw); }

   inline dw::core::style::Style *backgroundStyle ()
   { return styleEngine->backgroundStyle (bw); }
   inline dw::core::style::Style *style ()
   { return styleEngine->style (bw); }
   inline dw::core::style::Style *wordStyle ()
   { return styleEngine->wordStyle (bw); }

   inline void restyle () { styleEngine->restyle (bw); }

};

/*
 * Parser functions
 */

int a_Html_tag_index(const char *tag);

/*
 * Page-element labels for debug output: build a short label
 * ("tag#id.class1.class2") for the element currently being parsed and
 * attach it to a dw widget (or a form-control resource), so that draw /
 * event debug messages can be tied to the page element.
 */
char *a_Html_widget_label(DilloHtml *html);
void a_Html_set_widget_label(DilloHtml *html, dw::core::Widget *widget);
void a_Html_set_resource_label(DilloHtml *html, dw::core::ui::Resource *res);

const char *a_Html_get_attr(DilloHtml *html,
                            const char *tag,
                            int tagsize,
                            const char *attrname);

char *a_Html_get_attr_wdef(DilloHtml *html,
                           const char *tag,
                           int tagsize,
                           const char *attrname,
                           const char *def);

DilloUrl *a_Html_url_new(DilloHtml *html,
                         const char *url_str, const char *base_url,
                         int use_base_url);

void a_Html_common_image_attrs(DilloHtml *html, const char *tag, int tagsize);
DilloImage *a_Html_image_new(DilloHtml *html, const char *tag, int tagsize);
DilloImage *a_Html_image_new2(DilloHtml *html, const char *tag, int tagsize,
                              const char *attr);

char *a_Html_parse_entities(DilloHtml *html, const char *token, int toksize);
void a_Html_pop_tag(DilloHtml *html, int TagIdx);
void a_Html_stash_init(DilloHtml *html);
int32_t a_Html_color_parse(DilloHtml *html, const char *str,
                           int32_t default_color);
CssLength a_Html_parse_length (DilloHtml *html,
                                             const char *attr);
void a_Html_tag_set_align_attr(DilloHtml *html, const char *tag, int tagsize);
bool a_Html_tag_set_valign_attr(DilloHtml *html,
                                const char *tag, int tagsize);

void a_Html_load_stylesheet(DilloHtml *html, DilloUrl *url, int sheetOrder);
bool a_Html_should_display(DilloHtml *html);

#endif /* __HTML_COMMON_HH__ */
