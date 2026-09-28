# 렌더링 성능 및 Draw Call 분석 리포트

## 목적

이 문서는 현재 프로토타입의 렌더링 비용을 지속적으로 관찰하고, 월드 확장과 구조 변경 시 성능 의사결정의 기준으로 사용한다.

실행 중 생성되는 원본 로그는 PerformanceLogs/render_profile_v1.csv에 1초 간격으로 누적된다. 로그와 메쉬 캐시는 개발 환경별 산출물이므로 Git에는 포함하지 않는다.

## 현재 측정 결과

사용자가 제공한 초기 로그의 수치는 다음과 같다.

| 지표 | 값 |
| --- | ---: |
| Draw calls/frame | 2.0 |
| FPS 평균 | 65.7 |
| FPS 최저 | 37.2 |
| FPS 최고 | 76.2 |

최종 월드 화면 검증에서는 tests/run-render-benchmark.cmd로 10개 도시를 각각 20프레임 측정했다. 사진 질감 이미지, 경계 혼합, 원근 투영과 깊이 정렬을 적용한 Debug 빌드의 도시별 평균 렌더 시간은 측정 실행에 따라 약 13~20 ms였다. 마지막 10개 도시 실행은 약 13~16 ms였다(2026-09-25, 이 개발 환경). 도시와 강·교량 화면을 저장해 배치 순서를 육안으로 확인했다. 이 수치는 전체 게임 루프의 출시 성능을 뜻하지 않으며, 출시 목표 판단에는 Release 빌드와 대상 하드웨어 측정이 필요하다.

현재 2 draw calls/frame은 정상이다.

1. 장면의 모든 삼각형 인스턴스를 하나의 scene batch로 제출한다.
2. HDR, Bloom, Tone Mapping, Vignette를 수행하는 fullscreen post-process pass를 한 번 제출한다.

따라서 장면 배치가 버퍼 용량을 넘지 않는 한 기본 draw call은 scene 1회와 post-process 1회, 총 2회다. 이 수치만 낮추는 것은 더 이상 의미 있는 목표가 아니다.

## 프로파일 로그

CSV 열의 의미는 다음과 같다.

| 열 | 의미 | 분석 용도 |
| --- | --- | --- |
| session_id | 실행 세션 식별자 | 실행별 비교 |
| elapsed_seconds | 시작 후 경과 시간 | 구간 탐색 |
| fps | 1초 구간 평균 FPS | 체감 성능 추세 |
| average_frame_ms | 평균 프레임 시간 | FPS보다 직접적인 비용 비교 |
| minimum_frame_ms, maximum_frame_ms | 구간 최소/최대 프레임 시간 | 순간 끊김 탐지 |
| average_draw_calls, last_draw_calls | 전체 OpenGL draw 호출 | 배치 분할 감시 |
| average_scene_batches, last_scene_batches | 장면 인스턴스 배치 횟수 | 인스턴스 버퍼 overflow 감시 |
| average_triangle_instances, last_triangle_instances | 삼각형 인스턴스 수 | 실제 장면 복잡도 비교 |
| average_instance_upload_kib | 프레임당 인스턴스 업로드량 | CPU-GPU 전송 비용 추적 |
| mesh_cache_memory_hits | 실행 중 메모리 캐시 적중 누적 | 반복 primitive 재사용 확인 |
| mesh_cache_disk_hits | 디스크 캐시 로드 누적 | 시작 시 캐시 재사용 확인 |
| mesh_cache_writes | 새 메쉬 캐시 생성 누적 | 캐시 누락 또는 버전 변경 확인 |

콘솔은 같은 정보를 압축해 출력한다.

~~~text
[프로파일] FPS: 60.0 | Frame ms avg/min/max: 16.7/14.0/29.0 | Draw calls/frame: 2.0 | Last draw calls: 2 | Scene batches/frame: 1.0 | Triangle instances/frame: 12400.0 | Cache M/D/W: 30/3/0
~~~

현재 프레임 시간은 게임 루프 기준의 wall-clock 수치다. GPU만의 실행 시간을 분리해야 할 때는 다음 단계로 OpenGL timer query를 추가한다.

## 현재 렌더링 구조

- 모든 2D 도형은 삼각형 fan으로 분해된다.
- 정적 단위 삼각형은 MeshCache/unit_triangle.mesh에서 로드하거나 최초 1회 생성한다.
- 원의 정규화된 외곽점은 MeshCache/circle_세그먼트.mesh로 저장하고, 이후 메모리와 디스크 캐시에서 재사용한다.
- 각 실제 삼각형은 세 꼭짓점, 색상, UV 좌표, 텍스처 배열 레이어를 instance buffer에 기록한다.
- 지형·건물·거리 소품 이미지는 하나의 OpenGL texture array에 로드한다. 도형과 이미지는 동일한 장면 배치에서 그려지므로 깊이 순서를 유지하면서 재질 전환 draw call을 추가하지 않는다.
- glDrawArraysInstanced가 모든 장면 인스턴스를 한 번에 제출한다.
- 후처리 pass는 장면 framebuffer를 읽어 별도 1회 draw 한다.

디스크 캐시는 primitive 형상 재생성과 삼각함수 계산을 줄인다. 월드 위치, 색, 애니메이션처럼 매 프레임 바뀌는 값은 인스턴스 데이터로만 제출한다.

## Draw Call 감소 전략

### 현재 단계: 유지

현재 장면 draw 1회와 post-process 1회는 이미 적절하다. 이 상태에서는 draw call을 더 줄이는 것보다 프레임 시간, 삼각형 인스턴스, 업로드량을 우선 관찰한다.

### 배치 overflow 방지

인스턴스 버퍼가 용량을 넘으면 scene batch가 둘 이상으로 나뉘고 draw call이 증가한다.

- scene_batches/frame이 1보다 커지는 구간을 먼저 찾는다.
- 청크 활성 반경, 표시 거리, LOD를 조절한다.
- 큰 시설과 고밀도 잔해는 삼각형 수가 적은 원거리 표현을 사용한다.
- 버퍼 증설은 메모리와 업로드량 로그를 확인한 뒤 결정한다.

### 재질과 텍스처 추가 시

현재는 단색과 이미지 재질을 같은 셰이더와 texture array에서 처리한다. 자산 수가 배열 한계를 넘거나 별도 blend mode가 필요해지면 재질 전환이 draw call 증가의 주요 원인이 된다.

- 같은 blend mode와 shader를 공유하는 텍스처는 texture atlas 또는 texture array에 수용한다.
- opaque와 alpha blend 대상을 분리해 정렬 비용과 상태 변경을 관리한다.
- render key로 shader, blend mode, texture page를 묶어 제출한다.
- 투명 객체는 시각적 순서를 보존해야 하므로 무조건적인 재정렬을 금지한다.

### 정적 월드 청크

오픈 월드의 지형, 도로, 변하지 않는 시설 외형은 다음 단계에서 청크 메시로 승격한다.

- 청크 생성 시 로컬 좌표 메시를 생성하고 파일 캐시에 저장한다.
- 활성 청크만 GPU VBO로 올리고, 멀어진 청크의 GPU 리소스는 LRU 정책으로 해제한다.
- 청크별 material group을 인스턴싱하거나 multi-draw indirect로 제출한다.
- 플레이어, NPC, 전리품, 애니메이션 발광 효과는 동적 인스턴스 경로에 남긴다.

이 방식은 현재 primitive 캐시보다 큰 구조 변경이므로, maximum_frame_ms와 average_instance_upload_kib가 목표 장비 예산을 지속적으로 초과할 때 도입한다.

### GPU 주도 제출

월드 규모와 재질 수가 크게 늘어난 뒤에만 고려한다.

- compute shader 기반 visibility culling
- indirect draw command buffer
- multi-draw indirect
- occlusion query 또는 hierarchical depth culling

현재 2 draw call 환경에서는 이 단계가 오히려 복잡성과 디버깅 비용을 늘릴 수 있다.

## 분석 절차

1. 동일한 seed와 동일한 해상도로 60초 이상 이동, 전투, 시설 밀집 지역을 측정한다.
2. CSV를 세션별로 분리해 FPS 평균보다 maximum_frame_ms와 scene batch 수를 우선 비교한다.
3. last_draw_calls가 2보다 크거나 last_scene_batches가 1보다 큰 상태가 반복되면 버퍼 overflow 또는 별도 pass 추가 원인을 확인한다.
4. FPS 저하가 있어도 draw call이 2이고 인스턴스 수가 일정하면 CPU 업데이트, Win32 UI 갱신, shader/post-process, GPU 동기화를 별도로 측정한다.
5. 최적화 전후에는 같은 경로, 같은 seed, 같은 해상도를 유지해 결과를 비교한다.

## 다음 판단 기준

- Draw calls/frame이 2이고 Scene batches/frame이 1이면 draw call 최적화는 우선순위가 낮다.
- Triangle instances/frame 또는 average_instance_upload_kib가 증가하면서 프레임 시간이 악화되면 LOD와 청크 메시화를 검토한다.
- maximum_frame_ms만 간헐적으로 높으면 캐시 미스, 자원 생성, UI 갱신, 운영체제 스케줄링을 먼저 분리한다.
- 동일 구간에서 FPS, Frame ms, Scene batches, Triangle instances가 함께 악화될 때 렌더링 구조 변경의 근거가 충분하다.

## 곡선 강·고정 필지 적용 후 측정 (2026-09-25)

동일한 10개 도시, 20프레임 Debug 벤치마크에서 도시 화면은 약 10.7~11.8 ms, 교량 화면은 실행별 약 9.6~12.0 ms였다. 강 수면과 얕은 물을 연속 중심선으로 투영하고, 건물 필지는 생성 시 확정해 렌더링 중 출입 방향을 재계산하지 않는다. 이 벤치마크는 숨긴 1280×720 OpenGL 창에서 월드 업데이트, 렌더 호출, glFinish 동기화를 함께 측정한다. 실제 입력·오디오·표시 화면의 전체 게임 루프 시간과 같지는 않다.


## 방향별 건물·구역·보행 공간 적용 후 측정 (2026-09-25)

동일한 시드 20260915, 1280×720, 숨긴 OpenGL 창, NVIDIA GeForce RTX 4070 Laptop GPU에서 10개 도시를 각각 예열 3프레임 뒤 20프레임 측정했다. 이번 개발 PC의 최종 x86 Release 결과는 도시별 평균 1.74~2.15 ms였다. 같은 코드의 Debug 실행은 약 10.0~11.0 ms였다. 값에는 월드 업데이트, 렌더 호출과 glFinish가 포함된다. Release 재측정 명령은 tests/run-render-benchmark-release.cmd이다. 이 수치만으로 다른 GPU·CPU의 출시 성능을 보장할 수 없으며 실제 대상 PC에서는 같은 스크립트와 장시간 플레이 경로를 다시 측정해야 한다.
