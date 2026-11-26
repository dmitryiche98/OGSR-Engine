//////////////////////////////////////////////////////////////////////
// ExplosiveItem.cpp:	класс для вещи которая взрывается под
//						действием различных хитов (канистры,
//						балоны с газом и т.д.)
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "ExplosiveItem.h"

CExplosiveItem::CExplosiveItem(void) {}
CExplosiveItem::~CExplosiveItem(void) {}

void CExplosiveItem::Load(LPCSTR section)
{
    inherited::Load(section);
    CExplosive::Load(section);
    m_flags.set(FUsingCondition, TRUE);
    CDelayedActionFuse::Initialize(pSettings->r_float(section, "time_to_explode"), pSettings->r_float(section, "condition_to_explode"));
    VERIFY(pSettings->line_exist(section, "set_timer_particles"));
    m_bExplodeOnSpawn = READ_IF_EXISTS(pSettings, r_bool, section, "explode_on_spawn", false);
}

BOOL CExplosiveItem::net_Spawn(CSE_Abstract* DC)
{
    const BOOL res = CInventoryItemObject::net_Spawn(DC);
    if (res && m_bExplodeOnSpawn)
    {
        float scale = 1.f;
        u16 initiator = u16(-1);
        CInventoryItem::ZoneTakePendingExplosion(cNameSect(), Position(), scale, initiator);
        clamp(scale, 0.f, 1.f);
        m_fBlastHit *= scale;
        m_fBlastHitImpulse *= scale;
        m_fFragHit *= scale;
        m_fFragHitImpulse *= scale;
        m_iFragsNum = iFloor(float(m_iFragsNum) * scale + 0.5f);
        if (initiator != u16(-1))
            SetInitiator(initiator);
        m_bExplodePending = true;
        processing_activate(); // гарантуємо UpdateCL у першому кадрі
    }
    return res;
}

void CExplosiveItem::net_Destroy()
{
    inherited::net_Destroy();
    CExplosive::net_Destroy();
}

// void CExplosiveItem::Hit(float P, Fvector &dir,	CObject* who, s16 element,
//						Fvector position_in_object_space, float impulse,
//						ALife::EHitType hit_type)
void CExplosiveItem::Hit(SHit* pHDS)
{
    //	inherited::Hit(P,dir,who,element,position_in_object_space,impulse,hit_type);
    if (CDelayedActionFuse::isActive())
        pHDS->power = 0.f;
    inherited::Hit(pHDS);
    if (!CDelayedActionFuse::isActive() && CDelayedActionFuse::CheckCondition(GetCondition()) && CExplosive::Initiator() == u16(-1))
    {
        //запомнить того, кто взорвал вещь
        SetInitiator(pHDS->who->ID());
    }
}
void CExplosiveItem::StartTimerEffects() { CParticlesPlayer::StartParticles(pSettings->r_string(*cNameSect(), "set_timer_particles"), Fvector().set(0, 1, 0), ID()); }
void CExplosiveItem::OnEvent(NET_Packet& P, u16 type)
{
    CExplosive::OnEvent(P, type);
    inherited::OnEvent(P, type);
}
void CExplosiveItem::UpdateCL()
{
    if (m_bExplodePending && !IsExploded())
    {
        m_bExplodePending = false;
        processing_deactivate();
        Fvector normal;
        FindNormal(normal);
        CExplosive::GenExplodeEvent(Position(), normal);
    }
    CExplosive::UpdateCL();
    inherited::UpdateCL();
}
void CExplosiveItem::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);
    if (CDelayedActionFuse::isActive() && CDelayedActionFuse::Update(GetCondition()))
    {
        Fvector normal;
        FindNormal(normal);
        CExplosive::GenExplodeEvent(Position(), normal);
        CParticlesPlayer::StopParticles(ID(), BI_NONE, true);
    }
}

bool CExplosiveItem::shedule_Needed()
{
    //.	return true;

    return (inherited::shedule_Needed() || CDelayedActionFuse::isActive());
}

void CExplosiveItem::renderable_Render(u32 context_id, IRenderable* root) { inherited::renderable_Render(context_id, root); }

void CExplosiveItem::net_Relcase(CObject* O)
{
    CExplosive::net_Relcase(O);
    inherited::net_Relcase(O);
}
void CExplosiveItem::ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos)
{
    // PKinematics(Visual())->CalculateBones();
}
void CExplosiveItem::GetRayExplosionSourcePos(Fvector& pos) { random_point_in_object_box(pos, this); }