> 최신 도로 폭·시설 크기·시설별 에셋 연결은 ROAD_AND_SCALE_UPGRADE.md와 FACILITY_SCALE_AND_ART.md를 기준으로 합니다.

> 최신 미술 방향: 이 문서의 현대식 이미지 13장은 미래 폐허 팩으로 교체되었습니다. 후보 수와 셀 역할은 유지합니다. 현재 시대·발전 상태·파일 정보는 FUTURE_RUIN_ASSETS.md와 FUTURE_RUIN_PROMPTS.json을 기준으로 합니다.

# 에셋 다양화 적용

## 적용 결과

- 새 PNG 시트 13장, 새 오브젝트 외형 52개(건물·시설 44개, 거리 소품·나무 8개).
- 총 PNG 36장, 스프라이트 117개. 시설 후보 이미지 31개에서 74개로 증가.
- 시설 유형 144개 모두 2~13개 외형 후보를 사용하며 출력할 때는 하나를 선택한다.
- 주거·일반 상점 5개, 공장·작업장 최대 13개, 의료·학교·약국·통신 등 특수시설은 용도에 맞는 2개 후보.
- 월드 시드·구역·번지·위치로 외형을 결정해 같은 시드에서 재현된다.
- 일반 배경 건물의 약 80%는 위치 기반으로 새 주거·공공·상업·산업 실루엣을 선택한다.
- 차량·가로등·벤치·쓰레기통과 숲의 나무에도 새 변형을 적용한다.
- 새 에셋은 원본 비율을 기존 배치 범위 안에서 보존한다.
- 셀별 텍스처와 주 오브젝트 마스크를 유지해 다른 에셋의 파편 혼입을 방지한다.

## 파일 및 제작 프롬프트 세트

내장 image_gen 도구 및 imagegen 스킬 사용. 공통 프롬프트: 현실적인 폐허 한국 도시 생존 게임의 사진/PBR 질감, 30도 등각 정투영 카메라, 좌상단 자연광, 차분한 콘크리트·벽돌·녹슨 금속 재질. 정확한 2×2 동등 셀, 실제 투명 알파 배경, 셀마다 완전한 실루엣과 충분한 여백. 오브젝트를 바닥 중앙에 고정하고 이웃 셀 교차·떨어진 파편·인물·문자·배경·지면 타일을 제외한다. 각 오브젝트는 형태·지붕·창 배열·재질을 뚜렷이 다르게 제작한다.

| 프로젝트 파일 | 셀별 제작 대상(좌상·우상·좌하·우하) |
|---|---|
| SimpleGame/Assets/residential-houses.png | 한옥형 주택·벽돌 방갈로·콘크리트 2층 주택·목조 보수 주택 |
| SimpleGame/Assets/residential-apartments.png | 좁은 벽돌 아파트·긴 저층 아파트·L자 중층 아파트·중정형 아파트 |
| SimpleGame/Assets/retail-variants.png | 모퉁이 식료품점·약국·식당·수리점 |
| SimpleGame/Assets/civic-variants.png | 학교·병원·도서관·행정청사 |
| SimpleGame/Assets/industrial-light.png | 제재소·금속 작업장·창고·섬유 공장 |
| SimpleGame/Assets/industrial-heavy.png | 제철소·화학 처리동·전자 조립공장·제지 공장 |
| SimpleGame/Assets/utilities-variants.png | 변전소·수처리시설·하수 펌프장·태양광 유지보수동 |
| SimpleGame/Assets/research-variants.png | 통신국·천문대·데이터센터·생물 실험동 |
| SimpleGame/Assets/public-variants.png | 공동광장 정자·공동 취사장·예배당·체육관 |
| SimpleGame/Assets/transport-variants.png | 철도역·버스 정비동·주유소·차량정비소 |
| SimpleGame/Assets/industrial-resources.png | 광석 파쇄시설·콘크리트 혼합시설·곡물 제분시설·고철 선별장 |
| SimpleGame/Assets/street-furniture.png | 폐배송차량·가로등·벤치·쓰레기통 |
| SimpleGame/Assets/nature-trees.png | 소나무·참나무·은행나무·포플러 |

## 검증

144개 유형의 후보 이미지 연결과 파일 존재는 tools/audit_building_assets.py로 검사한다.
GPU 테스트는 112개 아틀라스 셀과 단일 이미지 5개에서 분리된 불투명 파편이 없음을 검사한다.
각 유형에서 후보가 서로 다른지, 후보를 반복 선택해도 같은 결과인지 검사한다.
월드 렌더링 미리보기에서 배경 건물과 시설의 새 실루엣을 확인한다.
전체 에셋 미리보기: Debug/expanded-assets.bmp. 적용 월드 미리보기: Debug/expanded-city.bmp.
건물별 외형 후보 상세 목록: BUILDING_ASSET_MAPPING.md.
