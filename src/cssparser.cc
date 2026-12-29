/*
 * File: cssparser.cc
 *
 * Copyright 2004 Sebastian Geerken <sgeerken@dillo.org>
 * Copyright 2008-2009 Johannes Hofmann <Johannes.Hofmann@gmx.de>
 * Copyright 2024 Rodrigo Arias Mallo <rodarima@gmail.com>
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 */

/*
 * This file is heavily based on the CSS parser of dillo-0.8.0-css-3 -
 * a dillo1 based CSS prototype written by Sebastian Geerken.
 */

#include <stdlib.h>
#include <stdio.h>

#include "msg.h"
#include "colors.h"
#include "settings.hh"
#include "html_common.hh"
#include "css.hh"
#include "cssparser.hh"
#include "dlib/dlib.h" /* dIsspace */

using namespace dw::core::style;

//#define MSG_CSS(A, ...) _MSG(A, __VA_ARGS__)
#define MSG_CSS(A, ...) do {} while(0)
#define DEBUG_TOKEN_LEVEL   0
#define DEBUG_PARSE_LEVEL   0
#define DEBUG_CREATE_LEVEL  0

#define DEBUG_LEVEL 10

/* The last four ones are never parsed (X_TOOLTIP, X_IMG, CUSTOM, and the
 * terminator). */
#define CSS_NUM_INTERNAL_PROPERTIES 4
#define CSS_NUM_PARSED_PROPERTIES \
   (CSS_PROPERTY_LAST - CSS_NUM_INTERNAL_PROPERTIES)


static const char *const Css_background_attachment_enum_vals[] = {
   "scroll", "fixed", NULL
};

/* Order must match CssBackgroundClip in css.hh. */
static const char *const Css_background_clip_enum_vals[] = {
   "border-box", "padding-box", "content-box", "text", NULL
};

static const char *const Css_background_repeat_enum_vals[] = {
   "repeat", "repeat-x", "repeat-y", "no-repeat", NULL
};

static const char *const Css_border_collapse_enum_vals[] = {
   "separate", "collapse", NULL
};

static const char *const Css_border_color_enum_vals[] = {
   "transparent", NULL
};

static const char *const Css_border_style_enum_vals[] = {
   "none", "hidden", "dotted", "dashed", "solid", "double", "groove",
   "ridge", "inset", "outset", NULL
};

static const char *const Css_border_width_enum_vals[] = {
   "thin", "medium", "thick", NULL
};

static const char *const Css_clear_enum_vals[] = {
   "left", "right", "both", "none", NULL
};

static const char *const Css_cursor_enum_vals[] = {
   "crosshair", "default", "pointer", "move", "e-resize", "ne-resize",
   "nw-resize", "n-resize", "se-resize", "sw-resize", "s-resize",
   "w-resize", "text", "wait", "help", NULL
};

static const char *const Css_display_enum_vals[] = {
   "block", "inline", "inline-block", "list-item", "none", "table",
   "table-row-group", "table-header-group", "table-footer-group", "table-row",
   "table-cell", "flex", "contents", "inline-flex", "grid", "inline-grid",
   "inline-table", "run-in", "table-caption", "table-column",
   "table-column-group", NULL
};

static const char *const Css_float_enum_vals[] = {
   "none", "left", "right", NULL
};

static const char *const Css_font_size_enum_vals[] = {
   "large", "larger", "medium", "small", "smaller", "xx-large", "xx-small",
   "x-large", "x-small", NULL
};

static const char *const Css_font_style_enum_vals[] = {
   "normal", "italic", "oblique", NULL
};

static const char *const Css_font_variant_enum_vals[] = {
   "normal", "small-caps", NULL
};

static const char *const Css_font_weight_enum_vals[] = {
   "bold", "bolder", "light", "lighter", "normal", NULL
};

static const char *const Css_letter_spacing_enum_vals[] = {
   "normal", NULL
};

static const char *const Css_list_style_position_enum_vals[] = {
   "inside", "outside", NULL
};

static const char *const Css_line_height_enum_vals[] = {
   "normal", NULL
};

static const char *const Css_list_style_type_enum_vals[] = {
   "disc", "circle", "square", "decimal", "decimal-leading-zero",
   "lower-roman", "upper-roman", "lower-greek", "lower-alpha",
   "lower-latin", "upper-alpha", "upper-latin", "hebrew", "armenian",
   "georgian", "cjk-ideographic", "hiragana", "katakana", "hiragana-iroha",
   "katakana-iroha", "none", NULL
};

static const char *const Css_box_sizing_enum_vals[] = {
   "content-box", "border-box", NULL
};

static const char *const Css_overflow_enum_vals[] = {
   "visible", "hidden", "scroll", "auto", NULL
};

static const char *const Css_position_enum_vals[] = {
   "static", "relative", "absolute", "fixed", NULL
};

static const char *const Css_text_align_enum_vals[] = {
   "left", "right", "center", "justify", "string", NULL
};

static const char *const Css_text_decoration_enum_vals[] = {
   "underline", "overline", "line-through", "blink", NULL
};

static const char *const Css_text_transform_enum_vals[] = {
   "none", "capitalize", "uppercase", "lowercase", NULL
};

static const char *const Css_vertical_align_vals[] = {
   "top", "bottom", "middle", "baseline", "sub", "super", "text-top",
   "text-bottom", NULL
};

static const char *const Css_visibility_enum_vals[] = {
   "visible", "hidden", "collapse", NULL
};

static const char *const Css_white_space_vals[] = {
   "normal", "pre", "nowrap", "pre-wrap", "pre-line", NULL
};

static const char *const Css_word_spacing_enum_vals[] = {
   "normal", NULL
};

/* Flexbox enum value lists. The order defines the parser enum indices;
 * StyleEngine::apply() maps them onto the dw flex enums (see there). */
static const char *const Css_align_content_enum_vals[] = {
   "flex-start", "flex-end", "center", "space-between", "space-around",
   "space-evenly", "stretch", "normal", NULL
};

static const char *const Css_align_items_enum_vals[] = {
   "normal", "flex-start", "flex-end", "center", "baseline", "stretch", NULL
};

static const char *const Css_align_self_enum_vals[] = {
   "auto", "normal", "flex-start", "flex-end", "center", "baseline",
   "stretch", NULL
};

static const char *const Css_justify_content_enum_vals[] = {
   "flex-start", "flex-end", "center", "space-between", "space-around",
   "space-evenly", "normal", NULL
};

/* order matches dw FlexDirection */
static const char *const Css_flex_direction_enum_vals[] = {
   "row", "row-reverse", "column", "column-reverse", NULL
};

/* order matches dw FlexWrap */
static const char *const Css_flex_wrap_enum_vals[] = {
   "nowrap", "wrap", "wrap-reverse", NULL
};

static const char *const Css_gap_enum_vals[] = {
   "normal", NULL
};

extern const CssPropertyInfo Css_property_info[CSS_PROPERTY_LAST] = {
   {"align-content", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_align_content_enum_vals},
   {"align-items", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_align_items_enum_vals},
   {"align-self", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_align_self_enum_vals},
   {"aspect-ratio", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"background-attachment", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_background_attachment_enum_vals},
   {"background-clip", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_background_clip_enum_vals},
   {"background-color", {CSS_TYPE_ENUM, CSS_TYPE_COLOR, CSS_TYPE_UNUSED},
    Css_border_color_enum_vals},
   {"background-image", {CSS_TYPE_URI, CSS_TYPE_UNUSED}, NULL},
   {"background-position", {CSS_TYPE_BACKGROUND_POSITION, CSS_TYPE_UNUSED},
    NULL},
   {"background-repeat", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_background_repeat_enum_vals},
   {"background-size", {CSS_TYPE_BACKGROUND_SIZE, CSS_TYPE_UNUSED}, NULL},
   {"border-bottom-color", {CSS_TYPE_ENUM, CSS_TYPE_COLOR, CSS_TYPE_UNUSED},
    Css_border_color_enum_vals},
   {"border-bottom-style", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_border_style_enum_vals},
   {"border-bottom-width", {CSS_TYPE_ENUM, CSS_TYPE_LENGTH, CSS_TYPE_UNUSED},
    Css_border_width_enum_vals},
   {"border-collapse", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_border_collapse_enum_vals},
   {"border-left-color", {CSS_TYPE_ENUM, CSS_TYPE_COLOR, CSS_TYPE_UNUSED},
    Css_border_color_enum_vals},
   {"border-left-style", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_border_style_enum_vals},
   {"border-left-width", {CSS_TYPE_ENUM, CSS_TYPE_LENGTH, CSS_TYPE_UNUSED},
    Css_border_width_enum_vals},
   {"border-radius", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_UNUSED}, NULL},
   {"border-right-color", {CSS_TYPE_ENUM, CSS_TYPE_COLOR, CSS_TYPE_UNUSED},
    Css_border_color_enum_vals},
   {"border-right-style", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_border_style_enum_vals},
   {"border-rigth-width", {CSS_TYPE_ENUM, CSS_TYPE_LENGTH, CSS_TYPE_UNUSED},
    Css_border_width_enum_vals},
   {"border-spacing", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"border-top-color", {CSS_TYPE_ENUM, CSS_TYPE_COLOR, CSS_TYPE_UNUSED},
    Css_border_color_enum_vals},
   {"border-top-style", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_border_style_enum_vals},
   {"border-top-width", {CSS_TYPE_ENUM, CSS_TYPE_LENGTH, CSS_TYPE_UNUSED},
    Css_border_width_enum_vals},
   {"block-size", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"bottom", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"box-sizing", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_box_sizing_enum_vals},
   {"caption-side", {CSS_TYPE_UNUSED}, NULL},
   {"clear", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_clear_enum_vals},
   {"clip", {CSS_TYPE_UNUSED}, NULL},
   {"clip-path", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"color", {CSS_TYPE_COLOR, CSS_TYPE_UNUSED}, NULL},
   {"column-gap", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_gap_enum_vals},
   {"content", {CSS_TYPE_STRING, CSS_TYPE_UNUSED}, NULL},
   {"counter-increment", {CSS_TYPE_UNUSED}, NULL},
   {"counter-reset", {CSS_TYPE_UNUSED}, NULL},
   {"cursor", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_cursor_enum_vals},
   {"direction", {CSS_TYPE_UNUSED}, NULL},
   {"display", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_display_enum_vals},
   {"empty-cells", {CSS_TYPE_UNUSED}, NULL},
   {"flex", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"flex-basis", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"flex-direction", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_flex_direction_enum_vals},
   {"flex-grow", {CSS_TYPE_LENGTH_PERCENTAGE_NUMBER, CSS_TYPE_UNUSED}, NULL},
   {"flex-shrink", {CSS_TYPE_LENGTH_PERCENTAGE_NUMBER, CSS_TYPE_UNUSED}, NULL},
   {"flex-wrap", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_flex_wrap_enum_vals},
   {"float", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_float_enum_vals},
   {"font-family", {CSS_TYPE_SYMBOL, CSS_TYPE_UNUSED}, NULL},
   {"font-size", {CSS_TYPE_ENUM, CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_UNUSED},
    Css_font_size_enum_vals},
   {"font-size-adjust", {CSS_TYPE_UNUSED}, NULL},
   {"font-stretch", {CSS_TYPE_UNUSED}, NULL},
   {"font-style", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_font_style_enum_vals},
   {"font-variant", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_font_variant_enum_vals},
   {"font-weight", {CSS_TYPE_ENUM, CSS_TYPE_FONT_WEIGHT, CSS_TYPE_UNUSED},
    Css_font_weight_enum_vals},
   {"gap", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_gap_enum_vals},
   {"grid-area", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"grid-column", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"grid-column-gap",
    {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"grid-row", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"grid-row-gap",
    {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"grid-template-areas", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"grid-template-columns", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"grid-template-rows", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"height", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   /* Logical properties (mapped to physical ones in StyleEngine::apply(),
    * assuming LTR writing mode). */
   {"inline-size", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"inset", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"inset-block", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"inset-block-end", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"inset-block-start", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"inset-inline", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"inset-inline-end", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"inset-inline-start", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"justify-content", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_justify_content_enum_vals},
   {"left", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"letter-spacing", {CSS_TYPE_ENUM, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED},
    Css_letter_spacing_enum_vals},
   {"line-height",
    {CSS_TYPE_ENUM, CSS_TYPE_LENGTH_PERCENTAGE_NUMBER, CSS_TYPE_UNUSED},
    Css_line_height_enum_vals},
   {"list-style-image", {CSS_TYPE_UNUSED}, NULL},
   {"list-style-position", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_list_style_position_enum_vals},
   {"list-style-type", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_list_style_type_enum_vals},
   {"margin-block",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-block-end",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-block-start",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-bottom",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-inline",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-inline-end",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-inline-start",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-left",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-right",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"margin-top",
    {CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"marker-offset", {CSS_TYPE_UNUSED}, NULL},
   {"marks", {CSS_TYPE_UNUSED}, NULL},
   {"max-block-size", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED},
    NULL},
   {"max-height", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED},
    NULL},
   {"max-inline-size", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED},
    NULL},
   {"max-width", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED},
    NULL},
   {"min-block-size", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED},
    NULL},
   {"min-height", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED},
    NULL},
   {"min-inline-size", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED},
    NULL},
   {"min-width", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED},
    NULL},
   {"order", {CSS_TYPE_INTEGER, CSS_TYPE_UNUSED}, NULL},
   {"outline-color", {CSS_TYPE_UNUSED}, NULL},
   {"outline-style", {CSS_TYPE_UNUSED}, NULL},
   {"outline-width", {CSS_TYPE_UNUSED}, NULL},
   {"overflow", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_overflow_enum_vals},
   {"padding-block", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-block-end", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-block-start", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-bottom", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-inline", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-inline-end", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-inline-start", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-left", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-right", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"padding-top", {CSS_TYPE_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"position", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_position_enum_vals},
   {"quotes", {CSS_TYPE_UNUSED}, NULL},
   {"right", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"row-gap", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_gap_enum_vals},
   {"text-align", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_text_align_enum_vals},
   {"text-decoration", {CSS_TYPE_MULTI_ENUM, CSS_TYPE_UNUSED},
    Css_text_decoration_enum_vals},
   {"text-indent", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_UNUSED}, NULL},
   {"text-shadow", {CSS_TYPE_UNUSED}, NULL},
   {"text-transform", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED},
    Css_text_transform_enum_vals},
   {"top", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED}, NULL},
   {"transform", {CSS_TYPE_GRID_VALUE, CSS_TYPE_UNUSED}, NULL},
   {"unicode-bidi", {CSS_TYPE_UNUSED}, NULL},
   {"vertical-align",{CSS_TYPE_ENUM, CSS_TYPE_UNUSED},Css_vertical_align_vals},
   {"visibility", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_visibility_enum_vals},
   {"white-space", {CSS_TYPE_ENUM, CSS_TYPE_UNUSED}, Css_white_space_vals},
   {"width", {CSS_TYPE_LENGTH_PERCENTAGE, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"word-spacing", {CSS_TYPE_ENUM, CSS_TYPE_SIGNED_LENGTH, CSS_TYPE_UNUSED},
    Css_word_spacing_enum_vals},
   {"z-index", {CSS_TYPE_INTEGER, CSS_TYPE_AUTO, CSS_TYPE_UNUSED}, NULL},
   {"opacity", {CSS_TYPE_NUMBER, CSS_TYPE_UNUSED}, NULL},

   /* These are extensions, for internal used, and never parsed. */
   {"x-link", {CSS_TYPE_INTEGER, CSS_TYPE_UNUSED}, NULL},
   {"x-colspan", {CSS_TYPE_INTEGER, CSS_TYPE_UNUSED}, NULL},
   {"x-rowspan", {CSS_TYPE_INTEGER, CSS_TYPE_UNUSED}, NULL},
   {"last", {CSS_TYPE_UNUSED}, NULL},
};

typedef struct {
   const char *symbol;
   enum {
      CSS_SHORTHAND_MULTIPLE,   /**< [ p1 || p2 || ...], the property pi is
                                 * determined  by the type */
      CSS_SHORTHAND_DIRECTIONS, /**< <t>{1,4} */
      CSS_SHORTHAND_BORDER,     /**< special, used for 'border' */
      CSS_SHORTHAND_FONT        /**< special, used for 'font' */
   } type;
   const CssPropertyName *properties; /* CSS_SHORTHAND_MULTIPLE:
                                       *   must be terminated by
                                       *   CSS_PROPERTY_END
                                       * CSS_SHORTHAND_DIRECTIONS:
                                       *   must have length 4
                                       * CSS_SHORTHAND_BORDERS:
                                       *   must have length 12
                                       * CSS_SHORTHAND_FONT:
                                       *   unused */
} CssShorthandInfo;

const CssPropertyName Css_background_properties[] = {
   CSS_PROPERTY_BACKGROUND_COLOR,
   CSS_PROPERTY_BACKGROUND_IMAGE,
   CSS_PROPERTY_BACKGROUND_REPEAT,
   CSS_PROPERTY_BACKGROUND_ATTACHMENT,
   CSS_PROPERTY_BACKGROUND_POSITION,
   CSS_PROPERTY_END
};

const CssPropertyName Css_border_bottom_properties[] = {
   CSS_PROPERTY_BORDER_BOTTOM_WIDTH,
   CSS_PROPERTY_BORDER_BOTTOM_STYLE,
   CSS_PROPERTY_BORDER_BOTTOM_COLOR,
   CSS_PROPERTY_END
};

const CssPropertyName Css_border_color_properties[4] = {
   CSS_PROPERTY_BORDER_TOP_COLOR,
   CSS_PROPERTY_BORDER_BOTTOM_COLOR,
   CSS_PROPERTY_BORDER_LEFT_COLOR,
   CSS_PROPERTY_BORDER_RIGHT_COLOR
};

const CssPropertyName Css_border_left_properties[] = {
   CSS_PROPERTY_BORDER_LEFT_WIDTH,
   CSS_PROPERTY_BORDER_LEFT_STYLE,
   CSS_PROPERTY_BORDER_LEFT_COLOR,
   CSS_PROPERTY_END
};

const CssPropertyName Css_border_right_properties[] = {
   CSS_PROPERTY_BORDER_RIGHT_WIDTH,
   CSS_PROPERTY_BORDER_RIGHT_STYLE,
   CSS_PROPERTY_BORDER_RIGHT_COLOR,
   CSS_PROPERTY_END
};

const CssPropertyName Css_border_style_properties[] = {
   CSS_PROPERTY_BORDER_TOP_STYLE,
   CSS_PROPERTY_BORDER_BOTTOM_STYLE,
   CSS_PROPERTY_BORDER_LEFT_STYLE,
   CSS_PROPERTY_BORDER_RIGHT_STYLE
};

const CssPropertyName Css_border_top_properties[] = {
   CSS_PROPERTY_BORDER_TOP_WIDTH,
   CSS_PROPERTY_BORDER_TOP_STYLE,
   CSS_PROPERTY_BORDER_TOP_COLOR,
   CSS_PROPERTY_END
};

const CssPropertyName Css_border_width_properties[] = {
   CSS_PROPERTY_BORDER_TOP_WIDTH,
   CSS_PROPERTY_BORDER_BOTTOM_WIDTH,
   CSS_PROPERTY_BORDER_LEFT_WIDTH,
   CSS_PROPERTY_BORDER_RIGHT_WIDTH
};

const CssPropertyName Css_list_style_properties[] = {
   CSS_PROPERTY_LIST_STYLE_TYPE,
   CSS_PROPERTY_LIST_STYLE_POSITION,
   CSS_PROPERTY_LIST_STYLE_IMAGE,
   CSS_PROPERTY_END
};

const CssPropertyName Css_margin_properties[] = {
   CSS_PROPERTY_MARGIN_TOP,
   CSS_PROPERTY_MARGIN_BOTTOM,
   CSS_PROPERTY_MARGIN_LEFT,
   CSS_PROPERTY_MARGIN_RIGHT
};

const CssPropertyName Css_outline_properties[] = {
   CSS_PROPERTY_OUTLINE_COLOR,
   CSS_PROPERTY_OUTLINE_STYLE,
   CSS_PROPERTY_OUTLINE_WIDTH,
   CSS_PROPERTY_END
};

const CssPropertyName Css_padding_properties[] = {
   CSS_PROPERTY_PADDING_TOP,
   CSS_PROPERTY_PADDING_BOTTOM,
   CSS_PROPERTY_PADDING_LEFT,
   CSS_PROPERTY_PADDING_RIGHT
};

const CssPropertyName Css_border_properties[] = {
   CSS_PROPERTY_BORDER_TOP_WIDTH,
   CSS_PROPERTY_BORDER_TOP_STYLE,
   CSS_PROPERTY_BORDER_TOP_COLOR,
   CSS_PROPERTY_BORDER_BOTTOM_WIDTH,
   CSS_PROPERTY_BORDER_BOTTOM_STYLE,
   CSS_PROPERTY_BORDER_BOTTOM_COLOR,
   CSS_PROPERTY_BORDER_LEFT_WIDTH,
   CSS_PROPERTY_BORDER_LEFT_STYLE,
   CSS_PROPERTY_BORDER_LEFT_COLOR,
   CSS_PROPERTY_BORDER_RIGHT_WIDTH,
   CSS_PROPERTY_BORDER_RIGHT_STYLE,
   CSS_PROPERTY_BORDER_RIGHT_COLOR
};

/* "grid-gap": <row-gap> <column-gap>; one value sets both (this matches
 * the CSS_SHORTHAND_DIRECTIONS mapping with dir_set {0,0,1,1}). */
const CssPropertyName Css_grid_gap_properties[] = {
   CSS_PROPERTY_GRID_ROW_GAP,
   CSS_PROPERTY_GRID_ROW_GAP,
   CSS_PROPERTY_GRID_COLUMN_GAP,
   CSS_PROPERTY_GRID_COLUMN_GAP
};

const CssPropertyName Css_font_properties[] = {
   CSS_PROPERTY_FONT_SIZE,
   CSS_PROPERTY_FONT_STYLE,
   CSS_PROPERTY_FONT_VARIANT,
   CSS_PROPERTY_FONT_WEIGHT,
   CSS_PROPERTY_FONT_FAMILY,
   CSS_PROPERTY_END
};

/* Guard against infinite recursion when a shorthand value without var()
 * is re-parsed through parseDeclarationBlock() (see parseDeclaration):
 * while set, the shorthand branch skips the raw-value capture and uses
 * the classic value parsers. */
static bool shorthandRawCapture = false;

static const CssShorthandInfo Css_shorthand_info[] = {
   {"background", CssShorthandInfo::CSS_SHORTHAND_MULTIPLE,
    Css_background_properties},
   {"border", CssShorthandInfo::CSS_SHORTHAND_BORDER,
    Css_border_properties},
   {"border-bottom", CssShorthandInfo::CSS_SHORTHAND_MULTIPLE,
    Css_border_bottom_properties},
   {"border-color", CssShorthandInfo::CSS_SHORTHAND_DIRECTIONS,
    Css_border_color_properties},
   {"border-left", CssShorthandInfo::CSS_SHORTHAND_MULTIPLE,
    Css_border_left_properties},
   {"border-right", CssShorthandInfo::CSS_SHORTHAND_MULTIPLE,
    Css_border_right_properties},
   {"border-style", CssShorthandInfo::CSS_SHORTHAND_DIRECTIONS,
    Css_border_style_properties},
   {"border-top", CssShorthandInfo::CSS_SHORTHAND_MULTIPLE,
    Css_border_top_properties},
   {"border-width", CssShorthandInfo::CSS_SHORTHAND_DIRECTIONS,
    Css_border_width_properties},
   {"font", CssShorthandInfo::CSS_SHORTHAND_FONT,
    Css_font_properties},
   {"grid-gap", CssShorthandInfo::CSS_SHORTHAND_DIRECTIONS,
    Css_grid_gap_properties},
   {"list-style", CssShorthandInfo::CSS_SHORTHAND_MULTIPLE,
    Css_list_style_properties},
   {"margin", CssShorthandInfo::CSS_SHORTHAND_DIRECTIONS,
    Css_margin_properties},
   {"outline", CssShorthandInfo::CSS_SHORTHAND_MULTIPLE,
    Css_outline_properties},
   {"padding", CssShorthandInfo::CSS_SHORTHAND_DIRECTIONS,
    Css_padding_properties},
};

#define CSS_SHORTHAND_NUM \
   (sizeof(Css_shorthand_info) / sizeof(Css_shorthand_info[0]))

/* ----------------------------------------------------------------------
 *    Parsing
 * ---------------------------------------------------------------------- */

CssParser::CssParser(CssContext *context, CssOrigin origin,
                     const DilloUrl *baseUrl,
                     const char *buf, int buflen, int sheetBase)
{
   this->context = context;
   this->origin = origin;
   this->html = NULL;
   this->buf = buf;
   this->buflen = buflen;
   this->bufptr = 0;
   this->spaceSeparated = false;
   this->withinBlock = false;
   this->baseUrl = baseUrl;
   this->sheetBase = sheetBase;
   this->ruleIndex = 0;

   nextToken ();
}

/**
 * Gets the next character from the buffer, or EOF.
 */
int CssParser::getChar()
{
   int c;

   if (bufptr >= buflen)
      c = EOF;
   else
      c = buf[bufptr];

   /* The buffer pointer is increased in any case, so that ungetChar works
    * correctly at the end of the buffer. */
   bufptr++;
   return c;
}

/**
 * Undoes the last getChar().
 */
void CssParser::ungetChar()
{
   bufptr--;
}

/**
 * Skip string str if it is found in the input buffer.
 * If string is found leave bufptr pointing to last matched char.
 * If not wind back. The first char is passed as parameter c
 * to avoid unnecessary getChar() / ungetChar() calls.
 */
inline bool CssParser::skipString(int c, const char *str)
{
   for (int n = 0; str[n]; n++) {
      if (n > 0)
         c = getChar();

      if (str[n] != c) {
         while (n--)
            ungetChar();
         return false;
      }
   }

   return true;
}

void CssParser::nextToken()
{
   int c, c1, d, j;
   char hexbuf[5];
   int i = 0;

   ttype = CSS_TK_CHAR; /* init */
   spaceSeparated = false;

   while (true) {
      c = getChar();
      if (dIsspace(c)) {                    // ignore whitespace
         spaceSeparated = true;
      } else if (skipString(c, "/*")) {    // ignore comments
         do {
            c = getChar();
         } while (c != EOF && ! skipString(c, "*/"));
      } else if (skipString(c, "<!--")) {  // ignore XML comment markers
      } else if (skipString(c, "-->")) {
      } else {
         break;
      }
   }

   // handle negative numbers and CSS custom properties (--name)
   if (c == '-') {
      if (i < maxStrLen - 1)
         tval[i++] = c;
      c = getChar();
      /* CSS custom property: --name starts with two dashes followed by
       * a letter or underscore. Keep both dashes in the symbol. */
      if (c == '-' && i < maxStrLen - 1) {
         tval[i++] = c;
         c = getChar();
         if (dIsalpha(c) || c == '_') {
            /* It's a custom property name like --bg */
            ttype = CSS_TK_SYMBOL;
            tval[i] = 0;
            /* Read the rest of the identifier */
            while (dIsalnum(c) || c == '_' || c == '-') {
               if (i < maxStrLen - 1)
                  tval[i++] = c;
               c = getChar();
            }
            ungetChar();
            tval[i] = 0;
            return;
         }
         /* Not a custom property, unget the second dash */
         ungetChar();
         i--;
         c = '-';
      }
      /* Standalone '-' operator (e.g. the subtraction in
       * calc(100% - 20px)): emit it as a CHAR token instead of
       * dropping it. Only when the following char cannot continue a
       * number or identifier - '-5', '-.5' and '-name' keep their
       * existing handling below. This makes token-reassembled values
       * (grid track lists, var() fallbacks, custom properties) keep
       * their operators. */
      if (c != EOF && c != '-' && !dIsalnum(c) && c != '_' && c != '.') {
         ungetChar();
         tval[i] = 0;
         ttype = CSS_TK_CHAR;
         DEBUG_MSG(DEBUG_TOKEN_LEVEL, "token char '%c'\n", '-');
         return;
      }
   }

   if (dIsdigit(c)) {
      ttype = CSS_TK_DECINT;
      do {
         if (i < maxStrLen - 1) {
            tval[i++] = c;
         }
         /* else silently truncated */
         c = getChar();
      } while (dIsdigit(c));
      if (c != '.')
         ungetChar();

      /* ...but keep going to see whether it's really a float */
   }

   if (c == '.') {
      c = getChar();
      if (dIsdigit(c)) {
         ttype = CSS_TK_FLOAT;
         if (i < maxStrLen - 1)
            tval[i++] = '.';
         do {
            if (i < maxStrLen - 1)
               tval[i++] = c;
            /* else silently truncated */
            c = getChar();
         } while (dIsdigit(c));

         ungetChar();
         tval[i] = 0;
         DEBUG_MSG(DEBUG_TOKEN_LEVEL, "token number %s\n", tval);
         return;
      } else {
         ungetChar();
         if (ttype == CSS_TK_DECINT) {
            ungetChar();
         } else {
            c = '.';
         }
      }
   }

   if (ttype == CSS_TK_DECINT) {
      tval[i] = 0;
      DEBUG_MSG(DEBUG_TOKEN_LEVEL, "token number %s\n", tval);
      return;
   }

   if (i) {
      ungetChar(); /* ungetChar '-' */
      i--;
      c = getChar();
   }

   if (dIsalpha(c) || c == '_' || c == '-') {
      ttype = CSS_TK_SYMBOL;

      tval[0] = c;
      i = 1;
      c = getChar();
      while (dIsalnum(c) || c == '_' || c == '-' || c == '\\') {
         if (c == '\\') {
            /* Escape sequence within an identifier (e.g. "second\ two"
             * in [class=second\ two]): a hex escape or a literal char. */
            int d = getChar();
            if (d == EOF) {
               break;
            } else if (dIsxdigit(d)) {
               char hexbuf[7];
               int j = 0;
               hexbuf[j++] = (char) d;
               d = getChar();
               while (j < 6 && dIsxdigit(d)) {
                  hexbuf[j++] = (char) d;
                  d = getChar();
               }
               hexbuf[j] = 0;
               /* One whitespace char after a hex escape is consumed. */
               if (!dIsspace(d))
                  ungetChar();
               c = (int) strtol (hexbuf, NULL, 16);
               if (c == 0)
                  c = 0xFFFD; /* replacement character */
            } else {
               c = d; /* take character literally (e.g. '\ ' -> ' ') */
            }
         }
         if (i < maxStrLen - 1) {
            tval[i] = c;
            i++;
         }                      /* else silently truncated */
         c = getChar();
      }
      tval[i] = 0;
      ungetChar();
      DEBUG_MSG(DEBUG_TOKEN_LEVEL, "token symbol '%s'\n", tval);
      return;
   }

   if (c == '"' || c == '\'') {
      c1 = c;
      ttype = CSS_TK_STRING;

      i = 0;
      c = getChar();

      while (c != EOF && c != c1) {
         if (c == '\\') {
            d = getChar();
            if (dIsxdigit(d)) {
               /* Read hex Unicode char. (Actually, strings are yet only 8
                * bit.) */
               hexbuf[0] = d;
               j = 1;
               d = getChar();
               while (j < 4 && dIsxdigit(d)) {
                  hexbuf[j] = d;
                  j++;
                  d = getChar();
               }
               hexbuf[j] = 0;
               ungetChar();
               c = strtol(hexbuf, NULL, 16);
            } else {
               /* Take character literally. */
               c = d;
            }
         }

         if (i < maxStrLen - 1) {
            tval[i] = c;
            i++;
         }                      /* else silently truncated */
         c = getChar();
      }
      tval[i] = 0;
      /* No ungetChar(). */
      DEBUG_MSG(DEBUG_TOKEN_LEVEL, "token string '%s'\n", tval);
      return;
   }

   /*
    * Within blocks, '#' starts a color, outside, it is used in selectors.
    */
   if (c == '#' && withinBlock) {
      ttype = CSS_TK_COLOR;

      tval[0] = c;
      i = 1;
      c = getChar();
      while (dIsxdigit(c)) {
         if (i < maxStrLen - 1) {
            tval[i] = c;
            i++;
         }                      /* else silently truncated */
         c = getChar();
      }
      tval[i] = 0;
      ungetChar();
      DEBUG_MSG(DEBUG_TOKEN_LEVEL, "token color '%s'\n", tval);
      return;
   }

   if (c == EOF) {
      DEBUG_MSG(DEBUG_TOKEN_LEVEL, "token %s\n", "EOF");
      ttype = CSS_TK_END;
      return;
   }

   ttype = CSS_TK_CHAR;
   tval[0] = c;
   tval[1] = 0;
   DEBUG_MSG(DEBUG_TOKEN_LEVEL, "token char '%c'\n", c);
}


bool CssParser::tokenMatchesProperty(CssPropertyName prop, CssValueType *type)
{
   int i, err = 1;
   CssValueType savedType = *type;

   for (int j = 0; Css_property_info[prop].type[j] != CSS_TYPE_UNUSED; j++) {
      *type = Css_property_info[prop].type[j];

      switch (Css_property_info[prop].type[j]) {

      case CSS_TYPE_ENUM:
         if (ttype == CSS_TK_SYMBOL) {
            for (i = 0; Css_property_info[prop].enum_symbols[i]; i++)
               if (dStrAsciiCasecmp(tval,
                     Css_property_info[prop].enum_symbols[i]) == 0)
                  return true;
         }
         break;

      case CSS_TYPE_MULTI_ENUM:
         if (ttype == CSS_TK_SYMBOL) {
            if (dStrAsciiCasecmp(tval, "none") == 0) {
               return true;
            } else {
               for (i = 0; Css_property_info[prop].enum_symbols[i]; i++) {
                  if (dStrAsciiCasecmp(tval,
                        Css_property_info[prop].enum_symbols[i]) == 0)
                     return true;
               }
            }
         }
         break;

      case CSS_TYPE_BACKGROUND_POSITION:
         if (ttype == CSS_TK_SYMBOL &&
             (dStrAsciiCasecmp(tval, "center") == 0 ||
              dStrAsciiCasecmp(tval, "left") == 0 ||
              dStrAsciiCasecmp(tval, "right") == 0 ||
              dStrAsciiCasecmp(tval, "top") == 0 ||
              dStrAsciiCasecmp(tval, "bottom") == 0))
            return true;
         if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT)
            return true;
         break;

      case CSS_TYPE_BACKGROUND_SIZE:
         if (ttype == CSS_TK_SYMBOL &&
             (dStrAsciiCasecmp(tval, "auto") == 0 ||
              dStrAsciiCasecmp(tval, "cover") == 0 ||
              dStrAsciiCasecmp(tval, "contain") == 0))
            return true;
         if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT)
            return true;
         break;

      case CSS_TYPE_GRID_VALUE:
         /* Accept any token; the value ends at ';' or '}'. */
         if (ttype == CSS_TK_END ||
             (ttype == CSS_TK_CHAR && (tval[0] == ';' || tval[0] == '}')))
            return false;
         return true;
      case CSS_TYPE_LENGTH_PERCENTAGE:
      case CSS_TYPE_LENGTH_PERCENTAGE_NUMBER:
      case CSS_TYPE_LENGTH:
         /* Negative values are valid for relative positioning offsets
          * (left/right/top/bottom). The style engine validates per-property. */
         // Fall Through
      case CSS_TYPE_SIGNED_LENGTH:
         if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT)
            return true;
         break;

      case CSS_TYPE_AUTO:
         /* "max-content" is accepted as "auto": for absolutely
          * positioned elements width:auto computes to shrink-to-fit,
          * which approximates max-content; for in-flow elements the
          * default width is auto anyway, so nothing changes there.
          * (Previously the declaration was dropped entirely.) */
         if (ttype == CSS_TK_SYMBOL &&
             (dStrAsciiCasecmp(tval, "auto") == 0 ||
              dStrAsciiCasecmp(tval, "max-content") == 0))
            return true;
         break;

      case CSS_TYPE_NUMBER:
         if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT)
            return true;
         break;

      case CSS_TYPE_COLOR:
         if ((ttype == CSS_TK_COLOR ||
              ttype == CSS_TK_SYMBOL) &&
            (dStrAsciiCasecmp(tval, "rgb") == 0 ||
             dStrAsciiCasecmp(tval, "rgba") == 0 ||
             dStrAsciiCasecmp(tval, "light-dark") == 0 ||
             a_Color_parse(tval, -1, &err) != -1))
            return true;
         break;

      case CSS_TYPE_STRING:
         if (ttype == CSS_TK_STRING)
            return true;
         break;

      case CSS_TYPE_SYMBOL:
         if (ttype == CSS_TK_SYMBOL ||
             ttype == CSS_TK_STRING)
            return true;
         break;

      case CSS_TYPE_FONT_WEIGHT:
         if (ttype == CSS_TK_DECINT) {
            i = strtol(tval, NULL, 10);
            if (i >= 100 && i <= 900)
               return true;
         }
         break;

      case CSS_TYPE_URI:
         if (ttype == CSS_TK_SYMBOL &&
             (dStrAsciiCasecmp(tval, "url") == 0 ||
              dStrAsciiCasecmp(tval, "none") == 0))
            return true;
         break;

      case CSS_TYPE_INTEGER:
         if (ttype == CSS_TK_DECINT)
            return true;
         break;

      case CSS_TYPE_UNUSED:
      default:
         assert(false);
         break;
      }
   }

   *type = savedType;
   return false;
}

bool CssParser::parseRgbColorComponent(int32_t *cc, int *percentage) {
   if (ttype != CSS_TK_DECINT) {
      MSG_CSS("expected integer not found in %s color\n", "rgb");
      return false;
   }

   *cc = strtol(tval, NULL, 10);

   nextToken();
   if (ttype == CSS_TK_CHAR && tval[0] == '%') {
      if (*percentage == 0) {
         MSG_CSS("'%s' unexpected in rgb color\n", "%");
         return false;
      }
      *percentage = 1;
      *cc = *cc * 255 / 100;
      nextToken();
   } else {
      if (*percentage == 1) {
         MSG_CSS("expected '%s' not found in rgb color\n", "%");
         return false;
      }
      *percentage = 0;
   }

   if (*cc > 255)
      *cc = 255;
   if (*cc < 0)
      *cc = 0;

   return true;
}

bool CssParser::parseRgbColor(int32_t *c) {
   int32_t cc;
   int percentage = -1;

   *c = 0;

   if (ttype != CSS_TK_CHAR || tval[0] != '(') {
      MSG_CSS("expected '%s' not found in rgb color\n", "(");
      return false;
   }
   nextToken();

   if (!parseRgbColorComponent(&cc, &percentage))
      return false;
   *c |= cc << 16;

   if (ttype != CSS_TK_CHAR || tval[0] != ',') {
      MSG_CSS("expected '%s' not found in rgb color\n", ",");
      return false;
   }
   nextToken();

   if (!parseRgbColorComponent(&cc, &percentage))
      return false;
   *c |= cc << 8;

   if (ttype != CSS_TK_CHAR || tval[0] != ',') {
      MSG_CSS("expected '%s' not found in rgb color\n", ",");
      return false;
   }
   nextToken();

   if (!parseRgbColorComponent(&cc, &percentage))
      return false;
   *c |= cc;

   if (ttype == CSS_TK_CHAR && tval[0] == ',') {
      nextToken();
      int alpha = 255;
      if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT) {
         double av = atof(tval);
         nextToken();
         if (ttype == CSS_TK_CHAR && tval[0] == '%') {
            alpha = (int)(av * 255.0 / 100.0 + 0.5);
            nextToken();
         } else {
            alpha = (int)(av * 255.0 + 0.5);
         }
      } else {
         MSG_CSS("expected alpha value in %s color\n", "rgba");
         return false;
      }
      if (alpha < 0) alpha = 0;
      if (alpha > 255) alpha = 255;
      if (alpha == 0)
         *c = (int32_t)0xff000000;
      else
         *c |= (255 - alpha) << 24;
   }

   if (ttype != CSS_TK_CHAR || tval[0] != ')') {
      MSG_CSS("expected '%s' not found in rgb color\n", ")");
      return false;
   }

   return true;
}

/**
 * Parse a single color argument (inside light-dark()): #hex, rgb() or a
 * named color. Leaves the current token at the one following the color.
 */
bool CssParser::parseColorArg(int32_t *c) {
   int err = 0;

   if (ttype == CSS_TK_COLOR) {
      *c = a_Color_parse(tval, -1, &err);
      nextToken();
      return !err;
   } else if (ttype == CSS_TK_SYMBOL) {
      if (dStrAsciiCasecmp(tval, "rgb") == 0 ||
          dStrAsciiCasecmp(tval, "rgba") == 0) {
         nextToken();
         return parseRgbColor(c);
      }
      *c = a_Color_parse(tval, -1, &err);
      nextToken();
      return !err;
   }
   return false;
}

/**
 * Compute the effective color scheme: 1 = light, 2 = dark.
 * Priority: explicit user config (prefs.color_scheme = dark/light) >
 * desktop portal (when "auto", cached at startup in prefs.detected_desktop_theme) >
 * Priority: user config (dark/light/auto resolved at startup) >
 * first scheme listed in the page's <meta name="color-scheme"> >
 * default (dark). Shared by prefers-color-scheme media queries and
 * the light-dark() function.
 */
int CssParser::effectiveColorScheme(DilloHtml *html) {
   int cs = 0;
   if (html && html->stack && html->stack->size() > 0)
      cs = html->stack->getRef(html->stack->size() - 1)->color_scheme;

   /* Use pre-resolved effective color scheme from settings */
   int effective = prefs.effective_color_scheme;
   if (effective == 1 || effective == 2)
      return effective;

   /* Fallback: meta tag preference */
   if (cs & 2)
      return 2;
   return 2;
}

bool CssParser::parseValue(CssPropertyName prop,
                           CssValueType type,
                           CssPropertyValue *val)
{
   CssLengthType lentype;
   bool found, ret = false;
   float fval;
   int i, ival, err = 1;
   Dstr *dstr;

   switch (type) {
   case CSS_TYPE_ENUM:
      if (ttype == CSS_TK_SYMBOL) {
         for (i = 0; Css_property_info[prop].enum_symbols[i]; i++)
            if (dStrAsciiCasecmp(tval,
                            Css_property_info[prop].enum_symbols[i]) == 0) {
               val->intVal = i;
               ret = true;
               break;
            }
         nextToken();
      }
      break;

   case CSS_TYPE_MULTI_ENUM:
      val->intVal = 0;
      ret = true;

      while (ttype == CSS_TK_SYMBOL) {
         if (dStrAsciiCasecmp(tval, "none") != 0) {
            for (i = 0, found = false;
                 !found && Css_property_info[prop].enum_symbols[i]; i++) {
               if (dStrAsciiCasecmp(tval,
                               Css_property_info[prop].enum_symbols[i]) == 0)
                  val->intVal |= (1 << i);
            }
         }
         nextToken();
      }
      break;

   case CSS_TYPE_LENGTH_PERCENTAGE:
   case CSS_TYPE_LENGTH_PERCENTAGE_NUMBER:
   case CSS_TYPE_LENGTH:
   case CSS_TYPE_SIGNED_LENGTH:
      if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT) {
         fval = atof(tval);
         lentype = CSS_LENGTH_TYPE_NONE;

         nextToken();
         if (!spaceSeparated && ttype == CSS_TK_SYMBOL) {
            ret = true;

            if (dStrAsciiCasecmp(tval, "px") == 0) {
               lentype = CSS_LENGTH_TYPE_PX;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "mm") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "cm") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               fval *= 10;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "in") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               fval *= 25.4;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "pt") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               fval *= (25.4 / 72);
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "pc") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               fval *= (25.4 / 6);
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "em") == 0) {
               lentype = CSS_LENGTH_TYPE_EM;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "ex") == 0) {
               lentype = CSS_LENGTH_TYPE_EX;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "ch") == 0) {
               lentype = CSS_LENGTH_TYPE_CH;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "rem") == 0) {
               lentype = CSS_LENGTH_TYPE_REM;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "vw") == 0) {
               lentype = CSS_LENGTH_TYPE_VW;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "vh") == 0) {
               lentype = CSS_LENGTH_TYPE_VH;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "vmin") == 0) {
               lentype = CSS_LENGTH_TYPE_VMIN;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "vmax") == 0) {
               lentype = CSS_LENGTH_TYPE_VMAX;
               nextToken();
            } else {
               ret = false;
            }
         } else if (!spaceSeparated &&
                    (type == CSS_TYPE_LENGTH_PERCENTAGE ||
                     type == CSS_TYPE_LENGTH_PERCENTAGE_NUMBER) &&
                    ttype == CSS_TK_CHAR &&
                    tval[0] == '%') {
            fval /= 100;
            lentype = CSS_LENGTH_TYPE_PERCENTAGE;
            ret = true;
            nextToken();
         }

         /* Allow numbers without unit only for 0 or
          * CSS_TYPE_LENGTH_PERCENTAGE_NUMBER
          */
         if (lentype == CSS_LENGTH_TYPE_NONE &&
            (type == CSS_TYPE_LENGTH_PERCENTAGE_NUMBER || fval == 0.0))
            ret = true;

         val->lenVal = CSS_CREATE_LENGTH(fval, lentype);
      }
      break;

   case CSS_TYPE_AUTO:
      assert (ttype == CSS_TK_SYMBOL &&
              (!dStrAsciiCasecmp(tval, "auto") ||
               !dStrAsciiCasecmp(tval, "max-content")));
      ret = true;
      val->intVal = CSS_LENGTH_TYPE_AUTO;
      nextToken();
      break;

   case CSS_TYPE_COLOR:
      if (ttype == CSS_TK_COLOR) {
         val->intVal = a_Color_parse(tval, -1, &err);
         if (err)
            MSG_CSS("color is not in \"%s\" format\n", "#RRGGBB");
         else
            ret = true;
         nextToken();
      } else if (ttype == CSS_TK_SYMBOL) {
         if (dStrAsciiCasecmp(tval, "rgb") == 0 ||
             dStrAsciiCasecmp(tval, "rgba") == 0) {
            nextToken();
            if (parseRgbColor(&val->intVal))
               ret = true;
            else
               MSG_CSS("Failed to parse %s color\n", "rgb(r,g,b)");
         } else if (dStrAsciiCasecmp(tval, "light-dark") == 0) {
            /* light-dark(<light>, <dark>): pick based on the effective
             * color scheme. Leaves the current token at ')', like
             * parseRgbColor(), so the shared nextToken() below moves
             * past it. */
            int32_t light_c, dark_c;
            nextToken();
            if (ttype == CSS_TK_CHAR && tval[0] == '(') {
               nextToken();
               if (parseColorArg(&light_c) &&
                   ttype == CSS_TK_CHAR && tval[0] == ',') {
                  nextToken();
                  if (parseColorArg(&dark_c) &&
                      ttype == CSS_TK_CHAR && tval[0] == ')') {
                     val->intVal = (effectiveColorScheme(html) == 2)
                                   ? dark_c : light_c;
                     ret = true;
                  }
               }
            }
            if (!ret)
               MSG_CSS("Failed to parse %s color\n", "light-dark(c1, c2)");
         } else {
            val->intVal = a_Color_parse(tval, -1, &err);
            if (err)
               MSG_CSS("color is not in \"%s\" format\n", "#RRGGBB");
            else
               ret = true;
         }
         nextToken();
      }
      break;

   case CSS_TYPE_STRING:
      if (ttype == CSS_TK_STRING) {
         val->strVal = dStrdup(tval);
         ret = true;
         nextToken();
      }
      break;

   case CSS_TYPE_SYMBOL:
      /* Read comma separated list of font family names */
      dstr = dStr_new("");
      while (ttype == CSS_TK_SYMBOL || ttype == CSS_TK_STRING ||
             (ttype == CSS_TK_CHAR && tval[0] == ',')) {
         if (spaceSeparated)
            dStr_append_c(dstr, ' ');
         dStr_append(dstr, tval);
         ret = true;
         nextToken();
      }

      if (ret) {
         val->strVal = dStrstrip(dstr->str);
         dStr_free(dstr, 0);
      } else {
         dStr_free(dstr, 1);
      }
      break;

   case CSS_TYPE_FONT_WEIGHT:
      ival = 0;
      if (ttype == CSS_TK_DECINT) {
         ival = strtol(tval, NULL, 10);
         if (ival < 100 || ival > 900)
            /* invalid */
            ival = 0;
      }

      if (ival != 0) {
         val->intVal = ival;
         ret = true;
         nextToken();
      }
      break;

   case CSS_TYPE_URI:
      if (ttype == CSS_TK_SYMBOL) {
         if (dStrAsciiCasecmp(tval, "url") == 0) {
            val->strVal = parseUrl();
            if (val->strVal)
               ret = true;
         } else if (dStrAsciiCasecmp(tval, "none") == 0) {
            val->strVal = NULL;
            ret = true;
         }
         nextToken();
      }
      break;

   case CSS_TYPE_BACKGROUND_POSITION:
      // 'background-position' consists of one or two values: vertical and
      // horizontal position; in most cases in this order. However, as long it
      // is unambiguous, the order can be switched: "10px left" and "left 10px"
      // are both possible and have the same effect. For this reason, all
      // possibilities are tested in parallel.

      bool h[2], v[2];
      CssLength pos[2];
      h[0] = v[0] = h[1] = v[1] = false;

      // First: collect values in pos[0] and pos[1], and determine whether
      // they can be used for a horizontal (h[i]) or vertical (v[i]) position
      // (or both). When neither h[i] or v[i] is set, pos[i] is undefined.
      for (i = 0; i < 2; i++) {
         CssValueType typeTmp;
         // tokenMatchesProperty will, for CSS_PROPERTY_BACKGROUND_POSITION,
         // work on both parts, since they are exchangeable.
         if (tokenMatchesProperty (CSS_PROPERTY_BACKGROUND_POSITION,
                                   &typeTmp)) {
            h[i] = ttype != CSS_TK_SYMBOL ||
               (dStrAsciiCasecmp(tval, "top") != 0 &&
                dStrAsciiCasecmp(tval, "bottom") != 0);
            v[i] = ttype != CSS_TK_SYMBOL ||
               (dStrAsciiCasecmp(tval, "left") != 0 &&
                dStrAsciiCasecmp(tval, "right") != 0);
         } else
            // No match.
            h[i] = v[i] = false;

         if (h[i] || v[i]) {
            // Calculate values.
            if (ttype == CSS_TK_SYMBOL) {
               if (dStrAsciiCasecmp(tval, "top") == 0 ||
                   dStrAsciiCasecmp(tval, "left") == 0) {
                  pos[i] = CSS_CREATE_LENGTH (0.0, CSS_LENGTH_TYPE_PERCENTAGE);
                  nextToken();
               } else if (dStrAsciiCasecmp(tval, "center") == 0) {
                  pos[i] = CSS_CREATE_LENGTH (0.5, CSS_LENGTH_TYPE_PERCENTAGE);
                  nextToken();
               } else if (dStrAsciiCasecmp(tval, "bottom") == 0 ||
                          dStrAsciiCasecmp(tval, "right") == 0) {
                  pos[i] = CSS_CREATE_LENGTH (1.0, CSS_LENGTH_TYPE_PERCENTAGE);
                  nextToken();
               } else
                  // tokenMatchesProperty should have returned "false" already.
                  lout::misc::assertNotReached ();
            } else {
               // We can assume <length> or <percentage> here ...
               CssPropertyValue valTmp;
               if (parseValue(prop, CSS_TYPE_LENGTH_PERCENTAGE, &valTmp)) {
                  pos[i] = valTmp.lenVal;
                  ret = true;
               } else if (parseValue(prop, CSS_TYPE_SIGNED_LENGTH, &valTmp)) {
                  pos[i] = valTmp.lenVal;
                  ret = true;
               } else
                  // ... but something may still fail.
                  h[i] = v[i] = false;
            }
         }

         // If the first value cannot be read, do not read the second.
         if (!h[i] && !v[i])
            break;
      }

      // Second: Create the final value. Order will be determined here.
      if (v[0] || h[0]) {
         // If second value is not set, it is set to "center", i. e. 50%, (see
         // CSS specification), which is suitable for both dimensions.
         if (!h[1] && !v[1]) {
            pos[1] = CSS_CREATE_LENGTH (0.5, CSS_LENGTH_TYPE_PERCENTAGE);
            h[1] = v[1] = true;
         }

         // Only valid, when a combination h/v or v/h is possible.
         if ((h[0] && v[1]) || (v[0] && h[1])) {
            ret = true;
            val->posVal = dNew(CssBackgroundPosition, 1);

            // Prefer combination h/v:
            if (h[0] && v[1]) {
                val->posVal->posX = pos[0];
                val->posVal->posY = pos[1];
            } else {
               // This should be v/h:
                val->posVal->posX = pos[1];
                val->posVal->posY = pos[0];
            }
         }
      }
      break;

   case CSS_TYPE_BACKGROUND_SIZE:
      {
         CssValueType typeTmp;
         CssBackgroundSize *bs = dNew(CssBackgroundSize, 1);
         bs->keyword = CSS_BACKGROUND_SIZE_AUTO;
         bs->sizeX = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);
         bs->sizeY = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);

         if (ttype == CSS_TK_SYMBOL) {
            if (dStrAsciiCasecmp(tval, "cover") == 0) {
               bs->keyword = CSS_BACKGROUND_SIZE_COVER;
               ret = true;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "contain") == 0) {
               bs->keyword = CSS_BACKGROUND_SIZE_CONTAIN;
               ret = true;
               nextToken();
            } else if (dStrAsciiCasecmp(tval, "auto") == 0) {
               nextToken();
               if (tokenMatchesProperty(prop, &typeTmp)) {
                  if (ttype == CSS_TK_SYMBOL &&
                      dStrAsciiCasecmp(tval, "auto") == 0) {
                     nextToken();
                  } else {
                     CssPropertyValue valTmp;
                     if (parseValue(prop, CSS_TYPE_LENGTH_PERCENTAGE,
                                    &valTmp))
                        bs->sizeY = valTmp.lenVal;
                  }
               }
               ret = true;
            }
         } else {
            CssPropertyValue valTmp;
            if (parseValue(prop, CSS_TYPE_LENGTH_PERCENTAGE, &valTmp)) {
               bs->sizeX = valTmp.lenVal;
               ret = true;
               if (tokenMatchesProperty(prop, &typeTmp)) {
                  if (ttype == CSS_TK_SYMBOL &&
                      dStrAsciiCasecmp(tval, "auto") == 0) {
                     nextToken();
                  } else if (parseValue(prop, CSS_TYPE_LENGTH_PERCENTAGE,
                                        &valTmp))
                     bs->sizeY = valTmp.lenVal;
               } else {
                  bs->sizeY = CSS_CREATE_LENGTH(0.0, CSS_LENGTH_TYPE_AUTO);
               }
            }
         }

         if (ret)
            val->sizeVal = bs;
         else
            dFree(bs);
      }
      break;

   case CSS_TYPE_INTEGER:
      if (ttype == CSS_TK_DECINT) {
         val->intVal = strtol(tval, NULL, 10);
         ret = true;
         nextToken();
      }
      break;

   case CSS_TYPE_NUMBER:
      if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT) {
         val->floatVal = atof(tval);
         ret = true;
         nextToken();
      }
      break;

   case CSS_TYPE_GRID_VALUE:
      /* Raw capture of everything up to the end of the declaration (used
       * for grid track lists and placements, which contain brackets,
       * parentheses and commas). The terminating ';' or '}' is not
       * consumed. String tokens are re-quoted: the tokenizer strips the
       * quotes, but grid-template-areas needs them to tell the row
       * strings apart ("sidebar top" "sidebar main"). */
      dstr = dStr_new("");
      while (ttype != CSS_TK_END &&
             !(ttype == CSS_TK_CHAR &&
               (tval[0] == ';' || tval[0] == '}'))) {
         if (dstr->len > 0 && spaceSeparated)
            dStr_append_c(dstr, ' ');
         if (ttype == CSS_TK_STRING) {
            dStr_append_c(dstr, '"');
            dStr_append(dstr, tval);
            dStr_append_c(dstr, '"');
         } else {
            dStr_append(dstr, tval);
         }
         nextToken();
      }
      val->strVal = dStrstrip(dstr->str);
      dStr_free(dstr, 0);
      ret = true;
      break;

   case CSS_TYPE_UNUSED:
      /* nothing */
      break;

   default:
      assert(false);            /* not reached */
   }

   return ret;
}

bool CssParser::parseWeight()
{
   if (ttype == CSS_TK_CHAR && tval[0] == '!') {
      nextToken();
      if (ttype == CSS_TK_SYMBOL &&
          dStrAsciiCasecmp(tval, "important") == 0) {
         nextToken();
         return true;
      }
   }

   return false;
}

/**
 * bsearch(3) compare function for searching properties
 */
static int Css_property_info_cmp(const void *a, const void *b)
{
   return dStrAsciiCasecmp(((CssPropertyInfo *) a)->symbol,
                      ((CssPropertyInfo *) b)->symbol);
}


/**
 * bsearch(3) compare function for searching shorthands
 */
static int Css_shorthand_info_cmp(const void *a, const void *b)
{
   return dStrAsciiCasecmp(((CssShorthandInfo *) a)->symbol,
                      ((CssShorthandInfo *) b)->symbol);
}

void CssParser::parseDeclaration(CssPropertyList *props,
                                 CssPropertyList *importantProps)
{
   CssPropertyInfo pi = {NULL, {CSS_TYPE_UNUSED}, NULL}, *pip;
   CssShorthandInfo *sip;
   CssValueType type = CSS_TYPE_UNUSED;

   CssPropertyName prop;
   CssPropertyValue val, dir_vals[4];
   CssValueType dir_types[4];
   bool found, weight;
   int sh_index, i, j, n;
   int dir_set[4][4] = {
      /* 1 value  */ {0, 0, 0, 0},
      /* 2 values */ {0, 0, 1, 1},
      /* 3 values */ {0, 2, 1, 1},
      /* 4 values */ {0, 2, 3, 1}
   };

   if (ttype == CSS_TK_SYMBOL) {
      pi.symbol = tval;

      /* CSS custom property: --name: value */
      if (tval[0] == '-' && tval[1] == '-') {
         char *name = dStrdup(tval);
         nextToken();
         if (ttype == CSS_TK_CHAR && tval[0] == ':') {
            nextToken();
            /* Capture the raw value up to ';' or '}' */
            Dstr *rawVal = dStr_new("");
            int parenDepth = 0;
            while (ttype != CSS_TK_END) {
               if (ttype == CSS_TK_CHAR && tval[0] == ';' && parenDepth == 0)
                  break;
               if (ttype == CSS_TK_CHAR && tval[0] == '}' && parenDepth == 0)
                  break;
               if (ttype == CSS_TK_CHAR && tval[0] == '(')
                  parenDepth++;
               if (ttype == CSS_TK_CHAR && tval[0] == ')')
                  parenDepth--;
               /* The tokenizer skips whitespace and only flags it via
                * spaceSeparated; rebuild spaces between tokens here. */
               if (spaceSeparated && rawVal->len > 0 &&
                   rawVal->str[rawVal->len - 1] != ' ')
                  dStr_append_c(rawVal, ' ');
               dStr_append(rawVal, tval);
               nextToken();
            }
            dStrstrip(rawVal->str);
            weight = parseWeight();
            /* Append to existing CSS_PROPERTY_CUSTOM entry (all custom
             * properties share the same name, so set() would overwrite).
             * Format: "name1\nvalue1\nname2\nvalue2\n..." */
            CssPropertyList *target = (weight && importantProps) ? importantProps : props;
            /* Find existing custom property entry */
            char *existing = NULL;
            for (int k = 0; k < target->size(); k++) {
               CssProperty *cp = target->getRef(k);
               if (cp->name == CSS_PROPERTY_CUSTOM && cp->type == CSS_TYPE_STRING) {
                  existing = cp->value.strVal;
                  break;
               }
            }
            Dstr *combined;
            if (existing) {
               combined = dStr_new(existing);
               dStr_append_c(combined, '\n');
               dStr_append(combined, name);
               dStr_append_c(combined, '\n');
               dStr_append(combined, rawVal->str);
            } else {
               combined = dStr_new(name);
               dStr_append_c(combined, '\n');
               dStr_append(combined, rawVal->str);
            }
            dStr_free(rawVal, true);
            CssPropertyValue cv;
            cv.strVal = combined->str;
            dStr_free(combined, false);
            target->set(CSS_PROPERTY_CUSTOM, CSS_TYPE_STRING, cv);
            dFree(name);
         }
         return;
      }

      /* NB: linear search, not bsearch: Css_property_info is NOT fully
       * sorted by symbol (e.g. "z-index" sits before "x-link", and
       * "block-size" after "border-top-width"), so bsearch misses
       * properties in the unsorted regions -- z-index never parsed at
       * all. The table index must keep matching the CssPropertyName
       * enum value, so re-sorting requires reordering the enum too;
       * until that is done, search linearly (order-independent). */
      pip = NULL;
      for (int k = 0; k < CSS_NUM_PARSED_PROPERTIES; k++) {
         if (Css_property_info[k].symbol &&
             Css_property_info_cmp (&pi, &Css_property_info[k]) == 0) {
            pip = (CssPropertyInfo *) &Css_property_info[k];
            break;
         }
      }
      if (pip) {
         prop = (CssPropertyName) (pip - Css_property_info);
         nextToken();
         if (ttype == CSS_TK_CHAR && tval[0] == ':') {
            nextToken();
            /* Check for var() or calc() function - store as unresolved
             * raw string (resolved later by the style engine).
             * Skipped for GRID_VALUE properties (grid track lists,
             * flex/flex-basis, ...): their values are captured raw as a
             * whole anyway, and a leading calc()/var() must not truncate
             * the rest of the value (e.g. "calc(50% - 50px) 1fr"). */
            if (ttype == CSS_TK_SYMBOL &&
                pip->type[0] != CSS_TYPE_GRID_VALUE &&
                (dStrAsciiCasecmp(tval, "var") == 0 ||
                 dStrAsciiCasecmp(tval, "calc") == 0)) {
               Dstr *rawVal = dStr_new(tval);
               if (dStrAsciiCasecmp(tval, "calc") == 0) {
                  /* Capture the raw source text "(...)" of the calc()
                   * function: the tokenizer drops standalone '-' tokens,
                   * so re-assembling from tokens would corrupt expressions
                   * like calc(100% - 70%). */
                  int start = bufptr, depth = 0, i = start;
                  while (i < buflen) {
                     char ch = buf[i];
                     if (ch == '(')
                        depth++;
                     else if (ch == ')') {
                        depth--;
                        if (depth == 0)
                           break;
                     } else if (ch == ';' || ch == '}')
                        break; /* malformed; take what we have */
                     i++;
                  }
                  if (i < buflen && buf[i] == ')')
                     dStr_append_l (rawVal, buf + start, i - start + 1);
                  else
                     dStr_append_l (rawVal, buf + start, buflen - start);
                  bufptr = (i < buflen) ? i + 1 : buflen;
                  nextToken ();
               } else {
               int parenDepth = 0;
               nextToken();
               while (ttype != CSS_TK_END) {
                  if (ttype == CSS_TK_CHAR && tval[0] == ';' && parenDepth == 0)
                     break;
                  if (ttype == CSS_TK_CHAR && tval[0] == '}' && parenDepth == 0)
                     break;
                  if (ttype == CSS_TK_CHAR && tval[0] == '(')
                     parenDepth++;
                  if (ttype == CSS_TK_CHAR && tval[0] == ')') {
                     parenDepth--;
                     dStr_append(rawVal, tval);
                     if (parenDepth <= 0) {
                        nextToken();
                        break;
                     }
                  } else if (ttype == CSS_TK_CHAR && tval[0] == ' ' &&
                             rawVal->len > 0 &&
                             rawVal->str[rawVal->len - 1] != ' ' &&
                             rawVal->str[rawVal->len - 1] != '(')
                     dStr_append_c(rawVal, ' ');
                  else if (ttype != CSS_TK_CHAR || tval[0] != ' ')
                     dStr_append(rawVal, tval);
                  nextToken();
               }
               dStrstrip(rawVal->str);
               }
               val.strVal = dStrdup(rawVal->str);
               dStr_free(rawVal, true);
               weight = parseWeight();
               if (weight && importantProps)
                  importantProps->set(prop, CSS_TYPE_VAR, val);
               else
                  props->set(prop, CSS_TYPE_VAR, val);
            } else if (ttype == CSS_TK_SYMBOL &&
                       dStrAsciiCasecmp(tval, "inherit") == 0) {
               /* 'inherit' keyword: store with CSS_TYPE_INHERIT so apply()
                * skips it and keeps the parent's inherited value. */
               val.intVal = 0;
               nextToken();
               weight = parseWeight();
               if (weight && importantProps)
                  importantProps->set(prop, CSS_TYPE_INHERIT, val);
               else
                  props->set(prop, CSS_TYPE_INHERIT, val);
            } else if (tokenMatchesProperty (prop, &type) &&
                parseValue(prop, type, &val)) {
               weight = parseWeight();
               /* For border-radius, check if there are additional values or "/"
                * for vertical radii. Only use CSS_TYPE_VAR format in those cases. */
               bool isMultiRadius = false;
               if (prop == CSS_PROPERTY_BORDER_RADIUS) {
                  /* Check if next token is "/" or another length/percentage value */
                  if (ttype == CSS_TK_CHAR && tval[0] == '/') {
                     isMultiRadius = true;
                  } else if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT ||
                             ttype == CSS_TK_SYMBOL ||
                             (ttype == CSS_TK_CHAR && tval[0] == '%')) {
                     isMultiRadius = true;
                  }
               }
               if (prop == CSS_PROPERTY_BORDER_RADIUS && isMultiRadius) {
                  Dstr *rawVal = dStr_new("");
                  CssPropertyValue extraVal;
                  CssValueType extraType;
                  char buf[64];
                  /* Reassemble the values as a string for
                   * parseBorderRadiusString(). NB: the parser stores
                   * percentages as fractions (50% -> 0.5), so they
                   * must be scaled back to percent when written with
                   * a "%" unit, otherwise they would be divided by
                   * 100 twice. PX values are plain ints. */
                  bool firstIsPct = (val.lenVal.type == CSS_LENGTH_TYPE_PERCENTAGE);
                  float firstV = CSS_LENGTH_VALUE(val.lenVal);
                  if (firstIsPct)
                     firstV *= 100;
                  snprintf(buf, sizeof(buf), "%g%s", firstV,
                           firstIsPct ? "%" : "px");
                  dStr_append(rawVal, buf);
                  int nvals = 1;
                  while (nvals < 4) {
                     if (!tokenMatchesProperty(CSS_PROPERTY_BORDER_RADIUS, &extraType))
                        break;
                     if (!parseValue(CSS_PROPERTY_BORDER_RADIUS, extraType, &extraVal))
                        break;
                     bool extraIsPct = (extraVal.lenVal.type == CSS_LENGTH_TYPE_PERCENTAGE);
                     float extraH = CSS_LENGTH_VALUE(extraVal.lenVal);
                     if (extraIsPct)
                        extraH *= 100;
                     snprintf(buf, sizeof(buf), " %g%s", extraH,
                              extraIsPct ? "%" : "px");
                     dStr_append(rawVal, buf);
                     nvals++;
                  }
                  /* Check for "/" vertical radii */
                  if (ttype == CSS_TK_CHAR && tval[0] == '/') {
                     nextToken();
                     dStr_append(rawVal, " / ");
                     int nvvals = 0;
                     while (nvvals < 4) {
                        if (!tokenMatchesProperty(CSS_PROPERTY_BORDER_RADIUS, &extraType))
                           break;
                        if (!parseValue(CSS_PROPERTY_BORDER_RADIUS, extraType, &extraVal))
                           break;
                        bool extraIsPct = (extraVal.lenVal.type == CSS_LENGTH_TYPE_PERCENTAGE);
                        /* NB: CSS_LENGTH_VALUE returns the plain px
                         * int for PX lengths; absLengthVal() would
                         * wrongly shift it right by 2 (dw tagged
                         * length decoding). */
                        float extraV = CSS_LENGTH_VALUE(extraVal.lenVal);
                        if (extraIsPct)
                           extraV *= 100;
                        if (nvvals > 0)
                           dStr_append_c(rawVal, ' ');
                        snprintf(buf, sizeof(buf), "%g%s", extraV,
                                 extraIsPct ? "%" : "px");
                        dStr_append(rawVal, buf);
                        nvvals++;
                     }
                  }
                  dStrstrip(rawVal->str);
                  val.strVal = dStrdup(rawVal->str);
                  dStr_free(rawVal, true);
                  if (weight && importantProps)
                     importantProps->set(prop, CSS_TYPE_VAR, val);
                  else
                     props->set(prop, CSS_TYPE_VAR, val);
               } else {
                  if (weight && importantProps)
                     importantProps->set(prop, type, val);
                  else
                     props->set(prop, type, val);
               }
            }
         }
      } else {
         /* Try shorthands. */
         sip =
             (CssShorthandInfo *) bsearch(&pi, Css_shorthand_info,
                                          CSS_SHORTHAND_NUM,
                                          sizeof(CssShorthandInfo),
                                          Css_shorthand_info_cmp);
         if (sip) {
            sh_index = sip - Css_shorthand_info;
            nextToken();
            if (ttype == CSS_TK_CHAR && tval[0] == ':') {
               nextToken();

               if (!shorthandRawCapture) {
                  /* Capture the whole raw value first, so that var()
                   * anywhere in a shorthand value (first, middle or last
                   * component) can be stored unresolved and resolved
                   * later by the style engine. Previously the value was
                   * truncated at the first var()'s closing paren (losing
                   * e.g. "solid var(--x)"), or the whole declaration
                   * was dropped for a mid-value var(), e.g. GitHub's
                   * counter pill:
                   *   border:var(--borderWidth-thin,.0625rem) solid var(--counter-borderColor,#fff0);
                   *   padding:var(--base-size-2,.125rem) var(--base-size-6,.375rem);
                   */
                  Dstr *rawVal = dStr_new("");
                  int parenDepth = 0;
                  while (ttype != CSS_TK_END) {
                     if (ttype == CSS_TK_CHAR && tval[0] == ';' && parenDepth == 0)
                        break;
                     if (ttype == CSS_TK_CHAR && tval[0] == '}' && parenDepth == 0)
                        break;
                     if (ttype == CSS_TK_CHAR && tval[0] == '!' && parenDepth == 0)
                        break;
                     if (ttype == CSS_TK_CHAR && tval[0] == '(')
                        parenDepth++;
                     if (ttype == CSS_TK_CHAR && tval[0] == ')')
                        parenDepth--;
                     /* The tokenizer skips whitespace and only flags it
                      * via spaceSeparated, so rebuild spaces between
                      * tokens here (tval never contains ' '). */
                     if (spaceSeparated && rawVal->len > 0 &&
                         rawVal->str[rawVal->len - 1] != ' ' &&
                         rawVal->str[rawVal->len - 1] != '(')
                        dStr_append_c(rawVal, ' ');
                     dStr_append(rawVal, tval);
                     nextToken();
                  }
                  dStrstrip(rawVal->str);
                  weight = parseWeight();
                  CssPropertyList *target =
                     (weight && importantProps) ? importantProps : props;
                  if (strstr(rawVal->str, "var(")) {
                     /* Store unresolved, prefixed with the shorthand name
                      * ('\x01' separator) so the style engine can re-parse
                      * the full shorthand once variables are resolved. */
                     Dstr *stored = dStr_new(Css_shorthand_info[sh_index].symbol);
                     dStr_append_c(stored, '\x01');
                     dStr_append(stored, rawVal->str);
                     val.strVal = dStrdup(stored->str);
                     dStr_free(stored, true);
                     target->set(Css_shorthand_info[sh_index].properties[0],
                                 CSS_TYPE_VAR, val);
                  } else {
                     /* No var(): re-parse through the normal declaration
                      * parser (with the capture guard set, so it uses the
                      * classic value parsers). */
                     Dstr *decl = dStr_new(Css_shorthand_info[sh_index].symbol);
                     dStr_append(decl, ": ");
                     dStr_append(decl, rawVal->str);
                     parseShorthandDeclaration(baseUrl, decl->str,
                                               (int)decl->len, target, target);
                     dStr_free(decl, true);
                  }
                  dStr_free(rawVal, true);
               } else if (ttype == CSS_TK_SYMBOL && dStrAsciiCasecmp(tval, "var") == 0) {
                  Dstr *rawVal = dStr_new("var");
                  int parenDepth = 0;
                  nextToken();
                  while (ttype != CSS_TK_END) {
                     if (ttype == CSS_TK_CHAR && tval[0] == ';' && parenDepth == 0)
                        break;
                     if (ttype == CSS_TK_CHAR && tval[0] == '}' && parenDepth == 0)
                        break;
                     if (ttype == CSS_TK_CHAR && tval[0] == '(')
                        parenDepth++;
                     if (ttype == CSS_TK_CHAR && tval[0] == ')') {
                        parenDepth--;
                        dStr_append(rawVal, tval);
                        if (parenDepth <= 0) { nextToken(); break; }
                     } else if (ttype == CSS_TK_CHAR && tval[0] == ' ' &&
                                rawVal->len > 0 &&
                                rawVal->str[rawVal->len - 1] != ' ' &&
                                rawVal->str[rawVal->len - 1] != '(')
                        dStr_append_c(rawVal, ' ');
                     else if (ttype != CSS_TK_CHAR || tval[0] != ' ')
                        dStr_append(rawVal, tval);
                     nextToken();
                  }
                  dStrstrip(rawVal->str);
                  val.strVal = dStrdup(rawVal->str);
                  dStr_free(rawVal, true);
                  weight = parseWeight();
                  /* Use the shorthand's first property as the name marker */
                  CssPropertyName markerProp =
                     Css_shorthand_info[sh_index].properties[0];
                  if (weight && importantProps)
                     importantProps->set(markerProp, CSS_TYPE_VAR, val);
                  else
                     props->set(markerProp, CSS_TYPE_VAR, val);
               } else if (ttype == CSS_TK_SYMBOL &&
                          (dStrAsciiCasecmp(tval, "linear-gradient") == 0 ||
                           dStrAsciiCasecmp(tval, "radial-gradient") == 0 ||
                           dStrAsciiCasecmp(tval, "repeating-linear-gradient") == 0)) {
                  /* Capture gradient as raw value on background-color.
                   * Resolved to a solid color at style computation time. */
                  Dstr *rawVal = dStr_new(tval);
                  int parenDepth = 0;
                  nextToken();
                  while (ttype != CSS_TK_END) {
                     if (ttype == CSS_TK_CHAR && tval[0] == ';' && parenDepth == 0)
                        break;
                     if (ttype == CSS_TK_CHAR && tval[0] == '}' && parenDepth == 0)
                        break;
                     if (ttype == CSS_TK_CHAR && tval[0] == '(')
                        parenDepth++;
                     if (ttype == CSS_TK_CHAR && tval[0] == ')') {
                        parenDepth--;
                        dStr_append(rawVal, tval);
                        if (parenDepth <= 0) { nextToken(); break; }
                     } else if (ttype == CSS_TK_CHAR && tval[0] == ' ' &&
                                rawVal->len > 0 &&
                                rawVal->str[rawVal->len - 1] != ' ' &&
                                rawVal->str[rawVal->len - 1] != '(')
                        dStr_append_c(rawVal, ' ');
                     else if (ttype != CSS_TK_CHAR || tval[0] != ' ')
                        dStr_append(rawVal, tval);
                     nextToken();
                  }
                  dStrstrip(rawVal->str);
                  val.strVal = dStrdup(rawVal->str);
                  dStr_free(rawVal, true);
                  weight = parseWeight();
                  if (weight && importantProps)
                     importantProps->set(CSS_PROPERTY_BACKGROUND_COLOR, CSS_TYPE_VAR, val);
                  else
                     props->set(CSS_PROPERTY_BACKGROUND_COLOR, CSS_TYPE_VAR, val);
               } else switch (Css_shorthand_info[sh_index].type) {

               case CssShorthandInfo::CSS_SHORTHAND_FONT:
                  {
                     /* Parse font shorthand: [style] [variant] [weight] size [/ line-height] family */
                     bool parsedStyle = false, parsedVariant = false, parsedWeight = false;
                     bool parsedSize = false;
                     CssValueType type;
                     CssPropertyValue val;

                     /* Try to parse font-style, font-variant, font-weight in any order */
                     while (!parsedSize) {
                        if (!parsedStyle &&
                            tokenMatchesProperty(CSS_PROPERTY_FONT_STYLE, &type) &&
                            parseValue(CSS_PROPERTY_FONT_STYLE, type, &val)) {
                           weight = parseWeight();
                           if (weight && importantProps)
                              importantProps->set(CSS_PROPERTY_FONT_STYLE, type, val);
                           else
                              props->set(CSS_PROPERTY_FONT_STYLE, type, val);
                           parsedStyle = true;
                        } else if (!parsedVariant &&
                                   tokenMatchesProperty(CSS_PROPERTY_FONT_VARIANT, &type) &&
                                   parseValue(CSS_PROPERTY_FONT_VARIANT, type, &val)) {
                           weight = parseWeight();
                           if (weight && importantProps)
                              importantProps->set(CSS_PROPERTY_FONT_VARIANT, type, val);
                           else
                              props->set(CSS_PROPERTY_FONT_VARIANT, type, val);
                           parsedVariant = true;
                        } else if (!parsedWeight &&
                                   tokenMatchesProperty(CSS_PROPERTY_FONT_WEIGHT, &type) &&
                                   parseValue(CSS_PROPERTY_FONT_WEIGHT, type, &val)) {
                           weight = parseWeight();
                           if (weight && importantProps)
                              importantProps->set(CSS_PROPERTY_FONT_WEIGHT, type, val);
                           else
                              props->set(CSS_PROPERTY_FONT_WEIGHT, type, val);
                           parsedWeight = true;
                        } else {
                           /* Must be font-size now */
                           break;
                        }
                     }

                     /* Parse font-size (required) */
                     if (tokenMatchesProperty(CSS_PROPERTY_FONT_SIZE, &type) &&
                         parseValue(CSS_PROPERTY_FONT_SIZE, type, &val)) {
                        weight = parseWeight();
                        if (weight && importantProps)
                           importantProps->set(CSS_PROPERTY_FONT_SIZE, type, val);
                        else
                           props->set(CSS_PROPERTY_FONT_SIZE, type, val);
                        parsedSize = true;
                     }

                     /* Check for / line-height */
                     if (parsedSize && ttype == CSS_TK_CHAR && tval[0] == '/') {
                        nextToken();
                        if (tokenMatchesProperty(CSS_PROPERTY_LINE_HEIGHT, &type) &&
                            parseValue(CSS_PROPERTY_LINE_HEIGHT, type, &val)) {
                           weight = parseWeight();
                           if (weight && importantProps)
                              importantProps->set(CSS_PROPERTY_LINE_HEIGHT, type, val);
                           else
                              props->set(CSS_PROPERTY_LINE_HEIGHT, type, val);
                        }
                     }

                     /* Parse font-family (required) */
                     if (parsedSize) {
                        /* font-family can have multiple values, parse until ; or } */
                        while (ttype != CSS_TK_END &&
                               !(ttype == CSS_TK_CHAR && (tval[0] == ';' || tval[0] == '}'))) {
                           if (tokenMatchesProperty(CSS_PROPERTY_FONT_FAMILY, &type) &&
                               parseValue(CSS_PROPERTY_FONT_FAMILY, type, &val)) {
                              weight = parseWeight();
                              if (weight && importantProps)
                                 importantProps->set(CSS_PROPERTY_FONT_FAMILY, type, val);
                              else
                                 props->set(CSS_PROPERTY_FONT_FAMILY, type, val);
                           } else {
                              break;
                           }
                        }
                     }

                     break;
                  }
               case CssShorthandInfo::CSS_SHORTHAND_MULTIPLE:
                  /* Per CSS, a shorthand resets all its sub-properties to
                   * their initial values before the given values are
                   * applied. Only implemented for "background" (the others
                   * would need currentColor etc. as initial values). */
                  if (Css_shorthand_info[sh_index].properties ==
                      Css_background_properties) {
                     CssPropertyValue iv;
                     iv.intVal = 0; /* enum index 0: "transparent" */
                     props->set(CSS_PROPERTY_BACKGROUND_COLOR,
                                CSS_TYPE_ENUM, iv);
                     iv.strVal = NULL; /* "none" */
                     props->set(CSS_PROPERTY_BACKGROUND_IMAGE,
                                CSS_TYPE_URI, iv);
                     iv.intVal = 0; /* "repeat" */
                     props->set(CSS_PROPERTY_BACKGROUND_REPEAT,
                                CSS_TYPE_ENUM, iv);
                     iv.intVal = 0; /* "scroll" */
                     props->set(CSS_PROPERTY_BACKGROUND_ATTACHMENT,
                                CSS_TYPE_ENUM, iv);
                  }
                  do {
                     for (found = false, i = 0;
                          !found &&
                          Css_shorthand_info[sh_index].properties[i] !=
                          CSS_PROPERTY_END;
                          i++)
                        if (tokenMatchesProperty(Css_shorthand_info[sh_index].
                                                 properties[i], &type)) {
                           found = true;
                           DEBUG_MSG(DEBUG_PARSE_LEVEL,
                                     "will assign to '%s'\n",
                                     Css_property_info
                                     [Css_shorthand_info[sh_index]
                                      .properties[i]].symbol);
                           if (parseValue(Css_shorthand_info[sh_index]
                                          .properties[i], type, &val)) {
                              weight = parseWeight();
                              if (weight && importantProps)
                                 importantProps->
                                     set(Css_shorthand_info[sh_index].
                                         properties[i], type, val);
                              else
                                 props->set(Css_shorthand_info[sh_index].
                                            properties[i], type, val);
                           }
                        }
                  } while (found);
                  break;

               case CssShorthandInfo::CSS_SHORTHAND_DIRECTIONS:
                  n = 0;
                  while (n < 4) {
                     if (tokenMatchesProperty(Css_shorthand_info[sh_index].
                                              properties[0], &type) &&
                         parseValue(Css_shorthand_info[sh_index]
                                    .properties[0], type, &val)) {
                        dir_vals[n] = val;
                        dir_types[n] = type;
                        n++;
                     } else
                        break;
                  }

                  weight = parseWeight();
                  if (n > 0) {
                     for (i = 0; i < 4; i++)
                        if (weight && importantProps)
                           importantProps->set(Css_shorthand_info[sh_index]
                                               .properties[i],
                                               dir_types[dir_set[n - 1][i]],
                                               dir_vals[dir_set[n - 1][i]]);
                        else
                           props->set(Css_shorthand_info[sh_index]
                                      .properties[i],
                                      dir_types[dir_set[n - 1][i]],
                                      dir_vals[dir_set[n - 1][i]]);
                  } else
                     MSG_CSS("no values for shorthand property '%s'\n",
                             Css_shorthand_info[sh_index].symbol);

                  break;

               case CssShorthandInfo::CSS_SHORTHAND_BORDER:
                  do {
                     /* Check for var() first - store as unresolved color */
                     if (ttype == CSS_TK_SYMBOL &&
                         dStrAsciiCasecmp(tval, "var") == 0) {
                        Dstr *rawVal = dStr_new("var");
                        int parenDepth = 0;
                        nextToken();
                        while (ttype != CSS_TK_END) {
                           if (ttype == CSS_TK_CHAR && tval[0] == ';' && parenDepth == 0)
                              break;
                           if (ttype == CSS_TK_CHAR && tval[0] == '}' && parenDepth == 0)
                              break;
                           if (ttype == CSS_TK_CHAR && tval[0] == '(')
                              parenDepth++;
                           if (ttype == CSS_TK_CHAR && tval[0] == ')') {
                              parenDepth--;
                              dStr_append(rawVal, tval);
                              if (parenDepth <= 0) { nextToken(); break; }
                           } else if (ttype == CSS_TK_CHAR && tval[0] == ' ' &&
                                      rawVal->len > 0 &&
                                      rawVal->str[rawVal->len - 1] != ' ' &&
                                      rawVal->str[rawVal->len - 1] != '(')
                              dStr_append_c(rawVal, ' ');
                           else if (ttype != CSS_TK_CHAR || tval[0] != ' ')
                              dStr_append(rawVal, tval);
                           nextToken();
                        }
                        dStrstrip(rawVal->str);
                        weight = parseWeight();
                        /* Set var() as color (index 2) for all 4 sides.
                         * Each set() stores the pointer, so dStrdup per side. */
                        for (j = 0; j < 4; j++) {
                           val.strVal = dStrdup(rawVal->str);
                           if (weight && importantProps)
                              importantProps->set(Css_shorthand_info[sh_index].
                                         properties[j * 3 + 2], CSS_TYPE_VAR, val);
                           else
                              props->set(Css_shorthand_info[sh_index].
                                         properties[j * 3 + 2], CSS_TYPE_VAR, val);
                        }
                        dStr_free(rawVal, true);
                        found = true;
                     } else {
                        for (found = false, i = 0;
                             !found && i < 3;
                             i++)
                           if (tokenMatchesProperty(Css_shorthand_info[sh_index].
                                                    properties[i], &type)) {
                              found = true;
                              if (parseValue(Css_shorthand_info[sh_index]
                                             .properties[i], type, &val)) {
                                 weight = parseWeight();
                                 for (j = 0; j < 4; j++)
                                    if (weight && importantProps)
                                       importantProps->
                                          set(Css_shorthand_info[sh_index].
                                             properties[j * 3 + i], type, val);
                                    else
                                       props->set(Css_shorthand_info[sh_index].
                                             properties[j * 3 + i], type, val);
                              }
                           }
                     }
                  } while (found);
                  break;
               }
            }
         }
      }
   }

   /* Skip all tokens until the expected end, respecting nested
    * blocks, parentheses and brackets (CSS 2.1 error recovery for
    * malformed declarations: an invalid declaration ends at the next
    * ';' or at the end of the block, with nested {} () [] balanced). */
   {
      int braceDepth = 0, parenDepth = 0, brackDepth = 0;
      while (ttype != CSS_TK_END) {
         if (ttype == CSS_TK_CHAR) {
            char c = tval[0];
            if (c == '{')
               braceDepth++;
            else if (c == '}') {
               if (braceDepth == 0)
                  break; /* end of the declaration block */
               braceDepth--;
            } else if (c == '(')
               parenDepth++;
            else if (c == ')') {
               if (parenDepth > 0) parenDepth--;
            } else if (c == '[')
               brackDepth++;
            else if (c == ']') {
               if (brackDepth > 0) brackDepth--;
            } else if (c == ';' && braceDepth == 0 && parenDepth == 0 &&
                       brackDepth == 0)
               break;
         }
         nextToken();
      }
   }

   if (ttype == CSS_TK_CHAR && tval[0] == ';')
      nextToken();
}

/**
 * \brief Parse an attribute selector. The current token must be '['.
 *        On return, the token after ']' is current.
 */
bool CssParser::parseAttributeSelector (CssSimpleSelector *selector)
{
   nextToken (); // consume '['
   if (ttype != CSS_TK_SYMBOL)
      return false;
   char *name = dStrdup (tval);

   nextToken ();
   int op = CssSimpleSelector::ATTR_OP_NONE;
   char *value = NULL;

   if (ttype == CSS_TK_CHAR && tval[0] == ']') {
      // [attr] -- presence only; ']' is the current token.
   } else {
      if (ttype == CSS_TK_CHAR && tval[0] == '=') {
         op = CssSimpleSelector::ATTR_OP_EQ;
      } else if (ttype == CSS_TK_CHAR &&
                 (tval[0] == '~' || tval[0] == '|' || tval[0] == '^' ||
                  tval[0] == '$' || tval[0] == '*')) {
         char c = tval[0];
         nextToken ();
         if (ttype != CSS_TK_CHAR || tval[0] != '=') {
            dFree (name);
            return false;
         }
         switch (c) {
            case '~': op = CssSimpleSelector::ATTR_OP_INCLUDES; break;
            case '|': op = CssSimpleSelector::ATTR_OP_DASH; break;
            case '^': op = CssSimpleSelector::ATTR_OP_PREFIX; break;
            case '$': op = CssSimpleSelector::ATTR_OP_SUFFIX; break;
            default:  op = CssSimpleSelector::ATTR_OP_SUBSTRING; break;
         }
      } else {
         dFree (name);
         return false;
      }

      nextToken ();
      /* Accept symbols, strings AND numeric values: [data-x=1],
       * [tabindex=0] etc. are common in real-world CSS (github.com). */
      if (ttype == CSS_TK_SYMBOL || ttype == CSS_TK_STRING ||
          ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT) {
         value = dStrdup (tval);
         nextToken ();
      } else {
         dFree (name);
         return false;
      }
      if (ttype != CSS_TK_CHAR || tval[0] != ']') {
         dFree (name);
         dFree (value);
         return false;
      }
   }

   nextToken (); // consume ']'
   selector->setAttribute (name, op, value);
   dFree (name);
   dFree (value);
   return true;
}

/**
 * \brief Parse the selector-list argument of :is()/:where()/:not().
 *        The current token must be '('. On return, the token after
 *        ')' is current. Only simple selectors (no combinators) are
 *        supported inside; anything else fails and the whole rule is
 *        dropped, as before.
 *        kind: 0 = :is(), 1 = :where(), 2 = :not().
 */
bool CssParser::parsePseudoClassSelectorList (CssSimpleSelector *selector,
                                               int kind)
{
   int maxSpec = 0;

   /* Each :is()/:where() occurrence forms its own group of ORed
    * alternatives; separate occurrences are ANDed at match time. */
   if (kind != 2)
      selector->beginPseudoListGroup ();

   nextToken (); // consume '('
   while (true) {
      CssSimpleSelector *inner = new CssSimpleSelector ();
      if (! parseSimpleSelector (inner)) {
         delete inner;
         return false;
      }
      int spec = inner->specificity ();
      if (spec > maxSpec)
         maxSpec = spec;

      if (ttype == CSS_TK_CHAR && tval[0] == ',') {
         nextToken ();
         selector->addPseudoListSelector (inner, kind == 2);
      } else if (ttype == CSS_TK_CHAR && tval[0] == ')') {
         nextToken (); // consume ')'
         selector->addPseudoListSelector (inner, kind == 2);
         break;
      } else {
         /* Combinators or anything else inside the parentheses are
          * not supported. */
         delete inner;
         return false;
      }
   }

   /* :where() contributes zero specificity; :is()/:not() contribute
    * the maximum of their arguments. */
   if (kind != 1)
      selector->addPseudoListSpecificity (maxSpec);
   return true;
}

bool CssParser::parseSimpleSelector(CssSimpleSelector *selector)
{
   CssSimpleSelector::SelectType selectType;

   if (ttype == CSS_TK_SYMBOL) {
      selector->setElement (a_Html_tag_index(tval));
      nextToken();
      if (spaceSeparated)
         return true;
   } else if (ttype == CSS_TK_CHAR && tval[0] == '*') {
      selector->setElement (CssSimpleSelector::ELEMENT_ANY);
      nextToken();
      if (spaceSeparated)
         return true;
   } else if (ttype == CSS_TK_CHAR &&
              (tval[0] == '#' ||
               tval[0] == '.' ||
               tval[0] == ':' ||
               tval[0] == '[')) {
      // nothing to be done in this case
   } else {
      return false;
   }

   bool attrParsed;
   do {
      selectType = CssSimpleSelector::SELECT_NONE;
      attrParsed = false;
      if (ttype == CSS_TK_CHAR) {
         switch (tval[0]) {
         case '#':
            selectType = CssSimpleSelector::SELECT_ID;
            break;
         case '.':
            selectType = CssSimpleSelector::SELECT_CLASS;
            break;
         case ':':
            selectType = CssSimpleSelector::SELECT_PSEUDO_CLASS;
            /* :hover and :active are supported; matching is based on
             * dynamic state flags on the DoctreeNode. The
             * single-pseudo-class restriction is enforced below, after
             * the name is known, so that :is()/:where()/:not() can be
             * combined with a plain pseudo class. */
            break;
         case '[':
            // Attribute selector: [attr], [attr=v], [attr~=v], [attr|=v],
            // [attr^=v], [attr$=v], [attr*=v]
            if (! parseAttributeSelector (selector))
               return false;
            attrParsed = true;
            if (spaceSeparated)
               return true;
            break;
         }
      }

      if (selectType != CssSimpleSelector::SELECT_NONE) {
         nextToken();
         if (spaceSeparated)
            return false;

         if (ttype == CSS_TK_SYMBOL) {
            if (selectType == CssSimpleSelector::SELECT_PSEUDO_CLASS &&
                (dStrAsciiCasecmp (tval, "is") == 0 ||
                 dStrAsciiCasecmp (tval, "where") == 0 ||
                 dStrAsciiCasecmp (tval, "not") == 0)) {
               /* :is()/:where()/:not() with a selector-list argument */
               int kind = dStrAsciiCasecmp (tval, "not") == 0 ? 2 :
                          dStrAsciiCasecmp (tval, "where") == 0 ? 1 : 0;
               nextToken (); // consume the pseudo-class name
               if (ttype != CSS_TK_CHAR || tval[0] != '(')
                  return false;
               if (! parsePseudoClassSelectorList (selector, kind))
                  return false;
               attrParsed = true; /* continue the compound selector */
            } else {
               if (selectType == CssSimpleSelector::SELECT_PSEUDO_CLASS &&
                   selector->getPseudoClass ())
                  /* As dillo currently only supports a single plain
                   * pseudo class per simple selector, a selector with
                   * more than one will never match. By returning
                   * false, the whole CssRule will be dropped. */
                  return false;
               selector->setSelect (selectType, tval);
               nextToken();
            }
         } else {
            return false; // don't accept classes or id's starting with integer
         }
         if (spaceSeparated)
            return true;
      }
   } while (selectType != CssSimpleSelector::SELECT_NONE || attrParsed);

   DEBUG_MSG(DEBUG_PARSE_LEVEL, "end of simple selector (%s, %s, %s, %d)\n",
      selector->id, selector->klass,
      selector->pseudo, selector->element);

   return true;
}

CssSelector *CssParser::parseSelector()
{
   CssSelector *selector = new CssSelector ();

   while (true) {
      if (! parseSimpleSelector (selector->top ())) {
         delete selector;
         selector = NULL;
         break;
      }

      if (ttype == CSS_TK_CHAR &&
         (tval[0] == ',' || tval[0] == '{')) {
         break;
      } else if (ttype == CSS_TK_CHAR && tval[0] == '>') {
         selector->addSimpleSelector (CssSelector::COMB_CHILD);
         nextToken();
      } else if (ttype == CSS_TK_CHAR && tval[0] == '+') {
         selector->addSimpleSelector (CssSelector::COMB_ADJACENT_SIBLING);
         nextToken();
      } else if (ttype != CSS_TK_END && spaceSeparated) {
         selector->addSimpleSelector (CssSelector::COMB_DESCENDANT);
      } else {
         delete selector;
         selector = NULL;
         break;
      }
   }

   while (ttype != CSS_TK_END &&
          (ttype != CSS_TK_CHAR ||
           (tval[0] != ',' && tval[0] != '{')))
         nextToken();

   return selector;
}

void CssParser::parseRuleset()
{
   lout::misc::SimpleVector < CssSelector * >*list;
   CssPropertyList *props, *importantProps;
   CssSelector *selector;

   DBG("DEBUG parseRuleset: origin=%d\n", origin);

   list = new lout::misc::SimpleVector < CssSelector * >(1);

   while (true) {
      selector = parseSelector();

      if (selector) {
         selector->ref();
         list->increase();
         list->set(list->size() - 1, selector);
      }

      // \todo dump whole ruleset in case of parse error as required by CSS 2.1
      //       however make sure we don't dump it if only dillo fails to parse
      //       valid CSS.

      if (ttype == CSS_TK_CHAR && tval[0] == ',')
         /* To read the next token. */
         nextToken();
      else
         /* No more selectors. */
         break;
   }

   DEBUG_MSG(DEBUG_PARSE_LEVEL, "end of %s\n", "selectors");

   props = new CssPropertyList(true);
   props->ref();
   importantProps = new CssPropertyList(true);
   importantProps->ref();

   /* Read block. ('{' has already been read.) */
   if (ttype != CSS_TK_END) {
      withinBlock = true;
      nextToken();
      do
         parseDeclaration(props, importantProps);
      while (!(ttype == CSS_TK_END ||
               (ttype == CSS_TK_CHAR && tval[0] == '}')));
      withinBlock = false;
   }

   for (int i = 0; i < list->size(); i++) {
      CssSelector *s = list->get(i);

      if (origin == CSS_ORIGIN_USER_AGENT) {
         context->addRule(s, props, CSS_PRIMARY_USER_AGENT,
                          sheetBase + ruleIndex++);
      } else if (origin == CSS_ORIGIN_USER) {
         context->addRule(s, props, CSS_PRIMARY_USER, sheetBase + ruleIndex++);
         context->addRule(s, importantProps, CSS_PRIMARY_USER_IMPORTANT,
                          sheetBase + ruleIndex++);
      } else if (origin == CSS_ORIGIN_AUTHOR) {
         context->addRule(s, props, CSS_PRIMARY_AUTHOR,
                          sheetBase + ruleIndex++);
         context->addRule(s, importantProps, CSS_PRIMARY_AUTHOR_IMPORTANT,
                          sheetBase + ruleIndex++);
      }

      s->unref();
   }

   props->unref();
   importantProps->unref();

   delete list;

   if (ttype == CSS_TK_CHAR && tval[0] == '}')
      nextToken();
}

char * CssParser::parseUrl()
{
   Dstr *urlStr = NULL;

   if (ttype != CSS_TK_SYMBOL ||
      dStrAsciiCasecmp(tval, "url") != 0)
      return NULL;

   nextToken();

   if (ttype != CSS_TK_CHAR || tval[0] != '(')
      return NULL;

   nextToken();

   if (ttype == CSS_TK_STRING) {
      urlStr = dStr_new(tval);
      nextToken();
   } else {
      urlStr = dStr_new("");
      while (ttype != CSS_TK_END &&
             (ttype != CSS_TK_CHAR || tval[0] != ')')) {
         dStr_append(urlStr, tval);
         nextToken();
      }
   }

   if (ttype != CSS_TK_CHAR || tval[0] != ')') {
      dStr_free(urlStr, 1);
      urlStr = NULL;
   }

   if (urlStr) {
      DilloUrl *dilloUrl = a_Url_new(urlStr->str, a_Url_str(this->baseUrl));
      char *url = dStrdup(a_Url_str(dilloUrl));
      a_Url_free(dilloUrl);
      dStr_free(urlStr, 1);
      return url;
   } else {
      return NULL;
   }
}

/**
 * Convert a length used in a media query to pixels, based on the viewport
 * size of html (or on default values when html is NULL, e.g. for the user
 * style sheet). Returns false when the unit cannot be resolved (e.g.
 * percentages).
 */
bool CssParser::mediaLengthPx (DilloHtml *html, float value,
                               CssLengthType type, float *px)
{
   int vw, vh;
   float dpmm;

   if (html && html->bw) {
      dw::core::Layout *layout = (dw::core::Layout*)html->bw->render_layout;
      vw = layout->getWidthViewport ();
      vh = layout->getHeightViewport ();
      dpmm = layout->dpiX () / 25.4;
   } else {
      vw = 800;
      vh = 600;
      dpmm = 96.0 / 25.4;
   }

   switch (type) {
      case CSS_LENGTH_TYPE_NONE:
      case CSS_LENGTH_TYPE_PX:
         *px = value;
         return true;
      case CSS_LENGTH_TYPE_MM:
         *px = value * dpmm;
         return true;
      case CSS_LENGTH_TYPE_EM:
      case CSS_LENGTH_TYPE_REM:
         /* In media queries, em refers to the initial font size. */
         *px = value * 14 * prefs.font_factor;
         return true;
      case CSS_LENGTH_TYPE_EX:
      case CSS_LENGTH_TYPE_CH:
         *px = value * 7 * prefs.font_factor;
         return true;
      case CSS_LENGTH_TYPE_VW:
         *px = value * vw / 100;
         return true;
      case CSS_LENGTH_TYPE_VH:
         *px = value * vh / 100;
         return true;
      case CSS_LENGTH_TYPE_VMIN:
         *px = value * (vw < vh ? vw : vh) / 100;
         return true;
      case CSS_LENGTH_TYPE_VMAX:
         *px = value * (vw > vh ? vw : vh) / 100;
         return true;
      default:
         return false;
   }
}

/* Recursive-descent evaluator for calc() expressions inside media
 * queries. Media queries don't allow percentages, so every term is
 * an absolute length or a plain number; units convert to px with the
 * same basis as mediaLengthPx(). */
struct MediaCalcParser {
   const char *cur;
   int vw, vh;
   float dpmm, fontPx;

   void skipWs () { while (*cur && dIsspace ((unsigned char) *cur)) cur++; }

   bool unitPx (const char *u, int ulen, double v, float *out) {
      if (ulen == 2 && dStrnAsciiCasecmp (u, "px", 2) == 0)
         *out = (float) v;
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "pt", 2) == 0)
         *out = (float) (v * 96.0 / 72.0);
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "pc", 2) == 0)
         *out = (float) (v * 16.0);
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "mm", 2) == 0)
         *out = (float) (v * dpmm);
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "cm", 2) == 0)
         *out = (float) (v * dpmm * 10);
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "in", 2) == 0)
         *out = (float) (v * dpmm * 25.4);
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "em", 2) == 0)
         *out = v * fontPx;
      else if (ulen == 3 && dStrnAsciiCasecmp (u, "rem", 3) == 0)
         *out = v * fontPx;
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "ex", 2) == 0)
         *out = v * fontPx * 0.5f;
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "ch", 2) == 0)
         *out = v * fontPx * 0.5f;
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "vw", 2) == 0)
         *out = (float) (v * vw / 100);
      else if (ulen == 2 && dStrnAsciiCasecmp (u, "vh", 2) == 0)
         *out = (float) (v * vh / 100);
      else if (ulen == 4 && dStrnAsciiCasecmp (u, "vmin", 4) == 0)
         *out = (float) (v * (vw < vh ? vw : vh) / 100);
      else if (ulen == 4 && dStrnAsciiCasecmp (u, "vmax", 4) == 0)
         *out = (float) (v * (vw > vh ? vw : vh) / 100);
      else
         return false; /* includes '%': not allowed in media queries */
      return true;
   }

   bool parseFactor (float &out, bool &isNumber, int depth) {
      skipWs ();
      if (depth > 16)
         return false;
      if (*cur == '(') {
         cur++;
         if (!parseExpr (out, isNumber, depth + 1))
            return false;
         skipWs ();
         if (*cur != ')')
            return false;
         cur++;
         return true;
      }
      if (*cur == '-') {
         cur++;
         if (!parseFactor (out, isNumber, depth + 1))
            return false;
         out = -out;
         return true;
      }
      if (*cur == '+') {
         cur++;
         return parseFactor (out, isNumber, depth + 1);
      }
      char *endp = NULL;
      double v = strtod (cur, &endp);
      if (endp == cur)
         return false;
      cur = endp;
      const char *u = cur;
      while (*cur && !dIsspace ((unsigned char) *cur) && *cur != '+' &&
             *cur != '-' && *cur != '*' && *cur != '/' && *cur != ')')
         cur++;
      int ulen = (int) (cur - u);
      if (ulen == 0) {
         out = (float) v;
         isNumber = true;
         return true;
      }
      isNumber = false;
      return unitPx (u, ulen, v, &out);
   }

   bool parseTerm (float &out, bool &isNumber, int depth) {
      float lhs;
      bool lnum;
      if (!parseFactor (lhs, lnum, depth))
         return false;
      for (;;) {
         skipWs ();
         char op = *cur;
         if (op != '*' && op != '/')
            break;
         cur++;
         float rhs;
         bool rnum;
         if (!parseFactor (rhs, rnum, depth))
            return false;
         if (op == '*') {
            if (lnum && rnum)
               lhs *= rhs;
            else if (lnum) {
               lhs = rhs * lhs;
               lnum = false;
            } else if (rnum)
               lhs *= rhs;
            else
               return false; /* length * length */
         } else {
            if (!rnum || rhs == 0.0f)
               return false; /* divisor must be a nonzero number */
            lhs /= rhs;
         }
      }
      out = lhs;
      isNumber = lnum;
      return true;
   }

   bool parseExpr (float &out, bool &isNumber, int depth) {
      float lhs;
      bool lnum;
      if (!parseTerm (lhs, lnum, depth))
         return false;
      for (;;) {
         skipWs ();
         char op = *cur;
         if (op != '+' && op != '-')
            break;
         cur++;
         float rhs;
         bool rnum;
         if (!parseTerm (rhs, rnum, depth))
            return false;
         if (lnum != rnum)
            return false; /* cannot add a number to a length */
         lhs = op == '+' ? lhs + rhs : lhs - rhs;
      }
      out = lhs;
      isNumber = lnum;
      return true;
   }
};

/**
 * Evaluate the inner expression of a media-query calc() to pixels.
 * Returns false on syntax errors, unsupported units or a unitless
 * result (media features compare lengths).
 */
static bool evalMediaCalcPx (DilloHtml *html, const char *expr, float *px)
{
   MediaCalcParser p;
   p.cur = expr;
   p.vw = 800;
   p.vh = 600;
   p.dpmm = 96.0f / 25.4f;
   if (html && html->bw) {
      dw::core::Layout *layout = (dw::core::Layout*) html->bw->render_layout;
      p.vw = layout->getWidthViewport ();
      p.vh = layout->getHeightViewport ();
      p.dpmm = layout->dpiX () / 25.4;
      if (p.vw <= 100) p.vw = 1024;
      if (p.vh <= 100) p.vh = 768;
   }
   p.fontPx = 14 * prefs.font_factor;

   float v;
   bool isNumber;
   if (!p.parseExpr (v, isNumber, 0))
      return false;
   p.skipWs ();
   if (*p.cur != '\0')
      return false;
   if (isNumber)
      return false;
   *px = v;
   return true;
}

/**
 * Parse a media query expression "( feature [ : value ] )" (Media Queries
 * Level 3) and evaluate it against the viewport of html. Returns false on
 * syntax errors.
 */
bool CssParser::parseMediaExpression (DilloHtml *html, bool *result)
{
   char feature[maxStrLen], valSym[maxStrLen];
   float val = 0.0;
   CssLengthType lentype = CSS_LENGTH_TYPE_NONE;
   bool hasValue = false;
   bool r = false;

   if (ttype != CSS_TK_CHAR || tval[0] != '(')
      return false;
   nextToken();

   if (ttype != CSS_TK_SYMBOL)
      return false;
   strncpy (feature, tval, maxStrLen - 1);
   feature[maxStrLen - 1] = 0;
   nextToken();

   valSym[0] = 0;
   char valCalc[1024];
   valCalc[0] = 0;
   int rangeOp = 0; /* 0 none, 1 '>', 2 '>=', 3 '<', 4 '<=', 5 '=' */
   if (ttype == CSS_TK_CHAR && tval[0] == ':') {
      nextToken();
      hasValue = true;
   } else if (ttype == CSS_TK_CHAR &&
              (tval[0] == '>' || tval[0] == '<' || tval[0] == '=')) {
      /* Media Queries Level 4 range syntax: (width >= 1012px),
       * (width <= 767.98px), (width > 100px), (width = 100px). */
      char op = tval[0];
      nextToken();
      if (op != '=' && ttype == CSS_TK_CHAR && tval[0] == '=') {
         nextToken();
         rangeOp = (op == '>') ? 2 : 4;
      } else {
         rangeOp = (op == '>') ? 1 : (op == '<') ? 3 : 5;
      }
      hasValue = true;
   }
   if (hasValue) {
      if (ttype == CSS_TK_DECINT || ttype == CSS_TK_FLOAT) {
         val = atof (tval);
         lentype = CSS_LENGTH_TYPE_NONE;
         nextToken();
         if (!spaceSeparated && ttype == CSS_TK_SYMBOL) {
            if (dStrAsciiCasecmp(tval, "px") == 0)
               lentype = CSS_LENGTH_TYPE_PX;
            else if (dStrAsciiCasecmp(tval, "mm") == 0)
               lentype = CSS_LENGTH_TYPE_MM;
            else if (dStrAsciiCasecmp(tval, "cm") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               val *= 10;
            } else if (dStrAsciiCasecmp(tval, "in") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               val *= 25.4;
            } else if (dStrAsciiCasecmp(tval, "pt") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               val *= (25.4 / 72);
            } else if (dStrAsciiCasecmp(tval, "pc") == 0) {
               lentype = CSS_LENGTH_TYPE_MM;
               val *= (25.4 / 6);
            } else if (dStrAsciiCasecmp(tval, "em") == 0)
               lentype = CSS_LENGTH_TYPE_EM;
            else if (dStrAsciiCasecmp(tval, "ex") == 0)
               lentype = CSS_LENGTH_TYPE_EX;
            else if (dStrAsciiCasecmp(tval, "ch") == 0)
               lentype = CSS_LENGTH_TYPE_CH;
            else if (dStrAsciiCasecmp(tval, "rem") == 0)
               lentype = CSS_LENGTH_TYPE_REM;
            else if (dStrAsciiCasecmp(tval, "vw") == 0)
               lentype = CSS_LENGTH_TYPE_VW;
            else if (dStrAsciiCasecmp(tval, "vh") == 0)
               lentype = CSS_LENGTH_TYPE_VH;
            else if (dStrAsciiCasecmp(tval, "vmin") == 0)
               lentype = CSS_LENGTH_TYPE_VMIN;
            else if (dStrAsciiCasecmp(tval, "vmax") == 0)
               lentype = CSS_LENGTH_TYPE_VMAX;
            else
               return false;
            nextToken();
         }
      } else if (ttype == CSS_TK_SYMBOL) {
         strncpy (valSym, tval, maxStrLen - 1);
         valSym[maxStrLen - 1] = 0;
         if (dStrAsciiCasecmp(tval, "calc") == 0) {
            /* Capture the raw source text of the calc() expression
             * (without the surrounding parens); re-assembling from
             * tokens would corrupt operators. Same technique as the
             * calc() capture in parseValue(). */
            int start = bufptr, depth = 0, i = start;
            while (i < buflen) {
               char ch = buf[i];
               if (ch == '(')
                  depth++;
               else if (ch == ')') {
                  depth--;
                  if (depth == 0)
                     break;
               } else if (ch == ';' || ch == '}')
                  break; /* malformed; take what we have */
               i++;
            }
            /* inner expression: buf[start+1 .. i-1] */
            int len = (i < buflen && buf[i] == ')') ? i - start - 1
                                                     : buflen - start - 1;
            if (len <= 0 || len >= (int) sizeof(valCalc))
               return false;
            memcpy (valCalc, buf + start + 1, len);
            valCalc[len] = 0;
            bufptr = (i < buflen) ? i + 1 : buflen;
            nextToken();
         } else {
            nextToken();
         }
      } else
         return false;
   }

   if (ttype != CSS_TK_CHAR || tval[0] != ')')
      return false;
   nextToken();

   int vw = 800, vh = 600;
   if (html && html->bw) {
      dw::core::Layout *layout = (dw::core::Layout*)html->bw->render_layout;
      vw = layout->getWidthViewport ();
      vh = layout->getHeightViewport ();
      /* Before the layout is sized (viewportWidth == 0), fall back to a
       * desktop width so that max-width media queries do not all match and
       * hide content (e.g. Slashdot's nav-user span at max-width: 919px). */
      if (vw <= 100) vw = 1024;
      if (vh <= 100) vh = 768;
   }

   /* Range syntax evaluation: (width >= X), (height <= Y) etc. */
   if (rangeOp && (dStrAsciiCasecmp(feature, "width") == 0 ||
                   dStrAsciiCasecmp(feature, "height") == 0)) {
      float px = 0;
      bool ok = false;
      if (valCalc[0])
         ok = evalMediaCalcPx (html, valCalc, &px);
      else if (!valSym[0])
         ok = hasValue && mediaLengthPx (html, val, lentype, &px);
      /* keyword values with a range operator are invalid: ok stays false */
      if (ok) {
         int v = dStrAsciiCasecmp(feature, "width") == 0 ? vw : vh;
         switch (rangeOp) {
            case 1: r = v > px; break;
            case 2: r = v >= px; break;
            case 3: r = v < px; break;
            case 4: r = v <= px; break;
            case 5: r = v == (int) px; break;
         }
         DBG("DEBUG parseMediaExpression: range %s op=%d vw=%d vh=%d px=%f -> %d\n",
             feature, rangeOp, vw, vh, px, r);
      }
   } else if (dStrAsciiCasecmp(feature, "width") == 0 ||
       dStrAsciiCasecmp(feature, "min-width") == 0 ||
       dStrAsciiCasecmp(feature, "max-width") == 0) {
      float px;
      if (hasValue && mediaLengthPx (html, val, lentype, &px)) {
         if (dStrAsciiCasecmp(feature, "width") == 0)
            r = vw == (int)px;
         else if (dStrAsciiCasecmp(feature, "min-width") == 0)
            r = vw >= px;
         else
            r = vw <= px;
      }
   } else if (dStrAsciiCasecmp(feature, "height") == 0 ||
              dStrAsciiCasecmp(feature, "min-height") == 0 ||
              dStrAsciiCasecmp(feature, "max-height") == 0) {
      float px;
      if (hasValue && mediaLengthPx (html, val, lentype, &px)) {
         if (dStrAsciiCasecmp(feature, "height") == 0)
            r = vh == (int)px;
         else if (dStrAsciiCasecmp(feature, "min-height") == 0)
            r = vh >= px;
         else
            r = vh <= px;
      }
   } else if (dStrAsciiCasecmp(feature, "orientation") == 0) {
      if (hasValue && dStrAsciiCasecmp(valSym, "landscape") == 0)
         r = vw >= vh;
      else if (hasValue && dStrAsciiCasecmp(valSym, "portrait") == 0)
         r = vw < vh;
       } else if (dStrAsciiCasecmp(feature, "prefers-color-scheme") == 0) {
       /* Effective scheme: explicit user config > meta tag first value >
        * default (light). Only ONE scheme matches at a time. */
       int effective_cs = effectiveColorScheme(html);

       if (hasValue) {
         if (dStrAsciiCasecmp(valSym, "dark") == 0)
            r = (effective_cs == 2);
         else if (dStrAsciiCasecmp(valSym, "light") == 0)
            r = (effective_cs == 1);
         else
            r = false;
       } else {
         /* (prefers-color-scheme) without value: true if dark is preferred */
         r = (effective_cs == 2);
       }
   }
   /* Unknown features evaluate to false. */

   *result = r;
   return true;
}

/**
 * Parse a single media query: [only|not] media-type [and (expr)]* or
 * (expr) [and (expr)]*. Returns false on syntax errors.
 */
bool CssParser::parseMediaQuery (DilloHtml *html, bool *selected)
{
   bool negate = false;
   bool result = false;
   if (ttype == CSS_TK_SYMBOL && dStrAsciiCasecmp(tval, "only") == 0)
      nextToken();
   if (ttype == CSS_TK_SYMBOL && dStrAsciiCasecmp(tval, "not") == 0) {
      negate = true;
      nextToken();
   }

   if (ttype == CSS_TK_SYMBOL) {
      /* A media type; dillo renders to a screen medium. */
      result = dStrAsciiCasecmp(tval, "all") == 0 ||
               dStrAsciiCasecmp(tval, "screen") == 0;
      nextToken();
      while (ttype == CSS_TK_SYMBOL && dStrAsciiCasecmp(tval, "and") == 0) {
         bool expr;
         nextToken();
         if (!parseMediaExpression (html, &expr))
            return false;
         result = result && expr;
      }
   } else if (ttype == CSS_TK_CHAR && tval[0] == '(') {
      bool expr;
      if (!parseMediaExpression (html, &expr))
         return false;
      result = expr;
      while (ttype == CSS_TK_SYMBOL && dStrAsciiCasecmp(tval, "and") == 0) {
         nextToken();
         if (!parseMediaExpression (html, &expr))
            return false;
         result = result && expr;
      }
   } else
      return false;

   *selected = negate ? !result : result;
   return true;
}

/**
 * Parse a comma-separated list of media queries. Returns false on syntax
 * errors; otherwise *selected tells whether any query matched.
 */
bool CssParser::parseMediaList (DilloHtml *html, bool *selected)
{
   bool syntaxOK = false;

   *selected = false;
   while (true) {
      bool querySelected;
      if (!parseMediaQuery (html, &querySelected))
         return false;
      syntaxOK = true;
      if (querySelected)
         *selected = true;
      if (ttype == CSS_TK_CHAR && tval[0] == ',') {
         nextToken();
         continue;
      }
      break;
   }
   return syntaxOK;
}

void CssParser::parseImport(DilloHtml *html)
{
   char *urlStr = NULL;
   bool importSyntaxIsOK = false;
   bool mediaSyntaxIsOK = true;
   bool mediaIsSelected = true;

   nextToken();

   if (ttype == CSS_TK_SYMBOL &&
       dStrAsciiCasecmp(tval, "url") == 0)
      urlStr = parseUrl();
   else if (ttype == CSS_TK_STRING)
      urlStr = dStrdup (tval);

   nextToken();

   /* parse a comma-separated list of media */
   if (ttype == CSS_TK_SYMBOL ||
       (ttype == CSS_TK_CHAR && tval[0] == '(')) {
      if (!parseMediaList (html, &mediaIsSelected)) {
         mediaSyntaxIsOK = false;
         mediaIsSelected = false;
      } else {
         mediaSyntaxIsOK = true;
      }
   }

   if (mediaSyntaxIsOK &&
       ttype == CSS_TK_CHAR &&
       tval[0] == ';') {
      importSyntaxIsOK = true;
      nextToken();
   } else
      ignoreStatement();

   if (urlStr) {
      if (importSyntaxIsOK && mediaIsSelected) {
         MSG("CssParser::parseImport(): @import %s\n", urlStr);
         DilloUrl *url = a_Html_url_new (html, urlStr, a_Url_str(this->baseUrl),
                                         this->baseUrl ? 1 : 0);
         a_Html_load_stylesheet(html, url, sheetBase >> 16);
         a_Url_free(url);
      }
      dFree (urlStr);
   }
}

void CssParser::parseMedia(DilloHtml *html)
{
   bool mediaIsSelected;

   nextToken();

   DBG("DEBUG parseMedia: starting\n");

   /* parse a comma-separated list of media queries */
   if (!parseMediaList (html, &mediaIsSelected)) {
      ignoreStatement();
      return;
   }

   /* check that the syntax is OK so far */
   if (!(ttype == CSS_TK_CHAR &&
         tval[0] == '{')) {
      ignoreStatement();
      return;
   }

   /* parse/ignore the block as required */
   DBG("DEBUG parseMedia: mediaIsSelected=%d, ttype=%d, tval=%s\n", mediaIsSelected, ttype, tval ? tval : "NULL");
   if (mediaIsSelected) {
      nextToken();
      DBG("DEBUG parseMedia: after nextToken, ttype=%d, tval=%s\n", ttype, tval ? tval : "NULL");
      while (ttype != CSS_TK_END) {
         /* Check for the block's closing brace BEFORE parsing a
          * ruleset: parseRuleset() consumes its own '}', so with an
          * empty block (or right after a nested at-rule) the current
          * token can already be this block's '}'. Calling
          * parseRuleset() on it would eat the following ruleset. */
         if (ttype == CSS_TK_CHAR && tval[0] == '}') {
            nextToken();
            break;
         }
         if (ttype == CSS_TK_CHAR && tval[0] == '@') {
            /* Nested at-rules (e.g. @supports inside @media). */
            nextToken();
            if (ttype == CSS_TK_SYMBOL &&
                dStrAsciiCasecmp (tval, "media") == 0)
               parseMedia (html);
            else if (ttype == CSS_TK_SYMBOL &&
                     (dStrAsciiCasecmp (tval, "layer") == 0 ||
                      dStrAsciiCasecmp (tval, "supports") == 0))
               parseLenientBlock (html);
            else
               ignoreStatement ();
            continue;
         }
         parseRuleset();
      }
   } else {
      DBG("DEBUG parseMedia: ignoring block\n");
      ignoreBlock();
   }
}

const char * CssParser::propertyNameString(CssPropertyName name)
{
   if (name >= 0 && name < CSS_NUM_PARSED_PROPERTIES)
      return Css_property_info[name].symbol;
   return NULL;
}

void CssParser::ignoreBlock()
{
   int depth = 0;

   while (ttype != CSS_TK_END) {
      if (ttype == CSS_TK_CHAR) {
         if (tval[0] == '{') {
            depth++;
         } else if (tval[0] == '}') {
            depth--;
            if (depth == 0) {
               nextToken();
               return;
            }
         }
      }
      nextToken();
   }
}

void CssParser::ignoreStatement()
{
   while (ttype != CSS_TK_END) {
      if (ttype == CSS_TK_CHAR) {
         if (tval[0] == ';') {
            nextToken();
            return;
         } else if (tval[0] =='{') {
            ignoreBlock();
            return;
         }
      }
      nextToken();
   }
}

void CssParser::parseLenientBlock(DilloHtml *html)
{
   /* Skip the prelude (layer name list / supports condition) up to
    * '{' or ';'. Statement form (@layer a, b;) ends at ';'. Block
    * form: parse the contents as normal rules, applying them
    * unconditionally - layer ordering and supports conditions are
    * not evaluated (lenient). */
   nextToken (); // consume the at-rule name
   while (ttype != CSS_TK_END) {
      if (ttype == CSS_TK_CHAR && tval[0] == ';') {
         nextToken ();
         return;
      }
      if (ttype == CSS_TK_CHAR && tval[0] == '{') {
         nextToken ();
         while (ttype != CSS_TK_END) {
            /* Check for the block's closing brace BEFORE parsing a
             * ruleset: parseRuleset() consumes its own '}', so after a
             * nested at-rule (or an empty block) the current token can
             * already be this block's '}'. Calling parseRuleset() on it
             * would make it consume the brace and then eat the following
             * ruleset's declarations as error recovery. */
            if (ttype == CSS_TK_CHAR && tval[0] == '}') {
               nextToken ();
               return;
            }
            if (ttype == CSS_TK_CHAR && tval[0] == '@') {
               /* Nested at-rules (e.g. @media inside @layer). */
               nextToken ();
               if (ttype == CSS_TK_SYMBOL &&
                   dStrAsciiCasecmp (tval, "media") == 0)
                  parseMedia (html);
               else if (ttype == CSS_TK_SYMBOL &&
                        (dStrAsciiCasecmp (tval, "layer") == 0 ||
                         dStrAsciiCasecmp (tval, "supports") == 0))
                  parseLenientBlock (html);
               else
                  ignoreStatement ();
               continue;
            }
            parseRuleset ();
         }
         return;
      }
      nextToken ();
   }
}

void CssParser::parse(DilloHtml *html, const DilloUrl *baseUrl,
                      CssContext *context,
                      const char *buf,
                      int buflen, CssOrigin origin, int sheetOrder)
{
   /* Each style sheet gets its own range of cascade positions, according to
    * its order in the document, so that e.g. an inline <style> element always
    * wins over a <link> stylesheet that appears earlier in the document, no
    * matter when the remote sheet was actually loaded. */
   const int SHEET_STRIDE = 1 << 16;
   CssParser parser (context, origin, baseUrl, buf, buflen,
                     sheetOrder * SHEET_STRIDE);
   parser.html = html;
   bool importsAreAllowed = true;

   while (parser.ttype != CSS_TK_END) {
      if (parser.ttype == CSS_TK_CHAR &&
          parser.tval[0] == '@') {
         parser.nextToken();
         if (parser.ttype == CSS_TK_SYMBOL) {
            if (dStrAsciiCasecmp(parser.tval, "import") == 0 &&
                html != NULL &&
                importsAreAllowed) {
               parser.parseImport(html);
            } else if (dStrAsciiCasecmp(parser.tval, "media") == 0) {
               parser.parseMedia(html);
            } else if (dStrAsciiCasecmp(parser.tval, "layer") == 0 ||
                       dStrAsciiCasecmp(parser.tval, "supports") == 0) {
               parser.parseLenientBlock(html);
            } else {
               parser.ignoreStatement();
            }
         } else {
            parser.ignoreStatement();
         }
      } else {
         importsAreAllowed = false;
         parser.parseRuleset();
      }
   }
}

void CssParser::parseDeclarationBlock(const DilloUrl *baseUrl,
                                      const char *buf, int buflen,
                                      CssPropertyList *props,
                                      CssPropertyList *propsImortant)
{
   CssParser parser (NULL, CSS_ORIGIN_AUTHOR, baseUrl, buf, buflen, 0);

   parser.withinBlock = true;

   do
      parser.parseDeclaration(props, propsImortant);
   while (!(parser.ttype == CSS_TK_END ||
         (parser.ttype == CSS_TK_CHAR && parser.tval[0] == '}')));
}

void CssParser::parseShorthandDeclaration(const DilloUrl *baseUrl,
                                          const char *buf, int buflen,
                                          CssPropertyList *props,
                                          CssPropertyList *propsImortant)
{
   shorthandRawCapture = true;
   parseDeclarationBlock(baseUrl, buf, buflen, props, propsImortant);
   shorthandRawCapture = false;
}
