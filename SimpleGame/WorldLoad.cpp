#include "stdafx.h"
#include "WorldArchive.h"

using namespace WorldSaveDetail;

std::unique_ptr<PrototypeWorld> PrototypeWorld::LoadGame(const std::wstring& path,Renderer* renderer,int width,int height)
{
    int format=0;
    std::string data;
    if(!ReadSaveFile(path,format,data)) return {};
    uint32_t seed=0;
    std::istringstream input(data);
    if(!(input>>seed)) return {};
    int layout=0;
    const int latestLayout=format>=21?int(WorldContent::LayoutVersion::WalkableDistricts):
        format>=20?int(WorldContent::LayoutVersion::NeighborhoodBlocks):
        format==19?int(WorldContent::LayoutVersion::StreetFronts):(std::min)(4,format-11);
    if(format>=12 && (!(input>>layout) || layout<0 || layout>latestLayout)) return {};
    bool expanded=format>=17;
    if(format>=18 && !(input>>expanded)) return {};
    auto world=std::make_unique<PrototypeWorld>(renderer,width,height,seed,static_cast<WorldContent::LayoutVersion>(layout),expanded);
    ProgressArchive archive(input);
    if(format>=59 && (input>>std::ws).peek()=='A') {
        std::string tag;
        size_t count=0;
        if(!(input>>tag>>count) || tag!="ARRIVALS" || count>data.size()/100) return {};
        for(size_t i=0;i<count;++i) {
            int source=-1;
            if(!(input>>source) || source<0 || source>=int(world->m_Residents.size()) ||
               world->m_Residents[source].replaced || world->m_Residents[source].home<0) return {};
            world->AppendResident(source);
        }
    }
    std::vector<DistrictGuard> additional;
    if(!world->ArchiveProgress(archive)) return {};
    if(format>=2) {
        archive(world->m_WaterInspected,world->m_WaterServings);
        if(!archive.good() || world->m_WaterServings<0 || world->m_WaterServings>8) return {};
    }
    if(format>=3) {
        int state=0;
        archive(state,world->m_PumpReserve);
        if(!archive.good() || state<0 || state>static_cast<int>(PumpState::Operational) ||
           world->m_PumpReserve<0 || world->m_PumpReserve>8) return {};
        world->m_PumpState=static_cast<PumpState>(state);
    }
    if(format>=4) {
        if(world->m_Guards.empty()) return {};
        int guard=0;
        archive(guard,world->m_Guards.front().timer,world->m_Guards.front().offset);
        if(!archive.good() || guard<0 || guard>static_cast<int>(GuardState::Recovering) ||
           !(world->m_Guards.front().timer>=0.f && world->m_Guards.front().timer<=5.f) ||
           !(world->m_Guards.front().offset>=0.f && world->m_Guards.front().offset<=1.f)) return {};
        world->m_Guards.front().state=static_cast<GuardState>(guard);
        world->m_Guards.front().target=guard==0?NoTarget:PlayerTarget;
    }
    if(format>=5) {
        archive(world->m_Guards.front().target);
        if(!archive.good() || world->m_Guards.front().target<NoTarget ||
           world->m_Guards.front().target>=int(world->m_Residents.size()) ||
           (world->m_Guards.front().state!=GuardState::Idle && world->m_Guards.front().state!=GuardState::Recovering &&
            world->m_Guards.front().target==NoTarget)) return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.machineRecovery);
            if(!archive.good() || !(npc.machineRecovery>=0.f && npc.machineRecovery<=8.f)) return {};
        }
    }
    if(format>=6) {
        archive(world->m_CityWorkshops[world->m_StartCity].heard);
        if(!archive.good()) return {};
    } else if(world->m_PublicKnowledge==0) {
        // Older worlds counted the researcher's starting expertise as a public discovery.
        for(auto& npc:world->m_Residents)
            if(npc.role==2 && npc.personalKnowledge==1) npc.personalKnowledge=0;
    }
    if(format>=7) {
        for(auto& npc:world->m_Residents) {
            archive(npc.carriedCrops);
            if(!archive.good() || npc.carriedCrops<0 || npc.carriedCrops>(npc.role==0?world->ResourceFor(TypeId(WorldContent::FacilityType::CropProduction)).amount:(npc.role==1?1:0))) return {};
        }
    }
    if(format>=8) {
        int stage=0;
        archive(stage);
        if(!archive.good() || stage<0 || stage>static_cast<int>(WorkshopStage::DrillCollected)) return {};
        world->m_CityWorkshops[world->m_StartCity].stage=static_cast<WorkshopStage>(stage);
        for(auto& site:world->m_Facilities)
            if(site.type==TypeId(WorldContent::FacilityType::MineralExtractionSorting)) archive(site.bedrockMined);
        if(!archive.good()) return {};
    }
    if(format>=9) {
        int count=0;
        archive(count);
        if(!archive.good() || count<0 || count>int(world->m_Buildings.size())) return {};
        int last=-1;
        for(int entry=0;entry<count;++entry) {
            int i=-1,x=0,y=0;
            archive(i,x,y);
            if(!archive.good() || i<=last || i>=int(world->m_Buildings.size())) return {};
            last=i;
            auto& parcel=world->m_Buildings[i];
            if(parcel.inspected || x!=parcel.x || y!=parcel.y) return {};
            archive(parcel.studied,parcel.stock.resourceTaken,parcel.stock.resourceReadyAt);
            if(!archive.good() || parcel.stock.resourceTaken<0 || parcel.stock.resourceTaken>world->ResourceFor(parcel.appearance).stock ||
               !(parcel.stock.resourceReadyAt>=0.f)) return {};
            parcel.inspected=true;
            if(format>=10) {
                archive(parcel.inspected,parcel.crateCount,parcel.storedCrops);
                if(!archive.good() || parcel.crateCount<0 || parcel.crateCount>INT_MAX/12 ||
                   parcel.storedCrops<0 || parcel.storedCrops>parcel.crateCount*12 ||
                   (parcel.crateCount && parcel.appearance!=TypeId(WorldContent::FacilityType::FabricationRepairWorkshop))) return {};
            }
        }
        for(int d=0;d<int(world->m_DistrictStores.size());++d) {
            if(d==world->WorkshopDistrict()) continue;
            for(auto& value:world->m_DistrictStores[d]) {
                archive(value);
                if(!archive.good() || value<0) return {};
            }
        }
    }
    if(format>=10) {
        for(auto& village:world->m_Villages) {
            int index=-1;
            archive(index);
            if(!archive.good() || index< -1 || index>=int(world->m_Facilities.size()+world->m_Buildings.size())) return {};
            if(index<0) continue;
            const auto box=world->GetWorkSite(index);
            if(!box.crateCount || world->MonitoringCityForDistrict(box.district)!=village.city) return {};
            world->RegisterCropBox(index,true);
        }
    } else {
        // Before explicit selection, the starter workshop had priority, followed by the lowest facility ID.
        const int home=world->m_LocalWorkshop;
        if(home>=0 && world->m_Facilities[home].crateCount) world->RegisterCropBox(home);
        for(int i=0;i<int(world->m_Facilities.size());++i)
            if(world->m_Facilities[i].crateCount) world->RegisterCropBox(i);
    }
    if(format>=11) {
        for(auto& npc:world->m_Residents) {
            for(auto& item:npc.belongings) { archive(item); if(item<0) return {}; }
            float mealState=0.f;
            archive(npc.meals,npc.personalCrates,npc.pantry,mealState);
            if(!archive.good() || npc.meals<0 || npc.personalCrates<0 || npc.personalCrates>INT_MAX/12 || npc.pantry<0 || npc.pantry>npc.personalCrates*12 || !std::isfinite(mealState) || mealState<0.f) return {};
            if(format>=18) {
                if(mealState>ResidentNpc::MealHunger) return {};
                npc.hunger=mealState;
            } else {
                // Old files stored the next deadline, not hunger or a daily count.
                const float interval=DayLighting::SecondsPerDay/2.f;
                const float firstDinner=6.f*DayLighting::SecondsPerHour;
                const bool scheduled=mealState>=firstDinner && std::fmod(mealState-firstDinner,interval)==0.f;
                const float lastMeal=mealState-(scheduled?interval:90.f);
                const float now=world->m_WorldSeconds;
                if(lastMeal>=0.f && lastMeal<=now && (scheduled || now>=90.f)) {
                    npc.hunger=fminf(ResidentNpc::MealHunger,now-lastMeal);
                    if(DayLighting::WorldDay(lastMeal)==DayLighting::WorldDay(now)) {
                        // A missed earlier meal cannot be recovered from this timestamp.
                        npc.mealsToday=scheduled && (lastMeal==firstDinner || DayLighting::WorldHour(lastMeal)<20.f)?1:2;
                    }
                }
            }
        }
        archive(world->m_Satiety,world->m_Fatigue,world->m_Sleeping);
        if(!archive.good() || !(world->m_Satiety>=0 && world->m_Satiety<=100 && world->m_Fatigue>=0 && world->m_Fatigue<=100) || (world->m_Sleeping && world->m_Interior.model<0)) return {};
        size_t count=0;
        archive(count);
        const size_t sites=world->m_Facilities.size()+world->m_Buildings.size();
        if(!archive.good() || count>sites) return {};
        for(size_t i=0;i<count;++i) {
            int id=-1;
            archive(id);
            if(id<0 || size_t(id)>=sites || world->m_PlayerLockers.count(id)) return {};
            auto& items=world->m_PlayerLockers[id];
            for(int slot=0;slot<ItemArt::Water;++slot) {
                archive(items[slot]);
                if(!archive.good() || items[slot]<0 || items[slot]>kMaxStoredCount) return {};
            }
        }
    }
    if(format>=16) {
        std::string marker;
        if(!(input>>marker) || marker!="REGIONS") return {};
        for(int city=0;city<int(world->m_CityWorkshops.size());++city) {
            auto& shop=world->m_CityWorkshops[city];
            int site=-1,worker=-1,stage=-1;
            archive(site,worker,stage,shop.heard);
            if(!archive.good() || site!=shop.site || stage<0 || stage>int(WorkshopStage::DrillCollected) ||
               (site<0 ? worker!=-1 : worker<0 || worker>=int(world->m_Residents.size()) ||
                world->m_Residents[worker].village!=city)) return {};
            shop.stage=static_cast<WorkshopStage>(stage);
            shop.worker=worker;
        }
        size_t savedCount=0;archive(savedCount);
        if(!archive.good()) return {};
        if(savedCount!=world->m_Guards.size()) {
            if(format>=59 || !expanded || !savedCount || savedCount!=world->m_OriginalGuardCount ||
               savedCount>world->m_Guards.size()) return {};
            additional.assign(world->m_Guards.begin()+savedCount,world->m_Guards.end());
            world->m_Guards.resize(savedCount);
        }
        for(auto& guard:world->m_Guards) {
            int district=-1,state=-1;
            archive(district,state,guard.timer,guard.offset,guard.target);
            if(!archive.good() || district!=guard.district || state<0 || state>int(GuardState::Recovering) ||
               !(guard.timer>=0 && guard.timer<=5) || !(guard.offset>=0 && guard.offset<=1) ||
               guard.target<NoTarget || guard.target>=int(world->m_Residents.size()) ||
               (state!=int(GuardState::Idle) && state!=int(GuardState::Recovering) && guard.target==NoTarget)) return {};
            guard.state=static_cast<GuardState>(state);
        }
    }
    if(expanded) {
        for(auto& machine:world->m_Guards) {
            archive(machine.outbound,machine.facingRight,machine.treadPhase);
            if(!(machine.treadPhase>=0.f && machine.treadPhase<1.f)) return {};
        }
        for(auto& npc:world->m_Residents) {
            archive(npc.facing,npc.gaitPhase,npc.walking,npc.stepDistance);
            if(npc.facing<0 || npc.facing>=8 || !(npc.gaitPhase>=0.f && npc.gaitPhase<1.f) || !(npc.stepDistance>=0.f)) return {};
        }
    }
    if(format>=18) {
        std::string marker;
        if(!(input>>marker) || marker!="MEALS") return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.mealsToday);
            if(!archive.good() || npc.mealsToday<0 || npc.mealsToday>2) return {};
        }
    }
    if(format>=24) {
        std::string marker;
        if(!(input>>marker) || marker!="RESIDENT_REST") return {};
        for(auto& npc:world->m_Residents) {
            int rest=0;
            archive(npc.fatigue,rest);
            if(!archive.good() || !(npc.fatigue>=0 && npc.fatigue<=100) ||
               rest<0 || rest>int(format>=57?ResidentRest::LeavingSofa:ResidentRest::Sleeping) || (rest!=0 && npc.home<0)) return {};
            if(rest==int(ResidentRest::Sleeping) || rest==int(ResidentRest::Sitting)) {
                const auto home=world->ResidentHomeEntrance(npc);
                if(npc.interior.model!=home.model || npc.interior.index!=home.index ||
                   npc.interior.facility!=home.facility || npc.floor!=0) return {};
            }
            npc.rest=static_cast<ResidentRest>(rest);
            // Older sleepers were saved just beyond the threshold. Walk the
            // final indoor leg before starting recovery at the mattress.
            if(format<57 && npc.rest==ResidentRest::Sleeping) npc.rest=ResidentRest::Entering;
        }
    }
    if(format>=25) {
        std::string marker;
        if(!(input>>marker) || marker!="RESIDENT_SUPPLIES") return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.hydration,npc.drinkingWater,npc.homeWater);
            if(!archive.good() || !(npc.hydration>=0 && npc.hydration<=100) ||
               npc.drinkingWater<0 || npc.drinkingWater>kResidentStorageLimit ||
               npc.homeWater<0 || npc.homeWater>kResidentStorageLimit) return {};
            for(auto& stock:npc.homeSupplies) {
                archive(stock);
                if(!archive.good() || stock<0 || stock>kResidentStorageLimit) return {};
            }
        }
    }
    if(format>=26) {
        std::string marker;
        size_t count=0;
        if(!(input>>marker>>count) || marker!="NEIGHBORHOOD_WATER" ||
            count!=world->m_NeighborhoodWater.size()) return {};
        for(auto& outlet:world->m_NeighborhoodWater) {
            auto& stock=outlet.stock;
            archive(stock.resourceTaken,stock.resourceReadyAt);
            if(!archive.good() || stock.resourceTaken<0 ||
                stock.resourceTaken>world->WaterOutletRule(outlet).stock ||
                !(stock.resourceReadyAt>=0.f) ||
                (stock.resourceTaken>0 && stock.resourceReadyAt==0.f)) return {};
        }
    }
    if(format==22 || format==23 || format>=27) {
        std::string marker;
        if(!(input>>marker) || marker!="BACKPACK") return {};
        bool worn=true;
        archive(worn);
        if(!worn && format>=23) {
            auto& ground=world->m_BackpackGround;
            auto& interior=ground.interior;
            auto& facing=world->m_BackpackFacing;
            archive(ground.x,ground.y,ground.elevation,ground.floor,ground.usesBuildingSurface,
                interior.model,interior.x,interior.y,interior.facingX,interior.facingY,interior.index,
                interior.facility,facing);
            if(!archive.good() || !(std::abs(ground.x)<=kWorldExtent && std::abs(ground.y)<=kWorldExtent &&
                ground.elevation>=0.f && ground.elevation<=64.f) || ground.floor<0 || ground.floor>16 ||
                facing<0 || facing>=8 || interior.model< -1 || interior.model>=ModularBuildings::ModelCount) return {};
            if(interior.model>=0) {
                const auto count=interior.facility?world->m_Facilities.size():world->m_Buildings.size();
                if(!ground.usesBuildingSurface || interior.index<0 || size_t(interior.index)>=count) return {};
            } else if(ground.floor!=0 || interior.index!=-1) return {};
            world->m_BackpackState=BackpackState::Grounded;
            world->m_BackpackAction=1.f;
        } else if(!worn && format==22 && world->FindBackpackPlacement()) {
            world->m_BackpackState=BackpackState::Grounded;
            world->m_BackpackAction=1.f;
        }
    }
    if(format>=28) {
        std::string marker;
        if(!(input>>marker) || marker!="LOOT_INVENTORY" || !world->ArchiveInventoryRange(archive,ItemArt::Water,ItemArt::Chip)) return {};
    }
    if(format>=29) {
        std::string marker;
        if(!(input>>marker) || marker!="PLAYER_SURVIVAL") return {};
        archive(world->m_Bleeding,world->m_WoundRestRemaining);
        if(!archive.good() || !(world->m_WoundRestRemaining>=0.f &&
            world->m_WoundRestRemaining<=kWoundRestSeconds) ||
            (world->m_Bleeding && (world->m_WoundRestRemaining==0.f || world->m_Sleeping))) return {};
    }
    if(format>=30) {
        std::string marker;
        if(!(input>>marker) || marker!="RESIDENT_THREATS") return {};
        for(auto& npc:world->m_Residents) {
            archive(npc.threatWait,npc.retreatGuard);
            if(!archive.good() || !(npc.threatWait>=0.f && npc.threatWait<=kGuardWarningSeconds) ||
               npc.retreatGuard<-1 || npc.retreatGuard>=int(world->m_Guards.size())) return {};
        }
    }
    if(format>=31) {
        std::string marker;
        if(!(input>>marker) || marker!="FARMING" || !world->ArchiveFarming(archive)) return {};
    }
    if(format>=32) {
        std::string marker;
        if(!(input>>marker) || marker!="POWER_SYSTEMS" || !world->ArchivePowerSystems(archive)) return {};
    }
    if(format>=33) {
        std::string marker;
        if(!(input>>marker) || marker!="SUCCESSION" || !world->ArchiveSuccession(archive)) return {};
    } else {
        world->m_HasDrill=std::any_of(world->m_CityWorkshops.begin(),world->m_CityWorkshops.end(),[](const auto& shop) {
            return shop.stage==WorkshopStage::DrillCollected;
        });
    }
    if(format>=34) {
        std::string marker;
        if(!(input>>marker) || marker!="HOME_VISITS" || !world->ArchiveHomeVisits(archive)) return {};
    }
    auto& visitor=world->m_HomeVisitor;
    if(format>=35) {
        std::string marker;
        if(!(input>>marker) || marker!="BARTER_OFFER") return {};
        archive(visitor.wantedItem);
        if(!archive.good() || (visitor.resident>=0?!IsBarterItem(visitor.wantedItem):visitor.wantedItem!=-1)) return {};
    } else if(visitor.resident>=0) {
        visitor.wantedItem=ItemArt::Crop;
    }
    if(format>=36) {
        std::string marker;
        if(!(input>>marker) || marker!="ORE_ORDERS" || !world->ArchiveOreOrders(archive)) return {};
    }
    if(format>=37) {
        std::string marker;
        if(!(input>>marker) || marker!="HOME_LAYOUT" || !world->ArchiveHomeLayout(archive)) return {};
    }
    if(format>=38) {
        std::string marker;
        size_t count;
        const auto limit=17*(world->m_Buildings.size()+world->m_Facilities.size());
        if(!(input>>marker>>count) || marker!="ROOM_SUPPLIES" || count>limit) return {};
        for(size_t i=0;i<count;++i) {
            int key;
            unsigned mask;
            if(!(input>>key>>mask) || key<0 || size_t(key)>=limit || !mask || mask>=4096 ||
                !world->m_TakenSupplies.emplace(key,mask).second) return {};
        }
    }
    if(format>=39) {
        std::string marker;
        if(!(input>>marker) || marker!="SOCIAL" || !world->ArchiveSocial(archive)) return {};
    } else {
        // Keep the old liking score without inventing actions that never occurred.
        for(auto& npc:world->m_Residents) {
            npc.relationship=(std::max)(-100,(std::min)(100,npc.relationship));
            npc.social.trust=npc.relationship/2;
            npc.social.agedAt=world->m_WorldSeconds;
        }
    }
    if(format>=40) {
        std::string marker;
        if(!(input>>marker) || marker!="REST") return {};
        archive(world->m_WakeAt,world->m_SleepStart,world->m_SleepStartFatigue,world->m_SleepOnSofa);
        if(!archive.good() || !(world->m_WakeAt>=0.f && world->m_WakeAt<=world->m_WorldSeconds+DayLighting::SecondsPerDay+1.f) ||
            !(world->m_SleepStart>=0.f && world->m_SleepStart<=world->m_WorldSeconds) ||
            !(world->m_SleepStartFatigue>=0.f && world->m_SleepStartFatigue<=100.f)) return {};
    } else {
        world->m_SleepStart=world->m_WorldSeconds;
        world->m_SleepStartFatigue=world->m_Fatigue;
    }
    if(format>=41) {
        std::string marker;
        if(!(input>>marker) || marker!="MACHINES") return {};
        archive(world->m_InjurySite,world->m_Wrapped);
        if(!archive.expect(world->m_Guards.size()) || world->m_InjurySite<0 || world->m_InjurySite>3 ||
           (world->m_Wrapped && world->m_Bleeding)) return {};
        for(auto& g:world->m_Guards) {
            archive(g.health,g.salvaged,g.collapseRemaining,g.impactRemaining);
            if(!archive.good() || !(g.health>=0.f && g.health<=100.f) ||
               !(g.collapseRemaining>=0.f && g.collapseRemaining<=1.25f) ||
               !(g.impactRemaining>=0.f && g.impactRemaining<=.22f)) return {};
            g.disabled=g.health==0.f;
            if(g.disabled?(g.state!=GuardState::Idle || g.target!=NoTarget):
                (g.salvaged || g.collapseRemaining>0.f)) return {};
        }
    }
    if(format>=42) {
        std::string marker;
        if(!(input>>marker) || marker!="JOBS" || !world->ArchiveJobs(archive)) return {};
    }
    if(format>=43) {
        std::string marker;
        if(!(input>>marker) || marker!="HOUSEHOLD" || !world->ArchiveHousehold(archive)) return {};
    }
    if(format<44 && !world->m_Resources[ItemArt::Flashlight]) world->m_FlashlightCharge=0.f;
    if(format>=44) {
        std::string marker;
        if(!(input>>marker) || marker!="GEAR" || !world->ArchiveGear(archive)) return {};
    }
    if(format>=45) {
        std::string marker;
        if(!(input>>marker) || marker!="WELLBEING") return {};
        archive(world->m_Stress,world->m_RecreationReady);
        if(!archive.good()) return {};
    }
    if(format>=46) {
        std::string marker;
        if(!(input>>marker) || marker!="CLOTHING") return {};
        archive(world->m_Boots,world->m_HandTool);
        if(!archive.good()) return {};
    } else if(world->m_Outfit==ItemArt::Boots) {
        world->m_Boots=true;world->m_Outfit=-1;
    }
    if(format>=47) {
        std::string marker;
        if(!(input>>marker) || marker!="RESIDENT_HEALTH") return {};
        for(auto& n:world->m_Residents) {
            archive(n.dryTime,n.hungryTime,n.woundAge,n.diedAt,n.deathCause,n.interred,n.lostFriend,n.mournUntil);
            if(!archive.good() || !std::isfinite(n.dryTime+n.hungryTime+n.woundAge+n.diedAt) ||
               (n.interred && n.health>0) || n.lostFriend< -1 || n.lostFriend>=int(world->m_Residents.size()) ||
               !std::isfinite(n.mournUntil) || n.mournUntil<0 ||
               n.dryTime<0 || n.hungryTime<0 || n.woundAge<0 || n.deathCause<0 || n.deathCause>Infection ||
               (n.diedAt==-1.f ? n.deathCause!=UnknownDeath :
                n.diedAt<0 || n.diedAt>world->m_WorldSeconds || n.health>0 || (n.deathCause==UnknownDeath && !n.wasPlayer))) return {};
        }
    }
    if(format>=48) {
        std::string marker;
        if(!(input>>marker) || marker!="EXPOSURE") return {};
        archive(world->m_Wetness,world->m_Chill);
    }
    if(format>=49) {
        std::string marker;
        if(!(input>>marker) || marker!="PROPERTY") return {};
        for(auto& n:world->m_Residents) {
            archive(n.missingItem,n.thefts,n.theftWitnessed,n.noticedLoss);
            const int item=n.missingItem;
            if(!archive.good() || n.thefts<0 || n.thefts>100 || (item==-1 && (n.theftWitnessed || n.noticedLoss)) ||
               (item!=-1 && item!=ItemArt::Water && item!=ItemArt::Crop && item!=ItemArt::Wood &&
                item!=ItemArt::MedicalSupplies && item!=ItemArt::MachinePart && item!=ItemArt::Scrap)) return {};
        }
    }
    if(format>=50) {
        std::string marker;
        if(!(input>>marker) || marker!="INTERRUPTED") return {};
        archive(world->m_InterruptedRecipe,world->m_InterruptedSeconds);
        if(world->m_InterruptedRecipe< -1 || world->m_InterruptedRecipe>=HouseholdRecipeCount() ||
           !(world->m_InterruptedSeconds>=0.f && world->m_InterruptedSeconds<=5.f) ||
           (world->m_InterruptedRecipe<0)!=(world->m_InterruptedSeconds==0.f) ||
           (world->m_InterruptedRecipe>=0 && world->m_Recipe>=0)) return {};
    }
    if(format>=51) {
        std::string marker;
        if(!(input>>marker) || marker!="LOANS") return {};
        for(auto& n:world->m_Residents) {
            archive(n.cropDue,n.debtOverdue);
            if(!archive.good() || (n.cropDue!=-1.f && !(n.cropDue>=0.f &&
                n.cropDue<=world->m_WorldSeconds+2.f*DayLighting::SecondsPerDay)) ||
               (n.debtOverdue && (n.cropDue<0.f || n.cropDue>world->m_WorldSeconds || !n.social.cropDebt))) return {};
        }
    }
    if(format>=52) {
        std::string marker;
        if(!(input>>marker) || marker!="CITY_HISTORY") return {};
        for(auto& local:world->m_Monitor.history) {
            int count=0;
            archive(count);
            if(!archive.good() || count<0 || count>Monitor::HistoryLimit) return {};
            local.resize(count);
            for(auto& entry:local) {
                archive(entry.time,entry.message);
                if(!archive.good() || !(entry.time>=0.f && entry.time<=world->m_WorldSeconds) ||
                   entry.message.empty() || entry.message.size()>2048 ||
                   !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,entry.message.data(),int(entry.message.size()),nullptr,0))
                    return {};
            }
        }
    }
    if(format>=53) {
        std::string marker;
        if(!(input>>marker) || marker!="LIFE_LOG") return {};
        for(auto& n:world->m_Residents) archive(n.addressKnown);
        int samples=0,previous=-1;
        archive(samples);
        if(!archive.good() || samples<0 || samples>24) return {};
        world->m_VitalLog.resize(samples);
        for(auto& sample:world->m_VitalLog) {
            archive(sample.hour);
            if(!archive.good() || sample.hour<=previous || sample.hour>world->HourStamp()) return {};
            previous=sample.hour;
            for(auto& v:sample.values) {
                archive(v);
                if(!archive.good() || v<0 || v>100) return {};
            }
        }
    } else {
        for(auto& n:world->m_Residents) n.addressKnown=n.social.lastTalk>=0.f;
    }
    if(format>=54) {
        std::string marker;
        if(!(input>>marker) || marker!="DETAILS" || !world->ArchiveDetails(archive)) return {};
    } else world->m_LastAging=world->m_WorldSeconds;
    if(format>=55) {
        std::string marker;
        if(!(input>>marker) || marker!="LOTS" || !world->ArchiveLots(archive)) return {};
    } else {
        // Capture legacy quantities before a new pickup can join the stack.
        const auto migrate=[](Condition& age,const PlayerInventory& items) {
            for(int i=0;i<ItemArt::Count;++i) if(items[i]) age.Sync(i,items[i]);
        };
        migrate(world->m_Age,world->m_Resources);
        for(auto& l:world->m_PlayerLockers) migrate(world->m_StoredAge[l.first],l.second);
        for(auto& r:world->m_Remains) {
            migrate(r.age,r.items);
            for(auto& l:r.lockers) migrate(r.storedAge[l.first],l.second);
        }
        const int base=int(world->m_Facilities.size());
        for(int i=0;i<base+int(world->m_Buildings.size());++i) {
            const int n=i<base?world->m_Facilities[i].storedCrops:world->m_Buildings[i-base].storedCrops;
            if(n) world->m_CrateAge[i].Sync(ItemArt::Crop,n);
        }
    }
    if(format>=56) {
        std::string marker;
        if(!(input>>marker) || marker!="CONTAINERS" || !world->ArchiveContainers(archive)) return {};
    }
    if(format>=58) {
        std::string marker;
        if(!(input>>marker) || marker!="TRANSIT" || !world->ArchiveTransit(archive)) return {};
        // Early v58 saves predate lane-aware parking. Occupied cars keep their
        // interpolated position and revalidate the route at the next cell.
        for(int i=0;i<int(world->m_Cars.size());++i) world->AlignParkedCar(i);
        // Older trips can occupy the strip now reserved for pedestrians.
        // Repair only affected routes, after all other cars have been read.
        for(int i=0;i<int(world->m_Cars.size());++i) {
            auto& c=world->m_Cars[i];
            if(c.passenger==EmptyCar) continue;
            if(world->MotorRoad(c.tile) && std::all_of(c.route.begin(),c.route.end(),
                [&](WalkTile p){return world->MotorRoad(p);})) {
                // A save from before protected crossings may already be part
                // way into a forbidden shift. Resume in the original lane
                // and let the normal step validator replan before moving.
                if(c.progress<=0 || c.route.empty() || world->TrafficStep(c.tile,c.route.back())) continue;
                c.progress=0;
                c.direction=world->LaneHeading(c.tile);
            } else {
                WalkTile start,stop;
                if(!world->ParkingNear(c.tile,i,start)) return {};
                c.tile=start;c.progress=0;c.direction=world->LaneHeading(start);
                if(!c.stopping && world->ParkingNear(c.destination,i,stop))
                    c.route=world->DriveRoute(i,stop,int(c.rangeMetres/4.f));
                else c.route.clear();
                if(c.route.empty()) {world->ReleaseCar(i,false);continue;}
            }
            if(c.passenger==PlayerPassenger) {
                world->m_PlayerX=c.X();world->m_PlayerY=c.Y();
            } else if(c.passenger>=0) {
                auto& n=world->m_Residents[c.passenger];
                n.worldX=n.goalX=c.X();n.worldY=n.goalY=c.Y();
            }
        }
    }
    if(!world->ValidPersonalState()) return {};
    if(world->IsIncapacitated()) world->m_Sleeping=false;
    if(!world->m_Sleeping) world->m_WakeAt=0.f;
    if(!archive.good()) return {};
    int previousGuard=-1,previousGear=-1;
    while(!(input>>std::ws).eof()) {
        std::string tag;
        int index=-1;
        if(format<58 || !(input>>tag>>index)) return {};
        if(tag=="GEAR" && format>=59) {
            if(index<=previousGear || index>=int(world->m_Residents.size())) return {};
            previousGear=index;
            auto& n=world->m_Residents[index];
            auto& w=n.weapons;
            archive(w.hasGun,w.ammo,w.reserve,w.reloading,w.reloadRemaining);
            if(!archive.good() || !n.IsAutonomous() || w.ammo<0 || w.ammo>PlayerWeapons::MagazineSize ||
               w.reserve<0 || w.reserve>2*PlayerWeapons::MagazineSize || (!w.hasGun && (w.ammo || w.reloading)) ||
               !(w.reloadRemaining>=0 && w.reloadRemaining<=PlayerWeapons::ReloadSeconds) ||
               (w.reloading && (!w.reserve || w.ammo==PlayerWeapons::MagazineSize))) return {};
            continue;
        }
        if(index<=previousGuard ||
           index>=int(world->m_Guards.size())) return {};
        previousGuard=index;
        auto& g=world->m_Guards[index];
        if(format>=59 && tag=="RESPAWN") {
            if(!g.disabled || !(input>>g.respawnAt) || !(g.respawnAt>=0.f &&
               g.respawnAt<=world->m_WorldSeconds+DayLighting::SecondsPerDay)) return {};
            continue;
        }
        if(tag!="AREA") return {};
        size_t count=0;
        archive(g.markX,g.markY,g.flash,count);
        const auto p=g.Position();
        if(!archive.good() || g.disabled || count>world->m_Residents.size()+1 ||
           !(hypotf(g.markX-p[0],g.markY-p[1])<=g.Reach()+.001f) ||
           !(g.flash>=0 && g.flash<=DistrictGuard::FlashSeconds) ||
           (g.flash>0?g.state!=GuardState::Recovering:g.state!=GuardState::Windup)) return {};
        g.locked=true;
        for(size_t n=0;n<count;++n) {
            int id=NoTarget;archive(id);
            if(!archive.good() || id<NoTarget || id>=int(world->m_Residents.size())) return {};
            g.struck.push_back(id);
        }
    }
    for(int source:world->m_ArrivalSources)
        if(world->m_Residents[source].health>0 || world->m_Residents[source].diedAt<0) return {};
    world->m_Guards.insert(world->m_Guards.end(),additional.begin(),additional.end());
    if(!expanded) {
        world->ExpandDistrictPopulation();
        world->InitializeResidentFood(world->m_OriginalResidents);
    }
    if(format<34) world->AssignStarterHome();
    if(!expanded) world->ClearHomePatrols();
    if(!expanded || format<34) {world->PlaceWaterStation();world->PlaceOutletFixtures();}
    world->m_CameraX=world->m_PlayerX;
    world->m_CameraY=world->m_PlayerY;
    world->m_PlayerYaw=PlayerMotion::FacingAngle(world->m_PlayerFacing);
    world->RebuildSceneGraph();
    for(size_t i=0;i<world->m_Loot.size();++i) {
        auto* actor=world->m_SceneGraph.FindActor(world->m_LootActors[i]);
        if(!actor) return {};
        actor->SetEnabled(!world->m_Loot[i].collected);
    }
    if(world->m_WorldEnded) world->SetDialogue("[생존 종료] 살아 있는 주민이 없습니다. F9 불러오기 · N 새 게임");
    else world->DismissDialogue();
    return world;
}

void PrototypeWorld::ReportLoadFailure()
{
    SetDialogue("[이어하기] 저장 파일이 없거나 읽을 수 없습니다. 현재 월드에서 계속합니다.");
}
