#include "stdafx.h"

#include <Windows.h>
#include <iostream>
#include <string>

#include "Dependencies\glew.h"
#include "Dependencies\freeglut.h"
#include "PrototypeWorld.h"
#include "Renderer.h"

namespace
{
	Renderer* g_Renderer = nullptr;
	PrototypeWorld* g_World = nullptr;
	int g_LastFrameTime = 0;
	HWND g_DialogueWindow = nullptr;
	WNDPROC g_OriginalDialogueWindowProc = nullptr;
	std::wstring g_VisibleDialogue;
}

LRESULT CALLBACK DialogueWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_ERASEBKGND) return 1;

	if (message == WM_PAINT)
	{
		PAINTSTRUCT paint;
		HDC deviceContext = BeginPaint(window, &paint);
		RECT area;
		GetClientRect(window, &area);
		FillRect(deviceContext, &area, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
		SetBkMode(deviceContext, TRANSPARENT);
		SetTextColor(deviceContext, RGB(255, 255, 255));
		DrawTextW(deviceContext, g_VisibleDialogue.c_str(), -1, &area, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
		EndPaint(window, &paint);
		return 0;
	}
	return CallWindowProcW(g_OriginalDialogueWindowProc, window, message, wParam, lParam);
}

void UpdateDialogueWindow()
{
	if (g_DialogueWindow == nullptr || g_World == nullptr) return;
	const std::wstring& dialogue = g_World->GetDialogueText();

	if (dialogue.empty())
	{
		g_VisibleDialogue.clear();
		ShowWindow(g_DialogueWindow, SW_HIDE);
		return;
	}
	if (dialogue == g_VisibleDialogue) return;

	g_VisibleDialogue = dialogue;
	HDC deviceContext = GetDC(g_DialogueWindow);
	int fontHeight = 26;
	int textWidth = 0;
	do
	{
		HFONT testFont = CreateFontW(fontHeight, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, HANGUL_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Malgun Gothic");
		HGDIOBJ previousFont = SelectObject(deviceContext, testFont);
		SIZE size = {};
		GetTextExtentPoint32W(deviceContext, dialogue.c_str(), static_cast<int>(dialogue.size()), &size);
		textWidth = size.cx;
		SelectObject(deviceContext, previousFont);
		DeleteObject(testFont);
		--fontHeight;
	} while (textWidth > 940 && fontHeight >= 12);
	ReleaseDC(g_DialogueWindow, deviceContext);

	HFONT font = CreateFontW(fontHeight + 1, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, HANGUL_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Malgun Gothic");
	HFONT previousFont = reinterpret_cast<HFONT>(SendMessageW(g_DialogueWindow, WM_GETFONT, 0, 0));
	SendMessageW(g_DialogueWindow, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

	if (previousFont != nullptr) DeleteObject(previousFont);
	ShowWindow(g_DialogueWindow, SW_SHOW);
	InvalidateRect(g_DialogueWindow, nullptr, TRUE);
}

void RenderScene()
{
	if (g_World != nullptr)
	{
		g_World->Render(static_cast<float>(glutGet(GLUT_ELAPSED_TIME)) * 0.001f);
	}
	glutSwapBuffers();
	UpdateDialogueWindow();
}

void Idle()
{
	const int currentTime = glutGet(GLUT_ELAPSED_TIME);
	const float deltaTime = g_LastFrameTime == 0 ? 0.f : static_cast<float>(currentTime - g_LastFrameTime) * 0.001f;
	g_LastFrameTime = currentTime;

	if (g_World != nullptr)
	{
		g_World->Update(deltaTime > 0.1f ? 0.1f : deltaTime);
	}
	glutPostRedisplay();
}

void KeyInput(unsigned char key, int, int)
{
	if (g_World == nullptr) return;

	if (key == 'a' || key == 'A') g_World->SetMoveKey(0, true);

	if (key == 'd' || key == 'D') g_World->SetMoveKey(1, true);

	if (key == 'w' || key == 'W') g_World->SetMoveKey(2, true);

	if (key == 's' || key == 'S') g_World->SetMoveKey(3, true);

	if (key == 'e' || key == 'E') g_World->Interact();

	if (key == 'r' || key == 'R') g_World->BroadcastSignal();

	if (key == 'f' || key == 'F') g_World->Pickup();

	if (key == 'z' || key == 'Z') g_World->MeleeAttack();

	if (key == 'x' || key == 'X') g_World->RangedAttack();

	if (key == 'c' || key == 'C') g_World->Reload();
}

void KeyUp(unsigned char key, int, int)
{
	if (g_World == nullptr) return;

	if (key == 'a' || key == 'A') g_World->SetMoveKey(0, false);

	if (key == 'd' || key == 'D') g_World->SetMoveKey(1, false);

	if (key == 'w' || key == 'W') g_World->SetMoveKey(2, false);

	if (key == 's' || key == 'S') g_World->SetMoveKey(3, false);
}

void SpecialKeyInput(int key, int, int)
{
	if (g_World == nullptr) return;

	if (key == GLUT_KEY_LEFT) g_World->SetMoveKey(0, true);

	if (key == GLUT_KEY_RIGHT) g_World->SetMoveKey(1, true);

	if (key == GLUT_KEY_UP) g_World->SetMoveKey(2, true);

	if (key == GLUT_KEY_DOWN) g_World->SetMoveKey(3, true);
}

void SpecialKeyUp(int key, int, int)
{
	if (g_World == nullptr) return;

	if (key == GLUT_KEY_LEFT) g_World->SetMoveKey(0, false);

	if (key == GLUT_KEY_RIGHT) g_World->SetMoveKey(1, false);

	if (key == GLUT_KEY_UP) g_World->SetMoveKey(2, false);

	if (key == GLUT_KEY_DOWN) g_World->SetMoveKey(3, false);
}

int main(int argc, char** argv)
{
	SetConsoleOutputCP(CP_UTF8);
	SetConsoleCP(CP_UTF8);
	glutInit(&argc, argv);
	glutInitDisplayMode(GLUT_DEPTH | GLUT_DOUBLE | GLUT_RGBA);
	glutInitWindowPosition(80, 80);
	glutInitWindowSize(1280, 720);
	glutCreateWindow("Memory Afterfall Prototype");
	HWND gameWindow = WindowFromDC(wglGetCurrentDC());
	g_DialogueWindow = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 140, 622, 1000, 46, gameWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
	g_OriginalDialogueWindowProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_DialogueWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DialogueWindowProc)));
	glewExperimental = GL_TRUE;

	if (glewInit() != GLEW_OK || !glewIsSupported("GL_VERSION_3_0"))
	{
		std::cout << "OpenGL 3.0 환경을 초기화하지 못했습니다.\n";
		return 1;
	}

	g_Renderer = new Renderer(1280, 720);

	if (!g_Renderer->IsInitialized())
	{
		std::cout << "렌더러를 초기화하지 못했습니다. 셰이더와 그래픽 드라이버를 확인하세요.\n";
		delete g_Renderer;
		return 1;
	}
	g_World = new PrototypeWorld(g_Renderer, 1280, 720);
	glutDisplayFunc(RenderScene);
	glutIdleFunc(Idle);
	glutKeyboardFunc(KeyInput);
	glutKeyboardUpFunc(KeyUp);
	glutSpecialFunc(SpecialKeyInput);
	glutSpecialUpFunc(SpecialKeyUp);
	glutIgnoreKeyRepeat(1);
	glutMainLoop();

	delete g_World;
	delete g_Renderer;
	return 0;
}
