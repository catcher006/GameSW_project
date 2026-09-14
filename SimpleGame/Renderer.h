#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>

#include "Dependencies\glew.h"

class Renderer
{
public:
	Renderer(int windowSizeX, int windowSizeY);
	~Renderer();

	bool IsInitialized() const;
	void BeginFrame(float elapsedSeconds);
	void EndFrame();
	void DrawPolygon(const float* points, int pointCount, float r, float g, float b, float a = 1.f);
	void DrawRect(float centerX, float centerY, float width, float height, float r, float g, float b, float a = 1.f);
	void DrawDiamond(float centerX, float centerY, float width, float height, float r, float g, float b, float a = 1.f);
	void DrawLine(float startX, float startY, float endX, float endY, float thickness, float r, float g, float b, float a = 1.f);
	void DrawCircle(float centerX, float centerY, float radius, int segments, float r, float g, float b, float a = 1.f);

private:
	void Initialize(int windowSizeX, int windowSizeY);
	bool ReadFile(const char* filename, std::string* target) const;
	bool AddShader(GLuint shaderProgram, const char* shaderText, GLenum shaderType) const;
	GLuint CompileShaders(const char* filenameVS, const char* filenameFS) const;
	bool CreateFrameBuffer();
	GLuint CreateMesh(const float* vertices, std::size_t byteCount);
	void DrawCachedMesh(GLuint mesh, int vertexCount, float centerX, float centerY, float scaleX, float scaleY, float r, float g, float b, float a);
	void DeleteGraphicsResources();

	bool m_Initialized = false;
	unsigned int m_WindowSizeX = 0;
	unsigned int m_WindowSizeY = 0;
	GLuint m_DynamicVbo = 0;
	GLuint m_RectMesh = 0;
	GLuint m_DiamondMesh = 0;
	std::unordered_map<int, GLuint> m_CircleMeshCache;
	GLuint m_FullscreenVbo = 0;
	GLuint m_SolidShader = 0;
	GLuint m_PostProcessShader = 0;
	GLuint m_SceneFrameBuffer = 0;
	GLuint m_SceneTexture = 0;
	GLuint m_DepthBuffer = 0;
};
