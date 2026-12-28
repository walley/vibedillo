/*
 * File: css.hh
 *
 * Copyright (C) 2008-2014 Johannes Hofmann <Johannes.Hofmann@gmx.de>
 * Copyright (C) 2024 Rodrigo Arias Mallo <rodarima@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

#ifndef __CSS_HH__
#define __CSS_HH__

#include "dw/core.hh"
#include "doctree.hh"
#include "html.hh"

/* Origin and weight. Used only internally.*/
typedef enum {
   CSS_PRIMARY_USER_AGENT,
   CSS_PRIMARY_USER,
   CSS_PRIMARY_AUTHOR,
   CSS_PRIMARY_AUTHOR_IMPORTANT,
   CSS_PRIMARY_USER_IMPORTANT,
   CSS_PRIMARY_LAST
} CssPrimaryOrder;

typedef enum {
   CSS_ORIGIN_USER_AGENT,
   CSS_ORIGIN_USER,
   CSS_ORIGIN_AUTHOR
} CssOrigin;

typedef enum {
   CSS_TYPE_INTEGER,            /**< This type is only used internally, for x-*
                                   properties. */
   CSS_TYPE_ENUM,               /**< Value is i, if represented by
                                   enum_symbols[i]. */
   CSS_TYPE_MULTI_ENUM,         /**< For all enum_symbols[i], 1 << i are
                                   combined. */
   CSS_TYPE_LENGTH_PERCENTAGE,  /**< <length> or <percentage>. Represented by
                                   CssLength. */
   CSS_TYPE_LENGTH,             /**< <length>, represented as CssLength.
                                   Note: In some cases, CSS_TYPE_LENGTH is used
                                   instead of CSS_TYPE_LENGTH_PERCENTAGE,
                                   only because Dw cannot handle percentages
                                   in this particular case (e.g.
                                   'margin-*-width'). */
   CSS_TYPE_SIGNED_LENGTH,      /**< As CSS_TYPE_LENGTH but may be negative. */
   CSS_TYPE_LENGTH_PERCENTAGE_NUMBER,  /* <length> or <percentage>, or <number> */
   CSS_TYPE_AUTO,               /**< Represented as CssLength of type
                                   CSS_LENGTH_TYPE_AUTO */
   CSS_TYPE_COLOR,              /**< Represented as integer. */
   CSS_TYPE_FONT_WEIGHT,        /**< this very special and only used by
                                   'font-weight' */
   CSS_TYPE_STRING,             /**< <string> */
   CSS_TYPE_SYMBOL,             /**< Symbols, which are directly copied (as
                                   opposed to CSS_TYPE_ENUM and
                                   CSS_TYPE_MULTI_ENUM). Used for
                                   'font-family'. */
   CSS_TYPE_URI,                /**< <uri> */
   CSS_TYPE_BACKGROUND_POSITION,
    CSS_TYPE_BACKGROUND_SIZE,
   CSS_TYPE_GRID_VALUE,         /**< Raw value up to ';' or '}' (used for
                                   grid track lists / placements, which contain
                                   brackets and parentheses), as string. */
   CSS_TYPE_VAR,                /**< Unresolved var() reference, stored as
                                   string. Resolved at apply time. */
   CSS_TYPE_INHERIT,            /**< The 'inherit' keyword. apply() skips
                                   the property so the parent's inherited
                                   value is kept. */
   CSS_TYPE_NUMBER,             /**< Plain <number> (e.g. opacity), stored
                                   as float in CssPropertyValue.floatVal. */
   CSS_TYPE_UNUSED              /**< Not yet used. Will itself get unused some
                                   day. */
} CssValueType;

/**
 * CSS lengths are represented by the CssLength struct, which can hold
 * different types of values.
 */

typedef enum {
   CSS_LENGTH_TYPE_NONE,
   CSS_LENGTH_TYPE_PX,
   CSS_LENGTH_TYPE_MM,         /**< "cm", "in", "pt" and "pc" are converted into
                                  millimeters. */
   CSS_LENGTH_TYPE_EM,
   CSS_LENGTH_TYPE_EX,
   CSS_LENGTH_TYPE_CH,
   CSS_LENGTH_TYPE_REM,
   CSS_LENGTH_TYPE_VW,
   CSS_LENGTH_TYPE_VH,
   CSS_LENGTH_TYPE_VMIN,
   CSS_LENGTH_TYPE_VMAX,
   CSS_LENGTH_TYPE_PERCENTAGE,
   CSS_LENGTH_TYPE_RELATIVE,   /**< This does not exist in CSS but
                                  is used in HTML */
   CSS_LENGTH_TYPE_AUTO        /**< This can be used as a simple value. */
} CssLengthType;

/* Aligned to 64 bits */
typedef struct {
   CssLengthType type;
   union {
      int i;
      float f;
   };
} CssLength;

inline CssLength CSS_CREATE_LENGTH (float v, CssLengthType t) {
   CssLength l;
   l.type = t;
   switch (t) {
   case CSS_LENGTH_TYPE_PX:
      l.i = lout::misc::roundInt(v);
      break;
   case CSS_LENGTH_TYPE_NONE:
   case CSS_LENGTH_TYPE_MM:
   case CSS_LENGTH_TYPE_EM:
   case CSS_LENGTH_TYPE_EX:
   case CSS_LENGTH_TYPE_CH:
   case CSS_LENGTH_TYPE_REM:
   case CSS_LENGTH_TYPE_VW:
   case CSS_LENGTH_TYPE_VH:
   case CSS_LENGTH_TYPE_VMIN:
   case CSS_LENGTH_TYPE_VMAX:
   case CSS_LENGTH_TYPE_PERCENTAGE:
   case CSS_LENGTH_TYPE_RELATIVE:
      l.f = v;
      break;
   case CSS_LENGTH_TYPE_AUTO:
      l.i = 0;
      break;
   default:
      assert(false);
      break;
   }

   return l;
}

inline CssLengthType CSS_LENGTH_TYPE (CssLength l) {
   return l.type;
}

inline float CSS_LENGTH_VALUE (CssLength l) {
   switch (CSS_LENGTH_TYPE(l)) {
   case CSS_LENGTH_TYPE_PX:
      return (float) l.i;
   case CSS_LENGTH_TYPE_NONE:
   case CSS_LENGTH_TYPE_MM:
   case CSS_LENGTH_TYPE_EM:
   case CSS_LENGTH_TYPE_EX:
   case CSS_LENGTH_TYPE_CH:
   case CSS_LENGTH_TYPE_REM:
   case CSS_LENGTH_TYPE_VW:
   case CSS_LENGTH_TYPE_VH:
   case CSS_LENGTH_TYPE_VMIN:
   case CSS_LENGTH_TYPE_VMAX:
   case CSS_LENGTH_TYPE_PERCENTAGE:
   case CSS_LENGTH_TYPE_RELATIVE:
      return l.f;
   case CSS_LENGTH_TYPE_AUTO:
      return 0.0;
   default:
      assert(false);
      return 0.0;
   }
}

typedef enum {
   CSS_PROPERTY_END = -1, // used as terminator in CssShorthandInfo
   CSS_PROPERTY_ALIGN_CONTENT,
   CSS_PROPERTY_ALIGN_ITEMS,
   CSS_PROPERTY_ALIGN_SELF,
   CSS_PROPERTY_ASPECT_RATIO, /* parsed and stored raw; no layout effect yet */
   CSS_PROPERTY_BACKGROUND_ATTACHMENT,
   CSS_PROPERTY_BACKGROUND_CLIP,
   CSS_PROPERTY_BACKGROUND_COLOR,
   CSS_PROPERTY_BACKGROUND_IMAGE,
   CSS_PROPERTY_BACKGROUND_POSITION,
   CSS_PROPERTY_BACKGROUND_REPEAT,
    CSS_PROPERTY_BACKGROUND_SIZE,
   CSS_PROPERTY_BORDER_BOTTOM_COLOR,
   CSS_PROPERTY_BORDER_BOTTOM_STYLE,
   CSS_PROPERTY_BORDER_BOTTOM_WIDTH,
   CSS_PROPERTY_BORDER_COLLAPSE,
   CSS_PROPERTY_BORDER_LEFT_COLOR,
   CSS_PROPERTY_BORDER_LEFT_STYLE,
   CSS_PROPERTY_BORDER_LEFT_WIDTH,
   CSS_PROPERTY_BORDER_RADIUS,
   CSS_PROPERTY_BORDER_RIGHT_COLOR,
   CSS_PROPERTY_BORDER_RIGHT_STYLE,
   CSS_PROPERTY_BORDER_RIGHT_WIDTH,
   CSS_PROPERTY_BORDER_SPACING,
   CSS_PROPERTY_BORDER_TOP_COLOR,
   CSS_PROPERTY_BORDER_TOP_STYLE,
   CSS_PROPERTY_BORDER_TOP_WIDTH,
   CSS_PROPERTY_BLOCK_SIZE, /* logical: maps to height (LTR) */
   CSS_PROPERTY_BOTTOM,
   CSS_PROPERTY_BOX_SIZING,
   CSS_PROPERTY_CAPTION_SIDE,
   CSS_PROPERTY_CLEAR,
   CSS_PROPERTY_CLIP,
   CSS_PROPERTY_CLIP_PATH, /* parsed and stored raw; no clipping effect yet */
   CSS_PROPERTY_COLOR,
   CSS_PROPERTY_COLUMN_GAP,
   CSS_PROPERTY_CONTENT,
   CSS_PROPERTY_COUNTER_INCREMENT,
   CSS_PROPERTY_COUNTER_RESET,
   CSS_PROPERTY_CURSOR,
   CSS_PROPERTY_DIRECTION,
   CSS_PROPERTY_DISPLAY,
   CSS_PROPERTY_EMPTY_CELLS,
   CSS_PROPERTY_FLEX,
   CSS_PROPERTY_FLEX_BASIS,
   CSS_PROPERTY_FLEX_DIRECTION,
   CSS_PROPERTY_FLEX_GROW,
   CSS_PROPERTY_FLEX_SHRINK,
   CSS_PROPERTY_FLEX_WRAP,
   CSS_PROPERTY_FLOAT,
   CSS_PROPERTY_FONT_FAMILY,
   CSS_PROPERTY_FONT_SIZE,
   CSS_PROPERTY_FONT_SIZE_ADJUST,
   CSS_PROPERTY_FONT_STRETCH,
   CSS_PROPERTY_FONT_STYLE,
   CSS_PROPERTY_FONT_VARIANT,
   CSS_PROPERTY_FONT_WEIGHT,
   CSS_PROPERTY_GAP,
   CSS_PROPERTY_GRID_AREA,
   CSS_PROPERTY_GRID_COLUMN,
   CSS_PROPERTY_GRID_COLUMN_GAP,
   CSS_PROPERTY_GRID_ROW,
   CSS_PROPERTY_GRID_ROW_GAP,
   CSS_PROPERTY_GRID_TEMPLATE_AREAS,
   CSS_PROPERTY_GRID_TEMPLATE_COLUMNS,
   CSS_PROPERTY_GRID_TEMPLATE_ROWS,
   CSS_PROPERTY_HEIGHT,
   /* Logical properties (CSS Logical Properties L1); mapped to
    * physical properties in StyleEngine::apply() assuming LTR. */
   CSS_PROPERTY_INLINE_SIZE, /* logical: maps to width */
   CSS_PROPERTY_INSET, /* logical shorthand: top/right/bottom/left */
   CSS_PROPERTY_INSET_BLOCK, /* top + bottom */
   CSS_PROPERTY_INSET_BLOCK_END, /* bottom (LTR) */
   CSS_PROPERTY_INSET_BLOCK_START, /* top (LTR) */
   CSS_PROPERTY_INSET_INLINE, /* left + right */
   CSS_PROPERTY_INSET_INLINE_END, /* right (LTR) */
   CSS_PROPERTY_INSET_INLINE_START, /* left (LTR) */
   CSS_PROPERTY_JUSTIFY_CONTENT,
   CSS_PROPERTY_LEFT,
   CSS_PROPERTY_LETTER_SPACING,
   CSS_PROPERTY_LINE_HEIGHT,
   CSS_PROPERTY_LIST_STYLE_IMAGE,
   CSS_PROPERTY_LIST_STYLE_POSITION,
   CSS_PROPERTY_LIST_STYLE_TYPE,
   CSS_PROPERTY_MARGIN_BLOCK, /* top + bottom */
   CSS_PROPERTY_MARGIN_BLOCK_END, /* bottom (LTR) */
   CSS_PROPERTY_MARGIN_BLOCK_START, /* top (LTR) */
   CSS_PROPERTY_MARGIN_BOTTOM,
   CSS_PROPERTY_MARGIN_INLINE, /* left + right */
   CSS_PROPERTY_MARGIN_INLINE_END, /* right (LTR) */
   CSS_PROPERTY_MARGIN_INLINE_START, /* left (LTR) */
   CSS_PROPERTY_MARGIN_LEFT,
   CSS_PROPERTY_MARGIN_RIGHT,
   CSS_PROPERTY_MARGIN_TOP,
   CSS_PROPERTY_MARKER_OFFSET,
   CSS_PROPERTY_MARKS,
   CSS_PROPERTY_MAX_BLOCK_SIZE, /* logical: maps to max-height */
   CSS_PROPERTY_MAX_HEIGHT,
   CSS_PROPERTY_MAX_INLINE_SIZE, /* logical: maps to max-width */
   CSS_PROPERTY_MAX_WIDTH,
   CSS_PROPERTY_MIN_BLOCK_SIZE, /* logical: maps to min-height */
   CSS_PROPERTY_MIN_HEIGHT,
   CSS_PROPERTY_MIN_INLINE_SIZE, /* logical: maps to min-width */
   CSS_PROPERTY_MIN_WIDTH,
   CSS_PROPERTY_ORDER,
   CSS_PROPERTY_OUTLINE_COLOR,
   CSS_PROPERTY_OUTLINE_STYLE,
   CSS_PROPERTY_OUTLINE_WIDTH,
   CSS_PROPERTY_OVERFLOW,
   CSS_PROPERTY_PADDING_BLOCK, /* top + bottom */
   CSS_PROPERTY_PADDING_BLOCK_END, /* bottom (LTR) */
   CSS_PROPERTY_PADDING_BLOCK_START, /* top (LTR) */
   CSS_PROPERTY_PADDING_BOTTOM,
   CSS_PROPERTY_PADDING_INLINE, /* left + right */
   CSS_PROPERTY_PADDING_INLINE_END, /* right (LTR) */
   CSS_PROPERTY_PADDING_INLINE_START, /* left (LTR) */
   CSS_PROPERTY_PADDING_LEFT,
   CSS_PROPERTY_PADDING_RIGHT,
   CSS_PROPERTY_PADDING_TOP,
   CSS_PROPERTY_POSITION,
   CSS_PROPERTY_QUOTES,
   CSS_PROPERTY_RIGHT,
   CSS_PROPERTY_ROW_GAP,
   CSS_PROPERTY_TEXT_ALIGN,
   CSS_PROPERTY_TEXT_DECORATION,
   CSS_PROPERTY_TEXT_INDENT,
   CSS_PROPERTY_TEXT_SHADOW,
   CSS_PROPERTY_TEXT_TRANSFORM,
   CSS_PROPERTY_TOP,
   CSS_PROPERTY_TRANSFORM,
   CSS_PROPERTY_UNICODE_BIDI,
   CSS_PROPERTY_VERTICAL_ALIGN,
   CSS_PROPERTY_VISIBILITY,
   CSS_PROPERTY_WHITE_SPACE,
   CSS_PROPERTY_WIDTH,
   CSS_PROPERTY_WORD_SPACING,
   CSS_PROPERTY_Z_INDEX,
   CSS_PROPERTY_OPACITY,
   CSS_PROPERTY_X_LINK,
   CSS_PROPERTY_X_COLSPAN,
   CSS_PROPERTY_X_ROWSPAN,
   PROPERTY_X_LINK,
   PROPERTY_X_LANG,
   PROPERTY_X_IMG,
   PROPERTY_X_TOOLTIP,
   CSS_PROPERTY_CUSTOM,  /**< CSS custom property (--*); name stored in
                              the string value, value follows after a
                              separator. */
   CSS_PROPERTY_LAST
} CssPropertyName;

typedef struct {
   CssLength posX;
   CssLength posY;
} CssBackgroundPosition;

typedef enum {
   CSS_BACKGROUND_SIZE_AUTO,
   CSS_BACKGROUND_SIZE_COVER,
   CSS_BACKGROUND_SIZE_CONTAIN
} CssBackgroundSizeKeyword;

/* Indices must match Css_background_clip_enum_vals[] in cssparser.cc. */
typedef enum {
   CSS_BACKGROUND_CLIP_BORDER_BOX,
   CSS_BACKGROUND_CLIP_PADDING_BOX,
   CSS_BACKGROUND_CLIP_CONTENT_BOX,
   CSS_BACKGROUND_CLIP_TEXT
} CssBackgroundClip;

/* Indices must match Css_visibility_enum_vals[] in cssparser.cc.
 * Parsed since vibedillo 3.3.4, but not yet applied to the style attrs
 * (no rendering effect); see CSS_PROPERTY_VISIBILITY in
 * StyleEngine::apply(). */
typedef enum {
   CSS_VISIBILITY_VISIBLE,
   CSS_VISIBILITY_HIDDEN,
   CSS_VISIBILITY_COLLAPSE
} CssVisibility;

typedef struct {
   CssLength sizeX;
   CssLength sizeY;
   CssBackgroundSizeKeyword keyword;
} CssBackgroundSize;

typedef union {
   int32_t intVal;
   float floatVal;
   CssLength lenVal;
   char *strVal;
   CssBackgroundPosition *posVal;
   CssBackgroundSize *sizeVal;
} CssPropertyValue;

/* Property info: symbol name, accepted value types, enum symbols.
 * (Defined in css.hh so that both the parser and the style engine can
 * use it.) */
typedef struct {
   const char *symbol;
   const CssValueType type[3];
   const char *const *enum_symbols;
} CssPropertyInfo;

typedef enum {
   CSS_BORDER_WIDTH_THIN,
   CSS_BORDER_WIDTH_MEDIUM,
   CSS_BORDER_WIDTH_THICK
} CssBorderWidthExtensions;

typedef enum {
   CSS_FONT_WEIGHT_BOLD,
   CSS_FONT_WEIGHT_BOLDER,
   CSS_FONT_WEIGHT_LIGHT,
   CSS_FONT_WEIGHT_LIGHTER,
   CSS_FONT_WEIGHT_NORMAL
} CssFontWeightExtensions;

typedef enum {
   CSS_FONT_SIZE_LARGE,
   CSS_FONT_SIZE_LARGER,
   CSS_FONT_SIZE_MEDIUM,
   CSS_FONT_SIZE_SMALL,
   CSS_FONT_SIZE_SMALLER,
   CSS_FONT_SIZE_XX_LARGE,
   CSS_FONT_SIZE_XX_SMALL,
   CSS_FONT_SIZE_X_LARGE,
   CSS_FONT_SIZE_X_SMALL
} CssFontSizeExtensions;

typedef enum {
   CSS_LETTER_SPACING_NORMAL
} CssLetterSpacingExtensions;

typedef enum {
   CSS_WORD_SPACING_NORMAL
} CssWordSpacingExtensions;


/**
 * \brief This class holds a CSS property and value pair.
 */
class CssProperty {
   public:

      short name;
      short type;
      CssPropertyValue value;

      inline void free () {
         switch (type) {
            case CSS_TYPE_STRING:
            case CSS_TYPE_SYMBOL:
            case CSS_TYPE_URI:
            case CSS_TYPE_GRID_VALUE:
            case CSS_TYPE_VAR:
               dFree (value.strVal);
               break;
            case CSS_TYPE_BACKGROUND_POSITION:
               dFree (value.posVal);
               break;
            case CSS_TYPE_BACKGROUND_SIZE:
               dFree (value.sizeVal);
               break;
            default:
               break;
         }
      }
      void print ();
};

/**
 * \brief A list of CssProperty objects.
 */
class CssPropertyList : public lout::misc::SimpleVector <CssProperty> {
   int refCount;
   bool ownerOfStrings;
   bool safe;

   public:
      inline CssPropertyList(bool ownerOfStrings = false) :
                  lout::misc::SimpleVector <CssProperty> (1) {
         refCount = 0;
         safe = true;
         this->ownerOfStrings = ownerOfStrings;
      };
      CssPropertyList(const CssPropertyList &p, bool deep = false);
      ~CssPropertyList ();

      void set (CssPropertyName name, CssValueType type,
                CssPropertyValue value);
      void apply (CssPropertyList *props);
      bool isSafe () { return safe; };
      void print ();
      inline void ref () { refCount++; }
      inline void unref () { if (--refCount == 0) delete this; }
};

class CssSimpleSelector {
   private:
      int element;
      char *pseudo, *id;
      lout::misc::SimpleVector <char *> klass;

      // Attribute selectors ([attr], [attr=v], [attr~=v], [attr|=v],
      // [attr^=v], [attr$=v], [attr*=v]). A simple selector may carry
      // SEVERAL attribute selectors (e.g. [data-a=b][data-c=d], used
      // heavily by github.com theme files); ALL of them must match.
      // (Previously only the last one was kept, which made e.g.
      // [data-color-mode=dark][data-dark-theme=dark] match any element
      // with data-dark-theme=dark regardless of data-color-mode.)
      lout::misc::SimpleVector <char *> attrNames;
      lout::misc::SimpleVector <int> attrOps;
      lout::misc::SimpleVector <char *> attrValues;

      // :is()/:where()/:not() arguments: lists of alternative simple
      // selectors. Combinators inside the parentheses are not
      // supported (the whole rule is dropped then). Within one
      // :is()/:where() pseudo-class the alternatives are ORed; separate
      // :is()/:where() pseudo-classes on the same compound selector are
      // ANDed (each must have a matching alternative), so the start
      // index of every pseudo-class occurrence is recorded in
      // pseudoListAnyGroups. :not() matches when NONE of its
      // alternatives does (a flat list is correct for :not(), since
      // ":not(A):not(B)" also means neither A nor B may match).
      // pseudoListSpec is the maximum specificity of the :is()/
      // :not() arguments (:where() contributes zero).
      lout::misc::SimpleVector <CssSimpleSelector *> pseudoListAny;
      lout::misc::SimpleVector <int> pseudoListAnyGroups;
      lout::misc::SimpleVector <CssSimpleSelector *> pseudoListNot;
      int pseudoListSpec;

   public:
      enum {
         ELEMENT_NONE = -1,
         ELEMENT_ANY = -2
      };

      typedef enum {
         SELECT_NONE,
         SELECT_CLASS,
         SELECT_PSEUDO_CLASS,
         SELECT_ID,
         SELECT_ATTRIBUTE
      } SelectType;

      // Operators for attribute selectors.
      typedef enum {
         ATTR_OP_NONE = 0, // [attr] -- presence only
         ATTR_OP_EQ,       // [attr=v]
         ATTR_OP_INCLUDES, // [attr~=v] -- whitespace-separated word
         ATTR_OP_DASH,     // [attr|=v] -- v or v-...
         ATTR_OP_PREFIX,   // [attr^=v]
         ATTR_OP_SUFFIX,   // [attr$=v]
         ATTR_OP_SUBSTRING // [attr*=v]
      } AttrOp;

      CssSimpleSelector ();
      ~CssSimpleSelector ();
      inline void setElement (int e) { element = e; };
      void setSelect (SelectType t, const char *v);
      void setAttribute (const char *name, int op, const char *value);
      void addPseudoListSelector (CssSimpleSelector *s, bool negate);
      void beginPseudoListGroup ();
      void addPseudoListSpecificity (int spec);
      inline lout::misc::SimpleVector <char *> *getClass () { return &klass; };
      inline const char *getPseudoClass () { return pseudo; };
      inline const char *getId () { return id; };
      inline int getElement () { return element; };
      bool match (const DoctreeNode *node);
      int specificity ();
      void print ();
};

class MatchCache : public lout::misc::SimpleVector <int> {
   public:
      MatchCache() : lout::misc::SimpleVector <int> (0) {};
};

/**
 * \brief CSS selector class.
 *
 * \todo Implement missing selector options.
 */
class CssSelector {
   public:
      typedef enum {
         COMB_NONE,
         COMB_DESCENDANT,
         COMB_CHILD,
         COMB_ADJACENT_SIBLING
      } Combinator;

   private:
      struct CombinatorAndSelector {
         Combinator combinator;
         CssSimpleSelector *selector;
      };

      int refCount, matchCacheOffset;
      lout::misc::SimpleVector <struct CombinatorAndSelector> selectorList;

      bool match (Doctree *dt, const DoctreeNode *node, int i, Combinator comb,
                  MatchCache *matchCache);

   public:
      CssSelector ();
      ~CssSelector ();
      void addSimpleSelector (Combinator c);
      inline CssSimpleSelector *top () {
         return selectorList.getRef (selectorList.size () - 1)->selector;
      }
      inline int size () { return selectorList.size (); };
      inline bool match (Doctree *dt, const DoctreeNode *node,
                         MatchCache *matchCache) {
         return match (dt, node, selectorList.size () - 1, COMB_NONE,
                       matchCache);
      }
      inline void setMatchCacheOffset (int mo) {
         if (matchCacheOffset == -1)
            matchCacheOffset = mo;
      }
      inline int getRequiredMatchCache () {
         return matchCacheOffset + size ();
      }
      int specificity ();
      bool checksPseudoClass ();
      bool checksHistoryPseudoClass ();
      bool checksHoverPseudoClass ();
      void print ();
      inline void ref () { refCount++; }
      inline void unref () { if (--refCount == 0) delete this; }
};

/**
 * \brief A CssSelector CssPropertyList pair.
 *
 *  The CssPropertyList is applied if the CssSelector matches.
 */
class CssRule {
   private:
      CssPropertyList *props;
      int spec, pos;

   public:
      CssSelector *selector;

      CssRule (CssSelector *selector, CssPropertyList *props, int pos);
      ~CssRule ();

      void apply (CssPropertyList *props, Doctree *docTree,
                  const DoctreeNode *node, MatchCache *matchCache) const;
      inline bool isSafe () {
         return !selector->checksHistoryPseudoClass () || props->isSafe ();
      };
      inline int specificity () { return spec; };
      inline int position () { return pos; };
      void print ();
};

/**
 * \brief A list of CssRules.
 *
 * In apply () all matching rules are applied.
 */
class CssStyleSheet {
   private:
      class RuleList : public lout::misc::SimpleVector <CssRule*>,
                       public lout::object::Object {
         public:
            RuleList () : lout::misc::SimpleVector <CssRule*> (1) {};
            ~RuleList () {
               for (int i = 0; i < size (); i++)
                  delete get (i);
            };

            void insert (CssRule *rule);
            inline bool equals (lout::object::Object *other) {
               return this == other;
            };
            inline int hashValue () { return (intptr_t) this; };
      };

      class RuleMap : public lout::container::typed::HashTable
                             <lout::object::ConstString, RuleList > {
         public:
            RuleMap () : lout::container::typed::HashTable
               <lout::object::ConstString, RuleList > (true, true, 256) {};
      };

      static const int ntags = HTML_NTAGS;

      RuleList elementTable[ntags], anyTable;
      RuleMap idTable, classTable;
      int requiredMatchCache;

   public:
      CssStyleSheet () { requiredMatchCache = 0; }
      void addRule (CssRule *rule);
      void apply (CssPropertyList *props, Doctree *docTree,
                  const DoctreeNode *node, MatchCache *matchCache,
                  const char *pseudoElement = NULL) const;
      int getRequiredMatchCache () { return requiredMatchCache; }
};

/**
 * \brief A set of CssStyleSheets.
 */
class CssContext {
   private:
      static CssStyleSheet userAgentSheet;
      CssStyleSheet sheet[CSS_PRIMARY_USER_IMPORTANT + 1];
      MatchCache matchCache;
      int pos;
      bool hasHoverRules; /**< whether any rule with a :hover pseudo class exists */

   public:
      CssContext ();

      inline bool getHasHoverRules () { return hasHoverRules; }

      /* The match cache holds NEGATIVE results of descendant-selector
       * matching ("this ancestor chain did not match"). Those results
       * depend on the dynamic pseudo-class state (:hover), so they must
       * not leak between normal-style and hover-variant computation:
       * saveMatchCache()/resetMatchCache()/restoreMatchCache() bracket
       * hover-variant computation with a fresh cache. */
      void saveMatchCache (MatchCache *dest);
      void resetMatchCache ();
      void restoreMatchCache (const MatchCache *saved);

      void addRule (CssSelector *sel, CssPropertyList *props,
                    CssPrimaryOrder order, int pos);
      void apply (CssPropertyList *props,
         Doctree *docTree, DoctreeNode *node,
         CssPropertyList *tagStyle, CssPropertyList *tagStyleImportant,
         CssPropertyList *nonCssHints);
      /** Apply only the rules that match the given pseudo-element (e.g.
       * "first-line"), in cascade order. Unlike apply(), this only uses
       * declarations of the pseudo-element itself, not the ones of the
       * originating element. */
      void applyPseudoElement (CssPropertyList *props,
         Doctree *docTree, DoctreeNode *node, const char *pseudoElement);
};

#endif
