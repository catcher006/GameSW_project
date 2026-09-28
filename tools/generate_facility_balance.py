from __future__ import annotations
import re
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'MAP_OBJECT_BALANCE.md'
CATALOG=ROOT/'SimpleGame'/'FacilityCatalog.h'
HEADER=ROOT/'SimpleGame'/'FacilityBalance.h'
CITIES=['세원','화진','명주','세림','광림','유천','해원','태성','청림','도원']
RESOURCES=['목재','석재','고철','광석','원수','작물','식물 섬유','점토','약초','의료 소모품','전자부품','기계부품','연료','건설자재','기록 매체','수산물','에너지 셀']
AFFINITY={'일반':0,'해안':1,'하천':2,'산지':3,'산업권':4,'도심':5}

def table(section,next_section):
    text=SOURCE.read_text(encoding='utf-8')
    start=text.index('## '+section)
    end=text.index('## '+next_section,start) if next_section else len(text)
    lines=text[start:end].splitlines()
    return [line.strip().strip('|').split('|') for line in lines if line.startswith('| ') and not line.startswith('|---')]

def clean(row):return [cell.strip() for cell in row]
spawn=[clean(row) for row in table('생성 확률과 간판명','폐허 자원과 복구 설계')][1:]
resources=[clean(row) for row in table('폐허 자원과 복구 설계','시설 밖의 월드 오브젝트')][1:]
names=re.findall(r'^\{"([^"]+)",',CATALOG.read_text(encoding='utf-8'),re.M)
assert len(spawn)==len(resources)==len(names)==144,(len(spawn),len(resources),len(names))
records=[]
for i,(s,r,name) in enumerate(zip(spawn,resources,names)):
    assert len(s)==10 and len(r)==9,(i,s,r)
    assert int(s[0])==int(r[0])==i and s[1]==r[1]==name,(i,name,s,r)
    weight=int(s[2]);distance=int(s[5]);cap=int(s[6]);affinity=AFFINITY[s[7]]
    assert weight>0 and distance>=0 and cap>=0
    cities=s[4].split('·') if s[4]!='전국' else CITIES
    assert len(set(cities))==len(cities) and all(city in CITIES for city in cities)
    mask=sum(1<<CITIES.index(city) for city in cities)
    assert s[8] and s[9] and '|' not in s[8] and '|' not in s[9]
    ruin=RESOURCES.index(r[2]);stock=int(r[3]);pickup=int(r[4]);renewal=int(r[5]);tool=int(r[6]=='필요')
    restored=RESOURCES.index(r[7]);per_day=int(r[8])
    assert stock>0 and pickup>0 and renewal>=0 and per_day>0
    records.append((weight,mask,distance,cap,affinity,s[8],s[9],ruin,stock,pickup,renewal,tool,restored,per_day))

def literal(s):return '"'+s.replace('\\','\\\\').replace('"','\\"')+'"'
header=['#pragma once','#include "FacilityCatalog.h"','','namespace WorldContent {','static const int kResourceTypeCount = 17;','enum SiteAffinity { AnySite=0, CoastalSite=1, RiverSite=2, HighlandSite=3, IndustrialSite=4, UrbanCoreSite=5 };','struct SiteBalance {','    int weight; unsigned cityMask; int minStartDistance, maxWorld, affinity;','    const char* basicType; const char* signBase;','    int ruinResource, ruinStock, pickupAmount, renewalSeconds;','    bool needsTool; int restoredResource, restoredPerDay;','};','static const SiteBalance kSiteBalance[] = {']
for i,rec in enumerate(records):
    weight,mask,distance,cap,affinity,basic,sign,ruin,stock,pickup,renewal,tool,restored,per_day=rec
    vals=[str(weight),str(mask)+'u',str(distance),str(cap),str(affinity),literal(basic),literal(sign),str(ruin),str(stock),str(pickup),str(renewal),'true' if tool else 'false',str(restored),str(per_day)]
    header.append('    {'+','.join(vals)+'}, // '+str(i)+' '+names[i])
header+=['};','static_assert(sizeof(kSiteBalance)/sizeof(kSiteBalance[0]) == kSiteTypeCount,','              "Every facility needs balance data");','}','']
evidence_text=SOURCE.read_text(encoding='utf-8')
evidence={}
for label,key in [('읽을 수 있는 간판','kReadableSignPercent'),('훼손된 간판','kDamagedSignPercent'),('간판 없음','kMissingSignPercent'),('주변 단서 잔존','kExteriorCluePercent')]:
    match=re.search(r'^\| '+re.escape(label)+r' \| (\d+) \|$',evidence_text,re.M)
    assert match, f'Missing evidence probability: {label}'
    value=int(match.group(1))
    assert 0<=value<=100
    evidence[key]=value
assert sum(evidence[k] for k in ['kReadableSignPercent','kDamagedSignPercent','kMissingSignPercent'])==100
header[4:4]=[f'static const int {key} = {value};' for key,value in evidence.items()]
header_text='\n'.join(header)
if not HEADER.exists() or HEADER.read_text(encoding='utf-8')!=header_text:
    HEADER.write_text(header_text,encoding='utf-8')
# Keep the computed percentage visible beside its editable source weight.
total=sum(r[0] for r in records)
text=SOURCE.read_text(encoding='utf-8')
lines=text.splitlines()
active=False
for n,line in enumerate(lines):
    if line=='## 생성 확률과 간판명':active=True;continue
    if active and line.startswith('## '):active=False
    if active and line.startswith('| ') and not line.startswith('| ID'):
        cells=[v.strip() for v in line.strip().strip('|').split('|')]
        if len(cells)==10 and cells[0].isdigit():
            i=int(cells[0]);cells[3]=f'{100*records[i][0]/total:.2f}%'
            lines[n]='| '+' | '.join(cells)+' |'
document_text='\n'.join(lines).rstrip()+'\n'
if SOURCE.read_text(encoding='utf-8')!=document_text:
    SOURCE.write_text(document_text,encoding='utf-8')
print(f'{len(records)} facility rules compiled from Markdown; total weight {total}')
