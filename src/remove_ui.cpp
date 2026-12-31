#include "remove_ui.h"

#if DAMZ_HAS_IMGUI
#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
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

static void SyncModelIdFromBuf(RemoveState& state) {
    if (state.modelIdBuf[0] == '\0') {
        state.inputModelId = 0;
        return;
    }
    char* endPtr = nullptr;
    const long val = std::strtol(state.modelIdBuf, &endPtr, 10);
    if (endPtr == state.modelIdBuf || val < 0 || val >= 26000) {
        state.inputModelId = 0;
    } else {
        state.inputModelId = static_cast<int32_t>(val);
    }
}

static void AppendDigit(RemoveState& state, char digit) {
    if (digit < '0' || digit > '9') return;
    const size_t len = std::strlen(state.modelIdBuf);
    if (len == 1 && state.modelIdBuf[0] == '0') {
        state.modelIdBuf[0] = digit;
        state.modelIdBuf[1] = '\0';
    } else if (len < 5) {
        state.modelIdBuf[len] = digit;
        state.modelIdBuf[len + 1] = '\0';
    }
    SyncModelIdFromBuf(state);
}

static void BackspaceDigit(RemoveState& state) {
    const size_t len = std::strlen(state.modelIdBuf);
    if (len > 0) {
        state.modelIdBuf[len - 1] = '\0';
    }
    SyncModelIdFromBuf(state);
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

static void DrawNumpad(RemoveState& state, float s) {
    // Isolate all numpad widget IDs so digits never collide with the Model ID display button
    ImGui::PushID("DamzRmNumpad");

    const float availW = ImGui::GetContentRegionAvail().x;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float keyW = (availW - spacing * 2.0f) / 3.0f;
    const float keyH = 38.0f * s;

    static const char* kRows[3][3] = {
        { "7", "8", "9" },
        { "4", "5", "6" },
        { "1", "2", "3" }
    };

    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            if (c > 0) ImGui::SameLine();
            char keyId[16];
            std::snprintf(keyId, sizeof(keyId), "%s##np_%s", kRows[r][c], kRows[r][c]);
            if (ImGui::Button(keyId, ImVec2(keyW, keyH))) {
                AppendDigit(state, kRows[r][c][0]);
            }
        }
    }

    if (ImGui::Button("C##np_clear", ImVec2(keyW, keyH))) {
        state.modelIdBuf[0] = '\0';
        state.inputModelId = 0;
    }
    ImGui::SameLine();
    if (ImGui::Button("0##np_0", ImVec2(keyW, keyH))) {
        AppendDigit(state, '0');
    }
    ImGui::SameLine();
    if (ImGui::Button("<##np_bs", ImVec2(keyW, keyH))) {
        BackspaceDigit(state);
    }

    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, 0.85f));
    if (ImGui::Button("Selesai##np_ok", ImVec2(-1.0f, 34.0f * s))) {
        state.showNumpad = false;
    }
    ImGui::PopStyleColor();

    ImGui::PopID();
}

// Draws Model ID labels ONLY directly on each projected 3D object/building
static void DrawModelIdOverlay(const RemoveState& state, float displayW, float displayH, float s) {
    if (!state.showModelIds || !state.hasScreenProj || state.screenLabels.empty()) return;

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    if (!draw) return;

    const ImU32 pillBg     = IM_COL32(16, 17, 22, 195);
    const ImU32 borderBld  = IM_COL32(96, 98, 246, 220);  // Indigo: rumah/pohon/tembok/pagar
    const ImU32 borderObj  = IM_COL32(45, 212, 191, 220); // Teal: objek/props
    const ImU32 textCol    = IM_COL32(246, 247, 250, 255);

    for (const ScreenIdLabel& lbl : state.screenLabels) {
        if (lbl.x < 12.0f || lbl.x > displayW - 12.0f || lbl.y < 12.0f || lbl.y > displayH - 12.0f) {
            continue;
        }
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d", lbl.modelId);
        const ImVec2 sz = ImGui::CalcTextSize(buf);
        const float padX = 6.0f * s;
        const float padY = 2.5f * s;
        const ImVec2 p0(lbl.x - sz.x * 0.5f - padX, lbl.y - sz.y * 0.5f - padY);
        const ImVec2 p1(lbl.x + sz.x * 0.5f + padX, lbl.y + sz.y * 0.5f + padY);
        draw->AddRectFilled(p0, p1, pillBg, 5.0f * s);
        draw->AddRect(p0, p1, lbl.isBuilding ? borderBld : borderObj, 5.0f * s, 0, 1.3f);
        draw->AddText(ImVec2(lbl.x - sz.x * 0.5f, lbl.y - sz.y * 0.5f), textCol, buf);
    }
}

static void DrawRemoveTab(RemoveState& state, const RemoveUiCallbacks& cb, float s) {
    const float btnH = 40.0f * s;
    const float btnAlpha = std::clamp(state.uiOpacity + 0.18f, 0.55f, 0.96f);

    ImGui::Checkbox("Tampilkan ID Model", &state.showModelIds);
    if (state.showModelIds) {
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::SliderFloat("##lbl_dist", &state.labelDistance, 8.0f, 80.0f, "Jarak ID: %.0f m");
    }

    ImGui::Separator();

    ImGui::TextColored(kMuted, "Model ID (1 - 25999)");
    const float idBtnW = 90.0f * s;
    const float idBoxW = ImGui::GetContentRegionAvail().x - idBtnW - ImGui::GetStyle().ItemSpacing.x;
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.11f, 0.12f, 0.16f, 1.0f), 0.92f));
    const char* idText = (state.modelIdBuf[0] != '\0') ? state.modelIdBuf : "0";
    char idBtnLabel[32];
    std::snprintf(idBtnLabel, sizeof(idBtnLabel), "%s##model_id_display", idText);
    if (ImGui::Button(idBtnLabel, ImVec2(idBoxW, 38.0f * s))) {
        state.showNumpad = !state.showNumpad;
    }
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ImGui::Button(state.showNumpad ? "Tutup##np_toggle" : "Angka##np_toggle", ImVec2(idBtnW, 38.0f * s))) {
        state.showNumpad = !state.showNumpad;
    }

    if (state.modelIdBuf[0] != '\0' && state.inputModelId == 0) {
        ImGui::TextColored(kDanger, "ID di luar batas (1 - 25999)");
    }

    if (state.showNumpad) {
        ImGui::Spacing();
        DrawNumpad(state, s);
        ImGui::Separator();
    }

    ImGui::TextColored(kMuted, "Radius Hapus");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##rm_radius", &state.inputRadius, 1.0f, 100.0f, "%.0f m");

    ImGui::TextColored(kMuted, "Posisi: %.1f, %.1f, %.1f",
                       state.inputPos.x, state.inputPos.y, state.inputPos.z);
    if (ImGui::Button("Ambil Posisi Player", ImVec2(-1.0f, 36.0f * s)) && cb.onUsePlayerPos) {
        cb.onUsePlayerPos();
    }

    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.55f, 0.14f, 0.18f, 1.0f), btnAlpha));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    if (ImGui::Button("HAPUS OBJEK", ImVec2(-1.0f, btnH + 6.0f * s)) && cb.onAddAndRemove) {
        cb.onAddAndRemove();
    }
    ImGui::PopStyleColor(2);

    ImGui::Spacing();
    ImGui::TextWrapped("%s", state.lastStatus.c_str());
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
            ImGui::TextColored(kMuted, "  %.1f, %.1f, %.1f", r.pos.x, r.pos.y, r.pos.z);
            ImGui::Separator();

            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

static void DrawSettingsTab(RemoveState& state, float s) {
    ImGui::TextColored(kMuted, "Ukuran Menu");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##rm_scale", &state.uiScale, 0.85f, 2.20f, "%.2fx")) {
        ApplyRemoveTheme(state.uiScale, state.uiOpacity);
    }

    ImGui::Spacing();
    ImGui::TextColored(kMuted, "Transparansi");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##rm_opacity", &state.uiOpacity, 0.25f, 1.00f, "%.0f%%")) {
        ApplyRemoveTheme(state.uiScale, state.uiOpacity);
    }

    ImGui::Spacing();
    ImGui::Checkbox("Tampilkan ID Model", &state.showModelIds);
    ImGui::Checkbox("Auto-Apply Saat Streaming", &state.autoApply);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kMuted, "Player: %.1f, %.1f, %.1f",
                       state.playerPos.x, state.playerPos.y, state.playerPos.z);
    ImGui::TextColored(kMuted, "Rule: %zu | Hidden: %zu", state.rules.size(), state.hiddenCount);
    ImGui::TextColored(kMuted, "Scan BLD+OBJ: %s", state.hasRangeScan ? "OK" : "Fallback OBJ");
    ImGui::TextColored(kMuted, "Label 3D: %s", state.hasScreenProj ? "OK" : "Off");
    ImGui::TextColored(kMuted, "Font: %s", state.usingTtfFont ? "Roboto TTF" : "Default");

    ImGui::Spacing();
    if (ImGui::Button("Tutup Panel", ImVec2(-1.0f, 36.0f * s))) {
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
    state.chipRect = {};
    state.panelRect = {};

    if (state.uiMode == UiMode::Hidden) return;

    const float s = std::clamp(state.uiScale, 0.85f, 2.20f);
    ImGuiIO& io = ImGui::GetIO();
    io.FontGlobalScale = state.usingTtfFont ? (s / 1.25f) : (s * 1.15f);

    DrawModelIdOverlay(state, displayW, displayH, s);

    const float target = (state.uiMode == UiMode::Panel) ? 1.0f : 0.0f;
    const float blend = std::clamp(dt * 12.0f, 0.0f, 1.0f);
    state.slideProgress += (target - state.slideProgress) * blend;

    const float hitPad = 6.0f * s;

    if (state.uiMode == UiMode::Chip) {
        const float chipW = 104.0f * s;
        const float chipH = 48.0f * s;
        const float chipX = displayW - chipW - 10.0f;
        const float chipY = displayH * 0.56f;
        state.chipRect = { true, chipX - hitPad, chipY - hitPad, chipX + chipW + hitPad, chipY + chipH + hitPad };

        ImGui::SetNextWindowPos(ImVec2(chipX, chipY), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(chipW, chipH), ImGuiCond_Always);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar;
        if (ImGui::Begin("##DamzRmChip", nullptr, flags)) {
            ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.68f, 0.18f, 0.22f, 1.0f), std::clamp(state.uiOpacity + 0.15f, 0.55f, 0.96f)));
            if (ImGui::Button("DEL OBJ##open_panel", ImVec2(-1.0f, -1.0f))) {
                state.uiMode = UiMode::Panel;
            }
            ImGui::PopStyleColor();
        }
        ImGui::End();
    }

    if (state.slideProgress > 0.02f) {
        const float panelW = std::clamp(displayW * 0.34f * (s / 1.25f), 280.0f, displayW * 0.65f);
        const float panelH = displayH - 20.0f;
        const float xPos = displayW - (panelW + 10.0f) * state.slideProgress;
        const float yPos = 10.0f;
        state.panelRect = { true, xPos - hitPad, yPos - hitPad, xPos + panelW + hitPad, yPos + panelH + hitPad };

        ImGui::SetNextWindowPos(ImVec2(xPos, yPos), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;

        if (ImGui::Begin("##DamzRmPanel", nullptr, flags)) {
            ImGui::Text("HAPUS OBJEK");
            const float closeSz = 30.0f * s;
            ImGui::SameLine();
            ImGui::SetCursorPosX(panelW - closeSz - 16.0f * s);
            if (ImGui::Button("X##close_panel", ImVec2(closeSz, closeSz))) {
                state.uiMode = UiMode::Chip;
            }

            const float tabH = 34.0f * s;
            if (DrawSegTab("Hapus##tab_rm", state.tab == PanelTab::Remove, state.uiOpacity, tabH)) state.tab = PanelTab::Remove;
            ImGui::SameLine();
            if (DrawSegTab("List##tab_ls", state.tab == PanelTab::List, state.uiOpacity, tabH)) state.tab = PanelTab::List;
            ImGui::SameLine();
            if (DrawSegTab("UI##tab_ui", state.tab == PanelTab::Settings, state.uiOpacity, tabH)) state.tab = PanelTab::Settings;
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
