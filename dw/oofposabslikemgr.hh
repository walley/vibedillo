#ifndef __DW_OOFPOSABSLIKEMGR_HH__
#define __DW_OOFPOSABSLIKEMGR_HH__

#include "oofpositionedmgr.hh"

namespace dw {

namespace oof {

class OOFPosAbsLikeMgr: public OOFPositionedMgr
{
protected:
   virtual int containerBoxOffsetX () = 0;
   virtual int containerBoxOffsetY () = 0;
   virtual int containerBoxRestWidth () = 0;
   virtual int containerBoxRestHeight () = 0;

   inline int containerBoxDiffWidth ()
   { return containerBoxOffsetX () + containerBoxRestWidth (); }
   inline int containerBoxDiffHeight ()
   { return containerBoxOffsetY () + containerBoxRestHeight (); }

   bool haveExtremesChanged ();

   /* Reference size of the containing block, against which percentage
    * left/right/top/bottom of children resolve. The base implementation
    * (absolutely positioned elements) uses the container's own padding
    * box, per CSS 2.1 §10.1; OOFPosFixedMgr overrides this with the
    * viewport size, which is the containing block of fixed elements. */
   virtual void containingBlockRefSize (int *refWidth, int *refHeight);

   void sizeAllocateChildren ();

   bool posXAbsolute (Child *child);
   bool posYAbsolute (Child *child);

   void calcPosAndSizeChildOfChild (Child *child, int refWidth, int refHeight,
                                    int *xPtr, int *yPtr, int *widthPtr,
                                    int *ascentPtr, int *descentPtr);
   void calcHPosAndSizeChildOfChild (Child *child, int refWidth,
                                     int origChildWidth, int *xPtr,
                                     int *widthPtr);
   void calcVPosAndSizeChildOfChild (Child *child, int refHeight,
                                     int origChildAscent, int origChildDescent,
                                     int *yPtr, int *ascentPtr,
                                     int *descentPtr);

   /**
    * \brief Resolve a min-/max-{width|height} length to pixels;
    *        percentages refer to refLength. Returns -1 when undefined
    *        (auto).
    */
   int calcLimitedLength (core::style::Length cssValue, int refLength);


public:
   OOFPosAbsLikeMgr (OOFAwareWidget *container);
   ~OOFPosAbsLikeMgr ();

   void calcWidgetRefSize (core::Widget *widget, core::Requisition *size);

   void getSize (core::Requisition *containerReq, int *oofWidth,
                 int *oofHeight);
   void getExtremes (core::Extremes *containerExtr,
                     int *oofMinWidth, int *oofMaxWidth);

   /* Absolutely and fixedly positioned elements are out of flow: per
    * CSS 2.1 they must not affect the size of their containing block.
    * (Previously their extents grew the container requisition, which
    * combined with percentage offsets like "top: 100%" into an
    * unbounded feedback loop: the container grew to contain the child,
    * the child was re-placed at 100% of the new height, etc. — e.g.
    * the linux.com header search dropdown, visibility:hidden but still
    * inflating the orange header menu wrap into a huge area.) */
   bool affectsContainerSize () { return false; }

   int getAvailWidthOfChild (core::Widget *child, bool forceValue);
   int getAvailHeightOfChild (core::Widget *child, bool forceValue);
};

} // namespace oof

} // namespace dw

#endif // __DW_OOFPOSABSLIKEMGR_HH__
