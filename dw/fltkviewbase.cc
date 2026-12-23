/*
 * Dillo Widget
 *
 * Copyright 2005-2007 Sebastian Geerken <sgeerken@dillo.org>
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



#include "fltkviewport.hh"

#include <FL/Fl.H>
#include <FL/Fl_RGB_Image.H>
#include <FL/fl_draw.H>
#if FL_API_VERSION >= 10400
#include <FL/x11.H>
#include <cairo.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <sys/time.h>
#include "../lout/msg.h"
#include "../lout/misc.hh"

/* Timing diagnostics in the drawing hot path. The timestamps may only
 * be taken when debug output is actually enabled, otherwise the
 * gettimeofday() syscalls (and the printf/fflush pairs below) would
 * slow down every draw call. _MSG() evaluates its arguments only when
 * the debug level matches, so the elapsed computations never read
 * unset timevals. */
#define DRAW_TIME(tv) \
   D_STMT_START { if (_MSG_DEBUG_LEVEL() >= 1) gettimeofday (&(tv), NULL); } \
   D_STMT_END

using namespace lout::object;
using namespace lout::container::typed;

namespace dw {
namespace fltk {

FltkViewBase::BackBuffer::BackBuffer ()
{
   w = 0;
   h = 0;
   created = false;
}

FltkViewBase::BackBuffer::~BackBuffer ()
{
   if (created)
      fl_delete_offscreen (offscreen);
}

void FltkViewBase::BackBuffer::setSize (int w, int h)
{
   if (!created || w > this->w || h > this->h) {
      this->w = w;
      this->h = h;
      if (created)
         fl_delete_offscreen (offscreen);
      offscreen = fl_create_offscreen (w, h);
      created = true;
   }
}

FltkViewBase::BackBuffer *FltkViewBase::backBuffer;
bool FltkViewBase::backBufferInUse;

FltkViewBase::FltkViewBase (int x, int y, int w, int h, const char *label):
   Fl_Group (x, y, w, h, label)
{
   Fl_Group::current(0);
   canvasWidth = 1;
   canvasHeight = 1;
   bgColor = FL_WHITE;
   mouse_x = mouse_y = 0;
   focused_child = NULL;
   exposeArea = NULL;
   roundedClipDepth = 0;
   if (backBuffer == NULL) {
      backBuffer = new BackBuffer ();
   }
   box(FL_NO_BOX);
   resizable(NULL);
}

FltkViewBase::~FltkViewBase ()
{
   cancelQueueDraw ();
}

void FltkViewBase::setBufferedDrawing (bool b) {
   if (b && backBuffer == NULL) {
      backBuffer = new BackBuffer ();
   } else if (!b && backBuffer != NULL) {
      delete backBuffer;
      backBuffer = NULL;
   }
}

void FltkViewBase::draw ()
{
   int d = damage ();
   struct timeval drawStart, drawEnd;
   DRAW_TIME (drawStart);
   _MSG ("FltkViewBase::draw start damage=0x%x view=%d,%d %dx%d\n",
        d, x (), y (), w (), h ());

   if ((d & FL_DAMAGE_USER1) && !(d & FL_DAMAGE_EXPOSE)) {
      lout::container::typed::Iterator <core::Rectangle> it;

      for (it = drawRegion.rectangles (); it.hasNext (); ) {
         draw (it.getNext (), DRAW_BUFFERED);
      }

      drawRegion.clear ();
      d &= ~FL_DAMAGE_USER1;
   }

   if (d & FL_DAMAGE_CHILD) {
      drawChildWidgets ();
      d &= ~FL_DAMAGE_CHILD;
   }

   if (d) {
      dw::core::Rectangle rect (
         translateViewXToCanvasX (x ()),
         translateViewYToCanvasY (y ()),
         w (),
         h ());

      if (d == FL_DAMAGE_SCROLL) {
         // a clipping rectangle has already been set by fltk::scrollrect ()
         draw (&rect, DRAW_PLAIN);
      } else {
         draw (&rect, DRAW_CLIPPED);
         drawRegion.clear ();
      }
   }

   DRAW_TIME (drawEnd);
   _MSG ("FltkViewBase::draw end damage=0x%x elapsed=%lldus\n", damage (),
        (long long)(drawEnd.tv_sec - drawStart.tv_sec) * 1000000 +
        (drawEnd.tv_usec - drawStart.tv_usec));
}

void FltkViewBase::draw (const core::Rectangle *rect,
                         DrawType type)
{
   struct timeval drawStart, drawEnd;
   DRAW_TIME (drawStart);
   _MSG ("FltkViewBase::draw(area) start type=%d canvas=%d,%d %dx%d\n",
        (int) type, rect->x, rect->y, rect->width, rect->height);
   int X = translateCanvasXToViewX (rect->x);
   int Y = translateCanvasYToViewY (rect->y);
   int W, H;

   // fl_clip_box() can't handle values greater than SHRT_MAX!
   if (X > x () + w () || Y > y () + h ()) {
      DRAW_TIME (drawEnd);
      _MSG ("FltkViewBase::draw(area) end skipped=outside view "
           "area=%d,%d view=%d,%d %dx%d canvas=%d,%d %dx%d elapsed=%lldus\n",
           X, Y, x (), y (), w (), h (), rect->x, rect->y,
           rect->width, rect->height,
           (long long)(drawEnd.tv_sec - drawStart.tv_sec) * 1000000 +
           (drawEnd.tv_usec - drawStart.tv_usec));
      return;
   }

   W = X + rect->width > x () + w () ? x () + w () - X : rect->width;
   H = Y + rect->height > y () + h () ? y () + h () - Y : rect->height;

   fl_clip_box(X, Y, W, H, X, Y, W, H);

   core::Rectangle r (translateViewXToCanvasX (X),
                      translateViewYToCanvasY (Y), W, H);

   if (r.isEmpty ()) {
      DRAW_TIME (drawEnd);
      _MSG ("FltkViewBase::draw(area) end skipped=empty clip "
           "view=%d,%d %dx%d canvas=%d,%d %dx%d elapsed=%lldus\n", X, Y, W, H,
           r.x, r.y, r.width, r.height,
           (long long)(drawEnd.tv_sec - drawStart.tv_sec) * 1000000 +
           (drawEnd.tv_usec - drawStart.tv_usec));
      return;
   }

   exposeArea = &r;

   _MSG ("FltkViewBase::draw(area) clip view=%d,%d %dx%d canvas=%d,%d %dx%d\n",
        X, Y, W, H, r.x, r.y, r.width, r.height);

   if (type == DRAW_BUFFERED && backBuffer && !backBufferInUse) {
      backBufferInUse = true;
      backBuffer->setSize (X + W, Y + H); // would be nicer to use (W, H)...
      fl_begin_offscreen (backBuffer->offscreen);
      fl_push_matrix ();
      fl_color (bgColor);
      fl_rectf (X, Y, W, H);
      theLayout->expose (this, &r);
      fl_pop_matrix ();
      fl_end_offscreen ();
      fl_copy_offscreen (X, Y, W, H, backBuffer->offscreen, X, Y);
      backBufferInUse = false;
   } else if (type == DRAW_BUFFERED || type == DRAW_CLIPPED) {
      // if type == DRAW_BUFFERED but we do not have backBuffer available
      // we fall back to clipped drawing
      fl_push_clip (X, Y, W, H);
      fl_color (bgColor);
      fl_rectf (X, Y, W, H);
      theLayout->expose (this, &r);
      fl_pop_clip ();
   } else {
      fl_color (bgColor);
      fl_rectf (X, Y, W, H);
      theLayout->expose (this, &r);
   }
   // DEBUG:
   //fl_color(FL_RED);
   //fl_rect(X, Y, W, H);

   exposeArea = NULL;
   DRAW_TIME (drawEnd);
   _MSG ("FltkViewBase::draw(area) end type=%d elapsed=%lldus\n", (int) type,
        (long long)(drawEnd.tv_sec - drawStart.tv_sec) * 1000000 +
        (drawEnd.tv_usec - drawStart.tv_usec));
}

void FltkViewBase::drawChildWidgets () {
   for (int i = children () - 1; i >= 0; i--) {
      Fl_Widget& w = *child(i);
#if 0
PORT1.3
      if (w.damage() & DAMAGE_CHILD_LABEL) {
         draw_outside_label(w);
         w.set_damage(w.damage() & ~DAMAGE_CHILD_LABEL);
      }
#endif
      update_child(w);
   }
}

core::ButtonState getDwButtonState ()
{
   int s1 = Fl::event_state ();
   int s2 = (core::ButtonState)0;

   if (s1 & FL_SHIFT)   s2 |= core::SHIFT_MASK;
   if (s1 & FL_CTRL)    s2 |= core::CONTROL_MASK;
   if (s1 & FL_ALT)     s2 |= core::META_MASK;
   if (s1 & FL_BUTTON1) s2 |= core::BUTTON1_MASK;
   if (s1 & FL_BUTTON2) s2 |= core::BUTTON2_MASK;
   if (s1 & FL_BUTTON3) s2 |= core::BUTTON3_MASK;

   return (core::ButtonState)s2;
}

/*
 * We handle Tab to determine which FLTK widget should get focus.
 *
 * Presumably a proper solution that allows focusing links, etc., would live
 * in Textblock and use iterators.
 */
int FltkViewBase::manageTabToFocus()
{
   int i, ret = 0;
   Fl_Widget *old_child = NULL;

   if (this == Fl::focus()) {
      // if we have focus, give it to a child. Go forward typically,
      // or backward with Shift pressed.
      if (!(Fl::event_state() & FL_SHIFT)) {
         for (i = 0; i < children(); i++) {
            if (child(i)->take_focus()) {
               ret = 1;
               break;
            }
         }
      } else {
         for (i = children() - 1; i >= 0; i--) {
            if (child(i)->take_focus()) {
               ret = 1;
               break;
            }
         }
      }
   } else {
      // tabbing between children
      old_child = Fl::focus();

      if (!(ret = Fl_Group::handle (FL_KEYBOARD))) {
         // group didn't have any more children to focus.
         Fl::focus(this);
         return 1;
      } else {
         // which one did it focus? (Note i == children() if not found)
         i = find(Fl::focus());
      }
   }
   if (ret) {
      if (i >= 0 && i < children()) {
         Fl_Widget *c = child(i);
         int canvasX = translateViewXToCanvasX(c->x()),
             canvasY = translateViewYToCanvasY(c->y());

         theLayout->scrollTo(core::HPOS_INTO_VIEW, core::VPOS_INTO_VIEW,
                             canvasX, canvasY, c->w(), c->h());

         // Draw the children who gained and lost focus. Otherwise a
         // widget that had been only partly visible still shows its old
         // appearance in the previously-visible portion.
         core::Rectangle r(canvasX, canvasY, c->w(), c->h());

         queueDraw(&r);

         if (old_child) {
            r.x = translateViewXToCanvasX(old_child->x());
            r.y = translateViewYToCanvasY(old_child->y());
            r.width = old_child->w();
            r.height = old_child->h();
            queueDraw(&r);
         }
      }
   }
   return ret;
}

int FltkViewBase::handle (int event)
{
   bool processed;

   /**
    * \todo Consider, whether this from the FLTK documentation has any
    *    impacts: "To receive fltk::RELEASE events you must return non-zero
    *    when passed a fltk::PUSH event. "
    */
   switch(event) {
   case FL_PUSH:
      /* Hide the tooltip */
      theLayout->cancelTooltip();

      processed =
         theLayout->buttonPress (this, Fl::event_clicks () + 1,
                                 translateViewXToCanvasX (Fl::event_x ()),
                                 translateViewYToCanvasY (Fl::event_y ()),
                                 getDwButtonState (), Fl::event_button ());
      _MSG("PUSH => %s\n", processed ? "true" : "false");
      if (processed) {
         /* pressed dw content; give focus to the view */
         if (Fl::event_button() != FL_RIGHT_MOUSE)
            Fl::focus(this);
         return true;
      }
      break;
   case FL_RELEASE:
      processed =
         theLayout->buttonRelease (this, Fl::event_clicks () + 1,
                                   translateViewXToCanvasX (Fl::event_x ()),
                                   translateViewYToCanvasY (Fl::event_y ()),
                                   getDwButtonState (), Fl::event_button ());
      _MSG("RELEASE => %s\n", processed ? "true" : "false");
      if (processed)
         return true;
      break;
   case FL_MOVE:
      mouse_x = Fl::event_x();
      mouse_y = Fl::event_y();
      processed =
         theLayout->motionNotify (this,
                                  translateViewXToCanvasX (mouse_x),
                                  translateViewYToCanvasY (mouse_y),
                                  getDwButtonState ());
      _MSG_VERBOSE("MOVE => %s\n", processed ? "true" : "false");
      if (processed)
         return true;
      break;
   case FL_DRAG:
      processed =
         theLayout->motionNotify (this,
                                  translateViewXToCanvasX (Fl::event_x ()),
                                  translateViewYToCanvasY (Fl::event_y ()),
                                  getDwButtonState ());
      _MSG_VERBOSE("DRAG => %s\n", processed ? "true" : "false");
      if (processed)
         return true;
      break;
   case FL_ENTER:
      theLayout->enterNotify (this,
                              translateViewXToCanvasX (Fl::event_x ()),
                              translateViewYToCanvasY (Fl::event_y ()),
                              getDwButtonState ());
      break;
   case FL_HIDE:
      /* WORKAROUND: strangely, the tooltip window is not automatically hidden
       * with its parent. Here we fake a LEAVE to achieve it. */
   case FL_LEAVE:
      theLayout->leaveNotify (this, getDwButtonState ());
      break;
   case FL_FOCUS:
      if (focused_child && find(focused_child) < children()) {
         /* strangely, find() == children() if the child is not found */
         focused_child->take_focus();
      }
      return 1;
   case FL_UNFOCUS:
      // FLTK delivers UNFOCUS to the previously focused widget
      if (find(Fl::focus()) < children())
         focused_child = Fl::focus(); // remember the focused child!
      else if (Fl::focus() == this)
         focused_child = NULL; // no focused child this time
      return 0;
   case FL_KEYBOARD:
      if (Fl::event_key() == FL_Tab)
         return manageTabToFocus();
      break;
   default:
      break;
   }
   return Fl_Group::handle (event);
}

// ----------------------------------------------------------------------

void FltkViewBase::setLayout (core::Layout *layout)
{
   theLayout = layout;
   if (usesViewport())
      theLayout->viewportSizeChanged(this, w(), h());
}

void FltkViewBase::setCanvasSize (int width, int ascent, int descent)
{
   canvasWidth = width;
   canvasHeight = ascent + descent;
}

void FltkViewBase::setCursor (core::style::Cursor cursor)
{
   static Fl_Cursor mapDwToFltk[] = {
      FL_CURSOR_CROSS,
      FL_CURSOR_DEFAULT,
      FL_CURSOR_HAND,
      FL_CURSOR_MOVE,
      FL_CURSOR_WE,
      FL_CURSOR_NESW,
      FL_CURSOR_NWSE,
      FL_CURSOR_NS,
      FL_CURSOR_NWSE,
      FL_CURSOR_NESW,
      FL_CURSOR_NS,
      FL_CURSOR_WE,
      FL_CURSOR_INSERT,
      FL_CURSOR_WAIT,
      FL_CURSOR_HELP
   };

   fl_cursor (mapDwToFltk[cursor]);
}

void FltkViewBase::setBgColor (core::style::Color *color)
{
   bgColor = color ?
      ((FltkColor*)color)->colors[dw::core::style::Color::SHADING_NORMAL] :
      FL_WHITE;
}

void FltkViewBase::startDrawing (core::Rectangle *area)
{
}

void FltkViewBase::finishDrawing (core::Rectangle *area)
{
}

void FltkViewBase::queueDraw (core::Rectangle *area)
{
   drawRegion.addRectangle (area);
   damage (FL_DAMAGE_USER1);  // USER1 for buffered draw
}

void FltkViewBase::queueDrawTotal ()
{
   damage (FL_DAMAGE_EXPOSE);
}

void FltkViewBase::cancelQueueDraw ()
{
}

void FltkViewBase::drawPoint (core::style::Color *color,
                              core::style::Color::Shading shading,
                              int x, int y)
{
}

void FltkViewBase::drawLine (core::style::Color *color,
                             core::style::Color::Shading shading,
                             int x1, int y1, int x2, int y2)
{
   fl_color(((FltkColor*)color)->colors[shading]);
   // we clip with a large border (5000px), as clipping causes artefacts
   // with non-solid line styles.
   // However it's still better than no clipping at all.
   clipPoint (&x1, &y1, 5000);
   clipPoint (&x2, &y2, 5000);
   fl_line (translateCanvasXToViewX (x1),
            translateCanvasYToViewY (y1),
            translateCanvasXToViewX (x2),
            translateCanvasYToViewY (y2));
}

void FltkViewBase::drawTypedLine (core::style::Color *color,
                                  core::style::Color::Shading shading,
                                  core::style::LineType type, int width,
                                  int x1, int y1, int x2, int y2)
{
   char dashes[3], w, ng, d, gap, len;
   const int f = 2;

   w = (width == 1) ? 0 : width;
   if (type == core::style::LINE_DOTTED) {
      /* customized drawing for dotted lines */
      len = (x2 == x1) ? y2 - y1 + 1 : (y2 == y1) ? x2 - x1 + 1 : 0;
      ng = len / f*width;
      d = len % f*width;
      gap = ng ? d/ng + (w > 3 ? 2 : 0) : 0;
      dashes[0] = 1; dashes[1] = f*width-gap; dashes[2] = 0;
      fl_line_style(FL_DASH + FL_CAP_ROUND, w, dashes);

      /* These formulas also work, but ain't pretty ;)
       * fl_line_style(FL_DOT + FL_CAP_ROUND, w);
       * dashes[0] = 1; dashes[1] = 3*width-2; dashes[2] = 0;
       */
   } else if (type == core::style::LINE_DASHED) {
      fl_line_style(FL_DASH + FL_CAP_ROUND, w);
   }

   fl_color(((FltkColor*)color)->colors[shading]);
   drawLine (color, shading, x1, y1, x2, y2);

   if (type != core::style::LINE_NORMAL)
      fl_line_style(FL_SOLID);
}

void FltkViewBase::drawRectangle (core::style::Color *color,
                                  core::style::Color::Shading shading,
                                  bool filled,
                                  int X, int Y, int width, int height)
{
   struct timeval drawStart, drawEnd;
   int alpha = ((FltkColor*)color)->alpha;
   bool traceAlpha = filled && alpha < 255;
   if (traceAlpha) {
      DRAW_TIME (drawStart);
      _MSG ("FltkViewBase::drawRectangle start rect=%d,%d %dx%d "
           "shading=%d alpha=%d\n",
           X, Y, width, height, (int) shading, alpha);
   }
   fl_color(((FltkColor*)color)->colors[shading]);
   if (width < 0) {
      X += width;
      width = -width;
   }
   if (height < 0) {
      Y += height;
      height = -height;
   }

   int x1 = X;
   int y1 = Y;
   int x2 = X + width;
   int y2 = Y + height;

   // We only support rectangles with line width 1px, so we clip with
   // a rectangle 1px wider and higher than what we actually expose.
   // This is only really necessary for non-filled rectangles.
   clipPoint (&x1, &y1, 1);
   clipPoint (&x2, &y2, 1);

   x1 = translateCanvasXToViewX (x1);
   y1 = translateCanvasYToViewY (y1);
   x2 = translateCanvasXToViewX (x2);
   y2 = translateCanvasYToViewY (y2);

   if (filled) {
      if (alpha == 0) {
         DRAW_TIME (drawEnd);
         _MSG ("FltkViewBase::drawRectangle end skipped=transparent "
              "elapsed=%lldus\n",
              (long long)(drawEnd.tv_sec - drawStart.tv_sec) * 1000000 +
              (drawEnd.tv_usec - drawStart.tv_usec));
         return;
      }
      if (alpha < 255) {
         /* Draw a translucent rectangle without reading destination
          * pixels back. The original implementation called
          * fl_read_image() + fl_draw_image() inside draw(): reading
          * the window/offscreen back via XGetImage during a draw
          * (notably on the scroll/DRAW_PLAIN path) broke subsequent
          * repainting, leaving the window showing stale pixels.
          *
          * An intermediate implementation used fl_draw_image() with
          * D=4 (RGBA), but on FLTK 1.4.3/X11 that path draws the RGB
          * channels opaquely and drops alpha entirely (verified with a
          * minimal test program: an RGBA strip with alpha=36 over a red
          * background renders solid blue instead of blended).
          *
          * Fl_RGB_Image with 4 bytes per pixel (RGBA) DOES alpha-blend
          * through the graphics driver, both directly on the window and
          * into an fl_begin_offscreen() pixmap (also verified
          * empirically), so use it. Draw in strips to bound the
          * temporary buffer for large rectangles. */
         int rw = x2 - x1, rh = y2 - y1;
         _MSG ("FltkViewBase::drawRectangle alpha-rgba rect=%d,%d %dx%d\n",
              x1, y1, rw, rh);
         if (rw > 0 && rh > 0) {
            Fl_Color fc = ((FltkColor*)color)->colors[shading];
            uchar sr = (uchar) ((fc >> 24) & 0xff);
            uchar sg = (uchar) ((fc >> 16) & 0xff);
            uchar sb = (uchar) ((fc >> 8) & 0xff);
            int stripRows = rh < 64 ? rh : 64;
            uchar *dst = new uchar[rw * stripRows * 4];
            for (int i = 0; i < rw * stripRows; i++) {
               dst[i * 4 + 0] = sr;
               dst[i * 4 + 1] = sg;
               dst[i * 4 + 2] = sb;
               dst[i * 4 + 3] = (uchar) alpha;
            }
            for (int yy = 0; yy < rh; yy += stripRows) {
               int rows = lout::misc::min (rh - yy, stripRows);
               Fl_RGB_Image strip (dst, rw, rows, 4);
               strip.draw (x1, y1 + yy);
            }
            delete[] dst;
         }
      } else {
         fl_rectf (x1, y1, x2 - x1, y2 - y1);
      }
   } else
      fl_rect (x1, y1, x2 - x1, y2 - y1);

   if (traceAlpha) {
      DRAW_TIME (drawEnd);
      _MSG ("FltkViewBase::drawRectangle end viewRect=%d,%d %dx%d "
           "elapsed=%lldus\n", x1, y1, x2 - x1, y2 - y1,
           (long long)(drawEnd.tv_sec - drawStart.tv_sec) * 1000000 +
           (drawEnd.tv_usec - drawStart.tv_usec));
   }
}

void FltkViewBase::drawArc (core::style::Color *color,
                            core::style::Color::Shading shading, bool filled,
                            int centerX, int centerY, int width, int height,
                            int angle1, int angle2)
{
   fl_color(((FltkColor*)color)->colors[shading]);
   int x = translateCanvasXToViewX (centerX) - width / 2;
   int y = translateCanvasYToViewY (centerY) - height / 2;

   if (width <= 0 || height <= 0) {
      /* DEGENERATE ARC: fl_pie() has no guard against zero sizes and
       * calls cairo_scale (0, 0), which sets a sticky INVALID_MATRIX
       * error on the shared cairo context. Every subsequent drawing
       * operation then silently fails and the window freezes on stale
       * pixels. Skip the arc entirely. */
      _MSG ("FltkViewBase::drawArc DEGENERATE %dx%d at %d,%d filled=%d "
           "shading=%d (skipped: fl_pie would poison the cairo context)\n",
           width, height, x, y, (int) filled, (int) shading);
      return;
   }

   int alpha = ((FltkColor*)color)->alpha;
   if (filled && alpha < 255) {
      /* fl_pie() draws through fl_color(), which carries no alpha
       * component, so a translucent fill would come out fully opaque
       * (this rendered the border-radius corners of e.g. the walley.org
       * project buttons as solid light-blue squares). Rasterize the pie
       * slice into an RGBA buffer instead and blend it via Fl_RGB_Image,
       * the same mechanism drawRectangle() uses. 2x2 supersampling
       * gives the slice reasonably smooth edges. FLTK angles: 0 = 3
       * o'clock, 90 = 12 o'clock, growing counterclockwise (screen y
       * grows downwards, hence the flipped dy below). */
      if (alpha == 0) {
         _MSG ("FltkViewBase::drawArc alpha-pie rect=%d,%d %dx%d "
              "skipped=transparent\n", x, y, width, height);
         return;
      }
      Fl_Color fc = ((FltkColor*)color)->colors[shading];
      uchar sr = (uchar) ((fc >> 24) & 0xff);
      uchar sg = (uchar) ((fc >> 16) & 0xff);
      uchar sb = (uchar) ((fc >> 8) & 0xff);
      double cx = width / 2.0, cy = height / 2.0; /* relative to image */
      double rx = width / 2.0, ry = height / 2.0;
      double span = angle2 - angle1;
      if (span < 0)
         span += 360;
      bool full = span >= 360;
      _MSG ("FltkViewBase::drawArc alpha-pie rect=%d,%d %dx%d angles=%d..%d "
           "alpha=%d\n", x, y, width, height, angle1, angle2, alpha);
      uchar *buf = new uchar[width * height * 4];
      int covered = 0;
      for (int py = 0; py < height; py++) {
         for (int px = 0; px < width; px++) {
            int inside = 0;
            for (int sy = 0; sy < 2; sy++) {
               for (int sx = 0; sx < 2; sx++) {
                  double dx = px + (sx + 0.5) / 2.0 - cx;
                  double dy = cy - (py + (sy + 0.5) / 2.0); /* y up */
                  double nx = dx / rx, ny = dy / ry;
                  double r2 = nx * nx + ny * ny;
                  if (r2 > 1.0)
                     continue;
                  if (full || r2 < 1e-9) {
                     inside++;
                     continue;
                  }
                  double ang = atan2 (ny, nx) * 180.0 / 3.14159265358979323846;
                  double rel = ang - angle1;
                  while (rel < 0)
                     rel += 360;
                  while (rel >= 360)
                     rel -= 360;
                  if (rel <= span)
                     inside++;
               }
            }
            uchar *p = &buf[(py * width + px) * 4];
            p[0] = sr;
            p[1] = sg;
            p[2] = sb;
            p[3] = (uchar) (alpha * inside / 4);
            if (inside > 0)
               covered++;
         }
      }
      Fl_RGB_Image pie (buf, width, height, 4);
      pie.draw (x, y);
      delete[] buf;
      _MSG ("FltkViewBase::drawArc alpha-pie drawn rect=%d,%d %dx%d "
           "covered=%d/%d\n", x, y, width, height, covered, width * height);
      return;
   }

   fl_arc(x, y, width, height, angle1, angle2);
   if (filled) {
      // WORKAROUND: We call both fl_arc and fl_pie due to a FLTK bug
      // (STR #2703) that was present in 1.3.0.
      fl_pie(x, y, width, height, angle1, angle2);
   }
}

void FltkViewBase::drawPolygon (core::style::Color *color,
                                core::style::Color::Shading shading,
                                bool filled, bool convex, core::Point *points,
                                int npoints)
{
   if (npoints > 0) {
      fl_color(((FltkColor*)color)->colors[shading]);

      if (filled) {
         if (convex)
            fl_begin_polygon();
         else
            fl_begin_complex_polygon();
      } else
         fl_begin_loop();

      for (int i = 0; i < npoints; i++) {
         fl_vertex(translateCanvasXToViewX(points[i].x),
                   translateCanvasYToViewY(points[i].y));
      }
      if (filled) {
         if (convex)
            fl_end_polygon();
         else
            fl_end_complex_polygon();
      } else
         fl_end_loop();
   }
}

core::View *FltkViewBase::getClippingView (int x, int y, int width, int height)
{
   fl_push_clip (translateCanvasXToViewX (x), translateCanvasYToViewY (y),
                 width, height);
   return this;
}

void FltkViewBase::mergeClippingView (core::View *clippingView)
{
   fl_pop_clip ();
}

#if FL_API_VERSION >= 10400
/* Clamp per-corner radii to half the box dimensions (and at 0), and
 * normalize corners: a corner with either radius zero is sharp (both
 * radii zeroed), which keeps the path construction simple and avoids
 * cairo_scale(0, ...) poisoning the context. r[8] = [tl_h, tl_v,
 * tr_h, tr_v, br_h, br_v, bl_h, bl_v]. */
static void clampRadii (int r[8], int width, int height)
{
   for (int k = 0; k < 8; k++) {
      int dim = (k % 2 == 0) ? width : height;
      if (r[k] > dim / 2)
         r[k] = dim / 2;
      if (r[k] < 0)
         r[k] = 0;
   }
   for (int c = 0; c < 4; c++)
      if (r[c * 2] <= 0 || r[c * 2 + 1] <= 0)
         r[c * 2] = r[c * 2 + 1] = 0;
}

/* Build an elliptical rounded-rectangle path with per-corner radii on
 * the given cairo context. (x1,y1)-(x2,y2) is the box in the current
 * user space; r[8] holds the clamped per-corner radii. Each corner
 * arc is built in a translated+scaled coordinate system (the standard
 * cairo idiom for elliptical arcs). Angles: 0 = 3 o'clock, growing
 * clockwise on screen (y grows downwards). An all-zero radii array
 * yields a plain rectangle path. */
static void buildRoundedPath (cairo_t *cr, double x1, double y1,
                              double x2, double y2, const int r[8])
{
   double tlh = r[0], tlv = r[1], trh = r[2], trv = r[3];
   double brh = r[4], brv = r[5], blh = r[6], blv = r[7];

   cairo_new_path (cr);
   cairo_move_to (cr, x1 + tlh, y1);
   cairo_line_to (cr, x2 - trh, y1);
   if (trh > 0) {
      cairo_save (cr);
      cairo_translate (cr, x2 - trh, y1 + trv);
      cairo_scale (cr, trh, trv);
      cairo_arc (cr, 0, 0, 1, -M_PI / 2, 0);
      cairo_restore (cr);
   }
   cairo_line_to (cr, x2, y2 - brv);
   if (brh > 0) {
      cairo_save (cr);
      cairo_translate (cr, x2 - brh, y2 - brv);
      cairo_scale (cr, brh, brv);
      cairo_arc (cr, 0, 0, 1, 0, M_PI / 2);
      cairo_restore (cr);
   }
   cairo_line_to (cr, x1 + blh, y2);
   if (blh > 0) {
      cairo_save (cr);
      cairo_translate (cr, x1 + blh, y2 - blv);
      cairo_scale (cr, blh, blv);
      cairo_arc (cr, 0, 0, 1, M_PI / 2, M_PI);
      cairo_restore (cr);
   }
   cairo_line_to (cr, x1, y1 + tlv);
   if (tlh > 0) {
      cairo_save (cr);
      cairo_translate (cr, x1 + tlh, y1 + tlv);
      cairo_scale (cr, tlh, tlv);
      cairo_arc (cr, 0, 0, 1, M_PI, 3 * M_PI / 2);
      cairo_restore (cr);
   }
   cairo_close_path (cr);
}
#endif

void FltkViewBase::pushRoundedClip (int x, int y, int width, int height,
                                    const int radii[8])
{
#if FL_API_VERSION >= 10400
   /* Clip subsequent drawing to an elliptical rounded rectangle with
    * per-corner radii, used for CSS border-radius on replaced content
    * (e.g. github.com avatars with border-radius:50% must render as
    * circles). FLTK's own clip is rectangular only, so build the path
    * on the shared cairo context (fl_cairo_gc()); FLTK drawing
    * operations use the same context and honour the clip. Coordinates
    * are translated from canvas to view space like the other drawing
    * methods. */
   cairo_t *cr = fl_cairo_gc ();
   if (!cr || width <= 0 || height <= 0)
      return;

   int r[8];
   memcpy (r, radii, sizeof (r));
   clampRadii (r, width, height);

   cairo_save (cr);
   roundedClipDepth++;
   buildRoundedPath (cr,
                     translateCanvasXToViewX (x),
                     translateCanvasYToViewY (y),
                     translateCanvasXToViewX (x) + width,
                     translateCanvasYToViewY (y) + height, r);
   cairo_clip (cr);
   _MSG ("FltkViewBase::pushRoundedClip rect=%d,%d %dx%d "
         "r=%d/%d,%d/%d,%d/%d,%d/%d depth=%d\n",
         x, y, width, height, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7],
         roundedClipDepth);
#endif
}

void FltkViewBase::popRoundedClip ()
{
#if FL_API_VERSION >= 10400
   if (roundedClipDepth <= 0)
      return;
   cairo_t *cr = fl_cairo_gc ();
   if (cr) {
      cairo_restore (cr);
      roundedClipDepth--;
      _MSG ("FltkViewBase::popRoundedClip depth=%d\n", roundedClipDepth);
   }
#endif
}

bool FltkViewBase::fillRoundedRect (core::style::Color *color,
                                    core::style::Color::Shading shading,
                                    int x, int y, int width, int height,
                                    const int radii[8])
{
#if FL_API_VERSION >= 10400
   /* Fill an elliptical rounded rectangle with per-corner radii, used
    * for CSS backgrounds with border-radius. Unlike the rectangle
    * drawing methods (which clamp coordinates via clipPoint), a cairo
    * fill is not limited to the exposed region automatically, so
    * restrict it to the expose area explicitly. */
   cairo_t *cr = fl_cairo_gc ();
   if (!cr || width <= 0 || height <= 0)
      return false;

   FltkColor *fc = (FltkColor*)color;
   int c = fc->colors[shading];
   double sa = fc->alpha / 255.0;
   if (sa <= 0)
      return true; /* fully transparent: nothing to draw, but handled */

   int r[8];
   memcpy (r, radii, sizeof (r));
   clampRadii (r, width, height);

   cairo_save (cr);
   if (exposeArea) {
      cairo_rectangle (cr,
                       translateCanvasXToViewX (exposeArea->x),
                       translateCanvasYToViewY (exposeArea->y),
                       exposeArea->width, exposeArea->height);
      cairo_clip (cr);
   }
   buildRoundedPath (cr,
                     translateCanvasXToViewX (x),
                     translateCanvasYToViewY (y),
                     translateCanvasXToViewX (x) + width,
                     translateCanvasYToViewY (y) + height, r);
   /* FltkColor packs R/G/B in bits 24/16/8 of colors[] (see
    * FltkColor::FltkColor); alpha is separate. */
   cairo_set_source_rgba (cr,
                          ((c >> 24) & 0xff) / 255.0,
                          ((c >> 16) & 0xff) / 255.0,
                          ((c >> 8) & 0xff) / 255.0,
                          sa);
   cairo_fill (cr);
   cairo_restore (cr);
   _MSG ("FltkViewBase::fillRoundedRect rect=%d,%d %dx%d alpha=%d\n",
         x, y, width, height, fc->alpha);
   return true;
#else
   return false;
#endif
}

// ----------------------------------------------------------------------

FltkWidgetView::FltkWidgetView (int x, int y, int w, int h,
                                const char *label):
   FltkViewBase (x, y, w, h, label)
{
}

FltkWidgetView::~FltkWidgetView ()
{
}

void FltkWidgetView::drawText (core::style::Font *font,
                               core::style::Color *color,
                               core::style::Color::Shading shading,
                               int X, int Y, const char *text, int len)
{
   //printf ("drawText (..., %d, %d, '", X, Y);
   //for (int i = 0; i < len; i++)
   //   putchar (text[i]);
   //printf ("'\n");

   FltkFont *ff = (FltkFont*)font;
   fl_font(ff->font, ff->size);
   fl_color(((FltkColor*)color)->colors[shading]);

   if (!font->letterSpacing && !font->fontVariant) {
      fl_draw(text, len,
              translateCanvasXToViewX (X), translateCanvasYToViewY (Y));
   } else {
      /* Nonzero letter spacing adjustment, draw each glyph individually */
      int viewX = translateCanvasXToViewX (X),
          viewY = translateCanvasYToViewY (Y);
      int curr = 0, next = 0, nb;
      char chbuf[4];
      int c, cu, width;

      if (font->fontVariant == core::style::FONT_VARIANT_SMALL_CAPS) {
         int sc_fontsize = lout::misc::roundInt(ff->size * 0.78);
         for (curr = 0; next < len; curr = next) {
            next = theLayout->nextGlyph(text, curr);
            c = fl_utf8decode(text + curr, text + next, &nb);
            if ((cu = fl_toupper(c)) == c) {
               /* already uppercase, just draw the character */
               fl_font(ff->font, ff->size);
               width = (int)fl_width(text + curr, next - curr);
               if (curr && width)
                  viewX += font->letterSpacing;
               fl_draw(text + curr, next - curr, viewX, viewY);
               viewX += width;
            } else {
               /* make utf8 string for converted char */
               nb = fl_utf8encode(cu, chbuf);
               fl_font(ff->font, sc_fontsize);
               width = (int)fl_width(chbuf, nb);
               if (curr && width)
                  viewX += font->letterSpacing;
               fl_draw(chbuf, nb, viewX, viewY);
               viewX += width;
            }
         }
      } else {
         while (next < len) {
            next = theLayout->nextGlyph(text, curr);
            width = (int)fl_width(text + curr, next - curr);
            if (curr && width)
               viewX += font->letterSpacing;
            fl_draw(text + curr, next - curr, viewX, viewY);
            viewX += width;
            curr = next;
         }
      }
   }
}

/*
 * "simple" in that it ignores letter-spacing, etc. This was added for image
 * alt text where none of that matters.
 */
void FltkWidgetView::drawSimpleWrappedText (core::style::Font *font,
                                            core::style::Color *color,
                                           core::style::Color::Shading shading,
                                            int X, int Y, int W, int H,
                                            const char *text)
{
   FltkFont *ff = (FltkFont*)font;
   fl_font(ff->font, ff->size);
   fl_color(((FltkColor*)color)->colors[shading]);
   fl_draw(text,
           translateCanvasXToViewX (X), translateCanvasYToViewY (Y),
           W, H, FL_ALIGN_TOP|FL_ALIGN_LEFT|FL_ALIGN_WRAP, NULL, 0);
}

void FltkWidgetView::drawImage (core::Imgbuf *imgbuf, int xRoot, int yRoot,
                              int X, int Y, int width, int height)
{
   ((FltkImgbuf*)imgbuf)->draw (this,
                                translateCanvasXToViewX (xRoot),
                                translateCanvasYToViewY (yRoot),
                                X, Y, width, height);
}

bool FltkWidgetView::usesFltkWidgets ()
{
   return true;
}

void FltkWidgetView::addFltkWidget (Fl_Widget *widget,
                                    core::Allocation *allocation)
{
   allocateFltkWidget (widget, allocation);
   add (widget);
}

void FltkWidgetView::removeFltkWidget (Fl_Widget *widget)
{
   remove (widget);
}

void FltkWidgetView::allocateFltkWidget (Fl_Widget *widget,
                                       core::Allocation *allocation)
{
   widget->resize (translateCanvasXToViewX (allocation->x),
      translateCanvasYToViewY (allocation->y),
      allocation->width,
      allocation->ascent + allocation->descent);
}

void FltkWidgetView::drawFltkWidget (Fl_Widget *widget,
                                   core::Rectangle *area)
{
   draw_child (*widget);
   draw_outside_label(*widget);
}

} // namespace fltk
} // namespace dw
