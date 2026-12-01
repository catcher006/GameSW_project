#pragma once
#include "FacilityCatalog.h"
#include "WorldLayout.h"

namespace WorldContent {
static constexpr int kPhaseOneTextileLimitPerDistrict = 14;
static const int kReadableSignPercent = 60;
static const int kDamagedSignPercent = 25;
static const int kMissingSignPercent = 15;
static const int kExteriorCluePercent = 65;
static const int kResourceTypeCount = 17;
enum SiteAffinity { AnySite=0, CoastalSite=1, RiverSite=2, HighlandSite=3, IndustrialSite=4, UrbanCoreSite=5 };
struct SiteBalance {
    int weight; unsigned cityMask; int minStartDistance, maxWorld, affinity;
    const char* basicType;
    int ruinResource, ruinStock, pickupAmount, renewalSeconds;
    bool needsTool; int restoredResource, restoredPerDay, lastLayout;
};
static const SiteBalance kSiteBalance[] = {
    {42,1023u,0,0,0,"주거 시설",0,6,2,0,false,0,4,-1}, // 0 독립 주거동
    {42,1023u,0,0,0,"주거 시설",0,6,2,0,false,0,4,1}, // 1 공동 주거동
    {28,1023u,0,0,5,"상업 시설",5,8,2,0,false,5,6,-1}, // 2 생활물자 공급점
    {16,1023u,0,0,5,"상업 시설",5,8,2,0,false,5,6,2}, // 3 시장·교역장
    {12,1023u,0,0,5,"창고·물류 시설",5,8,2,0,false,5,6,-1}, // 4 공동비축·물류창고
    {4,1023u,0,0,0,"의료 시설",9,5,1,0,false,9,6,-1}, // 5 생활의료센터
    {4,1023u,0,0,0,"교육·자료 시설",14,5,1,0,false,14,5,-1}, // 6 교육·자료관
    {18,1023u,0,0,0,"농업·식량 시설",5,12,2,300,false,5,6,-1}, // 7 재배생산시설
    {7,112u,0,0,0,"농업·식량 시설",15,8,2,0,false,15,8,-1}, // 8 축산·생물성 식량시설
    {8,1023u,0,0,5,"농업·식량 시설",2,5,1,0,false,2,4,-1}, // 9 식량가공·보존공장
    {4,1023u,0,0,0,"위생 시설",4,8,2,0,false,4,4,-1}, // 10 공공위생·세정시설
    {8,1023u,0,0,0,"제조·정비 시설",6,12,2,240,false,5,6,-1}, // 11 의류·생활용품 제작소
    {4,1023u,0,0,0,"운송 시설",12,5,1,0,false,12,4,-1}, // 12 교통·운송터미널
    {4,1023u,0,0,0,"대피 시설",2,5,1,0,false,2,4,-1}, // 13 공공대피소
    {3,1023u,0,0,5,"행정·기록 시설",14,5,1,0,false,14,4,-1}, // 14 도시행정청
    {1,1u,0,1,5,"행정·기록 시설",14,5,1,0,false,14,5,-1}, // 15 중앙정부청사
    {4,1023u,0,0,5,"행정·기록 시설",14,5,1,0,false,14,5,3}, // 16 국가기록원
    {4,1023u,0,0,5,"안전 시설",2,5,1,0,false,2,4,-1}, // 17 경찰서
    {4,1023u,0,0,5,"안전 시설",2,5,1,0,false,2,4,-1}, // 18 소방서
    {4,1023u,0,0,0,"군사 시설",2,5,1,0,false,2,4,-1}, // 19 군사주둔지
    {8,1023u,0,0,4,"제조·정비 시설",0,24,3,0,false,0,4,-1}, // 20 제작·정비공방
    {4,774u,0,0,3,"채굴 시설",3,18,2,0,true,3,4,-1}, // 21 채굴·광물선별장
    {4,1023u,0,0,4,"제조·정비 시설",2,24,3,0,false,2,4,-1}, // 22 폐기물·자원재생공장
    {1,898u,180,1,4,"제조·정비 시설",11,8,2,0,false,13,10,-1}, // 23 금속제련·합금공장
    {7,1023u,0,0,0,"제조·정비 시설",7,24,3,0,false,7,4,-1}, // 24 화학·첨단소재공장
    {7,1023u,0,0,4,"제조·정비 시설",1,24,3,0,false,1,4,-1}, // 25 건축·설비부재공장
    {3,898u,0,0,4,"제조·정비 시설",13,8,2,0,false,13,10,-1}, // 26 정밀기계부품공장
    {1,1023u,300,1,4,"제조·정비 시설",10,6,1,0,false,10,4,-1}, // 27 기계·로봇·운송장비공장
    {2,898u,0,0,4,"전기·전자 시설",10,6,1,0,false,11,10,-1}, // 28 전자·센서·통신장비공장
    {4,1023u,0,0,0,"전기·전자 시설",16,5,1,0,false,16,4,-1}, // 29 반도체·미세공정공장
    {14,1023u,0,0,5,"의료 시설",9,5,1,0,false,9,6,3}, // 30 생물소재·의약품공장
    {1,1023u,300,1,0,"연구 시설",10,6,1,0,false,14,5,-1}, // 31 정보·전자연구소
    {1,1023u,300,1,0,"연구 시설",14,5,1,0,false,14,5,-1}, // 32 기계·응용물리연구소
    {2,898u,0,0,4,"연구 시설",11,8,2,0,false,11,10,-1}, // 33 소재·나노연구소
    {4,1023u,0,0,0,"연구 시설",8,5,1,0,false,8,5,-1}, // 34 생명·환경연구소
    {1,1023u,0,1,0,"에너지 시설",16,5,1,0,false,16,12,-1}, // 35 통합전력시설
    {9,1023u,0,0,2,"수자원 시설",4,12,2,180,false,4,4,-1}, // 36 통합수자원시설
    {4,1023u,0,0,0,"통신·데이터 시설",10,6,1,0,false,10,4,-1}, // 37 통신교환·관제국
    {4,1023u,0,0,0,"통신·데이터 시설",10,6,1,0,false,10,4,-1}, // 38 연산·데이터센터
    {4,1023u,0,0,4,"통신·데이터 시설",10,6,1,0,false,14,6,3}, // 39 공공방송·재난경보국
};
static_assert(sizeof(kSiteBalance)/sizeof(kSiteBalance[0]) == kSiteTypeCount,
              "Every facility needs balance data");
inline bool SiteAvailable(int type, LayoutVersion layout) {
    const int last=kSiteBalance[type].lastLayout;
    return last<0 || static_cast<int>(layout)<=last;
}
}
