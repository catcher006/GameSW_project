from pathlib import Path
import json,re,collections
ROOT=Path(__file__).resolve().parents[1]
rows=json.loads((ROOT/"FACILITY_ART_RULES.json").read_text(encoding="utf-8-sig"))
source=(ROOT/"SimpleGame/Renderer.cpp").read_text(encoding="utf-8")
header=(ROOT/"SimpleGame/FacilityArtRules.h").read_text(encoding="utf-8-sig")
names=re.findall(r'L"([^"]+\.png)"',source[source.index("const wchar_t* names[]"):source.index("wchar_t modulePath")])
files={i if i<16 else i+1:n for i,n in enumerate(names)}
assert len(rows)==144 and len(names)==49
compiled=re.findall(r'\{(\d+),\{\{([^}]+)\}\},([\d.]+)f,([\d.]+)f,([\d.]+)f\}',header)
assert len(compiled)==144
lines=["# Facility asset mapping","","| ID | Facility | Group | Size (m) | Candidates |","|---|---|---|---|---|"]
used=set()
for row,entry in zip(rows,compiled):
 count,cells,l,w,h=entry
 refs=row["refs"]
 assert int(count)==len(refs)
 assert list(map(int,cells.split(",")))[:2*len(refs)]==sum(refs,[])
 assert list(map(float,(l,w,h)))==row["size"]
 assert len(set(map(tuple,refs)))==len(refs)
 sources=[]
 for layer,q in refs:
  assert layer in files and (layer not in (5,7,8,11,13,16,17,23,35,36) or (row["id"]==60 and layer==5 and q==0))
  assert (ROOT/"SimpleGame/Assets"/files[layer]).is_file()
  assert 0<=q<4
  used.add((layer,q));sources.append(files[layer]+":"+str(q))
 lines.append("| "+str(row["id"])+" | "+row["name"]+" | "+row["group"]+" | "+" x ".join(map(str,row["size"]))+" | "+" / ".join(sources)+" |")
assert rows[125]["group"]=="bus" and rows[38]["group"]==rows[133]["group"]=="airport"
assert rows[128]["group"]=="rail" and rows[39]["group"]=="mine"
assert rows[94]["group"]=="aquaculture" and rows[89]["group"]=="livestock"
assert rows[65]["group"]=="garden" and rows[63]["group"]=="ore"
(ROOT/"BUILDING_ASSET_MAPPING.md").write_text("\n".join(lines)+"\n",encoding="utf-8")
print("PASS:",len(rows),"semantic facility rules,",len(used),"unique cells; terminal/airport/rail/mine checks passed")
