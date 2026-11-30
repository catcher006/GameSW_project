# AI 기계 사냥 생존 시제품

새 시제품 **잔향**(작업명)은 Windows에서 Python 3와 Tk를 사용합니다. 루트의 `start-hunted.cmd`를 실행하고 Enter로 시작합니다. 이전 문명 재건 시제품은 `start-game.cmd`로 실행합니다.

현재 기획과 향후 결정 사항은 [게임 개발 프로젝트 · AI 생존 게임 기획](https://app.notion.com/p/42836f4798358183af6fe3452909a958)에서 관리합니다.

실행은 Visual Studio 2022의 C++ 데스크톱 도구, Python 3, OpenGL 3.3 호환 프로필을 지원하는 Windows 그래픽 드라이버가 필요합니다. 솔루션의 Release | x86을 빌드한 뒤 루트의 `start-game.cmd`를 실행합니다. x64 빌드는 `x64\Release\SimpleGame.exe`를 실행합니다. GLFW는 저장소에 포함되며 빌드 시 각 플랫폼의 DLL이 출력 폴더에 복사됩니다.

로컬 Markdown은 이 README.md와 [AGENTS.md](AGENTS.md)만 허용합니다. 새 문서·변경 내역·계획은 기존 Notion 담당 페이지를 수정합니다. 새 Notion 페이지도 명시적인 사용자 요청 또는 분리안 승인 후에만 만듭니다.

검사: python tools/validate_docs.py
Blender 모델링 원본: `art/blender/modeling-workspace.blend`. 이 PC의 연결 도구 `start-blender.cmd`와 `tools/blender/`는 로컬 전용이며 Git에서 제외합니다.
새 체크아웃의 커밋 검사 설치: git config --local core.hooksPath .githooks
커밋 검사는 Git index도 확인하므로 이전 문서의 삭제를 함께 스테이징해야 합니다. CI에서도 같은 검사를 실행합니다.

docs/notion-map.json은 현재 문서 주소만 저장합니다. data/facility-balance.json은 오프라인 빌드용 실행 데이터이며 기획 문서 사본이 아닙니다.
