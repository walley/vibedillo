/*
 * File: styleengine.cc
 *
 * Copyright 2008-2009 Johannes Hofmann <Johannes.Hofmann@gmx.de>
 * Copyright 2024 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#include "../dlib/dlib.h"
#include "msg.h"
#include "settings.hh"
#include "misc.h"
#include "colors.h"
#include "html_common.hh"
#include "styleengine.hh"
#include "web.hh"
#include "capi.h"
#include "cssparser.hh"


using namespace lout::misc;
using namespace dw::core::style;

/**
 * Signal handler for "delete": This handles the case when an instance
 * of StyleImage is deleted, possibly when the cache client is still
 * active.
 *
 * \todo Not necessary for dw::Image? (dw::Image also implements
 * lout::signal::ObservedObject.)
 */
class StyleImageDeletionReceiver:
   public lout::signal::ObservedObject::DeletionReceiver
{
   int clientKey;

public:
   StyleImageDeletionReceiver (int clientKey);
   ~StyleImageDeletionReceiver ();

   void deleted (lout::signal::ObservedObject *object);
};

StyleImageDeletionReceiver::StyleImageDeletionReceiver (int clientKey)
{
   this->clientKey = clientKey;
}

StyleImageDeletionReceiver::~StyleImageDeletionReceiver ()
{
}

void StyleImageDeletionReceiver::deleted (lout::signal::ObservedObject *object)
{
   a_Capi_stop_client (clientKey, 0);
   delete this;
}

// ----------------------------------------------------------------------

StyleEngine::StyleEngine (dw::core::Layout *layout,
                          const DilloUrl *pageUrl, const DilloUrl *baseUrl,
                          float zoom) {
   StyleAttrs style_attrs;
   FontAttrs font_attrs;

   doctree = new Doctree ();
   stack = new lout::misc::SimpleVector <Node> (1);
   cssContext = new CssContext ();
   buildUserStyle ();
   this->layout = layout;
   this->pageUrl = pageUrl ? a_Url_dup(pageUrl) : NULL;
   this->baseUrl = baseUrl ? a_Url_dup(baseUrl) : NULL;
   importDepth = 0;
   dpmm = layout->dpiX () / 25.4; /* assume dpiX == dpiY */
   this->zoom = zoom;

   stackPush ();
   Node *n = stack->getLastRef ();

   /* Create a dummy font, attribute, and tag for the bottom of the stack. */
   font_attrs.name = prefs.font_sans_serif;
   font_attrs.size = roundInt(14 * prefs.font_factor * zoom);
   if (font_attrs.size < prefs.font_min_size)
      font_attrs.size = prefs.font_min_size;
   if (font_attrs.size > prefs.font_max_size)
      font_attrs.size = prefs.font_max_size;
   font_attrs.weight = 400;
   font_attrs.style = FONT_STYLE_NORMAL;
   font_attrs.letterSpacing = 0;
   font_attrs.fontVariant = FONT_VARIANT_NORMAL;

   style_attrs.initValues ();
   style_attrs.font = Font::create (layout, &font_attrs);
   style_attrs.color = Color::create (layout, 0);
   style_attrs.backgroundColor = Color::create (layout, prefs.bg_color);

   n->style = Style::create (&style_attrs);
}

StyleEngine::~StyleEngine () {
   while (doctree->top ())
      endElement (doctree->top ()->element);

   stackPop (); // dummy node on the bottom of the stack
   assert (stack->size () == 0);

   a_Url_free(pageUrl);
   a_Url_free(baseUrl);

   delete stack;
   delete doctree;
   delete cssContext;
}

void StyleEngine::stackPush () {
   static const Node emptyNode = {
      NULL, NULL, NULL, NULL, NULL, NULL, false, false, false, NULL, NULL
   };

   stack->setSize (stack->size () + 1, emptyNode);
}

void StyleEngine::stackPop () {
   Node *n = stack->getRef (stack->size () - 1);

   delete n->styleAttrProperties;
   delete n->styleAttrPropertiesImportant;
   delete n->nonCssProperties;
   if (n->cssVars) {
      for (int i = 0; i < n->cssVars->size(); i++)
         dStr_free(n->cssVars->get(i), true);
      delete n->cssVars;
   }
   if (n->style)
      n->style->unref ();
   if (n->wordStyle)
      n->wordStyle->unref ();
   if (n->backgroundStyle)
      n->backgroundStyle->unref ();
   stack->setSize (stack->size () - 1);
}

/**
 * \brief tell the styleEngine that a new html element has started.
 */
void StyleEngine::startElement (int element, BrowserWindow *bw) {
   style (bw); // ensure that style of current node is computed

   stackPush ();
   Node *n = stack->getLastRef ();
   DoctreeNode *dn = doctree->push ();

   dn->element = element;
   n->doctreeNode = dn;
   if (stack->size () > 1)
      n->displayNone = stack->getRef (stack->size () - 2)->displayNone;
}

void StyleEngine::startElement (const char *tagname, BrowserWindow *bw) {
   startElement (a_Html_tag_index (tagname), bw);
}

void StyleEngine::setId (const char *id) {
   DoctreeNode *dn = doctree->top ();
   assert (dn->id == NULL);
   dn->id = dStrdup (id);
}

/**
 * \brief split a string at sep chars and return a SimpleVector of strings
 */
static lout::misc::SimpleVector<char *> *splitStr (const char *str, char sep) {
   const char *p1 = NULL;
   lout::misc::SimpleVector<char *> *list =
      new lout::misc::SimpleVector<char *> (1);

   for (;; str++) {
      if (*str != '\0' && *str != sep) {
         if (!p1)
            p1 = str;
      } else if (p1) {
         list->increase ();
         list->set (list->size () - 1, dStrndup (p1, str - p1));
         p1 = NULL;
      }

      if (*str == '\0')
         break;
   }

   return list;
}

void StyleEngine::setClass (const char *klass) {
   DoctreeNode *dn = doctree->top ();
   assert (dn->klass == NULL);
   dn->klass = splitStr (klass, ' ');
}

void StyleEngine::setAttr (const char *name, const char *value) {
   DoctreeNode *dn = doctree->top ();
   if (dn->attrs == NULL)
      dn->attrs = new lout::misc::SimpleVector<char *> (4);
   dn->attrs->increase ();
   dn->attrs->set (dn->attrs->size () - 1, dStrdup (name));
   dn->attrs->increase ();
   dn->attrs->set (dn->attrs->size () - 1, dStrdup (value ? value : ""));
}

void StyleEngine::setStyle (const char *styleAttr) {
   Node *n = stack->getRef (stack->size () - 1);
   assert (n->styleAttrProperties == NULL);
   // parse style information from style="" attribute, if it exists
   if (styleAttr && prefs.parse_embedded_css) {
      n->styleAttrProperties = new CssPropertyList (true);
      n->styleAttrPropertiesImportant = new CssPropertyList (true);

      CssParser::parseDeclarationBlock (baseUrl, styleAttr, strlen (styleAttr),
                                        n->styleAttrProperties,
                                        n->styleAttrPropertiesImportant);
   }
}

/**
 * \brief Instruct StyleEngine to use the nonCssHints from parent element
 * This is only used for tables where nonCssHints on the TABLE-element
 * (e.g. border=1) also affect child elements like TD.
 */
void StyleEngine::inheritNonCssHints () {
   Node *pn = stack->getRef (stack->size () - 2);

   if (pn->nonCssProperties) {
      Node *n = stack->getRef (stack->size () - 1);
      CssPropertyList *origNonCssProperties = n->nonCssProperties;

      n->nonCssProperties = new CssPropertyList(*pn->nonCssProperties, true);

      if (origNonCssProperties) // original nonCssProperties have precedence
         origNonCssProperties->apply (n->nonCssProperties);

      delete origNonCssProperties;
   }
}

void StyleEngine::clearNonCssHints () {
   Node *n = stack->getRef (stack->size () - 1);

   delete n->nonCssProperties;
   n->nonCssProperties = NULL;
}

/**
 * \brief Use of the background color of the parent style as default.
 *   This is only used in table code to allow for colors specified for
 *   table rows as table rows are currently no widgets and therefore
 *   don't draw any background.
 */
void StyleEngine::inheritBackgroundColor () {
   stack->getRef (stack->size () - 1)->inheritBackgroundColor = true;
}

/* \brief Mark the current element as blockified into a flex item box.
 *
 * The box widget paints the element's background and border itself, so
 * word styles derived from this element (and attrs of its children) must
 * not repeat them (CSS Flexbox §4 / CSS Grid §6 blockification). */
void StyleEngine::setBlockifiedItem () {
   stack->getRef (stack->size () - 1)->blockifiedItem = true;
}

dw::core::style::Color *StyleEngine::backgroundColor () {
   for (int i = 1; i < stack->size (); i++) {
      Node *n = stack->getRef (i);

      if (n->style && n->style->backgroundColor)
         return n->style->backgroundColor;
   }

   return NULL;
}

dw::core::style::StyleImage *StyleEngine::backgroundImage
   (dw::core::style::BackgroundRepeat *bgRepeat,
    dw::core::style::BackgroundAttachment *bgAttachment,
    dw::core::style::Length *bgPositionX,
    dw::core::style::Length *bgPositionY,
    dw::core::style::Length *bgSizeX,
    dw::core::style::Length *bgSizeY,
    int *bgSizeKeyword) {
   for (int i = 1; i < stack->size (); i++) {
      Node *n = stack->getRef (i);

      if (n->style && n->style->backgroundImage) {
         *bgRepeat = n->style->backgroundRepeat;
         *bgAttachment = n->style->backgroundAttachment;
         *bgPositionX = n->style->backgroundPositionX;
         *bgPositionY = n->style->backgroundPositionY;
         *bgSizeX = n->style->backgroundSizeX;
         *bgSizeY = n->style->backgroundSizeY;
         *bgSizeKeyword = n->style->backgroundSizeKeyword;
         return n->style->backgroundImage;
      }
   }

   return NULL;
}

/**
 * \brief set the CSS pseudo class :link.
 */
void StyleEngine::setPseudoLink () {
   DoctreeNode *dn = doctree->top ();
   dn->pseudo = "link";
}

/**
 * \brief set the CSS pseudo class :visited.
 */
void StyleEngine::setPseudoVisited () {
   DoctreeNode *dn = doctree->top ();
   dn->pseudo = "visited";
}

/**
 * \brief tell the styleEngine that a html element has ended.
 */
void StyleEngine::endElement (int element) {
   assert (element == doctree->top ()->element);

   stackPop ();
   doctree->pop ();
}

void StyleEngine::preprocessAttrs (dw::core::style::StyleAttrs *attrs) {
   /* workaround for styling of inline elements; only for inline parents
    * (block parents draw their own background via the widget box).
    * Parents blockified into flex item boxes also draw their own
    * background via the widget box, so skip them here as well. */
   if (stack->size () >= 2 &&
       stack->getRef (stack->size () - 2)->style &&
       stack->getRef (stack->size () - 2)->style->display == DISPLAY_INLINE &&
       stack->getRef (stack->size () - 2)->inheritBackgroundColor &&
       !stack->getRef (stack->size () - 2)->blockifiedItem) {
      attrs->backgroundColor =
         stack->getRef (stack->size () - 2)->style->backgroundColor;
      attrs->backgroundImage =
         stack->getRef (stack->size () - 2)->style->backgroundImage;
      attrs->backgroundRepeat =
         stack->getRef (stack->size () - 2)->style->backgroundRepeat;
      attrs->backgroundAttachment =
         stack->getRef (stack->size () - 2)->style->backgroundAttachment;
      attrs->backgroundPositionX =
         stack->getRef (stack->size () - 2)->style->backgroundPositionX;
      attrs->backgroundPositionY =
         stack->getRef (stack->size () - 2)->style->backgroundPositionY;
      attrs->backgroundSizeX =
         stack->getRef (stack->size () - 2)->style->backgroundSizeX;
      attrs->backgroundSizeY =
         stack->getRef (stack->size () - 2)->style->backgroundSizeY;
      attrs->backgroundSizeKeyword =
         stack->getRef (stack->size () - 2)->style->backgroundSizeKeyword;

      attrs->valign = stack->getRef (stack->size () - 2)->style->valign;
   }
   attrs->borderColor.top = (Color *) -1;
   attrs->borderColor.bottom = (Color *) -1;
   attrs->borderColor.left = (Color *) -1;
   attrs->borderColor.right = (Color *) -1;
   /* initial value of border-width is 'medium' */
   attrs->borderWidth.top = 2;
   attrs->borderWidth.bottom = 2;
   attrs->borderWidth.left = 2;
   attrs->borderWidth.right = 2;
}

void StyleEngine::postprocessAttrs (dw::core::style::StyleAttrs *attrs) {
   /* if border-color is not specified, use color as computed value */
   if (attrs->borderColor.top == (Color *) -1)
      attrs->borderColor.top = attrs->color;
   if (attrs->borderColor.bottom == (Color *) -1)
      attrs->borderColor.bottom = attrs->color;
   if (attrs->borderColor.left == (Color *) -1)
      attrs->borderColor.left = attrs->color;
   if (attrs->borderColor.right == (Color *) -1)
      attrs->borderColor.right = attrs->color;
   /* computed value of border-width is 0 if border-style
      is 'none' or 'hidden' */
   if (attrs->borderStyle.top == BORDER_NONE ||
       attrs->borderStyle.top == BORDER_HIDDEN)
      attrs->borderWidth.top = 0;
   if (attrs->borderStyle.bottom == BORDER_NONE ||
       attrs->borderStyle.bottom == BORDER_HIDDEN)
      attrs->borderWidth.bottom = 0;
   if (attrs->borderStyle.left == BORDER_NONE ||
       attrs->borderStyle.left == BORDER_HIDDEN)
      attrs->borderWidth.left = 0;
   if (attrs->borderStyle.right == BORDER_NONE ||
       attrs->borderStyle.right == BORDER_HIDDEN)
      attrs->borderWidth.right = 0;
}

/*
 * Parse a border-radius string like "10px 40px 40px 10px" or
 * "10px 40px / 20px 30px" into the borderRadius[8] array.
 * CSS corner order: top-left, top-right, bottom-right, bottom-left.
 * Values follow the standard 1-4 value expansion:
 *   1 value:  all corners same
 *   2 values: [tl+br, tr+bl]
 *   3 values: [tl, tr+bl, br]
 *   4 values: [tl, tr, br, bl]
 */
static void parseBorderRadiusString(StyleAttrs *attrs, const char *str)
{
   if (!str) return;

   /* Parse horizontal values (before "/") and vertical (after "/") */
   CssLength hVals[4], vVals[4];
   int nH = 0, nV = 0;
   const char *p = str;

   auto parseLen = [](const char *&s, CssLength *out) -> bool {
      while (*s == ' ') s++;
      if (!*s || *s == '/') return false;
      char *end;
      float v = strtof(s, &end);
      if (end == s) return false;
      s = end;
      if (*s == '%') { out->type = CSS_LENGTH_TYPE_PERCENTAGE; out->f = v / 100.0f; s++; }
      else { out->type = CSS_LENGTH_TYPE_PX; out->i = (int)(v + 0.5f); while (*s == 'p' || *s == 'x') s++; }
      return true;
   };

   while (nH < 4 && parseLen(p, &hVals[nH])) nH++;
   if (*p == '/') {
      p++;
      while (nV < 4 && parseLen(p, &vVals[nV])) nV++;
   }
   if (nH == 0) return;
   if (nV == 0) { nV = nH; memcpy(vVals, hVals, sizeof(hVals)); }

   /* Expand 1-4 values to 4 corners: tl, tr, br, bl */
   CssLength h[4], v[4];
   switch (nH) {
      case 1: h[0]=h[1]=h[2]=h[3]=hVals[0]; break;
      case 2: h[0]=h[2]=hVals[0]; h[1]=h[3]=hVals[1]; break;
      case 3: h[0]=hVals[0]; h[1]=h[3]=hVals[1]; h[2]=hVals[2]; break;
      default: memcpy(h, hVals, sizeof(h)); break;
   }
   switch (nV) {
      case 1: v[0]=v[1]=v[2]=v[3]=vVals[0]; break;
      case 2: v[0]=v[2]=vVals[0]; v[1]=v[3]=vVals[1]; break;
      case 3: v[0]=vVals[0]; v[1]=v[3]=vVals[1]; v[2]=vVals[2]; break;
      default: memcpy(v, vVals, sizeof(v)); break;
   }

   /* Store: [tl_h, tl_v, tr_h, tr_v, br_h, br_v, bl_h, bl_v] */
   Length corners[8];
   for (int i = 0; i < 4; i++) {
      Length lh, lv;
      if (h[i].type == CSS_LENGTH_TYPE_PERCENTAGE)
         lh = createPerLength(h[i].f);
      else
         lh = createAbsLength(h[i].i);
      if (v[i].type == CSS_LENGTH_TYPE_PERCENTAGE)
         lv = createPerLength(v[i].f);
      else
         lv = createAbsLength(v[i].i);
      corners[i*2] = lh;
      corners[i*2+1] = lv;
   }
   memcpy(attrs->borderRadius, corners, sizeof(corners));
}

/* Defined in cssparser.cc; gives the accepted value types per property. */
extern const CssPropertyInfo Css_property_info[];

namespace {

/* Term kinds for the calc() evaluator: 0 = plain number, 1 = length.
 * A length term is a linear combination of a percentage (fraction of
 * the percentage base, resolved against the containing block) and an
 * absolute px amount: any valid calc() expression reduces to
 * per * base + abs, because calc() only allows +,- between lengths
 * and *,/ with plain numbers. */
struct Term { double num; double per; double abs; int kind; };

/* Recursive-descent evaluator for the inner expression of calc(). */
struct CalcParser {
   const char *cur;
   Font *font;
   double rootFontSize;

   void skipWs () { while (*cur && dIsspace (*cur)) cur++; }

   bool parseExpr (Term &out, int depth) {
      Term lhs;
      if (!parseTerm (lhs, depth))
         return false;
      for (;;) {
         skipWs ();
         char op = *cur;
         if (op != '+' && op != '-')
            break;
         cur++;
         Term rhs;
         if (!parseTerm (rhs, depth))
            return false;
         if (lhs.kind == 0 && rhs.kind == 0) {
            lhs.num = op == '+' ? lhs.num + rhs.num : lhs.num - rhs.num;
         } else if (lhs.kind == 1 && rhs.kind == 1) {
            /* length + length: combine the percentage and absolute
             * components (this is what allows e.g. calc(100% - 20px)) */
            lhs.per = op == '+' ? lhs.per + rhs.per : lhs.per - rhs.per;
            lhs.abs = op == '+' ? lhs.abs + rhs.abs : lhs.abs - rhs.abs;
         } else
            return false; /* cannot add a number to a length */
      }
      out = lhs;
      return true;
   }

   bool parseTerm (Term &out, int depth) {
      Term lhs;
      if (!parseFactor (lhs, depth))
         return false;
      for (;;) {
         skipWs ();
         char op = *cur;
         if (op != '*' && op != '/')
            break;
         cur++;
         Term rhs;
         if (!parseFactor (rhs, depth))
            return false;
         if (op == '*') {
            if (lhs.kind == 0 && rhs.kind == 0) {
               lhs.num *= rhs.num;
            } else if (lhs.kind == 0 && rhs.kind == 1) {
               lhs.kind = 1;
               lhs.per = lhs.num * rhs.per;
               lhs.abs = lhs.num * rhs.abs;
            } else if (lhs.kind == 1 && rhs.kind == 0) {
               lhs.per *= rhs.num;
               lhs.abs *= rhs.num;
            } else
               return false; /* length * length */
         } else {
            if (rhs.kind != 0 || rhs.num == 0.0)
               return false;
            if (lhs.kind == 0)
               lhs.num /= rhs.num;
            else {
               lhs.per /= rhs.num;
               lhs.abs /= rhs.num;
            }
         }
      }
      out = lhs;
      return true;
   }

   bool parseFactor (Term &out, int depth) {
      skipWs ();
      if (depth > 16)
         return false;
      if (*cur == '(') {
         cur++;
         if (!parseExpr (out, depth + 1))
            return false;
         skipWs ();
         if (*cur != ')')
            return false;
         cur++;
         return true;
      }
      if (*cur == '-') {
         cur++;
         if (!parseFactor (out, depth + 1))
            return false;
         out.num = -out.num;
         out.per = -out.per;
         out.abs = -out.abs;
         return true;
      }
      if (*cur == '+') {
         cur++;
         return parseFactor (out, depth + 1);
      }
      char *endp = NULL;
      double v = strtod (cur, &endp);
      if (endp == cur)
         return false;
      cur = endp;
      const char *u = cur;
      while (*cur && !dIsspace (*cur) && *cur != '+' && *cur != '-' &&
             *cur != '*' && *cur != '/' && *cur != ')')
         cur++;
      int ulen = (int)(cur - u);
      out.num = out.per = out.abs = 0;
      out.kind = 0;
      if (ulen == 1 && u[0] == '%') {
         out.kind = 1;
         out.per = v / 100.0;
      } else if (ulen == 0) {
         out.kind = 0;
         out.num = v;
      } else if (ulen == 2 && dStrnAsciiCasecmp (u, "px", 2) == 0) {
         out.kind = 1; out.abs = v;
      } else if (ulen == 2 && dStrnAsciiCasecmp (u, "em", 2) == 0) {
         out.kind = 1; out.abs = v * font->size;
      } else if (ulen == 2 && dStrnAsciiCasecmp (u, "ex", 2) == 0) {
         out.kind = 1; out.abs = v * font->xHeight;
      } else if (ulen == 2 && dStrnAsciiCasecmp (u, "ch", 2) == 0) {
         out.kind = 1; out.abs = v * font->zeroWidth;
      } else if (ulen == 3 && dStrnAsciiCasecmp (u, "rem", 3) == 0) {
         out.kind = 1; out.abs = v * rootFontSize;
      } else if (ulen == 2 && dStrnAsciiCasecmp (u, "pt", 2) == 0) {
         out.kind = 1; out.abs = v * 96.0 / 72.0;
      } else if (ulen == 2 && dStrnAsciiCasecmp (u, "vw", 2) == 0) {
         out.kind = 1; out.abs = v * 10.24;  /* approx: 1024px viewport */
      } else if (ulen == 2 && dStrnAsciiCasecmp (u, "vh", 2) == 0) {
         out.kind = 1; out.abs = v * 7.68;   /* approx: 768px viewport */
      } else {
         return false;
      }
      return true;
   }
};

} // namespace

/**
 * \brief Evaluate the inner expression of a calc() function (without the
 * surrounding "calc(" and ")") into a percentage component and an
 * absolute px component.
 *
 * Any valid calc() length expression is a linear combination
 * "per * base + abs" (see struct Term), so the result is returned as
 * two components: *perOut is the fraction of the percentage base (e.g.
 * 1.0 for "100%") and *absOut the absolute px amount. Either may be
 * zero; both zero is a valid zero length. Returns false when the
 * expression is not a valid length calculation (plain number, unknown
 * unit, unsupported functions such as min()/max()).
 */
static bool evalCalcComponentsRaw (const char *expr, Font *font,
                                   double rootFontSize,
                                   double *perOut, double *absOut)
{
   CalcParser p;
   p.cur = expr;
   p.font = font;
   p.rootFontSize = rootFontSize;
   Term t;
   t.num = t.per = t.abs = 0; t.kind = 0;
   if (!p.parseExpr (t, 0))
      return false;
   p.skipWs ();
   if (*p.cur != '\0' && *p.cur != ')')
      return false;
   if (t.kind == 0)
      return false; /* plain number: not a length */
   *perOut = t.per;
   *absOut = t.abs;
   return true;
}

/**
 * \brief True when a flex shorthand token is a UNITLESS number
 * (a flex-grow/flex-shrink factor), as opposed to a flex-basis
 * token (length with unit, percentage or keyword like auto/content).
 * Per CSS, "flex: 300px" is basis=300px with grow=1 -- the number
 * must not be mistaken for a grow factor.
 */
static bool flexShorthandTokenIsNumber (const char *s)
{
   if (!s || !*s)
      return false;
   const char *p = s;
   if (*p == '+' || *p == '-')
      p++;
   bool digits = false, dot = false;
   for (; *p; p++) {
      if (dIsdigit (*p))
         digits = true;
      else if (*p == '.' && !dot)
         dot = true;
      else
         return false;
   }
   return digits;
}

/**
 * \brief True when a percentage length in this property resolves
 * against the containing block's inline size (width).
 *
 * Per CSS, all percentage margins and paddings, width/inline-size and
 * their min/max variants, left/right (and inline inset) offsets,
 * text-indent and column gaps resolve against the containing block
 * width, so a mixed calc() (percentage + absolute) can be resolved at
 * apply time against the estimated available width. Percentages of
 * height-based properties (height, top, bottom, row-gap, font-size,
 * line-height) resolve against other bases that are unknown at parse
 * time; mixed calc() values keep the old drop-with-warning behavior
 * for them.
 */
static bool calcPercentBaseIsWidth (CssPropertyName name)
{
   switch (name) {
      case CSS_PROPERTY_WIDTH:
      case CSS_PROPERTY_MIN_WIDTH:
      case CSS_PROPERTY_MAX_WIDTH:
      case CSS_PROPERTY_INLINE_SIZE:
      case CSS_PROPERTY_MIN_INLINE_SIZE:
      case CSS_PROPERTY_MAX_INLINE_SIZE:
      case CSS_PROPERTY_MARGIN_TOP:
      case CSS_PROPERTY_MARGIN_BOTTOM:
      case CSS_PROPERTY_MARGIN_LEFT:
      case CSS_PROPERTY_MARGIN_RIGHT:
      case CSS_PROPERTY_MARGIN_INLINE:
      case CSS_PROPERTY_MARGIN_INLINE_START:
      case CSS_PROPERTY_MARGIN_INLINE_END:
      case CSS_PROPERTY_MARGIN_BLOCK:
      case CSS_PROPERTY_MARGIN_BLOCK_START:
      case CSS_PROPERTY_MARGIN_BLOCK_END:
      case CSS_PROPERTY_PADDING_TOP:
      case CSS_PROPERTY_PADDING_BOTTOM:
      case CSS_PROPERTY_PADDING_LEFT:
      case CSS_PROPERTY_PADDING_RIGHT:
      case CSS_PROPERTY_PADDING_INLINE:
      case CSS_PROPERTY_PADDING_INLINE_START:
      case CSS_PROPERTY_PADDING_INLINE_END:
      case CSS_PROPERTY_PADDING_BLOCK:
      case CSS_PROPERTY_PADDING_BLOCK_START:
      case CSS_PROPERTY_PADDING_BLOCK_END:
      case CSS_PROPERTY_LEFT:
      case CSS_PROPERTY_RIGHT:
      case CSS_PROPERTY_INSET:
      case CSS_PROPERTY_INSET_INLINE:
      case CSS_PROPERTY_INSET_INLINE_START:
      case CSS_PROPERTY_INSET_INLINE_END:
      case CSS_PROPERTY_TEXT_INDENT:
      case CSS_PROPERTY_COLUMN_GAP:
      case CSS_PROPERTY_GRID_COLUMN_GAP:
      case CSS_PROPERTY_GAP:
         return true;
      default:
         return false;
   }
}

/**
 * \brief Make changes to StyleAttrs attrs according to CssPropertyList props.
 */
void StyleEngine::apply (int i, StyleAttrs *attrs, CssPropertyList *props,
                         BrowserWindow *bw, Font *referenceFont) {
   FontAttrs fontAttrs = *attrs->font;
   Font *parentFont = referenceFont ? referenceFont
                                    : stack->get (i - 1).style->font;
   char *c, *fontName;
   int lineHeight;
   DilloUrl *imgUrl = NULL;

   /* Determine font first so it can be used to resolve relative lengths. */
   for (int j = 0; j < props->size (); j++) {
      CssProperty *p = props->getRef (j);

      /* Skip unresolved CSS variables and custom property definitions.
       * For 'inherit', copy the parent's computed value for non-inherited
       * properties (for inherited properties, the parent's value is already
       * in attrs from the cascade). */
      if (p->type == CSS_TYPE_VAR || p->name == CSS_PROPERTY_CUSTOM)
         continue;
      if (p->name == CSS_PROPERTY_ALIGN_CONTENT ||
          p->name == CSS_PROPERTY_ALIGN_ITEMS ||
          p->name == CSS_PROPERTY_ALIGN_SELF ||
          p->name == CSS_PROPERTY_COLUMN_GAP ||
          p->name == CSS_PROPERTY_ROW_GAP || p->name == CSS_PROPERTY_GAP ||
          p->name == CSS_PROPERTY_FLEX ||
          p->name == CSS_PROPERTY_FLEX_BASIS ||
          p->name == CSS_PROPERTY_FLEX_DIRECTION ||
          p->name == CSS_PROPERTY_FLEX_WRAP ||
          p->name == CSS_PROPERTY_FLEX_GROW ||
          p->name == CSS_PROPERTY_FLEX_SHRINK ||
          p->name == CSS_PROPERTY_JUSTIFY_CONTENT ||
          p->name == CSS_PROPERTY_ORDER) {
         /* NB: p->value is a union — only read strVal/lenVal for the
          * matching type, otherwise strVal is an int reinterpreted as a
          * pointer and CSS_LENGTH_VALUE() asserts. */
         bool isStr = p->type == CSS_TYPE_STRING || p->type == CSS_TYPE_SYMBOL ||
                      p->type == CSS_TYPE_URI || p->type == CSS_TYPE_GRID_VALUE;
         bool isLen = p->type == CSS_TYPE_LENGTH ||
                      p->type == CSS_TYPE_LENGTH_PERCENTAGE ||
                      p->type == CSS_TYPE_SIGNED_LENGTH ||
                      p->type == CSS_TYPE_LENGTH_PERCENTAGE_NUMBER ||
                      p->type == CSS_TYPE_AUTO;
         _MSG_VERBOSE("StyleEngine::apply flex prop %s: type=%d int=%d str=%s len=%f\n",
              Css_property_info[p->name].symbol, p->type, p->value.intVal,
              isStr && p->value.strVal ? p->value.strVal : "-",
              isLen ? CSS_LENGTH_VALUE (p->value.lenVal) : 0.0f);
      }
      if (p->type == CSS_TYPE_INHERIT) {
         Style *parentStyle = (i > 0) ? stack->get (i - 1).style : NULL;
         if (parentStyle) {
            switch (p->name) {
            case CSS_PROPERTY_WIDTH:  attrs->width = parentStyle->width; break;
            case CSS_PROPERTY_HEIGHT: attrs->height = parentStyle->height; break;
            case CSS_PROPERTY_MIN_WIDTH:  attrs->minWidth = parentStyle->minWidth; break;
            case CSS_PROPERTY_MAX_WIDTH:  attrs->maxWidth = parentStyle->maxWidth; break;
            case CSS_PROPERTY_MIN_HEIGHT: attrs->minHeight = parentStyle->minHeight; break;
            case CSS_PROPERTY_MAX_HEIGHT: attrs->maxHeight = parentStyle->maxHeight; break;
            case CSS_PROPERTY_BOX_SIZING: attrs->boxSizing = parentStyle->boxSizing; break;
            /* Non-inherited properties seen with ": inherit" in
             * real-world CSS (e.g. linux.com): take the parent's
             * computed value per CSS 2.1. Plain enum copies only -
             * refcounted members (colors, images, fonts) must not be
             * copied here without taking a reference. Other
             * non-inherited properties keep their resetValues()
             * default, which is still safer than the union garbage
             * they would get in the second loop. */
            case CSS_PROPERTY_DISPLAY: attrs->display = parentStyle->display; break;
            case CSS_PROPERTY_VERTICAL_ALIGN: attrs->valign = parentStyle->valign; break;
            default: break; /* inherited props: already in attrs */
            }
         }
         continue;
      }

      switch (p->name) {
         case CSS_PROPERTY_FONT_FAMILY:
            // Check font names in comma separated list.
            // Note, that p->value.strVal is modified, so that in future calls
            // the matching font name can be used directly.
            fontName = NULL;
            while (p->value.strVal) {
               if ((c = strchr(p->value.strVal, ',')))
                  *c = '\0';
               dStrstrip(p->value.strVal);

               if (dStrAsciiCasecmp (p->value.strVal, "inherit") == 0) {
                  // 'inherit': keep the font inherited from the parent
                  break;
               } else if (dStrAsciiCasecmp (p->value.strVal, "serif") == 0)
                  fontName = prefs.font_serif;
               else if (dStrAsciiCasecmp (p->value.strVal, "sans-serif") == 0)
                  fontName = prefs.font_sans_serif;
               else if (dStrAsciiCasecmp (p->value.strVal, "cursive") == 0)
                  fontName = prefs.font_cursive;
               else if (dStrAsciiCasecmp (p->value.strVal, "fantasy") == 0)
                  fontName = prefs.font_fantasy;
               else if (dStrAsciiCasecmp (p->value.strVal, "monospace") == 0)
                  fontName = prefs.font_monospace;
               else if (Font::exists(layout, p->value.strVal))
                  fontName = p->value.strVal;

               if (fontName) {   // font found
                  if (!Font::exists(layout, fontName))
                     // the FLTK font layer will substitute a default font
                     MSG_WARN("font-family \"%s\" is not installed; "
                              "FLTK will substitute another font\n",
                              fontName);
                  else if ((fontName == prefs.font_cursive ||
                            fontName == prefs.font_fantasy) &&
                           strcmp(fontName, prefs.font_sans_serif) == 0)
                     // no distinct cursive/fantasy font configured
                     MSG_WARN("no distinct %s font configured "
                              "(using \"%s\")\n",
                              fontName == prefs.font_cursive ?
                                 "cursive" : "fantasy", fontName);
                  fontAttrs.name = fontName;
                  break;
               } else if (c) {   // try next from list
                  MSG_WARN("font-family \"%s\" is not installed; "
                           "trying next font in the list\n",
                           p->value.strVal);
                  memmove(p->value.strVal, c + 1, strlen(c + 1) + 1);
               } else {          // no font found
                  MSG_WARN("no usable font in font-family list; "
                           "keeping the inherited font\n");
                  break;
               }
            }

            break;
         case CSS_PROPERTY_FONT_SIZE:
            if (p->type == CSS_TYPE_ENUM) {
               switch (p->value.intVal) {
                  case CSS_FONT_SIZE_XX_SMALL:
                     fontAttrs.size = roundInt(8.1 * prefs.font_factor * zoom);
                     break;
                  case CSS_FONT_SIZE_X_SMALL:
                     fontAttrs.size = roundInt(9.7 * prefs.font_factor * zoom);
                     break;
                  case CSS_FONT_SIZE_SMALL:
                     fontAttrs.size = roundInt(11.7 * prefs.font_factor * zoom);
                     break;
                  case CSS_FONT_SIZE_MEDIUM:
                     fontAttrs.size = roundInt(14.0 * prefs.font_factor * zoom);
                     break;
                  case CSS_FONT_SIZE_LARGE:
                     fontAttrs.size = roundInt(16.8 * prefs.font_factor * zoom);
                     break;
                  case CSS_FONT_SIZE_X_LARGE:
                     fontAttrs.size = roundInt(20.2 * prefs.font_factor * zoom);
                     break;
                  case CSS_FONT_SIZE_XX_LARGE:
                     fontAttrs.size = roundInt(24.2 * prefs.font_factor * zoom);
                     break;
                  case CSS_FONT_SIZE_SMALLER:
                     fontAttrs.size = roundInt(fontAttrs.size * 0.83 * zoom);
                     break;
                  case CSS_FONT_SIZE_LARGER:
                     fontAttrs.size = roundInt(fontAttrs.size * 1.2 * zoom);
                     break;
                  default:
                     assert(false); // invalid font-size enum
               }
            } else {
               computeValue (&fontAttrs.size, p->value.lenVal, parentFont,
                  parentFont->size);
            }

            if (fontAttrs.size < prefs.font_min_size)
               fontAttrs.size = prefs.font_min_size;
            if (fontAttrs.size > prefs.font_max_size)
               fontAttrs.size = prefs.font_max_size;

            break;
         case CSS_PROPERTY_FONT_STYLE:
            fontAttrs.style = (FontStyle) p->value.intVal;
            break;
         case CSS_PROPERTY_FONT_WEIGHT:

            if (p->type == CSS_TYPE_ENUM) {
               switch (p->value.intVal) {
                  case CSS_FONT_WEIGHT_BOLD:
                     fontAttrs.weight = 700;
                     break;
                  case CSS_FONT_WEIGHT_BOLDER:
                     fontAttrs.weight += 300;
                     break;
                  case CSS_FONT_WEIGHT_LIGHT:
                     fontAttrs.weight = 100;
                     break;
                  case CSS_FONT_WEIGHT_LIGHTER:
                     fontAttrs.weight -= 300;
                     break;
                  case CSS_FONT_WEIGHT_NORMAL:
                     fontAttrs.weight = 400;
                     break;
                  default:
                     assert(false); // invalid font weight value
                     break;
               }
            } else {
               fontAttrs.weight = p->value.intVal;
            }

            if (fontAttrs.weight < 100)
               fontAttrs.weight = 100;
            if (fontAttrs.weight > 900)
               fontAttrs.weight = 900;

            break;
         case CSS_PROPERTY_LETTER_SPACING:
            if (p->type == CSS_TYPE_ENUM) {
               if (p->value.intVal == CSS_LETTER_SPACING_NORMAL) {
                  fontAttrs.letterSpacing = 0;
               }
            } else {
               computeValue (&fontAttrs.letterSpacing, p->value.lenVal,
                  parentFont, parentFont->size);
            }

            /* Limit letterSpacing to reasonable values to avoid overflows e.g,
             * when measuring word width.
             */
            if (fontAttrs.letterSpacing > 1000)
               fontAttrs.letterSpacing = 1000;
            else if (fontAttrs.letterSpacing < -1000)
               fontAttrs.letterSpacing = -1000;
            break;
         case CSS_PROPERTY_FONT_VARIANT:
            fontAttrs.fontVariant = (FontVariant) p->value.intVal;
            break;
         default:
            break;
      }
   }

   attrs->font = Font::create (layout, &fontAttrs);

   for (int j = 0; j < props->size (); j++) {
      CssProperty *p = props->getRef (j);

      /* 'inherit' entries were already handled in the first loop
       * (parent's computed value copied for the non-inherited
       * properties listed there; inherited properties already carry
       * the parent's value in attrs from the cascade copy). They must
       * not reach the switch below: p->value was only set as
       * intVal=0, so reading the union as lenVal/strVal yields
       * uninitialized memory (e.g. "color: inherit" forced black,
       * "display: inherit" forced DISPLAY_BLOCK=0). */
      if (p->type == CSS_TYPE_INHERIT)
         continue;

             /* Skip unresolved CSS variables and custom property definitions,
        * except border-radius multi-value strings */
       if (p->type == CSS_TYPE_VAR || p->name == CSS_PROPERTY_CUSTOM) {
          if (p->name == CSS_PROPERTY_BORDER_RADIUS && p->value.strVal)
             parseBorderRadiusString(attrs, p->value.strVal);
          /* calc() expressions are stored as CSS_TYPE_VAR with the raw
           * string (e.g. "calc(100% - 70%)"); try to resolve them to a
           * plain length and let the switch below handle them. */
          else if (p->type == CSS_TYPE_VAR && p->value.strVal &&
                   dStrnAsciiCasecmp (p->value.strVal, "calc", 4) == 0) {
             /* Only for properties that take a length */
             CssValueType vt = Css_property_info[p->name].type[0];
             if (vt == CSS_TYPE_LENGTH || vt == CSS_TYPE_LENGTH_PERCENTAGE ||
                 vt == CSS_TYPE_SIGNED_LENGTH) {
                const char *calcStr = p->value.strVal;
                double calPer, calAbs;
                if (evalCalcComponents (calcStr + 4, attrs->font,
                                        &calPer, &calAbs)) {
                   if (calPer == 0.0) {
                      p->value.lenVal = CSS_CREATE_LENGTH ((float) calAbs,
                                                           CSS_LENGTH_TYPE_PX);
                      p->type = CSS_TYPE_LENGTH;
                   } else if (calAbs == 0.0) {
                      p->value.lenVal = CSS_CREATE_LENGTH ((float) calPer,
                                                       CSS_LENGTH_TYPE_PERCENTAGE);
                      p->type = CSS_TYPE_LENGTH_PERCENTAGE;
                   } else if (calcPercentBaseIsWidth ((CssPropertyName) p->name)) {
                      /* Mixed percentage + absolute length, e.g.
                       * calc(100% - 180px) as used all over github.com.
                       * CssLength cannot represent the combination, so
                       * resolve the percentage against the estimated
                       * containing block width now and store an absolute
                       * length. (Height-based properties keep the old
                       * drop-with-warning behavior: their percentage
                       * base, the containing block height, is unknown at
                       * parse time.) */
                      int base = estimateAvailWidth ();
                      double px = calAbs + calPer * base / zoom;
                      _MSG ("StyleEngine: mixed calc() '%s' -> %dpx "
                            "(per=%.4f abs=%.1f base=%d)\n",
                            calcStr, (int) px, calPer, calAbs, base);
                      p->value.lenVal = CSS_CREATE_LENGTH ((float) px,
                                                           CSS_LENGTH_TYPE_PX);
                      p->type = CSS_TYPE_LENGTH;
                   } else {
                      _MSG_WARN ("StyleEngine: ignoring unsupported calc() '%s'\n",
                                 calcStr);
                      continue;
                   }
                } else {
                   _MSG_WARN ("StyleEngine: ignoring unsupported calc() '%s'\n",
                              calcStr);
                   continue;
                }
             } else
                continue;
          } else
             continue;
       }

       switch (p->name) {
         /* \todo missing cases */
         case CSS_PROPERTY_BACKGROUND_ATTACHMENT:
            attrs->backgroundAttachment =
               (BackgroundAttachment) p->value.intVal;
            break;
         case CSS_PROPERTY_BACKGROUND_COLOR:
            if (p->type == CSS_TYPE_ENUM ||
                ((p->value.intVal >> 24) & 0xff) == 0xff)
               /* 'transparent' or alpha == 0 */
               attrs->backgroundColor = NULL;
            else if (prefs.allow_white_bg || p->value.intVal != 0xffffff)
               attrs->backgroundColor = Color::create(layout, p->value.intVal);
            else
               attrs->backgroundColor =
                  Color::create(layout, prefs.white_bg_replacement);
            break;
         case CSS_PROPERTY_BACKGROUND_IMAGE:
            // p->value.strVal should be absolute, so baseUrl is not needed
            imgUrl = a_Url_new (p->value.strVal, NULL);
            break;
         case CSS_PROPERTY_BACKGROUND_POSITION:
            computeLength (&attrs->backgroundPositionX, p->value.posVal->posX,
                           attrs->font);
            computeLength (&attrs->backgroundPositionY, p->value.posVal->posY,
                           attrs->font);
            break;
         case CSS_PROPERTY_BACKGROUND_SIZE:
            computeLength (&attrs->backgroundSizeX, p->value.sizeVal->sizeX,
                           attrs->font);
            computeLength (&attrs->backgroundSizeY, p->value.sizeVal->sizeY,
                           attrs->font);
            attrs->backgroundSizeKeyword = (int)p->value.sizeVal->keyword;
            break;
         case CSS_PROPERTY_BACKGROUND_REPEAT:
            attrs->backgroundRepeat = (BackgroundRepeat) p->value.intVal;
            break;
         case CSS_PROPERTY_BORDER_COLLAPSE:
            attrs->borderCollapse = (BorderCollapse) p->value.intVal;
            break;
         case CSS_PROPERTY_BORDER_TOP_COLOR:
            attrs->borderColor.top =
               (p->type == CSS_TYPE_ENUM ||
                ((p->value.intVal >> 24) & 0xff) == 0xff) ? NULL :
               Color::create (layout, p->value.intVal);
            break;
         case CSS_PROPERTY_BORDER_BOTTOM_COLOR:
            attrs->borderColor.bottom =
               (p->type == CSS_TYPE_ENUM ||
                ((p->value.intVal >> 24) & 0xff) == 0xff) ? NULL :
               Color::create (layout, p->value.intVal);
            break;
         case CSS_PROPERTY_BORDER_LEFT_COLOR:
            attrs->borderColor.left =
               (p->type == CSS_TYPE_ENUM ||
                ((p->value.intVal >> 24) & 0xff) == 0xff) ? NULL :
               Color::create (layout, p->value.intVal);
            break;
         case CSS_PROPERTY_BORDER_RIGHT_COLOR:
            attrs->borderColor.right =
               (p->type == CSS_TYPE_ENUM ||
                ((p->value.intVal >> 24) & 0xff) == 0xff) ? NULL :
               Color::create (layout, p->value.intVal);
            break;
         case CSS_PROPERTY_BORDER_BOTTOM_STYLE:
            attrs->borderStyle.bottom = (BorderStyle) p->value.intVal;
            break;
         case CSS_PROPERTY_BORDER_LEFT_STYLE:
            attrs->borderStyle.left = (BorderStyle) p->value.intVal;
            break;
         case CSS_PROPERTY_BORDER_RIGHT_STYLE:
            attrs->borderStyle.right = (BorderStyle) p->value.intVal;
            break;
         case CSS_PROPERTY_BORDER_TOP_STYLE:
            attrs->borderStyle.top = (BorderStyle) p->value.intVal;
            break;
         case CSS_PROPERTY_BORDER_BOTTOM_WIDTH:
            computeBorderWidth (&attrs->borderWidth.bottom, p, attrs->font);
            break;
         case CSS_PROPERTY_BORDER_LEFT_WIDTH:
            computeBorderWidth (&attrs->borderWidth.left, p, attrs->font);
            break;
         case CSS_PROPERTY_BORDER_RIGHT_WIDTH:
            computeBorderWidth (&attrs->borderWidth.right, p, attrs->font);
            break;
         case CSS_PROPERTY_BORDER_TOP_WIDTH:
            computeBorderWidth (&attrs->borderWidth.top, p, attrs->font);
            break;
         case CSS_PROPERTY_BORDER_SPACING:
            computeValue (&attrs->hBorderSpacing, p->value.lenVal,attrs->font);
            computeValue (&attrs->vBorderSpacing, p->value.lenVal,attrs->font);
            break;
          case CSS_PROPERTY_BORDER_RADIUS: {
             /* Can be a single CssLength or a CSS_TYPE_VAR string with
              * multiple values: "10px 40px 40px 10px" or "10px / 20px".
              * Layout: borderRadius[8] = [tl_h, tl_v, tr_h, tr_v,
              *                            br_h, br_v, bl_h, bl_v] */
             if (p->type == CSS_TYPE_VAR && p->value.strVal) {
                parseBorderRadiusString(attrs, p->value.strVal);
             } else {
                for (int k = 0; k < 8; k++)
                   computeLength (&attrs->borderRadius[k], p->value.lenVal,
                                  attrs->font);
             }
             break;
          }
         case CSS_PROPERTY_BOTTOM:
            computeLength (&attrs->bottom, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_CLEAR:
            attrs->clear = (ClearType) p->value.intVal;
            break;
         case CSS_PROPERTY_COLOR:
            attrs->color = Color::create (layout, p->value.intVal);
            break;
         case CSS_PROPERTY_CURSOR:
            attrs->cursor = (Cursor) p->value.intVal;
            break;
         case CSS_PROPERTY_DISPLAY:
            attrs->display = (DisplayType) p->value.intVal;
            if (attrs->display == DISPLAY_NONE)
               stack->getRef (i)->displayNone = true;
            break;
         case CSS_PROPERTY_FLOAT:
            attrs->vloat = (FloatType) p->value.intVal;
            break;
         case CSS_PROPERTY_ALIGN_CONTENT: {
            /* parser list: 0 flex-start .. 5 space-evenly, 6 stretch,
             * 7 normal (= stretch) */
            int v = p->value.intVal;
            attrs->alignContent = (v == 7) ? FLEX_ALIGN_CONTENT_STRETCH : v;
            break;
         }
         case CSS_PROPERTY_ALIGN_ITEMS: {
            /* parser list: 0 normal (= stretch), 1 flex-start .. 5 stretch */
            int v = p->value.intVal;
            attrs->alignItems =
               (v == 0) ? FLEX_ALIGN_STRETCH : (FlexAlign) (v - 1);
            break;
         }
         case CSS_PROPERTY_ALIGN_SELF: {
            /* parser list: 0 auto, 1 normal (= stretch), 2 flex-start ..
             * 6 stretch */
            int v = p->value.intVal;
            if (v == 0)
               attrs->alignSelf = FLEX_ALIGN_SELF_AUTO;
            else
               attrs->alignSelf =
                  (v == 1) ? FLEX_ALIGN_STRETCH : (FlexAlign) (v - 2);
            break;
         }
         case CSS_PROPERTY_COLUMN_GAP:
            /* "column-gap" applies to flex AND grid containers;
             * "grid-column-gap" is its legacy alias. Keep both attr
             * families in sync (the grid container reads
             * gridColumnGap, flex reads gapColumn). */
            if (p->type == CSS_TYPE_ENUM) /* "normal" */
               attrs->gapColumn = attrs->gridColumnGap = createAbsLength (0);
            else {
               computeLength (&attrs->gapColumn, p->value.lenVal, attrs->font);
               attrs->gridColumnGap = attrs->gapColumn;
            }
            break;
         case CSS_PROPERTY_ROW_GAP:
            if (p->type == CSS_TYPE_ENUM) /* "normal" */
               attrs->gapRow = attrs->gridRowGap = createAbsLength (0);
            else {
               computeLength (&attrs->gapRow, p->value.lenVal, attrs->font);
               attrs->gridRowGap = attrs->gapRow;
            }
            break;
         case CSS_PROPERTY_GAP:
            /* shorthand: single value sets both row and column gap,
             * for flex and grid containers alike */
            if (p->type == CSS_TYPE_ENUM) { /* "normal" */
               attrs->gapRow = attrs->gapColumn = createAbsLength (0);
               attrs->gridRowGap = attrs->gridColumnGap = attrs->gapRow;
            } else {
               computeLength (&attrs->gapRow, p->value.lenVal, attrs->font);
               attrs->gapColumn = attrs->gapRow;
               attrs->gridRowGap = attrs->gridColumnGap = attrs->gapRow;
            }
            break;
         case CSS_PROPERTY_FLEX: {
            /* shorthand: none | auto | initial | <grow> <shrink>? <basis>? */
            const char *v = p->value.strVal;
            if (!v)
               break;
            if (dStrAsciiCasecmp (v, "none") == 0) {
               attrs->flexGrow = 0; attrs->flexShrink = 0;
               attrs->flexBasis = LENGTH_AUTO; attrs->flexBasisContent = false;
            } else if (dStrAsciiCasecmp (v, "auto") == 0) {
               attrs->flexGrow = 1; attrs->flexShrink = 1;
               attrs->flexBasis = LENGTH_AUTO; attrs->flexBasisContent = false;
            } else if (dStrAsciiCasecmp (v, "initial") == 0) {
               attrs->flexGrow = 0; attrs->flexShrink = 1;
               attrs->flexBasis = LENGTH_AUTO; attrs->flexBasisContent = false;
            } else {
               /* Shorthand grammar: [ <grow> <shrink>? || <basis> ].
                * A UNITLESS number is a grow/shrink factor; a token
                * with a unit, '%' or a keyword is the basis. In
                * particular a single length ("flex: 300px") means
                * grow=1 shrink=1 basis=300px -- NOT grow=300! */
               lout::misc::SimpleVector<char *> *parts = splitStr (v, ' ');
               int n = parts->size ();
               int idx = 0;
               const char *basis = NULL;
               float grow = 1.0f, shrink = 1.0f;
               bool numberFirst = false;

               if (idx < n && flexShorthandTokenIsNumber (parts->get (idx))) {
                  grow = (float) atof (parts->get (idx++));
                  numberFirst = true;
                  if (idx < n &&
                      flexShorthandTokenIsNumber (parts->get (idx)))
                     shrink = (float) atof (parts->get (idx++));
                  if (idx < n)
                     basis = parts->get (idx++);
               } else if (idx < n) {
                  /* basis-only form: grow=1 shrink=1 */
                  basis = parts->get (idx++);
               }
               /* NB: no side effects inside MAX(), it may evaluate its
                * second argument twice. */
               attrs->flexGrow = MAX (0.0f, grow);
               attrs->flexShrink = MAX (0.0f, shrink);
               if (basis) {
                  if (dStrAsciiCasecmp (basis, "auto") == 0) {
                     attrs->flexBasis = LENGTH_AUTO;
                     attrs->flexBasisContent = false;
                  } else if (dStrAsciiCasecmp (basis, "content") == 0) {
                     attrs->flexBasis = LENGTH_AUTO;
                     attrs->flexBasisContent = true;
                  } else if (strchr (basis, '%')) {
                     attrs->flexBasis =
                        createPerLength (atof (basis) / 100.0);
                     attrs->flexBasisContent = false;
                  } else if (dIsdigit (basis[0]) || basis[0] == '.') {
                     /* Length with a unit (px, em, rem, ...): evaluate
                      * the unit properly instead of assuming px. */
                     double calPer, calAbs;
                     if (evalCalcComponents (basis, attrs->font,
                                             &calPer, &calAbs) &&
                         calPer == 0.0)
                        attrs->flexBasis =
                           createAbsLength ((int) (calAbs * zoom));
                     else
                        /* unitless number: treat as px */
                        attrs->flexBasis =
                           createAbsLength ((int) (atof (basis) * zoom));
                     attrs->flexBasisContent = false;
                  } else
                     _MSG_WARN ("StyleEngine: ignoring unsupported flex "
                                "basis '%s'\n", basis);
               } else if (numberFirst) {
                  /* "flex: <number>" alone: basis is 0 per spec. */
                  attrs->flexBasis = createAbsLength (0);
                  attrs->flexBasisContent = false;
               }
               _MSG("StyleEngine: flex shorthand '%s' -> grow=%g shrink=%g basis=0x%x content=%d\n",
                    v, attrs->flexGrow, attrs->flexShrink,
                    (int) attrs->flexBasis, (int) attrs->flexBasisContent);
               for (int k = 0; k < parts->size (); k++)
                  dFree (parts->get (k));
               delete parts;
            }
            break;
         }
         case CSS_PROPERTY_FLEX_BASIS: {
            /* raw value (GRID_VALUE): auto | content | <length> | <%> |
             * calc(...) */
            const char *v = p->value.strVal;
            if (!v)
               break;
            if (dStrAsciiCasecmp (v, "auto") == 0) {
               attrs->flexBasis = LENGTH_AUTO;
               attrs->flexBasisContent = false;
            } else if (dStrAsciiCasecmp (v, "content") == 0) {
               attrs->flexBasis = LENGTH_AUTO;
               attrs->flexBasisContent = true;
            } else if (dStrnAsciiCasecmp (v, "calc", 4) == 0) {
               double calPer, calAbs;
               if (evalCalcComponents (v + 4, attrs->font, &calPer, &calAbs)) {
                  if (calPer == 0.0) {
                     attrs->flexBasis =
                        createAbsLength ((int) (calAbs * zoom));
                     attrs->flexBasisContent = false;
                  } else if (calAbs == 0.0) {
                     attrs->flexBasis = createPerLength (calPer);
                     attrs->flexBasisContent = false;
                  } else {
                     /* Mixed percentage + absolute, e.g.
                      * flex: calc(25% + 1px): resolve the percentage
                      * against the estimated flex container width (same
                      * approach as the calc() handling in the property
                      * loop above). */
                     int base = estimateAvailWidth ();
                     double px = calAbs + calPer * base / zoom;
                     _MSG ("StyleEngine: mixed flex-basis calc() '%s' -> "
                           "%dpx (per=%.4f abs=%.1f base=%d)\n",
                           v, (int) px, calPer, calAbs, base);
                     attrs->flexBasis =
                        createAbsLength ((int) (px * zoom));
                     attrs->flexBasisContent = false;
                  }
               } else
                  _MSG_WARN ("StyleEngine: ignoring unsupported flex-basis "
                             "'%s'\n", v);
            } else if (strchr (v, '%')) {
               attrs->flexBasis = createPerLength (atof (v) / 100.0);
               attrs->flexBasisContent = false;
            } else if (dIsdigit (v[0]) || v[0] == '.') {
               attrs->flexBasis =
                  createAbsLength ((int) (atof (v) * zoom));
               attrs->flexBasisContent = false;
            } else
               _MSG_WARN ("StyleEngine: ignoring unsupported flex-basis "
                          "'%s'\n", v);
            break;
         }
         case CSS_PROPERTY_FLEX_DIRECTION:
            /* parser list order matches FlexDirection */
            attrs->flexDirection = p->value.intVal;
            break;
         case CSS_PROPERTY_FLEX_WRAP:
            /* parser list order matches FlexWrap */
            attrs->flexWrap = p->value.intVal;
            break;
         case CSS_PROPERTY_FLEX_GROW:
         case CSS_PROPERTY_FLEX_SHRINK: {
            float num = 0;
            if (CSS_LENGTH_TYPE (p->value.lenVal) == CSS_LENGTH_TYPE_NONE)
               num = (float) CSS_LENGTH_VALUE (p->value.lenVal);
            else {
               int px = 0;
               if (computeValue (&px, p->value.lenVal, attrs->font))
                  num = px;
            }
            if (p->name == CSS_PROPERTY_FLEX_GROW)
               attrs->flexGrow = MAX (0.0f, num);
            else
               attrs->flexShrink = MAX (0.0f, num);
            break;
         }
         case CSS_PROPERTY_JUSTIFY_CONTENT: {
            /* parser list: 0 flex-start .. 5 space-evenly, 6 normal (= start) */
            int v = p->value.intVal;
            attrs->justifyContent = (v == 6) ? FLEX_JUSTIFY_START : v;
            break;
         }
         case CSS_PROPERTY_ORDER:
            attrs->order = p->value.intVal;
            break;
         case CSS_PROPERTY_GRID_AREA:
            attrs->gridArea = dStrdup (p->value.strVal);
            break;
         case CSS_PROPERTY_GRID_COLUMN:
            attrs->gridColumn = dStrdup (p->value.strVal);
            break;
         case CSS_PROPERTY_GRID_COLUMN_GAP:
            /* legacy alias of "column-gap": keep both attr families
             * in sync */
            computeLength (&attrs->gridColumnGap, p->value.lenVal, attrs->font);
            attrs->gapColumn = attrs->gridColumnGap;
            break;
         case CSS_PROPERTY_GRID_ROW:
            attrs->gridRow = dStrdup (p->value.strVal);
            break;
         case CSS_PROPERTY_GRID_ROW_GAP:
            computeLength (&attrs->gridRowGap, p->value.lenVal, attrs->font);
            attrs->gapRow = attrs->gridRowGap;
            break;
         case CSS_PROPERTY_GRID_TEMPLATE_AREAS:
            attrs->gridTemplateAreas = dStrdup (p->value.strVal);
            break;
         case CSS_PROPERTY_GRID_TEMPLATE_COLUMNS:
            attrs->gridTemplateColumns = dStrdup (p->value.strVal);
            break;
         case CSS_PROPERTY_GRID_TEMPLATE_ROWS:
            attrs->gridTemplateRows = dStrdup (p->value.strVal);
            break;
         case CSS_PROPERTY_LEFT:
            computeLength (&attrs->left, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_LINE_HEIGHT:
            if (p->type == CSS_TYPE_ENUM) { //only valid enum value is "normal"
               attrs->lineHeight = dw::core::style::LENGTH_AUTO;
            } else if (p->type == CSS_TYPE_LENGTH_PERCENTAGE_NUMBER) {
               if (CSS_LENGTH_TYPE (p->value.lenVal) == CSS_LENGTH_TYPE_NONE) {
                  attrs->lineHeight =
                     createPerLength(CSS_LENGTH_VALUE(p->value.lenVal));
               } else if (computeValue (&lineHeight, p->value.lenVal,
                                        attrs->font, attrs->font->size)) {
                  attrs->lineHeight = createAbsLength(lineHeight);
               }
            }
            break;
         case CSS_PROPERTY_LIST_STYLE_POSITION:
            attrs->listStylePosition = (ListStylePosition) p->value.intVal;
            break;
         case CSS_PROPERTY_LIST_STYLE_TYPE:
            attrs->listStyleType = (ListStyleType) p->value.intVal;
            break;
         case CSS_PROPERTY_MARGIN_BOTTOM:
            computeValue (&attrs->margin.bottom, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MARGIN_LEFT:
            if (CSS_LENGTH_TYPE (p->value.lenVal) == CSS_LENGTH_TYPE_AUTO) {
               attrs->margin.left = 0;
               attrs->marginLeftAuto = true;
            } else {
               computeValue (&attrs->margin.left, p->value.lenVal, attrs->font);
               attrs->marginLeftAuto = false;
            }
            break;
         case CSS_PROPERTY_MARGIN_RIGHT:
            if (CSS_LENGTH_TYPE (p->value.lenVal) == CSS_LENGTH_TYPE_AUTO) {
               attrs->margin.right = 0;
               attrs->marginRightAuto = true;
            } else {
               computeValue (&attrs->margin.right, p->value.lenVal, attrs->font);
               attrs->marginRightAuto = false;
            }
            break;
         case CSS_PROPERTY_MARGIN_TOP:
            computeValue (&attrs->margin.top, p->value.lenVal, attrs->font);
            break;
         /* Logical properties (CSS Logical Properties L1), mapped to
          * physical sides assuming LTR writing mode. Two-value forms
          * (e.g. "margin-inline: 10px 20px") are not supported; the
          * first value is applied to both sides. */
         case CSS_PROPERTY_MARGIN_INLINE:
            if (CSS_LENGTH_TYPE (p->value.lenVal) == CSS_LENGTH_TYPE_AUTO) {
               attrs->margin.left = attrs->margin.right = 0;
               attrs->marginLeftAuto = attrs->marginRightAuto = true;
            } else {
               computeValue (&attrs->margin.left, p->value.lenVal, attrs->font);
               computeValue (&attrs->margin.right, p->value.lenVal, attrs->font);
               attrs->marginLeftAuto = attrs->marginRightAuto = false;
            }
            break;
         case CSS_PROPERTY_MARGIN_INLINE_START:
            if (CSS_LENGTH_TYPE (p->value.lenVal) == CSS_LENGTH_TYPE_AUTO) {
               attrs->margin.left = 0;
               attrs->marginLeftAuto = true;
            } else {
               computeValue (&attrs->margin.left, p->value.lenVal, attrs->font);
               attrs->marginLeftAuto = false;
            }
            break;
         case CSS_PROPERTY_MARGIN_INLINE_END:
            if (CSS_LENGTH_TYPE (p->value.lenVal) == CSS_LENGTH_TYPE_AUTO) {
               attrs->margin.right = 0;
               attrs->marginRightAuto = true;
            } else {
               computeValue (&attrs->margin.right, p->value.lenVal, attrs->font);
               attrs->marginRightAuto = false;
            }
            break;
         case CSS_PROPERTY_MARGIN_BLOCK:
            computeValue (&attrs->margin.top, p->value.lenVal, attrs->font);
            computeValue (&attrs->margin.bottom, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MARGIN_BLOCK_START:
            computeValue (&attrs->margin.top, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MARGIN_BLOCK_END:
            computeValue (&attrs->margin.bottom, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_OVERFLOW:
            attrs->overflow = (Overflow) p->value.intVal;
            break;
         case CSS_PROPERTY_BOX_SIZING:
            attrs->boxSizing = (BoxSizing) p->value.intVal;
            break;
         case CSS_PROPERTY_PADDING_TOP:
            computeValue (&attrs->padding.top, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_PADDING_BOTTOM:
            computeValue (&attrs->padding.bottom, p->value.lenVal,attrs->font);
            break;
         case CSS_PROPERTY_PADDING_LEFT:
            computeValue (&attrs->padding.left, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_PADDING_RIGHT:
            computeValue (&attrs->padding.right, p->value.lenVal, attrs->font);
            break;
         /* Logical padding properties (LTR mapping). */
         case CSS_PROPERTY_PADDING_INLINE:
            computeValue (&attrs->padding.left, p->value.lenVal, attrs->font);
            computeValue (&attrs->padding.right, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_PADDING_INLINE_START:
            computeValue (&attrs->padding.left, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_PADDING_INLINE_END:
            computeValue (&attrs->padding.right, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_PADDING_BLOCK:
            computeValue (&attrs->padding.top, p->value.lenVal, attrs->font);
            computeValue (&attrs->padding.bottom, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_PADDING_BLOCK_START:
            computeValue (&attrs->padding.top, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_PADDING_BLOCK_END:
            computeValue (&attrs->padding.bottom, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_POSITION:
            attrs->position = (Position) p->value.intVal;
            break;
         case CSS_PROPERTY_TRANSFORM:
            attrs->transform = dStrdup (p->value.strVal);
            break;
         case CSS_PROPERTY_RIGHT:
            computeLength (&attrs->right, p->value.lenVal, attrs->font);
            break;
         /* Logical inset properties (LTR mapping). */
         case CSS_PROPERTY_INSET:
            computeLength (&attrs->top, p->value.lenVal, attrs->font);
            computeLength (&attrs->right, p->value.lenVal, attrs->font);
            computeLength (&attrs->bottom, p->value.lenVal, attrs->font);
            computeLength (&attrs->left, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_INSET_INLINE:
            computeLength (&attrs->left, p->value.lenVal, attrs->font);
            computeLength (&attrs->right, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_INSET_INLINE_START:
            computeLength (&attrs->left, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_INSET_INLINE_END:
            computeLength (&attrs->right, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_INSET_BLOCK:
            computeLength (&attrs->top, p->value.lenVal, attrs->font);
            computeLength (&attrs->bottom, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_INSET_BLOCK_START:
            computeLength (&attrs->top, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_INSET_BLOCK_END:
            computeLength (&attrs->bottom, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_TEXT_ALIGN:
            attrs->textAlign = (TextAlignType) p->value.intVal;
            break;
         case CSS_PROPERTY_TEXT_DECORATION:
            attrs->textDecoration |= p->value.intVal;
            break;
         case CSS_PROPERTY_TEXT_INDENT:
            computeLength (&attrs->textIndent, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_TEXT_TRANSFORM:
            attrs->textTransform = (TextTransform) p->value.intVal;
            break;
         case CSS_PROPERTY_TOP:
            computeLength (&attrs->top, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_VERTICAL_ALIGN:
            attrs->valign = (VAlignType) p->value.intVal;
            break;
         case CSS_PROPERTY_VISIBILITY:
            /* CSS 2.1 visibility: visible/hidden/collapse (indices match
             * Css_visibility_enum_vals[] in cssparser.cc and
             * dw::core::style::Visibility). Inherited property: attrs
             * already carries the parent's computed value, and
             * resetValues() does not reset it, so only an explicit
             * value (or "inherit", handled by the loop skip) changes
             * it. "hidden"/"collapse" skip painting and hit-testing
             * while keeping layout space; "collapse" removing the
             * space for table rows/columns is not implemented yet.
             * Children may override with visibility:visible. */
            attrs->visibility = (Visibility) p->value.intVal;
            _MSG_VERBOSE ("StyleEngine::apply visibility=%d\n",
                          p->value.intVal);
            break;
         case CSS_PROPERTY_WHITE_SPACE:
            attrs->whiteSpace = (WhiteSpace) p->value.intVal;
            break;
         case CSS_PROPERTY_WIDTH:
            computeLength (&attrs->width, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_HEIGHT:
            computeLength (&attrs->height, p->value.lenVal, attrs->font);
            break;
         /* Logical size properties (LTR mapping). */
         case CSS_PROPERTY_INLINE_SIZE:
            computeLength (&attrs->width, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_BLOCK_SIZE:
            computeLength (&attrs->height, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_WORD_SPACING:
            if (p->type == CSS_TYPE_ENUM) {
               if (p->value.intVal == CSS_WORD_SPACING_NORMAL) {
                  attrs->wordSpacing = 0;
               }
            } else {
               computeValue(&attrs->wordSpacing, p->value.lenVal, attrs->font);
            }

            /* Limit to reasonable values to avoid overflows */
            if (attrs->wordSpacing > 1000)
               attrs->wordSpacing = 1000;
            else if (attrs->wordSpacing < -1000)
               attrs->wordSpacing = -1000;
            break;
         case CSS_PROPERTY_MIN_WIDTH:
            computeLength (&attrs->minWidth, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MAX_WIDTH:
            computeLength (&attrs->maxWidth, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MIN_HEIGHT:
            computeLength (&attrs->minHeight, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MAX_HEIGHT:
            computeLength (&attrs->maxHeight, p->value.lenVal, attrs->font);
            break;
         /* Logical min/max size properties (LTR mapping). */
         case CSS_PROPERTY_MIN_INLINE_SIZE:
            computeLength (&attrs->minWidth, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MAX_INLINE_SIZE:
            computeLength (&attrs->maxWidth, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MIN_BLOCK_SIZE:
            computeLength (&attrs->minHeight, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_MAX_BLOCK_SIZE:
            computeLength (&attrs->maxHeight, p->value.lenVal, attrs->font);
            break;
         case CSS_PROPERTY_Z_INDEX:
            if (p->type == CSS_LENGTH_TYPE_AUTO)
               attrs->zIndex = dw::core::style::Z_INDEX_AUTO;
            else
               attrs->zIndex = p->value.intVal;
            break;
         case CSS_PROPERTY_OPACITY:
            /* Clamp to [0,1] per CSS. NB: opacity is deliberately NOT
             * reset in StyleAttrs::resetValues(), so it inherits down
             * the element stack like visibility does. Real CSS does not
             * inherit opacity, but group opacity (an opacity:0 ancestor
             * hides its whole subtree, children cannot override) is
             * approximated correctly this way for the dominant
             * opacity:0 "hidden until revealed" pattern; partial
             * opacity is not alpha-blended yet anyway. */
            attrs->opacity = p->value.floatVal;
            if (attrs->opacity < 0) attrs->opacity = 0;
            if (attrs->opacity > 1) attrs->opacity = 1;
            break;
         case PROPERTY_X_LINK:
            attrs->x_link = p->value.intVal;
            break;
         case PROPERTY_X_LANG:
            attrs->x_lang[0] = D_ASCII_TOLOWER(p->value.strVal[0]);
            if (attrs->x_lang[0])
               attrs->x_lang[1] = D_ASCII_TOLOWER(p->value.strVal[1]);
            else
               attrs->x_lang[1] = 0;
            break;
         case PROPERTY_X_IMG:
            attrs->x_img = p->value.intVal;
            break;
         case PROPERTY_X_TOOLTIP:
            attrs->x_tooltip = Tooltip::create(layout, p->value.strVal);
            break;
         default:
            break;
      }
   }

   if (imgUrl && prefs.load_background_images &&
       !stack->getRef (i)->displayNone &&
       !(URL_FLAGS(pageUrl) & URL_SpamSafe))
   {
      attrs->backgroundImage = StyleImage::create();
      DilloImage *image =
         a_Image_new(layout,
            (void*)attrs->backgroundImage
            ->getMainImgRenderer(),
            0xffffff, 0x000000);

      // we use the pageUrl as requester to prevent cross
      // domain requests as specified in domainrc
      DilloWeb *web = a_Web_new(bw, imgUrl, pageUrl);
      web->Image = image;
      a_Image_ref(image);
      web->flags |= WEB_Image;

      int clientKey;
      if ((clientKey = a_Capi_open_url(web, NULL, NULL)) != 0) {
                  a_Bw_add_client(bw, clientKey, 0);
                  a_Bw_add_url(bw, imgUrl);
                  attrs->backgroundImage->connectDeletion
                     (new StyleImageDeletionReceiver (clientKey));
      }
   }
   a_Url_free (imgUrl);
}

/**
 * \brief Resolve relative lengths to absolute values.
 */
bool StyleEngine::computeValue (int *dest, CssLength value, Font *font) {
   switch (CSS_LENGTH_TYPE (value)) {
      case CSS_LENGTH_TYPE_PX:
         *dest = roundInt (CSS_LENGTH_VALUE (value) * zoom);
         return true;
      case CSS_LENGTH_TYPE_MM:
         *dest = roundInt (CSS_LENGTH_VALUE (value) * dpmm * zoom);
         return true;
      case CSS_LENGTH_TYPE_EM:
         /* Doesn't need zoom as it is already applied to font->size */
         *dest = roundInt (CSS_LENGTH_VALUE (value) * font->size);
         return true;
      case CSS_LENGTH_TYPE_EX:
         /* Doesn't need zoom as it is already applied to font->xHeight */
         *dest = roundInt (CSS_LENGTH_VALUE(value) * font->xHeight);
         return true;
      case CSS_LENGTH_TYPE_CH:
         *dest = roundInt (CSS_LENGTH_VALUE(value) * font->zeroWidth);
         return true;
      case CSS_LENGTH_TYPE_REM:
         if (stack->size() < 2) {
            *dest = 0;
         } else {
            dw::core::style::Style *root_style = stack->getRef (1)->style;
            if (root_style)
               *dest = roundInt (CSS_LENGTH_VALUE(value) * root_style->font->size);
            else
               *dest = 0;
         }
         return true;
      case CSS_LENGTH_TYPE_VW:
         *dest = roundInt (CSS_LENGTH_VALUE(value) * layout->getWidthViewport() / 100);
         return true;
      case CSS_LENGTH_TYPE_VH:
         *dest = roundInt (CSS_LENGTH_VALUE(value) * layout->getHeightViewport() / 100);
         return true;
      case CSS_LENGTH_TYPE_VMIN:
         *dest = roundInt (CSS_LENGTH_VALUE(value) * MIN(layout->getWidthViewport(), layout->getHeightViewport()) / 100);
         return true;
      case CSS_LENGTH_TYPE_VMAX:
         *dest = roundInt (CSS_LENGTH_VALUE(value) * MAX(layout->getWidthViewport(), layout->getHeightViewport()) / 100);
         return true;
      case CSS_LENGTH_TYPE_NONE:
         // length values other than 0 without unit are only allowed
         // in special cases (line-height) and have to be handled
         // separately. Treat any other unitless value as invalid
         // instead of asserting (a browser must not abort on bad CSS).
         if ((int) CSS_LENGTH_VALUE (value) == 0) {
            *dest = 0;
            return true;
         }
         _MSG_WARN("StyleEngine::computeValue: ignoring unitless length %g "
                   "(only 0 is allowed here)\n", CSS_LENGTH_VALUE (value));
         return false;
      default:
         break;
   }

   return false;
}

bool StyleEngine::computeValue (int *dest, CssLength value, Font *font,
                                int percentageBase) {
   if (CSS_LENGTH_TYPE (value) == CSS_LENGTH_TYPE_PERCENTAGE) {
      *dest = roundInt (CSS_LENGTH_VALUE (value) * percentageBase);
      return true;
   } else
      return computeValue (dest, value, font);
}

bool StyleEngine::computeLength (dw::core::style::Length *dest,
                                 CssLength value, Font *font) {
   int v;

   if (CSS_LENGTH_TYPE (value) == CSS_LENGTH_TYPE_PERCENTAGE) {
      *dest = createPerLength (CSS_LENGTH_VALUE (value));
      return true;
   } else if (CSS_LENGTH_TYPE (value) == CSS_LENGTH_TYPE_AUTO) {
      *dest = dw::core::style::LENGTH_AUTO;
      return true;
   } else if (computeValue (&v, value, font)) {
      *dest = createAbsLength (v);
      return true;
   }

   return false;
}

bool StyleEngine::evalCalcComponents (const char *expr, Font *font,
                                      double *perOut, double *absOut)
{
   /* Root font size for rem units, as in apply(). */
   double rootSize = font->size;
   if (stack->size () >= 2 && stack->getRef (1)->style &&
       stack->getRef (1)->style->font)
      rootSize = stack->getRef (1)->style->font->size;
   return evalCalcComponentsRaw (expr, font, rootSize, perOut, absOut);
}

void StyleEngine::computeBorderWidth (int *dest, CssProperty *p,
                                      dw::core::style::Font *font) {
   if (p->type == CSS_TYPE_ENUM) {
      switch (p->value.intVal) {
         case CSS_BORDER_WIDTH_THIN:
            *dest = 1;
            break;
         case CSS_BORDER_WIDTH_MEDIUM:
            *dest = 2;
            break;
         case CSS_BORDER_WIDTH_THICK:
            *dest = 3;
            break;
         default:
            assert(false);
      }
   } else {
      computeValue (dest, p->value.lenVal, font);
      /* Negative border widths are not permitted (CSS 2.1 8.5.1). */
      if (*dest < 0)
         *dest = 0;
   }
}

/**
 * \brief Compute the style of the current (top) element as if it had the
 *        given pseudo class, e.g. "before" or "after", for generated content.
 *        Sets *hasContent when a "content" property other than none/normal
 *        matches. Does not touch the cached styles of the element itself.
 */
Style * StyleEngine::pseudoStyle (BrowserWindow *bw, const char *pseudo,
                                  bool *hasContent)
{
   int i = stack->size () - 1;
   CssPropertyList props;
   StyleAttrs attrs = *stack->getRef (i - 1)->style;

   attrs.resetValues ();
   preprocessAttrs (&attrs);

   DoctreeNode *dn = stack->getRef (i)->doctreeNode;
   const char *savedPseudo = dn->pseudo;
   dn->pseudo = pseudo;
   cssContext->apply (&props, doctree, dn, NULL, NULL, NULL);
   dn->pseudo = savedPseudo;

   *hasContent = false;
   for (int j = 0; j < props.size (); j++) {
      CssProperty *p = props.getRef (j);
      if (p->name == CSS_PROPERTY_CONTENT && p->value.strVal &&
          dStrAsciiCasecmp (p->value.strVal, "none") != 0 &&
          dStrAsciiCasecmp (p->value.strVal, "normal") != 0)
         *hasContent = true;
   }

   apply (i, &attrs, &props, bw);
   postprocessAttrs (&attrs);

   return Style::create (&attrs);
}

/**
 * \brief Compute the style of the element at stack index i as if it had the
 *        given pseudo-element (e.g. ":first-line" or ":first-letter"),
 *        based on the element's normal style.
 *        Returns NULL when no rules for the pseudo-element apply.
 */
Style * StyleEngine::pseudoElementStyle0 (int i, BrowserWindow *bw,
                                          const char *pseudo)
{
   if (i < 1 || i >= stack->size ())
      return NULL;

   style (bw); // ensure that the style of the current node is computed
   Style *normalStyle = stack->getRef (i)->style;
   if (!normalStyle)
      return NULL;

   CssPropertyList props;

   DoctreeNode *dn = stack->getRef (i)->doctreeNode;
   const char *savedPseudo = dn->pseudo;
   dn->pseudo = pseudo;
   cssContext->applyPseudoElement (&props, doctree, dn, pseudo);
   dn->pseudo = savedPseudo;

   if (props.size () == 0)
      return NULL;

   /* The pseudo-element inherits from its originating element, so start
    * from the element's computed style. Background properties are not
    * inherited, though: unless the rule sets them, the first line/letter
    * must not repeat the background of its element. Relative font sizes
    * refer to the element's font, not to the font of the element's
    * parent. */
   StyleAttrs attrs = *normalStyle;
   attrs.backgroundColor = NULL;
   attrs.backgroundImage = NULL;
   attrs.backgroundRepeat = BACKGROUND_REPEAT;
   attrs.backgroundAttachment = BACKGROUND_ATTACHMENT_SCROLL;
   attrs.backgroundPositionX = attrs.backgroundPositionY = createPerLength (0);
   apply (i, &attrs, &props, bw, normalStyle->font);
   postprocessAttrs (&attrs);

   Style *pseudoStyle = Style::create (&attrs);
   if (pseudoStyle == normalStyle) {
      pseudoStyle->unref ();
      return NULL;
   }

   return pseudoStyle;
}

Style * StyleEngine::firstLineStyle (BrowserWindow *bw)
{
   return pseudoElementStyle0 (stack->size () - 1, bw, "first-line");
}

Style * StyleEngine::parentFirstLineStyle (BrowserWindow *bw)
{
   return pseudoElementStyle0 (stack->size () - 2, bw, "first-line");
}

Style * StyleEngine::firstLetterStyle (BrowserWindow *bw)
{
   return pseudoElementStyle0 (stack->size () - 1, bw, "first-letter");
}

Style * StyleEngine::parentFirstLetterStyle (BrowserWindow *bw)
{
   return pseudoElementStyle0 (stack->size () - 2, bw, "first-letter");
}

/**
 * \brief Similar to StyleEngine::style(), but with backgroundColor set.
 * A normal style might have backgroundColor == NULL to indicate a transparent
 * background. This method ensures that backgroundColor is set.
 */
Style * StyleEngine::backgroundStyle (BrowserWindow *bw) {
   if (!stack->getRef (stack->size () - 1)->backgroundStyle) {
      StyleAttrs attrs = *style (bw);

      for (int i = stack->size () - 1; i >= 0 && ! attrs.backgroundColor; i--)
         attrs.backgroundColor = stack->getRef (i)->style->backgroundColor;

      assert (attrs.backgroundColor);
      stack->getRef (stack->size () - 1)->backgroundStyle =
         Style::create (&attrs);
   }
   return stack->getRef (stack->size () - 1)->backgroundStyle;
}

/**
 * \brief Create a new style object based on the previously opened / closed
 * HTML elements and the nonCssProperties that have been set.
 * This method is private. Call style() to get a current style object.
 */
/**
 * \brief Resolve CSS var() references in a property list using custom
 *        properties collected from the element stack.
 */

/* Resolve a var() reference to its final value, recursively: both the
 * fallback ("var(--a, var(--b, #fff))", the Primer rename pattern used
 * thousands of times on github.com) and looked-up custom property
 * values that themselves reference other variables
 * ("--x: var(--y)") are resolved. Returns a newly allocated string
 * (caller must dFree()), or NULL when unresolvable. Depth-limited
 * against circular definitions. */
static char *resolveVarRecursive (const char *v,
                  lout::misc::SimpleVector<Dstr *> *varNames,
                  lout::misc::SimpleVector<Dstr *> *varValues,
                  int depth)
{
   if (depth > 8)
      return NULL;
   if (strncmp (v, "var(", 4) != 0)
      return dStrdup (v); /* plain value, nothing to resolve */

   const char *start = v + 4;
   const char *end = strrchr (v, ')');
   if (!end || end <= start)
      return NULL;

   /* First top-level comma separates the name from the fallback. */
   const char *comma = NULL;
   int parenDepth = 0;
   for (const char *c = start; c < end; c++) {
      if (*c == '(')
         parenDepth++;
      else if (*c == ')')
         parenDepth--;
      else if (*c == ',' && parenDepth == 0) {
         comma = c;
         break;
      }
   }

   const char *nameEnd = comma ? comma : end;
   int nameLen = nameEnd - start;
   while (nameLen > 0 && (start[nameLen-1] == ' ' || start[nameLen-1] == '\t'))
      nameLen--;
   while (nameLen > 0 && (*start == ' ' || *start == '\t')) {
      start++;
      nameLen--;
   }
   if (nameLen <= 0 || nameLen >= 256)
      return NULL;
   char nameBuf[256];
   memcpy (nameBuf, start, nameLen);
   nameBuf[nameLen] = '\0';

   /* Search from the END: custom property entries are appended in
    * cascade order (ascending specificity, then source order; inline
    * styles and !important come last), so the LAST occurrence of a
    * name is the winning declaration. */
   for (int k = varNames->size () - 1; k >= 0; k--) {
      if (strcmp (varNames->get (k)->str, nameBuf) == 0) {
         /* Found: the value itself may reference further variables. */
         return resolveVarRecursive (varValues->get (k)->str,
                                     varNames, varValues, depth + 1);
      }
   }

   if (comma) {
      const char *fb = comma + 1;
      while (fb < end && (*fb == ' ' || *fb == '\t'))
         fb++;
      int fbLen = end - fb;
      while (fbLen > 0 && (fb[fbLen-1] == ' ' || fb[fbLen-1] == '\t'))
         fbLen--;
      if (fbLen > 0) {
         char *fbStr = (char *) dMalloc (fbLen + 1);
         memcpy (fbStr, fb, fbLen);
         fbStr[fbLen] = '\0';
         char *ret = resolveVarRecursive (fbStr, varNames, varValues,
                                          depth + 1);
         dFree (fbStr);
         return ret;
      }
   }
   return NULL;
}

/* Substitute var() references embedded anywhere in 'in' (e.g. inside a
 * gradient string) using the custom property map built by
 * resolveCssVariables(). Returns a newly allocated string (caller must
 * dFree()); unresolvable references are kept as-is. */
static char *resolveEmbeddedVars (const char *in,
                  lout::misc::SimpleVector<Dstr *> *varNames,
                  lout::misc::SimpleVector<Dstr *> *varValues)
{
   Dstr *out = dStr_new ("");
   const char *p = in;

   while (*p) {
      const char *vp = strstr (p, "var(");
      if (!vp) {
         dStr_append (out, p);
         break;
      }
      dStr_append_l (out, p, vp - p);
      const char *end = strchr (vp + 4, ')');
      if (!end) {
         dStr_append (out, vp);
         break;
      }
      const char *comma = NULL;
      for (const char *c = vp + 4; c < end; c++) {
         if (*c == ',') { comma = c; break; }
      }
      const char *nameStart = vp + 4;
      const char *nameEnd = comma ? comma : end;
      int nameLen = nameEnd - nameStart;
      while (nameLen > 0 &&
             (nameStart[nameLen-1] == ' ' || nameStart[nameLen-1] == '\t'))
         nameLen--;
      while (nameLen > 0 && (*nameStart == ' ' || *nameStart == '\t')) {
         nameStart++;
         nameLen--;
      }
      const char *resolved = NULL;
      if (nameLen > 0 && nameLen < 256) {
         char nameBuf[256];
         memcpy (nameBuf, nameStart, nameLen);
         nameBuf[nameLen] = '\0';
         /* Last occurrence wins: entries are appended in cascade
          * order (see resolveVarRecursive). */
         for (int k = varNames->size () - 1; k >= 0; k--) {
            if (strcmp (varNames->get (k)->str, nameBuf) == 0) {
               resolved = varValues->get (k)->str;
               break;
            }
         }
      }
      if (resolved) {
         dStr_append (out, resolved);
      } else if (comma) {
         /* Fallback value after the comma. */
         const char *fb = comma + 1;
         while (fb < end && (*fb == ' ' || *fb == '\t'))
            fb++;
         dStr_append_l (out, fb, end - fb);
      } else {
         /* Unresolvable reference: keep it as-is. */
         dStr_append_l (out, vp, end - vp + 1);
      }
      p = end + 1;
   }
   char *ret = dStrdup (out->str);
   dStr_free (out, true);
   return ret;
}

/* Extract a solid color from a gradient string: the first non-transparent,
 * parseable color stop (the segment before the first comma is treated as
 * the gradient direction and skipped). Returns true and sets *col on
 * success. */
static bool extractGradientColor (const char *gradient, int32_t *col)
{
   const char *lp = strchr (gradient, '(');
   if (!lp)
      return false;
   const char *comma = strchr (lp + 1, ',');
   if (!comma)
      return false;
   const char *p2 = comma + 1;
   while (*p2) {
      while (*p2 == ' ' || *p2 == '\t')
         p2++;
      if (!*p2 || *p2 == ')')
         break;
      const char *endStop = strchr (p2, ',');
      const char *closeParen = strchr (p2, ')');
      if (!endStop || (closeParen && closeParen < endStop))
         endStop = closeParen;
      if (!endStop)
         endStop = p2 + strlen (p2);
      int len = endStop - p2;
      while (len > 0 && (p2[len-1] == ' ' || p2[len-1] == '\t'))
         len--;
      if (len > 0 && len < 256) {
         char colorBuf[256];
         memcpy (colorBuf, p2, len);
         colorBuf[len] = '\0';
         if (dStrAsciiCasecmp (colorBuf, "transparent") != 0) {
            int err = 1;
            int32_t c = a_Color_parse (colorBuf, -1, &err);
            if (c != -1) {
               *col = c;
               return true;
            }
         }
      }
      p2 = endStop + 1;
   }
   return false;
}

/* True when the property list sets background-clip: text. Dillo cannot
 * clip backgrounds to the text glyphs, so a gradient on such an element
 * must NOT be flattened to a solid background color (that would paint a
 * solid box behind the text and typically make it unreadable). */
static bool propsHaveBackgroundClipText (CssPropertyList *props)
{
   for (int j = 0; j < props->size (); j++) {
      CssProperty *p = props->getRef (j);
      if (p->name == CSS_PROPERTY_BACKGROUND_CLIP &&
          p->type == CSS_TYPE_ENUM &&
          p->value.intVal == CSS_BACKGROUND_CLIP_TEXT)
         return true;
   }
   return false;
}

void StyleEngine::resolveCssVariables (int i, CssPropertyList *props) {
   /* Free the resolved strings of the previous element; its apply()
    * has already consumed them (see resolvedVarStrings in
    * styleengine.hh). */
   for (int k = 0; k < resolvedVarStrings.size (); k++)
      dFree (resolvedVarStrings.get (k));
   resolvedVarStrings.setSize (0);

   /* Build the complete variable map: inherited from parent + current */
   Dstr *allVars = dStr_new("");

   /* Inherit from parent's cssVars */
   if (i > 0) {
      Node *parent = stack->getRef(i - 1);
      if (parent->cssVars) {
         for (int k = 0; k < parent->cssVars->size(); k++) {
            dStr_append(allVars, parent->cssVars->get(k)->str);
            dStr_append_c(allVars, '\n');
         }
      }
   }

   /* Collect custom properties from the current merged props */
   for (int j = 0; j < props->size (); j++) {
      CssProperty *p = props->getRef (j);
      if (p->name == CSS_PROPERTY_CUSTOM && p->type == CSS_TYPE_STRING) {
         dStr_append(allVars, p->value.strVal);
         dStr_append_c(allVars, '\n');
      }
   }

   /* Store for inheritance by children */
   Node *node = stack->getRef(i);
   if (node->cssVars) {
      for (int k = 0; k < node->cssVars->size(); k++)
         dStr_free(node->cssVars->get(k), true);
      delete node->cssVars;
   }
   node->cssVars = new lout::misc::SimpleVector<Dstr *>(1);
   node->cssVars->increase();
   node->cssVars->set(0, dStr_new(allVars->str));

   /* Parse "name1\nvalue1\nname2\nvalue2\n..." into lookup arrays */
   lout::misc::SimpleVector<Dstr *> varNames(4);
   lout::misc::SimpleVector<Dstr *> varValues(4);
   {
      const char *pt = allVars->str;
      while (*pt) {
         const char *nl1 = strchr(pt, '\n');
         if (!nl1) break;
         if (nl1 == pt) {
            /* Empty line (can appear where an inherited variable
             * block meets the element's own entries): skip it so the
             * name/value pairing of the following entries stays
             * aligned. */
            pt++;
            continue;
         }
         const char *nl2 = strchr(nl1 + 1, '\n');
         if (!nl2) nl2 = pt + strlen(pt);
         int nameLen = nl1 - pt;
         int valLen = nl2 - (nl1 + 1);
         if (nameLen > 0) {
            Dstr *nm = dStr_new("");
            dStr_append_l(nm, pt, nameLen);
            Dstr *vl = dStr_new("");
            dStr_append_l(vl, nl1 + 1, valLen);
            varNames.increase();
            varNames.set(varNames.size() - 1, nm);
            varValues.increase();
            varValues.set(varValues.size() - 1, vl);
         }
         pt = (*nl2) ? nl2 + 1 : nl2;
      }
   }
   dStr_free(allVars, true);

   /* Phase 1: expand "\x01" shorthand markers in cascade order.
    * The parser stores a shorthand whose value contains var() as a
    * marker entry "shorthand-name\x01raw-value" on the shorthand's
    * first longhand (e.g. GitHub's counter pill border/padding,
    * walley.org's separator gradient and card borders). Resolve every
    * var() in the raw value, re-parse the full shorthand declaration
    * with the classic value parsers and replace the marker by the
    * resulting longhands.
    *
    * The expansion REBUILDS the list instead of copying back with
    * CssPropertyList::set(): set() overwrites same-name entries in
    * place regardless of cascade position, so an earlier rule's
    * shorthand expansion clobbered a later rule's not-yet-expanded
    * marker (".card { border: 1px solid var(--border) }" destroyed
    * ".card:hover { border-color: var(--accent) }", killing the hover
    * style), and appended longhands landed at the end of the list,
    * ahead of later rules. Rebuilding in order keeps every longhand at
    * its rule's cascade position, so the last-wins iteration in
    * StyleEngine::apply() gives later rules priority as CSS requires. */
   {
      CssPropertyList expanded; /* like props, does not own strings */
      for (int j = 0; j < props->size (); j++) {
         CssProperty *p = props->getRef (j);
         if (p->type != CSS_TYPE_VAR || !p->value.strVal ||
             !strchr (p->value.strVal, '\x01')) {
            expanded.increase ();
            *expanded.getRef (expanded.size () - 1) = *p;
            continue;
         }
         const char *v = p->value.strVal;
         const char *sep = strchr (v, '\x01');
         int nameLen = sep - v;
         bool replaced = false;
         if (nameLen > 0 && nameLen < 64) {
            char nameBuf[64];
            memcpy (nameBuf, v, nameLen);
            nameBuf[nameLen] = '\0';
            char *resolvedRaw = resolveEmbeddedVars (sep + 1, &varNames,
                                                      &varValues);
            Dstr *decl = dStr_new(nameBuf);
            dStr_append(decl, ": ");
            dStr_append(decl, resolvedRaw);
            dFree(resolvedRaw);
            CssPropertyList tmpProps(true), tmpImportant(true);
            CssParser::parseShorthandDeclaration(baseUrl, decl->str,
                                                 (int)decl->len, &tmpProps,
                                                 &tmpImportant);
            dStr_free(decl, true);
            _MSG("StyleEngine: shorthand '%s' resolved -> %d longhands\n",
                 nameBuf, tmpProps.size());
            /* Append every re-parsed longhand at the marker's position.
             * String ownership moves to resolvedVarStrings (props does
             * not own its strings); the tmp entries are marked unused to
             * avoid double free, mirroring the longhand var() path
             * below. Still-unresolved var() longhands are skipped; when
             * no copied longhand replaces the marker's own property the
             * original marker is kept below, so e.g. a captured
             * linear-gradient on background-color (walley.org's
             * separator lines) stays resolvable by the gradient branch
             * in phase 2. */
            CssPropertyList *lists[2] = { &tmpProps, &tmpImportant };
            for (int l = 0; l < 2; l++) {
               for (int k = 0; k < lists[l]->size (); k++) {
                  CssProperty *tp = lists[l]->getRef (k);
                  if (tp->type == CSS_TYPE_UNUSED ||
                      tp->type == CSS_TYPE_VAR)
                     continue;
                  CssProperty copy = *tp;
                  if (copy.type == CSS_TYPE_STRING ||
                      copy.type == CSS_TYPE_SYMBOL ||
                      copy.type == CSS_TYPE_URI ||
                      copy.type == CSS_TYPE_GRID_VALUE) {
                     resolvedVarStrings.increase ();
                     resolvedVarStrings.set (resolvedVarStrings.size () - 1,
                                             copy.value.strVal);
                     tp->type = CSS_TYPE_UNUSED;
                     tp->value.intVal = 0;
                  }
                  expanded.increase ();
                  *expanded.getRef (expanded.size () - 1) = copy;
                  if (copy.name == p->name)
                     replaced = true;
               }
            }
         }
         if (!replaced) {
            /* Nothing re-parsed onto the marker's own property (or the
             * re-parse failed entirely): keep the original marker entry
             * so its value is not lost. */
            expanded.increase ();
            *expanded.getRef (expanded.size () - 1) = *p;
         }
      }
      /* Replace props' contents with the expanded list. Neither list
       * owns its strings, so plain struct copies are safe. */
      props->setSize (expanded.size ());
      for (int k = 0; k < expanded.size (); k++)
         *props->getRef (k) = expanded.get (k);
   }

   /* Phase 2: resolve the remaining var() references (longhands,
    * gradients, calc(), grid values) in place. */
   bool clipText = propsHaveBackgroundClipText (props);
   for (int j = 0; j < props->size (); j++) {
      CssProperty *p = props->getRef (j);
      if (p->type == CSS_TYPE_GRID_VALUE && p->value.strVal &&
          strstr (p->value.strVal, "var(")) {
         /* Grid track lists / placements with embedded var() references,
          * e.g. grid-template-columns: repeat(var(--column-count),
          * minmax(0, 1fr)) as used by github.com. Resolve the variables
          * in place so the grid track parser sees a clean list: an
          * unresolved var() inside repeat() made the track parser loop
          * forever and freeze the whole browser (parsing runs inside
          * the FLTK main loop). */
         char *resolvedGrid = resolveEmbeddedVars (p->value.strVal,
                                                   &varNames, &varValues);
         _MSG("StyleEngine: grid value '%s' -> '%s'\n",
              p->value.strVal, resolvedGrid);
         p->value.strVal = resolvedGrid;
         resolvedVarStrings.increase ();
         resolvedVarStrings.set (resolvedVarStrings.size () - 1,
                                 resolvedGrid);
         continue;
      }
      if (p->type == CSS_TYPE_VAR && p->value.strVal &&
          strstr (p->value.strVal, "calc(") &&
          strstr (p->value.strVal, "var(")) {
         /* calc() with embedded var() references, e.g.
          * "calc(var(--base-size-4) * -1)" used all over github.com.
          * Substitute the variables so evalCalcComponents() in apply()
          * sees a plain expression. Unresolvable references are kept
          * as-is by resolveEmbeddedVars() and will be rejected by
          * evalCalcComponents() with a warning, as before. */
         char *resolvedCalc = resolveEmbeddedVars (p->value.strVal,
                                                   &varNames, &varValues);
         _MSG("StyleEngine: calc '%s' -> '%s'\n",
              p->value.strVal, resolvedCalc);
         p->value.strVal = resolvedCalc;
         resolvedVarStrings.increase ();
         resolvedVarStrings.set (resolvedVarStrings.size () - 1,
                                 resolvedCalc);
         continue;
      }
      if (p->type == CSS_TYPE_VAR && p->value.strVal) {
         const char *v = p->value.strVal;
         if (strncmp(v, "var(", 4) == 0) {
            /* Recursively resolve the reference, including nested
             * fallbacks ("var(--a, var(--b))") and custom properties
             * whose values reference other variables. */
            char *resolvedAlloc = resolveVarRecursive (v, &varNames,
                                                       &varValues, 0);
            const char *resolved = resolvedAlloc;
            if (resolved) {
               /* Handle linear-gradient on background-color:
                * extract a solid color from the gradient stops.
                * Skipped for background-clip: text (see
                * propsHaveBackgroundClipText). */
               if (p->name == CSS_PROPERTY_BACKGROUND_COLOR &&
                   strstr(resolved, "gradient(")) {
                  if (clipText) {
                     dFree (resolvedAlloc);
                     continue; /* leave unresolved: no background */
                  }
                  int32_t col;
                  if (extractGradientColor (resolved, &col)) {
                     p->type = CSS_TYPE_COLOR;
                     p->value.intVal = col;
                     _MSG("StyleEngine: gradient -> solid color 0x%x\n",
                          col);
                  }
                  dFree (resolvedAlloc);
                  continue; /* gradient handled or skipped */
               }
               CssPropertyName propName = (CssPropertyName) p->name;
               const char *propStr = CssParser::propertyNameString(propName);
               if (propStr) {
                  /* For shorthand marker, use "background" as the property */
                  Dstr *decl = dStr_new(propStr);
                  dStr_append(decl, ": ");
                  dStr_append(decl, resolved);
                  CssPropertyList tmpProps(true);
                  CssPropertyList tmpImportant(true);
                  CssParser::parseDeclarationBlock(baseUrl, decl->str,
                                                    (int)decl->len, &tmpProps,
                                                    &tmpImportant);
                  dStr_free(decl, true);
                  /* Find and copy the resolved property.
                   * Note: props does not own its strings (they point
                   * into the CSS rules), so we must NOT free the old
                   * value here — just overwrite it. */
                  for (int k = 0; k < tmpProps.size(); k++) {
                     CssProperty *tp = tmpProps.getRef(k);
                     if (tp->name == p->name) {
                        p->type = tp->type;
                        p->value = tp->value;
                        if (tp->type == CSS_TYPE_STRING ||
                            tp->type == CSS_TYPE_SYMBOL ||
                            tp->type == CSS_TYPE_URI ||
                            tp->type == CSS_TYPE_GRID_VALUE ||
                            tp->type == CSS_TYPE_VAR) {
                           /* The string's ownership moves from
                            * tmpProps to the resolved-strings list
                            * (props does not own its strings). */
                           resolvedVarStrings.increase ();
                           resolvedVarStrings.set (
                              resolvedVarStrings.size () - 1,
                              tp->value.strVal);
                        }
                        tp->type = CSS_TYPE_UNUSED; /* prevent double-free */
                        tp->value.intVal = 0;
                        break;
                     }
                  }
               }
            }
            dFree (resolvedAlloc);
         } else if (p->name == CSS_PROPERTY_BACKGROUND_COLOR &&
                    strstr (v, "gradient(")) {
            /* Gradient notation with embedded var() references, e.g.
             * background: linear-gradient(to right, transparent,
             * var(--border), transparent). The value does not start with
             * var(), so the branch above never sees it: resolve the
             * variables inside the gradient string, then extract a solid
             * color from the stops (dillo has no real gradient
             * rendering). */
            if (clipText)
               continue; /* leave unresolved: no background */
            char *resolvedGrad = resolveEmbeddedVars (v, &varNames,
                                                      &varValues);
            int32_t col;
            if (extractGradientColor (resolvedGrad, &col)) {
               p->type = CSS_TYPE_COLOR;
               p->value.intVal = col;
               _MSG("StyleEngine: gradient '%s' -> solid color 0x%x\n",
                    resolvedGrad, col);
            } else {
               _MSG("StyleEngine: gradient '%s' -> no usable color stop\n",
                    resolvedGrad);
            }
            dFree (resolvedGrad);
            continue;
         }
      }
   }

   for (int k = 0; k < varNames.size(); k++) {
      dStr_free(varNames.get(k), true);
      dStr_free(varValues.get(k), true);
   }
}

/* Compute the style of stack entry i from its parent's style and all
 * matching CSS rules. When the node's "hovered" flag is set, :hover rules
 * match as well. Returns a new reference (via Style::create()). */
Style * StyleEngine::computeStyle (int i, BrowserWindow *bw) {
   CssPropertyList props, *styleAttrProperties, *styleAttrPropertiesImportant;
   CssPropertyList *nonCssProperties;
   // get previous style from the stack
   Style *parentStyle = stack->getRef (i - 1)->style;
   /* When computing a :hover variant (this node or an ancestor is
    * marked hovered by the caller), inherit from the parent's hover
    * variant instead of its base style: per CSS the parent also
    * matches :hover in that state, so inherited properties (color,
    * visibility, opacity, ...) must come from the parent's hover
    * style. Previously the base style was always copied, so e.g. the
    * child of an opacity:0 element kept opacity:0 in its hover
    * variant even when a ".ancestor:hover .parent{opacity:1}" rule
    * restored the parent (GitHub avatar status text stayed
    * invisible on hover). */
   DoctreeNode *callerDn = stack->getRef (i)->doctreeNode;
   if (callerDn && parentStyle->hoverStyle &&
       (callerDn->hovered || (callerDn->parent && callerDn->parent->hovered)))
      parentStyle = parentStyle->hoverStyle;
   StyleAttrs attrs = *parentStyle;

   // reset values that are not inherited according to CSS
   attrs.resetValues ();
   preprocessAttrs (&attrs);

   styleAttrProperties = stack->getRef (i)->styleAttrProperties;
   styleAttrPropertiesImportant = stack->getRef(i)->styleAttrPropertiesImportant;
   nonCssProperties = stack->getRef (i)->nonCssProperties;

   // merge style information
   cssContext->apply (&props, doctree, stack->getRef(i)->doctreeNode,
                      styleAttrProperties, styleAttrPropertiesImportant,
                      nonCssProperties);

   // resolve CSS var() references using custom properties
   resolveCssVariables (i, &props);

   // apply style
   apply (i, &attrs, &props, bw);

   postprocessAttrs (&attrs);

   /* Fallback: display:table-cell behaves as inline-block unless inside
    * a table context (display:table, table-row, or row-group). When the
    * parent is a CSS table container or row, keep table-cell so html.cc
    * can add it to the dw::Table. */
   if (attrs.display == DISPLAY_TABLE_CELL && i > 0) {
      DisplayType parentDisplay = stack->getRef (i - 1)->style->display;
      if (parentDisplay != DISPLAY_TABLE &&
          parentDisplay != DISPLAY_TABLE_ROW &&
          parentDisplay != DISPLAY_TABLE_ROW_GROUP &&
          parentDisplay != DISPLAY_TABLE_HEADER_GROUP &&
          parentDisplay != DISPLAY_TABLE_FOOTER_GROUP)
         attrs.display = DISPLAY_INLINE_BLOCK;
   }

   return Style::create (&attrs);
}

Style * StyleEngine::style0 (int i, BrowserWindow *bw) {
   // Ensure that StyleEngine::style0() has not been called before for
   // this element.
   // Style computation is expensive so limit it as much as possible.
   // If this assertion is hit, you need to rearrange the code that is
   // doing styleEngine calls to call setNonCssHint() before calling
   // style() or wordStyle() for each new element.
   assert (stack->getRef (i)->style == NULL);

   Style *s = computeStyle (i, bw);

   {
      DoctreeNode *dn = stack->getRef (i)->doctreeNode;
      if (dn && s->position == POSITION_ABSOLUTE) {
         const char *klass = (dn->klass && dn->klass->size () > 0) ?
                            dn->klass->get (0) : "";
         _MSG_VERBOSE("StyleEngine::style0 abspos elem=%d class=%s display=%d "
                      "width=0x%x height=0x%x margin=%d,%d,%d,%d boxSizing=%d "
                      "overflow=%d\n",
                      dn->element, klass, (int) s->display,
                      (int) s->width, (int) s->height,
                      (int) s->margin.left, (int) s->margin.right,
                      (int) s->margin.top, (int) s->margin.bottom,
                      (int) s->boxSizing, (int) s->overflow);
      }
   }

   /* Compute the :hover variants of the style (only when the document
    * contains :hover rules at all), so that widgets can switch to them
    * when the mouse pointer enters them or when hover propagation from
    * an entered ancestor reaches them.
    *
    * Per CSS, :hover matches the pointer target AND all its ancestors,
    * so two variants are computed:
    * - hoverStyle: the node and its ancestor chain are marked (used
    *   when the pointer is over the element itself -- then the element
    *   and its ancestors are all :hover);
    * - ancestorHoverStyle: only the ancestor chain is marked, not the
    *   node itself (used when hover propagation from an entered
    *   ancestor reaches this element -- then only the ancestors are
    *   :hover, so e.g. ".container:hover .child" rules apply but the
    *   child's own ".child:hover" rules must not). */
   if (cssContext->getHasHoverRules ()) {
      DoctreeNode *dn = stack->getRef (i)->doctreeNode;
      if (dn) {
         /* The persistent match cache holds negative descendant-selector
          * results from normal-state matching, which would poison
          * hover-state matching (and vice versa): compute the variants
          * with a fresh cache and restore the saved one afterwards. */
         MatchCache savedCache;
         cssContext->saveMatchCache (&savedCache);
         cssContext->resetMatchCache ();

         for (DoctreeNode *n = dn; n; n = n->parent)
            n->hovered = true;
         Style *hs = computeStyle (i, bw);
         for (DoctreeNode *n = dn; n; n = n->parent)
            n->hovered = false;
         if (hs != s) {
            _MSG_VERBOSE ("StyleEngine::style0: hover variant differs, setting "
                          "hoverStyle (elem=%d id=%s class=%s)\n", dn->element,
                          dn->id ? dn->id : "-",
                          dn->klass && dn->klass->size () > 0 ?
                          (const char *) dn->klass->get (0) : "-");
            hs->debugDiff (s);
            s->setHoverStyle (hs);
         } else {
            _MSG_VERBOSE ("StyleEngine::style0: hover variant identical "
                          "(elem=%d)\n", dn->element);
            hs->unref ();
         }

         if (dn->parent) {
            for (DoctreeNode *n = dn->parent; n; n = n->parent)
               n->hovered = true;
            Style *as = computeStyle (i, bw);
            for (DoctreeNode *n = dn->parent; n; n = n->parent)
               n->hovered = false;
            if (as != s) {
               _MSG_VERBOSE ("StyleEngine::style0: ancestor-hover variant "
                             "differs, setting ancestorHoverStyle (elem=%d id=%s class=%s)\n",
                             dn->element, dn->id ? dn->id : "-",
                             dn->klass && dn->klass->size () > 0 ?
                             (const char *) dn->klass->get (0) : "-");
               as->debugDiff (s);
               s->setAncestorHoverStyle (as);
            } else {
               as->unref ();
            }
         }

         cssContext->restoreMatchCache (&savedCache);
      }
   }

   /* Assign the style to the stack slot only AFTER the hover variant
    * computation: estimateAvailWidth() walks the whole stack and caps
    * the available width at each level's absolute width. With the slot
    * already assigned, the variant computation would cap the base at
    * this element's own just-computed width and re-resolve calc()/
    * percentage lengths against that circular base (e.g.
    * calc(100%/7 - 1rem) collapsing from 155px to 6px on
    * linuxfoundation.org), making hover variants size-affecting and
    * causing a relayout jump on every hover style switch. With the
    * slot still NULL the variant sees exactly the same stack state as
    * the original computation, so lengths resolve identically and the
    * variants differ only by genuine :hover rule effects. */
   stack->getRef (i)->style = s;

   return stack->getRef (i)->style;
}

/* Derive the style of a word (inline content) from the style of its
 * element. Returns a new reference (via Style::create()). */
Style * StyleEngine::computeWordStyle (Style *s) {
   StyleAttrs attrs = *s;
   attrs.resetValues ();

   /* Only inherit background for inline elements. Block-level elements
    * (e.g. <pre>, or floated / abs-positioned elements blockified by CSS)
    * draw their own background via the widget box; text inside them must
    * remain transparent so the element background shows through, matching
    * Firefox/Chrome behavior. Inline elements blockified into flex items
    * (CSS Flexbox §4) draw their own box background as well. */
   bool isInlineBox = s->display == DISPLAY_INLINE &&
      s->vloat == FLOAT_NONE &&
      s->position != POSITION_ABSOLUTE &&
      s->position != POSITION_FIXED &&
      !stack->getRef (stack->size () - 1)->blockifiedItem;
   if (isInlineBox &&
       stack->getRef (stack->size() - 1)->inheritBackgroundColor) {
      attrs.backgroundColor = s->backgroundColor;
      attrs.backgroundImage = s->backgroundImage;
      attrs.backgroundRepeat = s->backgroundRepeat;
      attrs.backgroundAttachment = s->backgroundAttachment;
      attrs.backgroundPositionX = s->backgroundPositionX;
      attrs.backgroundPositionY = s->backgroundPositionY;
   }

   attrs.valign = s->valign;

   /* Borders of inline elements apply to their words, but (per CSS)
    * do not affect the line height. Block-level elements (including
    * inline-block and floated/abs-positioned blockified boxes) draw their
    * border as part of the widget box, so it must not be repeated for
    * every word (which would draw a border above each line of text). */
   if (isInlineBox) {
      /* HTML table-internal tags (table, tr, td, th) default to
       * display:inline because tables are driven by tag handlers, but
       * their border is drawn by the table/cell widget - not per word
       * (otherwise every word inside a bordered cell gets its own box). */
      static int i_TD = -1, i_TH = -1, i_TR = -1, i_TABLE = -1;
      if (i_TD == -1) {
         i_TD = a_Html_tag_index("td");
         i_TH = a_Html_tag_index("th");
         i_TR = a_Html_tag_index("tr");
         i_TABLE = a_Html_tag_index("table");
      }
      DoctreeNode *dn = stack->getRef(stack->size() - 1)->doctreeNode;
      bool tableInternal = dn &&
         (dn->element == i_TD || dn->element == i_TH ||
          dn->element == i_TR || dn->element == i_TABLE);
      if (!tableInternal) {
      attrs.borderWidth = s->borderWidth;
      attrs.borderStyle = s->borderStyle;
      attrs.borderColor = s->borderColor;
      }
      /* Also keep position-related properties for inline elements
       * so that relatively positioned inline content can be offset. */
      attrs.position = s->position;
      attrs.top = s->top;
      attrs.right = s->right;
      attrs.bottom = s->bottom;
      attrs.left = s->left;
   }

   return Style::create(&attrs);
}

Style * StyleEngine::wordStyle0 (BrowserWindow *bw) {
   Style *s = style (bw);
   Style *ws = computeWordStyle (s);
   stack->getRef(stack->size() - 1)->wordStyle = ws;

   /* Compute the :hover variant of the word style, derived from the
    * :hover variant of the element style. */
   if (cssContext->getHasHoverRules ()) {
      int i = stack->size () - 1;
      DoctreeNode *dn = stack->getRef (i)->doctreeNode;
      /* Temporarily detach the element style from the stack slot so the
       * variant computation sees the same stack state as the original
       * style0() computation (see the comment there): otherwise
       * estimateAvailWidth() caps the base width at this element's own
       * absolute width and calc()/percentage lengths resolve
       * circularly. */
      Style *savedStyle = stack->getRef (i)->style;
      stack->getRef (i)->style = NULL;
      dn->hovered = true;
      Style *hs = computeStyle (i, bw);
      Style *hws = computeWordStyle (hs);
      dn->hovered = false;
      stack->getRef (i)->style = savedStyle;
      hs->unref ();
      if (hws != ws)
         ws->setHoverStyle (hws);
      else
         hws->unref ();

      /* Ancestor-hover variant: derived from the element's
       * ancestorHoverStyle (only the ancestor chain marked), used
       * when hover propagation from an entered ancestor reaches the
       * textblock carrying these words. Without it, rules like
       * ".container:hover .child" could never reveal text hidden
       * with opacity:0/visibility:hidden (GitHub avatar status
       * text), because words keep their parse-time styles. */
      if (s->ancestorHoverStyle) {
         Style *aws = computeWordStyle (s->ancestorHoverStyle);
         if (aws != ws)
            ws->setAncestorHoverStyle (aws);
         else
            aws->unref ();
      }
   }

   return stack->getRef (stack->size () - 1)->wordStyle;
}

/**
 * \brief Estimate the content width available to the current element.
 *
 * Used for parse-time decisions that depend on the containing block
 * width, e.g. how many tracks repeat(auto-fit, minmax(X, 1fr))
 * produces. Walks the style stack from the viewport width, subtracting
 * horizontally resolvable margins and padding of every box (including
 * the current element) and applying resolvable max-width caps.
 *
 * Approximation: percentage lengths cannot be resolved at parse time
 * and are ignored; font-relative lengths are resolved against each
 * element's own font size.
 */
int StyleEngine::estimateAvailWidth ()
{
   /* margin/padding are plain pixel ints (dw::core::style::Box), already
    * resolved when the style was computed. */
   int w = layout->getWidthViewport ();
   for (int i = 1; i < stack->size (); i++) {
      Style *s = stack->getRef (i)->style;
      if (!s)
         continue;
      w -= s->margin.left + s->margin.right;
      w -= s->padding.left + s->padding.right;
      /* an absolute width caps the content width (content-box) */
      if (s->width != LENGTH_AUTO && isAbsLength (s->width)) {
         int ww = absLengthVal (s->width);
         if (w > ww)
            w = ww;
      }
      /* max-width caps the content width (content-box) */
      if (s->maxWidth != LENGTH_AUTO && isAbsLength (s->maxWidth)) {
         int mw = absLengthVal (s->maxWidth);
         if (w > mw)
            w = mw;
      }
      if (w < 0)
         w = 0;
      _MSG_VERBOSE ("StyleEngine::estimateAvailWidth: level %d w=%d "
                    "(margin %d/%d padding %d/%d)\n", i, w,
                    s->margin.left, s->margin.right,
                    s->padding.left, s->padding.right);
   }
   _MSG ("StyleEngine::estimateAvailWidth: %d (viewport %d)\n",
         w, layout->getWidthViewport ());
   return w;
}

/**
 * \brief Recompute all style information from scratch
 * This is used to take into account CSS styles for the HTML-element.
 * The CSS data is only completely available after parsing the HEAD-section
 * and thereby after the HTML-element has been opened.
 * Note that restyle() does not change any styles in the widget tree.
 */
void StyleEngine::restyle (BrowserWindow *bw) {
   for (int i = 1; i < stack->size (); i++) {
      Node *n = stack->getRef (i);
      if (n->style) {
         n->style->unref ();
         n->style = NULL;
      }
      if (n->wordStyle) {
         n->wordStyle->unref ();
         n->wordStyle = NULL;
      }
      if (n->backgroundStyle) {
         n->backgroundStyle->unref ();
         n->backgroundStyle = NULL;
      }

      style0 (i, bw);
   }
}

void StyleEngine::parse (DilloHtml *html, DilloUrl *url, const char *buf,
                         int buflen, CssOrigin origin, int sheetOrder) {
   if (importDepth > 10) { // avoid looping with recursive @import directives
      MSG_WARN("Maximum depth of CSS @import reached--ignoring stylesheet.\n");
      return;
   }

   importDepth++;
   CssParser::parse (html, url, cssContext, buf, buflen, origin, sheetOrder);
   importDepth--;

   /* Recompute the cached stack styles after new author CSS arrives.
    * Element styles on the stack are computed eagerly (startElement()
    * computes the parent's style) and cached per node; CSS parsed later
    * must invalidate them, otherwise elements parsed afterwards inherit
    * stale values. The classic case: a body element inside HEAD (e.g.
    * CNET's <noscript><img> tracking pixel) closes the head early, so
    * the implicit <body> open runs restyle() before any stylesheet was
    * parsed, and the stylesheet <link>s that follow are then parsed in
    * BODY context with no restyle afterwards. The cached :root (html
    * element) style then lacks the custom properties, so every var()
    * reference on the page fails to resolve -- CNET's header kept a
    * white background although its geometry was styled. restyle() only
    * recomputes the stack nodes; widgets already created keep their
    * styles (a repush re-creates them). */
   if (origin == CSS_ORIGIN_AUTHOR && importDepth == 0 && html &&
       html->bw && stack->size () > 1) {
      _MSG ("StyleEngine::parse: restyling %d stack nodes after author CSS\n",
            stack->size () - 1);
      restyle (html->bw);
   }
}

/**
 * \brief Create the user agent style.
 *
 * The user agent style defines how dillo renders HTML in the absence of
 * author or user styles.
 */
void StyleEngine::init () {
   const char *cssBuf =
      "body  {margin: 5px; color: black; background-color: white}"
      "big {font-size: 1.17em}"
      "blockquote, dd {margin-left: 40px; margin-right: 40px}"
      "center {text-align: center}"
      "dt {font-weight: bolder}"
      ":link {color: blue; text-decoration: underline; cursor: pointer}"
      ":visited {color: #800080; text-decoration: underline; cursor: pointer}"
      "h1, h2, h3, h4, h5, h6, b, strong {font-weight: bolder}"
      "address, article, aside, center, div, figure, figcaption, footer,"
      " h1, h2, h3, h4, h5, h6, header, main, nav, ol, p, pre, section, ul"
      " {display: block}"
      "i, em, cite, address, var {font-style: italic}"
      "frameset, ul, ol, dir {margin-left: 40px}"
      /* WORKAROUND: It should be margin: 1em 0
       * but as we don't collapse these margins yet, it
       * look better like this.
       */
      "p {margin: 0.5em 0}"
      "figure {margin: 1em 40px}"
      "h1 {font-size: 2em; margin-top: .67em; margin-bottom: 0}"
      "h2 {font-size: 1.5em; margin-top: .75em; margin-bottom: 0}"
      "h3 {font-size: 1.17em; margin-top: .83em; margin-bottom: 0}"
      "h4 {margin-top: 1.12em; margin-bottom: 0}"
      "h5 {font-size: 0.83em; margin-top: 1.5em; margin-bottom: 0}"
      "h6 {font-size: 0.75em; margin-top: 1.67em; margin-bottom: 0}"
      "hr {width: 100%; border: 1px inset}"
      "li {margin-top: 0.1em; display: list-item}"
      "pre {white-space: pre}"
      "ol {list-style-type: decimal}"
      "ul {list-style-type: disc}"
      "ul ul {list-style-type: circle}"
      "ul ul ul {list-style-type: square}"
      "ul ul ul ul {list-style-type: disc}"
      "ins, u {text-decoration: underline}"
      "small, sub, sup {font-size: 0.83em}"
      "sub {vertical-align: sub}"
      "sup {vertical-align: super}"
      "s, strike, del {text-decoration: line-through}"
      /* HTML5 spec notes that mark styling "is just a suggestion and can be
       * changed based on implementation feedback"
       */
      "mark {background: yellow; color: black;}"
      "table {border-spacing: 2px}"
      "td, th {padding: 2px}"
      "thead, tbody, tfoot {vertical-align: middle}"
      "th {font-weight: bolder; text-align: center}"
      "code, tt, pre, samp, kbd {font-family: monospace}"
      /* WORKAROUND: Reset font properties in tables as some
       * pages rely on it (e.g. gmail).
       * http://developer.mozilla.org/en-US/Fixing_Table_Inheritance_in_Quirks_Mode
       * has a detailed description of the issue.
       */
      "table, caption {font-size: medium; font-weight: normal}"
      /* Dark mode color scheme */
      "@media (prefers-color-scheme: dark) {"
      "  body {color: white; background-color: black}"
      "  a:link {color: #88f;}"
      "  a:visited {color: #f88;}"
      "  table, caption {background-color: #222; color: white}"
      "  td, th {border-color: #444; color: white}"
      "  input, textarea, select {background-color: #333; color: white; border-color: #555}"
      "  pre, code {background-color: #222; color: #8ff}"
      "  blockquote, dd {border-color: #444}"
      "  hr {border-color: #444}"
      "  button {background-color: #444; color: white; border: 1px solid #555}"
      "  select option {background-color: #333; color: white}"
      "  ::selection {background-color: #555; color: white}"
      "}"
      "::selection {background-color: #00f; color: white}";

   CssContext context;
   CssParser::parse (NULL, NULL, &context, cssBuf, strlen (cssBuf),
                    CSS_ORIGIN_USER_AGENT);

   CssParser::parse (NULL, NULL, &context, cssBuf, strlen (cssBuf),
                     CSS_ORIGIN_USER_AGENT);
}

void StyleEngine::buildUserStyle () {
   Dstr *style;
   char *filename = dStrconcat(dGethomedir(), "/.dillo/style.css", NULL);

   if ((style = a_Misc_file2dstr(filename))) {
      CssParser::parse (NULL,NULL,cssContext,style->str, style->len,CSS_ORIGIN_USER);
      dStr_free (style, 1);
   }
   dFree (filename);
}
