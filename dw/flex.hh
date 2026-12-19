#ifndef __DW_FLEX_HH__
#define __DW_FLEX_HH__

#include "oofawarewidget.hh"
#include "types.hh"
#include "../lout/misc.hh"

namespace dw {

/**
 * \brief A widget for CSS flex containers (display: flex / inline-flex).
 *
 * Implements the CSS Flexible Box Layout algorithm (single-level, i.e.
 * flex containers whose items are not themselves flex containers are
 * fully supported; nested flex containers work because each container
 * lays out only its direct children):
 *
 * - flex-direction: row / row-reverse / column / column-reverse
 * - flex-wrap: nowrap / wrap / wrap-reverse (line breaking on the main axis)
 * - flex-grow / flex-shrink / flex-basis (free space distribution, with
 *   the automatic content-based minimum size)
 * - justify-content (main axis positioning, incl. auto margins)
 * - align-items / align-self / align-content (cross axis), incl. stretch
 *   and (approximately) baseline
 * - order (item ordering)
 * - gap / row-gap / column-gap
 *
 * Children are added with add(); out-of-flow children (floats,
 * absolutely positioned) are handled by OOFAwareWidget as usual.
 */
class Flex: public oof::OOFAwareWidget
{
private:
   struct Item {
      core::Widget *widget;
      int order;
   };

   /* Result of the layout calculation for one item. Coordinates are
    * relative to the container's content box origin. */
   struct ItemLayout {
      core::Widget *widget;
      int x, y;          /* border box position (margin excluded) */
      int width;         /* border box width */
      int ascent;        /* border box height above the baseline */
      int descent;       /* border box height below the baseline */
   };

   lout::misc::SimpleVector<Item*> *items;
   lout::misc::SimpleVector<ItemLayout> *layout;

   /* WidgetReferences for out-of-flow children (floats, absolutely
    * positioned), which are not in `items`. OOFFloatsMgr uses these to
    * notify us when a float size changes (updateGenerators). Owned here. */
   lout::misc::SimpleVector<core::WidgetReference*> *oofRefs;

   /* Final main-axis (width for row) border-box sizes computed by the
    * last calcLayout pass, per item index; used by getAvailWidthOfChild()
    * so items can be re-measured (rewrapped) at their final width. */
   lout::misc::SimpleVector<int> *itemFinalMain;

   void calcLayout (int contentWidth, int contentHeight, bool forRequest);
   int resolveLen (core::style::Length l, int base, bool *isAuto);
   int resolveCrossLen (core::style::Length l, int crossSize,
                        bool crossDefinite, bool *isAuto);

   int calcContentMain, calcContentCross;

public:
   class FlexIterator: public OOFAwareWidgetIterator
   {
   protected:
      int numContentsInFlow ();
      void getContentInFlow (int index, core::Content *content);

   public:
      FlexIterator (Flex *flex, core::Content::Type mask, bool atEnd);
      lout::object::Object *clone();

      void highlight (int start, int end, core::HighlightLayer layer);
      void unhighlight (int direction, core::HighlightLayer layer);
      void getAllocation (int start, int end, core::Allocation *allocation);
   };

   friend class FlexIterator;

   static int CLASS_ID;

   Flex ();
   ~Flex ();

   void add (core::Widget *widget);
   void removeChild (core::Widget *widget);

   void sizeRequestSimpl (core::Requisition *requisition);
   void getExtremesSimpl (core::Extremes *extremes);
   void sizeAllocateImpl (core::Allocation *allocation);
   bool usesAvailWidth ();
   void drawLevel (core::View *view, core::Rectangle *area, int level,
                   core::DrawingContext *context);
   core::Widget *getWidgetAtPointLevel (int x, int y, int level,
                                        core::GettingWidgetAtPointContext
                                        *context);
   core::Iterator *iterator (core::Content::Type mask, bool atEnd);

   int getAvailWidthOfChild (core::Widget *child, bool forceValue);
};

} // namespace dw

#endif // __DW_FLEX_HH__
