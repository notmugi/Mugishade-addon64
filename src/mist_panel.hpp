#pragma once
// Register under the resident's identity only AFTER activation. Old generation
// unregisters before FreeLibrary. Never replace its settings callback (that
// owns the reload button).
using OverlayFn = void (*)(void *, const char *, void (*)(effect_runtime *));
static OverlayFn overlayAdd, overlayRemove;
static HMODULE overlayOwner;
static constexpr const char *mistKeys[] = {"Density", "Height", "Drift",
                                           "WakeSeconds"};
static constexpr float mistMin[] = {0, .2f, 0, 0}, mistMax[] = {1, 4, 3, 6};
static void readMistSettings(effect_runtime *r, Runtime *rt) {
  for (unsigned i = 0; i < 4; i++) {
    float x = 0;
    if (get_config_value(r, "MugiGroundMist", mistKeys[i], x) &&
        std::isfinite(x))
      rt->mistValues[i] = std::clamp(x, mistMin[i], mistMax[i]);
  }
}
static void mistPanel(effect_runtime *r) {
  auto rt = state<Runtime>(r);
  if (!rt)
    return;
  if (!rt->owns || !rt->mist.handle) {
    ImGui::TextUnformatted(
        "Waiting for MugiGroundMist.fx and the Mugi opaque route.");
    return;
  }
  bool on = r->get_technique_state(rt->mist);
  if (ImGui::Checkbox("Ground mist", &on))
    r->set_technique_state(rt->mist, on);
  const char *labels[] = {"Bank density", "Bank height (m)", "Drift speed",
                          "Wake lifetime (s)"};
  for (unsigned i = 0; i < 4; i++)
    if (ImGui::SliderFloat(labels[i], rt->mistValues + i, mistMin[i],
                           mistMax[i], "%.2f"))
      set_config_value(r, "MugiGroundMist", mistKeys[i], rt->mistValues[i]);
  ImGui::TextUnformatted(rt->lastMist && GetTickCount64() - rt->lastMist < 1000
                             ? "Opaque mist pass active."
                             : "Opaque mist pass idle.");
  if (ImGui::Button("Trace water draws (6 frames)")) {
    auto s=state<Device>(r->get_device());std::lock_guard lock(s->lock);
    s->waterTrace={};s->waterTrace.frames=6;
  }
  bool camera = false;
  for (auto group : {lw_bridge::Surface, lw_bridge::GiLights})
    for (auto &in : rt->lw.inputs[group])
      if (in.id == lw_bridge::origin_id || in.id == lw_bridge::scene_camera_id)
        camera |= in.bits.size() == 4 && in.bits[3] != 0;
  ImGui::TextUnformatted(camera ? "World camera: valid"
                                : "World camera missing: mist withheld.");
  for (auto &in : rt->lw.inputs[lw_bridge::Fluid])
    if (in.id == lw_bridge::disc_count_id)
      ImGui::Text("Mover feed: %s | %u discs",
                  !rt->lw.live[lw_bridge::Fluid]      ? "absent"
                  : rt->lw.fromMugi[lw_bridge::Fluid] ? "mugishade bridge"
                                                      : "Lightwarden",
                  in.bits[0]);
  ImGui::TextUnformatted(
      rt->lw.terrain
          ? (rt->lw.gridOwn ? "Ground: mugishade bridge"
                            : "Ground: Lightwarden")
          : "No terrain feed; using visible ground where available.");
}
static bool mistOverlay(bool on) {
  if (!overlayAdd || !overlayRemove)
    return false;
  (on ? overlayAdd : overlayRemove)(overlayOwner, "Mugishade addon64",
                                    mistPanel);
  return true;
}
static void initMistPanel(HMODULE resident, HMODULE host) {
  auto gui = reinterpret_cast<const imgui_function_table *(*)(uint32_t)>(
      GetProcAddress(host, "ReShadeGetImGuiFunctionTable"));
  if (!gui || !(imgui_function_table_instance() = gui(IMGUI_VERSION_NUM)))
    return;
  overlayOwner = resident;
  overlayRemove =
      (OverlayFn)GetProcAddress(host, "ReShadeUnregisterOverlayForAddon");
  if (overlayRemove)
    overlayAdd =
        (OverlayFn)GetProcAddress(host, "ReShadeRegisterOverlayForAddon");
}
