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
 * SplitRender.h
 *
 * Header file for CSplitRender: the pictures of several Model 1/2 machines in
 * one display (linked cabinets on a split screen, Model2/LinkedModel2.h).
 *
 * Each machine has a CModel1Render of its own, drawing in its cell of the
 * display: two side by side, three or four in two rows of two. The machine's
 * 4:3 picture is centred in the cell, or stretched to it; with wide screen the
 * 3D fills the cell's width where the cell is wider than 4:3.
 */

#ifndef INCLUDED_SPLITRENDER_H
#define INCLUDED_SPLITRENDER_H

#include "Graphics/IRender2D.h"
#include "Graphics/Model1Render.h"
#include <memory>
#include <vector>

class CSplitRender: public IRender2D
{
public:
  // stretch: each picture fills its cell, out of its shape
  CSplitRender(unsigned players, bool stretch);

  unsigned Players() const { return unsigned(m_cells.size()); }
  CModel1Render *Cell(unsigned i) { return m_cells[i].get(); }

  // Draws one frame of each machine, in the order of the cells
  void DrawFrames(const std::vector<const CModel1Render::VideoFrame *> &frames);

  // IRender2D. The cells divide the whole display (totalXRes x totalYRes); the
  // viewable area isn't used.
  Result Init(unsigned xOffset, unsigned yOffset, unsigned xRes, unsigned yRes, unsigned totalXRes, unsigned totalYRes, unsigned aaTarget, UpscaleMode upscaleMode) override;
  void BeginFrame(void) override {}
  void PreRenderFrame(void) override {}
  void RenderFrameBottom(void) override {}
  void RenderFrameTop(void) override {}
  void EndFrame(void) override {}

private:
  std::vector<std::unique_ptr<CModel1Render>> m_cells;
  bool m_stretch;
};

#endif  // INCLUDED_SPLITRENDER_H
