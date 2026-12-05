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

#ifndef _R3DSHADER_H_
#define _R3DSHADER_H_

#include <GL/glew.h>
#include "Util/NewConfig.h"
#include "Model.h"
#include <map>
#include <string>

namespace New3D {

// Batched drawing (see CNew3D::BuildBatches): the per-model and per-mesh
// uniforms of each draw live in one record of a shader storage buffer, indexed
// by a per-draw vertex attribute taken from the draw's base instance, so a whole
// viewport's meshes can go out in a single glMultiDrawArraysIndirect.
// Layout matches std430 "PerDraw" in R3DShader.cpp (144 bytes).
struct PerDraw
{
	float	modelMat[16];
	int		baseTexInfo[4];
	int		textureWrapMode[2];
	float	modelScale;
	float	nodeAlpha;
	int		flags;
	int		texturePage;
	int		microTextureID;
	int		baseTexType;
	float	microTextureMinLOD;
	float	specularValue;
	float	shininess;
	float	fogIntensity;
	float	layerDepthBias;
	int		firstVertex;	// BatchedDraws = 1: the mesh's first vertex in the VBO
	int		runFirst;		// BatchedDraws = 1, in the record of a call's run N (its Nth record): the run's records,
	int		runLast;		// relative to the uniform range
};
static_assert(sizeof(PerDraw) == 144, "PerDraw must match the std430 layout");


class R3DShader
{
public:
	// Batched direct path: the most PerDraw records one call reads, from a uniform block (64 KB at most). Kept
	// small because a driver may flush the bound range for every draw (the PS5's does); a storage buffer would
	// also keep its draws out of the PS5 driver's batched path.
	static constexpr int kUniformDraws = 64;

	R3DShader(const Util::Config::Node &config);

	bool	LoadShader			(const char* vertexShader = nullptr, const char* fragmentShader = nullptr);
	void	UnloadShader		();
	void	SetMeshUniforms		(const Mesh* m);
	void	SetModelStates		(const Model* model);
	void	SetViewportUniforms	(const Viewport *vp);
	void	Start				();
	void	SetShader			(bool enable = true);
	GLint	GetVertexAttribPos	(const std::string& attrib);
	bool	Batched				() const { return m_batchMode != 0; }
	bool	BatchedIndirect		() const { return m_batchMode == 2; }
	void	SetDrawIDBase		(int base);		// batched direct path: PerDraw index of the multi-draw's first draw
	static void FillPerDraw		(const Model* model, const Mesh* m, PerDraw& out);
	void	SetStencilState		(int state);
	void	SetTextureUnits		();				// batched path: textureBank[0], [1] = units 0, 1 (SetMeshUniforms() does this when dirty)	// batched path: 0 = non-layered, 1 = non-layered no-LOS-return, 2 = layered

private:

	void PrintShaderResult(GLuint shader);
	void PrintProgramResult(GLuint program);

	// run-time config
	const Util::Config::Node &m_config;
	int m_batchMode = 0;			// BatchedDraws: 0 = a draw per mesh, 1 = glMultiDrawArrays + gl_DrawID, 2 = glMultiDrawArraysIndirect + base instance
	GLint m_locDrawIDBase = -1;

	// shader IDs
	GLuint m_shaderProgram;
	GLuint m_vertexShader;
	GLuint m_geoShader;
	GLuint m_fragmentShader;

	// mesh uniform locations
	GLint m_locTextureBank[2];		// 2 banks
	GLint m_locTexture1Enabled;		// base texture
	GLint m_locTexture2Enabled;		// micro texture
	GLint m_locTexturePage;
	GLint m_locTextureAlpha;
	GLint m_locAlphaTest;
	GLint m_locTransEdge = -1;
	GLint m_locMicroTexMinLOD;
	GLint m_locMicroTexID;
	GLint m_locBaseTexInfo;
	GLint m_locBaseTexType;
	GLint m_locTextureInverted;
	GLint m_locTexWrapMode;
	GLint m_locTranslatorMap;
	GLint m_locLayerDepthBias;

	// cached mesh values
	bool	m_textured1;
	bool	m_textured2;
	bool	m_textureAlpha;		// use alpha in texture
	bool	m_alphaTest;		// discard fragment based on alpha (ogl does this with fixed function)
	bool	m_transEdge = false;	// edge on translucency
	float	m_fogIntensity;
	bool	m_lightEnabled;
	float	m_shininess;
	float	m_specularValue;
	bool	m_specularEnabled;
	bool	m_fixedShading;
	bool	m_smoothShading;
	bool	m_translatorMap;
	bool	m_polyAlpha;
	int		m_texturePage;

	bool	m_layered;
	bool	m_noLosReturn;
	bool	m_transLayer = false;
	float	m_microTexMinLOD;
	int		m_microTexID;
	int		m_baseTexInfo[4];
	int		m_baseTexType;
	int		m_texWrapMode[2];
	bool	m_textureInverted;

	// cached model values
	float	m_modelScale;
	float	m_nodeAlpha;
	int		m_transX;
	int		m_transY;
	int		m_transPage;

	// are our cache values dirty
	bool	m_dirtyMesh;
	bool	m_dirtyModel;

	// viewport uniform locations
	GLint m_locFogIntensity;
	GLint m_locFogDensity;
	GLint m_locFogStart;
	GLint m_locFogColour;
	GLint m_locFogAttenuation;
	GLint m_locFogAmbient;
	GLint m_locProjMat;
	GLint m_locCota;

	// lighting / other
	GLint m_locLighting;
	GLint m_locLightEnabled;
	GLint m_locSunClamp;
	GLint m_locIntensityClamp;
	GLint m_locShininess;
	GLint m_locSpecularValue;
	GLint m_locSpecularEnabled;
	GLint m_locFixedShading;
	GLint m_locSmoothShading;

	GLint m_locSpotEllipse;
	GLint m_locSpotRange;
	GLint m_locSpotColor;
	GLint m_locSpotFogColor;

	// model uniforms
	GLint m_locModelScale;
	GLint m_locNodeAlpha;
	GLint m_locModelMat;

	// global uniforms
	GLint m_locStep15Luminous;
	GLint m_locTransLayer = -1;

	// vertex attribute position cache
	std::map<std::string, GLint> m_vertexLocCache;

};


} // New3D

#endif