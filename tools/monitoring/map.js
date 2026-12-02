// Developer inventory and full-world canvas. All text is rendered with textContent.
const dev = {data:null,index:null,names:null,districtNames:null,regionOptionsKey:null,focus:null,missing:false,inventoryPage:0,mapPage:0,features:[],selected:null,actorId:null,actorChoices:[],seed:null,terrain:null,terrainMap:null,cx:0,cy:0,zoom:1,drag:null,width:1000,height:640,mapVisible:typeof IntersectionObserver!=='function'};
const buildingColors={'생활':'#73c0ff','공공·안전':'#ffbd76','산업':'#e88d77','연구':'#a9d985','기반·통신':'#7edbd8'};
const terrainColors={r:'#87949b',b:'#d6c9a1',u:'#39454a',q:'#545052',c:'#111924',w:'#255c80',f:'#244c3e',a:'#394b39',m:'#69655a'};
function updateSelect(id,options,defaultLabel){const selected=$(id).value;$(id).replaceChildren(new Option(defaultLabel,''),...options.map(([name,v])=>new Option(name,v)));if(options.some(o=>o[1]===selected))$(id).value=selected}
function regionName(f){return `${dev.names.get(f.cityId)||f.cityId} · ${dev.districtNames.get(f.districtId)||f.districtId}`}
function featureFilter(prefix){
 const type=$(prefix+'Type').value,category=$(prefix+'Category').value,query=$(prefix+'Search').value.toLocaleLowerCase();
 return f=>(type===''||String(f.typeId)===type)&&(!category||f.category===category)&&
  (!query||[f.name,f.address,f.type,f.category,regionName(f)].join(' ').toLocaleLowerCase().includes(query));
}
function sameTerrainMap(a,b){
 return a===b||Boolean(a&&b&&a.minX===b.minX&&a.maxX===b.maxX&&a.minY===b.minY&&a.maxY===b.maxY&&
  a.step===b.step&&a.rows.length===b.rows.length&&a.rows.every((row,i)=>row===b.rows[i]));
}
function renderDeveloper(data,focus,missing,index,names,districtNames){
 const focusChanged=dev.focus!==focus||dev.missing!==missing;
 const featuresChanged=dev.index!==index,worldChanged=dev.seed!==data.worldSeed;
 const districtOptions=(data.districts||[]).map(d=>[`${names.get(d.cityId)||d.cityId} · ${d.name}`,d.id]);
 const regionOptionsKey=JSON.stringify([districtOptions,[...districtNames]]);
 const regionsChanged=dev.regionOptionsKey!==regionOptionsKey;
 if(focusChanged)dev.inventoryPage=0;
 dev.data=data;dev.index=index;dev.names=names;dev.districtNames=districtNames;dev.focus=focus;dev.missing=missing;
 if(featuresChanged){
  const categories=index.categories.map(c=>[c,c]);
  const types=index.catalog.map(type=>[type.name,String(type.typeId)]);
  for(const prefix of ['inventory','map']){
   updateSelect(prefix+'Category',categories,'전체 분류');
   updateSelect(prefix+'Type',types,'전체 유형');
  }
 }
 if(regionsChanged){dev.regionOptionsKey=regionOptionsKey;updateSelect('mapDistrict',districtOptions,'전체 월드')}
 if(worldChanged){clearActor();dev.seed=data.worldSeed;dev.selected=null;dev.cx=0;dev.cy=0;dev.zoom=1;dev.mapPage=0}
 if(!sameTerrainMap(dev.terrainMap,data.worldMap)){
  dev.terrainMap=data.worldMap;
  buildTerrain(data.worldMap);
 }
 if(featuresChanged||focusChanged||regionsChanged)renderInventory();
 if(featuresChanged||regionsChanged||worldChanged)renderMapResults();
 if(dev.selected)showFeature(dev.selected,false);
 refreshActor();
 drawMap();
}
function renderInventory(){if(!dev.data)return;
 const district=(dev.data.districts||[]).find(d=>d.id===dev.focus);
 $('inventoryTitle').textContent=district?`${dev.names.get(district.cityId)||district.cityId} · ${district.name} · 3D 건물 목록`:dev.missing?'현재 구 건물·시설 — 위치 정보 없음':'전체 구 3D 건물 목록';
 const features=dev.focus?dev.index.byDistrict.get(dev.focus)?.features||[]:dev.index.features;
 const items=dev.missing?[]:features.filter(featureFilter('inventory'));
 dev.inventoryPage=Math.min(dev.inventoryPage,Math.max(0,Math.ceil(items.length/50)-1));$('inventoryCount').textContent=`${items.length}곳 · 미발견 건물 포함`;$('inventory').replaceChildren();
 for(const f of items.slice(dev.inventoryPage*50,(dev.inventoryPage+1)*50)){const row=el('tr'),button=el('button','지도에서 보기');button.onclick=()=>showFeature(f.id);const cell=el('td');cell.append(button);row.append(el('td',`${f.name}\n${f.address}`),el('td',`${f.category}\n${f.type}`),el('td',`${regionName(f)}\n(${f.position.x}, ${f.position.y})`),cell);$('inventory').append(row)}
 if(!items.length){const row=el('tr'),cell=el('td','표시할 건물·시설이 없습니다. 새 게임 상태를 기다리거나 검색 조건을 바꿔 주세요.','empty');cell.colSpan=4;row.append(cell);$('inventory').append(row)}
 pageStatus('inventory',dev.inventoryPage,items.length);
}
function pageStatus(prefix,page,count){$(prefix+'Page').textContent=`${page+1} / ${Math.max(1,Math.ceil(count/50))} 페이지`;$(prefix+'Prev').disabled=page===0;$(prefix+'Next').disabled=(page+1)*50>=count}
function renderMapResults(){if(!dev.data)return;
 const district=$('mapDistrict').value;
 const features=district?dev.index.byDistrict.get(district)?.features||[]:dev.index.features;
 dev.features=features.filter(featureFilter('map'));
 dev.mapPage=Math.min(dev.mapPage,Math.max(0,Math.ceil(dev.features.length/50)-1));$('mapCount').textContent=`지도 검색 결과 ${dev.features.length}곳 / 전체 ${dev.index.features.length}곳`;$('mapResults').replaceChildren();
 for(const f of dev.features.slice(dev.mapPage*50,(dev.mapPage+1)*50)){const button=el('button',`${f.category} · ${f.name}`);button.style.cssText='display:block;width:100%;text-align:left;margin-bottom:8px';button.onclick=()=>showFeature(f.id);$('mapResults').append(button)}
 if(!dev.features.length)$('mapResults').append(el('p','검색 결과가 없습니다.'));pageStatus('map',dev.mapPage,dev.features.length);
}
function showFeature(id,recenter=true){const f=(dev.data?.features||[]).find(f=>f.id===id&&dev.index.features.some(entry=>entry.id===f.id));if(!f)return;clearActor();dev.selected=id;$('mapDetail').replaceChildren(el('h3',f.name));
 for(const text of [`건물 유형: ${f.type}`,`분류: ${f.category}`,`3D 모델: ${f.modularModel.variantSlug || f.modularModel.slug}`,`주소: ${f.address}`,`구: ${regionName(f)}`,`좌표: X ${f.position.x}, Y ${f.position.y}`,`개발자 ID: ${f.id}`])$('mapDetail').append(el('p',text));
 if(f.kind==='facility')for(const text of [`게임 발견 여부: ${f.discovered?'발견':'미발견 (개발자 화면에 공개)'}`,`연구 자료: ${value(f.researchMaterial)}`,`자원 유형 ID: ${value(f.resourceType)} · 초기 비축량: ${value(f.resourceStock)} · 채집량: ${value(f.resourceTaken)}`])$('mapDetail').append(el('p',text));
 if(recenter){dev.cx=f.position.x;dev.cy=f.position.y;dev.zoom=12;$('worldMapSection').scrollIntoView({behavior:'smooth',block:'start'});drawMap()}
}
function visibleActors(){
 const district=$('mapDistrict').value;
 const residents=$('mapNpcs').checked?dev.data?.npcs||[]:[];
 const enemies=$('mapEnemies').checked?dev.data?.enemies||[]:[];
 return [...residents,...enemies].filter(a=>a.position&&(!district||a.districtId===district));
}
function clearActor(){
 dev.actorId=null;dev.actorChoices=[];$('actorCard').hidden=true;
 $('actorChoices').replaceChildren();
}
function actorName(a){return a.name||a.role||a.id}
function refreshActor(){
 if(!dev.actorId)return;
 const visible=visibleActors(),a=visible.find(item=>item.id===dev.actorId);
 if(!a){clearActor();return}
 const resident=(dev.data.npcs||[]).some(n=>n.id===a.id);
 const featureName=id=>id&&(dev.index.features.find(f=>f.id===id)?.name||id);
 const target=a.targetId==='player'?'플레이어':(dev.data.npcs||[]).find(n=>n.id===a.targetId);
 const targetName=typeof target==='object'?actorName(target)+' ('+target.id+')':target;
 const destination=featureName(a.destinationId),building=featureName(a.buildingId);
 $('actorTitle').textContent=(resident?'주민 · ':'기계 적 · ')+actorName(a);
 $('actorIdentity').textContent=[resident&&a.role,a.id].filter(Boolean).join(' · ');
 $('actorActivity').textContent='현재 행동 · '+[value(a.state),destination&&('목적지 '+destination),targetName&&('대상 '+targetName)].filter(Boolean).join(' · ');
 const location=[dev.names.get(a.cityId)||a.cityId,dev.districtNames.get(a.districtId)||a.districtId,building,a.floor!=null&&a.floor+'층'].filter(Boolean);
 $('actorLocation').textContent='현재 위치 · '+(location.join(' · ')||'지역 정보 없음');
 $('actorCoordinates').textContent='X '+a.position.x+' / Y '+a.position.y+' 타일';
 const choices=$('actorChoices'),others=dev.actorChoices.filter(id=>visible.some(actor=>actor.id===id));
 choices.hidden=others.length<2;
 if(!choices.hidden){
  if(choices.length!==others.length||others.some((id,i)=>choices.options[i].value!==id)){
   choices.replaceChildren(...others.map(id=>{
    const item=visible.find(actor=>actor.id===id);
    return new Option(actorName(item)+' · '+id,id);
   }));
  }
  choices.value=a.id;
 }
 $('actorCard').hidden=false;
}
$('actorChoices').onchange=e=>{dev.actorId=e.target.value;refreshActor();drawMap()};
$('actorClose').onclick=()=>{clearActor();drawMap()};
function buildTerrain(map){dev.terrain=null;if(!map?.rows?.length)return;const canvas=document.createElement('canvas');canvas.width=map.rows[0].length;canvas.height=map.rows.length;const context=canvas.getContext('2d'),pixels=context.createImageData(canvas.width,canvas.height);
 for(let y=0;y<canvas.height;y++)for(let x=0;x<canvas.width;x++){const color=terrainColors[map.rows[y][x]]||'#15202a',i=(y*canvas.width+x)*4;pixels.data[i]=parseInt(color.slice(1,3),16);pixels.data[i+1]=parseInt(color.slice(3,5),16);pixels.data[i+2]=parseInt(color.slice(5,7),16);pixels.data[i+3]=255}context.putImageData(pixels,0,0);dev.terrain=canvas;
}
function dimensions(){const canvas=$('worldMap');const box=canvas.getBoundingClientRect();dev.width=Math.max(1,box.width);dev.height=Math.max(1,box.height);const ratio=devicePixelRatio||1;if(canvas.width!==Math.round(dev.width*ratio)||canvas.height!==Math.round(dev.height*ratio)){canvas.width=Math.round(dev.width*ratio);canvas.height=Math.round(dev.height*ratio)}const map=dev.data?.worldMap;const span=(map?.maxX??1024)-(map?.minX??-1024)+1+(map?.maxY??1024)-(map?.minY??-1024)+1;return {canvas,ratio,scale:Math.max(.001,Math.min((dev.width-48)/span,(dev.height-96)/(span*.5)))*dev.zoom}}
// Match PrototypeWorld::WorldToScreen (64 x 32 tiles), with canvas Y pointing down.
function screenPoint(p,scale){const x=p.x-dev.cx,y=p.y-dev.cy;return {x:(x-y)*scale+dev.width/2,y:-(x+y)*scale*.5+dev.height/2}}
function worldOffset(x,y,scale){return {x:(x*.5-y)/scale,y:(-x*.5-y)/scale}}
function drawMap(){if(!dev.mapVisible)return;const {canvas,ratio,scale}=dimensions(),ctx=canvas.getContext('2d');ctx.setTransform(ratio,0,0,ratio,0,0);ctx.fillStyle='#0c1721';ctx.fillRect(0,0,dev.width,dev.height);if(!dev.data){ctx.fillStyle='#a6b5cc';ctx.fillText('게임의 전체 지도 정보를 기다리고 있습니다.',25,35);return}
 const map=dev.data.worldMap;if(dev.terrain&&map){const origin=screenPoint({x:map.minX,y:map.minY},scale);ctx.save();ctx.imageSmoothingEnabled=false;ctx.transform(scale,-scale*.5,-scale,-scale*.5,origin.x,origin.y);ctx.drawImage(dev.terrain,0,0,map.maxX-map.minX+1,map.maxY-map.minY+1);ctx.restore()}
 ctx.font='12px Segoe UI,Malgun Gothic';ctx.textAlign='center';for(const city of dev.data.cities){if(!city.position)continue;const p=screenPoint(city.position,scale),radius=(city.radius||60)*scale;ctx.strokeStyle='#81a5ba88';ctx.beginPath();if(city.bounds){const b=city.bounds;const corners=[[b.minX,b.minY],[b.maxX,b.minY],[b.maxX,b.maxY],[b.minX,b.maxY]];corners.forEach(([x,y],i)=>{const q=screenPoint({x,y},scale);i?ctx.lineTo(q.x,q.y):ctx.moveTo(q.x,q.y)});ctx.closePath()}else ctx.ellipse(p.x,p.y,radius*Math.SQRT2,radius/Math.SQRT2,0,0,Math.PI*2);ctx.stroke();if($('mapLabels').checked){ctx.strokeStyle='#091420';ctx.lineWidth=4;ctx.strokeText(city.name,p.x,p.y-12);ctx.fillStyle='#e3effb';ctx.fillText(city.name,p.x,p.y-12);ctx.lineWidth=1}}
 for(const d of dev.data.districts||[]){if(!d.bounds)continue;const b=d.bounds;ctx.strokeStyle=d.id===dev.data.player?.districtId?'#7dffbe':'#a2bdc144';ctx.lineWidth=d.id===dev.data.player?.districtId?2:1;ctx.beginPath();[[b.minX,b.minY],[b.maxX,b.minY],[b.maxX,b.maxY],[b.minX,b.maxY]].forEach(([x,y],i)=>{const q=screenPoint({x,y},scale);i?ctx.lineTo(q.x,q.y):ctx.moveTo(q.x,q.y)});ctx.closePath();ctx.stroke()}ctx.lineWidth=1;
 if($('mapLabels').checked&&dev.zoom>=2)for(const d of dev.data.districts||[]){if(!d.position)continue;const p=screenPoint(d.position,scale);ctx.fillStyle='#b9d8ee';ctx.fillText(d.name,p.x,p.y)}
 for(const f of dev.features){const p=screenPoint(f.position,scale);if(p.x<0||p.y<0||p.x>dev.width||p.y>dev.height)continue;ctx.fillStyle=buildingColors[f.category];const r=f.kind==='facility'?Math.min(6,2+dev.zoom*.2):Math.min(4,1+dev.zoom*.1);if(f.kind==='facility'){ctx.beginPath();ctx.arc(p.x,p.y,r,0,Math.PI*2);ctx.fill()}else ctx.fillRect(p.x-r,p.y-r,r*2,r*2)}
 const actors=visibleActors(),enemyIds=new Set((dev.data.enemies||[]).map(enemy=>enemy.id));
 for(const actor of actors){
  const p=screenPoint(actor.position,scale);
  ctx.beginPath();
  if(enemyIds.has(actor.id)){
   const r=5;ctx.fillStyle='#ff675e';ctx.strokeStyle='#241214';
   ctx.moveTo(p.x,p.y-r);ctx.lineTo(p.x+r,p.y);ctx.lineTo(p.x,p.y+r);ctx.lineTo(p.x-r,p.y);ctx.closePath();ctx.fill();ctx.stroke();
  }else{ctx.fillStyle='#cba1ff';ctx.arc(p.x,p.y,3,0,Math.PI*2);ctx.fill()}
 }
 const selected=actors.find(a=>a.id===dev.actorId)||dev.features.find(f=>f.id===dev.selected);if(selected){const p=screenPoint(selected.position,scale);ctx.strokeStyle='#fff';ctx.lineWidth=2;ctx.beginPath();ctx.arc(p.x,p.y,12,0,Math.PI*2);ctx.stroke();ctx.lineWidth=1;ctx.fillStyle='#fff';ctx.fillText(actorName(selected),p.x,p.y-18)}
 if(dev.data.player?.position){const p=screenPoint(dev.data.player.position,scale);ctx.fillStyle='#7dffbe';ctx.beginPath();ctx.moveTo(p.x,p.y-9);ctx.lineTo(p.x+7,p.y+7);ctx.lineTo(p.x-7,p.y+7);ctx.closePath();ctx.fill();ctx.fillText('플레이어',p.x,p.y+23)}
 ctx.textAlign='left';ctx.fillStyle='#e3effb';ctx.fillText(`확대 ${dev.zoom.toFixed(1)}× · 중심 (${dev.cx.toFixed(0)}, ${dev.cy.toFixed(0)})`,16,24);
 ctx.textAlign='center';ctx.fillText('북 · 게임 화면 위',dev.width/2,22);ctx.fillText('남 · 게임 화면 아래',dev.width/2,dev.height-14);ctx.textAlign='left';ctx.fillText('서',12,dev.height/2);ctx.textAlign='right';ctx.fillText('동',dev.width-12,dev.height/2);
}
for(const id of ['inventoryType','inventoryCategory','inventorySearch'])$(id).addEventListener('input',()=>{dev.inventoryPage=0;renderInventory()});
for(const id of ['mapType','mapCategory','mapDistrict','mapSearch'])$(id).addEventListener('input',()=>{dev.mapPage=0;renderMapResults();refreshActor();drawMap()});
for(const id of ['mapLabels','mapNpcs','mapEnemies'])$(id).addEventListener('input',()=>{refreshActor();drawMap()});
for(const prefix of ['inventory','map'])for(const [suffix,step] of [['Prev',-1],['Next',1]])$(prefix+suffix).onclick=()=>{dev[prefix+'Page']+=step;prefix==='map'?renderMapResults():renderInventory()};
$('mapFit').onclick=()=>{dev.cx=0;dev.cy=0;dev.zoom=1;drawMap()};$('mapPlayer').onclick=()=>{const p=dev.data?.player?.position;if(p){dev.cx=p.x;dev.cy=p.y;dev.zoom=8;drawMap()}};
$('mapZoomIn').onclick=()=>{dev.zoom=Math.min(100,dev.zoom*1.5);drawMap()};$('mapZoomOut').onclick=()=>{dev.zoom=Math.max(1,dev.zoom/1.5);drawMap()};
const mapCanvas=$('worldMap');mapCanvas.addEventListener('wheel',e=>{e.preventDefault();const {scale}=dimensions(),box=mapCanvas.getBoundingClientRect(),x=e.clientX-box.left-dev.width/2,y=e.clientY-box.top-dev.height/2,offset=worldOffset(x,y,scale),wx=dev.cx+offset.x,wy=dev.cy+offset.y;dev.zoom=Math.max(1,Math.min(100,dev.zoom*Math.exp(-e.deltaY*.001)));const next=worldOffset(x,y,dimensions().scale);dev.cx=wx-next.x;dev.cy=wy-next.y;drawMap()},{passive:false});
mapCanvas.onpointerdown=e=>{dev.drag={x:e.clientX,y:e.clientY,cx:dev.cx,cy:dev.cy,moved:false};mapCanvas.setPointerCapture(e.pointerId)};
mapCanvas.onpointermove=e=>{if(!dev.drag)return;const {scale}=dimensions(),dx=e.clientX-dev.drag.x,dy=e.clientY-dev.drag.y,offset=worldOffset(dx,dy,scale);dev.drag.moved||=Math.abs(dx)+Math.abs(dy)>5;if(!dev.drag.moved)return;dev.cx=dev.drag.cx-offset.x;dev.cy=dev.drag.cy-offset.y;drawMap()};
mapCanvas.onpointerup=e=>{
 const drag=dev.drag;dev.drag=null;
 if(!drag||drag.moved||!dev.data)return;
 const box=mapCanvas.getBoundingClientRect(),{scale}=dimensions(),x=e.clientX-box.left,y=e.clientY-box.top;
 const distance=item=>{const p=screenPoint(item.position,scale);return (p.x-x)**2+(p.y-y)**2};
 const radius=e.pointerType==='touch'?12:7;
 const hits=visibleActors().map(actor=>({id:actor.id,d:distance(actor)})).filter(hit=>hit.d<=radius*radius).sort((a,b)=>a.d-b.d);
 if(hits.length){
  if(dev.selected)$('mapDetail').replaceChildren(el('h3','건물·시설을 선택하세요'));
  dev.selected=null;dev.actorId=hits[0].id;dev.actorChoices=hits.map(hit=>hit.id);refreshActor();
 }else{
  clearActor();
  let chosen=null,best=144;
  for(const f of dev.features){const d=distance(f);if(d<best){best=d;chosen=f}}
  if(chosen)showFeature(chosen.id,false);
 }
 drawMap();
};
mapCanvas.onpointercancel=()=>{dev.drag=null};
if(typeof IntersectionObserver==='function')new IntersectionObserver(([entry])=>{
 dev.mapVisible=entry.isIntersecting;
 if(dev.mapVisible)drawMap();
}).observe(mapCanvas);
new ResizeObserver(drawMap).observe(mapCanvas);
if(snapshot)render();else drawMap();
