#include "ai_group.h"
#include "sea_atlas.hpp"
#include "ai_sea_goods.h"
#include "../../sea_cameras/src/dart_view_borrower.h"
#include "../../sea_cameras/src/camera_borrower.h"
#include "../../battle_interface/src/spyglass/spyglass_borrower.h"
#include "shared/messages.h"
#include <algorithm>

std::vector<AIGroup *> AIGroup::AIGroups;
float AIGroup::fDistanceBetweenGroupShips = 250.0f;

AIGroup::AIGroup(const char *pGroupName)
{
    Assert(pGroupName);

    bFirstExecute = true;
    pACommander = nullptr;
    
    sGroupName = pGroupName;

    dtCheckTask.Setup(FRAND(4.0f), 2.0f, 4.0f);
}

AIGroup::~AIGroup()
{
    uint32_t i;
    for (i = 0; i < aGroupShips.size(); i++)
        STORM_DELETE(aGroupShips[i]);
    aGroupShips.clear();
}

bool AIGroup::ReleaseResidents(const std::vector<std::string> &names)
{
    std::vector<AIGroup *> groups;
    std::vector<AIShip *> ships;
    auto *goods = static_cast<AISeaGoods *>(core.GetEntityPointer(core.GetEntityId("AISeaGoods")));
    for (const auto &name : names) {
        auto *group = FindGroup(name.c_str());
        if (!group || group->isMainGroup()) return false;
        groups.push_back(group);
        ships.insert(ships.end(), group->aGroupShips.begin(), group->aGroupShips.end());
    }
    for (auto *ship : ships) {
        auto *character = ship->GetACharacter();
        if (!character || !character->GetAttribute("trafficFleetID") ||
            character->GetAttribute("qID") || character->GetAttributeAsDword("isquest")) return false;
        if (goods && goods->BorrowsCharacter(static_cast<int32_t>(character->GetAttributeAsDword("index")))) return false;
        if (storm_dart_view::ReferencesCharacter(static_cast<int>(character->GetAttributeAsDword("index")))) return false;
        if (storm_sea_cameras::ReferencesCharacter(static_cast<int>(character->GetAttributeAsDword("index")))) return false;
        if (ship->GetCannonController()->HasPendingFire()) return false;
        if (storm_spyglass_view::ReferencesCharacter(static_cast<int>(character->GetAttributeAsDword("index")))) return false;
        // A target in either task slot is still a borrower even when hidden
        // by a secondary task. Script admission additionally holds battle bundles.
        for (auto *other : AIShip::AIShips) {
            if (std::find(ships.begin(), ships.end(), other) != ships.end()) continue;
            if (other->GetTaskController()->References(character) ||
                (other->GetCameraController() && other->GetCameraController()->References(character))) return false;
        }
    }
    for (const auto &name : names) {
        auto *allowed = core.Event("SeaTraffic_CanRelease", "s", name.c_str());
        if (!allowed || !allowed->GetInt()) return false;
    }
    // No script callbacks occur between the last borrower check and snapshots.
    for (const auto &name : names) {
        auto *snapshot = core.Event("SeaTraffic_ReleaseSnapshot", "s", name.c_str());
        if (!snapshot || !snapshot->GetInt()) return false;
    }
    for (auto *ship : ships) {
        if (goods) goods->ForgetShip(static_cast<SHIP_BASE *>(core.GetEntityPointer(ship->GetShipEID())));
        ship->Unload();
        core.Send_Message(ship->GetShipEID(), "l", MSG_SHIP_SAFE_DELETE);
        for (auto *other : AIShip::AIShips) if (other != ship) other->ReleasePoint(ship);
        Helper.RemoveCharacter(ship->GetACharacter());
        std::erase(AIShip::AIShips, ship);
    }
    for (auto *group : groups) {
        std::erase(AIGroups, group);
        delete group;
    }
    Helper.CalculateRelations();
    return true;
}

bool AIGroup::RefreshPlayerShip(ATTRIBUTES *character, ATTRIBUTES *ship, int oldCharge)
{
    if (!character || !ship) return false;
    auto *group = FindGroup(character);
    auto *actor = AIShip::FindShip(character);
    if (!group || group != FindMainGroup() || !actor || actor->GetCannonController()->HasPendingFire()) return false;
    if (const char *name = ship->GetAttribute("Name"); name && name[0]) return actor->RefreshHull(ship, oldCharge);
    if (actor->isMainCharacter()) return false;
    // A sold companion's character remains alive, but cannot remain a sea target.
    for (auto *other : AIShip::AIShips)
    {
        if (other == actor) continue;
        other->ReleasePoint(actor);
        other->GetTaskController()->ForgetCharacter(character);
        if (auto *camera = other->GetCameraController()) camera->ForgetCharacter(character);
    }
    if (auto *goods = static_cast<AISeaGoods *>(core.GetEntityPointer(core.GetEntityId("AISeaGoods"))))
        goods->ForgetShip(actor->GetShipBasePointer());
    actor->GetCannonController()->Unload(oldCharge);
    core.Send_Message(actor->GetShipEID(), "l", MSG_SHIP_SAFE_DELETE);
    group->ExtractShip(character);
    std::erase(AIShip::AIShips, actor);
    Helper.RemoveCharacter(character);
    delete actor;
    Helper.CalculateRelations();
    return true;
}

void AIGroup::PruneHulllessShips()
{
    std::vector<AIShip *> stale;
    for (auto *ship : AIShip::AIShips)
        if (ship && !ship->GetShipPointer() && !ship->isMainCharacter()) stale.push_back(ship);
    if (stale.empty()) return;
    for (auto *actor : stale)
    {
        auto *character = actor->GetACharacter();
        core.Trace("SeaAI: dropping actor without ship entity (character %u)", character ? character->GetAttributeAsDword("index", 0) : 0u);
        for (auto *group : AIGroups) std::erase(group->aGroupShips, actor);
        std::erase(AIShip::AIShips, actor);
        // A swap may leave a live actor for the same character: keep its state.
        const bool shared = character && std::any_of(AIShip::AIShips.begin(), AIShip::AIShips.end(),
            [&](AIShip *other) { return *other == character; });
        for (auto *other : AIShip::AIShips)
        {
            other->ReleasePoint(actor);
            if (character && !shared)
            {
                other->GetTaskController()->ForgetCharacter(character);
                if (auto *camera = other->GetCameraController()) camera->ForgetCharacter(character);
            }
        }
        if (character && !shared) Helper.RemoveCharacter(character);
        delete actor;
    }
    Helper.CalculateRelations();
}

void AIGroup::AddShip(entid_t eidShip, ATTRIBUTES *pACharacter, ATTRIBUTES *pAShip)
{
    AIShip *pShip = nullptr;
    if (const auto *pAMode = pACharacter->FindAClass(pACharacter, "Ship.Mode"))
    {
        if (std::string("war") == to_string(pAMode->GetThisAttr()))
        {
            pShip = new AIShipWar();
        }
        else if (std::string("trade") == to_string(pAMode->GetThisAttr()))
        {
            pShip = new AIShipTrade();
        }
        else if (std::string("boat") == to_string(pAMode->GetThisAttr()))
        {
            pShip = new AIShipBoat();
        }
    }
    if (!pShip)
    {
        pShip = new AIShipWar();
    }

    CVECTOR vShipPos{};

    if (const char *event = GetCommanderACharacter()->GetAttribute("GroupShipPos_event"))
    {
        const auto result = core.Event(event, "lfffa", static_cast<uint32_t>(aGroupShips.size()), vInitGroupPos.x,
                                       vInitGroupPos.y, vInitGroupPos.z, pACharacter);
        result->Get(vShipPos.x, 0);
        result->Get(vShipPos.y, 1);
        result->Get(vShipPos.z, 2);
    }
    else
    {
        vShipPos = CVECTOR(vInitGroupPos.x, vInitGroupPos.y, vInitGroupPos.z) -
                   (aGroupShips.size() * fDistanceBetweenGroupShips) *
                       CVECTOR(sinf(vInitGroupPos.y), 0.0f, cosf(vInitGroupPos.y));
    }

    pShip->CreateShip(eidShip, pACharacter, pAShip, &vShipPos);
    pShip->SetGroupName(GetName());

    AIShip::AIShips.push_back(pShip); // add to global array
    aGroupShips.push_back(pShip);     // add to local group array
    
    Helper.AddCharacter(pACharacter, GetCommanderACharacter());
}

bool AIGroup::isMainGroup()
{
    for (auto &aGroupShip : aGroupShips)
        if (aGroupShip->isMainCharacter())
            return true;

    return false;
}

AIShip *AIGroup::GetMainShip()
{
    auto *pShip = AIShip::FindShip(GetCommanderACharacter());
    // return AIShip::FindShip(GetCommanderACharacter());
    /*if (aGroupShips.size() == 0) return null;
    if (isMainGroup())
      for (uint32_t i=0;i<aGroupShips.size();i++) if (aGroupShips[i]->isMainCharacter()) return aGroupShips[i];
  */
    return (pShip) ? pShip : aGroupShips[0];
}

void AIGroup::Execute(float fDeltaTime)
{
    // if (isDead()) return;

    if (bFirstExecute)
    {
        if (!sLocationNearOtherGroup.empty())
        {
            const auto fNewAng = FRAND(PIm2);
            auto *const pG = FindGroup(sLocationNearOtherGroup.c_str());
            if (pG)
            {
                auto vNewGroupPos =
                    pG->vInitGroupPos + ((100.0f + FRAND(200.0f)) * CVECTOR(sinf(fNewAng), 0.0f, cosf(fNewAng)));

                for (auto &aGroupShip : aGroupShips)
                {
                    aGroupShip->SetPos(vNewGroupPos);
                    aGroupShip->CheckStartPosition();
                }
            }
        }

        if (isMainGroup())
        {
            for (auto &aGroupShip : aGroupShips)
                if (!aGroupShip->isMainCharacter())
                    aGroupShip->GetTaskController()->SetNewTask(PRIMARY_TASK, AITASK_DEFEND,
                                                                GetCommanderACharacter());
        }

        bFirstExecute = false;
    }
    /*if (!isMainGroup())
    {
      if (sCommand == "runaway")
        for (uint32_t i=0; i<aGroupShips.size(); i++) if (!aGroupShips[i]->isMainCharacter())
          aGroupShips[i]->GetTaskController()->SetNewTask(PRIMARY_TASK, AITASK_RUNAWAY, null);

      if (sCommand == "move")
        for (uint32_t i=0; i<aGroupShips.size(); i++) if (!aGroupShips[i]->isMainCharacter())
        {
          CVECTOR vDir = CVECTOR(vInitGroupPos.x, 0.0f, vInitGroupPos.z) + 20000.0f *
    CVECTOR(sinf(vInitGroupPos.y),0.0f,cosf(vInitGroupPos.y));
          aGroupShips[i]->GetTaskController()->SetNewTask(PRIMARY_TASK, AITASK_MOVE, vDir);
        }

      sCommand = "";
    }*/

    if (!isDead() && dtCheckTask.Update(fDeltaTime))
        core.Event(GROUP_CHECKTASKEVENT, "s", (char *)GetName().c_str());

    // A boarding hull swap or capture can delete a ship entity while its actor
    // is still listed here for a frame; never steer or run a ship with no hull.
    if (!isMainGroup())
    {
        auto fMinimalSpeed = 1e+10f;
        for (auto &aGroupShip : aGroupShips)
        {
            auto *hull = aGroupShip->GetShipBasePointer();
            if (!hull) continue;
            const auto fCurSpeed = hull->GetCurrentSpeed();
            if (fCurSpeed < fMinimalSpeed)
                fMinimalSpeed = fCurSpeed;
        }

        const auto bSetFixedSpeed = sCommand == "move";

        for (auto &aGroupShip : aGroupShips)
            if (auto *hull = aGroupShip->GetShipBasePointer())
                hull->SetFixedSpeed(bSetFixedSpeed, fMinimalSpeed);
    }

    for (auto &aGroupShip : aGroupShips)
        if (aGroupShip->GetShipPointer())
            aGroupShip->Execute(fDeltaTime);
}

void AIGroup::Realize(float fDeltaTime)
{
    for (auto *ship : aGroupShips)
        if (ship->GetShipPointer())
            ship->Realize(fDeltaTime);
}

bool AIGroup::isDead()
{
    for (auto &aGroupShip : aGroupShips)
        if (!aGroupShip->isDead())
            return false;
    return true;
}

float AIGroup::GetPower()
{
    auto fPower = 0.0f;
    for (auto &aGroupShip : aGroupShips)
        fPower += aGroupShip->GetPower();
    return fPower;
}

AIGroup *AIGroup::CreateNewGroup(const char *pGroupName)
{
    Assert(pGroupName);
    auto *pAIGroup = new AIGroup(pGroupName);
    AIGroups.push_back(pAIGroup);

    return pAIGroup;
}

AIGroup *AIGroup::FindGroup(ATTRIBUTES *pACharacter)
{
    if (!pACharacter)
        return nullptr;
    for (auto pGroup : AIGroups)
    {
        for (uint32_t j = 0; j < pGroup->aGroupShips.size(); j++)
            if (*pGroup->aGroupShips[j] == pACharacter)
                return pGroup;
    }
    return nullptr;
}

AIGroup *AIGroup::FindGroup(const char *pGroupName)
{
    for (auto &AIGroup : AIGroups)
        if (AIGroup->GetName() == pGroupName)
            return AIGroup;
    return nullptr;
}

AIGroup *AIGroup::FindMainGroup()
{
    for (auto &AIGroup : AIGroups)
        if (AIGroup->isMainGroup())
            return AIGroup;
    return nullptr;
}

void AIGroup::SailMainGroup(CVECTOR vPos, float fAngle, ATTRIBUTES *pACharacter)
{
    AIGroup *pMG = FindMainGroup();
    Assert(pMG);
    AIGroup *pG1 = FindGroup(pACharacter);

    const auto eidSea = core.GetEntityId("sea");

    for (auto pAIShip : pMG->aGroupShips)
    {
        if (pAIShip->isDead())
            continue;

        uint32_t dwTaskType = AITASK_NONE;
        AITask *pTask = pAIShip->GetTaskController()->GetCurrentTask();
        if (pTask)
            dwTaskType = pTask->dwTaskType;

        if (dwTaskType == AITASK_RUNAWAY)
            continue;
        if (dwTaskType == AITASK_DRIFT)
            continue;
        if (dwTaskType == AITASK_MOVE)
            continue;

        pAIShip->SetPos(vPos);
        if (fAngle > -10000.0f)
            pAIShip->SetAngleY(fAngle);
        pAIShip->CheckStartPosition();

        // clear foam
        // TODO: fix this. i and c are not correct
        core.Send_Message(eidSea, "lic", MSG_SHIP_CREATE, pAIShip->GetShipEID(),
                          pAIShip->GetShipBasePointer()->State.vPos);
    }
}

AIGroup *AIGroup::FindOrCreateGroup(const char *pGroupName)
{
    AIGroup *pAIGroup = FindGroup(pGroupName);
    return (pAIGroup) ? pAIGroup : CreateNewGroup(pGroupName);
}

void AIGroup::GroupSetMove(const char *pGroupName, CVECTOR &vMovePoint)
{
    AIGroup *pAIGroup = FindOrCreateGroup(pGroupName);
    pAIGroup->sCommand = "move";
    pAIGroup->vMovePoint = vMovePoint;
}

void AIGroup::GroupSetRunAway(const char *pGroupName)
{
    FindOrCreateGroup(pGroupName)->sCommand = "runaway";
}

void AIGroup::GroupSetAttack(AIShip *pS1, AIShip *pS2)
{
    AIGroup *pG1 = FindGroup(pS1->GetGroupName().c_str());
    Assert(pG1);
    AIGroup *pG2 = FindGroup(pS2->GetGroupName().c_str());
    Assert(pG2);

    pG2->sCommand = "attack";
    pG2->sCommandGroup = pG1->GetName();
}

float AIGroup::GetAttackHP(const char *pGroupName, float fDistance)
{
    AIGroup *pG = FindGroup(pGroupName);
    Assert(pG);
    return pG->GetMainShip()->GetAttackHP(fDistance);
}

void AIGroup::GroupSetAttack(const char *pGroupName, const char *pGroupAttackingName)
{
    AIGroup *pG = FindOrCreateGroup(pGroupName);
    pG->sCommand = "attack";
    pG->sCommandGroup = pGroupAttackingName;
}

void AIGroup::SetXYZ_AY(const char *pGroupName, CVECTOR vPos, float _fAY)
{
    AIGroup *pAIGroup = FindOrCreateGroup(pGroupName);

    pAIGroup->vInitGroupPos.x = vPos.x;
    pAIGroup->vInitGroupPos.y = _fAY;
    pAIGroup->vInitGroupPos.z = vPos.z;
}

bool AIGroup::Relocate(const char *groupName, float x, float z, float heading)
{
    auto *group = FindGroup(groupName);
    if (!group || group->aGroupShips.empty() || !std::isfinite(x) || !std::isfinite(z) ||
        !std::isfinite(heading)) return false;
    auto *leader = group->GetMainShip();
    if (!leader) return false;
    const auto origin = leader->GetPos();
    const double turn = std::remainder(double(heading) - leader->GetAng().y, double(PIm2));
    const double c = std::cos(turn), s = std::sin(turn);
    const storm_sea_atlas::Frame pose{{{c, s, -s, c,
        x - c * origin.x - s * origin.z, z + s * origin.x - c * origin.z}}};
    if (!pose.Rigid()) return false;

    if (group->isMainGroup())
    {
        struct CompanionSnapshot
        {
            AIShip *ship;
            CVECTOR prevPos;
            float prevAy;
        };
        std::vector<CompanionSnapshot> escorts;
        escorts.reserve(group->aGroupShips.size());
        int parkIdx = 0;
        for (auto *ship : group->aGroupShips)
        {
            if (!ship || ship == leader || ship->isDead())
                continue;
            escorts.push_back({ship, ship->GetPos(), ship->GetAng().y});
            ++parkIdx;
            ship->SetPos(CVECTOR(x + 60000.0f + static_cast<float>(parkIdx) * 500.0f, 0.0f, z + 60000.0f));
        }

        // Place the flagship first and guarantee navigable water clearance.
        leader->SetPos(CVECTOR(x, 0.0f, z));
        leader->SetAngleY(heading);
        if (!leader->isCanPlace(leader->GetPos()))
            leader->CheckStartPosition();
        const CVECTOR leaderPos = leader->GetPos();

        group->vMovePoint = pose.Point(group->vMovePoint);
        group->vInitGroupPos = CVECTOR(leaderPos.x, heading, leaderPos.z);

        auto syncActorState = [&](AIShip *ship, const storm_sea_atlas::Frame &shipPose, bool refreshEscortTask) {
            if (auto *base = ship->GetShipBasePointer())
                base->ResetForRelocate(ship->GetPos(), ship->GetAng().y);
            ship->GetMoveController()->Relocate(shipPose);
            ship->GetTaskController()->Relocate(shipPose);
            if (refreshEscortTask)
            {
                auto *ch = ship->GetACharacter();
                if (!ch || !ch->GetAttribute("ShipTaskLock"))
                {
                    ship->GetTaskController()->SetNewTask(PRIMARY_TASK, AITASK_DEFEND,
                                                          group->GetCommanderACharacter());
                }
            }
            ship->GetTouchController()->ResetAfterRelocate();
            core.Send_Message(ship->GetShipEID(), "l", MSG_SHIP_RESET_TRACK);
            if (auto *character = ship->GetACharacter())
            {
                auto *position = character->CreateSubAClass(character, "Ship.Pos");
                const auto point = ship->GetPos();
                position->SetAttributeUseFloat("x", point.x);
                position->SetAttributeUseFloat("y", point.y);
                position->SetAttributeUseFloat("z", point.z);
                character->CreateSubAClass(character, "Ship.Ang")->SetAttributeUseFloat("y", ship->GetAng().y);
            }
        };

        syncActorState(leader, pose, false);

        // Regroup all live allied companions into a tight, depth-tested escort
        // echelon astern/abeam of the flagship on WorldMap->Sea transitions.
        const float sinH = std::sin(heading);
        const float cosH = std::cos(heading);
        int escortSlot = 0;
        for (const auto &entry : escorts)
        {
            auto *ship = entry.ship;
            ++escortSlot;
            const int rank = (escortSlot + 1) / 2;
            const float side = (escortSlot % 2 == 1) ? 1.0f : -1.0f;
            const float boxLen = std::max(60.0f, ship->GetBoxsize().z + leader->GetBoxsize().z);
            const float aft = std::max(185.0f, boxLen * 1.45f) + static_cast<float>(rank - 1) * 175.0f;
            const float across = side * (140.0f + static_cast<float>(rank - 1) * 80.0f);

            CVECTOR desired(
                leaderPos.x + across * cosH - aft * sinH,
                0.0f,
                leaderPos.z - across * sinH - aft * cosH);

            const CVECTOR prevPos = entry.prevPos;
            const double compTurn = std::remainder(double(heading) - entry.prevAy, double(PIm2));
            const double cc = std::cos(compTurn), cs = std::sin(compTurn);

            ship->SetPos(desired);
            ship->SetAngleY(heading);
            if (!ship->isCanPlace(desired))
            {
                bool placed = false;
                for (int ring = 0; ring < 8 && !placed; ++ring)
                {
                    const float radius = 200.0f + static_cast<float>(ring) * 110.0f;
                    for (int step = 0; step < 16; ++step)
                    {
                        const float offset = (static_cast<float>((step + 1) / 2) * (PI / 8.0f)) * ((step % 2 == 0) ? 1.0f : -1.0f);
                        const float ang = heading + PI + offset;
                        const CVECTOR candidate(
                            leaderPos.x + radius * std::sin(ang),
                            0.0f,
                            leaderPos.z + radius * std::cos(ang));
                        if (ship->isCanPlace(candidate))
                        {
                            ship->SetPos(candidate);
                            placed = true;
                            break;
                        }
                    }
                }
                if (!placed)
                    ship->CheckStartPosition();
            }

            const CVECTOR finalPos = ship->GetPos();
            const storm_sea_atlas::Frame compPose{{{cc, cs, -cs, cc,
                finalPos.x - cc * prevPos.x - cs * prevPos.z,
                finalPos.z + cs * prevPos.x - cc * prevPos.z}}};
            syncActorState(ship, compPose.Rigid() ? compPose : pose, true);
        }
        return true;
    }

    for (auto *ship : group->aGroupShips)
    {
        const auto position = pose.Point(ship->GetPos());
        if (!std::isfinite(position.x) || !std::isfinite(position.z)) return false;
    }
    group->vMovePoint = pose.Point(group->vMovePoint);
    group->vInitGroupPos = CVECTOR(x, heading, z);
    for (auto *ship : group->aGroupShips)
    {
        ship->SetPos(pose.Point(ship->GetPos()));
        ship->SetAngleY(pose.Heading(ship->GetAng().y));
        if (auto *base = ship->GetShipBasePointer())
            base->ResetForRelocate(ship->GetPos(), ship->GetAng().y);
        ship->GetMoveController()->Relocate(pose);
        ship->GetTaskController()->Relocate(pose);
        ship->GetTouchController()->ResetAfterRelocate();
        core.Send_Message(ship->GetShipEID(), "l", MSG_SHIP_RESET_TRACK);
        auto *character = ship->GetACharacter();
        auto *position = character->CreateSubAClass(character, "Ship.Pos");
        const auto point = ship->GetPos();
        position->SetAttributeUseFloat("x", point.x);
        position->SetAttributeUseFloat("y", point.y);
        position->SetAttributeUseFloat("z", point.z);
        character->CreateSubAClass(character, "Ship.Ang")->SetAttributeUseFloat("y", ship->GetAng().y);
    }
    return true;
}

AIShip *AIGroup::ExtractShip(ATTRIBUTES *pACharacter)
{
    for (uint32_t i = 0; i < aGroupShips.size(); i++)
    {
        if (*aGroupShips[i] == pACharacter)
        {
            AIShip *pAIShip = aGroupShips[i];
            aGroupShips.erase(aGroupShips.begin() + i);
            return pAIShip;
        }
    }
    return nullptr;
}

ATTRIBUTES *AIGroup::GetCommanderACharacter() const
{
    Assert(pACommander);
    return pACommander;
}

void AIGroup::InsertShip(AIShip *pAIShip)
{
    pAIShip->SetGroupName(sGroupName);

    aGroupShips.push_back(pAIShip); // add to local group array

    Helper.AddCharacter(pAIShip->GetACharacter(), GetCommanderACharacter());
}

void AIGroup::GroupSetType(const char *pGroupName, const char *cGroupType)
{
    AIGroup *pG = FindOrCreateGroup(pGroupName);
    Assert(pG);
    pG->sGroupType = cGroupType;
}

void AIGroup::GroupHelpMe(const char *pGroupName, AIShip *pMe, AIShip *pEnemy)
{
    AIGroup *pG = FindGroup(pMe->GetACharacter());
    Assert(pG);
}

void AIGroup::ShipChangeGroup(ATTRIBUTES *pACharacter, const char *pGroupName)
{
    AIGroup *pGOld = FindGroup(pACharacter);
    if (!pGOld)
    {
        core.Trace("AIGroup::ShipChangeGroup: Can't find group with character id = %s",
                   static_cast<const char*>(pACharacter->GetAttribute("id")));
        return;
    }
    AIGroup *pGNew = FindOrCreateGroup(pGroupName);

    AIShip *pAIShip = pGOld->ExtractShip(pACharacter);
    if (pAIShip)
        pGNew->InsertShip(pAIShip);
}

void AIGroup::SwapCharactersShips(ATTRIBUTES *pACharacter1, ATTRIBUTES *pACharacter2)
{
    AIGroup *pG1 = FindGroup(pACharacter1);
    AIGroup *pG2 = FindGroup(pACharacter2);

    AIShip *pAIShip1 = pG1->ExtractShip(pACharacter1);
    AIShip *pAIShip2 = pG2->ExtractShip(pACharacter2);

    // pAIShip1->SetACharacter(pACharacter2);
    // pAIShip2->SetACharacter(pACharacter1);

    pAIShip1->SwapShips(pAIShip2);

    pG1->InsertShip(pAIShip2);
    pG2->InsertShip(pAIShip1);
}

void AIGroup::SetOfficerCharacter2Ship(ATTRIBUTES *pOfficerCharacter, ATTRIBUTES *pReplacedACharacter)
{
    AIGroup *pG1 = FindMainGroup();
    AIGroup *pG2 = FindGroup(pReplacedACharacter);

    AIShip *pAIShip1 = pG2->ExtractShip(pReplacedACharacter);
    pAIShip1->SetACharacter(pOfficerCharacter);
    pG1->InsertShip(pAIShip1);
}

void AIGroup::GroupSetCommander(const char *pGroupName, ATTRIBUTES *_pACommander)
{
    AIGroup *pG = FindOrCreateGroup(pGroupName);
    Assert(pG);

    pG->pACommander = _pACommander;
}

void AIGroup::GroupSetLocationNearOtherGroup(const char *pGroupName, const char *pOtherGroupName)
{
    AIGroup *pG = FindOrCreateGroup(pGroupName);
    Assert(pG);

    pG->sLocationNearOtherGroup = pOtherGroupName;
}

void AIGroup::Save(CSaveLoad *pSL)
{
    pSL->SaveAPointer("character", pACommander);

    pSL->SaveString(sGroupName);
    pSL->SaveString(sCommand);
    pSL->SaveString(sCommandGroup);
    pSL->SaveString(sLocationNearOtherGroup);
    pSL->SaveString(sGroupType);
    pSL->SaveVector(vInitGroupPos);
    pSL->SaveVector(vMovePoint);
    pSL->SaveDword(bFirstExecute);

    pSL->SaveDword(aGroupShips.size());
    for (auto &aGroupShip : aGroupShips)
        aGroupShip->Save(pSL);
}

void AIGroup::Load(CSaveLoad *pSL)
{
    pACommander = pSL->LoadAPointer("character");

    sGroupName = pSL->LoadString();
    sCommand = pSL->LoadString();
    sCommandGroup = pSL->LoadString();
    sLocationNearOtherGroup = pSL->LoadString();
    sGroupType = pSL->LoadString();
    vInitGroupPos = pSL->LoadVector();
    vMovePoint = pSL->LoadVector();
    if (const auto pose = storm_sea_atlas::Frame::LegacyPose(pACommander))
    {
        const float heading = pose->Heading(vInitGroupPos.y);
        vInitGroupPos = pose->Point(vInitGroupPos);
        vInitGroupPos.y = heading;
        vMovePoint = pose->Point(vMovePoint);
    }
    bFirstExecute = pSL->LoadDword() != 0;
    const uint32_t dwNum = pSL->LoadDword();
    for (uint32_t i = 0; i < dwNum; i++)
    {
        AIShip *pShip = new AIShipWar();
        AIShip::AIShips.push_back(pShip); // add to global array
        aGroupShips.push_back(pShip);     // add to local group array
        pShip->Load(pSL);
    }
}
