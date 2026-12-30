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
 * SplitRender.cpp
 *
 * Implementation of CSplitRender. See SplitRender.h.
 */

#include "Graphics/SplitRender.h"
#include <algorithm>

CSplitRender::CSplitRender(unsigned players, bool stretch)
  : m_stretch(stretch)
{
  for (unsigned i = 0; i < players; i++)
    m_cells.push_back(std::make_unique<CModel1Render>());
}

Result CSplitRender::Init(unsigned, unsigned, unsigned, unsigned, unsigned totalXRes, unsigned totalYRes, unsigned aaTarget, UpscaleMode upscaleMode)
{
  const unsigned columns = m_cells.size() > 1 ? 2 : 1;
  const unsigned rows = m_cells.size() > 2 ? 2 : 1;
  const unsigned gap = std::max(2u, totalYRes / 270);   // a black line between the cells
  const unsigned cellW = (totalXRes - gap * (columns - 1)) / columns;
  const unsigned cellH = (totalYRes - gap * (rows - 1)) / rows;
  for (unsigned i = 0; i < m_cells.size(); i++)
  {
    const unsigned x = (i % columns) * (cellW + gap);
    const unsigned y = (rows - 1 - i / columns) * (cellH + gap);   // (from the bottom)
    unsigned w = cellW, h = cellH;
    if (!m_stretch)
    {
      w = std::min(cellW, cellH * Model1::SCREEN_WIDTH / Model1::SCREEN_HEIGHT);
      h = std::min(cellH, cellW * Model1::SCREEN_HEIGHT / Model1::SCREEN_WIDTH);
    }
    m_cells[i]->SetCell(x, y, cellW, cellH);
    if (Result::OKAY != m_cells[i]->Init(x + (cellW - w) / 2, y + (cellH - h) / 2, w, h, totalXRes, totalYRes, aaTarget, upscaleMode))
      return Result::FAIL;
  }
  return Result::OKAY;
}

void CSplitRender::DrawFrames(const std::vector<const CModel1Render::VideoFrame *> &frames)
{
  std::vector<CModel1Render *> renderers;
  for (auto &cell : m_cells)
    renderers.push_back(cell.get());
  CModel1Render::DrawFrames(renderers, frames);
}
