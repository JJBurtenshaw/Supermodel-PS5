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
 * GLModel3Split.cpp
 *
 * The OpenGL CModel3Split (see Model3Split.h). Every machine draws in a frame
 * buffer of its cell's size, which is then copied to the display.
 */

#include "Graphics/Model3Split.h"
#include "Supermodel.h"
#include <GL/glew.h>
#include <memory>

namespace
{

class CGLModel3Split final: public CModel3Split
{
public:
  CGLModel3Split(unsigned players, bool stretch, bool wide, const std::function<IRender2D *()> &make2D, const std::function<IRender3D *()> &make3D)
    : m_cells(players), m_stretch(stretch), m_wide(wide)
  {
    for (Cell &cell : m_cells)
    {
      cell.render2D.reset(make2D());
      cell.render3D.reset(make3D());
    }
  }

  ~CGLModel3Split() override
  {
    DeleteBuffers();
  }

  unsigned Players() const override { return unsigned(m_cells.size()); }
  IRender2D *Cell2D(unsigned i) override { return m_cells[i].render2D.get(); }
  IRender3D *Cell3D(unsigned i) override { return m_cells[i].render3D.get(); }

  Result Init(unsigned, unsigned, unsigned, unsigned, unsigned totalXRes, unsigned totalYRes, unsigned aaTarget, UpscaleMode upscaleMode) override
  {
    DeleteBuffers();
    m_target = aaTarget;
    m_totalXRes = totalXRes;
    m_totalYRes = totalYRes;
    const std::vector<SplitCell> layout = SplitCell::Layout(Players(), totalXRes, totalYRes, m_stretch);
    for (size_t i = 0; i < m_cells.size(); i++)
    {
      Cell &cell = m_cells[i];
      cell.at = layout[i];
      const SplitCell &at = cell.at;
      glGenRenderbuffers(2, cell.buffers);
      glBindRenderbuffer(GL_RENDERBUFFER, cell.buffers[0]);
      glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, at.w, at.h);
      glBindRenderbuffer(GL_RENDERBUFFER, cell.buffers[1]);
      glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, at.w, at.h);
      glBindRenderbuffer(GL_RENDERBUFFER, 0);
      glGenFramebuffers(1, &cell.fbo);
      glBindFramebuffer(GL_FRAMEBUFFER, cell.fbo);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, cell.buffers[0]);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, cell.buffers[1]);
      const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      if (status != GL_FRAMEBUFFER_COMPLETE)
        return ErrorLog("Split screen: no frame buffer for player %u (%04X).", unsigned(i + 1), status);
      if (Result::OKAY != cell.render2D->Init(at.picX, at.picY, at.picW, at.picH, at.w, at.h, cell.fbo, upscaleMode) ||
          Result::OKAY != cell.render3D->Init(at.picX, at.picY, at.picW, at.picH, at.w, at.h, cell.fbo))
        return Result::FAIL;
    }
    return Result::OKAY;
  }

  void BeginCell(unsigned i) override
  {
    // As the OSD layer sets it for one machine: the 2D and 3D layers are 2
    // pixels (of 384) out of step at the edges
    const SplitCell &at = m_cells[i].at;
    const unsigned correction = unsigned(at.picH / 384. * 2. + 0.5);
    if (i == 0)
      glGetIntegerv(GL_SCISSOR_BOX, m_scissor);
    if (m_wide)
      glScissor(0, correction, at.w, at.h - correction * 2);
    else
      glScissor(at.picX + correction, at.picY + correction, at.picW - correction * 2, at.picH - correction * 2);
  }

  void EndCell(unsigned i) override
  {
    const SplitCell &at = m_cells[i].at;
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, m_target);
    if (i == 0)
    {
      glViewport(0, 0, m_totalXRes, m_totalYRes);
      glClearColor(0, 0, 0, 0);
      glClear(GL_COLOR_BUFFER_BIT);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_cells[i].fbo);
    glBlitFramebuffer(0, 0, at.w, at.h, at.x, at.y, at.x + at.w, at.y + at.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_SCISSOR_TEST);
    if (i + 1 == m_cells.size())
      glScissor(m_scissor[0], m_scissor[1], m_scissor[2], m_scissor[3]);
  }

private:
  struct Cell
  {
    std::unique_ptr<IRender2D> render2D;
    std::unique_ptr<IRender3D> render3D;
    SplitCell at = {};
    GLuint fbo = 0;
    GLuint buffers[2] = {};   // colour, depth and stencil
  };

  void DeleteBuffers()
  {
    for (Cell &cell : m_cells)
      if (cell.fbo)
      {
        glDeleteFramebuffers(1, &cell.fbo);
        glDeleteRenderbuffers(2, cell.buffers);
        cell.fbo = 0;
      }
  }

  std::vector<Cell> m_cells;
  bool m_stretch;
  bool m_wide;
  GLuint m_target = 0;
  unsigned m_totalXRes = 0;
  unsigned m_totalYRes = 0;
  GLint m_scissor[4] = {};
};

} // namespace

CModel3Split *CreateGLModel3Split(unsigned players, bool stretch, bool wide, std::function<IRender2D *()> make2D, std::function<IRender3D *()> make3D)
{
  return new CGLModel3Split(players, stretch, wide, make2D, make3D);
}
