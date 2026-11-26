#pragma once

#include "inventory_item_object.h"
#include "hudsound.h"
#include "script_export_space.h"

class CLAItem;
class CMonsterEffector;

class CTorch : public CInventoryItemObject
{
private:
    typedef CInventoryItemObject inherited;

protected:
    float fBrightness;
    CLAItem* lanim;
    float time2hide;

    u16 guid_bone{};
    shared_str light_trace_bone;

    float m_delta_h;
    Fvector2 m_prev_hp;
    bool m_switched_on;
    ref_light light_render;
    ref_light light_omni;
    ref_glow glow_render;
    Fvector m_focus;
    Fcolor m_color;
    bool m_bind_to_camera;
    Fvector m_camera_torch_offset;
    Fvector m_camera_omni_offset;
    float m_min_target_dist;

private:
    bool useVolumetric{}, useVolumetricForActor{};

    // "Загублений в Зоні": параметри світла з секції предмета (torch_*), поверх [torch_definition] моделі.
    // Так кожен вид ліхтаря має своє світло, хоч модель у всіх одна.
    struct SLightOverride
    {
        bool has_range{}, has_angle{}, has_color{}, has_omni_color{}, has_omni_range{}, has_glow_radius{}, has_volumetric{};
        float range{}, angle{}, omni_range{}, glow_radius{};
        Fcolor color{}, omni_color{};
        shared_str spot_texture, glow_texture, color_animator;
        bool volumetric{};
        float volumetric_intensity{-1.f};
    } m_ovr;

    float m_range{};       // номінальна дальність (без урахування батареї)
    Fcolor m_omni_color{}; // базовий колір розсіяного світла

    // Батарея. Заряд = condition предмета. Розряджається лише в гравця, коли ліхтар увімкнено.
    float m_drain_time{};     // секунд реального часу на повний заряд; 0 - без батареї
    float m_full_power_until{0.5f}; // вище цього заряду світить на повну
    float m_min_power{0.25f};       // яскравість на нулі (частка)
    float m_min_range_k{0.6f};      // дальність на нулі (частка)
    Fvector m_low_tint{1.f, 0.58f, 0.18f}; // множник кольору на слабкій батареї (теплішає)
    float m_flicker_below{0.15f};   // нижче - мерехтіння
    float m_flicker_chance_min{0.03f}, m_flicker_chance_max{0.35f}; // шанс провалу за 0.1 с
    float m_flicker_until{}, m_flicker_power{1.f}, m_next_flicker{};

    bool battery_enabled() const;
    bool actor_owned() const;
    float flicker_factor(float charge);
    void ApplyLight(); // колір/дальність з урахуванням заряду, аніматора й мерехтіння

    // Заміна ліхтаря: якщо ліхтар гравця світив і покинув слот, ліхтар, що став у слот, вмикається сам.
    // Порядок рушія буває різним (спершу старий іде, потім новий стає - або навпаки), тому обидва боки.
    void OnActorTorchLeavesSlot(bool was_on);

public:
    CTorch(void);
    virtual ~CTorch(void);

    virtual void Load(LPCSTR section);
    virtual BOOL net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy();
    virtual void net_Export(CSE_Abstract* E);

    virtual void OnH_A_Chield();
    virtual void OnH_B_Independent(bool just_before_destroy);
    virtual void OnMoveToRuck(EItemPlace prevPlace) override;
    virtual void OnMoveToBelt() override;
    virtual void OnMoveToSlot() override;

    virtual void UpdateCL();

    void Switch();
    void Switch(bool light_on);
    bool torch_active() const;

    virtual bool can_be_attached() const;
    void calc_m_delta_h(float);
    float get_range() const;
    float get_charge() const { return GetCondition(); }
    float get_drain_time() const { return m_drain_time; }

public:
    void SwitchNightVision();
    void SwitchNightVision(bool light_on);
    void UpdateSwitchNightVision();

protected:
    bool m_bNightVisionEnabled{};
    bool m_bNightVisionOn{};

    HUD_SOUND m_NightVisionOnSnd;
    HUD_SOUND m_NightVisionOffSnd;
    HUD_SOUND m_NightVisionIdleSnd;
    HUD_SOUND m_NightVisionBrokenSnd;
    HUD_SOUND sndTurnOn;
    HUD_SOUND sndTurnOff;

    enum EStats
    {
        eTorchActive = (1 << 0),
        eNightVisionActive = (1 << 1),
        eAttached = (1 << 2)
    };

public:
    virtual bool use_parent_ai_locations() const { return (!H_Parent()); }
    virtual void create_physic_shell();
    virtual void activate_physic_shell();
    virtual void setup_physic_shell();

    virtual void afterDetach();
    virtual void renderable_Render(u32 context_id, IRenderable* root) override;

    // alpet: управление светом фонаря
    IRender_Light* GetLight(int target = 0) const;

    void SetAnimation(LPCSTR name);
    void SetBrightness(float brightness);
    void SetColor(const Fcolor& color, int target = 0);
    void SetRGB(float r, float g, float b, int target = 0);
    void SetAngle(float angle, int target = 0);
    void SetRange(float range, int target = 0);
    void SetTexture(LPCSTR texture, int target = 0);
    void SetVirtualSize(float size, int target = 0);

    DECLARE_SCRIPT_REGISTER_FUNCTION
};

add_to_type_list(CTorch)
#undef script_type_list
#define script_type_list save_type_list(CTorch)
