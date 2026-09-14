#include "stdafx.h"
#include "Renderer.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <vector>

Renderer::Renderer(int windowSizeX, int windowSizeY)
{
	Initialize(windowSizeX, windowSizeY);
}

Renderer::~Renderer()
{
	DeleteGraphicsResources();
}

bool Renderer::IsInitialized() const
{
	return m_Initialized;
}

void Renderer::Initialize(int windowSizeX, int windowSizeY)
{
	m_WindowSizeX = static_cast<unsigned int>(windowSizeX);
	m_WindowSizeY = static_cast<unsigned int>(windowSizeY);
	m_SolidShader = CompileShaders("./Shaders/SolidRect.vs", "./Shaders/SolidRect.fs");
	m_PostProcessShader = CompileShaders("./Shaders/PostProcess.vs", "./Shaders/PostProcess.fs");

	const float rectVertices[] =
	{
		-1.f, -1.f, 0.f,  1.f, -1.f, 0.f,  1.f, 1.f, 0.f,  -1.f, 1.f, 0.f,
	};
	const float diamondVertices[] =
	{
		0.f, 1.f, 0.f,  1.f, 0.f, 0.f,  0.f, -1.f, 0.f,  -1.f, 0.f, 0.f,
	};
	m_RectMesh = CreateMesh(rectVertices, sizeof(rectVertices));
	m_DiamondMesh = CreateMesh(diamondVertices, sizeof(diamondVertices));

	glGenBuffers(1, &m_DynamicVbo);
	glGenBuffers(1, &m_FullscreenVbo);
	const float fullscreenVertices[] =
	{
		-1.f, -1.f, 0.f,  1.f, -1.f, 0.f,  1.f,  1.f, 0.f,
		-1.f, -1.f, 0.f,  1.f,  1.f, 0.f, -1.f,  1.f, 0.f,
	};
	glBindBuffer(GL_ARRAY_BUFFER, m_FullscreenVbo);
	glBufferData(GL_ARRAY_BUFFER, sizeof(fullscreenVertices), fullscreenVertices, GL_STATIC_DRAW);

	m_Initialized = m_SolidShader != 0 && m_PostProcessShader != 0 && m_DynamicVbo != 0 && m_RectMesh != 0 && m_DiamondMesh != 0 && CreateFrameBuffer();
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

bool Renderer::CreateFrameBuffer()
{
	glGenFramebuffers(1, &m_SceneFrameBuffer);
	glBindFramebuffer(GL_FRAMEBUFFER, m_SceneFrameBuffer);

	glGenTextures(1, &m_SceneTexture);
	glBindTexture(GL_TEXTURE_2D, m_SceneTexture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, m_WindowSizeX, m_WindowSizeY, 0, GL_RGBA, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_SceneTexture, 0);

	glGenRenderbuffers(1, &m_DepthBuffer);
	glBindRenderbuffer(GL_RENDERBUFFER, m_DepthBuffer);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, m_WindowSizeX, m_WindowSizeY);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_DepthBuffer);

	const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);

	if (status != GL_FRAMEBUFFER_COMPLETE)
	{
		std::cout << "장면 프레임버퍼를 만들 수 없습니다. 상태: " << status << "\n";
		return false;
	}
	return true;
}

void Renderer::DeleteGraphicsResources()
{
	if (m_DepthBuffer != 0) glDeleteRenderbuffers(1, &m_DepthBuffer);

	if (m_SceneTexture != 0) glDeleteTextures(1, &m_SceneTexture);

	if (m_SceneFrameBuffer != 0) glDeleteFramebuffers(1, &m_SceneFrameBuffer);

	if (m_FullscreenVbo != 0) glDeleteBuffers(1, &m_FullscreenVbo);

	for (const auto& cachedCircle : m_CircleMeshCache)
	{
		glDeleteBuffers(1, &cachedCircle.second);
	}
	if (m_DiamondMesh != 0) glDeleteBuffers(1, &m_DiamondMesh);
	if (m_RectMesh != 0) glDeleteBuffers(1, &m_RectMesh);
	if (m_DynamicVbo != 0) glDeleteBuffers(1, &m_DynamicVbo);

	if (m_PostProcessShader != 0) glDeleteProgram(m_PostProcessShader);

	if (m_SolidShader != 0) glDeleteProgram(m_SolidShader);
}

void Renderer::BeginFrame(float)
{
	glBindFramebuffer(GL_FRAMEBUFFER, m_SceneFrameBuffer);
	glViewport(0, 0, m_WindowSizeX, m_WindowSizeY);
	glDisable(GL_DEPTH_TEST);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glClearColor(0.012f, 0.023f, 0.032f, 1.f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::EndFrame()
{
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, m_WindowSizeX, m_WindowSizeY);
	glDisable(GL_BLEND);
	glClear(GL_COLOR_BUFFER_BIT);
	glUseProgram(m_PostProcessShader);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, m_SceneTexture);
	glUniform1i(glGetUniformLocation(m_PostProcessShader, "u_Scene"), 0);
	const GLint position = glGetAttribLocation(m_PostProcessShader, "a_Position");
	glEnableVertexAttribArray(position);
	glBindBuffer(GL_ARRAY_BUFFER, m_FullscreenVbo);
	glVertexAttribPointer(position, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
	glDrawArrays(GL_TRIANGLES, 0, 6);
	glDisableVertexAttribArray(position);
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Renderer::DrawPolygon(const float* points, int pointCount, float r, float g, float b, float a)
{
	if (!m_Initialized || points == nullptr || pointCount < 3) return;

	std::vector<float> vertices(static_cast<size_t>(pointCount) * 3);

	for (int index = 0; index < pointCount; ++index)
	{
		vertices[index * 3] = points[index * 2] * 2.f / static_cast<float>(m_WindowSizeX);
		vertices[index * 3 + 1] = points[index * 2 + 1] * 2.f / static_cast<float>(m_WindowSizeY);
		vertices[index * 3 + 2] = 0.f;
	}

	glUseProgram(m_SolidShader);
	glUniform4f(glGetUniformLocation(m_SolidShader, "u_Trans"), 0.f, 0.f, 1.f, 1.f);
	glUniform4f(glGetUniformLocation(m_SolidShader, "u_Color"), r, g, b, a);
	const GLint position = glGetAttribLocation(m_SolidShader, "a_Position");
	glEnableVertexAttribArray(position);
	glBindBuffer(GL_ARRAY_BUFFER, m_DynamicVbo);
	glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_DYNAMIC_DRAW);
	glVertexAttribPointer(position, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
	glDrawArrays(GL_TRIANGLE_FAN, 0, pointCount);
	glDisableVertexAttribArray(position);
}

GLuint Renderer::CreateMesh(const float* vertices, std::size_t byteCount)
{
	GLuint mesh = 0;
	glGenBuffers(1, &mesh);
	glBindBuffer(GL_ARRAY_BUFFER, mesh);
	glBufferData(GL_ARRAY_BUFFER, byteCount, vertices, GL_STATIC_DRAW);
	return mesh;
}

void Renderer::DrawCachedMesh(GLuint mesh, int vertexCount, float centerX, float centerY, float scaleX, float scaleY, float r, float g, float b, float a)
{
	glUseProgram(m_SolidShader);
	glUniform4f(glGetUniformLocation(m_SolidShader, "u_Trans"), centerX * 2.f / static_cast<float>(m_WindowSizeX), centerY * 2.f / static_cast<float>(m_WindowSizeY), scaleX, scaleY);
	glUniform4f(glGetUniformLocation(m_SolidShader, "u_Color"), r, g, b, a);
	const GLint position = glGetAttribLocation(m_SolidShader, "a_Position");
	glEnableVertexAttribArray(position);
	glBindBuffer(GL_ARRAY_BUFFER, mesh);
	glVertexAttribPointer(position, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
	glDrawArrays(GL_TRIANGLE_FAN, 0, vertexCount);
	glDisableVertexAttribArray(position);
}

void Renderer::DrawRect(float centerX, float centerY, float width, float height, float r, float g, float b, float a)
{
	DrawCachedMesh(m_RectMesh, 4, centerX, centerY, width / static_cast<float>(m_WindowSizeX), height / static_cast<float>(m_WindowSizeY), r, g, b, a);
}

void Renderer::DrawDiamond(float centerX, float centerY, float width, float height, float r, float g, float b, float a)
{
	DrawCachedMesh(m_DiamondMesh, 4, centerX, centerY, width / static_cast<float>(m_WindowSizeX), height / static_cast<float>(m_WindowSizeY), r, g, b, a);
}
void Renderer::DrawLine(float startX, float startY, float endX, float endY, float thickness, float r, float g, float b, float a)
{
	const float dx = endX - startX;
	const float dy = endY - startY;
	const float length = sqrtf(dx * dx + dy * dy);

	if (length <= std::numeric_limits<float>::epsilon()) return;
	const float offsetX = -dy / length * thickness * 0.5f;
	const float offsetY = dx / length * thickness * 0.5f;
	const float points[] =
	{
		startX + offsetX, startY + offsetY,
		endX + offsetX, endY + offsetY,
		endX - offsetX, endY - offsetY,
		startX - offsetX, startY - offsetY,
	};
	DrawPolygon(points, 4, r, g, b, a);
}

void Renderer::DrawCircle(float centerX, float centerY, float radius, int segments, float r, float g, float b, float a)
{
	if (segments < 3) return;

	auto cachedMesh = m_CircleMeshCache.find(segments);

	if (cachedMesh == m_CircleMeshCache.end())
	{
		std::vector<float> vertices(static_cast<size_t>(segments) * 3);

		for (int index = 0; index < segments; ++index)
		{
			const float angle = 6.28318530718f * static_cast<float>(index) / static_cast<float>(segments);
			vertices[index * 3] = cosf(angle);
			vertices[index * 3 + 1] = sinf(angle);
			vertices[index * 3 + 2] = 0.f;
		}

		const GLuint mesh = CreateMesh(vertices.data(), vertices.size() * sizeof(float));
		cachedMesh = m_CircleMeshCache.emplace(segments, mesh).first;
	}

	DrawCachedMesh(cachedMesh->second, segments, centerX, centerY, radius * 2.f / static_cast<float>(m_WindowSizeX), radius * 2.f / static_cast<float>(m_WindowSizeY), r, g, b, a);
}
bool Renderer::ReadFile(const char* filename, std::string* target) const
{
	std::ifstream file(filename);

	if (file.fail())
	{
		std::cout << filename << " 파일을 불러오지 못했습니다.\n";
		return false;
	}
	std::string line;

	while (std::getline(file, line))
	{
		target->append(line);
		target->append("\n");
	}
	return true;
}

bool Renderer::AddShader(GLuint shaderProgram, const char* shaderText, GLenum shaderType) const
{
	const GLuint shaderObject = glCreateShader(shaderType);

	if (shaderObject == 0) return false;
	const GLchar* source = shaderText;
	glShaderSource(shaderObject, 1, &source, nullptr);
	glCompileShader(shaderObject);
	GLint success = GL_FALSE;
	glGetShaderiv(shaderObject, GL_COMPILE_STATUS, &success);

	if (success == GL_FALSE)
	{
		GLchar errorLog[1024] = {};
		glGetShaderInfoLog(shaderObject, sizeof(errorLog), nullptr, errorLog);
		std::cout << "셰이더 컴파일 오류: " << errorLog << "\n";
		glDeleteShader(shaderObject);
		return false;
	}
	glAttachShader(shaderProgram, shaderObject);
	glDeleteShader(shaderObject);
	return true;
}

GLuint Renderer::CompileShaders(const char* filenameVS, const char* filenameFS) const
{
	std::string vertexSource;
	std::string fragmentSource;

	if (!ReadFile(filenameVS, &vertexSource) || !ReadFile(filenameFS, &fragmentSource)) return 0;
	const GLuint shaderProgram = glCreateProgram();

	if (shaderProgram == 0 || !AddShader(shaderProgram, vertexSource.c_str(), GL_VERTEX_SHADER) || !AddShader(shaderProgram, fragmentSource.c_str(), GL_FRAGMENT_SHADER))
	{
		if (shaderProgram != 0) glDeleteProgram(shaderProgram);
		return 0;
	}
	glLinkProgram(shaderProgram);
	GLint success = GL_FALSE;
	glGetProgramiv(shaderProgram, GL_LINK_STATUS, &success);

	if (success == GL_FALSE)
	{
		GLchar errorLog[1024] = {};
		glGetProgramInfoLog(shaderProgram, sizeof(errorLog), nullptr, errorLog);
		std::cout << "셰이더 링크 오류: " << errorLog << "\n";
		glDeleteProgram(shaderProgram);
		return 0;
	}
	return shaderProgram;
}
