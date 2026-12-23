#ifndef __DW_OOFPOSFIXEDMGR_HH__
#define __DW_OOFPOSFIXEDMGR_HH__

#include "oofposabslikemgr.hh"

namespace dw {

namespace oof {

class OOFPosFixedMgr: public OOFPosAbsLikeMgr
{
protected:
   int containerBoxOffsetX ();
   int containerBoxOffsetY ();
   int containerBoxRestWidth ();
   int containerBoxRestHeight ();

   /* The containing block of fixedly positioned elements is the
    * viewport (CSS 2.1 §10.1), not the toplevel widget's canvas
    * allocation (which spans the whole document height). */
   void containingBlockRefSize (int *refWidth, int *refHeight);

public:
   OOFPosFixedMgr (OOFAwareWidget *container);
   ~OOFPosFixedMgr ();
};

} // namespace oof

} // namespace dw

#endif // __DW_OOFPOSFIXEDMGR_HH__
