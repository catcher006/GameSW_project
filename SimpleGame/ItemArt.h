#pragma once

// Resource slots match the saved bag. The remaining cells are world objects and equipment.
namespace ItemArt {
enum Slot { Wood, Stone, Scrap, Ore, RawWater, Crop, Fiber, Clay, Herb, MedicalSupplies,
    Electronics, MachinePart, Fuel, BuildingMaterial, Record, Fish, Cell,
    Water, Ration, Medkit, Upgrade, Chip, Knife, Pistol, Ammo, Pick, Drill, Crate, Cache, Shaft, Seed, EmptyCell, Count };
constexpr int Columns=6, Rows=5, Layer=52;
constexpr wchar_t Filename[]=L"survival-items.png";
inline const wchar_t* Name(int slot) {
    static const wchar_t* const names[]={L"목재",L"석재",L"고철",L"광석",L"원수",L"작물",L"식물 섬유",L"점토",L"약초",
        L"의료 소모품",L"전자부품",L"기계부품",L"연료",L"건설자재",L"기록 매체",L"수산물",L"에너지 셀",
        L"정수된 물",L"보존 식량",L"의료 키트",L"무기 강화 부품",L"생존 훈련 칩",L"전투 칼",L"권총",L"탄약",L"채굴 도구",L"착암기",L"작물 상자",L"장비함",L"구동축",L"종자",L"빈 에너지 셀"};
    static_assert(sizeof(names)/sizeof(names[0])==Count,"Item atlas names");
    return slot>=0 && slot<Count?names[slot]:L"";
}
}
