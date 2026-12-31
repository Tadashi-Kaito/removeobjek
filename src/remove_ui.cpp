#include "remove_ui.h"

#if DAMZ_HAS_IMGUI
#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace damz::rmobj {
namespace {

const ImVec4 kAccent  = ImVec4(0.376f, 0.384f, 0.965f, 1.00f); // #6062F6
const ImVec4 kDanger  = ImVec4(0.937f, 0.267f, 0.267f, 1.00f); // #EF4444
const ImVec4 kSuccess = ImVec4(0.176f, 0.831f, 0.749f, 1.00f); // #2DD4BF
const ImVec4 kText    = ImVec4(0.965f, 0.970f, 0.985f, 1.00f);
const ImVec4 kMuted   = ImVec4(0.620f, 0.650f, 0.730f, 1.00f);

static ImVec4 WithAlpha(const ImVec4& col, float alpha) {
    return ImVec4(col.x, col.y, col.z, std::clamp(alpha, 0.0f, 1.0f));
}

static bool DrawSegTab(const char* label, bool selected, float opacity, float height) {
    const float btnAlpha = selected ? std::clamp(opacity + 0.18f, 0.65f, 0.96f)
                                    : std::clamp(opacity * 0.90f, 0.30f, 0.85f);
    const ImVec4 card = WithAlpha(ImVec4(0.094f, 0.102f, 0.129f, 1.0f), btnAlpha);
    const ImVec4 cardHover = WithAlpha(ImVec4(0.145f, 0.158f, 0.210f, 1.0f), std::min(btnAlpha + 0.12f, 0.95f));

    ImGui::PushStyleColor(ImGuiCol_Button, selected ? WithAlpha(kAccent, btnAlpha) : card);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, selected ? WithAlpha(kAccent, 0.98f) : cardHover);
    ImGui::PushStyleColor(ImGuiCol_Text, selected ? kText : kMuted);
    const bool clicked = ImGui::Button(label, ImVec2(0.0f, height));
    ImGui::PopStyleColor(3);
    return clicked;
}

static void DrawRemoveTab(RemoveState& state, const RemoveUiCallbacks& cb, float s) {
    const float btnH = 38.0f * s;
    const float btnAlpha = std::clamp(state.uiOpacity + 0.18f, 0.55f, 0.96f);

    ImGui::TextColored(kMuted, "Model ID");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputInt("##rm_model_id", &state.inputModelId);
    if (state.inputModelId < 0) state.inputModelId = 0;

    ImGui::TextColored(kMuted, "Koordinat (X, Y, Z)");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::DragFloat3("##rm_pos", &state.inputPos.x, 0.5f, -10000.0f, 10000.0f, "%.1f");

    if (ImGui::Button("Ambil Posisi Player", ImVec2(-1.0f, 34.0f * s)) && cb.onUsePlayerPos) {
        cb.onUsePlayerPos();
    }

    ImGui::TextColored(kMuted, "Radius Hapus");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##rm_radius", &state.inputRadius, 1.0f, 100.0f, "%.1f m");

    ImGui::TextColored(kMuted, "Catatan / Label");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##rm_label", "Contoh: Pohon / Pagar", state.inputLabel, sizeof(state.inputLabel));

    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.45f, 0.12f, 0.15f, 1.0f), btnAlpha));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    if (ImGui::Button("HAPUS OBJEK", ImVec2(-1.0f, btnH + 4.0f * s)) && cb.onAddAndRemove) {
        cb.onAddAndRemove();
    }
    ImGui::PopStyleColor(2);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kMuted, "Scan Objek Sekitar (%.0f m)", state.scanRadius);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##scan_rad", &state.scanRadius, 5.0f, 80.0f, "%.0f m");
    if (ImGui::Button("Scan Sekitar Player", ImVec2(-1.0f, 34.0f * s)) && cb.onScanNearby) {
        cb.onScanNearby();
    }

    ImGui::BeginChild("##nearby_list", ImVec2(0, 0), false);
    if (state.nearby.empty()) {
        ImGui::TextColored(kMuted, "Belum ada hasil scan.");
    } else {
        for (size_t i = 0; i < state.nearby.size(); ++i) {
            const NearbyEntity& ent = state.nearby[i];
            char row[128];
            std::snprintf(row, sizeof(row), "[%s %d] %.1fm##near_%zu",
                          ent.isBuilding ? "BLD" : "OBJ",
                          ent.modelId, ent.distance, i);
            if (ImGui::Button(row, ImVec2(-1.0f, 32.0f * s)) && cb.onQuickRemoveNearby) {
                cb.onQuickRemoveNearby(ent);
            }
        }
    }
    ImGui::EndChild();
}

static void DrawListTab(RemoveState& state, const RemoveUiCallbacks& cb, float s) {
    const float btnH = 34.0f * s;
    const float btnAlpha = std::clamp(state.uiOpacity + 0.16f, 0.50f, 0.96f);

    if (ImGui::Button("Apply Ulang Semua", ImVec2(-1.0f, btnH)) && cb.onApplyAll) {
        cb.onApplyAll();
    }
    if (ImGui::Button("Simpan JSON", ImVec2(-1.0f, btnH)) && cb.onSaveJson) {
        cb.onSaveJson();
    }
    if (ImGui::Button("Reload JSON", ImVec2(-1.0f, btnH)) && cb.onReloadJson) {
        cb.onReloadJson();
    }
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.28f, 0.10f, 0.13f, 1.0f), btnAlpha));
    ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
    if (ImGui::Button("Hapus Semua Rule", ImVec2(-1.0f, btnH)) && cb.onClearAll) {
        cb.onClearAll();
    }
    ImGui::PopStyleColor(2);

    ImGui::Separator();
    ImGui::TextColored(kMuted, "Rule Tersimpan (%zu)", state.rules.size());

    ImGui::BeginChild("##rules_scroll", ImVec2(0, 0), false);
    if (state.rules.empty()) {
        ImGui::TextColored(kMuted, "Belum ada objek yang dihapus.");
    } else {
        for (size_t i = 0; i < state.rules.size(); ++i) {
            RemoveRule& r = state.rules[i];
            ImGui::PushID(static_cast<int>(r.id));

            bool en = r.enabled;
            char title[128];
            std::snprintf(title, sizeof(title), "ID %d (%.0fm) %s",
                          r.modelId, r.radius, r.label.c_str());
            if (ImGui::Checkbox(title, &en) && cb.onToggleRule) {
                cb.onToggleRule(r.id, en);
            }
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
            if (ImGui::Button("Hapus", ImVec2(64.0f * s, 26.0f * s)) && cb.onDeleteRule) {
                cb.onDeleteRule(r.id);
            }
            ImGui::PopStyleColor();
            ImGui::TextColored(kMuted, "  pos: %.1f, %.1f, %.1f", r.pos.x, r.pos.y, r.pos.z);
            ImGui::Separator();

            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

static void DrawSettingsTab(RemoveState& state, float s) {
    ImGui::TextColored(kMuted, "Ukuran Menu (Scale)");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##rm_scale", &state.uiScale, 0.85f, 2.20f, "%.2fx")) {
        ApplyRemoveTheme(state.uiScale, state.uiOpacity);
    }

    ImGui::Spacing();
    ImGui::TextColored(kMuted, "Transparansi (Opacity)");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##rm_opacity", &state.uiOpacity, 0.25f, 1.00f, "%.0f%%")) {
        ApplyRemoveTheme(state.uiScale, state.uiOpacity);
    }

    ImGui::Spacing();
    ImGui::Checkbox("Auto-Apply Saat Streaming", &state.autoApply);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kMuted, "Player: %.1f, %.1f, %.1f",
                       state.playerPos.x, state.playerPos.y, state.playerPos.z);
    ImGui::TextColored(kMuted, "Rule Aktif: %zu", state.rules.size());
    ImGui::TextColored(kMuted, "Disembunyikan: %zu", state.hiddenCount);
    ImGui::TextColored(kMuted, "Font: %s", state.usingTtfFont ? "Roboto TTF" : "Default");
    ImGui::Spacing();
    ImGui::TextWrapped("Status: %s", state.lastStatus.c_str());

    ImGui::Spacing();
    if (ImGui::Button("Tutup Panel (Chip)", ImVec2(-1.0f, 36.0f * s))) {
        state.uiMode = UiMode::Chip;
    }
}

} // namespace

void ApplyRemoveTheme(float scale, float opacity) {
    const float s = std::clamp(scale, 0.85f, 2.20f);
    const float a = std::clamp(opacity, 0.25f, 1.00f);

    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 12.0f * s;
    st.FrameRounding = 8.0f * s;
    st.ChildRounding = 8.0f * s;
    st.GrabRounding = 6.0f * s;
    st.WindowBorderSize = 1.0f;
    st.WindowPadding = ImVec2(10.0f * s, 10.0f * s);
    st.FramePadding = ImVec2(8.0f * s, 6.0f * s);
    st.ItemSpacing = ImVec2(6.0f * s, 6.0f * s);
    st.GrabMinSize = 14.0f * s;
    st.ScrollbarSize = 14.0f * s;

    const ImVec4 bg        = WithAlpha(ImVec4(0.063f, 0.067f, 0.086f, 1.0f), a);
    const ImVec4 card      = WithAlpha(ImVec4(0.094f, 0.102f, 0.129f, 1.0f), std::clamp(a + 0.08f, 0.30f, 0.96f));
    const ImVec4 cardHover = WithAlpha(ImVec4(0.145f, 0.158f, 0.210f, 1.0f), std::clamp(a + 0.18f, 0.40f, 0.98f));
    const ImVec4 border    = WithAlpha(ImVec4(0.320f, 0.350f, 0.460f, 1.0f), std::clamp(a + 0.10f, 0.30f, 0.85f));

    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg]         = bg;
    c[ImGuiCol_ChildBg]          = WithAlpha(ImVec4(0.04f, 0.045f, 0.06f, 1.0f), a * 0.45f);
    c[ImGuiCol_PopupBg]          = bg;
    c[ImGuiCol_Border]           = border;
    c[ImGuiCol_Text]             = kText;
    c[ImGuiCol_TextDisabled]     = kMuted;
    c[ImGuiCol_Button]           = card;
    c[ImGuiCol_ButtonHovered]    = cardHover;
    c[ImGuiCol_ButtonActive]     = WithAlpha(kAccent, std::clamp(a + 0.25f, 0.70f, 1.0f));
    c[ImGuiCol_FrameBg]          = card;
    c[ImGuiCol_FrameBgHovered]   = cardHover;
    c[ImGuiCol_FrameBgActive]    = WithAlpha(kAccent, 0.45f);
    c[ImGuiCol_SliderGrab]       = kAccent;
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.49f, 0.45f, 0.98f, 1.0f);
    c[ImGuiCol_Separator]        = border;
    c[ImGuiCol_CheckMark]        = kSuccess;
}

void DrawRemoveObjectUi(RemoveState& state,
                        const RemoveUiCallbacks& callbacks,
                        float displayW,
                        float displayH,
                        float dt) {
    if (state.uiMode == UiMode::Hidden) return;

    const float s = std::clamp(state.uiScale, 0.85f, 2.20f);
    ImGuiIO& io = ImGui::GetIO();
    io.FontGlobalScale = state.usingTtfFont ? (s / 1.25f) : (s * 1.15f);

    const float target = (state.uiMode == UiMode::Panel) ? 1.0f : 0.0f;
    const float blend = std::clamp(dt * 12.0f, 0.0f, 1.0f);
    state.slideProgress += (target - state.slideProgress) * blend;

    if (state.uiMode == UiMode::Chip) {
        const float chipW = 104.0f * s;
        const float chipH = 48.0f * s;
        ImGui::SetNextWindowPos(ImVec2(displayW - chipW - 10.0f, displayH * 0.56f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(chipW, chipH), ImGuiCond_Always);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar;
        if (ImGui::Begin("##DamzRmChip", nullptr, flags)) {
            ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.68f, 0.18f, 0.22f, 1.0f), std::clamp(state.uiOpacity + 0.15f, 0.55f, 0.96f)));
            if (ImGui::Button("DEL OBJ", ImVec2(-1.0f, -1.0f))) {
                state.uiMode = UiMode::Panel;
            }
            ImGui::PopStyleColor();
        }
        ImGui::End();
    }

    if (state.slideProgress > 0.02f) {
        const float panelW = std::clamp(displayW * 0.35f * (s / 1.25f), 290.0f, displayW * 0.65f);
        const float panelH = displayH - 20.0f;
        const float xPos = displayW - (panelW + 10.0f) * state.slideProgress;

        ImGui::SetNextWindowPos(ImVec2(xPos, 10.0f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;

        if (ImGui::Begin("##DamzRmPanel", nullptr, flags)) {
            ImGui::Text("HAPUS OBJEK");
            const float closeSz = 30.0f * s;
            ImGui::SameLine();
            ImGui::SetCursorPosX(panelW - closeSz - 16.0f * s);
            if (ImGui::Button("X", ImVec2(closeSz, closeSz))) {
                state.uiMode = UiMode::Chip;
            }

            const float tabH = 34.0f * s;
            if (DrawSegTab("Hapus", state.tab == PanelTab::Remove, state.uiOpacity, tabH)) state.tab = PanelTab::Remove;
            ImGui::SameLine();
            if (DrawSegTab("List", state.tab == PanelTab::List, state.uiOpacity, tabH)) state.tab = PanelTab::List;
            ImGui::SameLine();
            if (DrawSegTab("UI", state.tab == PanelTab::Settings, state.uiOpacity, tabH)) state.tab = PanelTab::Settings;
            ImGui::Separator();

            if (state.tab == PanelTab::Remove) {
                DrawRemoveTab(state, callbacks, s);
            } else if (state.tab == PanelTab::List) {
                DrawListTab(state, callbacks, s);
            } else {
                DrawSettingsTab(state, s);
            }
        }
        ImGui::End();
    }
}

} // namespace damz::rmobj

#else
namespace damz::rmobj {
void ApplyRemoveTheme(float, float) {}
void DrawRemoveObjectUi(RemoveState&, const RemoveUiCallbacks&, float, float, float) {}
} // namespace damz::rmobj
#endif
