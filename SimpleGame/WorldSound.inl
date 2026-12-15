// Transient audio state only. Never consume the simulation RNG or alter a save.
void PrototypeWorld::SpatialSound(GameSound::Cue cue,float x,float y,float range,float strength)
{
    const float dx=x-m_PlayerX,dy=y-m_PlayerY,d=std::hypot(dx,dy);
    if(d>=range) return;
    const float pan=.65f*(dx-dy)/(.42f+d);
    m_Sounds.spatial(cue,strength*(1-d/range),pan);
}

void PrototypeWorld::ItemSound(int item)
{
    using namespace ItemArt;
    using C=GameSound::Cue;
    switch(item) {
    case Scrap:case Ore:case MachinePart:case Wire:case Needle:case Pot:case Pick:case Drill:
        m_Sounds.emit(C::Metal);break;
    case Glass:case EmptyBottle:m_Sounds.emit(C::Glass);break;
    case Fiber:case Thread:case Bandage:case ClothWrap:case CleanCloth:case Jacket:case Workwear:
        m_Sounds.emit(C::Cloth);break;
    case Water:case Ration:case Medkit:case Flashlight:case Fuel:m_Sounds.emit(C::Plastic);break;
    default:m_Sounds.emit(C::Pickup);break;
    }
}

void PrototypeWorld::RestEndSound()
{
    m_Sounds.emit(m_SleepOnSofa?GameSound::Cue::SeatRise:GameSound::Cue::Wake);
}

GameSound::Scene PrototypeWorld::SoundScene() const
{
    const bool inside=m_Interior.model>=0;
    const int city=inside?WorkshopCityAt(HomeAddress(m_Interior)):-1;
    const auto weather=CurrentWeather();
    GameSound::Scene scene{DayLighting::WithWeather(DayLighting::WorldHour(m_WorldSeconds),weather).lamps,inside,false,
        weather.rain,city>=0 && m_CityWorkshops[city].stage>=WorkshopStage::Powered};
    scene.placement=m_Sounds.placement;
    scene.season=weather.calendar.season;
    scene.wind=fminf(1.f,.13f+weather.cloud*.48f+weather.rain*.32f+weather.snow*.31f);
    scene.river=inside?0.f:fmaxf(0.f,1.f-fmaxf(0.f,RiverBankClearance(m_PlayerX,m_PlayerY))/5.f);
    if(!m_Sleeping && !IsIncapacitated()) {
        const bool running=m_PlayerMoving && m_PlayerPoseSpeed>PlayerMotion::WalkSpeed+PlayerMotion::StopSpeed;
        scene.exertion=fminf(1.f,(running?.31f:0.f)+fmaxf(0.f,1.f-m_Stamina/48.f));
        scene.distress=fminf(1.f,(m_Bleeding?.52f:0.f)+fmaxf(0.f,1.f-m_Health/55.f));
    }
    if(inside && m_GridAudio==1 && m_StartPower<.3f) {
        const int key=RoomKey();
        if(m_DecorKey==key || m_DecorKey==key+0x10000000)
            scene.cooling=std::any_of(m_Decor.begin(),m_Decor.end(),[](const RoomDecor& d){return d.asset==SupplyMesh::Fridge;});
    }
    scene.vent=inside && m_GridAudio==1 && m_StartPower<.9f?1.f:0.f;
    scene.grid=m_AudioGrid;
    scene.lamps=scene.night*m_AudioLamp*(inside?.12f:1.f);
    scene.pipes=m_PumpState==PumpState::Operational?
        fmaxf(0.f,1.f-std::hypot(m_PlayerX-m_WaterPoint[0],m_PlayerY-m_WaterPoint[1])/4.f)*
        (m_PumpFlowUntil>m_WorldSeconds?1.f:.25f):0.f;
    scene.crowd=m_AudioCrowd;scene.robots=m_RobotAudio;scene.danger=m_AudioDanger;
    AddTrafficSound(scene);
    return scene;
}

void PrototypeWorld::UpdateSoundscape(float dt)
{
    using C=GameSound::Cue;
    const float prev=m_AudioClock;
    m_AudioClock+=dt;
    m_StartPower=fmaxf(0.f,m_StartPower-dt);
    m_Lightning=fmaxf(0.f,m_Lightning-dt);
    if(m_ThunderDelay>0 && (m_ThunderDelay-=dt)<=0) m_Sounds.emit(C::Thunder);
    // Refresh proximity at 8 Hz rather than scanning the world in the audio callback.
    if(prev>0 && int(prev*8)==int(m_AudioClock*8)) return;
    auto due=[&](float period,float offset=0.f) {
        return int((int(prev*8)*.125f+offset)/period)!=int((int(m_AudioClock*8)*.125f+offset)/period);
    };
    if(m_Sleeping && due(5.2f)) m_Sounds.emit(C::Snore);
    if(!m_Sleeping && !IsIncapacitated()) {
        if(m_Satiety<kLowNeed && due(27.f,19.f)) m_Sounds.emit(C::Hunger);
        if((m_Bleeding || m_Health<34.f) && due(13.f,10.f)) m_Sounds.emit(C::Groan);
    }
    if(due(23.f,18.f) && CurrentWeather().rain>.62f) {
        m_Lightning=.26f;
        m_ThunderDelay=.82f+.38f*(int(m_AudioClock/23)%5);
    }
    const bool inside=m_Interior.model>=0;
    const int powered=FridgePowered()?1:0;
    if(m_GridAudio>=0 && powered!=m_GridAudio) {
        m_Sounds.emit(powered?C::BootUp:C::Blackout);
        m_StartPower=powered?1.5f:0.f;
    }
    m_GridAudio=powered;
    m_AudioGrid=0;m_AudioLamp=0;
    if(powered) {
        for(const auto& site:m_Facilities) if(site.type==TypeId(FacilityType::IntegratedPowerFacility) && site.powerRestored)
            m_AudioGrid=fmaxf(m_AudioGrid,1.f-std::hypot(site.x-m_PlayerX,site.y-m_PlayerY)/9.f);
        if(m_StartPower<1.2f && !m_Streetscape.empty()) {
            const int x=int(std::round(m_PlayerX)),y=int(std::round(m_PlayerY));
            for(int j=y-2;j<=y+2;++j) for(int i=x-2;i<=x+2;++i) {
                if(abs(i)>kWorldExtent || abs(j)>kWorldExtent) continue;
                if(m_Streetscape[(j+kWorldExtent)*kWorldSide+i+kWorldExtent]==1)
                    m_AudioLamp=fmaxf(m_AudioLamp,1.f-std::hypot(i-m_PlayerX,j-m_PlayerY)/2.5f);
            }
        }
    }
    int nearby=0;
    for(int i=0;i<int(m_Residents.size());++i) {
        const auto& n=m_Residents[i];
        if(!n.IsAutonomous() || n.car>=0 || HomeAddress(n.interior)!=HomeAddress(m_Interior) ||
            std::hypot(n.worldX-m_PlayerX,n.worldY-m_PlayerY)>4.f) continue;
        const float offset=float((unsigned(i)*37u)%127u);
        if(n.rest==ResidentRest::Sleeping) {
            if(due(4.7f,offset)) SpatialSound(C::Snore,n.worldX,n.worldY,2.2f,.53f);
            continue;
        }
        ++nearby;
        if(n.jobProgress>0 && due(2.7f,offset)) SpatialSound(C::Work,n.worldX,n.worldY,3.f,.55f);
        else if(due(67.f,offset)) SpatialSound(n.fatigue>60?C::Yawn:(i%2?C::Sneeze:C::Cough),n.worldX,n.worldY,4.f,.66f);
    }
    m_AudioCrowd=fminf(1.f,fmaxf(0.f,(nearby-2)*.18f));
    m_RobotAudio={};m_AudioDanger=0;
    for(const auto& g:m_Guards) {
        const auto p=g.Position();
        const float dx=p[0]-m_PlayerX,dy=p[1]-m_PlayerY,d=std::hypot(dx,dy);
        if(d>7) continue;
        const float scale=inside?.18f:1.f;
        const float offset=float(g.district&15);
        if(g.disabled) {
            if(!g.salvaged && due(g.collapseRemaining>0?.5f:7.1f,offset)) SpatialSound(C::Spark,p[0],p[1],3.f,scale*.6f);
            continue;
        }
        const float level=scale*(1-d/7.f);
        auto& motor=m_RobotAudio[!g.patrol?0:g.Surveyor()?2:1];
        if(level>motor.level) motor={g.state==GuardState::Pursuit?1.f:g.patrol?.48f:.1f,level,.65f*(dx-dy)/(.42f+d),0};
        m_AudioDanger=fmaxf(m_AudioDanger,level*(g.target==PlayerTarget?1.f:.45f));
        if(g.health<65.f && due(g.health<30?1.6f:4.3f,offset)) SpatialSound(C::Fault,p[0],p[1],5.f,scale);
        if(g.state==GuardState::Idle && due(g.patrol?4.5f:7.5f,offset)) SpatialSound(C::Probe,p[0],p[1],6.f,scale);
    }
}
