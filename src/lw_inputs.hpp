#pragma once
// ReShade adapter. Only subscribed fields are decoded and uploaded; each group
// is coherent across *all* effects and techniques for a presented frame.
struct LightwardenInputs {
    using U = lw_bridge::U;
    using Tick = lw_bridge::Tick;
    struct Input {
        unsigned id;
        std::vector<U> bits;
        std::vector<float> floats;
        std::vector<effect_uniform_variable> handles;
    };
    std::vector<Input> inputs[lw_bridge::Groups];
    lw_bridge::Mapping maps[4], mugi[4];
    bool gridOwn=false, fromMugi[lw_bridge::Groups]{}, live[lw_bridge::Groups]{};
    lw_bridge::Progress progress[lw_bridge::Groups]{};
    Tick unusedSince[4]{};
    bool pending = true, mistAllowed = false;
    static constexpr const char *terrainName = "MUGI_LW_TERRAIN";
    bool terrainWanted = false, spellWanted=false;
    SpellCapture::Key spellKey{}; SpellCapture::Filter spellFilter{};float spellPlayer[4]{}, actionEnds[16][4]{};U actionCount=0;
    U terrainSeq = 0;
    std::vector<float> heights;
    ComPtr<ID3D11ShaderResourceView> terrain;
    void release(effect_runtime *r) {
        if (terrain)
            r->update_texture_bindings(terrainName, {}, {});
        terrain.Reset();
    }
    void reset() {
        for (auto &m : mugi) m.reset();
        for (auto &m : maps)
            m.reset();
        for (auto &v : inputs)
            v.clear();
        for (auto &p : progress)
            p = {};
        for (auto &t : unusedSince)
            t = 0;
        std::fill_n(live,lw_bridge::Groups,false);pending = true; mistAllowed = false;
        terrainWanted = spellWanted = false;spellKey={};spellFilter={};
    }
    void subscribe(effect_runtime *r, effect_uniform_variable u, const char *name) {
        using namespace lw_bridge;
        for (unsigned i = 0; i < count; ++i) {
            auto &f = fields[i];
            if (strcmp(name, f.name))
                continue;
            format type;
            U rows, cols, len;
            r->get_uniform_variable_type(u, &type, &rows, &cols, &len);
            if (type != (f.integer ? format::r32_uint : format::r32_float) || rows != f.rows || cols != 1 ||
                len != f.length)
                return;
            if (i == terrain_window_id)
                terrainWanted = true;
            auto &v = inputs[f.group];
            auto it = std::find_if(v.begin(), v.end(), [&](const Input &x) { return x.id == i; });
            if (it == v.end()) {
                v.push_back({i, std::vector<U>(size(f)), std::vector<float>(f.integer ? 0 : size(f)), {}});
                it = std::prev(v.end());
            }
            it->handles.push_back(u);
            return;
        }
    }
    void publish(effect_runtime *r, command_list *cmd) {
        using namespace lw_bridge;
        if (!pending)
            return;
        pending = false; mistAllowed = false;spellKey={};spellFilter={};std::fill_n(spellPlayer,4,0.f);actionCount=0;
        bool wanted[4]{}, alive[4]{};
        auto now = GetTickCount64();
        for (unsigned j = 0; j < Groups; ++j) {
            auto g = lw_bridge::Group(j);
            auto &v = inputs[j];
            bool grid = g == Ground && terrainWanted;
            if (v.empty() && !grid && !(spellWanted && (g==Mirror || g==Surface || g==Scenery || g==Fluid)))
                continue;
            auto &region = regions[j];
            auto m = region.map;
            wanted[m] = true;
            bool own = g==Header || g==Fog || g==Surface || g==Mirror || g==Fluid || g==Ground || g==Caps || g==Scenery || g==Shadow || g==GiLights;
            auto page = own ? mugi[m].open(m,now,true) : Page{};
            auto tickAt=g==Caps?48:g==Scenery?168:region.tick;
            const Tick stamp=page.words?page.tick(tickAt):0;now=GetTickCount64();
            own = page.words && page.u(region.magicAt)==region.magic && page.u(region.versionAt)==region.version && stamp && stamp<=now && now-stamp<=(grid?2500:1000);
            if (!own) { if(page.words && (!page.u(0) || (now>=stamp && now-stamp>2500))) mugi[m].reset(now+500); page=maps[m].open(m,now); }
            U seq = 0;
            bool newGrid = false, validGrid = false, mist = false;
            bool ok = page.words && sample(
                                        page, g, now, progress[j], [&] { return page.u(region.seq); },
                                        [&] {
                                            if (g == Mirror && own) mist = mistConditions(page.u(3160));
                                            if(spellWanted && own){
                                                if(g==Surface)spellKey.cut=page.u(1264);
                                                if(g==Mirror)spellKey.zone=page.u(3156);
                                                if(g==Fluid){U bits[4];decode(fluid_player_id,page,bits);memcpy(spellPlayer,bits,sizeof bits);actionCount=0;
                                                    auto n=page.u(3836);if(page.u(3832)==0x31584641 && n<=8){for(U i=0;i<n;++i){bool finite=true;for(U j=0;j<2;j++)for(U a=0;a<3;a++){float v=page.f(3840+32*i+16*j+4*a);finite &= std::isfinite(v)&&std::abs(v)<1e6f;actionEnds[2*actionCount+j][a]=v;}if(finite)++actionCount;}}}
                                                if(g==Scenery){U bits[128];decode(spheres_id,page,bits);memcpy(spellFilter.spheres,bits,sizeof bits);}
                                            }
                                            for (auto &in : v)
                                                if(in.id==environment_id && !own)std::fill(in.bits.begin(),in.bits.end(),0u);else decode(in.id, page, in.bits.data());
                                            if (grid) {
                                                U window[4];
                                                decode(terrain_window_id, page, window);
                                                validGrid = window[3] != 0;
                                                seq = page.u(region.seq);
                                                newGrid = validGrid && (!terrain || own!=gridOwn || seq != terrainSeq);
                                                if (newGrid) {
                                                    bool roofs=own && mugi[m].hasRoofBytes() && page.u(44)==0x3152464d;
                                                    heights.resize(256 * 256 * 4);
                                                    for (unsigned k = 0; k < heights.size(); k += 4) {
                                                        auto lo = page.f(64 + 2 * k), hi = page.f(68 + 2 * k);
                                                        bool finite = std::isfinite(lo) && std::isfinite(hi);
                                                        heights[k] = finite ? lo : 1;
                                                        heights[k + 1] = finite ? hi : 0;
                                                        heights[k+2]=roofs?reinterpret_cast<const volatile unsigned char*>(page.words)[524352+k/4]:0;
                                                    }
                                                }
                                            }
                                        });
            if (g == Mirror) mistAllowed = ok && mist;
            fromMugi[j]=own;live[j]=ok;alive[m] |= ok;
            if (grid) {
                if (ok && newGrid) {
                    ComPtr<ID3D11Device> dev;
                    reinterpret_cast<ID3D11DeviceContext *>(cmd->get_native())->GetDevice(&dev);
                    D3D11_TEXTURE2D_DESC d{};
                    d.Width = d.Height = 256;
                    d.ArraySize = d.MipLevels = d.SampleDesc.Count = 1;
                    d.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
                    d.Usage = D3D11_USAGE_IMMUTABLE;
                    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                    D3D11_SUBRESOURCE_DATA data{heights.data(), 256 * 16, 0};
                    ComPtr<ID3D11Texture2D> tex;
                    ComPtr<ID3D11ShaderResourceView> srv;
                    ok = SUCCEEDED(dev->CreateTexture2D(&d, &data, &tex)) &&
                         SUCCEEDED(dev->CreateShaderResourceView(tex.Get(), nullptr, &srv));
                    if (ok) {
                        r->update_texture_bindings(terrainName, {reinterpret_cast<uint64_t>(srv.Get())}, {});
                        terrain = std::move(srv);
                        terrainSeq = seq; gridOwn=own;
                    }
                }
                if (!ok || !validGrid)
                    release(r);
            }
            for (auto &in : v) {
                if (!ok)
                    std::fill(in.bits.begin(), in.bits.end(), 0u);

                if (!in.floats.empty())
                    memcpy(in.floats.data(), in.bits.data(), in.bits.size() * 4);
                for (auto h : in.handles) {
                    if (fields[in.id].integer)
                        r->set_uniform_value_uint(h, in.bits.data(), in.bits.size());
                    else
                        r->set_uniform_value_float(h, in.floats.data(), in.floats.size());
                }
            }
        }
        if(!live[Fluid] || !fromMugi[Fluid] || !(spellPlayer[3]>0) || !live[Mirror] || !fromMugi[Mirror] || !live[Surface] || !fromMugi[Surface] || !live[Scenery] || !fromMugi[Scenery])spellKey={};
        for (unsigned m = 0; m < 4; ++m)
            if (wanted[m]) {
                if (alive[m])
                    unusedSince[m] = 0;
                else if (!unusedSince[m])
                    unusedSince[m] = now;
                else if (now - unusedSince[m] > 1500) {
                    maps[m].reset(now + 100);
                    unusedSince[m] = 0;
                    for (unsigned j = 0; j < Groups; ++j)
                        if (regions[j].map == m)
                            progress[j] = {};
                }
            }
    }
};
