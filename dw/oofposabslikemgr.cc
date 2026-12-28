/*
 * Dillo Widget
 *
 * Copyright 2015 Sebastian Geerken <sgeerken@dillo.org>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "oofposabslikemgr.hh"
#include "../lout/msg.h"
#include <stdlib.h>
#include <string.h>

using namespace dw::core;
using namespace lout::misc;

namespace dw {

namespace oof {

/* Parse the translate() function of a raw CSS transform value and
 * return the offset in pixels. Supports "translate(tx)" and
 * "translate(tx, ty)" with px lengths and percentages (of the
 * widget's own size, refW/refH); other transform functions (rotate,
 * scale, matrix, translateX/Y, ...) are ignored. Returns true when a
 * translate() was found. This implements the classic centering trick
 * "top:50%; left:50%; transform:translate(-50%,-50%)" for out-of-flow
 * positioned widgets — without the compensating offset such widgets
 * land half outside their container (e.g. root.cz article images,
 * clipped away by the container's overflow:hidden). */
static bool parseTranslateOffset (const char *transform, int refW, int refH,
                                  int *tx, int *ty)
{
   *tx = *ty = 0;
   if (!transform)
      return false;
   const char *p = strstr (transform, "translate");
   if (!p)
      return false;
   p += strlen ("translate");
   /* translateX/Y are separate functions; only plain translate() */
   if (*p == 'X' || *p == 'Y' || *p == 'x' || *p == 'y')
      return false;
   while (*p == ' ')
      p++;
   if (*p != '(')
      return false;
   p++;

   int *out[2] = { tx, ty };
   int refs[2] = { refW, refH };
   for (int i = 0; i < 2; i++) {
      while (*p == ' ' || *p == ',')
         p++;
      if (*p == ')' || *p == '\0')
         break; /* no (more) arguments: ty stays 0 */
      char *end;
      double v = strtod (p, &end);
      if (end == p)
         return false; /* unparseable argument */
      p = end;
      if (p[0] == '%') {
         *out[i] = (int) (v * refs[i] / 100.0);
         p++;
      } else {
         /* px (or unitless zero); other units are treated as px */
         if (p[0] == 'p' && p[1] == 'x')
            p += 2;
         *out[i] = (int) v;
      }
   }
   return true;
}

OOFPosAbsLikeMgr::OOFPosAbsLikeMgr (OOFAwareWidget *container) :
   OOFPositionedMgr (container)
{
   DBG_OBJ_CREATE ("dw::oof::OOFPosAbsLikeMgr");
}

OOFPosAbsLikeMgr::~OOFPosAbsLikeMgr ()
{
   DBG_OBJ_DELETE ();
}

void OOFPosAbsLikeMgr::calcWidgetRefSize (Widget *widget, Requisition *size)
{
   size->width = size->ascent = size->descent = 0;
}

void OOFPosAbsLikeMgr::containingBlockRefSize (int *refWidth, int *refHeight)
{
   /* Per CSS 2.1 §10.1 the containing block of an absolutely positioned
    * element is the PADDING BOX of the nearest positioned ancestor.
    * Derive it from the container's own allocation (updated in
    * sizeAllocateStart). (getAvailWidth/getAvailHeight must not be used
    * here: they return the size the container's PARENT offers -- for
    * height typically the viewport height -- not the container's own
    * size, which misplaced e.g. bottom:0 children of short positioned
    * ancestors far below.) */
   *refWidth = max (containerAllocation.width - containerBoxDiffWidth (), 0);
   *refHeight = max (containerAllocation.ascent + containerAllocation.descent
                     - containerBoxDiffHeight (), 0);
}

void OOFPosAbsLikeMgr::sizeAllocateChildren ()
{
   DBG_OBJ_ENTER0 ("resize.oofm", 0, "sizeAllocateChildren");

   int refWidth, refHeight;
   containingBlockRefSize (&refWidth, &refHeight);

   for (int i = 0; i < children->size(); i++) {
      Child *child = children->get (i);

      int x, y, width, ascent, descent;
      calcPosAndSizeChildOfChild (child, refWidth, refHeight, &x, &y, &width,
                                  &ascent, &descent);

      /* x/y are relative to the container's padding box when left/right/
       * top/bottom are given, but relative to the container's allocation
       * when the static (generator) position is used; only the former
       * need the box offset added here. */
      int dummyL, dummyR, dummyT, dummyB;
      bool xAbs = getPosLeft (child->widget, refWidth, &dummyL) ||
                 getPosRight (child->widget, refWidth, &dummyR);
      bool yAbs = getPosTop (child->widget, refHeight, &dummyT) ||
                 getPosBottom (child->widget, refHeight, &dummyB);
      Allocation childAllocation;
      childAllocation.x = containerAllocation.x + x +
         (xAbs ? containerBoxOffsetX () : 0);
      childAllocation.y = containerAllocation.y + y +
         (yAbs ? containerBoxOffsetY () : 0);
      childAllocation.width = width;
      childAllocation.ascent = ascent;
      childAllocation.descent = descent;

      /* Apply a CSS transform: translate() offset (percentages refer
       * to the widget's own border box size). */
      int tx, ty;
      if (parseTranslateOffset (child->widget->getStyle ()->transform,
                                width, ascent + descent, &tx, &ty)) {
         childAllocation.x += tx;
         childAllocation.y += ty;
         _MSG_VERBOSE("OOFPosAbsLikeMgr: translate(%d,%d) applied to %s[%s]\n",
                      tx, ty, child->widget->getClassName (),
                      child->widget->getDebugLabel ());
      }

      _MSG_VERBOSE("OOFPosAbsLikeMgr::sizeAllocateChildren container %s[%s] alloc=%d,%d %dx%d+%d child %s[%s] -> x=%d y=%d w=%d h=%d+%d refW=%d refH=%d xAbs=%d yAbs=%d\n",
           container->getClassName (), container->getDebugLabel (),
           containerAllocation.x, containerAllocation.y,
           containerAllocation.width,
           containerAllocation.ascent, containerAllocation.descent,
           child->widget->getClassName (), child->widget->getDebugLabel (),
           childAllocation.x, childAllocation.y, width, ascent, descent,
           refWidth, refHeight, (int) xAbs, (int) yAbs);

      child->widget->sizeAllocate (&childAllocation);
   }
   
   DBG_OBJ_LEAVE ();
}

void OOFPosAbsLikeMgr::getSize (Requisition *containerReq, int *oofWidth,
                                int *oofHeight)
{
   DBG_OBJ_ENTER ("resize.oofm", 0, "getSize", "%d * (%d + %d)",
                  containerReq->width, containerReq->ascent,
                  containerReq->descent);

   *oofWidth = *oofHeight = 0;

   int refWidth = container->getAvailWidth (true);
   int refHeight = container->getAvailHeight (true);

   // During a sizeRequest, the container may not be allocated yet, so
   // the available size may be unknown (-1). Fall back to the container
   // requisition; the values computed here are transient and recalculated
   // when the container is allocated (assert in calcVPos... would abort).
   if (refWidth == -1)
      refWidth = containerReq->width;
   if (refHeight == -1)
      refHeight = containerReq->ascent + containerReq->descent;
   if (refWidth < 0)
      refWidth = 0;
   if (refHeight < 0)
      refHeight = 0;

   for (int i = 0; i < children->size(); i++) {
      Child *child = children->get(i);

      // Children whose position cannot be determined will be
      // considered later in sizeAllocateEnd.
      if (posXDefined (child) && posYDefined (child)) {
         int x, y, width, ascent, descent;
         calcPosAndSizeChildOfChild (child, refWidth, refHeight, &x, &y, &width,
                                     &ascent, &descent);
         *oofWidth = max (*oofWidth, x + width) + containerBoxDiffWidth ();
         *oofHeight =
            max (*oofHeight, y + ascent + descent) + containerBoxDiffHeight ();

         child->consideredForSize = true;
      } else
         child->consideredForSize = false;
   }      

   DBG_OBJ_LEAVE_VAL ("%d * %d", *oofWidth, *oofHeight);
}

void OOFPosAbsLikeMgr::getExtremes (Extremes *containerExtr, int *oofMinWidth,
                                    int *oofMaxWidth)
{
   DBG_OBJ_ENTER ("resize.oofm", 0, "getExtremes", "(%d / %d), ...",
                  containerExtr->minWidth, containerExtr->maxWidth);

   *oofMinWidth = *oofMaxWidth = 0;

   for (int i = 0; i < children->size(); i++) {
      Child *child = children->get(i);

      // Children whose position cannot be determined will be
      // considered later in sizeAllocateEnd.
      if (posXDefined (child)) {
         int x, width;
         Extremes childExtr;
         child->widget->getExtremes (&childExtr);
         
         // Here, we put the extremes of the container in relation to
         // the extremes of the child, as sizes are put in relation
         // for calculating the size. In one case, the allocation is
         // used: when neither "left" nor "right" is set, and so the
         // position told by the generator is used.
         //
         // If you look at the Textblock widget, you'll find that this
         // is always boxOffsetX(), and the horizontal position of a
         // textblock within its parent is also constant; so this is
         // not a problem.
         //
         // (TODO What about a table cell within a table?)

         calcHPosAndSizeChildOfChild (child, max (containerExtr->minWidth, 0),
                                      childExtr.minWidth, &x, &width);
         *oofMinWidth = max (*oofMinWidth, x + width);

         calcHPosAndSizeChildOfChild (child, max (containerExtr->maxWidth, 0),
                                      childExtr.maxWidth, &x, &width);
         *oofMaxWidth = max (*oofMaxWidth, x + width);

         child->consideredForExtremes = true;
      } else
         child->consideredForExtremes = false;
   }      

   *oofMinWidth += containerBoxDiffWidth ();
   *oofMaxWidth += containerBoxDiffWidth ();

   DBG_OBJ_MSGF ("resize.oofm", 0, "=> %d / %d", *oofMinWidth, *oofMaxWidth);
   DBG_OBJ_LEAVE ();
}

int OOFPosAbsLikeMgr::getAvailWidthOfChild (Widget *child, bool forceValue)
{
   DBG_OBJ_ENTER ("resize.oofm", 0,
                  "OOFPositionedMgr/getAvailWidthOfChild", "%p, %s",
                  child, forceValue ? "true" : "false");

   int width;

   if (child->getStyle()->width == style::LENGTH_AUTO &&
       child->getStyle()->minWidth == style::LENGTH_AUTO &&
       child->getStyle()->maxWidth == style::LENGTH_AUTO) {
      // TODO This should (perhaps?) only used when 'width' is undefined.
      // TODO Is "boxDiffWidth()" correct here?
      DBG_OBJ_MSG ("resize.oofm", 1, "no specification");
      if (forceValue) {
         int availWidth = container->getAvailWidth (true), left, right;

         // Regard undefined values as 0:
         if (!getPosLeft (child, availWidth, &left)) left = 0;
         if (!getPosRight (child, availWidth, &right)) right = 0;

         width = max (availWidth - containerBoxDiffWidth () - left - right, 0);
      } else
         width = -1;
   } else {
      if (forceValue) {
         int availWidth = container->getAvailWidth (true);
         /* During a sizeRequest the container may not be allocated yet, so
          * the available width may be unknown (-1); fall back to the
          * container's current allocation (like sizeAllocateChildren does),
          * so calcFinalWidth() never gets refWidth == -1 with a NULL
          * refWidget. */
         int refWidth = availWidth == -1 ?
            container->getAllocation ()->width :
            availWidth - containerBoxDiffWidth ();
         child->calcFinalWidth (child->getStyle(), refWidth, NULL,
                                0, true, &width);
      } else
         width = -1;
   }

   if (width != -1)
      width = max (width, child->getMinWidth (NULL, forceValue));

   DBG_OBJ_MSGF ("resize.oofm", 1, "=> %d", width);
   DBG_OBJ_LEAVE ();

   return width;  
}

int OOFPosAbsLikeMgr::getAvailHeightOfChild (Widget *child, bool forceValue)
{
   DBG_OBJ_ENTER ("resize.oofm", 0,
                  "OOFPositionedMgr/getAvailHeightOfChild", "%p, %s",
                  child, forceValue ? "true" : "false");

   int height;

   if (child->getStyle()->height == style::LENGTH_AUTO &&
       child->getStyle()->minHeight == style::LENGTH_AUTO &&
       child->getStyle()->maxHeight == style::LENGTH_AUTO) {
      // TODO This should (perhaps?) only used when 'height' is undefined.
      // TODO Is "boxDiffHeight()" correct here?
      DBG_OBJ_MSG ("resize.oofm", 1, "no specification");
      if (forceValue) {
         int availHeight = container->getAvailHeight (true), top, bottom;

         // Regard undefined values as 0:
         if (!getPosTop (child, availHeight, &top)) top = 0;
         if (!getPosBottom (child, availHeight, &bottom)) bottom = 0;

         height =
            max (availHeight - containerBoxDiffHeight () - top - bottom, 0);
      } else
         height = -1;
   } else {
      if (forceValue) {
         int availHeight = container->getAvailHeight (true);
         height = child->calcHeight (child->getStyle()->height, true,
                                     availHeight - containerBoxDiffHeight (),
                                     NULL, true);
      } else
         height = -1;
   }

   DBG_OBJ_MSGF ("resize.oofm", 1, "=> %d", height);
   DBG_OBJ_LEAVE ();

   return height;  
}

bool OOFPosAbsLikeMgr::posXAbsolute (Child *child)
{
   DBG_OBJ_ENTER ("resize.oofm", 0, "posXAbsolute", "[%p]", child->widget);
   bool b =
      (style::isAbsLength (child->widget->getStyle()->left) ||
       style::isPerLength (child->widget->getStyle()->left)) &&
      (style::isAbsLength (child->widget->getStyle()->right) ||
       style::isPerLength (child->widget->getStyle()->right));
   DBG_OBJ_LEAVE_VAL ("%s", boolToStr (b));
   return b;
}

bool OOFPosAbsLikeMgr::posYAbsolute (Child *child)
{
   DBG_OBJ_ENTER ("resize.oofm", 0, "posYAbsolute", "[%p]", child->widget);
   bool b =
      (style::isAbsLength (child->widget->getStyle()->top) ||
       style::isPerLength (child->widget->getStyle()->top)) &&
      (style::isAbsLength (child->widget->getStyle()->bottom) ||
       style::isPerLength (child->widget->getStyle()->bottom));
   DBG_OBJ_LEAVE_VAL ("%s", boolToStr (b));
   return b;
}

int OOFPosAbsLikeMgr::calcLimitedLength (style::Length cssValue,
                                         int refLength)
{
   if (style::isAbsLength (cssValue))
      return style::absLengthVal (cssValue);
   else if (style::isPerLength (cssValue))
      return style::multiplyWithPerLength (refLength, cssValue);
   else
      // LENGTH_AUTO or undefined:
      return -1;
}

void OOFPosAbsLikeMgr::calcPosAndSizeChildOfChild (Child *child, int refWidth,
                                                   int refHeight, int *xPtr,
                                                   int *yPtr, int *widthPtr,
                                                   int *ascentPtr,
                                                   int *descentPtr)
{
   // *xPtr and *yPtr refer to reference area; caller must adjust them.

   DBG_OBJ_ENTER ("resize.oofm", 0, "calcPosAndSizeChildOfChild",
                  "[%p], %d, %d, ...", child->widget, refWidth, refHeight);

   // TODO (i) Consider {min|max}-{width|height}. (ii) Height is always
   // apportioned to descent (ascent is preserved), which makes sense
   // when the children are textblocks. (iii) Consider minimal width
   // (getMinWidth)?

   Requisition childRequisition;
   child->widget->sizeRequest (&childRequisition);

   calcHPosAndSizeChildOfChild (child, refWidth, childRequisition.width,
                                xPtr, widthPtr);
   calcVPosAndSizeChildOfChild (child, refHeight, childRequisition.ascent,
                                childRequisition.descent, yPtr, ascentPtr,
                                descentPtr);

   DBG_OBJ_LEAVE ();
}

void OOFPosAbsLikeMgr::calcHPosAndSizeChildOfChild (Child *child, int refWidth,
                                                    int origChildWidth,
                                                    int *xPtr, int *widthPtr)
{
   if (refWidth == -1 && (xPtr != NULL || widthPtr != NULL)) {
      /* Can happen with malformed CSS while the containing block is still
       * being measured; warn loudly and use 0 instead of aborting. */
      _MSG_CRIT ("calcHPosAndSizeChildOfChild: refWidth unknown (-1) for "
                 "child %p, using 0", (void*) child->widget);
      refWidth = 0;
   }

   int width;
   bool widthDefined;
   /* The allocation is the margin box. box-sizing: border-box means the
    * specified width covers content + padding + border, but NOT margins,
    * so for border-box only padding/border must be subtracted from
    * boxDiffWidth() — margins (and extra space) still have to be added.
    * (Previously 0 was added for border-box, dropping the margins, which
    * made e.g. absolutely positioned 1px boxes with negative margins get
    * a positive allocation and draw their overflow:hidden content
    * unclipped.) */
   int boxAdd = child->widget->boxDiffWidth ();
   if (child->widget->getStyle()->boxSizing == style::BOX_SIZING_BORDER_BOX)
      boxAdd -= child->widget->getStyle()->padding.left +
                child->widget->getStyle()->padding.right +
                child->widget->getStyle()->borderWidth.left +
                child->widget->getStyle()->borderWidth.right;
   if (style::isAbsLength (child->widget->getStyle()->width)) {
      DBG_OBJ_MSGF ("resize.oofm", 1, "absolute width: %dpx",
                    style::absLengthVal (child->widget->getStyle()->width));
      width = style::absLengthVal (child->widget->getStyle()->width)
         + boxAdd;
      widthDefined = true;
   } else if (style::isPerLength (child->widget->getStyle()->width)) {
      DBG_OBJ_MSGF ("resize.oofm", 1, "percentage width: %g%%",
                    100 * style::perLengthVal_useThisOnlyForDebugging
                             (child->widget->getStyle()->width));
      width = style::multiplyWithPerLength (refWidth,
                                             child->widget->getStyle()->width)
         + boxAdd;
      widthDefined = true;
   } else {
      DBG_OBJ_MSG ("resize.oofm", 1, "width not specified");
      width = origChildWidth;
      widthDefined = false;
   }

   // Apply min-/max-width (CSS 10.4). If min-width > max-width,
   // min-width wins, which is achieved by applying max-width first.
   {
      int boxDiffW = child->widget->boxDiffWidth ();
      int contentWidth = width - boxDiffW;
      int maxW = calcLimitedLength (child->widget->getStyle()->maxWidth,
                                    refWidth);
      int minW = calcLimitedLength (child->widget->getStyle()->minWidth,
                                    refWidth);
      if (maxW != -1 && contentWidth > maxW)
         contentWidth = maxW;
      if (minW != -1 && contentWidth < minW)
         contentWidth = minW;
      width = contentWidth + boxDiffW;
   }

   int left, right;
   bool leftDefined = getPosLeft (child->widget, refWidth, &left),
      rightDefined = getPosRight (child->widget, refWidth, &right);
   DBG_OBJ_MSGF ("resize.oofm", 1,
                 "=> left = %d, right = %d, width = %d (defined: %s)",
                 left, right, width, widthDefined ? "true" : "false");

   if (xPtr) {
      if (!leftDefined && !rightDefined)
         *xPtr = generatorPosX (child) + child->x;
      else {
         if (!leftDefined && rightDefined)
            *xPtr = refWidth - width - right;
         else if (leftDefined && !rightDefined)
            *xPtr = left;
         else {
            *xPtr = left;
            if (!widthDefined) {
               width = refWidth - left - right;
               DBG_OBJ_MSGF ("resize.oofm", 0, "=> width (corrected) = %d",
                             width);
            }
         }
      }

      DBG_OBJ_MSGF ("resize.oofm", 0, "=> x = %d", *xPtr);
   }

   if (widthPtr)
      *widthPtr = width;
}

void OOFPosAbsLikeMgr::calcVPosAndSizeChildOfChild (Child *child, int refHeight,
                                                    int origChildAscent,
                                                    int origChildDescent,
                                                    int *yPtr, int *ascentPtr,
                                                    int *descentPtr)
{
   if (refHeight == -1 &&
       (yPtr != NULL || ascentPtr != NULL || descentPtr != NULL)) {
      /* Can happen with malformed CSS while the containing block is still
       * being measured (idnes.cz); warn loudly and use 0 instead of
       * aborting. */
      _MSG_CRIT ("calcVPosAndSizeChildOfChild: refHeight unknown (-1) for "
                 "child %p, using 0", (void*) child->widget);
      refHeight = 0;
   }

   int ascent = origChildAscent, descent = origChildDescent;
   bool heightDefined;

   int boxAddH = child->widget->boxDiffHeight ();
   if (child->widget->getStyle()->boxSizing == style::BOX_SIZING_BORDER_BOX)
      /* see calcHPosAndSizeChildOfChild(): only padding/border are
       * covered by the specified height, margins still have to be added
       * to reach the margin box. */
      boxAddH -= child->widget->getStyle()->padding.top +
                 child->widget->getStyle()->padding.bottom +
                 child->widget->getStyle()->borderWidth.top +
                 child->widget->getStyle()->borderWidth.bottom;
   if (style::isAbsLength (child->widget->getStyle()->height)) {
      DBG_OBJ_MSGF ("resize.oofm", 1, "absolute height: %dpx",
                    style::absLengthVal (child->widget->getStyle()->height));
      int height = style::absLengthVal (child->widget->getStyle()->height)
         + boxAddH;
      splitHeightPreserveAscent (height, &ascent, &descent);
      heightDefined = true;
   } else if (style::isPerLength (child->widget->getStyle()->height)) {
      DBG_OBJ_MSGF ("resize.oofm", 1, "percentage height: %g%%",
                    100 * style::perLengthVal_useThisOnlyForDebugging
                             (child->widget->getStyle()->height));
      int height =
         style::multiplyWithPerLength (refHeight,
                                       child->widget->getStyle()->height)
         + boxAddH;
      splitHeightPreserveAscent (height, &ascent, &descent);
      heightDefined = true;
   } else {
      DBG_OBJ_MSG ("resize.oofm", 1, "height not specified");
      heightDefined = false;
   }

   int top, bottom;
   bool topDefined = getPosTop (child->widget, refHeight, &top),
      bottomDefined = getPosBottom (child->widget, refHeight, &bottom);
   DBG_OBJ_MSGF ("resize.oofm", 1,
                 "=> top = %d, bottom = %d, height = %d + %d (defined: %s)",
                 top, bottom, ascent, descent,
                 heightDefined ? "true" : "false");

   if (yPtr) {
      if (!topDefined && !bottomDefined)
         *yPtr = generatorPosY (child) + child->y;
      else {
         if (!topDefined && bottomDefined)
            *yPtr = refHeight - (ascent + descent) - bottom;
         else if (topDefined && !bottomDefined)
            *yPtr = top;
         else {
            *yPtr = top;
            if (!heightDefined) {
               int height = refHeight - top - bottom;
               splitHeightPreserveAscent (height, &ascent, &descent);
               DBG_OBJ_MSGF ("resize.oofm", 0,
                             "=> ascent + descent (corrected) = %d + %d",
                             ascent, descent);
            }
         }
      }

      DBG_OBJ_MSGF ("resize.oofm", 0, "=> y = %d", *yPtr);
   }

   // Apply min-/max-height (CSS 10.7). If min-height > max-height,
   // min-height wins (max-height is ignored), achieved by applying
   // max-height first.
   {
      int boxDiffH = child->widget->boxDiffHeight ();
      int contentH = ascent + descent - boxDiffH;
      int maxH = calcLimitedLength (child->widget->getStyle()->maxHeight,
                                    refHeight);
      int minH = calcLimitedLength (child->widget->getStyle()->minHeight,
                                    refHeight);
      if (maxH != -1 && contentH > maxH)
         contentH = maxH;
      if (minH != -1 && contentH < minH)
         contentH = minH;
      splitHeightPreserveAscent (contentH + boxDiffH, &ascent, &descent);
   }

   if (ascentPtr)
      *ascentPtr = ascent;
   if (descentPtr)
      *descentPtr = descent;
}

} // namespace oof

} // namespace dw
