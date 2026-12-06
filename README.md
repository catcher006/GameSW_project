# 문명 재건 샌드박스 RPG

현재 기획과 향후 결정 사항은 [개인 게임 개발 프로젝트](https://app.notion.com/p/7f136f479835831ca883813f84604178)에서 관리합니다.

실행은 MSVC v145 C++ 데스크톱 빌드 도구, Python 3, OpenGL 3.3 호환 프로필을 지원하는 Windows 그래픽 드라이버가 필요합니다. 솔루션의 Release | x86을 빌드한 뒤 루트의 `start-game.cmd`를 실행합니다. x64 빌드는 `x64\Release\SimpleGame.exe`를 실행합니다. GLFW는 저장소에 포함되며 빌드 시 각 플랫폼의 DLL이 출력 폴더에 복사됩니다.

기본 플레이는 60 FPS이며 VSync는 꺼져 있습니다. 예를 들어 `start-game.cmd --fps=30 --vsync=on`으로 실행할 수 있습니다. `--fps`는 30, 60, 90, 120, 144, 165, 240, `unlimited`를 지원합니다. 무제한 벤치마크는 게임 창을 전경에 두고 `--fps=unlimited --vsync=off`로 실행합니다.

게임에서 F1은 조작 안내, I는 근처 주민의 상태 또는 공방 주민의 방향을 표시합니다. F5로 저장하고 F9로 이어합니다. 개인 생활 버전의 슬롯은 `%LOCALAPPDATA%\Reascend\personal-world.save`입니다. 이전 버전의 `world.save`는 별도로 보존합니다.

로컬 Markdown은 이 README.md와 [AGENTS.md](AGENTS.md)만 허용합니다. 새 문서·변경 내역·계획은 기존 Notion 담당 페이지를 수정합니다. 새 Notion 페이지도 명시적인 사용자 요청 또는 분리안 승인 후에만 만듭니다.

검사: python tools/validate_docs.py
Blender 모델링 원본: `art/blender/modeling-workspace.blend`. 이 PC의 연결 도구 `start-blender.cmd`와 `tools/blender/`는 로컬 전용이며 Git에서 제외합니다.
새 체크아웃의 커밋 검사 설치: git config --local core.hooksPath .githooks
커밋 검사는 Git index도 확인하므로 이전 문서의 삭제를 함께 스테이징해야 합니다. CI에서도 같은 검사를 실행합니다.

docs/notion-map.json은 현재 문서 주소만 저장합니다. data/facility-balance.json은 오프라인 빌드용 실행 데이터이며 기획 문서 사본이 아닙니다.
