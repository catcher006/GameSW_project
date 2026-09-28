# 플레이어 리깅 애니메이션

## 게임 적용

한 캐릭터의 스켈레탈 Idle/Walk/Run 클립을 Blender에서 등각 8방향으로 렌더링했다. 상태마다 16장의 연속 포즈가 있으며, 각 PNG 아틀라스는 16열 × 8행, 셀 크기 192×192다.

| 상태 | 게임 에셋 | 재생 방식 |
|---|---|---|
| 정지 | `SimpleGame/Assets/player-rig-idle-8dir-16-v1.png` | 0~15번 호흡 동작 |
| 걷기 | `SimpleGame/Assets/player-rig-walk-8dir-16-v1.png` | 정지 전용 0번, 이동 1~16번 |
| 달리기 | `SimpleGame/Assets/player-rig-run-8dir-16-v1.png` | 정지 전용 0번, 이동 1~16번 |

방향 순서는 아래·왼쪽 아래·왼쪽·왼쪽 위·위·오른쪽 위·오른쪽·오른쪽 아래다. 몸통, 골반, 무릎, 발목, 팔이 동일한 뼈대의 연속 프레임에서 함께 움직이므로 양발 지지와 체공 동작이 서로 맞는다. 이동 중에는 0번으로 되돌아가지 않는다. 짧은 프레임 경계 보간과 정지↔이동 진입 보간만 사용한다. 프레임 위상은 충돌 이후 실제 이동 거리로 진행한다.

이동 설정은 `SimpleGame/PlayerAnimation.h`에서 관리한다. 맵의 넓은 도로와 화면 크기에 맞춰 걷기 2.00타일/s, 달리기 4.00타일/s로 설정했다. 완전한 양발 한 주기는 각각 1.40타일과 2.25타일이며, 속도가 바뀌어도 실제 이동 거리에 따라 발동작이 이어진다. 대각선 입력은 정규화한다.

화면 표시 높이는 플레이어 96px, NPC 90px로 `SimpleGame/ScreenScale.h`에서 관리한다. 캐릭터 발은 기존 지면 좌표에 고정하고 그림자 크기도 함께 조정했다.

## 제작·출처

렌더링 원본은 [three.js 공식 Soldier.glb 예제](https://github.com/mrdoob/three.js/blob/dev/examples/models/gltf/Soldier.glb)의 Mixamo 캐릭터와 Idle/Walk/Run 애니메이션이다. [Adobe Mixamo FAQ](https://helpx.adobe.com/creative-cloud/faq/mixamo-faq.html)는 캐릭터와 애니메이션을 비디오게임을 포함한 상업 프로젝트에 사용할 수 있다고 설명한다. 원본 GLB는 임시 제작 입력이며 게임 에셋 폴더에 배포하지 않는다. 게임에는 투명 스프라이트를 넣는다.

`tools/player_animation/render_gait.py`에서 카메라, 의상 재질, 조명, 애니메이션 샘플링을 정의한다. 밀폐형 헬멧을 제거하고 머리 관절에 피부·짧은 머리카락·코 형상을 붙였다. 눈과 입은 피부 재질 표면에 표현해 작은 스프라이트에서도 얼굴이 가려지지 않게 했다. 의상은 채도를 낮춘 흙빛 외피, 청록색 수선 장갑판, 어두운 작업복으로 구성한다. 원본의 손상된 질감은 유지하고 UV 섬마다 재질을 나눠 모든 방향과 동작에 같은 디자인을 적용한다. `tools/player_animation/build_atlases.ps1 -SourceGlb <Soldier.glb 경로>`를 실행하면 프레임을 굽고 세 아틀라스를 다시 만든다. Blender 4.5와 FFmpeg가 필요하다.

게임은 실행 파일 옆 `Assets`뿐 아니라 작업 원본의 `SimpleGame/Assets`도 검색한다. 개발 빌드에서는 원본 아틀라스를 우선 읽어 `Debug`와 `x64/Debug`의 오래된 복사본이 새 디자인을 가리지 않도록 한다. 배포 빌드는 실행 파일 옆 에셋을 사용한다.

## 검증

`tests/run-exploration-tests.cmd`: 8방향, 이동 거리 기반 위상, Shift 달리기, 0번 제외 반복 및 기존 탐험 기능.

`tests/run-render-benchmark.cmd ..\Debug\player-rig-loops.bmp player-loops 0 verify`: 408개 텍스처 레이어, 양발 반주기 실루엣 차이, 24개 GPU 루프 경계와 기존 월드 에셋.

`player-motion` 벤치마크 모드는 게임 렌더러에서 정면·측면 걷기·달리기 한 주기의 28개 연속 화면을 저장한다. `Debug/player-human-final.bmp`로 실제 월드의 캐릭터 크기·얼굴·발 위치를, `Debug/player-human-closeups.bmp`로 걷기와 달리기 중 얼굴을 확인했다. `Debug`, `Release`, `x64/Debug`, `x64/Release`의 세 아틀라스 파일 해시가 모두 작업 원본과 일치한다.
