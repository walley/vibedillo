/*
 * Dillo Widget
 *
 * dw::Flex — CSS flex container (display: flex / inline-flex).
 *
 * Implements the single-level CSS Flexible Box Layout algorithm:
 * flex-direction (row/column + reverse), flex-wrap (nowrap/wrap/
 * wrap-reverse), flex-grow/flex-shrink/flex-basis with the automatic
 * content-based minimum size, justify-content, align-items/align-self/
 * align-content (incl. stretch and approximate baseline), order, and
 * gap/row-gap/column-gap.
 */

#include "flex.hh"
#include "core.hh"
#include "../lout/msg.h"
#include "../lout/debug.hh"

#include <limits.h>

using namespace lout;

namespace dw {

using namespace core::style;

int Flex::CLASS_ID = -1;

/* ------------------------------------------------------------------ */
/* Iterator                                                            */
/* ------------------------------------------------------------------ */

Flex::FlexIterator::FlexIterator (Flex *flex, core::Content::Type mask,
                                  bool atEnd):
   OOFAwareWidgetIterator (flex, mask, atEnd, flex->items->size ())
{
}

object::Object *Flex::FlexIterator::clone ()
{
   FlexIterator *it =
      new FlexIterator ((Flex*)getWidget (), getMask (), false);
   cloneValues (it);
   return it;
}

void Flex::FlexIterator::highlight (int start, int end,
                                    core::HighlightLayer layer)
{
   if (!inFlow ())
      highlightOOF (start, end, layer);
}

void Flex::FlexIterator::unhighlight (int direction,
                                      core::HighlightLayer layer)
{
   if (!inFlow ())
      unhighlightOOF (direction, layer);
}

void Flex::FlexIterator::getAllocation (int start, int end,
                                        core::Allocation *allocation)
{
   if (!inFlow ())
      getAllocationOOF (start, end, allocation);
}

int Flex::FlexIterator::numContentsInFlow ()
{
   return ((Flex*)getWidget ())->items->size ();
}

void Flex::FlexIterator::getContentInFlow (int index, core::Content *content)
{
   Flex *flex = (Flex*)getWidget ();
   content->type = core::Content::WIDGET_IN_FLOW;
   content->widget = flex->items->get (index)->widget;
}

/* ------------------------------------------------------------------ */
/* Construction / destruction                                          */
/* ------------------------------------------------------------------ */

Flex::Flex ()
{
   DBG_OBJ_CREATE ("dw::Flex");
   registerName ("dw::Flex", &CLASS_ID);

   items = new misc::SimpleVector<Item*> (8);
   layout = new misc::SimpleVector<ItemLayout> (8);
   oofRefs = new misc::SimpleVector<core::WidgetReference*> (4);
   itemFinalMain = new misc::SimpleVector<int> (8);
   calcContentMain = calcContentCross = 0;
}

Flex::~Flex ()
{
   for (int i = 0; i < items->size (); i++)
      delete items->get (i);
   delete items;
   delete layout;

   for (int i = 0; i < oofRefs->size (); i++)
      delete oofRefs->get (i);
   delete oofRefs;
   delete itemFinalMain;

   DBG_OBJ_DELETE ();
}

void Flex::add (core::Widget *widget)
{
   DBG_OBJ_ENTER ("construct.widget", 0, "add", "%p", widget);

   widget->parentRef = -1;

   initOutOfFlowMgrs ();

   if (testWidgetOutOfFlow (widget)) {
      int oofmIndex = getOOFMIndex (widget);
      widget->setParent (oofContainer[oofmIndex]);
      widget->setGenerator (this);
      oof::OutOfFlowMgr *oofm = searchOutOfFlowMgr (oofmIndex);
      int oofmSubRef = oofm->addWidgetOOF (widget, this, items->size ());
      widget->parentRef = makeParentRefOOF (oofmIndex, oofmSubRef);
      _MSG("Flex::add OOF %s[%s]: child %s[%s] oofmIndex=%d oofmSubRef=%d pos=%d\n",
           getClassName (), getDebugLabel (),
           widget->getClassName (), widget->getDebugLabel (),
           oofmIndex, oofmSubRef,
           widget->getStyle () ? (int) widget->getStyle ()->position : -1);

      /* Give the OOF widget a WidgetReference (as Textblock does for
       * WIDGET_OOF_REF words), so that e.g. OOFFloatsMgr::updateGenerators
       * can notify this container when the widget's size changes. */
      core::WidgetReference *wref = new core::WidgetReference (widget);
      wref->parentRef = widget->parentRef;
      widget->setWidgetReference (wref);
      oofRefs->increase ();
      oofRefs->set (oofRefs->size () - 1, wref);
   } else {
      Item *item = new Item ();
      item->widget = widget;
      item->order = widget->getStyle () ? widget->getStyle ()->order : 0;
      items->increase ();
      items->set (items->size () - 1, item);
      widget->parentRef = makeParentRefInFlow (items->size () - 1);
      widget->setParent (this);
      _MSG("Flex::add %s[%s]: item #%d %s[%s] order=%d\n",
           getClassName (), getDebugLabel (), items->size () - 1,
           widget->getClassName (), widget->getDebugLabel (), item->order);
   }

   queueResize (0, true);

   DBG_OBJ_LEAVE ();
}

void Flex::removeChild (core::Widget *widget)
{
   for (int i = 0; i < items->size (); i++) {
      if (items->get (i)->widget == widget) {
         delete items->get (i);
         for (int j = i; j < items->size () - 1; j++)
            items->set (j, items->get (j + 1));
         items->setSize (items->size () - 1);
         for (int j = i; j < items->size (); j++)
            items->get (j)->widget->parentRef = makeParentRefInFlow (j);
         queueResize (0, true);
         return;
      }
   }

   /* Out-of-flow child: drop its WidgetReference. (Normally OOF children
    * are removed through the OOF container, but handle this here too.) */
   for (int i = 0; i < oofRefs->size (); i++) {
      if (oofRefs->get (i)->widget == widget) {
         widget->setWidgetReference (NULL);
         delete oofRefs->get (i);
         for (int j = i; j < oofRefs->size () - 1; j++)
            oofRefs->set (j, oofRefs->get (j + 1));
         oofRefs->setSize (oofRefs->size () - 1);
         queueResize (0, true);
         return;
      }
   }
}

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

/* Resolve a dw Length to px. Percentages resolve against "base"
 * (0 when unknown). Sets *isAuto for LENGTH_AUTO. */
int Flex::resolveLen (core::style::Length l, int base, bool *isAuto)
{
   if (l == core::style::LENGTH_AUTO) {
      if (isAuto)
         *isAuto = true;
      return 0;
   }
   if (isAuto)
      *isAuto = false;
   if (core::style::isAbsLength (l))
      return core::style::absLengthVal (l);
   if (core::style::isPerLength (l))
      return base > 0 ? core::style::multiplyWithPerLength (base, l) : 0;
   return 0;
}

/* Resolve an item's cross-size property (height for row direction,
 * width for column). Percentages against an indefinite container cross
 * size count as auto: only *definite* sizes override the content size
 * (CSS Flexbox §9.8). */
int Flex::resolveCrossLen (core::style::Length l, int crossSize,
                           bool crossDefinite, bool *isAuto)
{
   /* A percentage cross size resolves only against a DEFINITE container
    * cross size (CSS Flexbox §9.8); against an indefinite
    * (content-derived) one it computes to auto. */
   if (core::style::isPerLength (l) && !crossDefinite) {
      if (isAuto)
         *isAuto = true;
      return 0;
   }
   return resolveLen (l, crossSize > 0 ? crossSize : 0, isAuto);
}

/* ------------------------------------------------------------------ */
/* Layout                                                              */
/* ------------------------------------------------------------------ */

/* Per-item working data for one layout pass. */
struct FlexCtx {
   core::Widget *widget;
   core::style::Style *st;
   int ml, mr, mt, mb;       /* margins */
   bool autoMStart, autoMEnd;/* auto margins on the main axis */
   int baseMain;             /* hypothetical main size (border box) */
   int minMain, maxMain;     /* main size limits (border box) */
   int hypCross;             /* hypothetical cross size (border box) */
   bool autoCross;           /* cross-size property computes to auto */
   int main, cross;          /* final sizes (border box) */
   int reqAscent, reqDescent;/* content requisition height parts */
   bool frozen;
   int line;                 /* line index */
   int mainPos, crossPos;    /* border box position rel. to content origin */
   float grow, shrink;
};

void Flex::calcLayout (int contentWidth, int contentHeight, bool forRequest)
{
   layout->setSize (0);
   itemFinalMain->setSize (0);   /* cleared: measure items wide first */

   core::style::Style *st = getStyle ();
   int dir = st ? st->flexDirection : (int) FLEX_DIRECTION_ROW;
   bool row = (dir == FLEX_DIRECTION_ROW || dir == FLEX_DIRECTION_ROW_REVERSE);
   bool rev = (dir == FLEX_DIRECTION_ROW_REVERSE ||
               dir == FLEX_DIRECTION_COLUMN_REVERSE);
   bool wrap = st && st->flexWrap != FLEX_WRAP_NOWRAP;
   bool wrapRev = st && st->flexWrap == FLEX_WRAP_WRAP_REVERSE;

   int mainSize = row ? contentWidth : contentHeight;   /* -1 = unknown */
   int crossSize = row ? contentHeight : contentWidth;

   /* Whether the container's cross size is definite, and the base for
    * resolving item percentages against it. For row direction the cross
    * size is the height: it is definite only when the container's own
    * style sets an absolute height — a content-derived (auto) height
    * stays indefinite even once allocated, so item percentage heights
    * compute to auto instead of resolving against the allocated pixels
    * (they used to, making e.g. height:50% items size to half the
    * content height and skip stretching). For column direction the cross
    * size is the width, which block-level containers always receive from
    * the available width, so the previous crossSize > 0 heuristic stays. */
   bool crossDefinite = row
      ? (st && core::style::isAbsLength (st->height))
      : (crossSize > 0);
   int crossBase = crossSize;
   if (row && crossDefinite && crossBase < 0)
      crossBase = core::style::absLengthVal (st->height);

   int gapMain = resolveLen (row ? st->gapColumn : st->gapRow,
                             mainSize > 0 ? mainSize : 0, NULL);
   int gapCross = resolveLen (row ? st->gapRow : st->gapColumn,
                              crossSize > 0 ? crossSize : 0, NULL);
   if (gapMain < 0) gapMain = 0;
   if (gapCross < 0) gapCross = 0;

   int n = items->size ();

   _MSG("Flex::calcLayout %s[%s] content %dx%d (request=%d) dir=%d wrap=%d rev=%d gap=%d/%d items=%d\n",
        getClassName (), getDebugLabel (), contentWidth, contentHeight,
        (int) forRequest, dir, (int) wrap, (int) rev, gapMain, gapCross, n);

   /* Gather per-item data; sort by "order" (stable). */
   misc::SimpleVector<FlexCtx> ctxs;
   ctxs.setSize (n);
   misc::SimpleVector<int> idx;
   idx.setSize (n);
   for (int i = 0; i < n; i++)
      idx.set (i, i);
   /* insertion sort by order (stable, n is small) */
   for (int i = 1; i < n; i++) {
      int v = idx.get (i);
      int o = items->get (v)->widget->getStyle () ?
              items->get (v)->widget->getStyle ()->order : 0;
      int j = i - 1;
      while (j >= 0) {
         int oj = items->get (idx.get (j))->widget->getStyle () ?
                  items->get (idx.get (j))->widget->getStyle ()->order : 0;
         if (oj <= o)
            break;
         idx.set (j + 1, idx.get (j));
         j--;
      }
      idx.set (j + 1, v);
   }

   for (int k = 0; k < n; k++) {
      int i = idx.get (k);
      FlexCtx *c = ctxs.getRef (i);
      core::Widget *w = items->get (i)->widget;
      c->widget = w;
      c->st = w->getStyle ();
      c->frozen = false;
      c->line = -1;
      c->mainPos = c->crossPos = 0;

      core::Requisition req;
      core::Extremes ext;
      w->sizeRequest (&req);
      w->getExtremes (&ext);
      c->reqAscent = req.ascent;
      c->reqDescent = req.descent;

      c->ml = c->st->margin.left;
      c->mr = c->st->margin.right;
      c->mt = c->st->margin.top;
      c->mb = c->st->margin.bottom;
      c->autoMStart = row ? c->st->marginLeftAuto : false;
      c->autoMEnd = row ? c->st->marginRightAuto : false;
      c->grow = c->st->flexGrow;
      c->shrink = c->st->flexShrink;

      int mainMargins = row ? c->ml + c->mr : c->mt + c->mb;
      int crossMargins = row ? c->mt + c->mb : c->ml + c->mr;

      /* hypothetical main size: flex-basis, else main size property,
       * else content size */
      bool basisAuto = false;
      int basis = resolveLen (c->st->flexBasis, mainSize > 0 ? mainSize : 0,
                              &basisAuto);
      /* NB: main/cross sizes are kept as *border box* sizes here (CSS
       * semantics); margins are added where outer sizes are needed
       * (space accounting, positions) and when building the widget
       * allocation (dillo allocations are margin boxes). ext.maxWidth and
       * req.width include margins (boxDiffWidth), so subtract them. */
      if (!basisAuto && !c->st->flexBasisContent) {
         c->baseMain = basis;
      } else {
         bool autoMain = false;
         int specMain = row ?
            resolveLen (c->st->width, mainSize > 0 ? mainSize : 0, &autoMain) :
            resolveLen (c->st->height, mainSize > 0 ? mainSize : 0, &autoMain);
         if (!autoMain)
            c->baseMain = specMain;
         else
            /* flex-basis:auto falls back to the content size, which for
             * the main axis is the *max-content* size (ext.maxWidth),
             * not the (possibly wrapped) requisition width. */
            c->baseMain = row ? ext.maxWidth - mainMargins
                              : req.ascent + req.descent;
      }

      /* Automatic minimum main size (content-based). NB: use the
       * *intrinsic* extremes here — ext.minWidth is already corrected by
       * the specified width, but per CSS a flex item may shrink below its
       * specified width down to its min-content size. The specified
       * min-width/min-height still raises the floor.
       * Per CSS Flexbox §4.5, the content-based automatic minimum size
       * only applies to items whose computed overflow is "visible";
       * for scroll containers (overflow: hidden/scroll/auto) the
       * automatic minimum size is zero, so e.g. a width:0;
       * overflow:hidden item actually collapses. */
      int contentMin = row ? ext.minWidthIntrinsic - mainMargins : 0;
      if (contentMin < 0)
         contentMin = 0;
      if (c->st->overflow != core::style::OVERFLOW_VISIBLE)
         contentMin = 0;
      bool autoMinProp = false;
      int specMin = row ?
         resolveLen (c->st->minWidth, mainSize > 0 ? mainSize : 0, &autoMinProp) :
         resolveLen (c->st->minHeight, mainSize > 0 ? mainSize : 0, &autoMinProp);
      c->minMain = contentMin;
      if (!autoMinProp && specMin > c->minMain)
         c->minMain = specMin;
      bool autoMaxProp = false;
      int specMax = row ?
         resolveLen (c->st->maxWidth, mainSize > 0 ? mainSize : 0, &autoMaxProp) :
         resolveLen (c->st->maxHeight, mainSize > 0 ? mainSize : 0, &autoMaxProp);
      c->maxMain = autoMaxProp ? INT_MAX : specMax;
      if (c->minMain > c->maxMain)
         c->minMain = c->maxMain;
      c->baseMain = misc::min (misc::max (c->baseMain, c->minMain),
                               c->maxMain);

      /* hypothetical cross size: cross size property, else content */
      int specCross = row ?
         resolveCrossLen (c->st->height, crossBase, crossDefinite,
                          &c->autoCross) :
         resolveCrossLen (c->st->width, crossBase, crossDefinite,
                          &c->autoCross);
      c->hypCross = c->autoCross ? (row ? req.ascent + req.descent
                                         : req.width - crossMargins)
                                 : specCross;

      /* For column direction the cross axis is horizontal: clamp the
       * item's border-box width to the container's content width minus
       * margins, else a block item (which measures at the full available
       * width) would overflow the container on the right. */
      if (!row && crossSize >= 0) {
         int maxCross = crossSize - crossMargins;
         if (maxCross < 0)
            maxCross = 0;
         if (c->hypCross > maxCross)
            c->hypCross = maxCross;
      }

      c->main = c->baseMain;
      c->cross = c->hypCross;
      (void) mainMargins;
      (void) crossMargins;

      _MSG_VERBOSE("  flex item %s[%s] req=%dx(%d+%d) ext.min=%d/%d baseMain=%d minMain=%d maxMain=%d grow=%g shrink=%g basis=%d(%s)\n",
           w->getClassName (), w->getDebugLabel (), req.width, req.ascent,
           req.descent, ext.minWidth, ext.minWidthIntrinsic, c->baseMain,
           c->minMain, c->maxMain, c->grow, c->shrink, c->baseMain,
           basisAuto ? (c->st->flexBasisContent ? "content" : "auto") : "set");

   }

   /* --- line breaking (main axis) --- */
   misc::SimpleVector< misc::SimpleVector<int>* > lines;
   if (!wrap || mainSize < 0) {
      misc::SimpleVector<int> *line = new misc::SimpleVector<int> (n);
      for (int k = 0; k < n; k++)
         line->increase (), line->set (line->size () - 1, idx.get (k));
      lines.increase ();
      lines.set (0, line);
   } else {
      misc::SimpleVector<int> *line = new misc::SimpleVector<int> (8);
      int curSum = 0;
      for (int k = 0; k < n; k++) {
         int i = idx.get (k);
         FlexCtx *c = ctxs.getRef (i);
         int om = c->baseMain + (row ? c->ml + c->mr : c->mt + c->mb);
         if (line->size () > 0 && curSum + gapMain + om > mainSize) {
            lines.increase ();
            lines.set (lines.size () - 1, line);
            line = new misc::SimpleVector<int> (8);
            curSum = 0;
         }
         line->increase ();
         line->set (line->size () - 1, i);
         curSum += (line->size () > 1 ? gapMain : 0) + om;
      }
      if (line->size () > 0) {
         lines.increase ();
         lines.set (lines.size () - 1, line);
      } else
         delete line;
   }

   for (int li = 0; li < lines.size (); li++)
      _MSG_VERBOSE("  flex line %d: %d items\n", li, lines.get (li)->size ());

   /* --- per-line: free space distribution (grow/shrink) --- */
   misc::SimpleVector<int> lineCross;
   lineCross.setSize (lines.size ());
   if ((row && mainSize >= 0) || (!row && crossSize >= 0)) {
      itemFinalMain->setSize (n);
      for (int i = 0; i < n; i++)
         itemFinalMain->set (i, -1);
   }

   for (int li = 0; li < lines.size (); li++) {
      misc::SimpleVector<int> *line = lines.get (li);
      int cnt = line->size ();

      for (int pass = 0; pass <= cnt + 1; pass++) {
         int sumOuter = gapMain * (cnt - 1);
         float sumGrow = 0, sumScaledShrink = 0;
         for (int j = 0; j < cnt; j++) {
            FlexCtx *c = ctxs.getRef (line->get (j));
            sumOuter += c->main + (row ? c->ml + c->mr : c->mt + c->mb);
            if (!c->frozen) {
               sumGrow += c->grow;
               sumScaledShrink += c->shrink * c->baseMain;
            }
         }
         int free = mainSize >= 0 ? mainSize - sumOuter : 0;
         bool anyFrozen = false, changed = false;

         _MSG_VERBOSE("  flex line %d pass %d: free=%d sumGrow=%g sumScaledShrink=%g\n",
              li, pass, free, sumGrow, sumScaledShrink);

         if (free > 0 && sumGrow > 0) {
            for (int j = 0; j < cnt; j++) {
               FlexCtx *c = ctxs.getRef (line->get (j));
               if (c->frozen)
                  continue;
               int target = c->main +
                  (int) (free * c->grow / sumGrow);
               if (target > c->maxMain) {
                  c->main = c->maxMain;
                  c->frozen = true;
                  anyFrozen = true;
               } else if (target < c->minMain) {
                  c->main = c->minMain;
                  c->frozen = true;
                  anyFrozen = true;
               } else {
                  c->main = target;
                  changed = true;
               }
               _MSG_VERBOSE("    flex grow item %s[%s] main %d -> %d%s\n",
                    c->widget->getClassName (), c->widget->getDebugLabel (),
                    c->baseMain, c->main, c->frozen ? " (frozen)" : "");
            }
         } else if (free < 0 && sumScaledShrink > 0) {
            for (int j = 0; j < cnt; j++) {
               FlexCtx *c = ctxs.getRef (line->get (j));
               if (c->frozen)
                  continue;
               float s = c->shrink * c->baseMain;
               int target = c->baseMain +
                  (int) (free * s / sumScaledShrink);
               if (target < c->minMain) {
                  c->main = c->minMain;
                  c->frozen = true;
                  anyFrozen = true;
               } else if (target > c->maxMain) {
                  c->main = c->maxMain;
                  c->frozen = true;
                  anyFrozen = true;
               } else {
                  c->main = target;
                  changed = true;
               }
            }
         } else
            break;

         if (!anyFrozen && !changed)
            break;
         if (!anyFrozen)
            break;   /* distributed fully, no clamping needed */
      }

      /* Re-measure each item at its final main size (row: width), so
       * that e.g. text rewraps when items shrink, and update the
       * hypothetical cross size accordingly. Only when the main size is
       * known (sizeAllocate); during sizeRequest items are measured at
       * (nearly) max-content width already. */
      if (row && mainSize >= 0) {
         for (int j = 0; j < cnt; j++) {
            int i = line->get (j);
            FlexCtx *c = ctxs.getRef (i);
            /* Store/pass the *outer* (margin box) width: getAvailWidthOfChild()
             * reports it as the child's available width, and the child
             * subtracts its own boxDiffWidth() from it. */
            int outer = c->main + c->ml + c->mr;
            itemFinalMain->set (i, outer);
            /* Pass the final width as position so Widget::sizeRequest()
             * re-runs sizeRequestImpl() when the width changed (the item
             * then rewraps at the new width, like Table cells do). */
            core::Requisition r2;
            core::Widget *ref = c->widget;
            int rx = outer, ry = 0;
            _MSG_VERBOSE("Flex::calcLayout re-measure item %s[%s] at outer=%d (forRequest=%d)\n",
                         c->widget->getClassName (), c->widget->getDebugLabel (),
                         outer, (int) forRequest);
            c->widget->sizeRequest (&r2, 1, &ref, &rx, &ry);
            /* Re-resolve the cross-size property: a definite size
             * (e.g. height:1px) wins over the content height; only auto
             * cross sizes follow the re-measured content. */
            int specCross = resolveCrossLen (c->st->height, crossBase,
                                             crossDefinite, &c->autoCross);
            c->hypCross = c->autoCross ? r2.ascent + r2.descent : specCross;
            c->reqAscent = r2.ascent;
            c->reqDescent = r2.descent;
         }
      }

      /* line cross size (hypothetical) */
      int lc = 0;
      for (int j = 0; j < cnt; j++) {
         FlexCtx *c = ctxs.getRef (line->get (j));
         int oc = c->hypCross + (row ? c->mt + c->mb : c->ml + c->mr);
         if (oc > lc)
            lc = oc;
         c->line = li;
      }
      lineCross.set (li, lc);
   }

   /* --- cross axis: align-content (line positioning/stretching) --- */
   int numLines = lines.size ();
   int totalLineCross = gapCross * (numLines - 1);
   for (int li = 0; li < numLines; li++)
      totalLineCross += lineCross.get (li);

   int extraCross = (crossSize >= 0 && crossSize > totalLineCross) ?
                    crossSize - totalLineCross : 0;
   int ac = st ? st->alignContent : (int) FLEX_ALIGN_CONTENT_STRETCH;

   if (ac == FLEX_ALIGN_CONTENT_STRETCH && numLines > 0 && extraCross > 0) {
      int add = extraCross / numLines;
      int rem = extraCross - add * numLines;
      for (int li = 0; li < numLines; li++) {
         lineCross.set (li, lineCross.get (li) + add + (li < rem ? 1 : 0));
      }
      extraCross = 0;
      totalLineCross = crossSize;
   }

   /* line cross offsets */
   misc::SimpleVector<int> lineY;
   lineY.setSize (numLines);
   {
      int y = 0;
      int extra = extraCross;
      int between = 0;
      if (extra > 0 && numLines > 0) {
         switch (ac) {
         case FLEX_ALIGN_CONTENT_END: y = extra; break;
         case FLEX_ALIGN_CONTENT_CENTER: y = extra / 2; break;
         case FLEX_ALIGN_CONTENT_SPACE_BETWEEN:
            between = numLines > 1 ? extra / (numLines - 1) : 0;
            if (numLines <= 1) y = 0; else y = 0;
            break;
         case FLEX_ALIGN_CONTENT_SPACE_AROUND:
            between = extra / numLines;   /* half-gap each side */
            y = between / 2;
            break;
         case FLEX_ALIGN_CONTENT_SPACE_EVENLY:
            between = extra / (numLines + 1);
            y = between;
            break;
         default: y = 0; break;
         }
      }
      for (int li = 0; li < numLines; li++) {
         lineY.set (li, y);
         y += lineCross.get (li) + gapCross + between;
      }
      if (wrapRev && crossSize >= 0) {
         for (int li = 0; li < numLines; li++)
            lineY.set (li, crossSize - lineY.get (li) - lineCross.get (li));
      }
   }

   /* --- main axis: justify-content + auto margins --- */
   for (int li = 0; li < numLines; li++) {
      misc::SimpleVector<int> *line = lines.get (li);
      int cnt = line->size ();
      if (cnt == 0)
         continue;

      int usedMain = gapMain * (cnt - 1);
      for (int j = 0; j < cnt; j++) {
         FlexCtx *c = ctxs.getRef (line->get (j));
         usedMain += c->main + (row ? c->ml + c->mr : c->mt + c->mb);
      }
      int freeMain = mainSize >= 0 ? mainSize - usedMain : 0;
      if (freeMain < 0)
         freeMain = 0;

      /* auto margins absorb free space on the main axis */
      int autoCount = 0;
      for (int j = 0; j < cnt; j++) {
         FlexCtx *c = ctxs.getRef (line->get (j));
         if (c->autoMStart) autoCount++;
         if (c->autoMEnd) autoCount++;
      }
      int jc = st ? st->justifyContent : (int) FLEX_JUSTIFY_START;
      if (autoCount > 0 && freeMain > 0) {
         int share = freeMain / autoCount;
         for (int j = 0; j < cnt; j++) {
            FlexCtx *c = ctxs.getRef (line->get (j));
            if (c->autoMStart)
               c->ml += share;   /* row only; column has no auto flags */
            if (c->autoMEnd)
               c->mr += share;
         }
         freeMain = 0;
         jc = FLEX_JUSTIFY_START;
      }

      int between = 0, lead = 0;
      if (freeMain > 0) {
         switch (jc) {
         case FLEX_JUSTIFY_END: lead = freeMain; break;
         case FLEX_JUSTIFY_CENTER: lead = freeMain / 2; break;
         case FLEX_JUSTIFY_SPACE_BETWEEN:
            between = cnt > 1 ? freeMain / (cnt - 1) : 0;
            break;
         case FLEX_JUSTIFY_SPACE_AROUND:
            between = freeMain / cnt;
            lead = between / 2;
            break;
         case FLEX_JUSTIFY_SPACE_EVENLY:
            between = freeMain / (cnt + 1);
            lead = between;
            break;
         default: break;
         }
      }

      int pos = lead;
      for (int j = 0; j < cnt; j++) {
         int i = line->get (j);
         FlexCtx *c = ctxs.getRef (i);
         int mStart = row ? c->ml : c->mt;
         int om = c->main + (row ? c->ml + c->mr : c->mt + c->mb);
         int mp = pos + mStart;
         if (rev && mainSize >= 0)
            mp = mainSize - pos - om + mStart;
         c->mainPos = mp;
         pos += om + gapMain + between;
      }

      /* --- cross axis: per-item alignment --- */
      /* line baseline: max ascent of baseline-aligned items */
      int lineBaseline = 0;
      for (int j = 0; j < cnt; j++) {
         FlexCtx *c = ctxs.getRef (line->get (j));
         int align = c->st->alignSelf != FLEX_ALIGN_SELF_AUTO ?
                     c->st->alignSelf :
                     (st ? st->alignItems : (int) FLEX_ALIGN_STRETCH);
         if (align == FLEX_ALIGN_BASELINE) {
            if (c->reqAscent > lineBaseline)
               lineBaseline = c->reqAscent;
         }
      }
      for (int j = 0; j < cnt; j++) {
         FlexCtx *c = ctxs.getRef (line->get (j));
         int align = c->st->alignSelf != FLEX_ALIGN_SELF_AUTO ?
                     c->st->alignSelf :
                     (st ? st->alignItems : (int) FLEX_ALIGN_STRETCH);
         int crossMargins = row ? c->mt + c->mb : c->ml + c->mr;
         int lc = lineCross.get (li);
         int oc = c->hypCross + crossMargins;
         int cp = 0;
         int cross = c->hypCross;
         switch (align) {
         case FLEX_ALIGN_STRETCH:
            /* CSS Flexbox §8.3: stretch only applies when the item's
             * cross-size property computes to auto; a definite cross
             * size (e.g. height:1px) is kept. */
            if (!c->autoCross) {
               cross = c->hypCross;
               cp = 0;
            } else {
               cross = lc - crossMargins;
               if (cross < 0)
                  cross = 0;
               cp = 0;
            }
            break;
         case FLEX_ALIGN_END:
            cp = lc - oc;
            break;
         case FLEX_ALIGN_CENTER:
            cp = (lc - oc) / 2;
            break;
         case FLEX_ALIGN_BASELINE:
            cp = lineBaseline - c->reqAscent - (row ? c->mt : c->ml);
            break;
         default: /* FLEX_ALIGN_START */
            cp = 0;
            break;
         }
         if (cp < 0)
            cp = 0;
         c->cross = cross;
         c->crossPos = lineY.get (li) + cp + (row ? c->mt : c->ml);
         _MSG_VERBOSE("    align: hypCross=%d lc=%d cross=%d crossPos=%d cm=%d crossSize=%d\n",
              c->hypCross, lc, cross, c->crossPos, crossMargins, crossSize);

         /* For column direction the cross axis is the width: re-measure
          * the item at its final width so that e.g. text rewraps (the
          * width is passed as position to force sizeRequestImpl). */
         if (!row && crossSize >= 0) {
            int ii = line->get (j);
            int outer = c->cross + c->ml + c->mr;
            itemFinalMain->set (ii, outer);
            core::Requisition r2;
            core::Widget *ref = c->widget;
            int rx = outer, ry = 0;
            _MSG_VERBOSE("Flex::calcLayout re-measure item %s[%s] at outer=%d (forRequest=%d)\n",
                         c->widget->getClassName (), c->widget->getDebugLabel (),
                         outer, (int) forRequest);
            c->widget->sizeRequest (&r2, 1, &ref, &rx, &ry);
         }
      }
   }

   /* --- build the layout result --- */
   calcContentMain = 0;
   calcContentCross = totalLineCross;
   for (int li = 0; li < numLines; li++) {
      misc::SimpleVector<int> *line = lines.get (li);
      int used = gapMain * (line->size () - 1);
      for (int j = 0; j < line->size (); j++) {
         FlexCtx *c = ctxs.getRef (line->get (j));
         used += c->main + (row ? c->ml + c->mr : c->mt + c->mb);
      }
      if (used > calcContentMain)
         calcContentMain = used;
   }

   for (int k = 0; k < n; k++) {
      int i = idx.get (k);
      FlexCtx *c = ctxs.getRef (i);
      ItemLayout il;
      il.widget = c->widget;
      if (row) {
         /* dillo allocations are margin boxes; mainPos/crossPos are
          * border-box origins, so shift by the leading margin and add
          * both margins to the size. */
         il.x = c->mainPos - c->ml;
         il.y = c->crossPos - c->mt;
         il.width = c->main + c->ml + c->mr;
         int h = c->cross + c->mt + c->mb;
         il.descent = misc::min (c->reqDescent, h);
         il.ascent = h - il.descent;
      } else {
         il.x = c->crossPos - c->ml;
         il.y = c->mainPos - c->mt;
         il.width = c->cross + c->ml + c->mr;
         int h = c->main + c->mt + c->mb;
         il.descent = misc::min (c->reqDescent, h);
         il.ascent = h - il.descent;
      }
      layout->increase ();
      layout->set (layout->size () - 1, il);
   }

   for (int li = 0; li < lines.size (); li++)
      delete lines.get (li);
}

/* ------------------------------------------------------------------ */
/* Widget interface                                                    */
/* ------------------------------------------------------------------ */

void Flex::sizeRequestSimpl (core::Requisition *requisition)
{
   DBG_OBJ_ENTER0 ("resize", 0, "sizeRequestSimpl");

   core::style::Style *st = getStyle ();
   bool blockLevel = st &&
      (st->display == core::style::DISPLAY_BLOCK ||
       st->display == core::style::DISPLAY_LIST_ITEM ||
       st->display == core::style::DISPLAY_TABLE);

   /* Measure with the available content width when known, so that items
    * shrink (and e.g. wrap) already at request time and the requisition
    * height is correct. getAvailWidth() returns the outer margin-box
    * width, so subtract boxDiffWidth() for calcLayout(). */
   int availW = getAvailWidth (true);
   int contentW = availW >= 0 ? misc::max (availW - boxDiffWidth (), 0) : -1;
   calcLayout (contentW, -1, true);

   int dir = st ? st->flexDirection : (int) FLEX_DIRECTION_ROW;
   bool row = (dir == FLEX_DIRECTION_ROW || dir == FLEX_DIRECTION_ROW_REVERSE);

   /* Main axis maps to width for row, to height for column (and vice
    * versa for the cross axis). */
   requisition->width = boxDiffWidth () + (row ? calcContentMain
                                               : calcContentCross);
   if (blockLevel) {
      /* A block-level flex container (display:flex) has width:auto as a
       * block-level box, i.e. its width is exactly the available outer
       * width (content may overflow, it does not widen the box) — like
       * Textblock uses lineBreakWidth. (inline-flex stays shrink-to-fit.) */
      if (availW >= 0)
         requisition->width = misc::max (availW, boxDiffWidth ());
   }
   requisition->ascent = boxDiffHeight () + (row ? calcContentCross
                                                 : calcContentMain);
   requisition->descent = 0;

   correctRequisition (requisition, core::splitHeightPreserveDescent, true,
                       false);
   correctRequisitionByOOF (requisition, core::splitHeightPreserveDescent);

   _MSG("Flex::sizeRequest %s[%s] calcMain=%d calcCross=%d availW=%d => req %dx(%d+%d)\n",
        getClassName (), getDebugLabel (), calcContentMain, calcContentCross,
        getAvailWidth (true),
        requisition->width, requisition->ascent, requisition->descent);

   DBG_OBJ_LEAVE ();
}

void Flex::getExtremesSimpl (core::Extremes *extremes)
{
   DBG_OBJ_ENTER0 ("resize", 0, "getExtremesSimpl");

   core::style::Style *st = getStyle ();
   int dir = st ? st->flexDirection : (int) FLEX_DIRECTION_ROW;
   bool row = (dir == FLEX_DIRECTION_ROW || dir == FLEX_DIRECTION_ROW_REVERSE);
   bool wrap = st && st->flexWrap != FLEX_WRAP_NOWRAP;

   int gapMain = resolveLen (row ? st->gapColumn : st->gapRow, 0, NULL);
   if (gapMain < 0) gapMain = 0;

   int n = items->size ();
   int minTotal = 0, maxTotal = 0;
   int maxCrossMin = 0, maxCrossMax = 0;

   for (int i = 0; i < n; i++) {
      core::Widget *w = items->get (i)->widget;
      core::style::Style *ist = w->getStyle ();
      core::Extremes ext;
      w->getExtremes (&ext);

      int mMain = row ? ist->margin.left + ist->margin.right
                      : ist->margin.top + ist->margin.bottom;
      int mCross = row ? ist->margin.top + ist->margin.bottom
                       : ist->margin.left + ist->margin.right;

      if (row) {
         if (wrap) {
            /* min-content: widest item; max-content: all items in one line */
            if (ext.minWidth + mMain > minTotal)
               minTotal = ext.minWidth + mMain;
            maxTotal += ext.maxWidth + mMain + (i > 0 ? gapMain : 0);
         } else {
            minTotal += ext.minWidth + mMain + (i > 0 ? gapMain : 0);
            maxTotal += ext.maxWidth + mMain + (i > 0 ? gapMain : 0);
         }
         if (ext.minWidth + mCross > maxCrossMin)
            maxCrossMin = ext.minWidth + mCross;
         if (ext.maxWidth + mCross > maxCrossMax)
            maxCrossMax = ext.maxWidth + mCross;
      } else {
         if (ext.minWidth + mCross > minTotal)
            minTotal = ext.minWidth + mCross;
         if (ext.maxWidth + mCross > maxTotal)
            maxTotal = ext.maxWidth + mCross;
         if (ext.minWidth + mMain > maxCrossMin)
            maxCrossMin = ext.minWidth + mMain;
         if (ext.maxWidth + mMain > maxCrossMax)
            maxCrossMax = ext.maxWidth + mMain;
      }
   }

   int minW, maxW;
   if (row) {
      minW = minTotal;
      maxW = wrap ? maxCrossMax : maxTotal;
      /* for wrap, max-content is a single line: use sum of max mains */
      if (wrap) {
         int sum = 0;
         for (int i = 0; i < n; i++) {
            core::Widget *w = items->get (i)->widget;
            core::Extremes ext;
            w->getExtremes (&ext);
            core::style::Style *ist = w->getStyle ();
            sum += ext.maxWidth + ist->margin.left + ist->margin.right +
                   (i > 0 ? gapMain : 0);
         }
         maxW = sum;
      }
   } else {
      minW = maxCrossMin;
      maxW = maxCrossMax;
   }

   extremes->minWidth = extremes->minWidthIntrinsic =
      boxDiffWidth () + minW;
   extremes->maxWidth = extremes->maxWidthIntrinsic =
      boxDiffWidth () + maxW;
   extremes->adjustmentWidth = extremes->minWidth;

   correctExtremes (extremes, true);
   correctExtremesByOOF (extremes);

   DBG_OBJ_LEAVE ();
}

bool Flex::usesAvailWidth ()
{
   /* A block-level flex container fills the available width (see
    * sizeRequestSimpl), so it depends on the available width and must be
    * resized when the container/viewport width changes. inline-flex is
    * shrink-to-fit and does not depend on it. */
   core::style::Style *st = getStyle ();
   return st &&
      (st->display == core::style::DISPLAY_BLOCK ||
       st->display == core::style::DISPLAY_LIST_ITEM ||
       st->display == core::style::DISPLAY_TABLE);
}

void Flex::sizeAllocateImpl (core::Allocation *allocation)
{
   DBG_OBJ_ENTER ("resize", 0, "sizeAllocateImpl",
                  "%d, %d; %d * (%d + %d)",
                  allocation->x, allocation->y, allocation->width,
                  allocation->ascent, allocation->descent);

   sizeAllocateStart (allocation);

   /* NB: the member "allocation" is only updated after sizeAllocateImpl
    * returns, so derive the content box from the parameter. */
   int cw = allocation->width - boxDiffWidth ();
   int ch = allocation->ascent + allocation->descent - boxDiffHeight ();
   if (cw < 0) cw = 0;
   if (ch < 0) ch = 0;

   calcLayout (cw, ch, false);

   _MSG("Flex::sizeAllocate %s[%s] alloc %dx%d at (%d,%d), content %dx%d, %d items\n",
        getClassName (), getDebugLabel (), allocation->width,
        allocation->ascent + allocation->descent, allocation->x, allocation->y,
        cw, ch, layout->size ());

   for (int i = 0; i < layout->size (); i++) {
      ItemLayout *il = layout->getRef (i);
      core::Allocation childAlloc;
      childAlloc.x = allocation->x + boxOffsetX () + il->x;
      childAlloc.y = allocation->y + boxOffsetY () + il->y;
      childAlloc.width = il->width;
      childAlloc.ascent = il->ascent;
      childAlloc.descent = il->descent;

      _MSG_VERBOSE("  Flex item %s[%s] at (%d,%d) %dx%d\n",
           il->widget->getClassName (), il->widget->getDebugLabel (),
           childAlloc.x, childAlloc.y, childAlloc.width,
           childAlloc.ascent + childAlloc.descent);

      il->widget->sizeAllocate (&childAlloc);
   }

   sizeAllocateEnd ();

   DBG_OBJ_LEAVE ();
}

void Flex::drawLevel (core::View *view, core::Rectangle *area, int level,
                      core::DrawingContext *context)
{
   switch (level) {
   case SL_IN_FLOW:
      _MSG_VERBOSE("Flex::drawLevel %s[%s] area=%d,%d %dx%d level=%d alloc=%d,%d %dx%d\n",
           getClassName (), getDebugLabel (), area->x, area->y,
           area->width, area->height, level, allocation.x, allocation.y,
           allocation.width, allocation.ascent + allocation.descent);
      for (int i = 0; i < items->size (); i++) {
         core::Widget *child = items->get (i)->widget;
         if (!core::StackingContextMgr::handledByStackingContextMgr (child)) {
            core::Rectangle childArea;
            if (child->intersects (this, area, &childArea)) {
               core::Allocation *ca = child->getAllocation ();
               _MSG_VERBOSE("  Flex draw child %s[%s] childArea=%d,%d %dx%d childAlloc=%d,%d %dx%d\n",
                    child->getClassName (), child->getDebugLabel (),
                    childArea.x, childArea.y, childArea.width, childArea.height,
                    ca->x, ca->y, ca->width, ca->ascent + ca->descent);
               child->draw (view, &childArea, context);
            }
         }
      }
      break;

   default:
      OOFAwareWidget::drawLevel (view, area, level, context);
      break;
   }
}

core::Widget *Flex::getWidgetAtPointLevel (int x, int y, int level,
                                           core::GettingWidgetAtPointContext
                                           *context)
{
   core::Widget *widgetAtPoint = NULL;

   switch (level) {
   case SL_IN_FLOW:
      for (int i = items->size () - 1; widgetAtPoint == NULL && i >= 0;
           i--) {
         core::Widget *child = items->get (i)->widget;
         if (!core::StackingContextMgr::handledByStackingContextMgr (child))
            widgetAtPoint = child->getWidgetAtPoint (x, y, context);
      }
      break;

   default:
      widgetAtPoint =
         OOFAwareWidget::getWidgetAtPointLevel (x, y, level, context);
      break;
   }

   return widgetAtPoint;
}

core::Iterator *Flex::iterator (core::Content::Type mask, bool atEnd)
{
   return new FlexIterator (this, mask, atEnd);
}

int Flex::getAvailWidthOfChild (core::Widget *child, bool forceValue)
{
   core::style::Style *st = getStyle ();
   int dir = st ? st->flexDirection : (int) FLEX_DIRECTION_ROW;
   bool row = (dir == FLEX_DIRECTION_ROW || dir == FLEX_DIRECTION_ROW_REVERSE);

   if (row) {
      /* Main axis is horizontal: an item's available width is the width
       * allotted to it by the last layout pass. While measuring (layout
       * empty), report the container's own available width (or, when even
       * that is unknown, a very large value) so items are measured at
       * (nearly) max-content instead of wrapping prematurely. */
      for (int i = 0; i < layout->size (); i++)
         if (layout->get (i).widget == child)
            return misc::max (layout->get (i).width, 0);
      for (int i = 0; i < items->size (); i++)
         if (items->get (i)->widget == child && i < itemFinalMain->size () &&
             itemFinalMain->get (i) >= 0)
            return itemFinalMain->get (i);
      int w = getAvailWidth (forceValue);
      if (w >= 0)
         return misc::max (w - boxDiffWidth (), 0);
      return forceValue ? (1 << 20) : -1;
   } else {
      /* Column direction: cross axis is horizontal, children may use the
       * container's content width — or the final item width from the last
       * layout pass when re-measuring. */
      for (int i = 0; i < items->size (); i++)
         if (items->get (i)->widget == child && i < itemFinalMain->size () &&
             itemFinalMain->get (i) >= 0)
            return itemFinalMain->get (i);
      int w = getAvailWidth (forceValue);
      if (w != -1)
         w = misc::max (w - boxDiffWidth (), 0);
      return w;
   }
}

} // namespace dw
