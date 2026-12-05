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

#include "R3DShader.h"
#include "R3DShaderQuads.h"
#include "R3DShaderTriangles.h"
#include "R3DShaderCommon.h"
#include <cstring>
#include <string>

// having 2 sets of shaders to maintain is really less than ideal
// but hopefully not too many breaking changes at this point

namespace New3D {

namespace {

// Per-draw uniforms that the batched path reads from the PerDraw buffer instead.
const char* const kPerDrawNames[] = {
	"modelMat", "modelScale", "nodeAlpha", "translatorMap",
	"textureEnabled", "microTexture", "microTextureMinLOD", "microTextureID", "baseTexInfo", "baseTexType",
	"textureInverted", "textureAlpha", "alphaTest", "transLayer", "transEdge", "textureWrapMode", "texturePage",
	"lightEnabled", "specularEnabled", "specularValue", "shininess", "fogIntensity", "fixedShading",
	"smoothShading", "layerDepthBias",
};

const char* const kPerDrawBlock = R"glsl(
struct PerDraw
{
	mat4	pdModelMat;
	ivec4	pdBaseTexInfo;
	ivec2	pdTextureWrapMode;
	float	pdModelScale;
	float	pdNodeAlpha;
	int		pdFlags;
	int		pdTexturePage;
	int		pdMicroTextureID;
	int		pdBaseTexType;
	float	pdMicroTextureMinLOD;
	float	pdSpecularValue;
	float	pdShininess;
	float	pdFogIntensity;
	float	pdLayerDepthBias;
	int		pdFirstVertex;
	int		pdRunFirst;
	int		pdRunLast;
};
@PERDRAW_DECL@
#define modelMat			(PD.pdModelMat)
#define modelScale			(PD.pdModelScale)
#define nodeAlpha			(PD.pdNodeAlpha)
#define translatorMap		((PD.pdFlags & 1) != 0)
#define textureEnabled		((PD.pdFlags & 2) != 0)
#define microTexture		((PD.pdFlags & 4) != 0)
#define textureInverted		((PD.pdFlags & 8) != 0)
#define textureAlpha		((PD.pdFlags & 16) != 0)
#define alphaTest			((PD.pdFlags & 32) != 0)
#define transLayer			((PD.pdFlags & 64) != 0)
#define transEdge			((PD.pdFlags & 128) != 0)
#define lightEnabled		((PD.pdFlags & 256) != 0)
#define specularEnabled		((PD.pdFlags & 512) != 0)
#define fixedShading		((PD.pdFlags & 1024) != 0)
#define smoothShading		((PD.pdFlags & 2048) != 0)
#define microTextureMinLOD	(PD.pdMicroTextureMinLOD)
#define microTextureID		(PD.pdMicroTextureID)
#define baseTexInfo			(PD.pdBaseTexInfo)
#define baseTexType			(PD.pdBaseTexType)
#define textureWrapMode		(PD.pdTextureWrapMode)
#define texturePage			(PD.pdTexturePage)
#define specularValue		(PD.pdSpecularValue)
#define shininess			(PD.pdShininess)
#define fogIntensity		(PD.pdFogIntensity)
#define layerDepthBias		(PD.pdLayerDepthBias)
)glsl";

// True for a line declaring one of the per-draw uniforms ("uniform <type> <name>;").
bool IsPerDrawUniformLine(const std::string& line)
{
	size_t p = line.find_first_not_of(" \t");
	if (p == std::string::npos || line.compare(p, 8, "uniform ") != 0) {
		return false;
	}
	size_t semi = line.find(';', p);
	if (semi == std::string::npos) {
		return false;
	}
	size_t end = line.find_last_not_of(" \t", semi - 1);
	size_t start = line.find_last_of(" \t", end);
	if (end == std::string::npos || start == std::string::npos) {
		return false;
	}
	std::string name = line.substr(start + 1, end - start);
	for (const char* n : kPerDrawNames) {
		if (name == n) {
			return true;
		}
	}
	return false;
}

enum class Stage { Vertex, VertexToGeometry, Geometry, Fragment, FragmentTail };

// Rewrites one shader source string for the batched path: GLSL 4.30, the
// per-draw uniforms removed and replaced by the PerDraw block, and the draw
// index carried from the vertex shader (attribute inDrawID) to the fragment
// shader (flat fsDrawID), through the geometry shader when there is one.
std::string MakeBatchedSource(const char* source, Stage stage, bool indirect)
{
	std::string out;
	std::string text(source);
	size_t pos = 0;
	while (pos <= text.size()) {
		size_t nl = text.find('\n', pos);
		std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
		if (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		if (line.find("#version") != std::string::npos) {
			out += "#version 430 core\n";
			if ((stage == Stage::Vertex || stage == Stage::VertexToGeometry) && !indirect) {
				// direct multi-draw: the draw's index within the call, plus the call's first PerDraw index
				out += "#extension GL_ARB_shader_draw_parameters : require\n";
				out += "uniform int drawIDBase;\n";
				out += "uint gDrawID;\n";
				out += "#define inDrawID gDrawID\n";
			}
			if (stage == Stage::Vertex || stage == Stage::VertexToGeometry) {
				if (indirect) {
					out += "in uint inDrawID;\n";
				}
				out += stage == Stage::Vertex ? "flat out uint fsDrawID;\n" : "flat out uint vsDrawID;\n";
				out += "#define PD perDraw[inDrawID]\n";
			}
			else if (stage == Stage::Geometry) {
				out += "flat in uint vsDrawID[];\nflat out uint fsDrawID;\n";
				out += "#define PD perDraw[vsDrawID[0]]\n";
				out += "#define EmitVertex() { fsDrawID = vsDrawID[0]; EmitVertex(); }\n";
			}
			else {
				out += "flat in uint fsDrawID;\n";
				out += "#define PD perDraw[fsDrawID]\n";
			}
			{	// indirect: one SSBO for the frame; direct: a uniform block, bound per call to a range of the same buffer
				std::string block(kPerDrawBlock);
				const std::string decl = indirect
					? std::string("layout(std430, binding = 0) readonly buffer PerDrawBuffer { PerDraw perDraw[]; };")
					: "layout(std140, binding = 0) uniform PerDrawBlock { PerDraw perDraw[" + std::to_string(R3DShader::kUniformDraws) + "]; };";
				block.replace(block.find("@PERDRAW_DECL@"), std::strlen("@PERDRAW_DECL@"), decl);
				out += block;
			}
		}
		else if (line.find("texBiLinear(textureBank[") != std::string::npos) {
			// The bank index now varies within a multi-draw, and a sampler array may only be indexed with a
			// dynamically uniform value: select the bank with a branch instead.
			//   x = texBiLinear(textureBank[EXPR], ARGS);  ->  x = ((EXPR) == 0 ? texBiLinear(textureBank[0], ARGS) : texBiLinear(textureBank[1], ARGS));
			size_t call = line.find("texBiLinear(textureBank[");
			size_t open = call + std::strlen("texBiLinear(textureBank[");
			int depth = 1;
			size_t close = open;
			for (; close < line.size() && depth; close++) {
				if (line[close] == '[') depth++;
				if (line[close] == ']') depth--;
			}
			close--;	// at the matching ']'
			size_t end = line.rfind(");");
			std::string expr = line.substr(open, close - open);
			std::string args = line.substr(close + 1, end - (close + 1));	// ", ARGS"
			out += line.substr(0, call);
			out += "((" + expr + ") == 0 ? texBiLinear(textureBank[0]" + args + ") : texBiLinear(textureBank[1]" + args + "));\n";
		}
		else if (IsPerDrawUniformLine(line)) {
			// dropped: comes from the PerDraw block
		}
		else if ((stage == Stage::Vertex || stage == Stage::VertexToGeometry) && line.find("void main(") != std::string::npos) {
			out += "void mainBody();\n";
			if (!indirect) {
				// a draw is a run of meshes next to each other in the VBO: find this vertex's mesh by its first vertex
				out += "uint FindDrawID()\n{\n"
					"\tint run = drawIDBase + gl_DrawIDARB;\n"
					"\tint lo = perDraw[run].pdRunFirst, hi = perDraw[run].pdRunLast;\n"
					"\twhile (lo < hi) {\n"
					"\t\tint mid = (lo + hi + 1) >> 1;\n"
					"\t\tif (perDraw[mid].pdFirstVertex <= gl_VertexID) lo = mid; else hi = mid - 1;\n"
					"\t}\n"
					"\treturn uint(lo);\n}\n";
			}
			out += "void main(void)\n{\n";
			if (!indirect) {
				out += "\tgDrawID = FindDrawID();\n";
			}
			out += "\tmainBody();\n";
			out += stage == Stage::Vertex ? "\tfsDrawID = inDrawID;\n}\n" : "\tvsDrawID = inDrawID;\n}\n";
			out += "void mainBody()\n";
		}
		else {
			out += line;
			out += '\n';
		}
		if (nl == std::string::npos) {
			break;
		}
		pos = nl + 1;
	}
	return out;
}

} // namespace

void R3DShader::FillPerDraw(const Model* model, const Mesh* m, PerDraw& out)
{
	std::memcpy(out.modelMat, model->modelMat, sizeof(out.modelMat));
	out.baseTexInfo[0]		= m->x + model->textureOffsetX;
	out.baseTexInfo[1]		= m->y + model->textureOffsetY;
	out.baseTexInfo[2]		= m->width;
	out.baseTexInfo[3]		= m->height;
	out.textureWrapMode[0]	= m->wrapModeU;
	out.textureWrapMode[1]	= m->wrapModeV;
	out.modelScale			= model->scale;
	out.nodeAlpha			= model->alpha;
	out.flags				= (m->translatorMap ? 1 : 0) | (m->textured ? 2 : 0) | (m->microTexture ? 4 : 0) |
							  (m->inverted ? 8 : 0) | (m->textureAlpha ? 16 : 0) | (m->alphaTest ? 32 : 0) |
							  (m->transLSelect ? 64 : 0) | (m->transEdge ? 128 : 0) | (m->lighting ? 256 : 0) |
							  (m->specular ? 512 : 0) | (m->fixedShading ? 1024 : 0) | (m->smoothShading ? 2048 : 0);
	out.texturePage			= m->page ^ model->page;
	out.microTextureID		= m->microTextureID;
	out.baseTexType			= m->format;
	out.microTextureMinLOD	= m->microTextureMinLOD;
	out.specularValue		= m->specularValue;
	out.shininess			= m->shininess;
	out.fogIntensity		= m->fogIntensity;
	out.layerDepthBias		= m->layered ? 1.0f + 1.0f / 512.0f : 1.0f;	// as SetMeshUniforms()
	out.firstVertex			= m->vboOffset;
	out.runFirst			= 0;
	out.runLast				= 0;
}

void R3DShader::SetDrawIDBase(int base)
{
	glUniform1i(m_locDrawIDBase, base);
}

void R3DShader::SetTextureUnits()
{
	glUniform1i(m_locTextureBank[0], 0);
	glUniform1i(m_locTextureBank[1], 1);
}

void R3DShader::SetStencilState(int state)
{
	// the same states SetMeshUniforms() sets for noLosReturn and layered
	if (state == 2) {
		glStencilFunc(GL_EQUAL, 0, 0b01111111);
		glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
		glStencilMask(0b01111111);
	}
	else {
		glStencilFunc(GL_ALWAYS, (state == 1 ? 1 : 0) << 7, 0b10000000);
		glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
		glStencilMask(0b10000000);
	}
}


R3DShader::R3DShader(const Util::Config::Node &config)
	: m_config(config)
{
	m_shaderProgram		= 0;
	m_vertexShader		= 0;
	m_geoShader			= 0;
	m_fragmentShader	= 0;

	Start();	// reset attributes
}

void R3DShader::Start()
{
	m_textured1			= false;
	m_textured2			= false;
	m_textureAlpha		= false;		// use alpha in texture
	m_alphaTest			= false;		// discard fragment based on alpha (ogl does this with fixed function)
	m_lightEnabled		= false;
	m_specularEnabled	= false;
	m_layered			= false;
	m_noLosReturn		= false;
	m_textureInverted	= false;
	m_fixedShading		= false;
	m_smoothShading		= false;
	m_translatorMap		= false;
	m_modelScale		= 1.0f;
	m_nodeAlpha			= 1.0f;
	m_shininess			= 0;
	m_specularValue		= 0;
	m_microTexMinLOD	= 0;
	m_fogIntensity		= 0.0f;
	m_microTexID		= -1;
	m_texturePage		= -1;

	m_baseTexInfo[0]	= -1;
	m_baseTexInfo[1]	= -1;
	m_baseTexInfo[2]	= -1;
	m_baseTexInfo[3]	= -1;

	m_baseTexType		= -1;

	m_transX			= -1;
	m_transY			= -1;
	m_transPage			= -1;

	m_texWrapMode[0]	= 0;
	m_texWrapMode[1]	= 0;

	m_dirtyMesh			= true;			// dirty means all the above are dirty, ie first run
	m_dirtyModel		= true;
}

bool R3DShader::LoadShader(const char* vertexShader, const char* fragmentShader)
{
	bool quads = m_config["QuadRendering"].ValueAs<bool>();

	const char* vShader = vertexShaderR3D;
	const char* gShader = "";
	const char* fShader = fragmentShaderR3D;

	if (quads) {
		vShader = vertexShaderR3DQuads;
		gShader = geometryShaderR3DQuads;
		fShader = fragmentShaderR3DQuads;
	}

	// Batched drawing needs SSBOs (GLSL 4.30) and indirect multi-draw; it is
	// on unless BatchedDraws = 0 in Supermodel.ini.
	const Util::Config::Node* batchedNode = m_config.TryGet("BatchedDraws");
	m_batchMode = batchedNode ? batchedNode->ValueAs<int>() : 1;
	if (m_batchMode < 0 || m_batchMode > 2) {
		m_batchMode = 1;
	}
	const bool indirect = m_batchMode == 2;

	std::string vBatched, gBatched, fBatched, fTailBatched;
	const char* fShaderTail = fragmentShaderR3DCommon;
	if (m_batchMode) {
		vBatched		= MakeBatchedSource(vShader, quads ? Stage::VertexToGeometry : Stage::Vertex, indirect);
		gBatched		= MakeBatchedSource(gShader, Stage::Geometry, indirect);
		fBatched		= MakeBatchedSource(fShader, Stage::Fragment, indirect);
		fTailBatched	= MakeBatchedSource(fragmentShaderR3DCommon, Stage::FragmentTail, indirect);
		vShader			= vBatched.c_str();
		if (quads) {
			gShader		= gBatched.c_str();
		}
		fShader			= fBatched.c_str();
		fShaderTail		= fTailBatched.c_str();
	}

	m_shaderProgram		= glCreateProgram();
	m_vertexShader		= glCreateShader(GL_VERTEX_SHADER);
	m_fragmentShader	= glCreateShader(GL_FRAGMENT_SHADER);

	const char* shaderArray[] = { fShader, fShaderTail };

	glShaderSource(m_vertexShader, 1, (const GLchar **)&vShader, nullptr);
	glShaderSource(m_fragmentShader, (GLsizei)std::size(shaderArray), shaderArray, nullptr);

	glCompileShader(m_vertexShader);
	glCompileShader(m_fragmentShader);

	if (quads) {
		m_geoShader = glCreateShader(GL_GEOMETRY_SHADER);
		glShaderSource(m_geoShader, 1, (const GLchar **)&gShader, nullptr);
		glCompileShader(m_geoShader);
		glAttachShader(m_shaderProgram, m_geoShader);
		PrintShaderResult(m_geoShader);
	}

	PrintShaderResult(m_vertexShader);
	PrintShaderResult(m_fragmentShader);

	glAttachShader(m_shaderProgram, m_vertexShader);
	glAttachShader(m_shaderProgram, m_fragmentShader);
	glLinkProgram(m_shaderProgram);

	PrintProgramResult(m_shaderProgram);

	m_locTextureBank[0]		= glGetUniformLocation(m_shaderProgram, "textureBank[0]");
	m_locTextureBank[1]		= glGetUniformLocation(m_shaderProgram, "textureBank[1]");
	m_locTexturePage		= glGetUniformLocation(m_shaderProgram, "texturePage");
	m_locTexture1Enabled	= glGetUniformLocation(m_shaderProgram, "textureEnabled");
	m_locTexture2Enabled	= glGetUniformLocation(m_shaderProgram, "microTexture");
	m_locTextureAlpha		= glGetUniformLocation(m_shaderProgram, "textureAlpha");
	m_locAlphaTest			= glGetUniformLocation(m_shaderProgram, "alphaTest");
	m_locTransEdge			= glGetUniformLocation(m_shaderProgram, "transEdge");
	m_locMicroTexMinLOD		= glGetUniformLocation(m_shaderProgram, "microTextureMinLOD");
	m_locMicroTexID			= glGetUniformLocation(m_shaderProgram, "microTextureID");
	m_locBaseTexInfo		= glGetUniformLocation(m_shaderProgram, "baseTexInfo");
	m_locBaseTexType		= glGetUniformLocation(m_shaderProgram, "baseTexType");
	m_locTextureInverted	= glGetUniformLocation(m_shaderProgram, "textureInverted");
	m_locTexWrapMode		= glGetUniformLocation(m_shaderProgram, "textureWrapMode");
	m_locLayerDepthBias		= glGetUniformLocation(m_shaderProgram, "layerDepthBias");

	m_locFogIntensity		= glGetUniformLocation(m_shaderProgram, "fogIntensity");
	m_locFogDensity			= glGetUniformLocation(m_shaderProgram, "fogDensity");
	m_locFogStart			= glGetUniformLocation(m_shaderProgram, "fogStart");
	m_locFogColour			= glGetUniformLocation(m_shaderProgram, "fogColour");
	m_locFogAttenuation		= glGetUniformLocation(m_shaderProgram, "fogAttenuation");
	m_locFogAmbient			= glGetUniformLocation(m_shaderProgram, "fogAmbient");

	m_locLighting			= glGetUniformLocation(m_shaderProgram, "lighting");
	m_locLightEnabled		= glGetUniformLocation(m_shaderProgram, "lightEnabled");
	m_locSunClamp			= glGetUniformLocation(m_shaderProgram, "sunClamp");
	m_locIntensityClamp		= glGetUniformLocation(m_shaderProgram, "intensityClamp");
	m_locShininess			= glGetUniformLocation(m_shaderProgram, "shininess");
	m_locSpecularValue		= glGetUniformLocation(m_shaderProgram, "specularValue");
	m_locSpecularEnabled	= glGetUniformLocation(m_shaderProgram, "specularEnabled");
	m_locFixedShading		= glGetUniformLocation(m_shaderProgram, "fixedShading");
	m_locSmoothShading		= glGetUniformLocation(m_shaderProgram, "smoothShading");
	m_locTranslatorMap		= glGetUniformLocation(m_shaderProgram, "translatorMap");

	m_locSpotEllipse		= glGetUniformLocation(m_shaderProgram, "spotEllipse");
	m_locSpotRange			= glGetUniformLocation(m_shaderProgram, "spotRange");
	m_locSpotColor			= glGetUniformLocation(m_shaderProgram, "spotColor");
	m_locSpotFogColor		= glGetUniformLocation(m_shaderProgram, "spotFogColor");
	m_locModelScale			= glGetUniformLocation(m_shaderProgram, "modelScale");
	m_locNodeAlpha			= glGetUniformLocation(m_shaderProgram, "nodeAlpha");

	m_locProjMat			= glGetUniformLocation(m_shaderProgram, "projMat");
	m_locModelMat			= glGetUniformLocation(m_shaderProgram, "modelMat");

	m_locStep15Luminous		= glGetUniformLocation(m_shaderProgram, "step15Luminous");
	m_locTransLayer			= glGetUniformLocation(m_shaderProgram, "transLayer");

	m_locCota				= glGetUniformLocation(m_shaderProgram, "cota");
	m_locDrawIDBase			= glGetUniformLocation(m_shaderProgram, "drawIDBase");

	return true;
}

void R3DShader::UnloadShader()
{
	// make sure no shader is bound
	glUseProgram(0);

	if (m_vertexShader) {
		glDeleteShader(m_vertexShader);
		m_vertexShader = 0;
	}

	if (m_geoShader) {
		glDeleteShader(m_geoShader);
		m_geoShader = 0;
	}

	if (m_fragmentShader) {
		glDeleteShader(m_fragmentShader);
		m_fragmentShader = 0;
	}

	if (m_shaderProgram) {
		glDeleteProgram(m_shaderProgram);
		m_shaderProgram = 0;
	}
}

GLint R3DShader::GetVertexAttribPos(const std::string& attrib)
{
	if (m_vertexLocCache.count(attrib)==0) {
		auto pos = glGetAttribLocation(m_shaderProgram, attrib.c_str());
		m_vertexLocCache[attrib] = pos;
	}

	return m_vertexLocCache[attrib];
}

void R3DShader::SetShader(bool enable)
{
	if (enable) {
		glUseProgram(m_shaderProgram);
		Start();
	}
	else {
		glUseProgram(0);
	}
}

void R3DShader::SetMeshUniforms(const Mesh* m)
{
	if (m == nullptr) {
		return;			// sanity check
	}

	if (m_dirtyMesh) {
		glUniform1i(m_locTextureBank[0], 0);
		glUniform1i(m_locTextureBank[1], 1);
	}

	if (m_dirtyMesh || m->textured != m_textured1) {
		glUniform1i(m_locTexture1Enabled, m->textured);
		m_textured1 = m->textured;
	}

	if (m_dirtyMesh || m->microTexture != m_textured2) {
		glUniform1i(m_locTexture2Enabled, m->microTexture);
		m_textured2 = m->microTexture;
	}

	if (m_dirtyMesh || (m->page ^ m_transPage) != m_texturePage) {
		glUniform1i(m_locTexturePage, m->page ^ m_transPage);
		m_texturePage = (m->page ^ m_transPage);
	}

	if (m_dirtyMesh || m->microTextureMinLOD != m_microTexMinLOD) {
		glUniform1f(m_locMicroTexMinLOD, m->microTextureMinLOD);
		m_microTexMinLOD = m->microTextureMinLOD;
	}

	if (m_dirtyMesh || m->microTextureID != m_microTexID) {
		glUniform1i(m_locMicroTexID, m->microTextureID);
		m_microTexID = m->microTextureID;
	}

	if (m_dirtyMesh || (m_baseTexInfo[0] != m->x || m_baseTexInfo[1] != m->y) || m_baseTexInfo[2] != m->width || m_baseTexInfo[3] != m->height) {

		m_baseTexInfo[0] = m->x;
		m_baseTexInfo[1] = m->y;
		m_baseTexInfo[2] = m->width;
		m_baseTexInfo[3] = m->height;

		glUniform4i(m_locBaseTexInfo, (m->x + m_transX), (m->y + m_transY), m->width, m->height);
	}

	if (m_dirtyMesh || m_baseTexType != m->format) {
		m_baseTexType = m->format;
		glUniform1i(m_locBaseTexType,  m_baseTexType);
	}

	if (m_dirtyMesh || m->inverted != m_textureInverted) {
		glUniform1i(m_locTextureInverted, m->inverted);
		m_textureInverted = m->inverted;
	}

	if (m_dirtyMesh || m->alphaTest != m_alphaTest) {
		glUniform1i(m_locAlphaTest, m->alphaTest);
		m_alphaTest = m->alphaTest;
	}

	if (m_dirtyMesh || m->transEdge != m_transEdge) {
		glUniform1i(m_locTransEdge, m->transEdge);
		m_transEdge = m->transEdge;
	}

	if (m_dirtyMesh || m->textureAlpha != m_textureAlpha) {
		glUniform1i(m_locTextureAlpha, m->textureAlpha);
		m_textureAlpha = m->textureAlpha;
	}

	if (m_dirtyMesh || m->fogIntensity != m_fogIntensity) {
		glUniform1f(m_locFogIntensity, m->fogIntensity);
		m_fogIntensity = m->fogIntensity;
	}

	if (m_dirtyMesh || m->lighting != m_lightEnabled) {
		glUniform1i(m_locLightEnabled, m->lighting);
		m_lightEnabled = m->lighting;
	}

	if (m_dirtyMesh || m->shininess != m_shininess) {
		glUniform1f(m_locShininess, m->shininess);
		m_shininess = m->shininess;
	}

	if (m_dirtyMesh || m->specular != m_specularEnabled) {
		glUniform1i(m_locSpecularEnabled, m->specular);
		m_specularEnabled = m->specular;
	}

	if (m_dirtyMesh || m->specularValue != m_specularValue) {
		glUniform1f(m_locSpecularValue, m->specularValue);
		m_specularValue = m->specularValue;
	}

	if (m_dirtyMesh || m->fixedShading != m_fixedShading) {
		glUniform1i(m_locFixedShading, m->fixedShading);
		m_fixedShading = m->fixedShading;
	}

	if (m_dirtyMesh || m->smoothShading != m_smoothShading) {
		glUniform1i(m_locSmoothShading, m->smoothShading);
		m_smoothShading = m->smoothShading;
	}

	if (m_dirtyMesh || m->translatorMap != m_translatorMap) {
		glUniform1i(m_locTranslatorMap, m->translatorMap);
		m_translatorMap = m->translatorMap;
	}

	if (m_dirtyMesh || m->wrapModeU != m_texWrapMode[0] || m->wrapModeV != m_texWrapMode[1]) {
		m_texWrapMode[0] = m->wrapModeU;
		m_texWrapMode[1] = m->wrapModeV;
		glUniform2iv(m_locTexWrapMode, 1, m_texWrapMode);
	}

	if (m_dirtyMesh || m->transLSelect != m_transLayer) {
		m_transLayer = m->transLSelect;
		glUniform1i(m_locTransLayer, m_transLayer);
	}

	if (m_dirtyMesh || m->noLosReturn != m_noLosReturn) {
		m_noLosReturn = m->noLosReturn;
		glStencilFunc(GL_ALWAYS, m_noLosReturn << 7, 0b10000000);
		glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
		glStencilMask(0b10000000);
	}

	if (m_dirtyMesh || m->layered != m_layered) {
		m_layered = m->layered;
		// i think it should just disable z write, but the polys I think must be written first
		if (m_layered) {
			glStencilFunc(GL_EQUAL, 0, 0b01111111);			// basically stencil test passes if the value is zero
			glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);			// if the stencil test passes, we increment the value
			glStencilMask(0b01111111);

			// only a decal that is actually written marks the pixel. Incrementing on depth fail let hidden
			// decals (e.g. on a tile behind a rise) block visible ones drawn later (Digital Bayou road).

		}
		else {
			glStencilFunc(GL_ALWAYS, m_noLosReturn << 7, 0b10000000);
			glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
			glStencilMask(0b10000000);
		}

		// PRO-1000 layered polygons are decals that must win against coplanar non-layered polygons regardless
		// of draw order. Depth is reverse z (larger = closer), so scale it up slightly for layered polys.
		// Decal vertices are 17.7 fixed point, so they can sit ~1/128 unit off their base plane; at grazing
		// angles that is ~0.1% of depth, often on the losing side. 1/512 (~0.2%) covers it with margin.
		const float layerDepthBias = 1.0f + 1.0f / 512.0f;
		glUniform1f(m_locLayerDepthBias, m_layered ? layerDepthBias : 1.0f);
	}

	m_dirtyMesh = false;
}

void R3DShader::SetViewportUniforms(const Viewport *vp)
{
	//didn't bother caching these, they don't get frequently called anyway
	glUniform1f(m_locFogDensity, vp->fogDensity);
	glUniform1f(m_locFogStart, vp->fogStart);
	glUniform3fv(m_locFogColour, 1, vp->fogColour);
	glUniform1f(m_locFogAttenuation, vp->fogAttenuation);
	glUniform1f(m_locFogAmbient, vp->fogAmbient);

	glUniform3fv(m_locLighting, 2, vp->lightingParams);
	glUniform1i(m_locSunClamp, vp->sunClamp);
	glUniform1i(m_locIntensityClamp, vp->intensityClamp);
	glUniform4fv(m_locSpotEllipse, 1, vp->spotEllipse);
	glUniform2fv(m_locSpotRange, 1, vp->spotRange);
	glUniform3fv(m_locSpotColor, 1, vp->spotColor);
	glUniform3fv(m_locSpotFogColor, 1, vp->spotFogColor);

	glUniformMatrix4fv(m_locProjMat, 1, GL_FALSE, vp->projectionMatrix);

	glUniform1i(m_locStep15Luminous, vp->step15Luminous);

	glUniform1f(m_locCota, vp->cota);
}

void R3DShader::SetModelStates(const Model* model)
{
	if (m_dirtyModel || model->scale != m_modelScale) {
		glUniform1f(m_locModelScale, model->scale);
		m_modelScale = model->scale;
	}

	if (m_dirtyModel || model->alpha != m_nodeAlpha) {
		glUniform1f(m_locNodeAlpha, model->alpha);
		m_nodeAlpha = model->alpha;
	}

	m_transX = model->textureOffsetX;
	m_transY = model->textureOffsetY;
	m_transPage = model->page;

	// reset texture values
	for (auto& i : m_baseTexInfo) { i = -1; }

	glUniformMatrix4fv(m_locModelMat, 1, GL_FALSE, model->modelMat);

	m_dirtyModel = false;
}

void R3DShader::PrintShaderResult(GLuint shader)
{
	//===========
	GLint result;
	GLint length;
	//===========

	glGetShaderiv(shader, GL_COMPILE_STATUS, &result);

	if (result == GL_FALSE) {

		glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);

		if (length > 0) {
			std::vector<char> msg(length);
			glGetShaderInfoLog(shader, length, NULL, msg.data());
			printf("%s\n", msg.data());
		}
	}
}

void R3DShader::PrintProgramResult(GLuint program)
{
	//===========
	GLint result;
	//===========

	glGetProgramiv(program, GL_LINK_STATUS, &result);

	if (result == GL_FALSE) {

		GLint maxLength = 0;
		glGetProgramiv(program, GL_INFO_LOG_LENGTH, &maxLength);

		//The maxLength includes the NULL character
		std::vector<GLchar> infoLog(maxLength);
		glGetProgramInfoLog(program, maxLength, &maxLength, infoLog.data());
		printf("%s\n", infoLog.data());
	}
}

} // New3D
