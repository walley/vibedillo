/*
 * Dillo Widget
 *
 * Copyright 2014 Sebastian Geerken <sgeerken@dillo.org>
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

#include "oofposfixedmgr.hh"

namespace dw {

namespace oof {

OOFPosFixedMgr::OOFPosFixedMgr (OOFAwareWidget *container) :
   OOFPosAbsLikeMgr (container)
{
   DBG_OBJ_CREATE ("dw::oof::OOFPosFixedMgr");
}

OOFPosFixedMgr::~OOFPosFixedMgr ()
{
   DBG_OBJ_DELETE ();
}

int OOFPosFixedMgr::containerBoxOffsetX ()
{
   return 0;
}

int OOFPosFixedMgr::containerBoxOffsetY ()
{
   return 0;
}

int OOFPosFixedMgr::containerBoxRestWidth ()
{
   return 0;
}

int OOFPosFixedMgr::containerBoxRestHeight ()
{
   return 0;
}

void OOFPosFixedMgr::containingBlockRefSize (int *refWidth, int *refHeight)
{
   /* The container of fixed elements is always the toplevel widget;
    * getAvailWidth/getAvailHeight(true) on it return the VIEWPORT size,
    * which is the containing block of fixed elements (CSS 2.1 §10.1).
    * (The canvas allocation spans the whole document and must not be
    * used here.) */
   int w = container->getAvailWidth (true);
   int h = container->getAvailHeight (true);
   *refWidth = w >= 0 ? w : 0;
   *refHeight = h >= 0 ? h : 0;
}

} // namespace oof

} // namespace dw
