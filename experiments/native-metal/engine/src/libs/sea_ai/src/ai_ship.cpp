#include "ai_ship.h"
#include "sailing_floor.h"
#include "ai_fort.h"
#include "math_inlines.h"
#include "file_service.h"
#include "shared/messages.h"
#include "ai_sea_goods.h"
#include <memory>

std::vector<AIShip *> AIShip::AIShips;
std::vector<AIShip::can_fire_t> AIShip::aShipFire;

AIShip::AIShip(AI_OBJTYPE shiptype)
{
    pAShipBase = nullptr;

    pMoveController = nullptr;
    pTaskController = nullptr;
    pCannonController = nullptr;
    pCameraController = nullptr;
    pTouchController = nullptr;
    pRotateController = nullptr;
    pSpeedController = nullptr;

    dtFireTime.Setup(FRAND(3.0f), 1.0f, 3.0f);
    dtCheckSituation.Setup(FRAND(2.0f), 1.0f, 2.0f);
    dtUpdateSeaAIAttributes.Setup(0.2f + FRAND(1.0f), 0.8f, 1.2f);

    SetObjType(shiptype);
}

AIShip::~AIShip()
{
    core.EraseEntity(eidShip);  

    STORM_DELETE(pMoveController);
    STORM_DELETE(pTaskController);
    STORM_DELETE(pCannonController);
    STORM_DELETE(pCameraController);
    STORM_DELETE(pTouchController);
    STORM_DELETE(pRotateController);
    STORM_DELETE(pSpeedController);

    aShipFire.clear();
}

void AIShip::Unload() const
{
    GetCannonController()->Unload();
}

void AIShip::SetSeaAIAttributes(ATTRIBUTES *pAAttr, VAI_INNEROBJ *pObj) const
{
    char str[256];
    const auto dwIdx = pAAttr->GetAttributesNum();
    sprintf_s(str, "l%zd", dwIdx);
    pAAttr = pAAttr->CreateAttribute(str, "");

    // set common attributes
    pAAttr->SetAttributeUseDword("relation", Helper.GetRelationSafe(GetACharacter(), pObj->GetACharacter()));
    pAAttr->SetAttributeUseDword("idx", GetIndex(pObj->GetACharacter()));
    // pAAttr->SetAttributeUseFloat("x", pObj->GetPos().x);
    // pAAttr->SetAttributeUseFloat("y", pObj->GetPos().y);
    // pAAttr->SetAttributeUseFloat("z", pObj->GetPos().z);
    // pAAttr->SetAttributeUseFloat("ay", pObj->GetAng().y);
    pAAttr->SetAttributeUseFloat("distance", GetDistance(*pObj));

    // calc angle between our ship and other object
    const auto v1 = CVECTOR(sinf(GetAng().y), 0.0f, cosf(GetAng().y));
    const auto v2 = CVECTOR(sinf(pObj->GetAng().y), 0.0f, cosf(pObj->GetAng().y));
    const auto fDot = v1 | v2;
    pAAttr->SetAttributeUseFloat("d_ay", fDot);

    // calc relative speed
    if (pObj->GetObjType() != AIOBJ_FORT)
    {
        auto *const pEnemyShip = static_cast<AIShip *>(pObj);

        const auto fOurCurSpeedZ = GetShipBasePointer()->GetCurrentSpeed();
        const auto fEnemyCurSpeedZ = pEnemyShip->GetShipBasePointer()->GetCurrentSpeed();

        const auto fRelativeSpeed = fOurCurSpeedZ - fDot * fEnemyCurSpeedZ;
        pAAttr->SetAttributeUseFloat("RelativeSpeed", fRelativeSpeed);
    }
}

void AIShip::Execute(float fDeltaTime)
{
    uint32_t i;

    auto *pAAIInit = GetACharacter()->FindAClass(GetACharacter(), "Ship.SeaAI.Init");

    fAbordageDistance = (pAAIInit) ? pAAIInit->GetAttributeAsFloat("AbordageDistance", 30.0f) : 30.0f;
    fFollowDistance = (pAAIInit) ? pAAIInit->GetAttributeAsFloat("FollowDistance", 200.0f) : 200.0f;
    fAttackDistance = (pAAIInit) ? pAAIInit->GetAttributeAsFloat("AttackDistance", 150.0f) : 150.0f;
    if (const float cannonRangeOverride = GetCannonController()->GetEnemyCannonRangeOverride(); cannonRangeOverride > 0.f)
        fAttackDistance = std::clamp(cannonRangeOverride * 0.72f, 120.f, 2200.f);

    if (isMainCharacter())
    {
        if (!pCameraController)
        {
            pCameraController = new AIShipCameraController(this);
            Assert(pCameraController);
            pCameraController->Init();
        }
    }
    else
    {
        if (GetCameraController())
            STORM_DELETE(pCameraController);
    }

    if (GetCameraController())
        GetCameraController()->Execute(fDeltaTime);

    if (!isDead())
    {
        GetCannonController()->Execute(fDeltaTime);
        if (isMainCharacter() && !isAIControlled() && core.Controls && pCameraController)
        {
            CONTROL_STATE fire{};
            core.Controls->GetControlState("Ship_Fire", fire);
            auto *character = GetACharacter();
            if (auto *cancel = character->FindAClass(character, "Ship.Cannons.CancelHeldFire"))
            {
                character->DeleteAttributeClassX(cancel);
                heldFireArmed = false;
            }
            if (fire.state != CST_ACTIVE && fire.state != CST_ACTIVATED) { heldFireArmed = false; }
            else
            {
                auto *sea = core.GetEntityPointer(core.GetEntityId("sea"));
                auto *phonk = sea && sea->AttributesPointer ? sea->AttributesPointer->GetAttributeClass("Phonk") : nullptr;
                const bool active = phonk && phonk->GetAttributeAsDword("Active");
                const uint32_t weapon = active ? phonk->GetAttributeAsDword("Weapon", 6) : 0;
                auto *cheats = character->FindAClass(character, "DebugCheats");
                const bool instant = cheats && cheats->GetAttributeAsDword("InstantCannonReload", 0);
                const uint32_t mode = (active ? 0x100u + weapon : 0u) | (pCameraController->isCameraOutside() ? 0x1000u : 0u) |
                    (GetCannonController()->IsSingleFireMode() ? 0x2000u : 0u) | (instant ? 0x4000u : 0u);
                const bool special = active && (weapon == 6 || weapon == 7 || weapon == 8);
                auto *allowed = core.Event("Ship_CanRepeatFire");
                const bool canRepeat = allowed && allowed->GetInt() && !special;
                if (!canRepeat) heldFireArmed = false;
                else if (fire.state == CST_ACTIVATED) { heldFireArmed = true; heldFireMode = mode; }
                else if (heldFireMode != mode) heldFireArmed = false;
                // Even instant reload may only supply the next resolved
                // salvo. Never flush time-stratified physics and reports in one frame.
                else if (heldFireArmed && !GetCannonController()->HasPendingFire() && GetCannonController()->HasReadyFire())
                    Fire(pCameraController->isCameraOutside());
            }
        }
        else heldFireArmed = false;
        if (!GetMoveController()->ExecuteTsunami(fDeltaTime))
        {
            GetTaskController()->Execute(fDeltaTime);
            GetMoveController()->Execute(fDeltaTime);
        }
        if (isAIControlled())
            GetTouchController()->Execute(fDeltaTime);
        GetRotateController()->Execute(fDeltaTime);
        GetSpeedController()->Execute(fDeltaTime);

        if (isAIControlled())
        {
            if (dtFireTime.Update(fDeltaTime))
                Fire(true);
        }
    }
    else heldFireArmed = false;
    auto *pShip = static_cast<SHIP_BASE *>(GetShipPointer());
    Assert(pShip);

    auto *pASeaAIU = GetACharacter()->FindAClass(GetACharacter(), "SeaAI.Update");
    if (pASeaAIU)
        GetACharacter()->DeleteAttributeClassX(pASeaAIU);

    if (dtUpdateSeaAIAttributes.Update(fDeltaTime) && !isMainCharacter())
    {
        auto *pASeaAIU = GetACharacter()->CreateSubAClass(GetACharacter(), "SeaAI.Update");
        auto *const pAShips = pASeaAIU->CreateAttribute("Ships", "");
        for (i = 0; i < AIShips.size(); i++)
            if (AIShips[i] && this != AIShips[i] && !AIShips[i]->isDead() && AIShips[i]->GetShipPointer())
            {
                SetSeaAIAttributes(pAShips, AIShips[i]);
            }
    }

    if (isMainCharacter())
    {
        uint64_t dw7;
        // delete old state

        // create new state
        pASeaAIU = GetACharacter()->CreateSubAClass(GetACharacter(), "SeaAI.Update");

        RDTSC_B(dw7);
        // fill state for ships
        auto *const pAShips = pASeaAIU->CreateAttribute("Ships", "");

        for (i = 0; i < AIShips.size(); i++)
            if (AIShips[i] && this != AIShips[i] && !AIShips[i]->isDead() && AIShips[i]->GetShipPointer())
            {
                SetSeaAIAttributes(pAShips, AIShips[i]);
            }

        // fill state for forts
        auto *const pAForts = pASeaAIU->CreateAttribute("Forts", "");

        if (AIFort::pAIFort)
            for (i = 0; i < AIFort::pAIFort->GetNumForts(); i++)
            {
                auto *const pFort = AIFort::pAIFort->GetFort(i);

                SetSeaAIAttributes(pAForts, pFort);
            }
        //
        CheckSituation();
        RDTSC_E(dw7);
        // core.Trace("dw7 = %d", dw7);
    }
    else
    {
        if (dtCheckSituation.Update(fDeltaTime))
            CheckSituation();
    }
}

void AIShip::CheckSituation()
{
    if (isDead())
        return;
    // if (isMainCharacter()) return;

    auto fMinEnemyDist = 1e9f;
    for (auto &AIShip : AIShips)
        if (AIShip && AIShip != this && !AIShip->isDead() && AIShip->GetShipPointer())
        {
            const auto fDist = GetDistance(*AIShip);
            if (Helper.isEnemy(GetACharacter(), AIShip->GetACharacter()))
            {
                if (fDist < fMinEnemyDist)
                {
                    fMinEnemyDist = fDist;
                }
            }
        }

    auto *pACSituation = GetACharacter()->FindAClass(GetACharacter(), "SeaAI.Update.Situation");
    if (!pACSituation)
    {
        pACSituation = GetACharacter()->CreateSubAClass(GetACharacter(), "SeaAI.Update.Situation");
    }
    Assert(pACSituation);

    pACSituation->SetAttributeUseFloat("MinEnemyDistance", fMinEnemyDist);
    auto fPower = GetPower();

    core.Event(SHIP_CHECK_SITUATION, "ai", GetACharacter(), GetShipEID());
}

void AIShip::Realize(float fDeltaTime)
{
    GetCannonController()->Realize(fDeltaTime);
    if (GetCameraController())
        GetCameraController()->Realize(fDeltaTime);
    GetMoveController()->Realize(fDeltaTime);
    GetTouchController()->Realize(fDeltaTime);
    GetRotateController()->Realize(fDeltaTime);
    GetSpeedController()->Realize(fDeltaTime);
}

void AIShip::SetACharacter(ATTRIBUTES *pAP)
{
    pACharacter = pAP;
    GetAIObjShipPointer()->SetACharacter(GetACharacter());
}

void AIShip::CreateShip(entid_t _eidShip, ATTRIBUTES *_pACharacter, ATTRIBUTES *_pAShipBase, CVECTOR *vInitPos)
{
    Assert(_pACharacter && _pAShipBase);
    pAShipBase = _pAShipBase;

    eidShip = _eidShip;
    Assert(core.GetEntityPointer(eidShip));
    auto *pObj = GetAIObjShipPointer();
    Assert(pObj);
    SetACharacter(_pACharacter);
    pObj->SetACharacter(GetACharacter());
    pObj->Mount(pAShipBase);
    auto *pShip = static_cast<SHIP_BASE *>(pObj);
    if (vInitPos)
    {
        pObj->SetPos(CVECTOR(vInitPos->x, 0.0f, vInitPos->z));
        // if (!isMainCharacter()) pObj->SetPos(pObj->GetPos() + CVECTOR(FRAND(100.0f), 0.0f, 40.0f + FRAND(100.0f)));
        pShip->State.vAng.y = vInitPos->y;
    }

    pCannonController = new AIShipCannonController(this);
    GetCannonController()->Init(pAShipBase);
    pTaskController = new AIShipTaskController(this);
    GetTaskController()->Init();
    pMoveController = new AIShipMoveController(this);
    GetMoveController()->Init();
    pTouchController = new AIShipTouchController(this);
    GetTouchController()->Init();
    pRotateController = new AIShipRotateController(this);
    GetRotateController()->Init();
    pSpeedController = new AIShipSpeedController(this);
    GetSpeedController()->Init();
    // Script registration observes the completed placement before the first Execute.
    pShip->PublishShipPose();
}

bool AIShip::isCanPlace(CVECTOR vNewPos) const
{
    auto vBoxSize = GetBoxsize();
    vBoxSize.x += 30.0f;
    vBoxSize.z += 30.0f;
    for (auto &AIShip : AIShips)
        if (this != AIShip)
        {
            const auto fMinDist = (vBoxSize.z + AIShip->GetBoxsize().z) / 2.0f;
            if (AIShip->GetDistance(vNewPos) < fMinDist)
                return false;
        }
    if (AIHelper::pIsland && AIHelper::pIsland->Check2DBoxDepth(vNewPos, vBoxSize, 0.0f, -14.0f))
        return false;
    return true;
}

void AIShip::CheckStartPosition() const
{
    const auto vOurPos = GetPos();
    auto vNewPos = vOurPos;
    const auto vBoxSize = GetBoxsize();
    auto fRadius = vBoxSize.z;
    auto fAng = 0.0f;
    while (!isCanPlace(vNewPos))
    {
        vNewPos = vOurPos + fRadius * CVECTOR(sinf(fAng), 0.0f, cosf(fAng));
        fAng += PI / 8.0f;
        if (fAng >= PIm2)
        {
            fAng = 0.0f;
            fRadius += vBoxSize.z;
        }
    }
    GetShipBasePointer()->State.vPos = vNewPos;
}

bool AIShip::isCanFire(const CVECTOR &vFirePos) const
{
    const auto vOurPos = GetPos();

    const auto fAng = 8.0f * PI / 180.0f;
    const auto fCos = cosf(fAng);
    const auto fSin = sinf(fAng);

    auto v1 = (vFirePos - vOurPos) / fCos;
    RotateAroundY(v1.x, v1.z, fCos, fSin);

    auto v2 = (vFirePos - vOurPos) / fCos;
    RotateAroundY(v2.x, v2.z, fCos, -fSin);

    const CVECTOR fireDelta = vFirePos - vOurPos;
    const float fireLenSq = fireDelta.x * fireDelta.x + fireDelta.z * fireDelta.z;
    const float fireLen = std::sqrt(fireLenSq);
    const float maxFriendRadius = fireLen + 120.0f;
    const float maxFriendRadiusSq = maxFriendRadius * maxFriendRadius;
    const float invFireLen = fireLen > 1.0f ? (1.0f / fireLen) : 0.0f;
    const float dirX = fireDelta.x * invFireLen;
    const float dirZ = fireDelta.z * invFireLen;
    const float sinSector = fSin;

    for (auto &AIShip : AIShips)
    {
        if (this == AIShip || AIShip->isDead())
            continue;
        const CVECTOR delta = AIShip->GetPos() - vOurPos;
        const float distSq = delta.x * delta.x + delta.z * delta.z;
        if (distSq > maxFriendRadiusSq)
            continue;
        if (invFireLen > 0.0f)
        {
            const float proj = delta.x * dirX + delta.z * dirZ;
            if (proj < -60.0f || proj > fireLen + 60.0f)
                continue;
            const float perp = std::abs(delta.x * dirZ - delta.z * dirX);
            const float coneHalfWidth = std::max(0.0f, proj) * sinSector + 55.0f;
            if (perp > coneHalfWidth)
                continue;
        }
        if (isFriend(*AIShip))
        {
            if (AIShip->GetTouchController()->isCollision2D(vOurPos, vFirePos))
                return false;
            if (AIShip->GetTouchController()->isCollision2D(vOurPos, vOurPos + v1))
                return false;
            if (AIShip->GetTouchController()->isCollision2D(vOurPos, vOurPos + v2))
                return false;
        }
    }

    return true;
}

bool AIShip::Fire(bool bCameraOutside)
{
    uint32_t i, k, iMax;

    if (isDead())
        return false;
    // Both deck aim and outside-camera fire share the selected Phonk weapon.
    auto *sea = core.GetEntityPointer(core.GetEntityId("sea"));
    auto *phonk = sea && sea->AttributesPointer ? sea->AttributesPointer->GetAttributeClass("Phonk") : nullptr;
    if (isMainCharacter() && !isAIControlled() && phonk && phonk->GetAttributeAsDword("Active"))
    {
        const auto weapon = phonk->GetAttributeAsDword("Weapon", 6);
        if (weapon == 6 || weapon == 7 || weapon == 8) return false;
    }
    if (isMainCharacter() && !bCameraOutside)
    {
        if (isAIControlled()) return false;
        return GetCameraController()->Fire();
    }
    if (bCameraOutside)
    {
        if (!GetCannonController()->IsEnemyCannonsEnabled())
            return false;
        aShipFire.clear();

        for (i = 0; i < AIShips.size(); i++)
            if (isEnemy(*AIShips[i]))
            {
                const auto bCanFire = GetCannonController()->isCanFire(AIShips[i]);
                if (!bCanFire)
                    continue;
                if (!isCanFire(AIShips[i]->GetPos()))
                    continue;
                if (bCanFire)
                {
                    // check for friendly fire
                    // uint32_t dwIdx = aShipFire.Add();
                    // aShipFire[dwIdx].pShip = AIShips[i];
                    // aShipFire[dwIdx].pFortCannon = null;
                    // aShipFire[dwIdx].fDistance = GetDistance(*AIShips[i]);
                    aShipFire.push_back(can_fire_t{AIShips[i], nullptr, GetDistance(*AIShips[i])});
                }
            }

        // fort cannons check
        if (AIFort::pAIFort)
        {
            for (k = 0; k < AIFort::pAIFort->GetNumForts(); k++)
            {
                auto *pFort = AIFort::pAIFort->GetFort(k);
                // The fort's incoming view of an invisible player is neutral;
                // player-controlled fire still uses the player's own relation.
                const bool hiddenPlayer = isMainCharacter() && GetACharacter()->GetAttributeAsDword("DebugInvisibleAI", 0);
                if (!(hiddenPlayer ? Helper.isEnemy(GetACharacter(), pFort->GetACharacter()) :
                                     Helper.isEnemy(pFort->GetACharacter(), GetACharacter())))
                    continue;
                if (!pFort->isNormalMode())
                    continue;
                const CVECTOR ourPos = GetPos();
                const float maxFortRange = GetCannonController()->GetFireDistance(true) + 35.0f;
                const float maxFortRangeSq = maxFortRange * maxFortRange;
                iMax = pFort->GetAllCannonsNum(); // boal fix
                for (i = 0; i < iMax; i++)
                {
                    auto *const pC = pFort->GetCannon(i);
                    if (!pC || pC->isDamaged())
                        continue;
                    const CVECTOR cannonPos = pC->GetPos();
                    const float dx = cannonPos.x - ourPos.x, dz = cannonPos.z - ourPos.z;
                    if (dx * dx + dz * dz > maxFortRangeSq)
                        continue;
                    if ((!GetCannonController()->IsSingleFireMode() || GetCannonController()->isCanFirePos(cannonPos)) &&
                        isCanFire(cannonPos))
                    {
                        // check for friendly fire
                        aShipFire.push_back(can_fire_t{nullptr, pC, GetDistance(cannonPos)});
                    }
                }
            }
        }
        if (aShipFire.size())
        {
            // sorting
            // aShipFire.Sort();
            auto *const seaAI = GetACharacter()->FindAClass(GetACharacter(), "SeaAI");
            auto *const task = GetTaskController()->GetCurrentTask();
            if (seaAI && seaAI->GetAttributeAsDword("PreferTaskTarget", 0) != 0 &&
                task && task->isActive() && task->dwTaskType == AITASK_ATTACK && task->pATaskCharacter)
            {
                auto *const target = task->pATaskCharacter;
                std::sort(aShipFire.begin(), aShipFire.end(), [target](const can_fire_t &a, const can_fire_t &b) {
                    const bool aTarget = a.pShip && a.pShip->GetACharacter() == target;
                    const bool bTarget = b.pShip && b.pShip->GetACharacter() == target;
                    if (aTarget != bTarget) return aTarget;
                    return a < b;
                });
            }
            else
            {
                std::sort(aShipFire.begin(), aShipFire.end());
            }

            const bool single = GetCannonController()->IsSingleFireMode();
            bool fortSalvoAttempted = false;
            for (i = 0; i < aShipFire.size(); i++)
            {
                auto *const pFire = &aShipFire[i];
                if (pFire->pShip && GetCannonController()->Fire(pFire->pShip) && single)
                    return true;
                if (pFire->pFortCannon)
                {
                    if (single)
                    {
                        if (GetCannonController()->Fire(pFire->pFortCannon->GetPos())) return true;
                    }
                    else if (!fortSalvoAttempted)
                    {
                        std::vector<CVECTOR> targets;
                        for (const auto &candidate : aShipFire)
                            if (candidate.pFortCannon) targets.push_back(candidate.pFortCannon->GetPos());
                        GetCannonController()->FireFortTargets(targets);
                        fortSalvoAttempted = true;
                    }
                }
            }
        }
    }
    return true;
}

void AIShip::ReleasePoint(VAI_INNEROBJ *pOtherObj)
{
    Assert(pOtherObj);

    // delete object in all point array's
    auto it = std::find(aFollowPoints.begin(), aFollowPoints.end(), AI_POINT(pOtherObj));
    if (it != aFollowPoints.end())
        aFollowPoints.erase(it);
    it = std::find(aAttackPoints.begin(), aAttackPoints.end(), AI_POINT(pOtherObj));
    if (it != aAttackPoints.end())
        aAttackPoints.erase(it);

    // aFollowPoints.Del(AI_POINT(pOtherObj));
    // aAttackPoints.Del(AI_POINT(pOtherObj));
}

CVECTOR AIShip::GetAbordagePoint(VAI_INNEROBJ *pOtherObj)
{
    const auto vDir = !(pOtherObj->GetPos() - GetPos());
    const auto vAdd = fAbordageDistance * vDir;

    return vAdd;
}

CVECTOR AIShip::GetFollowPoint(VAI_INNEROBJ *pOtherObj)
{
    const auto vDir = !(pOtherObj->GetPos() - GetPos());
    // float fAng = GetAng().y;
    const auto vAdd = fFollowDistance * vDir; // CVECTOR(0.0f, 0.0f, 200.0f);
    // RotateAroundY(vAdd.x,vAdd.z,cosf(fAng),sinf(fAng));

    return vAdd;
    /*uint32_t dwIdx = aFollowPoints.Find(AI_POINT(pOtherObj));
    if (dwIdx == INVALID_ARRAY_INDEX)
    {
      dwIdx = aFollowPoints.Add(); Assert(dwIdx != INVALID_ARRAY_INDEX);
      aFollowPoints[dwIdx].pObj = pOtherObj;
    }
    float fAng = GetAng().y;
    CVECTOR vAdd = CVECTOR(0.0f, 0.0f, 100.0f);
    RotateAroundY(vAdd.x,vAdd.z,cosf(fAng),sinf(fAng));

    aFollowPoints[dwIdx].fAngle = 0.0f;

    return vAdd;*/
}

CVECTOR AIShip::GetAttackPoint(VAI_INNEROBJ *pOtherObj)
{
    auto vSrc = pOtherObj->GetPos();
    vSrc.y = 0.0f;

    auto vBestPos = GetPos();
    auto fBestDist = 1e16f;
    for (uint32_t i = 0; i < 16; i++)
    {
        const auto fAngle = FRAND(0.1f) + PIm2 * static_cast<float>(i) / 15.0f;
        auto vRay = CVECTOR(0.0f, 0.0f, fAttackDistance);
        RotateAroundY(vRay.x, vRay.z, cosf(fAngle), sinf(fAngle));

        // float fAng = GetAng().y;
        // RotateAroundY(vDst.x, vDst.z, cosf(fAng), sinf(fAng));

        auto vDst = GetPos() + vRay;
        vDst.y = 0.0f;
        const auto fDist = ~(vSrc - vDst);

        auto fDepth = -20.0f;
        if (AIHelper::pIsland)
            AIHelper::pIsland->GetDepth(vDst.x, vDst.z, &fDepth);

        if (fDist < fBestDist && fDepth < -4.0f)
        {
            vBestPos = vRay;
            fBestDist = fDist;
        }
    }

    /*float fTempAng = PId2 / 2.0f;
    if (aAttackPoints.size()) fTempAng = aAttackPoints[aAttackPoints.Last()].fAngle + PId2 / 2.0f;

    uint32_t dwIdx = aAttackPoints.Find(AI_POINT(pOtherObj));
    if (dwIdx == INVALID_ARRAY_INDEX)
    {
      dwIdx = aAttackPoints.Add(); Assert(dwIdx != INVALID_ARRAY_INDEX);
      aAttackPoints[dwIdx].pObj = pOtherObj;
      aAttackPoints[dwIdx].fAngle = fTempAng;
    }

    CVECTOR vAdd = CVECTOR(0.0f , 0.0f, 150.0f);
    RotateAroundY(vAdd.x,vAdd.z,cosf(aAttackPoints[dwIdx].fAngle),sinf(aAttackPoints[dwIdx].fAngle));

    float fAng = GetAng().y;
    RotateAroundY(vAdd.x,vAdd.z,cosf(fAng),sinf(fAng));
    */

    return vBestPos;
}

void AIShip::GetPrediction(float fTime, CVECTOR *vPos, CVECTOR *vAng)
{
    if (vPos)
    {
        const auto fSpeed = GetShipBasePointer()->GetCurrentSpeed();
        const auto vDir = CVECTOR(sinf(GetAng().y), 0.0f, cosf(GetAng().y));

        *vPos = GetPos() + fTime * fSpeed * vDir;
    }
}

float AIShip::GetShipHP() const
{
    auto *pAHP = GetACharacter()->FindAClass(GetACharacter(), "Ship.HP");
    Assert(pAHP);
    return pAHP->GetAttributeAsFloat();
}

float AIShip::GetShipBaseHP() const
{
    return GetAShip()->GetAttributeAsFloat("HP");
}

bool AIShip::isAttack(ATTRIBUTES *pAOtherCharacter) const
{
    if (isDead())
        return false;
    return GetTaskController()->isAttack(pAOtherCharacter);
}

float AIShip::GetDefendHP()
{
    return 0.0f;
}

float AIShip::GetAttackHP(float fAttackDistance)
{
    auto fHP = 0.0f;
    for (auto &AIShip : AIShips)
        if (AIShip != this)
        {
            auto fHP1 = 0.0f;
            if (fAttackDistance <= 0.0f && AIShip->isAttack(GetACharacter()))
                fHP1 = AIShip->GetShipHP();
            if (isEnemy(*AIShip) && AIShip->GetDistance(*AIShip) <= fAttackDistance)
                fHP1 = AIShip->GetShipHP();
            fHP += fHP1;
        }
    return fHP;
}

float AIShip::GetPower() const
{
    Assert(GetAShip());
    if (isDead())
        return 0.0f;
    const auto fHP = GetAShip()->GetAttributeAsFloat("HP");
    const auto dwCannonsNum = GetCannonController()->GetCannonsNum();
    return fHP + dwCannonsNum * 100.0f;
};

void AIShip::SwapShips(AIShip *pOtherShip)
{
    auto *const pAThisCharacter = GetACharacter();
    SetACharacter(pOtherShip->GetACharacter());
    pOtherShip->SetACharacter(pAThisCharacter);

    const auto bThisDead = isDead();
    SetDead(pOtherShip->isDead());
    pOtherShip->SetDead(bThisDead);

    std::swap(pMoveController, pOtherShip->pMoveController);
    std::swap(pRotateController, pOtherShip->pRotateController);
    std::swap(pSpeedController, pOtherShip->pSpeedController);
    std::swap(pTaskController, pOtherShip->pTaskController);

    pCannonController->SetAIShip(this);
    if (pCameraController)
        pCameraController->SetAIShip(this);
    pMoveController->SetAIShip(this);
    pRotateController->SetAIShip(this);
    pSpeedController->SetAIShip(this);
    pTaskController->SetAIShip(this);
    pTouchController->SetAIShip(this);

    pOtherShip->pCannonController->SetAIShip(pOtherShip);
    if (pOtherShip->pCameraController)
        pOtherShip->pCameraController->SetAIShip(pOtherShip);
    pOtherShip->pMoveController->SetAIShip(pOtherShip);
    pOtherShip->pRotateController->SetAIShip(pOtherShip);
    pOtherShip->pSpeedController->SetAIShip(pOtherShip);
    pOtherShip->pTaskController->SetAIShip(pOtherShip);
    pOtherShip->pTouchController->SetAIShip(pOtherShip);

    // GetAIObjShipPointer()->SetACharacter(GetACharacter());
    // pOtherShip->GetAIObjShipPointer()->SetACharacter(pOtherShip->GetACharacter());
}

bool AIShip::RefreshHull(ATTRIBUTES *ship, int oldCharge)
{
    const char *name = ship ? ship->GetAttribute("Name") : nullptr;
    if (!name || !name[0] || !ship->GetAttributeClass("Cannons") ||
        !GetACharacter()->FindAClass(GetACharacter(), "Ship.Cannons.Borts") ||
        GetCannonController()->HasPendingFire()) return false;
    const std::string model = std::string("resource\\models\\ships\\") + name + "\\" + name + ".gm";
    if (!fio->_FileOrDirectoryExists(model.c_str())) return false;
    auto *old = GetShipBasePointer();
    if (!old) return false;
    const auto oldId = eidShip;
    const auto position = old->GetPos(), angles = old->GetAng();
    const auto speed = old->State.vSpeed, rotation = old->State.vRotate;
    const float sail = old->GetSailState(), helm = old->GetRotate();
    const auto nextId = core.CreateEntity("Ship");
    auto *next = static_cast<SHIP_BASE *>(core.GetEntityPointer(nextId));
    if (!next) return false;
    auto cannons = std::make_unique<AIShipCannonController>(this);
    eidShip = nextId;
    try
    {
        next->SetACharacter(GetACharacter());
        if (!next->Mount(ship) || !cannons->Init(ship, false)) throw std::runtime_error("hull mount rejected");
    }
    catch (const std::exception &error)
    {
        core.Trace("SeaAI hull refresh rejected character=%u: %s", GetIndex(GetACharacter()), error.what());
        core.Send_Message(nextId, "l", MSG_SHIP_REPLACED);
        core.EraseEntity(nextId);
        eidShip = oldId;
        old->SetACharacter(GetACharacter());
        old->PublishShipPose();
        return false;
    }
    // Mount owns new geometry/mass, while the physical actor owns retained pose.
    next->SetPos(position);
    next->State.vPos.y = position.y;
    next->State.vAng = angles;
    next->State.vSpeed = speed;
    next->State.vRotate = rotation;
    next->SetSailState(sail);
    next->SetRotate(helm);
    *next->GetMatrix() = CMatrix(angles, next->GetPos());
    next->PublishShipPose();
    pAShipBase = ship;
    // Loaded rounds belong to the player economy. Return the old battery's
    // contents before priming the new geometry, only after preparation passed.
    pCannonController->Unload(oldCharge);
    STORM_DELETE(pCannonController);
    pCannonController = cannons.release();
    pCannonController->PrimeCannons();
    STORM_DELETE(pMoveController);
    STORM_DELETE(pTouchController);
    STORM_DELETE(pRotateController);
    STORM_DELETE(pSpeedController);
    pMoveController = new AIShipMoveController(this);
    pTouchController = new AIShipTouchController(this);
    pRotateController = new AIShipRotateController(this);
    pSpeedController = new AIShipSpeedController(this);
    pMoveController->Init(); pTouchController->Init();
    pRotateController->Init(); pSpeedController->Init();
    if (auto *goods = static_cast<AISeaGoods *>(core.GetEntityPointer(core.GetEntityId("AISeaGoods"))))
        goods->ForgetShip(old);
    core.Send_Message(oldId, "l", MSG_SHIP_REPLACED);
    core.EraseEntity(oldId);
    return true;
}

// static members
AIShip *AIShip::FindShip(ATTRIBUTES *pACharacter)
{
    // Prefer the actor that still has a ship entity (a swap can briefly list two).
    AIShip *fallback = nullptr;
    for (auto &AIShip : AIShips)
        if (*AIShip == pACharacter)
        {
            if (AIShip->GetShipPointer()) return AIShip;
            if (!fallback) fallback = AIShip;
        }
    return fallback;
}

void AIShip::ReloadCannons(ATTRIBUTES *pACharacter)
{
    FindShip(pACharacter)->GetCannonController()->Reload();
}

bool AIShip::ShipFire(ATTRIBUTES *pACharacter, bool bCameraOutside)
{
    return FindShip(pACharacter)->Fire(bCameraOutside);
}

void AIShip::ShipSetAttack(uint32_t dwPriority, ATTRIBUTES *pACharacter1, ATTRIBUTES *pACharacter2)
{
    auto *const pShip = FindShip(pACharacter1);
    if (pShip)
        pShip->GetTaskController()->SetNewTask(dwPriority, AITASK_ATTACK, pACharacter2);
}

void AIShip::ShipSetRunAway(uint32_t dwPriority, ATTRIBUTES *pACharacter1)
{
    auto *const pShip = FindShip(pACharacter1);
    if (pShip)
        pShip->GetTaskController()->SetNewTask(dwPriority, AITASK_RUNAWAY, nullptr);
}

void AIShip::ShipSetMove(uint32_t dwPriority, ATTRIBUTES *pACharacter1, ATTRIBUTES *pACharacter2)
{
    auto *const pShip = FindShip(pACharacter1);
    if (pShip)
        pShip->GetTaskController()->SetNewTask(dwPriority, AITASK_MOVE, pACharacter2);
}

void AIShip::ShipSetMove(uint32_t dwPriority, ATTRIBUTES *pACharacter1, CVECTOR &vPnt)
{
    auto *const pShip = FindShip(pACharacter1);
    if (pShip)
        pShip->GetTaskController()->SetNewTask(dwPriority, AITASK_MOVE, vPnt);
}

void AIShip::ShipSetDrift(uint32_t dwPriority, ATTRIBUTES *pACharacter1)
{
    auto *const pShip = FindShip(pACharacter1);
    if (pShip)
        pShip->GetTaskController()->SetNewTask(dwPriority, AITASK_DRIFT, nullptr);
}

void AIShip::ShipSetDefend(uint32_t dwPriority, ATTRIBUTES *pACharacter1, ATTRIBUTES *pACharacter2)
{
    auto *const pShip = FindShip(pACharacter1);
    if (pShip)
        pShip->GetTaskController()->SetNewTask(dwPriority, AITASK_DEFEND, pACharacter2);
}

void AIShip::ShipSetBrander(uint32_t dwPriority, ATTRIBUTES *pACharacter1, ATTRIBUTES *pACharacter2)
{
    auto *const pShip = FindShip(pACharacter1);
    if (pShip)
        pShip->GetTaskController()->SetNewTask(dwPriority, AITASK_BRANDER, pACharacter2);
}

void AIShip::ShipSetAbordage(uint32_t dwPriority, ATTRIBUTES *pACharacter1, ATTRIBUTES *pACharacter2)
{
    auto *const pShip = FindShip(pACharacter1);
    if (pShip)
        pShip->GetTaskController()->SetNewTask(dwPriority, AITASK_ABORDAGE, pACharacter2);
}

void AIShip::Save(CSaveLoad *pSL) const
{
    GetShipBasePointer()->Save(pSL);

    pSL->SaveAPointer("character", GetACharacter());
    pSL->SaveDword(ObjType);
    pSL->SaveDword(bDead);
    pCannonController->Save(pSL);
    pSL->SaveDword(pCameraController != nullptr);
    if (pCameraController)
        pCameraController->Save(pSL);
    pMoveController->Save(pSL);
    pRotateController->Save(pSL);
    pSpeedController->Save(pSL);
    pTaskController->Save(pSL);
    pTouchController->Save(pSL);
}

void AIShip::Load(CSaveLoad *pSL)
{
    // create ship
    eidShip = core.CreateEntity("Ship");
    GetShipBasePointer()->Load(pSL);

    SetACharacter(pSL->LoadAPointer("character"));
    ObjType = static_cast<AI_OBJTYPE>(pSL->LoadDword());
    bDead = pSL->LoadDword() != 0;

    // set entid_t to character
    auto *pVCharacter = static_cast<VDATA *>(core.GetScriptVariable("Characters"));
    pVCharacter->Set(eidShip, GetIndex(GetACharacter()));

    // create controllers
    pCannonController = new AIShipCannonController(this);
    pTaskController = new AIShipTaskController(this);
    pMoveController = new AIShipMoveController(this);
    pTouchController = new AIShipTouchController(this);
    pRotateController = new AIShipRotateController(this);
    pSpeedController = new AIShipSpeedController(this);

    core.Event(SHIP_CREATELOADSHIP, "l", GetIndex(GetACharacter()));

    // Load controllers
    pCannonController->Load(pSL);
    if (pSL->LoadDword())
    {
        if (pCameraController == nullptr)
            pCameraController = new AIShipCameraController(this);
        pCameraController->Load(pSL);
    }
    pMoveController->Load(pSL);
    pRotateController->Load(pSL);
    pSpeedController->Load(pSL);
    pTaskController->Load(pSL);
    pTouchController->Load(pSL);
}

// Main-character sail controls are authoritative: its AI task is not a helm
// command. NPC drift must block assistance immediately, before the delayed
// speed-controller tick lowers its sails (including internal/group drift).
bool IsShipSailingFloorBlocked(ATTRIBUTES *character)
{
    if (character->GetAttributeAsDword("MainCharacter", 0) != 0)
        return false;
    auto *ship = AIShip::FindShip(character);
    return !ship || ship->GetTaskController()->GetCurrentTask()->dwTaskType == AITASK_DRIFT;
}
