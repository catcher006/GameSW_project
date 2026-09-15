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
	HWND g_StatusWindow = nullptr;
	HWND g_EquipmentWindow = nullptr;
	HFONT g_UiFont = nullptr;
	std::array<int,4> g_StatusValues = {{-1,-1,-1,-1}};
	std::wstring g_EquipmentText;
	WNDPROC g_OriginalDialogueWindowProc = nullptr;
	std::wstring g_VisibleDialogue;
}

LRESULT CALLBACK DialogueWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if(message==WM_ERASEBKGND) return 1;
	if(message==WM_NCHITTEST) return HTTRANSPARENT;
	if(message==WM_PAINT)
	{
		PAINTSTRUCT paint;
		HDC dc=BeginPaint(window,&paint);
		RECT area; GetClientRect(window,&area);
		HBRUSH background=CreateSolidBrush(RGB(16,23,28));
		FillRect(dc,&area,background); DeleteObject(background);
		HPEN pen=CreatePen(PS_SOLID,1,RGB(55,73,78));
		HGDIOBJ oldPen=SelectObject(dc,pen),oldBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
		RoundRect(dc,1,1,area.right-1,area.bottom-1,12,12);
		SelectObject(dc,oldBrush); SelectObject(dc,oldPen); DeleteObject(pen);
		SetBkMode(dc,TRANSPARENT);
		HGDIOBJ oldFont=SelectObject(dc,g_UiFont);
		SetTextColor(dc,RGB(218,226,220));
		if(window==g_StatusWindow)
		{
			RECT title={14,10,210,34};
			SetTextColor(dc,RGB(151,189,187));
			DrawTextW(dc,L"생존 상태",-1,&title,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
			const wchar_t* labels[]={L"체력",L"기력",L"수분",L"오염"};
			const COLORREF colors[]={RGB(210,102,88),RGB(96,179,154),RGB(107,163,202),RGB(198,167,99)};
			for(int i=0;i<4;++i)
			{
				const int y=38+i*30;
				RECT label={14,y,100,y+23},value={148,y,208,y+23};
				SetTextColor(dc,RGB(209,218,215));
				DrawTextW(dc,labels[i],-1,&label,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
				const std::wstring number=std::to_wstring(g_StatusValues[i]);
				DrawTextW(dc,number.c_str(),-1,&value,DT_RIGHT|DT_SINGLELINE|DT_NOPREFIX);
				RECT track={14,y+23,208,y+26};
				HBRUSH brush=CreateSolidBrush(RGB(40,53,59)); FillRect(dc,&track,brush); DeleteObject(brush);
				track.right=14+194*g_StatusValues[i]/100;
				brush=CreateSolidBrush(colors[i]); FillRect(dc,&track,brush); DeleteObject(brush);
			}
		}
		else if(window==g_EquipmentWindow)
		{
			RECT title={14,10,280,33}; SetTextColor(dc,RGB(151,189,187));
			DrawTextW(dc,L"장비 · 탐험",-1,&title,DT_LEFT|DT_SINGLELINE|DT_NOPREFIX);
			RECT content={14,38,area.right-14,area.bottom-10}; SetTextColor(dc,RGB(209,218,215));
			DrawTextW(dc,g_EquipmentText.c_str(),-1,&content,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
		}
		else
		{
			RECT accent={0,12,3,area.bottom-12};
			HBRUSH brush=CreateSolidBrush(RGB(192,157,91)); FillRect(dc,&accent,brush); DeleteObject(brush);
			InflateRect(&area,-16,-10);
			DrawTextW(dc,g_VisibleDialogue.c_str(),-1,&area,DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
		}
		SelectObject(dc,oldFont);
		EndPaint(window,&paint);
		return 0;
	}
	return CallWindowProcW(g_OriginalDialogueWindowProc,window,message,wParam,lParam);
}

void UpdateHudWindows()
{
	if(!g_World) return;
	const auto values=g_World->GetHudValues();
	if(values!=g_StatusValues) {g_StatusValues=values;InvalidateRect(g_StatusWindow,nullptr,FALSE);}
	const auto equipment=g_World->GetEquipmentText();
	if(equipment!=g_EquipmentText) {g_EquipmentText=equipment;InvalidateRect(g_EquipmentWindow,nullptr,FALSE);}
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
	UpdateHudWindows();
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

	if (key == 27) g_World->DismissDialogue();
	if (key == ' ') g_World->NextDialoguePage();
	if (key == 'g' || key == 'G') g_World->GatherResource();
	if (key == 'b' || key == 'B') g_World->ShowResources();
	if (key == 'v' || key == 'V') g_World->StoreResources();
	if (key == 't' || key == 'T') g_World->CraftGatheringTool();
	if (key == 'q' || key == 'Q') g_World->InspectFacility();
	if (key == 'k' || key == 'K') g_World->StudyFacility();
	if (key == 'j' || key == 'J') g_World->ShowJournal();
	if (key == 'h' || key == 'H') g_World->ShowLocation();
	if (key == 'm' || key == 'M') g_World->ReceiveMorse();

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
	g_DialogueWindow = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 90, 548, 1100, 152, gameWindow, nullptr, GetModuleHandleW(nullptr), nullptr);
	g_OriginalDialogueWindowProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(g_DialogueWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(DialogueWindowProc)));
	g_UiFont=CreateFontW(21,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,HANGUL_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,L"Malgun Gothic");
	g_StatusWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,18,18,224,164,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	g_EquipmentWindow=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,928,18,334,180,gameWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
	SetWindowLongPtrW(g_StatusWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
	SetWindowLongPtrW(g_EquipmentWindow,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(DialogueWindowProc));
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

	if(g_UiFont) DeleteObject(g_UiFont);
	delete g_World;
	delete g_Renderer;
	return 0;
}
