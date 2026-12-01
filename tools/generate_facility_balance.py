from __future__ import annotations
import json
import re
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'data'/'facility-balance.json'
CATALOG=ROOT/'SimpleGame'/'FacilityCatalog.h'
HEADER=ROOT/'SimpleGame'/'FacilityBalance.h'
data=json.loads(SOURCE.read_text(encoding='utf-8'))
assert data['schema_version']==1
names=re.findall(r'^\{"([^\"]+)\",',CATALOG.read_text(encoding='utf-8'),re.M)
assert len(data['facilities'])==len(names)==40
records=[]
for i,row in enumerate(data['facilities']):
    assert row['id']==i and row['name']==names[i]
    keys=['weight','city_mask','min_start_distance','max_world','affinity','basic_type','ruin_resource','ruin_stock','pickup_amount','renewal_seconds','requires_tool','restored_resource','restored_per_day']
    rec=tuple(row[k] for k in keys)
    weight,mask,distance,cap,affinity,basic,ruin,stock,pickup,renewal,tool,restored,per_day=rec
    assert all(type(v) is int for v in (weight,mask,distance,cap,affinity,ruin,stock,pickup,renewal,tool,restored,per_day))
    assert weight>0 and 0<mask<1024 and distance>=0 and cap>=0 and 0<=affinity<=5
    assert isinstance(basic,str) and basic and not any(c in basic for c in '\n\r')
    assert 0<=ruin<17 and 0<=restored<17 and stock>0 and pickup>0 and renewal>=0 and tool in (0,1) and per_day>0
    last_layout=row.get('last_layout',-1)
    assert type(last_layout) is int and last_layout>=-1
    records.append((*rec,last_layout))

def literal(s):return '"'+s.replace('\\','\\\\').replace('"','\\"')+'"'
header=['#pragma once','#include "FacilityCatalog.h"','#include "WorldLayout.h"','','namespace WorldContent {','static const int kResourceTypeCount = 17;','enum SiteAffinity { AnySite=0, CoastalSite=1, RiverSite=2, HighlandSite=3, IndustrialSite=4, UrbanCoreSite=5 };','struct SiteBalance {','    int weight; unsigned cityMask; int minStartDistance, maxWorld, affinity;','    const char* basicType;','    int ruinResource, ruinStock, pickupAmount, renewalSeconds;','    bool needsTool; int restoredResource, restoredPerDay, lastLayout;','};','static const SiteBalance kSiteBalance[] = {']
for i,rec in enumerate(records):
    weight,mask,distance,cap,affinity,basic,ruin,stock,pickup,renewal,tool,restored,per_day,last_layout=rec
    vals=[str(weight),str(mask)+'u',str(distance),str(cap),str(affinity),literal(basic),str(ruin),str(stock),str(pickup),str(renewal),'true' if tool else 'false',str(restored),str(per_day),str(last_layout)]
    header.append('    {'+','.join(vals)+'}, // '+str(i)+' '+names[i])
header+=['};','static_assert(sizeof(kSiteBalance)/sizeof(kSiteBalance[0]) == kSiteTypeCount,','              "Every facility needs balance data");','}','']
evidence=data['evidence']
keys=('kReadableSignPercent','kDamagedSignPercent','kMissingSignPercent','kExteriorCluePercent')
assert set(evidence)==set(keys)
assert all(type(evidence[k]) is int and 0<=evidence[k]<=100 for k in keys)
assert sum(evidence[k] for k in keys[:3])==100
header[5:5]=[f'static const int {key} = {evidence[key]};' for key in keys]
textile_limit=data['phase_one_textile_limit_per_district']
assert type(textile_limit) is int and textile_limit>=1
header.insert(5,f'static constexpr int kPhaseOneTextileLimitPerDistrict = {textile_limit};')
header[-2:-2]=['inline bool SiteAvailable(int type, LayoutVersion layout) {',
    '    const int last=kSiteBalance[type].lastLayout;',
    '    return last<0 || static_cast<int>(layout)<=last;', '}']
header_text='\n'.join(header)
if not HEADER.exists() or HEADER.read_text(encoding='utf-8')!=header_text:
    HEADER.write_text(header_text,encoding='utf-8')
print(f'{len(records)} facility rules compiled from JSON; total weight {sum(r[0] for r in records)}')
