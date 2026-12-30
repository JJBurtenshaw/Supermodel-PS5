/**
 ** Supermodel
 ** A Sega Model Series Arcade Emulator.
 **
 ** This file is part of Supermodel.
 **
 ** Supermodel is free software: you can redistribute it and/or modify it under
 ** the terms of the GNU General Public License as published by the Free
 ** Software Foundation, either version 3 of the License, or (at your option)
 ** any later version.
 **
 ** Supermodel is distributed in the hope that it will be useful, but WITHOUT
 ** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 ** FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 ** more details.
 **
 ** You should have received a copy of the GNU General Public License along
 ** with Supermodel.  If not, see <http://www.gnu.org/licenses/>.
 **/

/*
 * Model3Split.h
 *
 * The pictures of several Model 3 machines in one display (linked cabinets on
 * a split screen, Model3/LinkedModel3.h). Each machine has a 2D and a 3D
 * renderer of its own, which draw as if their part of the display were all of
 * it.
 *
 * CModel3Split is the interface; there is one for OpenGL (CreateGLModel3Split)
 * and one for Vulkan (PS5VkModel3::CreateSplit).
 */

#ifndef INCLUDED_MODEL3SPLIT_H
#define INCLUDED_MODEL3SPLIT_H

#include "Graphics/IRender2D.h"
#include "Graphics/IRender3D.h"
#include <algorithm>
#include <functional>
#include <vector>

/*
 * The parts of the display: two side by side, three or four in two rows of
 * two, with a black line between them. Y is measured from the bottom, as
 * OpenGL does. The machine's 4:3 picture is centred in its cell, or stretched
 * to it.
 */
struct SplitCell
{
  unsigned x, y, w, h;                  // the cell in the display
  unsigned picX, picY, picW, picH;      // the picture in the cell

  static std::vector<SplitCell> Layout(unsigned players, unsigned totalXRes, unsigned totalYRes, bool stretch)
  {
    const unsigned columns = players > 1 ? 2 : 1;
    const unsigned rows = players > 2 ? 2 : 1;
    const unsigned gap = std::max(2u, totalYRes / 270);
    const unsigned w = (totalXRes - gap * (columns - 1)) / columns;
    const unsigned h = (totalYRes - gap * (rows - 1)) / rows;
    const unsigned picW = stretch ? w : std::min(w, h * 496 / 384);
    const unsigned picH = stretch ? h : std::min(h, w * 384 / 496);
    std::vector<SplitCell> cells;
    for (unsigned i = 0; i < players; i++)
      cells.push_back({ (i % columns) * (w + gap), (rows - 1 - i / columns) * (h + gap), w, h,
                        (w - picW) / 2, (h - picH) / 2, picW, picH });
    return cells;
  }
};

// As a renderer it is only a place holder: each machine is given its own
class CModel3Split: public IRender2D
{
public:
  virtual unsigned Players() const = 0;
  virtual IRender2D *Cell2D(unsigned i) = 0;
  virtual IRender3D *Cell3D(unsigned i) = 0;

  // Around the drawing of machine i's frame. The machines draw in order.
  virtual void BeginCell(unsigned i) = 0;
  virtual void EndCell(unsigned i) = 0;

  void BeginFrame(void) override {}
  void PreRenderFrame(void) override {}
  void RenderFrameBottom(void) override {}
  void RenderFrameTop(void) override {}
  void EndFrame(void) override {}
};

// wide: the WideScreen option. make2D and make3D create one machine's renderers
CModel3Split *CreateGLModel3Split(unsigned players, bool stretch, bool wide, std::function<IRender2D *()> make2D, std::function<IRender3D *()> make3D);

#endif  // INCLUDED_MODEL3SPLIT_H
