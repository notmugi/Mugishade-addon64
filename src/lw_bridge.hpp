#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

// Read-only wire decoder for the v1.207.1 Dalamud publishers. Offsets below are
// absolute within the named section, including SharedBridge's 256-byte bias.
namespace lw_bridge {
using U = std::uint32_t;
using Tick = std::uint64_t;
struct Page {
    const volatile U *words;
    U u(unsigned off) const { return words[off / 4]; }
    float f(unsigned off) const {
        U v = u(off);
        float n;
        std::memcpy(&n, &v, 4);
        return n;
    }
    Tick tick(unsigned off) const { return *reinterpret_cast<const volatile Tick *>(words + off / 4); }
};
enum Map { Main, Atmos, Capsules, Terrain };
enum Group {
    Header,
    Shadow,
    Scenery,
    Fog,
    Surface,
    Mirror,
    Camera,
    Stack,
    Fluid,
    Budget,
    Caps,
    Ground,
    GiLights,
    Air,
    Steps,
    Water,
    Groups
};
struct Region {
    Map map;
    unsigned magicAt, magic, versionAt, version, seq, tick;
};
constexpr Region regions[] = {
    {Main, 0, 0x42464f44, 4, 3, 8, 40},          {Main, 256, 0x4853574c, 260, 65, 264, 304},
    {Main, 0, 0x42464f44, 4, 3, 128, 0},         {Atmos, 0, 0x5441574c, 4, 1, 8, 16},
    {Atmos, 0, 0x5441574c, 1156, 1, 1152, 1160}, {Atmos, 0, 0x5441574c, 3140, 1, 3136, 3144},
    {Atmos, 0, 0x5441574c, 516, 1, 512, 520},    {Atmos, 0, 0x5441574c, 772, 1, 768, 776},
    {Atmos, 0, 0x5441574c, 4, 1, 808, 848},      {Atmos, 0, 0x5441574c, 4, 1, 1588, 0},
    {Capsules, 0, 0x5043574c, 4, 1, 8, 0},       {Terrain, 0, 0x5254574c, 4, 1, 8, 48},
    {Atmos, 0, 0x5441574c, 2052, 1, 2048, 2056}, {Atmos, 0, 0x5441574c, 4, 1, 3164, 3208},
    {Atmos, 0, 0x5441574c, 4, 1, 1436, 1440},    {Atmos, 0, 0x5441574c, 2884, 1, 2880, 2888}};
// No timestamp on three independent publications: require observed sequence
// movement. A pinned abandoned mapping must never look like a live producer.
struct Progress {
    bool seen = false;
    U seq = 0;
    Tick changed = 0;
};
template <class Sequence, class Read>
bool sample(Page p, Group g, Tick now, Progress &progress, Sequence sequence, Read read) {
    const auto &r = regions[g];
    for (int i = 0; i < 3; ++i) {
        U seq = sequence();
        if (seq & 1)
            continue;
        std::atomic_thread_fence(std::memory_order_acquire);
        bool ok =
            p.u(r.magicAt) == r.magic && p.u(r.versionAt) == r.version && (r.map != Atmos || p.u(4) == 1);
        Tick t = g == Steps ? 0 : r.tick ? p.tick(r.tick) : progress.changed;
        if (!r.tick && progress.seen && seq != progress.seq)
            t = now;
        ok = ok && (g == Steps ? (p.u(r.tick) != 0 && U(U(now) - p.u(r.tick)) <= 1000)
                               : t && t <= now && now - t <= (g == Ground ? 2500 : 1000));
        if (ok)
            read();
        std::atomic_thread_fence(std::memory_order_acq_rel);
        if (seq != sequence())
            continue;
        if (!r.tick)
            progress = {true, seq, t};
        return ok;
    }
    return false;
}
// Values are wire bits; upload with the exact ReShade base type, never convert
// uint tokens via float. Each reader gets a private zeroed destination per try.
struct Field {
    const char *name;
    Group group;
    unsigned rows, length;
    bool integer;
};
#define FLOAT(n, g, w, a) {"mugi_lw_" #n, g, w, a, false}
#define UINTF(n, g, w) {"mugi_lw_" #n, g, w, 0, true}
enum FieldId {
    camera_id,
    cut_id,
    state_id,
    dof_id,
    speaker_id,
    sun_id,
    sun_up_id,
    sky_sun_id,
    sun_uv_id,
    autofocus_id,
    af_state_id,
    wet_id,
    lamp_count_id,
    lamps_id,
    scenery_light_id,
    sphere_count_id,
    spheres_id,
    mist_ground_id,
    fog_wind_id,
    surface_id,
    origin_id,
    look_at_id,
    roof_state_id,
    roof_id,
    zone_id,
    exposure_state_id,
    exposure_id,
    meter_id,
    gpose_focus_id,
    stack_state_id,
    stack_focus_id,
    fluid_player_id,
    disc_count_id,
    discs_id,
    disc_velocity_id,
    budget_state_id,
    budget_actors_id,
    capsule_state_id,
    player_id,
    characters_id,
    capsules_id,
    terrain_window_id,
    terrain_state_id,
    scene_camera_id,
    lamp_target_id,
    aetheryte_count_id,
    aetherytes_id,
    air_id,
    step_count_id,
    steps_id,
    step_ticks_id,
    waves_id, environment_id, fog_direct_hue_id, fog_fill_hue_id
};
constexpr Field fields[] = {FLOAT(camera, Header, 4, 0),
                            UINTF(cut, Header, 1),
                            UINTF(state, Header, 4),
                            FLOAT(dof, Header, 3, 0),
                            FLOAT(speaker, Header, 4, 0),
                            FLOAT(sun, Header, 4, 0),
                            FLOAT(sun_up, Header, 1, 0),
                            FLOAT(sky_sun, Header, 4, 0),
                            FLOAT(sun_uv, Shadow, 3, 0),
                            FLOAT(autofocus, Shadow, 4, 0),
                            UINTF(af_state, Shadow, 2),
                            FLOAT(wet, Shadow, 4, 0),
                            UINTF(lamp_count, Shadow, 1),
                            FLOAT(lamps, Shadow, 4, 16),
                            FLOAT(scenery_light, Scenery, 4, 0),
                            UINTF(sphere_count, Scenery, 1),
                            FLOAT(spheres, Scenery, 4, 32),
                            FLOAT(mist_ground, Fog, 2, 0),
                            FLOAT(fog_wind, Fog, 3, 0),
                            FLOAT(surface, Surface, 4, 0),
                            FLOAT(origin, Surface, 4, 0),
                            FLOAT(look_at, Surface, 4, 0),
                            UINTF(roof_state, Surface, 2),
                            FLOAT(roof, Surface, 4, 3),
                            UINTF(zone, Mirror, 1),
                            UINTF(exposure_state, Camera, 4),
                            FLOAT(exposure, Camera, 4, 0),
                            FLOAT(meter, Camera, 4, 0),
                            FLOAT(gpose_focus, Camera, 4, 0),
                            UINTF(stack_state, Stack, 4),
                            FLOAT(stack_focus, Stack, 2, 0),
                            FLOAT(fluid_player, Fluid, 4, 0),
                            UINTF(disc_count, Fluid, 1),
                            FLOAT(discs, Fluid, 4, 10),
                            FLOAT(disc_velocity, Fluid, 2, 10),
                            UINTF(budget_state, Budget, 4),
                            FLOAT(budget_actors, Budget, 4, 12),
                            UINTF(capsule_state, Caps, 4),
                            FLOAT(player, Caps, 4, 0),
                            FLOAT(characters, Caps, 4, 96),
                            FLOAT(capsules, Caps, 4, 2048),
                            FLOAT(terrain_window, Ground, 4, 0),
                            UINTF(terrain_state, Ground, 3),
                            FLOAT(scene_camera, GiLights, 4, 0),
                            FLOAT(lamp_target, GiLights, 4, 0),
                            UINTF(aetheryte_count, GiLights, 1),
                            FLOAT(aetherytes, GiLights, 4, 7),
                            FLOAT(air, Air, 4, 0),
                            UINTF(step_count, Steps, 1),
                            FLOAT(steps, Steps, 4, 7),
                            {"mugi_lw_step_ticks", Steps, 1, 7, true},
                            FLOAT(waves, Water, 4, 0), {"mugi_xiv_environment",Mirror,3,0,true},FLOAT(fog_direct_hue,Mirror,4,0),FLOAT(fog_fill_hue,Mirror,4,0)};
#undef FLOAT
#undef UINTF
constexpr unsigned count = sizeof(fields) / sizeof(*fields);
inline unsigned size(const Field &f) { return f.rows * (f.length ? f.length : 1); }
inline float clean(float f) { return std::isfinite(f) ? f : 0.f; }
inline float halfSigned(U v) { return float(int(v & 32767) - int(v & 32768)); }
// Mugi Mirror 3160: weather row+1, indoor flag, Eorzean seconds+1. Neither
// an unavailable clock nor an unknown weather row is affirmative evidence.
inline bool mistConditions(U packed) {
    if (packed & 512u) return false;
    const U clock = packed >> 10;
    if (clock && clock <= 86400u && (clock <= 6u*3600 || clock > 18u*3600)) return true;
    switch ((packed & 511u) - 1u) { // Weather sheet, including duplicate instance rows
    case 4: case 7: case 8: case 10: case 15: case 16: case 62: case 64: case 210: return true;
    default: return false;
    }
}
inline void decode(unsigned id, Page p, U *d) {
    const auto &k = fields[id];
    const auto n = size(k);
    std::fill_n(d, n, 0u);
    auto u = [&](unsigned o) { return p.u(o); };
    auto f = [&](unsigned o) { return p.f(o); };
    auto put = [&](unsigned i, float v) {
        v = clean(v);
        std::memcpy(d + i, &v, 4);
    };
    auto copy = [&](unsigned at, unsigned num, unsigned i = 0) {
        for (unsigned j = 0; j < num; ++j)
            put(i + j, f(at + j * 4));
    };
    auto finite = [&](unsigned at, unsigned num) {
        for (unsigned j = 0; j < num; ++j)
            if (!std::isfinite(f(at + j * 4)))
                return false;
        return true;
    };
    auto xyz = [&](unsigned at, bool valid) {
        if (valid && finite(at, 3)) {
            copy(at, 3);
            put(3, 1);
        }
    };
    constexpr unsigned S = 256;
    switch (id) {
    case camera_id:
    case cut_id:
        if (finite(64, 3) && f(64) > .01f && f(64) < 3.1f && f(68) > 0 && f(72) > 0) {
            if (id == cut_id)
                d[0] = u(88);
            else
                xyz(64, true);
        }
        break;
    case state_id:
        d[0] = u(12);
        d[1] = u(16);
        d[2] = u(20);
        d[3] = 1;
        break;
    case dof_id:
        copy(24, 3);
        break;
    case speaker_id:
        if (u(76) == 1 && finite(80, 2)) {
            copy(80, 2);
            put(2, f(92));
            put(3, 1);
        }
        break;
    case sun_id:
    case sun_up_id: {
        float l = f(100) * f(100) + f(104) * f(104) + f(108) * f(108);
        if (u(96) == 1 && l > .9f && l < 1.1f) {
            if (id == sun_id)
                xyz(100, true);
            else
                put(0, f(112));
        }
        break;
    }
    case sky_sun_id: {
        float l = std::sqrt(f(116) * f(116) + f(120) * f(120) + f(124) * f(124));
        if (std::isfinite(l) && l > 0) {
            copy(116, 3);
            put(3, l);
        }
        break;
    }
    case sun_uv_id:
        if ((u(S + 3740) & 1) && finite(S + 3732, 2)) {
            copy(S + 3732, 2);
            put(2, 1);
        }
        break;
    case autofocus_id:
        if (u(S + 3692) & 1)
            copy(S + 3696, 4);
        break;
    case af_state_id:
        d[0] = u(S + 3692);
        d[1] = u(S + 3712);
        break;
    case wet_id: {
        auto w = u(S + 3472);
        if (w & 1) {
            put(0, f(S + 3476));
            put(1, float((w >> 8) & 255) / 255);
            put(2, f(S + 3504));
            put(3, 1);
        }
        break;
    }
    case lamp_count_id:
    case lamps_id: {
        auto num = u(S + 1280);
        if (num <= 16) {
            if (id == lamp_count_id)
                d[0] = num;
            else
                copy(S + 1296, num * 4);
        }
        break;
    }
    case scenery_light_id:
        copy(140, 4);
        break;
    case sphere_count_id:
    case spheres_id: {
        auto num = u(132) >> 8;
        if (num > 32)
            break;
        if (id == sphere_count_id) {
            d[0] = num;
            break;
        }
        for (unsigned i = 0; i < num; ++i) {
            unsigned o = i < 10 ? 176 + 8 * i : S + 3512 + 8 * (i - 10);
            auto a = u(o), b = u(o + 4);
            put(i * 4, f(156) + .125f * halfSigned(a));
            put(i * 4 + 1, f(160) + .125f * halfSigned(a >> 16));
            put(i * 4 + 2, f(164) + .125f * halfSigned(b));
            put(i * 4 + 3, .125f * halfSigned(b >> 16));
        }
        break;
    }
    case mist_ground_id:
        if ((u(112) & 16) && finite(120, 1)) {
            copy(120, 1);
            put(1, 1);
        }
        break;
    case fog_wind_id:
        copy(100, 2);
        put(2, float((u(112) >> 1) & 3));
        break;
    case surface_id:
        copy(1180, 4);
        break;
    case origin_id:
        xyz(1252, u(1248) & 2);
        break;
    case look_at_id:
        xyz(1268, u(1248) & 4);
        break;
    case roof_state_id:
        d[0] = u(1248);
        if (!finite(1200, 12))
            d[0] &= ~1u;
        d[1] = u(1264);
        break;
    case roof_id:
        if ((u(1248) & 1) && finite(1200, 12))
            copy(1200, 12);
        break;
    case fog_direct_hue_id: case fog_fill_hue_id: {
        unsigned at=id==fog_direct_hue_id?3988:4000;
        xyz(at,u(3984)==0x31434c4d && f(at)+f(at+4)+f(at+8)>0); break;
    }
    case environment_id: { // Mugi namespace only: weather row, indoor, valid
        U value=u(3160);d[0]=(value&511)?(value&511)-1:0;d[1]=(value>>9)&1;d[2]=(value&511)!=0;break;}
    case zone_id:
        d[0] = u(3156);
        break;
    case exposure_state_id:
        d[0] = u(528);
        d[1] = u(532);
        d[2] = u(536);
        d[3] = 1;
        break;
    case exposure_id:
        copy(552, 4);
        break;
    case meter_id:
        copy(540, 3);
        put(3, f(568));
        break;
    case gpose_focus_id:
        copy(572, 4);
        break;
    case stack_state_id:
        d[0] = u(784);
        d[1] = u(788);
        d[2] = u(800);
        d[3] = u(804);
        break;
    case stack_focus_id:
        copy(792, 2);
        break;
    case fluid_player_id:
        xyz(828, u(812) & 16);
        break;
    case disc_count_id:
    case discs_id:
    case disc_velocity_id: {
        unsigned num = u(840) & 255;
        if (!(u(812) & 16) || num > 10 || !finite(828, 3))
            break;
        if (id == disc_count_id) {
            d[0] = num;
            break;
        }
        for (unsigned i = 0; i < num; ++i) {
            unsigned o = 1920 + 12 * i;
            auto a = u(o), v = u(o + 4), b = u(o + 8);
            if (id == disc_velocity_id) {
                put(i * 2, halfSigned(v) * .01f);
                put(i * 2 + 1, halfSigned(v >> 16) * .01f);
            } else {
                put(i * 4, f(828) + halfSigned(a) * .01f);
                put(i * 4 + 1, f(832) + halfSigned(b >> 16) * .01f);
                put(i * 4 + 2, f(836) + halfSigned(a >> 16) * .01f);
                put(i * 4 + 3, (b & 65535) * .01f);
            }
        }
        break;
    }
    case budget_state_id:
    case budget_actors_id: {
        auto num = u(1596);
        if (num > 12)
            break;
        if (id == budget_state_id) {
            d[0] = num;
            d[1] = u(1592);
            d[2] = u(1600);
            d[3] = 1;
        } else
            for (unsigned i = 0; i < num; ++i) {
                copy(1608 + 12 * i, 3, i * 4);
                put(i * 4 + 3, float((u(1752 + 4 * (i / 4)) >> (8 * (i % 4))) & 255) * .1f);
            }
        break;
    }
    case capsule_state_id:
    case player_id:
    case characters_id:
    case capsules_id: {
        auto chars = u(12), caps = u(16);
        if (chars > 48 || caps > 1024)
            break;
        if (id == capsule_state_id) {
            d[0] = chars;
            d[1] = caps;
            d[2] = u(20);
            d[3] = 1;
        }
        if (id == player_id)
            xyz(28, u(24) & 1);
        if (id == characters_id)
            copy(64, chars * 8);
        if (id == capsules_id)
            copy(1600, caps * 8);
        break;
    }
    case scene_camera_id:
        xyz(2092, u(2076) & 8);
        break;
    case lamp_target_id:
        copy(2152, 4);
        break;
    case aetheryte_count_id:
    case aetherytes_id: {
        auto num = u(2180);
        if (num <= 7) {
            if (id == aetheryte_count_id)
                d[0] = num;
            else
                copy(2184, 4 * num);
        }
        break;
    }
    case air_id:
        copy(3188, 2);
        put(2, f(3260));
        put(3, float((u(3236) >> 1) & 1));
        break;
    case step_count_id:
    case steps_id:
    case step_ticks_id: {
        auto flags = u(1444), num = flags >> 16;
        if (!(flags & 256) || num > 7)
            break;
        if (id == step_count_id) {
            d[0] = num;
            break;
        }
        for (unsigned i = 0; i < num; ++i) {
            auto o = i < 4 ? 1504 + i * 8 : 2716 + (i - 4) * 8;
            auto a = u(o), b = u(o + 4);
            if (id == step_ticks_id)
                d[i] = b & 65535;
            else {
                put(4 * i, f(1464) + .01f * halfSigned(a));
                put(4 * i + 1, f(1496) + .04f * (int((b >> 16) & 127) - int((b >> 16) & 128)));
                put(4 * i + 2, f(1468) + .01f * halfSigned(a >> 16));
                put(4 * i + 3, float(b >> 24) / 255.f);
            }
        }
        break;
    }
    case waves_id:
        put(0, f(2980));
        put(1, f(2984));
        put(2, f(2988));
        put(3, f(3000));
        break;
    case terrain_window_id:
    case terrain_state_id:
        if (u(12) == 1 && f(24) == 4 && u(28) == 256 && u(36) <= 65536 && u(40) <= 1) {
            if (id == terrain_window_id) {
                put(0, float(std::int32_t(u(16))));
                put(1, float(std::int32_t(u(20))));
                put(2, f(24));
                put(3, 1);
            } else {
                d[0] = u(32);
                d[1] = u(36);
                d[2] = u(40);
            }
        }
        break;
    }
}
#ifdef _WIN32
class Mapping {
    const volatile U *view = nullptr;
    Tick retry = 0;
    bool extended=false;

  public:
    bool hasRoofBytes() const {return extended;}
    Mapping() = default;
    Mapping(const Mapping &) = delete;
    ~Mapping() { reset(); }
    void reset(Tick until = 0) {
        if (view)
            UnmapViewOfFile(const_cast<const U *>(view));
        view = nullptr; extended=false;
        retry = until;
    }
    Page open(Map m, Tick now, bool own = false) {
        static constexpr const wchar_t *names[] = {
            L"Local\\FFXIVDofBridge.v1", L"Local\\Lightwarden.Atmos.v1", L"Local\\Lightwarden.Capsules.v1",
            L"Local\\Lightwarden.MistTerrain.v1"};
        static constexpr unsigned bytes[] = {4096, 4096, 65536, 64 + 256 * 256 * 8};
        if (!view && now >= retry) {
            static constexpr const wchar_t *ours[] = {L"Local\\MugiXIV.Camera.v1",L"Local\\MugiXIV.Atmos.v1",L"Local\\MugiXIV.Capsules.v1",L"Local\\MugiXIV.Ground.v1"};
            auto name = own ? ours[m] : names[m];
            if (!name) return {};
            if (auto h = OpenFileMappingW(FILE_MAP_READ, FALSE, name)) {
                if(own&&m==Terrain){view=static_cast<const U *>(MapViewOfFile(h,FILE_MAP_READ,0,0,bytes[m]+65536));extended=view!=nullptr;}
                if(!view)view = static_cast<const U *>(MapViewOfFile(h, FILE_MAP_READ, 0, 0, bytes[m]));
                CloseHandle(h);
            }
            if (!view)
                retry = now + 500;
        }
        return {view};
    }
};
#endif
} // namespace lw_bridge
