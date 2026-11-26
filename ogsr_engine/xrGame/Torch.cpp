#include "stdafx.h"
#include "torch.h"
#include "entity.h"
#include "actor.h"
#include "../xr_3da/LightAnimLibrary.h"
#include "PhysicsShell.h"
#include "xrserver_objects_alife_items.h"
#include "ai_sounds.h"

#include "HUDManager.h"
#include "level.h"
#include "../Include/xrRender/Kinematics.h"
#include "../xr_3da/camerabase.h"
#include "inventory.h"
#include "game_base_space.h"

#include "UIGameCustom.h"
#include "actorEffector.h"
#include "CustomOutfit.h"
#include "HUDTarget.h"

static const float TIME_2_HIDE = 5.f;
static const float TORCH_INERTION_CLAMP = PI_DIV_6;
static const float TORCH_INERTION_SPEED_MAX = 7.5f;
static const float TORCH_INERTION_SPEED_MIN = 0.5f;
static Fvector TORCH_OFFSET = {-0.2f, +0.1f, -0.3f};
static const Fvector OMNI_OFFSET = {-0.2f, +0.1f, -0.1f};
static const float OPTIMIZATION_DISTANCE = 100.f;

static bool stalker_use_dynamic_lights = false;

extern ENGINE_API int g_current_renderer;

CTorch::CTorch(void)
{
    light_render = ::Render->light_create();
    light_render->set_type(IRender_Light::SPOT);
    light_render->set_shadow(true);
    light_render->set_moveable(true);
    light_omni = ::Render->light_create();
    light_omni->set_type(IRender_Light::POINT);
    light_omni->set_shadow(false);
    light_omni->set_moveable(true);

    m_switched_on = false;
    glow_render = ::Render->glow_create();
    lanim = 0;
    time2hide = 0;
    fBrightness = 1.f;

    /*m_NightVisionRechargeTime	= 6.f;
    m_NightVisionRechargeTimeMin= 2.f;
    m_NightVisionDischargeTime	= 10.f;
    m_NightVisionChargeTime		= 0.f;*/

    m_prev_hp.set(0, 0);
    m_delta_h = 0;

    // Disabling shift by x and z axes for 1st render,
    // because we don't have dynamic lighting in it.
    if (g_current_renderer == 1)
    {
        TORCH_OFFSET.x = 0;
        TORCH_OFFSET.z = 0;
    }

    m_bind_to_camera = false;
    m_camera_torch_offset = TORCH_OFFSET;
    m_camera_omni_offset = OMNI_OFFSET;
    m_min_target_dist = 0.5f;
}

CTorch::~CTorch(void)
{
    light_render.destroy();
    light_omni.destroy();
    glow_render.destroy();
    HUD_SOUND::DestroySound(m_NightVisionOnSnd);
    HUD_SOUND::DestroySound(m_NightVisionOffSnd);
    HUD_SOUND::DestroySound(m_NightVisionIdleSnd);
    HUD_SOUND::DestroySound(m_NightVisionBrokenSnd);
    HUD_SOUND::DestroySound(sndTurnOn);
    HUD_SOUND::DestroySound(sndTurnOff);
}

void CTorch::Load(LPCSTR section)
{
    inherited::Load(section);
    light_trace_bone = pSettings->r_string(section, "light_trace_bone");

    if (pSettings->line_exist(section, "snd_turn_on"))
        HUD_SOUND::LoadSound(section, "snd_turn_on", sndTurnOn, SOUND_TYPE_ITEM_USING);
    if (pSettings->line_exist(section, "snd_turn_off"))
        HUD_SOUND::LoadSound(section, "snd_turn_off", sndTurnOff, SOUND_TYPE_ITEM_USING);

    m_bNightVisionEnabled = !!pSettings->r_bool(section, "night_vision");
    if (m_bNightVisionEnabled)
    {
        HUD_SOUND::LoadSound(section, "snd_night_vision_on", m_NightVisionOnSnd, SOUND_TYPE_ITEM_USING);
        HUD_SOUND::LoadSound(section, "snd_night_vision_off", m_NightVisionOffSnd, SOUND_TYPE_ITEM_USING);
        HUD_SOUND::LoadSound(section, "snd_night_vision_idle", m_NightVisionIdleSnd, SOUND_TYPE_ITEM_USING);
        HUD_SOUND::LoadSound(section, "snd_night_vision_broken", m_NightVisionBrokenSnd, SOUND_TYPE_ITEM_USING);
    }

    m_bind_to_camera = READ_IF_EXISTS(pSettings, r_bool, section, "bind_to_camera", false);
    m_camera_torch_offset = READ_IF_EXISTS(pSettings, r_fvector3, section, "camera_torch_offset", TORCH_OFFSET);
    m_camera_omni_offset = READ_IF_EXISTS(pSettings, r_fvector3, section, "camera_omni_offset", OMNI_OFFSET);
    m_min_target_dist = READ_IF_EXISTS(pSettings, r_float, section, "camera_min_target_dist", m_min_target_dist);

    // "Загублений в Зоні": світло виду ліхтаря (усе необов'язкове, інакше - з моделі)
    auto read_color = [&](LPCSTR key, Fcolor& c) {
        if (!pSettings->line_exist(section, key))
            return false;
        LPCSTR v = pSettings->r_string(section, key);
        string64 tmp;
        const u32 n = _GetItemCount(v);
        c.set(1.f, 1.f, 1.f, 1.f);
        if (n > 0) c.r = (float)atof(_GetItem(v, 0, tmp));
        if (n > 1) c.g = (float)atof(_GetItem(v, 1, tmp));
        if (n > 2) c.b = (float)atof(_GetItem(v, 2, tmp));
        return true;
    };
    auto read_float = [&](LPCSTR key, float& f) {
        if (!pSettings->line_exist(section, key))
            return false;
        f = pSettings->r_float(section, key);
        return true;
    };
    auto read_str = [&](LPCSTR key, shared_str& str) {
        if (pSettings->line_exist(section, key))
            str = pSettings->r_string(section, key);
    };

    m_ovr.has_range = read_float("torch_range", m_ovr.range);
    m_ovr.has_angle = read_float("torch_angle", m_ovr.angle);
    m_ovr.has_color = read_color("torch_color", m_ovr.color);
    m_ovr.has_omni_color = read_color("torch_omni_color", m_ovr.omni_color);
    m_ovr.has_omni_range = read_float("torch_omni_range", m_ovr.omni_range);
    m_ovr.has_glow_radius = read_float("torch_glow_radius", m_ovr.glow_radius);
    read_str("torch_spot_texture", m_ovr.spot_texture);
    read_str("torch_glow_texture", m_ovr.glow_texture);
    read_str("torch_color_animator", m_ovr.color_animator);
    if (pSettings->line_exist(section, "torch_volumetric"))
    {
        m_ovr.has_volumetric = true;
        m_ovr.volumetric = !!pSettings->r_bool(section, "torch_volumetric");
    }
    read_float("torch_volumetric_intensity", m_ovr.volumetric_intensity);

    // батарея
    m_drain_time = READ_IF_EXISTS(pSettings, r_float, section, "torch_drain_time", 0.f);
    m_full_power_until = READ_IF_EXISTS(pSettings, r_float, section, "torch_full_power_until", m_full_power_until);
    m_min_power = READ_IF_EXISTS(pSettings, r_float, section, "torch_min_power", m_min_power);
    m_min_range_k = READ_IF_EXISTS(pSettings, r_float, section, "torch_min_range", m_min_range_k);
    m_low_tint = READ_IF_EXISTS(pSettings, r_fvector3, section, "torch_low_tint", m_low_tint);
    m_flicker_below = READ_IF_EXISTS(pSettings, r_float, section, "torch_flicker_below", m_flicker_below);
    m_flicker_chance_min = READ_IF_EXISTS(pSettings, r_float, section, "torch_flicker_chance_min", m_flicker_chance_min);
    m_flicker_chance_max = READ_IF_EXISTS(pSettings, r_float, section, "torch_flicker_chance_max", m_flicker_chance_max);
    clamp(m_full_power_until, 0.f, 1.f);
    clamp(m_min_power, 0.f, 1.f);
    clamp(m_min_range_k, 0.f, 1.f);
}

bool CTorch::battery_enabled() const { return m_drain_time > 0.f; }

bool CTorch::actor_owned() const { return smart_cast<const CActor*>(H_Parent()) != nullptr; }

float CTorch::flicker_factor(float charge)
{
    if (charge >= m_flicker_below || m_flicker_below <= 0.f)
        return 1.f;

    const float now = Device.fTimeGlobal;
    if (now < m_flicker_until)
        return m_flicker_power;

    if (now >= m_next_flicker)
    {
        m_next_flicker = now + 0.1f;
        const float k = 1.f - charge / m_flicker_below; // 0 на порозі, 1 на нулі
        if (::Random.randF() < m_flicker_chance_min + (m_flicker_chance_max - m_flicker_chance_min) * k)
        {
            m_flicker_until = now + ::Random.randF(0.04f, 0.18f);
            m_flicker_power = ::Random.randF(0.f, 0.35f);
            return m_flicker_power;
        }
    }
    return 1.f;
}

void CTorch::ApplyLight()
{
    Fcolor base = m_color;
    if (lanim)
    {
        int frame;
        // возвращает в формате BGR
        const u32 clr = lanim->CalculateBGR(Device.fTimeGlobal, frame);
        base.set((float)color_get_B(clr) / 255.f, (float)color_get_G(clr) / 255.f, (float)color_get_R(clr) / 255.f, 1.f);
        base.mul_rgb(fBrightness);
    }

    float k = 1.f; // 1 - повна сила, 0 - батарея на нулі
    float flick = 1.f;
    if (battery_enabled() && actor_owned())
    {
        const float charge = GetCondition();
        if (charge < m_full_power_until)
            k = m_full_power_until > 0.f ? charge / m_full_power_until : 0.f;
        flick = flicker_factor(charge);
    }

    const float power = (m_min_power + (1.f - m_min_power) * k) * flick;
    const float warm = 1.f - k;
    auto tint = [&](const Fcolor& c) {
        Fcolor r;
        r.set(c.r * (1.f + (m_low_tint.x - 1.f) * warm) * power, c.g * (1.f + (m_low_tint.y - 1.f) * warm) * power,
              c.b * (1.f + (m_low_tint.z - 1.f) * warm) * power, c.a);
        return r;
    };

    const Fcolor main = tint(base);
    light_render->set_color(main);
    glow_render->set_color(main);
    light_omni->set_color(lanim ? main : tint(m_omni_color));

    const float range = m_range * (m_min_range_k + (1.f - m_min_range_k) * k);
    if (!fsimilar(range, light_render->get_range(), 0.01f))
        light_render->set_range(range);
}

// "Загублений в Зоні": ПНВ більше не в ліхтарі - він у шоломі або костюмі з вбудованим шоломом
// (CActor::SwitchNightVision). Методи лишаються для скриптів (enable_nvd / switch_nvd).
void CTorch::SwitchNightVision()
{
    if (auto* pA = smart_cast<CActor*>(H_Parent()))
        pA->SwitchNightVision();
}

void CTorch::SwitchNightVision(bool vision_on)
{
    if (auto* pA = smart_cast<CActor*>(H_Parent()))
        pA->SwitchNightVision(vision_on);
}

void CTorch::UpdateSwitchNightVision() {}

void CTorch::Switch()
{
    bool bActive = !m_switched_on;
    Switch(bActive);
}

void CTorch::Switch(bool light_on)
{
    // "Загублений в Зоні": у гравця ліхтар світить лише зі слота і лише з зарядом
    bool refused = false;
    if (light_on && !m_switched_on && actor_owned())
    {
        if (battery_enabled() && GetCondition() <= 0.f)
            refused = true;
        else if (m_pCurrentInventory && m_eItemPlace != eItemPlaceSlot)
            refused = true;
    }
    if (refused)
    {
        // клацання кнопкою без світла
        if (auto pActor = smart_cast<CActor*>(H_Parent()); pActor && pActor->g_Alive() && !sndTurnOn.sounds.empty())
            HUD_SOUND::PlaySound(sndTurnOn, pActor->Position(), pActor, !!pActor->HUDview());
        return;
    }

    if (auto pActor = smart_cast<CActor*>(H_Parent()); pActor && pActor->g_Alive())
    {
        if (light_on && !m_switched_on)
        {
            if (!sndTurnOn.sounds.empty())
                HUD_SOUND::PlaySound(sndTurnOn, pActor->Position(), pActor, !!pActor->HUDview());
        }
        else if (!light_on && m_switched_on)
        {
            if (!sndTurnOff.sounds.empty())
                HUD_SOUND::PlaySound(sndTurnOff, pActor->Position(), pActor, !!pActor->HUDview());
        }
    }

    m_switched_on = light_on;
    if (light_on)
        ApplyLight(); // одразу правильні колір і дальність, без кадру з повним світлом
    light_render->set_active(light_on);
    light_omni->set_active(light_on);
    glow_render->set_active(light_on);

    if (*light_trace_bone)
    {
        IKinematics* pVisual = smart_cast<IKinematics*>(Visual());
        VERIFY(pVisual);
        u16 bi = pVisual->LL_BoneID(light_trace_bone);

        pVisual->LL_SetBoneVisible(bi, light_on, TRUE);
        pVisual->CalculateBones(TRUE);
    }
}

bool CTorch::torch_active() const { return (m_switched_on); }

BOOL CTorch::net_Spawn(CSE_Abstract* DC)
{
    auto torch = smart_cast<CSE_ALifeItemTorch*>(DC);
    R_ASSERT(torch);
    cNameVisual_set(torch->get_visual());

    R_ASSERT(!CFORM());
    R_ASSERT(smart_cast<IKinematics*>(Visual()));
    collidable.model = xr_new<CCF_Skeleton>(this);

    if (!inherited::net_Spawn(DC))
        return (FALSE);

    constexpr bool b_r2 = true;

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    CInifile* pUserData = K->LL_UserData();
    R_ASSERT3(pUserData, "Empty Torch user data!", torch->get_visual());
    lanim = LALib.FindItem(m_ovr.color_animator.size() ? m_ovr.color_animator.c_str() : pUserData->r_string("torch_definition", "color_animator"));
    guid_bone = K->LL_BoneID(pUserData->r_string("torch_definition", "guide_bone"));
    VERIFY(guid_bone != BI_NONE);

    m_color = m_ovr.has_color ? m_ovr.color : pUserData->r_fcolor("torch_definition", b_r2 ? "color_r2" : "color");
    fBrightness = m_color.intensity();
    float range = m_ovr.has_range ? m_ovr.range : pUserData->r_float("torch_definition", (b_r2) ? "range_r2" : "range");
    m_range = range;
    light_render->set_color(m_color);
    light_render->set_range(range);

    if (b_r2)
    {
        useVolumetric = m_ovr.has_volumetric ? m_ovr.volumetric : READ_IF_EXISTS(pUserData, r_bool, "torch_definition", "volumetric_enabled", false);
        useVolumetricForActor = READ_IF_EXISTS(pUserData, r_bool, "torch_definition", "volumetric_for_actor", false);
        light_render->set_volumetric(useVolumetric);
        if (useVolumetric)
        {
            float volQuality = READ_IF_EXISTS(pUserData, r_float, "torch_definition", "volumetric_quality", 1.0f);
            volQuality = std::clamp(volQuality, 0.f, 1.f);
            light_render->set_volumetric_quality(volQuality);

            float volIntensity = m_ovr.volumetric_intensity >= 0.f ? m_ovr.volumetric_intensity :
                                                                     READ_IF_EXISTS(pUserData, r_float, "torch_definition", "volumetric_intensity", 0.15f);
            volIntensity = std::clamp(volIntensity, 0.f, 10.f);
            light_render->set_volumetric_intensity(volIntensity);

            float volDistance = READ_IF_EXISTS(pUserData, r_float, "torch_definition", "volumetric_distance", 0.45f);
            volDistance = std::clamp(volDistance, 0.f, 1.f);
            light_render->set_volumetric_distance(volDistance);
        }
    }

    Fcolor clr_o = m_ovr.has_omni_color ? m_ovr.omni_color : pUserData->r_fcolor("torch_definition", (b_r2) ? "omni_color_r2" : "omni_color");
    float range_o = m_ovr.has_omni_range ? m_ovr.omni_range : pUserData->r_float("torch_definition", (b_r2) ? "omni_range_r2" : "omni_range");
    m_omni_color = clr_o;
    light_omni->set_color(clr_o);
    light_omni->set_range(range_o);

    light_render->set_cone(deg2rad(m_ovr.has_angle ? m_ovr.angle : pUserData->r_float("torch_definition", "spot_angle")));
    light_render->set_texture(m_ovr.spot_texture.size() ? m_ovr.spot_texture.c_str() : pUserData->r_string("torch_definition", "spot_texture"));

    glow_render->set_texture(m_ovr.glow_texture.size() ? m_ovr.glow_texture.c_str() : pUserData->r_string("torch_definition", "glow_texture"));
    glow_render->set_color(m_color);
    glow_render->set_radius(m_ovr.has_glow_radius ? m_ovr.glow_radius : pUserData->r_float("torch_definition", "glow_radius"));

    //включить/выключить фонарик
    Switch(torch->m_active);
    VERIFY(!torch->m_active || (torch->ID_Parent != 0xffff));

    m_bNightVisionOn = torch->m_nightvision_active;

    calc_m_delta_h(range);

    return (TRUE);
}

void CTorch::net_Destroy()
{
    Switch(false);

    inherited::net_Destroy();
}

void CTorch::OnH_A_Chield()
{
    inherited::OnH_A_Chield();
    m_focus.set(Position());
}

void CTorch::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);
    time2hide = TIME_2_HIDE;

    // "Загублений в Зоні": викинутий ліхтар не світить
    const bool was_on = m_switched_on;
    Switch(false);
    if (!just_before_destroy)
        OnActorTorchLeavesSlot(was_on);

    HUD_SOUND::StopSound(m_NightVisionOnSnd);
    HUD_SOUND::StopSound(m_NightVisionOffSnd);
    HUD_SOUND::StopSound(m_NightVisionIdleSnd);
    HUD_SOUND::StopSound(sndTurnOn);
    HUD_SOUND::StopSound(sndTurnOff);

    // m_NightVisionChargeTime		= m_NightVisionRechargeTime;
}

// "Загублений в Зоні": ліхтар гравця в рюкзаку чи на поясі не світить (зокрема після заміни в слоті).
// НПС тримають ліхтар у рюкзаку і світять ним - їх не чіпаємо.
static u32 s_actor_torch_left_on_time{}; // коли світний ліхтар гравця покинув слот (0 - ні)
static constexpr u32 TORCH_SWAP_WINDOW_MS = 1500;

void CTorch::OnActorTorchLeavesSlot(bool was_on)
{
    if (!was_on)
        return;
    auto actor = smart_cast<CActor*>(H_Parent());
    if (!actor)
        return;
    // новий ліхтар уже в слоті (рушій поставив його раніше, ніж прибрав цей)
    if (auto other = smart_cast<CTorch*>(actor->inventory().ItemFromSlot(TORCH_SLOT)); other && other != this)
    {
        if (!other->m_switched_on)
            other->Switch(true);
        s_actor_torch_left_on_time = 0;
        return;
    }
    s_actor_torch_left_on_time = std::max(Device.dwTimeGlobal, 1u);
}

void CTorch::OnMoveToSlot()
{
    inherited::OnMoveToSlot();
    if (!actor_owned() || !s_actor_torch_left_on_time)
        return;
    if (Device.dwTimeGlobal - s_actor_torch_left_on_time <= TORCH_SWAP_WINDOW_MS && !m_switched_on)
        Switch(true); // без заряду не ввімкнеться (лише клацне)
    s_actor_torch_left_on_time = 0;
}

void CTorch::OnMoveToRuck(EItemPlace prevPlace)
{
    inherited::OnMoveToRuck(prevPlace);
    if (actor_owned())
    {
        const bool was_on = m_switched_on;
        Switch(false);
        if (prevPlace == eItemPlaceSlot)
            OnActorTorchLeavesSlot(was_on);
    }
}

void CTorch::OnMoveToBelt()
{
    inherited::OnMoveToBelt();
    if (actor_owned())
    {
        const bool was_on = m_switched_on;
        Switch(false);
        OnActorTorchLeavesSlot(was_on);
    }
}

void CTorch::UpdateCL()
{
    inherited::UpdateCL();

    UpdateSwitchNightVision();

    if (!m_switched_on)
        return;

    CActor* actor = smart_cast<CActor*>(H_Parent());

    // "Загублений в Зоні": розряд батареї (лише в живого гравця)
    if (actor && actor->g_Alive() && battery_enabled())
    {
        ChangeCondition(-Device.fTimeDelta / m_drain_time);
        if (GetCondition() <= 0.f)
        {
            Switch(false);
            return;
        }
    }

#pragma todo("Simp: Добавить отдельную команду/настройку?")
    //light_render->set_shadow(actor || !Core.Features.test(xrCore::Feature::npc_simplified_shooting));

    if (useVolumetric)
    {
        if (actor)
            light_render->set_volumetric(useVolumetricForActor);
        else
            light_render->set_volumetric(psActorFlags.test(AF_AI_VOLUMETRIC_LIGHTS));
    }

    CBoneInstance& BI = smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(guid_bone);
    Fmatrix M;

    if (H_Parent())
    {
        // if (actor)
        // {
// todo("переделать под новый рендер!")
            // light_render->set_actor_torch(true);
        // }

        if (H_Parent()->XFORM().c.distance_to_sqr(Device.vCameraPosition) < _sqr(OPTIMIZATION_DISTANCE))
        {
            // near camera

            smart_cast<IKinematics*>(H_Parent()->Visual())->CalculateBones(TRUE);

            M.mul_43(XFORM(), BI.mTransform);
        }
        else
        {
            // approximately the same
            M = H_Parent()->XFORM();
            H_Parent()->Center(M.c);
            M.c.y += H_Parent()->Radius() * 2.f / 3.f;
        }

        if (actor && actor->g_Alive())
        {
            if (actor->active_cam() == eacLookAt)
            {
                m_prev_hp.x =
                    angle_inertion_var(m_prev_hp.x, -actor->cam_Active()->yaw, TORCH_INERTION_SPEED_MIN, TORCH_INERTION_SPEED_MAX, TORCH_INERTION_CLAMP, Device.fTimeDelta);
                m_prev_hp.y =
                    angle_inertion_var(m_prev_hp.y, -actor->cam_Active()->pitch, TORCH_INERTION_SPEED_MIN, TORCH_INERTION_SPEED_MAX, TORCH_INERTION_CLAMP, Device.fTimeDelta);
            }
            else
            {
                m_prev_hp.x =
                    angle_inertion_var(m_prev_hp.x, -actor->cam_FirstEye()->yaw, TORCH_INERTION_SPEED_MIN, TORCH_INERTION_SPEED_MAX, TORCH_INERTION_CLAMP, Device.fTimeDelta);
                m_prev_hp.y =
                    angle_inertion_var(m_prev_hp.y, -actor->cam_FirstEye()->pitch, TORCH_INERTION_SPEED_MIN, TORCH_INERTION_SPEED_MAX, TORCH_INERTION_CLAMP, Device.fTimeDelta);
            }

            Fvector dir, pos, right, up;
            if (m_bind_to_camera && actor->active_cam() == eacFirstEye)
            {
                float target_dist = HUD().GetTarget()->GetRealDist();
                if (m_min_target_dist > 0.f && target_dist >= 0.f && target_dist < m_min_target_dist)
                    target_dist = m_min_target_dist - target_dist;
                else
                    target_dist = 0.f;

                dir = actor->Cameras().Direction();
                Fvector::generate_orthonormal_basis_normalized(dir, up, right);
                pos = actor->Cameras().Position();
                Fvector offset = pos;
                offset.mad(right, m_camera_torch_offset.x);
                offset.mad(up, m_camera_torch_offset.y);
                offset.mad(dir, m_camera_torch_offset.z - target_dist);
                light_render->set_position(offset);
                offset = pos;
                offset.mad(right, m_camera_omni_offset.x);
                offset.mad(up, m_camera_omni_offset.y);
                offset.mad(dir, m_camera_omni_offset.z - target_dist);
                light_omni->set_position(offset);
            }
            else
            {
                dir.setHP(m_prev_hp.x + m_delta_h, m_prev_hp.y);
                Fvector::generate_orthonormal_basis_normalized(dir, up, right);
                pos = M.c;
                Fvector offset = pos;
                offset.mad(M.i, TORCH_OFFSET.x);
                offset.mad(M.j, TORCH_OFFSET.y);
                offset.mad(M.k, TORCH_OFFSET.z);
                light_render->set_position(offset);
                offset = pos;
                offset.mad(M.i, OMNI_OFFSET.x);
                offset.mad(M.j, OMNI_OFFSET.y);
                offset.mad(M.k, OMNI_OFFSET.z);
                light_omni->set_position(offset);
            }

			glow_render->set_position( pos );

			light_render->set_rotation( dir, right );
			light_omni->set_rotation( dir, right );
			glow_render->set_direction( dir );
		}// if(actor)
		else 
		{
			light_render->set_position	(M.c);
			light_render->set_rotation	(M.k,M.i);

            Fvector offset = M.c;
            offset.mad(M.i, OMNI_OFFSET.x);
            offset.mad(M.j, OMNI_OFFSET.y);
            offset.mad(M.k, OMNI_OFFSET.z);
            light_omni->set_position(M.c);
            light_omni->set_rotation(M.k, M.i);

            glow_render->set_position(M.c);
            glow_render->set_direction(M.k);
        }
    }
    else
    {
// todo("переделать под новый рендер!")
        // light_render->set_actor_torch(false);
        if (getVisible() && m_pPhysicsShell)
        {
            M.mul(XFORM(), BI.mTransform);

            //. what should we do in case when
            // light_render is not active at this moment,
            // but m_switched_on is true?
            //			light_render->set_rotation	(M.k,M.i);
            //			light_render->set_position	(M.c);
            //			glow_render->set_position	(M.c);
            //			glow_render->set_direction	(M.k);
            //
            //			time2hide					-= Device.fTimeDelta;
            //			if (time2hide<0)
            {
                m_switched_on = false;
                light_render->set_active(false);
                light_omni->set_active(false);
                glow_render->set_active(false);
            }
        } // if (getVisible() && m_pPhysicsShell)
    }

    if (!m_switched_on)
        return;

    // аніматор кольору, заряд батареї, мерехтіння
    ApplyLight();
}

void CTorch::create_physic_shell() { CPhysicsShellHolder::create_physic_shell(); }

void CTorch::activate_physic_shell() { CPhysicsShellHolder::activate_physic_shell(); }

void CTorch::setup_physic_shell() { CPhysicsShellHolder::setup_physic_shell(); }

void CTorch::net_Export(CSE_Abstract* E)
{
    inherited::net_Export(E);
    CSE_ALifeItemTorch* torch = smart_cast<CSE_ALifeItemTorch*>(E);
    torch->m_active = m_switched_on;
    torch->m_nightvision_active = m_bNightVisionOn;
    const CActor* pA = smart_cast<const CActor*>(H_Parent());
    torch->m_attached = (pA && pA->attached(this));
}

bool CTorch::can_be_attached() const
{
    //	if( !inherited::can_be_attached() ) return false;

    const CActor* pA = smart_cast<const CActor*>(H_Parent());
    if (pA)
    {
        //		if(pA->inventory().Get(ID(), false))
        if ((const CTorch*)smart_cast<CTorch*>(pA->inventory().m_slots[GetSlot()].m_pIItem) == this)
            return true;
        else
            return false;
    }
    return true;
}
void CTorch::afterDetach()
{
    inherited::afterDetach();
    Switch(false);
}
void CTorch::renderable_Render(u32 context_id, IRenderable* root) { inherited::renderable_Render(context_id, root); }

void CTorch::calc_m_delta_h(float range)
{
    // TORCH_OFFSET.x = 0 на R1 - тоді промінь іде прямо
    m_delta_h = fis_zero(TORCH_OFFSET.x) ? 0.f : PI_DIV_2 - atan((range * 0.5f) / _abs(TORCH_OFFSET.x));
}

float CTorch::get_range() const { return light_render->get_range(); }
