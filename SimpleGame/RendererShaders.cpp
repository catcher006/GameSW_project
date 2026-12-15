#include "stdafx.h"
#include "RendererInternal.h"

bool Renderer::ReadFile(const char* filename, std::string* target) const
{
    std::ifstream file(filename);
    if(!file)
    {
        std::wstring dir(32768,L'\0');
        const DWORD n=GetModuleFileNameW(nullptr,&dir[0],static_cast<DWORD>(dir.size()));
        if(n && n<dir.size()) {
            dir.resize(n);
            dir.resize(dir.find_last_of(L"/\\")+1);
            // Shader filenames are ASCII literals; the installation directory is native UTF-16.
            const std::wstring relative(filename,filename+std::strlen(filename));
            file.open(dir+relative);
            if(!file) file.open(dir+L"..\\SimpleGame\\"+relative);
        }
    }
    if(!file)
    {
        std::cout<<filename<<" 파일을 불러오지 못했습니다.\\n";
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

GLuint Renderer::CompileShaders(const char* filenameVS, const char* filenameFS, const char* fragmentDefine) const
{
	std::string vertexSource;
	std::string fragmentSource;

	if (!ReadFile(filenameVS, &vertexSource) || !ReadFile(filenameFS, &fragmentSource)) return 0;
	if (fragmentDefine)
		fragmentSource.insert(fragmentSource.find('\n')+1,std::string("#define ")+fragmentDefine+"\n");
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
