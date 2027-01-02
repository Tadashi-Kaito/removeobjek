#include "remove_ui.h"
#include "samp_catalog.h"
#include "actor_catalog.h"
#include "vehicle_catalog.h"

#if DAMZ_HAS_IMGUI
#include "imgui.h"
#include <algorithm>
#include <cmath>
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

// --- Touch-drag scrolling (replaces scrollbars, blocks accidental button clicks & glitches) ---
struct TouchScrollState {
    ImGuiID activeId = 0;
    ImGuiID inertiaId = 0;
    float startY = 0.0f;
    float lastY = 0.0f;
    float velocityY = 0.0f;
    float indicatorAlpha = 0.0f;
    bool isDragging = false;
    int blockClickFrames = 0;
    int lastTab = -1;
    int lastMapView = -1;
    int lastActorView = -1;
};

static TouchScrollState g_tscroll;

static void ResetTouchScrollState() {
    g_tscroll.activeId = 0;
    g_tscroll.inertiaId = 0;
    g_tscroll.velocityY = 0.0f;
    g_tscroll.indicatorAlpha = 0.0f;
    g_tscroll.isDragging = false;
    g_tscroll.blockClickFrames = 0;
}

static bool ScrollClickAllowed() {
    return !g_tscroll.isDragging && g_tscroll.blockClickFrames <= 0;
}

static void BeginTouchScrollChild(const char* id, const ImVec2& size, float s) {
    ImGui::BeginChild(id, size, false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    const ImGuiID wid = ImGui::GetID(id);
    const ImVec2 wpos = ImGui::GetWindowPos();
    const ImVec2 wsize = ImGui::GetWindowSize();
    const ImGuiIO& io = ImGui::GetIO();
    const bool inside = (io.MousePos.x >= wpos.x && io.MousePos.x <= wpos.x + wsize.x &&
                         io.MousePos.y >= wpos.y && io.MousePos.y <= wpos.y + wsize.y);
    const float maxScroll = ImGui::GetScrollMaxY();

    if (io.MouseClicked[0] && inside && maxScroll > 1.0f) {
        g_tscroll.activeId = wid;
        g_tscroll.inertiaId = wid;
        g_tscroll.startY = io.MousePos.y;
        g_tscroll.lastY = io.MousePos.y;
        g_tscroll.velocityY = 0.0f;
        g_tscroll.isDragging = false;
    }

    if (g_tscroll.activeId == wid) {
        if (io.MouseDown[0]) {
            const float dragDist = std::fabs(io.MousePos.y - g_tscroll.startY);
            const float dy = io.MousePos.y - g_tscroll.lastY;
            g_tscroll.lastY = io.MousePos.y;
            if (!g_tscroll.isDragging && dragDist > 8.0f * s) {
                g_tscroll.isDragging = true;
                g_tscroll.blockClickFrames = 2;
            }
            if (g_tscroll.isDragging) {
                g_tscroll.blockClickFrames = 2;
                const float nextY = std::clamp(ImGui::GetScrollY() - dy, 0.0f, maxScroll);
                ImGui::SetScrollY(nextY);
                g_tscroll.velocityY = (-dy * 0.65f) + (g_tscroll.velocityY * 0.35f);
                g_tscroll.indicatorAlpha = 0.85f;
            }
        } else {
            if (g_tscroll.isDragging) {
                g_tscroll.blockClickFrames = 2;
            }
            g_tscroll.activeId = 0;
            g_tscroll.isDragging = false;
        }
    } else if (g_tscroll.inertiaId == wid && maxScroll > 1.0f) {
        if (std::fabs(g_tscroll.velocityY) > 0.25f) {
            const float nextY = std::clamp(ImGui::GetScrollY() + g_tscroll.velocityY, 0.0f, maxScroll);
            ImGui::SetScrollY(nextY);
            g_tscroll.velocityY *= 0.88f;
            g_tscroll.indicatorAlpha = std::max(g_tscroll.indicatorAlpha, 0.65f);
        } else {
            g_tscroll.velocityY = 0.0f;
        }
    }

    // Clamp scroll cleanly if content shrunk (prevents scroll glitch on view/filter change).
    if (ImGui::GetScrollY() > maxScroll) {
        ImGui::SetScrollY(maxScroll);
    }
}

static void EndTouchScrollChild(float s) {
    const float maxScroll = ImGui::GetScrollMaxY();
    if (maxScroll > 1.0f && g_tscroll.indicatorAlpha > 0.02f) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsize = ImGui::GetWindowSize();
        const float scrollY = ImGui::GetScrollY();
        const float viewH = wsize.y;
        const float totalH = viewH + maxScroll;
        const float barH = std::max(18.0f * s, viewH * (viewH / totalH));
        const float frac = std::clamp(scrollY / maxScroll, 0.0f, 1.0f);
        const float barY = wpos.y + frac * (viewH - barH);
        const float barX = wpos.x + wsize.x - 4.0f * s;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 indCol = ImGui::ColorConvertFloat4ToU32(WithAlpha(kText, g_tscroll.indicatorAlpha * 0.45f));
        dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + 2.5f * s, barY + barH), indCol, 2.0f * s);
    }
    ImGui::EndChild();
}


static const MapProject* FindActiveMapConst(const RemoveState& state) {
    for (const MapProject& m : state.maps) {
        if (m.id == state.activeMapId) return &m;
    }
    return nullptr;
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

static bool DrawSegTab(const char* label, bool selected, float opacity, float height, float width = 0.0f) {
    const float btnAlpha = selected ? std::clamp(opacity + 0.18f, 0.65f, 0.96f)
                                    : std::clamp(opacity * 0.90f, 0.30f, 0.85f);
    const ImVec4 card = WithAlpha(ImVec4(0.094f, 0.102f, 0.129f, 1.0f), btnAlpha);
    const ImVec4 cardHover = WithAlpha(ImVec4(0.145f, 0.158f, 0.210f, 1.0f), std::min(btnAlpha + 0.12f, 0.95f));

    ImGui::PushStyleColor(ImGuiCol_Button, selected ? WithAlpha(kAccent, btnAlpha) : card);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, selected ? WithAlpha(kAccent, 0.98f) : cardHover);
    ImGui::PushStyleColor(ImGuiCol_Text, selected ? kText : kMuted);
    const bool clicked = ImGui::Button(label, ImVec2(width, height));
    ImGui::PopStyleColor(3);
    return clicked;
}

static void DrawNumpad(RemoveState& state, float s) {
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

static void SyncSearchModelIdFromBuf(RemoveState& state) {
    if (state.searchModelIdBuf[0] == '\0') {
        state.searchModelId = 0;
        return;
    }
    char* endPtr = nullptr;
    const long val = std::strtol(state.searchModelIdBuf, &endPtr, 10);
    if (endPtr == state.searchModelIdBuf || val < 0 || val >= 26000) {
        state.searchModelId = 0;
    } else {
        state.searchModelId = static_cast<int32_t>(val);
    }
}

static void AppendSearchDigit(RemoveState& state, char digit) {
    if (digit < '0' || digit > '9') return;
    const size_t len = std::strlen(state.searchModelIdBuf);
    if (len == 1 && state.searchModelIdBuf[0] == '0') {
        state.searchModelIdBuf[0] = digit;
        state.searchModelIdBuf[1] = '\0';
    } else if (len < 5) {
        state.searchModelIdBuf[len] = digit;
        state.searchModelIdBuf[len + 1] = '\0';
    }
    SyncSearchModelIdFromBuf(state);
}

static void BackspaceSearchDigit(RemoveState& state) {
    const size_t len = std::strlen(state.searchModelIdBuf);
    if (len > 0) {
        state.searchModelIdBuf[len - 1] = '\0';
    }
    SyncSearchModelIdFromBuf(state);
}

static void DrawMapModelSearch(RemoveState& state, const RemoveUiCallbacks& cb, float s, float btnAlpha) {
    ImGui::PushID("DamzMapSearch");
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float availW = ImGui::GetContentRegionAvail().x;
    const float kbBtnW = 52.0f * s;
    const float goBtnW = 60.0f * s;
    const float boxW = std::max(70.0f, availW - kbBtnW - goBtnW - spacing * 2.0f);

    const char* disp = (state.searchModelIdBuf[0] != '\0') ? state.searchModelIdBuf : "Cari ID...";
    char boxLbl[32];
    std::snprintf(boxLbl, sizeof(boxLbl), "%s##search_id_box", disp);
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.11f, 0.12f, 0.16f, 1.0f), 0.92f));
    if (ImGui::Button(boxLbl, ImVec2(boxW, 34.0f * s))) {
        state.showSearchNumpad = !state.showSearchNumpad;
    }
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ImGui::Button(state.showSearchNumpad ? "X##sr_np_t" : "0-9##sr_np_t", ImVec2(kbBtnW, 34.0f * s))) {
        state.showSearchNumpad = !state.showSearchNumpad;
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    if (ImGui::Button("Cari##sr_go", ImVec2(goBtnW, 34.0f * s))) {
        SyncSearchModelIdFromBuf(state);
        if (cb.onSearchModelId) cb.onSearchModelId(state.searchModelId);
        state.showSearchNumpad = false;
    }
    ImGui::PopStyleColor(2);

    if (state.showSearchNumpad) {
        const float keyW = (availW - spacing * 2.0f) / 3.0f;
        const float keyH = 34.0f * s;
        static const char* kRows[3][3] = {
            { "7", "8", "9" },
            { "4", "5", "6" },
            { "1", "2", "3" }
        };
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                if (c > 0) ImGui::SameLine();
                char keyId[16];
                std::snprintf(keyId, sizeof(keyId), "%s##srnp_%s", kRows[r][c], kRows[r][c]);
                if (ImGui::Button(keyId, ImVec2(keyW, keyH))) {
                    AppendSearchDigit(state, kRows[r][c][0]);
                }
            }
        }
        if (ImGui::Button("C##srnp_clr", ImVec2(keyW, keyH))) {
            state.searchModelIdBuf[0] = '\0';
            state.searchModelId = 0;
        }
        ImGui::SameLine();
        if (ImGui::Button("0##srnp_0", ImVec2(keyW, keyH))) {
            AppendSearchDigit(state, '0');
        }
        ImGui::SameLine();
        if (ImGui::Button("<##srnp_bs", ImVec2(keyW, keyH))) {
            BackspaceSearchDigit(state);
        }
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("CARI & PREVIEW##srnp_go", ImVec2(-1.0f, 34.0f * s))) {
            SyncSearchModelIdFromBuf(state);
            if (cb.onSearchModelId) cb.onSearchModelId(state.searchModelId);
            state.showSearchNumpad = false;
        }
        ImGui::PopStyleColor(2);
    }

    ImGui::PopID();
}

static void DrawStepSelector(const char* id, float* cur, const float* opts, const char** labels, int count, float btnAlpha, float s) {
    ImGui::PushID(id);
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float w = std::max(28.0f, (ImGui::GetContentRegionAvail().x - spacing * static_cast<float>(count - 1)) / static_cast<float>(count));
    for (int i = 0; i < count; ++i) {
        if (i > 0) ImGui::SameLine();
        const bool sel = std::fabs(*cur - opts[i]) < 0.001f;
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(sel ? kAccent : ImVec4(0.145f, 0.158f, 0.210f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, sel ? kText : kMuted);
        char lbl[32];
        std::snprintf(lbl, sizeof(lbl), "%s##st_%d", labels[i], i);
        if (ImGui::Button(lbl, ImVec2(w, 28.0f * s))) {
            *cur = opts[i];
        }
        ImGui::PopStyleColor(2);
    }
    ImGui::PopID();
}

static bool DrawBtnPair(const char* id, const char* leftLbl, const char* rightLbl, float btnH, float halfW) {
    bool changed = false;
    ImGui::PushID(id);
    char l[48], r[48];
    std::snprintf(l, sizeof(l), "%s##l", leftLbl);
    std::snprintf(r, sizeof(r), "%s##r", rightLbl);
    if (ImGui::Button(l, ImVec2(halfW, btnH))) {
        changed = true;
    }
    ImGui::PopID();
    return changed;
}

static float WrapDeg180(float deg) {
    while (deg > 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

static void AppendMapNameChar(RemoveState& state, char ch) {
    const size_t len = std::strlen(state.newMapNameBuf);
    if (len < sizeof(state.newMapNameBuf) - 1) {
        state.newMapNameBuf[len] = ch;
        state.newMapNameBuf[len + 1] = '\0';
    }
}

static void BackspaceMapNameChar(RemoveState& state) {
    const size_t len = std::strlen(state.newMapNameBuf);
    if (len > 0) {
        state.newMapNameBuf[len - 1] = '\0';
    }
}

static void DrawMapNameKeyboard(RemoveState& state, float s) {
    ImGui::PushID("DamzMapNameKb");
    const float availW = ImGui::GetContentRegionAvail().x;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float keyH = 34.0f * s;

    // Row 1: 1-9, 0 (10 keys)
    const char* row1 = "1234567890";
    const float w10 = std::max(20.0f, (availW - spacing * 9.0f) / 10.0f);
    for (int i = 0; i < 10; ++i) {
        if (i > 0) ImGui::SameLine();
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "%c##kb1_%d", row1[i], i);
        if (ImGui::Button(lbl, ImVec2(w10, keyH))) {
            AppendMapNameChar(state, row1[i]);
        }
    }

    // Row 2: QWERTYUIOP (10 keys)
    const char* row2 = "QWERTYUIOP";
    for (int i = 0; i < 10; ++i) {
        if (i > 0) ImGui::SameLine();
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "%c##kb2_%d", row2[i], i);
        if (ImGui::Button(lbl, ImVec2(w10, keyH))) {
            AppendMapNameChar(state, row2[i]);
        }
    }

    // Row 3: ASDFGHJKL (9 keys)
    const char* row3 = "ASDFGHJKL";
    const float w9 = std::max(22.0f, (availW - spacing * 8.0f) / 9.0f);
    for (int i = 0; i < 9; ++i) {
        if (i > 0) ImGui::SameLine();
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "%c##kb3_%d", row3[i], i);
        if (ImGui::Button(lbl, ImVec2(w9, keyH))) {
            AppendMapNameChar(state, row3[i]);
        }
    }

    // Row 4: ZXCVBNM (7 keys)
    const char* row4 = "ZXCVBNM";
    const float w7 = std::max(26.0f, (availW - spacing * 6.0f) / 7.0f);
    for (int i = 0; i < 7; ++i) {
        if (i > 0) ImGui::SameLine();
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "%c##kb4_%d", row4[i], i);
        if (ImGui::Button(lbl, ImVec2(w7, keyH))) {
            AppendMapNameChar(state, row4[i]);
        }
    }

    // Row 5: SPASI | HAPUS | CLEAR
    const float spaceW = availW * 0.48f;
    const float actW = std::max(40.0f, (availW - spaceW - spacing * 2.0f) * 0.5f);
    if (ImGui::Button("SPASI##kb_sp", ImVec2(spaceW, keyH))) {
        AppendMapNameChar(state, ' ');
    }
    ImGui::SameLine();
    if (ImGui::Button("<##kb_bs", ImVec2(actW, keyH))) {
        BackspaceMapNameChar(state);
    }
    ImGui::SameLine();
    if (ImGui::Button("C##kb_clr", ImVec2(actW, keyH))) {
        state.newMapNameBuf[0] = '\0';
    }

    ImGui::PopID();
}

static void DrawMapTab(RemoveState& state, const RemoveUiCallbacks& cb, float s) {
    const float btnAlpha = std::clamp(state.uiOpacity + 0.18f, 0.55f, 0.96f);
    const float availW = ImGui::GetContentRegionAvail().x;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float halfW = (availW - spacing) * 0.5f;

    if (state.mapView == MapView::Home) {
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("BUAT MAP##btn_create_map", ImVec2(-1.0f, 44.0f * s))) {
            state.newMapNameBuf[0] = '\0';
            state.mapView = MapView::CreateMap;
            state.mapStatus = "Ketik nama map (A-Z / 0-9) lalu tekan OKE.";
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextColored(kMuted, "List Map (%zu)", state.maps.size());

        BeginTouchScrollChild("##maps_list_scroll", ImVec2(0, -28.0f * s), s);
        if (state.maps.empty()) {
            ImGui::TextColored(kMuted, "Belum ada map. Tekan BUAT MAP.");
        } else {
            for (const MapProject& m : state.maps) {
                ImGui::PushID(static_cast<int>(m.id));
                const float delW = 62.0f * s;
                const float rowW = std::max(80.0f, ImGui::GetContentRegionAvail().x - delW - spacing);
                uint32_t actCnt = 0;
                uint32_t vehCnt = 0;
                auto itAc = state.mapActorCounts.find(m.id);
                if (itAc != state.mapActorCounts.end()) actCnt = itAc->second;
                auto itVc = state.mapVehicleCounts.find(m.id);
                if (itVc != state.mapVehicleCounts.end()) vehCnt = itVc->second;
                char rowLabel[192];
                std::snprintf(rowLabel, sizeof(rowLabel), "%s  (%zu obj | %u akt | %u kend.)##open_map",
                              m.name.c_str(), m.objects.size(), actCnt, vehCnt);
                if (ImGui::Button(rowLabel, ImVec2(rowW, 38.0f * s)) && ScrollClickAllowed() && cb.onOpenMap) {
                    cb.onOpenMap(m.id);
                }
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.10f, 0.13f, 1.0f), btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
                if (ImGui::Button("Hapus##del_map", ImVec2(delW, 38.0f * s)) && ScrollClickAllowed() && cb.onDeleteMap) {
                    cb.onDeleteMap(m.id);
                }
                ImGui::PopStyleColor(2);
                ImGui::PopID();
            }
        }
        EndTouchScrollChild(s);
        ImGui::TextWrapped("%s", state.mapStatus.c_str());
        return;
    }

    if (state.mapView == MapView::CreateMap) {
        ImGui::Text("Buat Map Baru");
        ImGui::TextColored(kMuted, "Nama Map (maks 39 karakter):");

        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.11f, 0.12f, 0.16f, 1.0f), 0.94f));
        const char* previewText = (state.newMapNameBuf[0] != '\0') ? state.newMapNameBuf : "(Kosong = otomatis Map N)";
        char dispLabel[64];
        std::snprintf(dispLabel, sizeof(dispLabel), "%s##map_name_display", previewText);
        ImGui::Button(dispLabel, ImVec2(-1.0f, 38.0f * s));
        ImGui::PopStyleColor();

        ImGui::Spacing();
        DrawMapNameKeyboard(state, s);
        ImGui::Spacing();
        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("OKE##create_map_ok", ImVec2(halfW, 42.0f * s)) && cb.onCreateMap) {
            cb.onCreateMap();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.12f, 0.15f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        if (ImGui::Button("BATAL##create_map_cancel", ImVec2(halfW, 42.0f * s))) {
            state.newMapNameBuf[0] = '\0';
            state.mapView = MapView::Home;
            state.mapStatus = "Batal membuat map baru.";
        }
        ImGui::PopStyleColor(2);

        ImGui::TextWrapped("%s", state.mapStatus.c_str());
        return;
    }

    if (state.mapView == MapView::ActiveMap) {
        const MapProject* active = FindActiveMapConst(state);
        if (!active) {
            state.mapView = MapView::Home;
            return;
        }
        ImGui::Text("%s (%zu objek)", active->name.c_str(), active->objects.size());
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Simpan Hasil Mappingan##map_save_active", ImVec2(-1.0f, 38.0f * s)) && cb.onSaveActiveMap) {
            cb.onSaveActiveMap();
        }
        ImGui::PopStyleColor(2);

        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.35f, 0.20f, 0.10f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.80f, 0.55f, 1.0f));
        if (ImGui::Button("Lepaskan Map & Kembali##map_unload_active", ImVec2(-1.0f, 36.0f * s)) && cb.onUnloadActiveMap) {
            cb.onUnloadActiveMap();
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("OBJEK##btn_open_cat", ImVec2(-1.0f, 44.0f * s))) {
            state.mapView = MapView::Categories;
            state.mapStatus = "Pilih kategori objek.";
        }
        ImGui::PopStyleColor(2);

        ImGui::Separator();
        ImGui::TextColored(kMuted, "Objek di %s:", active->name.c_str());

        BeginTouchScrollChild("##map_objs_scroll", ImVec2(0, -28.0f * s), s);
        if (active->objects.empty()) {
            ImGui::TextColored(kMuted, "Belum ada objek. Tekan OBJEK.");
        } else {
            for (const PlacedObject& o : active->objects) {
                ImGui::PushID(static_cast<int>(o.id));
                const float delW = 52.0f * s;
                const float copyW = 48.0f * s;
                const float editW = std::max(60.0f, ImGui::GetContentRegionAvail().x - delW - copyW - spacing * 2.0f);
                char label[128];
                std::snprintf(label, sizeof(label), "%d - %s##edit_obj", o.modelId, o.name.c_str());
                if (ImGui::Button(label, ImVec2(editW, 34.0f * s)) && ScrollClickAllowed() && cb.onEditPlacedObject) {
                    cb.onEditPlacedObject(o.id);
                }
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kText);
                if (ImGui::Button("Salin##copy_obj", ImVec2(copyW, 34.0f * s)) && ScrollClickAllowed() && cb.onDuplicatePlacedObject) {
                    cb.onDuplicatePlacedObject(o.id);
                }
                ImGui::PopStyleColor(2);
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
                if (ImGui::Button("Hapus##del_obj", ImVec2(delW, 34.0f * s)) && ScrollClickAllowed() && cb.onDeletePlacedObject) {
                    cb.onDeletePlacedObject(o.id);
                }
                ImGui::PopStyleColor();
                ImGui::TextColored(kMuted, "  (%.1f, %.1f, %.1f)  L%.2f P%.2f T%.2f",
                                   o.pos.x, o.pos.y, o.pos.z, o.scaleVec.x, o.scaleVec.y, o.scaleVec.z);
                ImGui::Separator();
                ImGui::PopID();
            }
        }
        EndTouchScrollChild(s);
        ImGui::TextWrapped("%s", state.mapStatus.c_str());
        return;
    }

    if (state.mapView == MapView::Categories) {
        ImGui::Text("Pilih Kategori Objek");
        ImGui::Separator();
        ImGui::Spacing();

        char gtaBtn[64];
        std::snprintf(gtaBtn, sizeof(gtaBtn), "OBJEK GTA SA  (%zu aktif)##cat_gta", state.gtaObjectIds.size());
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button(gtaBtn, ImVec2(-1.0f, 48.0f * s)) && cb.onSelectCategoryGta) {
            cb.onSelectCategoryGta();
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        const size_t sampReg = state.sampRegisteredIndices.size();
        const size_t sampTot = GetSampCatalog().size();
        char sampBtn[64];
        std::snprintf(sampBtn, sizeof(sampBtn), "SAMP  (%zu / %zu aktif)##cat_samp", sampReg, sampTot);
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.145f, 0.158f, 0.210f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, sampReg > 0 ? kText : kMuted);
        if (ImGui::Button(sampBtn, ImVec2(-1.0f, 44.0f * s)) && cb.onSelectCategorySamp) {
            cb.onSelectCategorySamp();
        }
        ImGui::PopStyleColor(2);

        if (state.catalogsScanned && sampReg == 0) {
            ImGui::Spacing();
            ImGui::TextColored(kMuted, "Aset SAMP belum terpasang di game. Pakai OBJEK GTA SA untuk objek yang langsung muncul.");
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.12f, 0.15f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        if (ImGui::Button("BATAL##cat_cancel", ImVec2(-1.0f, 40.0f * s))) {
            state.mapView = MapView::ActiveMap;
            state.mapStatus = "Pemilihan kategori dibatalkan.";
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::TextWrapped("%s", state.mapStatus.c_str());
        return;
    }

    if (state.mapView == MapView::SubCategories) {
        const bool isGta = (state.catalogMode == CatalogMode::GtaSa);
        ImGui::Text(isGta ? "Kategori Objek GTA SA" : "Kategori Objek SAMP");
        DrawMapModelSearch(state, cb, s, btnAlpha);
        ImGui::Separator();

        BeginTouchScrollChild("##subcat_scroll", ImVec2(0, -68.0f * s), s);
        const size_t catCount = static_cast<size_t>(ObjectSubCategory::Count);
        for (size_t i = 0; i < catCount; ++i) {
            const auto cat = static_cast<ObjectSubCategory>(i);
            const size_t n = isGta ? state.gtaCatCounts[i] : state.sampCatCounts[i];
            if (cat != ObjectSubCategory::All && n == 0) continue;

            char btnLbl[96];
            std::snprintf(btnLbl, sizeof(btnLbl), "%s  (%zu)##subcat_%zu",
                          GetSubCategoryLabel(cat), n, i);
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  WithAlpha(cat == ObjectSubCategory::All
                                                ? kAccent
                                                : ImVec4(0.145f, 0.158f, 0.210f, 1.0f),
                                            btnAlpha));
            ImGui::PushStyleColor(ImGuiCol_Text, n > 0 ? kText : kMuted);
            if (ImGui::Button(btnLbl, ImVec2(-1.0f, 38.0f * s)) && ScrollClickAllowed() && cb.onSelectSubCategory) {
                cb.onSelectSubCategory(cat);
            }
            ImGui::PopStyleColor(2);
        }
        EndTouchScrollChild(s);

        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.12f, 0.15f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        if (ImGui::Button("KEMBALI##subcat_back", ImVec2(-1.0f, 38.0f * s))) {
            state.mapView = MapView::Categories;
            state.mapStatus = "Pilih sumber objek.";
        }
        ImGui::PopStyleColor(2);
        ImGui::TextWrapped("%s", state.mapStatus.c_str());
        return;
    }

    if (state.mapView == MapView::Preview) {
        const bool isGta = (state.catalogMode == CatalogMode::GtaSa);
        size_t totalCount = 0;
        int32_t showId = state.draftObj.modelId;
        const char* showName = state.draftObj.name.c_str();
        if (isGta) {
            totalCount = !state.filteredGtaIds.empty()
                             ? state.filteredGtaIds.size()
                             : state.gtaObjectIds.size();
        } else {
            totalCount = !state.filteredSampIndices.empty()
                             ? state.filteredSampIndices.size()
                             : (!state.sampRegisteredIndices.empty()
                                    ? state.sampRegisteredIndices.size()
                                    : GetSampCatalog().size());
        }
        const size_t idx = (totalCount > 0) ? (state.previewIndex % totalCount) : 0;

        ImGui::Text("%s - %s", isGta ? "GTA SA" : "SAMP", GetSubCategoryLabel(state.subCategory));
        DrawMapModelSearch(state, cb, s, btnAlpha);
        ImGui::Separator();
        ImGui::TextColored(kMuted, "Urutan: %zu / %zu", totalCount > 0 ? (idx + 1) : 0, totalCount);
        ImGui::Text("Model ID: %d", showId);
        ImGui::TextWrapped("Nama: %s", showName);
        ImGui::Spacing();

        if (ImGui::Button("< Sebelumnya##prev_obj", ImVec2(halfW, 42.0f * s)) && cb.onPreviewStep) {
            cb.onPreviewStep(-1);
        }
        ImGui::SameLine();
        if (ImGui::Button("Berikutnya >##next_obj", ImVec2(halfW, 42.0f * s)) && cb.onPreviewStep) {
            cb.onPreviewStep(1);
        }

        if (ImGui::Button("-10##prev_10", ImVec2(halfW, 34.0f * s)) && cb.onPreviewStep) {
            cb.onPreviewStep(-10);
        }
        ImGui::SameLine();
        if (ImGui::Button("+10##next_10", ImVec2(halfW, 34.0f * s)) && cb.onPreviewStep) {
            cb.onPreviewStep(10);
        }

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("PILIH##preview_pick", ImVec2(-1.0f, 44.0f * s)) && cb.onPreviewPick) {
            cb.onPreviewPick();
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.12f, 0.15f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        if (ImGui::Button("BATAL##preview_cancel", ImVec2(-1.0f, 38.0f * s)) && cb.onPreviewCancel) {
            cb.onPreviewCancel();
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::TextWrapped("%s", state.mapStatus.c_str());
        return;
    }

    if (state.mapView == MapView::Transform) {
        ImGui::Text("Atur Posisi / Ukuran / Rotasi");
        ImGui::TextColored(kMuted, "ID %d - %s", state.draftObj.modelId, state.draftObj.name.c_str());
        ImGui::Separator();

        const float tfBtnH = 38.0f * s;
        BeginTouchScrollChild("##transform_scroll", ImVec2(0, -56.0f * s), s);
        const PlacedObject prevDraft = state.draftObj;
        const float prevMoveStep = state.moveStep;
        const float prevScaleStep = state.scaleStep;
        const float prevRotStep = state.rotStep;
        bool changed = false;

        // --- POSISI & KECEPATAN GERAK (0.01 - 20.0, tombol saja tanpa slider) ---
        ImGui::TextColored(kText, "Posisi  (X:%.2f  Y:%.2f  Z:%.2f)",
                           state.draftObj.pos.x, state.draftObj.pos.y, state.draftObj.pos.z);
        state.moveStep = std::clamp(state.moveStep, 0.01f, 20.0f);
        ImGui::TextColored(kMuted, "Kecepatan Gerak: %.2f (0.01 - 20.0)", state.moveStep);
        static const float kPosStepsLow[4] = { 0.01f, 0.05f, 0.1f, 0.5f };
        static const char* kPosLabelsLow[4] = { "0.01", "0.05", "0.1", "0.5" };
        static const float kPosStepsHigh[4] = { 1.0f, 5.0f, 10.0f, 20.0f };
        static const char* kPosLabelsHigh[4] = { "1", "5", "10", "20" };
        DrawStepSelector("pos_step_lo", &state.moveStep, kPosStepsLow, kPosLabelsLow, 4, btnAlpha, s);
        DrawStepSelector("pos_step_hi", &state.moveStep, kPosStepsHigh, kPosLabelsHigh, 4, btnAlpha, s);
        {
            const float sp = ImGui::GetStyle().ItemSpacing.x;
            const float qW = std::max(36.0f, (availW - sp * 3.0f) * 0.25f);
            if (ImGui::Button("-1.0##spd_m1", ImVec2(qW, 28.0f * s))) {
                state.moveStep = std::clamp(state.moveStep - 1.0f, 0.01f, 20.0f);
            }
            ImGui::SameLine();
            if (ImGui::Button("-0.1##spd_m01", ImVec2(qW, 28.0f * s))) {
                state.moveStep = std::clamp(state.moveStep - 0.1f, 0.01f, 20.0f);
            }
            ImGui::SameLine();
            if (ImGui::Button("+0.1##spd_p01", ImVec2(qW, 28.0f * s))) {
                state.moveStep = std::clamp(state.moveStep + 0.1f, 0.01f, 20.0f);
            }
            ImGui::SameLine();
            if (ImGui::Button("+1.0##spd_p1", ImVec2(qW, 28.0f * s))) {
                state.moveStep = std::clamp(state.moveStep + 1.0f, 0.01f, 20.0f);
            }

            if (ImGui::Button("-0.05##spd_m005", ImVec2(qW, 28.0f * s))) {
                state.moveStep = std::clamp(state.moveStep - 0.05f, 0.01f, 20.0f);
            }
            ImGui::SameLine();
            if (ImGui::Button("-0.01##spd_m001", ImVec2(qW, 28.0f * s))) {
                state.moveStep = std::clamp(state.moveStep - 0.01f, 0.01f, 20.0f);
            }
            ImGui::SameLine();
            if (ImGui::Button("+0.01##spd_p001", ImVec2(qW, 28.0f * s))) {
                state.moveStep = std::clamp(state.moveStep + 0.01f, 0.01f, 20.0f);
            }
            ImGui::SameLine();
            if (ImGui::Button("+0.05##spd_p005", ImVec2(qW, 28.0f * s))) {
                state.moveStep = std::clamp(state.moveStep + 0.05f, 0.01f, 20.0f);
            }
        }

        if (ImGui::Button("Maju (+Y)##pos_fwd", ImVec2(halfW, tfBtnH))) {
            state.draftObj.pos.y += state.moveStep;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Mundur (-Y)##pos_back", ImVec2(halfW, tfBtnH))) {
            state.draftObj.pos.y -= state.moveStep;
            changed = true;
        }

        if (ImGui::Button("Kiri (-X)##pos_left", ImVec2(halfW, tfBtnH))) {
            state.draftObj.pos.x -= state.moveStep;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Kanan (+X)##pos_right", ImVec2(halfW, tfBtnH))) {
            state.draftObj.pos.x += state.moveStep;
            changed = true;
        }

        if (ImGui::Button("Naik (+Z)##pos_up", ImVec2(halfW, tfBtnH))) {
            state.draftObj.pos.z += state.moveStep;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Turun (-Z)##pos_down", ImVec2(halfW, tfBtnH))) {
            state.draftObj.pos.z -= state.moveStep;
            changed = true;
        }

        if (ImGui::Button("Taruh di Depan Player##tf_player_pos", ImVec2(halfW, 34.0f * s)) && ScrollClickAllowed() && cb.onUsePlayerPosForObject) {
            cb.onUsePlayerPosForObject();
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Salin Objek##tf_copy", ImVec2(halfW, 34.0f * s)) && ScrollClickAllowed() && cb.onDuplicateCurrentObject) {
            cb.onDuplicateCurrentObject();
        }
        ImGui::PopStyleColor(2);

        // --- UKURAN / PANJANG / LEBAR / TINGGI (tombol saja) ---
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextColored(kText, "Ukuran  (L:%.2f  P:%.2f  T:%.2f)",
                           state.draftObj.scaleVec.x, state.draftObj.scaleVec.y, state.draftObj.scaleVec.z);
        static const float kScSteps[5] = { 0.05f, 0.10f, 0.25f, 0.50f, 1.0f };
        static const char* kScLabels[5] = { "0.05", "0.1", "0.25", "0.5", "1.0" };
        DrawStepSelector("sc_step", &state.scaleStep, kScSteps, kScLabels, 5, btnAlpha, s);

        if (ImGui::Button("Semua -##sc_all_dec", ImVec2(halfW, tfBtnH))) {
            state.draftObj.scaleVec.x = std::clamp(state.draftObj.scaleVec.x - state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scaleVec.y = std::clamp(state.draftObj.scaleVec.y - state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scaleVec.z = std::clamp(state.draftObj.scaleVec.z - state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scale = (state.draftObj.scaleVec.x + state.draftObj.scaleVec.y + state.draftObj.scaleVec.z) / 3.0f;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Semua +##sc_all_inc", ImVec2(halfW, tfBtnH))) {
            state.draftObj.scaleVec.x = std::clamp(state.draftObj.scaleVec.x + state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scaleVec.y = std::clamp(state.draftObj.scaleVec.y + state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scaleVec.z = std::clamp(state.draftObj.scaleVec.z + state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scale = (state.draftObj.scaleVec.x + state.draftObj.scaleVec.y + state.draftObj.scaleVec.z) / 3.0f;
            changed = true;
        }

        if (ImGui::Button("Sempit (-L)##sc_x_dec", ImVec2(halfW, tfBtnH))) {
            state.draftObj.scaleVec.x = std::clamp(state.draftObj.scaleVec.x - state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scale = (state.draftObj.scaleVec.x + state.draftObj.scaleVec.y + state.draftObj.scaleVec.z) / 3.0f;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Lebar (+L)##sc_x_inc", ImVec2(halfW, tfBtnH))) {
            state.draftObj.scaleVec.x = std::clamp(state.draftObj.scaleVec.x + state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scale = (state.draftObj.scaleVec.x + state.draftObj.scaleVec.y + state.draftObj.scaleVec.z) / 3.0f;
            changed = true;
        }

        if (ImGui::Button("Pendek (-P)##sc_y_dec", ImVec2(halfW, tfBtnH))) {
            state.draftObj.scaleVec.y = std::clamp(state.draftObj.scaleVec.y - state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scale = (state.draftObj.scaleVec.x + state.draftObj.scaleVec.y + state.draftObj.scaleVec.z) / 3.0f;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Panjang (+P)##sc_y_inc", ImVec2(halfW, tfBtnH))) {
            state.draftObj.scaleVec.y = std::clamp(state.draftObj.scaleVec.y + state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scale = (state.draftObj.scaleVec.x + state.draftObj.scaleVec.y + state.draftObj.scaleVec.z) / 3.0f;
            changed = true;
        }

        if (ImGui::Button("Pendek (-T)##sc_z_dec", ImVec2(halfW, tfBtnH))) {
            state.draftObj.scaleVec.z = std::clamp(state.draftObj.scaleVec.z - state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scale = (state.draftObj.scaleVec.x + state.draftObj.scaleVec.y + state.draftObj.scaleVec.z) / 3.0f;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Tinggi (+T)##sc_z_inc", ImVec2(halfW, tfBtnH))) {
            state.draftObj.scaleVec.z = std::clamp(state.draftObj.scaleVec.z + state.scaleStep, 0.05f, 20.0f);
            state.draftObj.scale = (state.draftObj.scaleVec.x + state.draftObj.scaleVec.y + state.draftObj.scaleVec.z) / 3.0f;
            changed = true;
        }

        if (ImGui::Button("Reset Ukuran (1.0x)##sc_reset", ImVec2(-1.0f, 32.0f * s))) {
            state.draftObj.scaleVec = { 1.0f, 1.0f, 1.0f };
            state.draftObj.scale = 1.0f;
            changed = true;
        }

        // --- ROTASI (tombol saja, tanpa slider) ---
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextColored(kText, "Rotasi  (X:%.0f  Y:%.0f  Z:%.0f)",
                           state.draftObj.rot.x, state.draftObj.rot.y, state.draftObj.rot.z);
        static const float kRotSteps[5] = { 1.0f, 5.0f, 15.0f, 45.0f, 90.0f };
        static const char* kRotLabels[5] = { "1°", "5°", "15°", "45°", "90°" };
        DrawStepSelector("rot_step", &state.rotStep, kRotSteps, kRotLabels, 5, btnAlpha, s);

        if (ImGui::Button("Putar Kiri (-Z)##rot_z_dec", ImVec2(halfW, tfBtnH))) {
            state.draftObj.rot.z = WrapDeg180(state.draftObj.rot.z - state.rotStep);
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Putar Kanan (+Z)##rot_z_inc", ImVec2(halfW, tfBtnH))) {
            state.draftObj.rot.z = WrapDeg180(state.draftObj.rot.z + state.rotStep);
            changed = true;
        }

        if (ImGui::Button("Miring Depan (-X)##rot_x_dec", ImVec2(halfW, tfBtnH))) {
            state.draftObj.rot.x = WrapDeg180(state.draftObj.rot.x - state.rotStep);
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Miring Belakang (+X)##rot_x_inc", ImVec2(halfW, tfBtnH))) {
            state.draftObj.rot.x = WrapDeg180(state.draftObj.rot.x + state.rotStep);
            changed = true;
        }

        if (ImGui::Button("Miring Kiri (-Y)##rot_y_dec", ImVec2(halfW, tfBtnH))) {
            state.draftObj.rot.y = WrapDeg180(state.draftObj.rot.y - state.rotStep);
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Miring Kanan (+Y)##rot_y_inc", ImVec2(halfW, tfBtnH))) {
            state.draftObj.rot.y = WrapDeg180(state.draftObj.rot.y + state.rotStep);
            changed = true;
        }

        if (ImGui::Button("Reset Rotasi (0°)##rot_reset", ImVec2(-1.0f, 32.0f * s))) {
            state.draftObj.rot = { 0.0f, 0.0f, 0.0f };
            changed = true;
        }

        if (!ScrollClickAllowed()) {
            state.draftObj = prevDraft;
            state.moveStep = prevMoveStep;
            state.scaleStep = prevScaleStep;
            state.rotStep = prevRotStep;
        } else if (changed && cb.onTransformChanged) {
            cb.onTransformChanged();
        }
        EndTouchScrollChild(s);

        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("SIMPAN##tf_save", ImVec2(halfW, 42.0f * s)) && cb.onTransformSave) {
            cb.onTransformSave();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.12f, 0.15f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        if (ImGui::Button("BATAL##tf_cancel", ImVec2(halfW, 42.0f * s)) && cb.onTransformCancel) {
            cb.onTransformCancel();
        }
        ImGui::PopStyleColor(2);
        ImGui::TextWrapped("%s", state.mapStatus.c_str());
    }
}

// Draws Model ID labels ONLY directly on each projected 3D object/building

static void DrawActorPropNumpad(RemoveState& state, float s) {
    const float sp = ImGui::GetStyle().ItemSpacing.x;
    const float btnW = (ImGui::GetContentRegionAvail().x - sp * 2.0f) / 3.0f;
    const float btnH = 34.0f * s;
    const char* digits[9] = { "1", "2", "3", "4", "5", "6", "7", "8", "9" };
    for (int i = 0; i < 9; ++i) {
        if (i % 3 != 0) ImGui::SameLine();
        char label[20];
        std::snprintf(label, sizeof(label), "%s##apn_%d", digits[i], i + 1);
        if (ImGui::Button(label, ImVec2(btnW, btnH))) {
            const size_t len = std::strlen(state.actorPropIdBuf);
            if (len < 7) {
                state.actorPropIdBuf[len] = digits[i][0];
                state.actorPropIdBuf[len + 1] = '\0';
            }
        }
    }
    if (ImGui::Button("CLR##apn_clr", ImVec2(btnW, btnH))) {
        state.actorPropIdBuf[0] = '\0';
    }
    ImGui::SameLine();
    if (ImGui::Button("0##apn_0", ImVec2(btnW, btnH))) {
        const size_t len = std::strlen(state.actorPropIdBuf);
        if (len < 7) {
            state.actorPropIdBuf[len] = '0';
            state.actorPropIdBuf[len + 1] = '\0';
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("DEL##apn_del", ImVec2(btnW, btnH))) {
        const size_t len = std::strlen(state.actorPropIdBuf);
        if (len > 0) state.actorPropIdBuf[len - 1] = '\0';
    }
}

static void DrawActorTab(RemoveState& state, const RemoveUiCallbacks& cb, float s) {
    const float btnAlpha = std::clamp(state.uiOpacity + 0.14f, 0.35f, 1.0f);
    const float sp = ImGui::GetStyle().ItemSpacing.x;
    const float availW = ImGui::GetContentRegionAvail().x;
    const float halfW = (availW - sp) * 0.5f;

    // Status line
    ImGui::TextColored(kMuted, "%s", state.actorStatus.c_str());
    if (!state.hasPedCreate) {
        ImGui::TextColored(kDanger, "Simbol spawn aktor belum aktif (cek log).");
    }
    ImGui::Separator();

    // ========================================================
    // 1. HOME: List Aktor Ter-spawn + Tombol Spawn Male/Female
    // ========================================================
    if (state.actorView == ActorView::Home) {
        const float thirdW = (availW - sp * 2.0f) / 3.0f;
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("+ MALE##act_go_male", ImVec2(thirdW, 38.0f * s)) && ScrollClickAllowed()) {
            if (cb.onActorSelectGender) {
                cb.onActorSelectGender(ActorGender::Male);
            } else {
                state.actorGender = ActorGender::Male;
                state.actorView = ActorView::Preview;
            }
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.75f, 0.25f, 0.55f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("+ FEMALE##act_go_female", ImVec2(thirdW, 38.0f * s)) && ScrollClickAllowed()) {
            if (cb.onActorSelectGender) {
                cb.onActorSelectGender(ActorGender::Female);
            } else {
                state.actorGender = ActorGender::Female;
                state.actorView = ActorView::Preview;
            }
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.80f, 0.55f, 0.12f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("+ SPESIAL##act_go_special", ImVec2(thirdW, 38.0f * s)) && ScrollClickAllowed()) {
            if (cb.onActorSelectGender) {
                cb.onActorSelectGender(ActorGender::Special);
            } else {
                state.actorGender = ActorGender::Special;
                state.actorView = ActorView::Preview;
            }
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::TextColored(kText, "List Aktor Ter-spawn (%zu)", state.actors.size());
        ImGui::Separator();

        BeginTouchScrollChild("##actor_home_list", ImVec2(0, 0), s);
        if (state.actors.empty()) {
            ImGui::TextColored(kMuted, "Belum ada aktor di-spawn.");
            ImGui::TextColored(kMuted, "Pilih + MALE, FEMALE, atau SPESIAL di atas.");
        } else {
            const float rowW = ImGui::GetContentRegionAvail().x;
            const float btn3W = (rowW - sp * 2.0f) / 3.0f;
            const float btnH = 30.0f * s;
            for (const PlacedActor& a : state.actors) {
                ImGui::PushID(static_cast<int>(a.id));
                const char* gTag = (a.gender == ActorGender::Special) ? "S"
                                 : (a.gender == ActorGender::Female) ? "F" : "M";
                const ImVec4 gCol = (a.gender == ActorGender::Special)
                    ? ImVec4(0.98f, 0.78f, 0.28f, 1.0f)
                    : (a.gender == ActorGender::Female)
                        ? ImVec4(0.95f, 0.55f, 0.80f, 1.0f)
                        : ImVec4(0.55f, 0.78f, 1.00f, 1.0f);
                ImGui::TextColored(gCol, "[%s]", gTag);
                ImGui::SameLine();
                if (!a.specialName.empty()) {
                    ImGui::TextColored(kText, "%s (%s)", a.name.c_str(), a.specialName.c_str());
                } else {
                    ImGui::TextColored(kText, "%s (ID:%d)", a.name.c_str(), a.modelId);
                }
                ImGui::TextColored(kMuted, "Pos: %.1f, %.1f, %.1f | RotZ: %.0f°",
                                   a.pos.x, a.pos.y, a.pos.z, a.rot.z);
                if (!a.animLabel.empty() || a.heldModelId > 0) {
                    const char* aLbl = a.animLabel.empty() ? "-" : a.animLabel.c_str();
                    const char* hLbl = a.heldModelId > 0 ? (a.heldName.empty() ? "Objek" : a.heldName.c_str()) : "-";
                    ImGui::TextColored(kSuccess, "Anim: %s | Pegang: %s", aLbl, hLbl);
                }

                if (ImGui::Button("Atur##act_edit", ImVec2(btn3W, btnH)) && ScrollClickAllowed() && cb.onEditActor) {
                    cb.onEditActor(a.id);
                }
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kText);
                if (ImGui::Button("Salin##act_dup", ImVec2(btn3W, btnH)) && ScrollClickAllowed() && cb.onDuplicateActor) {
                    cb.onDuplicateActor(a.id);
                }
                ImGui::PopStyleColor(2);
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kDanger, btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kText);
                if (ImGui::Button("Hapus##act_del", ImVec2(btn3W, btnH)) && ScrollClickAllowed() && cb.onDeleteActor) {
                    cb.onDeleteActor(a.id);
                }
                ImGui::PopStyleColor(2);
                ImGui::Separator();
                ImGui::PopID();
            }
        }
        EndTouchScrollChild(s);
        return;
    }

    // ========================================================
    // 2. PREVIEW: Live preview aktor (Sebelumnya / Berikutnya / PILIH / BATAL)
    // ========================================================
    if (state.actorView == ActorView::Preview) {
        const float tabH = 34.0f * s;
        const float thirdW = (availW - sp * 2.0f) / 3.0f;
        if (DrawSegTab("MALE##act_prev_tab_m", state.actorGender == ActorGender::Male, state.uiOpacity, tabH, thirdW)) {
            if (state.actorGender != ActorGender::Male) {
                if (cb.onActorSelectGender) cb.onActorSelectGender(ActorGender::Male);
                else state.actorGender = ActorGender::Male;
            }
        }
        ImGui::SameLine();
        if (DrawSegTab("FEMALE##act_prev_tab_f", state.actorGender == ActorGender::Female, state.uiOpacity, tabH, thirdW)) {
            if (state.actorGender != ActorGender::Female) {
                if (cb.onActorSelectGender) cb.onActorSelectGender(ActorGender::Female);
                else state.actorGender = ActorGender::Female;
            }
        }
        ImGui::SameLine();
        if (DrawSegTab("SPESIAL##act_prev_tab_s", state.actorGender == ActorGender::Special, state.uiOpacity, tabH, thirdW)) {
            if (state.actorGender != ActorGender::Special) {
                if (cb.onActorSelectGender) cb.onActorSelectGender(ActorGender::Special);
                else state.actorGender = ActorGender::Special;
            }
        }
        ImGui::Separator();

        if (state.actorGender == ActorGender::Special) {
            const size_t totalCount = kSpecialPedCount;
            const size_t idx = (totalCount > 0) ? (state.actorPreviewIndex % totalCount) : 0;
            const char* showSpecial = (totalCount > 0) ? kSpecialPeds[idx].specialName : "";
            const char* showName = (totalCount > 0) ? kSpecialPeds[idx].name : state.actorPreviewName.c_str();
            const char* showTag = (totalCount > 0) ? kSpecialPeds[idx].tag : state.actorPreviewTag.c_str();

            ImGui::TextColored(ImVec4(0.98f, 0.78f, 0.28f, 1.0f), "Preview SPESIAL (slot 290-299)");
            ImGui::TextColored(kMuted, "Urutan: %zu / %zu", totalCount > 0 ? (idx + 1) : 0, totalCount);
            ImGui::Text("Model: %s  [%s]", showSpecial, showTag);
            ImGui::TextWrapped("Nama: %s", showName);
        } else {
            const PedCatalogEntry* list = (state.actorGender == ActorGender::Female) ? kFemalePeds : kMalePeds;
            const size_t totalCount = (state.actorGender == ActorGender::Female) ? kFemalePedCount : kMalePedCount;
            const size_t idx = (totalCount > 0) ? (state.actorPreviewIndex % totalCount) : 0;
            const char* genderLabel = (state.actorGender == ActorGender::Female) ? "FEMALE" : "MALE";
            const int32_t showId = (totalCount > 0) ? list[idx].modelId : state.actorPreviewModelId;
            const char* showName = (totalCount > 0) ? list[idx].name : state.actorPreviewName.c_str();
            const char* showTag = (totalCount > 0) ? list[idx].tag : state.actorPreviewTag.c_str();

            ImGui::TextColored(kAccent, "Preview %s", genderLabel);
            ImGui::TextColored(kMuted, "Urutan: %zu / %zu", totalCount > 0 ? (idx + 1) : 0, totalCount);
            ImGui::Text("Skin ID: %d  [%s]", showId, showTag);
            ImGui::TextWrapped("Nama: %s", showName);
        }
        ImGui::Spacing();

        if (ImGui::Button("< Sebelumnya##act_prev_obj", ImVec2(halfW, 42.0f * s)) && cb.onActorPreviewStep) {
            cb.onActorPreviewStep(-1);
        }
        ImGui::SameLine();
        if (ImGui::Button("Berikutnya >##act_next_obj", ImVec2(halfW, 42.0f * s)) && cb.onActorPreviewStep) {
            cb.onActorPreviewStep(1);
        }

        if (ImGui::Button("-5##act_prev_5", ImVec2(halfW, 34.0f * s)) && cb.onActorPreviewStep) {
            cb.onActorPreviewStep(-5);
        }
        ImGui::SameLine();
        if (ImGui::Button("+5##act_next_5", ImVec2(halfW, 34.0f * s)) && cb.onActorPreviewStep) {
            cb.onActorPreviewStep(5);
        }

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("PILIH##act_preview_pick", ImVec2(-1.0f, 44.0f * s)) && cb.onActorPreviewPick) {
            cb.onActorPreviewPick();
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.12f, 0.15f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        if (ImGui::Button("BATAL##act_preview_cancel", ImVec2(-1.0f, 38.0f * s)) && cb.onActorPreviewCancel) {
            cb.onActorPreviewCancel();
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::TextWrapped("%s", state.actorStatus.c_str());
        return;
    }

    // ========================================================
    // 2b. CATALOG (fallback lama)
    // ========================================================
    if (state.actorView == ActorView::Catalog) {
        if (ImGui::Button("< Kembali##act_cat_back", ImVec2(availW, 32.0f * s)) && ScrollClickAllowed()) {
            state.actorView = ActorView::Home;
            return;
        }
        ImGui::Spacing();
        const float tabH = 34.0f * s;
        const float thirdW = (availW - sp * 2.0f) / 3.0f;
        if (DrawSegTab("MALE##act_tab_m", state.actorGender == ActorGender::Male, state.uiOpacity, tabH, thirdW)) {
            state.actorGender = ActorGender::Male;
        }
        ImGui::SameLine();
        if (DrawSegTab("FEMALE##act_tab_f", state.actorGender == ActorGender::Female, state.uiOpacity, tabH, thirdW)) {
            state.actorGender = ActorGender::Female;
        }
        ImGui::SameLine();
        if (DrawSegTab("SPESIAL##act_tab_s", state.actorGender == ActorGender::Special, state.uiOpacity, tabH, thirdW)) {
            state.actorGender = ActorGender::Special;
        }
        ImGui::Separator();

        BeginTouchScrollChild("##actor_cat_list", ImVec2(0, 0), s);
        const float rowW = ImGui::GetContentRegionAvail().x;
        const float spawnBtnW = 86.0f * s;
        if (state.actorGender == ActorGender::Special) {
            for (size_t i = 0; i < kSpecialPedCount; ++i) {
                ImGui::PushID(static_cast<int>(i));
                const SpecialPedCatalogEntry& e = kSpecialPeds[i];
                ImGui::BeginGroup();
                ImGui::TextColored(kText, "%s", e.name);
                ImGui::TextColored(ImVec4(0.98f, 0.78f, 0.28f, 1.0f), "Model: %s  [%s]", e.specialName, e.tag);
                ImGui::EndGroup();
                ImGui::SameLine(rowW - spawnBtnW);
                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.80f, 0.55f, 0.12f, 1.0f), btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kText);
                if (ImGui::Button("SPAWN##act_spw_sp", ImVec2(spawnBtnW, 36.0f * s)) && ScrollClickAllowed() && cb.onSpawnSpecialActor) {
                    cb.onSpawnSpecialActor(e.specialName, e.name);
                }
                ImGui::PopStyleColor(2);
                ImGui::Separator();
                ImGui::PopID();
            }
        } else {
            const PedCatalogEntry* list = (state.actorGender == ActorGender::Female) ? kFemalePeds : kMalePeds;
            const size_t count = (state.actorGender == ActorGender::Female) ? kFemalePedCount : kMalePedCount;
            for (size_t i = 0; i < count; ++i) {
                ImGui::PushID(static_cast<int>(i));
                const PedCatalogEntry& e = list[i];
                ImGui::BeginGroup();
                ImGui::TextColored(kText, "%s", e.name);
                ImGui::TextColored(kMuted, "ID: %d  [%s]", e.modelId, e.tag);
                ImGui::EndGroup();
                ImGui::SameLine(rowW - spawnBtnW);
                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kText);
                if (ImGui::Button("SPAWN##act_spw", ImVec2(spawnBtnW, 36.0f * s)) && ScrollClickAllowed() && cb.onSpawnActor) {
                    cb.onSpawnActor(e.modelId, e.name, state.actorGender);
                }
                ImGui::PopStyleColor(2);
                ImGui::Separator();
                ImGui::PopID();
            }
        }
        EndTouchScrollChild(s);
        return;
    }

    // ========================================================
    // 3. ANIMS: Pilihan Animasi Lengkap
    // ========================================================
    if (state.actorView == ActorView::Anims) {
        if (ImGui::Button("< Kembali ke Posisi##act_anim_back", ImVec2(halfW, 32.0f * s)) && ScrollClickAllowed()) {
            state.actorView = ActorView::Transform;
            return;
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kDanger, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Stop Anim##act_anim_stop", ImVec2(halfW, 32.0f * s)) && ScrollClickAllowed() && cb.onActorClearAnim) {
            cb.onActorClearAnim();
        }
        ImGui::PopStyleColor(2);

        ImGui::TextColored(kSuccess, "Aktif: %s",
                           state.draftActor.animLabel.empty() ? "(Tidak ada)" : state.draftActor.animLabel.c_str());

        // Filter kategori anim (2 baris rapi)
        const int perRow = 3;
        const float catW = (availW - sp * (perRow - 1)) / perRow;
        for (int c = 0; c < kAnimCategoryCount; ++c) {
            if (c % perRow != 0) ImGui::SameLine();
            char cid[48];
            std::snprintf(cid, sizeof(cid), "%s##acat_%d", kAnimCategories[c], c);
            if (DrawSegTab(cid, state.actorAnimCategoryIdx == c, state.uiOpacity, 28.0f * s, catW)) {
                state.actorAnimCategoryIdx = c;
            }
        }
        ImGui::Separator();

        const char* filterCat = (state.actorAnimCategoryIdx > 0 && state.actorAnimCategoryIdx < kAnimCategoryCount)
            ? kAnimCategories[state.actorAnimCategoryIdx]
            : nullptr;

        BeginTouchScrollChild("##actor_anim_list", ImVec2(0, 0), s);
        const float rowW = ImGui::GetContentRegionAvail().x;
        for (size_t i = 0; i < kActorAnimCount; ++i) {
            const AnimCatalogEntry& a = kActorAnims[i];
            if (filterCat && std::strcmp(a.category, filterCat) != 0) continue;
            ImGui::PushID(static_cast<int>(i));
            const bool active = (state.draftActor.animBlock == a.block && state.draftActor.animName == a.name);
            ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(active ? kSuccess : ImVec4(0.18f, 0.21f, 0.29f, 1.0f), btnAlpha));
            ImGui::PushStyleColor(ImGuiCol_Text, active ? ImVec4(0.05f, 0.08f, 0.12f, 1.0f) : kText);
            char lbl[96];
            std::snprintf(lbl, sizeof(lbl), "%s  (%s)##anim_pick", a.label, a.block);
            if (ImGui::Button(lbl, ImVec2(rowW, 34.0f * s)) && ScrollClickAllowed() && cb.onActorApplyAnim) {
                cb.onActorApplyAnim(a.block, a.name, a.label, a.loop);
            }
            ImGui::PopStyleColor(2);
            ImGui::PopID();
        }
        EndTouchScrollChild(s);
        return;
    }

    // ========================================================
    // 4. PROPS: Pegang Objek (Obeng, Sapu, dll. + ID Manual)
    // ========================================================
    if (state.actorView == ActorView::Props) {
        if (ImGui::Button("< Kembali ke Posisi##act_prop_back", ImVec2(halfW, 32.0f * s)) && ScrollClickAllowed()) {
            state.actorView = ActorView::Transform;
            state.showActorPropNumpad = false;
            return;
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kDanger, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Lepas Objek##act_prop_clr", ImVec2(halfW, 32.0f * s)) && ScrollClickAllowed() && cb.onActorClearHeldProp) {
            cb.onActorClearHeldProp();
        }
        ImGui::PopStyleColor(2);

        ImGui::TextColored(kSuccess, "Dipegang: %s",
                           state.draftActor.heldModelId > 0 ? state.draftActor.heldName.c_str() : "(Kosong)");

        // Pilih tangan
        if (DrawSegTab("Tangan Kanan##hand_r", state.draftActor.heldHand == 0, state.uiOpacity, 30.0f * s, halfW)) {
            state.draftActor.heldHand = 0;
            if (state.draftActor.heldModelId > 0 && cb.onActorSetHeldProp) {
                cb.onActorSetHeldProp(state.draftActor.heldModelId, state.draftActor.heldName.c_str(), 0,
                                      state.draftActor.heldOffset.x, state.draftActor.heldOffset.y, state.draftActor.heldOffset.z,
                                      state.draftActor.heldRot.x, state.draftActor.heldRot.y, state.draftActor.heldRot.z);
            }
        }
        ImGui::SameLine();
        if (DrawSegTab("Tangan Kiri##hand_l", state.draftActor.heldHand == 1, state.uiOpacity, 30.0f * s, halfW)) {
            state.draftActor.heldHand = 1;
            if (state.draftActor.heldModelId > 0 && cb.onActorSetHeldProp) {
                cb.onActorSetHeldProp(state.draftActor.heldModelId, state.draftActor.heldName.c_str(), 1,
                                      state.draftActor.heldOffset.x, state.draftActor.heldOffset.y, state.draftActor.heldOffset.z,
                                      state.draftActor.heldRot.x, state.draftActor.heldRot.y, state.draftActor.heldRot.z);
            }
        }

        // Input ID objek manual (GTA SA / SAMP)
        ImGui::Spacing();
        const float numToggleW = 68.0f * s;
        const float applyW = 74.0f * s;
        const float dispW = availW - numToggleW - applyW - sp * 2.0f;
        char idDisp[32];
        std::snprintf(idDisp, sizeof(idDisp), "ID: %s", state.actorPropIdBuf[0] ? state.actorPropIdBuf : "-");
        ImGui::Button(idDisp, ImVec2(dispW, 30.0f * s));
        ImGui::SameLine();
        if (ImGui::Button(state.showActorPropNumpad ? "Tutup##apn_tgl" : "0-9##apn_tgl", ImVec2(numToggleW, 30.0f * s))) {
            state.showActorPropNumpad = !state.showActorPropNumpad;
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Pakai##apn_use", ImVec2(applyW, 30.0f * s)) && cb.onActorSetHeldProp) {
            const int32_t mid = std::atoi(state.actorPropIdBuf);
            if (mid > 0) {
                char customName[32];
                std::snprintf(customName, sizeof(customName), "Objek #%d", mid);
                cb.onActorSetHeldProp(mid, customName, state.draftActor.heldHand, 0.04f, 0.02f, 0.0f, 0.0f, 0.0f, 0.0f);
                state.showActorPropNumpad = false;
            }
        }
        ImGui::PopStyleColor(2);
        if (state.showActorPropNumpad) {
            DrawActorPropNumpad(state, s);
        }
        ImGui::Separator();

        BeginTouchScrollChild("##actor_prop_list", ImVec2(0, 0), s);
        const float rowW = ImGui::GetContentRegionAvail().x;
        const float rowHalf = (rowW - sp) * 0.5f;

        // Atur Posisi & Rotasi Objek Pegangan (muncul saat ada objek dipilih)
        if (state.draftActor.heldModelId > 0) {
            static float s_propPosStep = 0.05f;
            static float s_propRotStep = 15.0f;
            bool propChanged = false;

            ImGui::TextColored(kAccent, "Atur Objek Pegangan: %s", state.draftActor.heldName.c_str());
            ImGui::TextColored(kMuted, "Pos: %.2f, %.2f, %.2f | Rot: %.0f, %.0f, %.0f",
                               state.draftActor.heldOffset.x,
                               state.draftActor.heldOffset.y,
                               state.draftActor.heldOffset.z,
                               state.draftActor.heldRot.x,
                               state.draftActor.heldRot.y,
                               state.draftActor.heldRot.z);

            static const float kPropPosSteps[5] = { 0.01f, 0.02f, 0.05f, 0.10f, 0.25f };
            static const char* kPropPosLabels[5] = { "0.01", "0.02", "0.05", "0.10", "0.25" };
            DrawStepSelector("prop_pos_step", &s_propPosStep, kPropPosSteps, kPropPosLabels, 5, btnAlpha, s);

            if (ImGui::Button("X -##hp_xm", ImVec2(rowHalf, 30.0f * s))) { state.draftActor.heldOffset.x -= s_propPosStep; propChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("X +##hp_xp", ImVec2(rowHalf, 30.0f * s))) { state.draftActor.heldOffset.x += s_propPosStep; propChanged = true; }

            if (ImGui::Button("Y -##hp_ym", ImVec2(rowHalf, 30.0f * s))) { state.draftActor.heldOffset.y -= s_propPosStep; propChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("Y +##hp_yp", ImVec2(rowHalf, 30.0f * s))) { state.draftActor.heldOffset.y += s_propPosStep; propChanged = true; }

            if (ImGui::Button("Z -##hp_zm", ImVec2(rowHalf, 30.0f * s))) { state.draftActor.heldOffset.z -= s_propPosStep; propChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("Z +##hp_zp", ImVec2(rowHalf, 30.0f * s))) { state.draftActor.heldOffset.z += s_propPosStep; propChanged = true; }

            static const float kPropRotSteps[4] = { 5.0f, 15.0f, 45.0f, 90.0f };
            static const char* kPropRotLabels[4] = { "5", "15", "45", "90" };
            DrawStepSelector("prop_rot_step", &s_propRotStep, kPropRotSteps, kPropRotLabels, 4, btnAlpha, s);

            if (ImGui::Button("RX -##hp_rxm", ImVec2(rowHalf, 28.0f * s))) { state.draftActor.heldRot.x = std::fmod(state.draftActor.heldRot.x - s_propRotStep + 360.0f, 360.0f); propChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("RX +##hp_rxp", ImVec2(rowHalf, 28.0f * s))) { state.draftActor.heldRot.x = std::fmod(state.draftActor.heldRot.x + s_propRotStep, 360.0f); propChanged = true; }

            if (ImGui::Button("RY -##hp_rym", ImVec2(rowHalf, 28.0f * s))) { state.draftActor.heldRot.y = std::fmod(state.draftActor.heldRot.y - s_propRotStep + 360.0f, 360.0f); propChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("RY +##hp_ryp", ImVec2(rowHalf, 28.0f * s))) { state.draftActor.heldRot.y = std::fmod(state.draftActor.heldRot.y + s_propRotStep, 360.0f); propChanged = true; }

            if (ImGui::Button("RZ -##hp_rzm", ImVec2(rowHalf, 28.0f * s))) { state.draftActor.heldRot.z = std::fmod(state.draftActor.heldRot.z - s_propRotStep + 360.0f, 360.0f); propChanged = true; }
            ImGui::SameLine();
            if (ImGui::Button("RZ +##hp_rzp", ImVec2(rowHalf, 28.0f * s))) { state.draftActor.heldRot.z = std::fmod(state.draftActor.heldRot.z + s_propRotStep, 360.0f); propChanged = true; }

            if (ImGui::Button("Reset Posisi & Rotasi##hp_rst", ImVec2(rowW, 28.0f * s))) {
                state.draftActor.heldOffset = { 0.04f, 0.02f, 0.0f };
                state.draftActor.heldRot = { 0.0f, 0.0f, 0.0f };
                propChanged = true;
            }

            if (propChanged && cb.onActorSetHeldProp) {
                cb.onActorSetHeldProp(state.draftActor.heldModelId, state.draftActor.heldName.c_str(),
                                      state.draftActor.heldHand,
                                      state.draftActor.heldOffset.x, state.draftActor.heldOffset.y, state.draftActor.heldOffset.z,
                                      state.draftActor.heldRot.x, state.draftActor.heldRot.y, state.draftActor.heldRot.z);
            }
            ImGui::Separator();
        }

        for (size_t i = 0; i < kHeldPropCount; ++i) {
            const HeldPropEntry& p = kHeldProps[i];
            ImGui::PushID(static_cast<int>(i));
            const bool active = (state.draftActor.heldModelId == p.modelId);
            ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(active ? kSuccess : ImVec4(0.18f, 0.21f, 0.29f, 1.0f), btnAlpha));
            ImGui::PushStyleColor(ImGuiCol_Text, active ? ImVec4(0.05f, 0.08f, 0.12f, 1.0f) : kText);
            char lbl[128];
            if (p.animLabel && p.animLabel[0]) {
                std::snprintf(lbl, sizeof(lbl), "%s (ID:%d) • %s##prop_pick", p.name, p.modelId, p.animLabel);
            } else {
                std::snprintf(lbl, sizeof(lbl), "%s (ID:%d)##prop_pick", p.name, p.modelId);
            }
            if (ImGui::Button(lbl, ImVec2(rowW, 34.0f * s)) && ScrollClickAllowed() && cb.onActorSetHeldProp) {
                cb.onActorSetHeldProp(p.modelId, p.name, state.draftActor.heldHand,
                                      p.offX, p.offY, p.offZ, p.rotX, p.rotY, p.rotZ);
                if (p.animBlock && p.animBlock[0] && p.animName && p.animName[0] && cb.onActorApplyAnim) {
                    cb.onActorApplyAnim(p.animBlock, p.animName, p.animLabel ? p.animLabel : p.animName, true);
                }
            }
            ImGui::PopStyleColor(2);
            ImGui::PopID();
        }
        EndTouchScrollChild(s);
        return;
    }

    // ========================================================
    // 5. TRANSFORM: Posisi + Rotasi (TANPA SCALE) + Anim + Pegang
    // ========================================================
    BeginTouchScrollChild("##actor_transform_scroll", ImVec2(0, 0), s);
    const float tfW = ImGui::GetContentRegionAvail().x;
    const float tfHalf = (tfW - sp) * 0.5f;
    const float tfBtnH = 34.0f * s;
    bool changed = false;

    const char* gTag = (state.draftActor.gender == ActorGender::Special) ? "SPESIAL"
                     : (state.draftActor.gender == ActorGender::Female) ? "FEMALE" : "MALE";
    ImGui::TextColored(kText, "Atur Aktor: %s", state.draftActor.name.c_str());
    if (!state.draftActor.specialName.empty()) {
        ImGui::TextColored(ImVec4(0.98f, 0.78f, 0.28f, 1.0f), "Model: %s  [%s]", state.draftActor.specialName.c_str(), gTag);
    } else {
        ImGui::TextColored(kMuted, "ID: %d  [%s]", state.draftActor.modelId, gTag);
    }
    ImGui::Separator();

    // --- ANIM & PEGANG OBJEK ---
    char animBtn[80];
    std::snprintf(animBtn, sizeof(animBtn), "Anim: %s##act_open_anim",
                  state.draftActor.animLabel.empty() ? "Pilih..." : state.draftActor.animLabel.c_str());
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.18f, 0.36f, 0.58f, 1.0f), btnAlpha));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    if (ImGui::Button(animBtn, ImVec2(tfW, 36.0f * s)) && ScrollClickAllowed()) {
        state.actorView = ActorView::Anims;
    }
    ImGui::PopStyleColor(2);

    char propBtn[80];
    std::snprintf(propBtn, sizeof(propBtn), "Pegang Objek: %s##act_open_prop",
                  state.draftActor.heldModelId > 0 ? state.draftActor.heldName.c_str() : "Pilih...");
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.24f, 0.52f, 1.0f), btnAlpha));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    if (ImGui::Button(propBtn, ImVec2(tfW, 36.0f * s)) && ScrollClickAllowed()) {
        state.actorView = ActorView::Props;
    }
    ImGui::PopStyleColor(2);

    // --- POSISI ---
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kText, "Posisi  (X:%.2f  Y:%.2f  Z:%.2f)",
                       state.draftActor.pos.x, state.draftActor.pos.y, state.draftActor.pos.z);
    ImGui::TextColored(kMuted, "Kecepatan gerak: %.2f (0.01 - 20.0)", state.moveStep);
    static const float kMoveSteps[6] = { 0.01f, 0.10f, 0.50f, 2.0f, 5.0f, 20.0f };
    static const char* kMoveLabels[6] = { "0.01", "0.1", "0.5", "2", "5", "20" };
    DrawStepSelector("act_mv_step", &state.moveStep, kMoveSteps, kMoveLabels, 6, btnAlpha, s);
    {
        const float qW = (tfW - sp * 3.0f) / 4.0f;
        if (ImGui::Button("-1.0##act_spd_m1", ImVec2(qW, 28.0f * s))) {
            state.moveStep = std::clamp(state.moveStep - 1.0f, 0.01f, 20.0f);
        }
        ImGui::SameLine();
        if (ImGui::Button("-0.1##act_spd_m01", ImVec2(qW, 28.0f * s))) {
            state.moveStep = std::clamp(state.moveStep - 0.1f, 0.01f, 20.0f);
        }
        ImGui::SameLine();
        if (ImGui::Button("+0.1##act_spd_p01", ImVec2(qW, 28.0f * s))) {
            state.moveStep = std::clamp(state.moveStep + 0.1f, 0.01f, 20.0f);
        }
        ImGui::SameLine();
        if (ImGui::Button("+1.0##act_spd_p1", ImVec2(qW, 28.0f * s))) {
            state.moveStep = std::clamp(state.moveStep + 1.0f, 0.01f, 20.0f);
        }

        if (ImGui::Button("-0.05##act_spd_m005", ImVec2(qW, 28.0f * s))) {
            state.moveStep = std::clamp(state.moveStep - 0.05f, 0.01f, 20.0f);
        }
        ImGui::SameLine();
        if (ImGui::Button("-0.01##act_spd_m001", ImVec2(qW, 28.0f * s))) {
            state.moveStep = std::clamp(state.moveStep - 0.01f, 0.01f, 20.0f);
        }
        ImGui::SameLine();
        if (ImGui::Button("+0.01##act_spd_p001", ImVec2(qW, 28.0f * s))) {
            state.moveStep = std::clamp(state.moveStep + 0.01f, 0.01f, 20.0f);
        }
        ImGui::SameLine();
        if (ImGui::Button("+0.05##act_spd_p005", ImVec2(qW, 28.0f * s))) {
            state.moveStep = std::clamp(state.moveStep + 0.05f, 0.01f, 20.0f);
        }
    }

    if (ImGui::Button("Maju (+Y)##act_fwd", ImVec2(tfHalf, tfBtnH))) {
        state.draftActor.pos.y += state.moveStep;
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Mundur (-Y)##act_back", ImVec2(tfHalf, tfBtnH))) {
        state.draftActor.pos.y -= state.moveStep;
        changed = true;
    }
    if (ImGui::Button("Kiri (-X)##act_left", ImVec2(tfHalf, tfBtnH))) {
        state.draftActor.pos.x -= state.moveStep;
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Kanan (+X)##act_right", ImVec2(tfHalf, tfBtnH))) {
        state.draftActor.pos.x += state.moveStep;
        changed = true;
    }
    if (ImGui::Button("Naik (+Z)##act_up", ImVec2(tfHalf, tfBtnH))) {
        state.draftActor.pos.z += state.moveStep;
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Turun (-Z)##act_down", ImVec2(tfHalf, tfBtnH))) {
        state.draftActor.pos.z -= state.moveStep;
        changed = true;
    }

    if (ImGui::Button("Taruh di Depan Player##act_player_pos", ImVec2(tfW, 34.0f * s)) && ScrollClickAllowed() && cb.onActorUsePlayerPos) {
        cb.onActorUsePlayerPos();
    }

    // --- ROTASI (TANPA SCALE) ---
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(kText, "Rotasi / Arah Hadap  (Z: %.1f°)", state.draftActor.rot.z);
    static const float kRotSteps[5] = { 1.0f, 5.0f, 15.0f, 45.0f, 90.0f };
    static const char* kRotLabels[5] = { "1", "5", "15", "45", "90" };
    DrawStepSelector("act_rot_step", &state.rotStep, kRotSteps, kRotLabels, 5, btnAlpha, s);

    if (ImGui::Button("Putar Kiri (-Z)##act_rot_l", ImVec2(tfHalf, tfBtnH))) {
        state.draftActor.rot.z = std::fmod(state.draftActor.rot.z - state.rotStep + 360.0f, 360.0f);
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Putar Kanan (+Z)##act_rot_r", ImVec2(tfHalf, tfBtnH))) {
        state.draftActor.rot.z = std::fmod(state.draftActor.rot.z + state.rotStep, 360.0f);
        changed = true;
    }
    if (ImGui::Button("Reset Arah (0°)##act_rot_rst", ImVec2(tfW, 30.0f * s))) {
        state.draftActor.rot.x = 0.0f;
        state.draftActor.rot.y = 0.0f;
        state.draftActor.rot.z = 0.0f;
        changed = true;
    }

    if (changed && cb.onActorTransformChanged) {
        cb.onActorTransformChanged();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    if (ImGui::Button("Simpan Aktor##act_save", ImVec2(tfHalf, 38.0f * s)) && ScrollClickAllowed() && cb.onActorSave) {
        cb.onActorSave();
    }
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kDanger, btnAlpha));
    ImGui::PushStyleColor(ImGuiCol_Text, kText);
    if (ImGui::Button(state.editingExistingActor ? "Batal##act_cancel" : "Batal & Hapus##act_cancel", ImVec2(tfHalf, 38.0f * s))
        && ScrollClickAllowed() && cb.onActorCancel) {
        cb.onActorCancel();
    }
    ImGui::PopStyleColor(2);

    if (state.editingExistingActor) {
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Salin Aktor##act_tf_dup", ImVec2(tfW, 34.0f * s)) && ScrollClickAllowed() && cb.onDuplicateActor) {
            cb.onDuplicateActor(state.draftActor.id);
        }
        ImGui::PopStyleColor(2);
    }

    EndTouchScrollChild(s);
}


static void DrawVehicleTab(RemoveState& state, const RemoveUiCallbacks& cb, float s) {
    const float btnAlpha = std::clamp(0.45f + state.uiOpacity * 0.55f, 0.35f, 1.0f);
    BeginTouchScrollChild("##veh_scroll", ImGui::GetContentRegionAvail(), s);

    const float availW = ImGui::GetContentRegionAvail().x;
    const float spacingX = ImGui::GetStyle().ItemSpacing.x;

    // Status bar
    ImGui::TextColored(kMuted, "%s", state.vehicleStatus.c_str());
    if (!state.hasVehicleCreate) {
        ImGui::TextColored(kDanger, "Simbol kendaraan belum siap (cek log).");
    }
    ImGui::Spacing();

    if (state.vehicleView == VehicleView::Home) {
        ImGui::TextColored(kText, "KATEGORI KENDARAAN");
        ImGui::Spacing();

        const float halfW = (availW - spacingX) * 0.5f;
        const float catH = 44.0f * s;

        auto drawCatBtn = [&](const char* label, const char* id, VehicleCategory cat, const ImVec4& col) {
            ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(col, btnAlpha));
            ImGui::PushStyleColor(ImGuiCol_Text, kText);
            if (ImGui::Button((std::string(label) + "##" + id).c_str(), ImVec2(halfW, catH)) && ScrollClickAllowed()) {
                state.vehicleCategory = cat;
                state.vehicleView = VehicleView::Catalog;
                if (cb.onVehicleSelectCategory) cb.onVehicleSelectCategory(cat);
            }
            ImGui::PopStyleColor(2);
        };

        drawCatBtn("MOTOR", "veh_cat_motor", VehicleCategory::Motor, ImVec4(0.18f, 0.44f, 0.68f, 1.0f));
        ImGui::SameLine();
        drawCatBtn("MOBIL", "veh_cat_mobil", VehicleCategory::Mobil, ImVec4(0.24f, 0.52f, 0.36f, 1.0f));

        drawCatBtn("PESAWAT", "veh_cat_pesawat", VehicleCategory::Pesawat, ImVec4(0.46f, 0.34f, 0.68f, 1.0f));
        ImGui::SameLine();
        drawCatBtn("PERAHU", "veh_cat_perahu", VehicleCategory::Perahu, ImVec4(0.12f, 0.52f, 0.56f, 1.0f));

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Text("Kendaraan Terpasang (%zu)", state.vehicles.size());
        if (state.vehicles.empty()) {
            ImGui::TextColored(kMuted, "Belum ada kendaraan di-spawn.");
        } else {
            for (const PlacedVehicle& v : state.vehicles) {
                ImGui::PushID(static_cast<int>(v.id));
                const float rowBtnW = 58.0f * s;
                const float infoW = availW - rowBtnW * 2.0f - spacingX * 2.0f;
                ImGui::BeginGroup();
                ImGui::Text("%s (%d)", v.name.c_str(), static_cast<int>(v.modelId));
                ImGui::TextColored(kMuted, "%s | %.1f, %.1f, %.1f",
                                   GetVehicleCategoryLabel(v.category), v.pos.x, v.pos.y, v.pos.z);
                ImGui::EndGroup();
                ImGui::SameLine(ImGui::GetCursorPosX() + std::max(0.0f, infoW - ImGui::GetItemRectSize().x));

                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kText);
                if (ImGui::Button("Edit", ImVec2(rowBtnW, 30.0f * s)) && ScrollClickAllowed() && cb.onEditVehicle) {
                    cb.onEditVehicle(v.id);
                }
                ImGui::PopStyleColor(2);
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kDanger, btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kText);
                if (ImGui::Button("Hapus", ImVec2(rowBtnW, 30.0f * s)) && ScrollClickAllowed() && cb.onDeleteVehicle) {
                    cb.onDeleteVehicle(v.id);
                }
                ImGui::PopStyleColor(2);
                ImGui::Separator();
                ImGui::PopID();
            }
        }
    } else if (state.vehicleView == VehicleView::Catalog) {
        if (ImGui::Button("< Kembali##veh_back", ImVec2(110.0f * s, 32.0f * s)) && ScrollClickAllowed()) {
            state.vehicleView = VehicleView::Home;
        }
        ImGui::SameLine();
        ImGui::TextColored(kText, "Katalog: %s", GetVehicleCategoryLabel(state.vehicleCategory));
        ImGui::Spacing();

        const float catTabW = (availW - spacingX * 3.0f) / 4.0f;
        const float catTabH = 30.0f * s;
        if (DrawSegTab("MOTOR##vt_m", state.vehicleCategory == VehicleCategory::Motor, state.uiOpacity, catTabH, catTabW) && ScrollClickAllowed()) {
            state.vehicleCategory = VehicleCategory::Motor;
            if (cb.onVehicleSelectCategory) cb.onVehicleSelectCategory(state.vehicleCategory);
        }
        ImGui::SameLine();
        if (DrawSegTab("MOBIL##vt_c", state.vehicleCategory == VehicleCategory::Mobil, state.uiOpacity, catTabH, catTabW) && ScrollClickAllowed()) {
            state.vehicleCategory = VehicleCategory::Mobil;
            if (cb.onVehicleSelectCategory) cb.onVehicleSelectCategory(state.vehicleCategory);
        }
        ImGui::SameLine();
        if (DrawSegTab("PESAWAT##vt_p", state.vehicleCategory == VehicleCategory::Pesawat, state.uiOpacity, catTabH, catTabW) && ScrollClickAllowed()) {
            state.vehicleCategory = VehicleCategory::Pesawat;
            if (cb.onVehicleSelectCategory) cb.onVehicleSelectCategory(state.vehicleCategory);
        }
        ImGui::SameLine();
        if (DrawSegTab("PERAHU##vt_b", state.vehicleCategory == VehicleCategory::Perahu, state.uiOpacity, catTabH, catTabW) && ScrollClickAllowed()) {
            state.vehicleCategory = VehicleCategory::Perahu;
            if (cb.onVehicleSelectCategory) cb.onVehicleSelectCategory(state.vehicleCategory);
        }
        ImGui::Spacing();

        size_t count = 0;
        const VehicleCatalogEntry* list = GetVehicleCatalogList(state.vehicleCategory, count);
        for (size_t i = 0; i < count; ++i) {
            const VehicleCatalogEntry& e = list[i];
            ImGui::PushID(static_cast<int>(e.modelId));
            char label[128];
            std::snprintf(label, sizeof(label), "%s  [%d] - %s", e.name, static_cast<int>(e.modelId), e.tag ? e.tag : "");
            ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.16f, 0.18f, 0.24f, 1.0f), btnAlpha));
            ImGui::PushStyleColor(ImGuiCol_Text, kText);
            if (ImGui::Button(label, ImVec2(availW, 34.0f * s)) && ScrollClickAllowed() && cb.onSpawnVehicle) {
                cb.onSpawnVehicle(e.modelId, e.name, state.vehicleCategory);
            }
            ImGui::PopStyleColor(2);
            ImGui::PopID();
        }
    } else if (state.vehicleView == VehicleView::Transform) {
        ImGui::TextColored(kText, "ATUR KENDARAAN: %s (%d)",
                           state.draftVehicle.name.c_str(),
                           static_cast<int>(state.draftVehicle.modelId));
        ImGui::TextColored(kMuted, "Kategori: %s", GetVehicleCategoryLabel(state.draftVehicle.category));
        ImGui::Spacing();

        static const float kMoveOpts[] = { 0.05f, 0.25f, 1.0f, 3.0f, 10.0f };
        static const char* kMoveLabels[] = { "0.05", "0.25", "1.0", "3.0", "10" };
        ImGui::TextColored(kMuted, "Step Gerak:");
        DrawStepSelector("##veh_move_step", &state.moveStep, kMoveOpts, kMoveLabels, 5, btnAlpha, s);

        static const float kRotOpts[] = { 1.0f, 5.0f, 15.0f, 45.0f, 90.0f };
        static const char* kRotLabels[] = { "1", "5", "15", "45", "90" };
        ImGui::TextColored(kMuted, "Step Putar (derajat):");
        DrawStepSelector("##veh_rot_step", &state.rotStep, kRotOpts, kRotLabels, 5, btnAlpha, s);

        ImGui::Spacing();
        const float halfW = (availW - spacingX) * 0.5f;
        const float btnH = 34.0f * s;
        bool changed = false;

        auto drawAxisRow = [&](const char* label, const char* id, float* val, float step, bool isRot) {
            ImGui::Text("%s: %.2f", label, *val);
            char lLbl[32], rLbl[32];
            std::snprintf(lLbl, sizeof(lLbl), "-%.2f", step);
            std::snprintf(rLbl, sizeof(rLbl), "+%.2f", step);
            ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.18f, 0.20f, 0.26f, 1.0f), btnAlpha));
            ImGui::PushStyleColor(ImGuiCol_Text, kText);
            char lId[48], rId[48];
            std::snprintf(lId, sizeof(lId), "%s##%s_m", lLbl, id);
            std::snprintf(rId, sizeof(rId), "%s##%s_p", rLbl, id);
            if (ImGui::Button(lId, ImVec2(halfW, btnH)) && ScrollClickAllowed()) {
                *val = isRot ? WrapDeg180(*val - step) : (*val - step);
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button(rId, ImVec2(halfW, btnH)) && ScrollClickAllowed()) {
                *val = isRot ? WrapDeg180(*val + step) : (*val + step);
                changed = true;
            }
            ImGui::PopStyleColor(2);
        };

        drawAxisRow("Posisi X", "vx", &state.draftVehicle.pos.x, state.moveStep, false);
        drawAxisRow("Posisi Y", "vy", &state.draftVehicle.pos.y, state.moveStep, false);
        drawAxisRow("Posisi Z", "vz", &state.draftVehicle.pos.z, state.moveStep, false);
        drawAxisRow("Putar Z (Arah)", "vrz", &state.draftVehicle.rot.z, state.rotStep, true);
        drawAxisRow("Putar X (Pitch)", "vrx", &state.draftVehicle.rot.x, state.rotStep, true);
        drawAxisRow("Putar Y (Roll)", "vry", &state.draftVehicle.rot.y, state.rotStep, true);

        if (changed && cb.onVehicleTransformChanged) cb.onVehicleTransformChanged();

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.20f, 0.36f, 0.56f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Pindah ke Posisi Player##veh_to_pl", ImVec2(availW, 34.0f * s)) && ScrollClickAllowed() && cb.onVehicleUsePlayerPos) {
            cb.onVehicleUsePlayerPos();
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kSuccess, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.05f, 0.08f, 0.08f, 1.0f));
        if (ImGui::Button("Simpan##veh_tf_save", ImVec2(halfW, 36.0f * s)) && ScrollClickAllowed() && cb.onVehicleSave) {
            cb.onVehicleSave();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kDanger, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Batal##veh_tf_cancel", ImVec2(halfW, 36.0f * s)) && ScrollClickAllowed() && cb.onVehicleCancel) {
            cb.onVehicleCancel();
        }
        ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.10f, 0.45f, 0.40f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("Salin Kendaraan##veh_tf_dup", ImVec2(availW, 34.0f * s)) && ScrollClickAllowed() && cb.onDuplicateVehicle) {
            cb.onDuplicateVehicle(state.draftVehicle.id);
        }
        ImGui::PopStyleColor(2);
    }

    EndTouchScrollChild(s);
}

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

    BeginTouchScrollChild("##rules_scroll", ImVec2(0, 0), s);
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
            if (ImGui::Checkbox(title, &en) && ScrollClickAllowed() && cb.onToggleRule) {
                cb.onToggleRule(r.id, en);
            }
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
            if (ImGui::Button("Hapus", ImVec2(64.0f * s, 26.0f * s)) && ScrollClickAllowed() && cb.onDeleteRule) {
                cb.onDeleteRule(r.id);
            }
            ImGui::PopStyleColor();
            ImGui::TextColored(kMuted, "  %.1f, %.1f, %.1f", r.pos.x, r.pos.y, r.pos.z);
            ImGui::Separator();

            ImGui::PopID();
        }
    }
    EndTouchScrollChild(s);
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
    ImGui::TextColored(kMuted, "Maps: %zu | Rule: %zu | Hidden: %zu",
                       state.maps.size(), state.rules.size(), state.hiddenCount);
    ImGui::TextColored(kMuted, "Spawn: %s | Stream: %s",
                       state.hasObjectCreate ? "OK" : "Off",
                       state.hasStreaming ? "OK" : "Off");
    ImGui::TextColored(kMuted, "Scan BLD+OBJ: %s | Label 3D: %s",
                       state.hasRangeScan ? "OK" : "OBJ",
                       state.hasScreenProj ? "OK" : "Off");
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
    st.ScrollbarSize = 0.0f;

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

    // Tick touch-scroll cooldown & fade indicator; reset cleanly when tab/view changes.
    if (g_tscroll.blockClickFrames > 0 && !g_tscroll.isDragging) {
        --g_tscroll.blockClickFrames;
    }
    if (!g_tscroll.isDragging && std::fabs(g_tscroll.velocityY) <= 0.25f) {
        g_tscroll.indicatorAlpha = std::max(0.0f, g_tscroll.indicatorAlpha - dt * 2.2f);
    }
    const int curTab = static_cast<int>(state.tab);
    const int curMapView = static_cast<int>(state.mapView);
    const int curActorView = static_cast<int>(state.actorView);
    if (curTab != g_tscroll.lastTab || curMapView != g_tscroll.lastMapView || curActorView != g_tscroll.lastActorView) {
        ResetTouchScrollState();
        g_tscroll.lastTab = curTab;
        g_tscroll.lastMapView = curMapView;
        g_tscroll.lastActorView = curActorView;
    }

    const float hitPad = 12.0f * s;

    if (state.uiMode == UiMode::Chip) {
        const float chipW = 30.0f * s;
        const float chipH = 58.0f * s;
        const float chipX = displayW - chipW; // flush against the right screen edge
        const float chipY = displayH * 0.56f;
        state.chipRect = { true, chipX - hitPad, chipY - hitPad, displayW, chipY + chipH + hitPad };

        ImGui::SetNextWindowPos(ImVec2(chipX, chipY), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(chipW, chipH), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground;
        if (ImGui::Begin("##DamzRmChip", nullptr, flags)) {
            const ImVec2 p0(chipX, chipY);
            const ImVec2 p1(chipX + chipW, chipY + chipH);
            const bool pressed = ImGui::InvisibleButton("##open_panel", ImVec2(chipW, chipH));
            const bool hovered = ImGui::IsItemHovered();
            const bool active = ImGui::IsItemActive();

            // Fully transparent background: render ONLY the crisp arrow chevron (<)
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float cx = p0.x + chipW * 0.62f;
            const float cy = p0.y + chipH * 0.50f;
            const float aw = 7.0f * s;
            const float ah = 11.0f * s;
            const float arrowAlpha = active ? 1.0f : (hovered ? 0.98f : 0.88f);
            const ImU32 shadowCol = ImGui::ColorConvertFloat4ToU32(WithAlpha(ImVec4(0.0f, 0.0f, 0.0f, 1.0f), arrowAlpha * 0.55f));
            const ImU32 arrowCol = ImGui::ColorConvertFloat4ToU32(WithAlpha(ImVec4(1.0f, 1.0f, 1.0f, 1.0f), arrowAlpha));
            // Subtle shadow stroke so the white arrow stays readable over bright skies/ground
            dl->AddLine(ImVec2(cx + aw * 0.5f + 1.0f, cy - ah + 1.0f), ImVec2(cx - aw * 0.5f + 1.0f, cy + 1.0f), shadowCol, 3.6f * s);
            dl->AddLine(ImVec2(cx - aw * 0.5f + 1.0f, cy + 1.0f), ImVec2(cx + aw * 0.5f + 1.0f, cy + ah + 1.0f), shadowCol, 3.6f * s);
            // Main crisp chevron
            dl->AddLine(ImVec2(cx + aw * 0.5f, cy - ah), ImVec2(cx - aw * 0.5f, cy), arrowCol, 2.8f * s);
            dl->AddLine(ImVec2(cx - aw * 0.5f, cy), ImVec2(cx + aw * 0.5f, cy + ah), arrowCol, 2.8f * s);

            if (pressed) {
                state.uiMode = UiMode::Panel;
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
    }

    if (state.slideProgress > 0.02f) {
        const float panelW = std::clamp(displayW * 0.36f * (s / 1.25f), 300.0f, displayW * 0.68f);
        const float panelH = displayH - 20.0f;
        const float xPos = displayW - (panelW + 10.0f) * state.slideProgress;
        const float yPos = 10.0f;
        state.panelRect = { true, xPos - hitPad, yPos - hitPad, xPos + panelW + hitPad, yPos + panelH + hitPad };

        ImGui::SetNextWindowPos(ImVec2(xPos, yPos), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(panelW, panelH), ImGuiCond_Always);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

        if (ImGui::Begin("##DamzRmPanel", nullptr, flags)) {
            ImGui::Text("DAMZ MAPPING");
            const float closeSz = 30.0f * s;
            ImGui::SameLine();
            ImGui::SetCursorPosX(panelW - closeSz - 16.0f * s);
            if (ImGui::Button("X##close_panel", ImVec2(closeSz, closeSz))) {
                state.uiMode = UiMode::Chip;
            }

            const float tabH = 34.0f * s;
            const float tabW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 5.0f) / 6.0f;
            if (DrawSegTab("Map##tab_map", state.tab == PanelTab::Map, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::Map;
            ImGui::SameLine();
            if (DrawSegTab("Aktor##tab_act", state.tab == PanelTab::Actor, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::Actor;
            ImGui::SameLine();
            if (DrawSegTab("Kend.##tab_veh", state.tab == PanelTab::Vehicle, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::Vehicle;
            ImGui::SameLine();
            if (DrawSegTab("Hapus##tab_rm", state.tab == PanelTab::Remove, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::Remove;
            ImGui::SameLine();
            if (DrawSegTab("List##tab_ls", state.tab == PanelTab::List, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::List;
            ImGui::SameLine();
            if (DrawSegTab("UI##tab_ui", state.tab == PanelTab::Settings, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::Settings;
            ImGui::Separator();

            if (state.tab == PanelTab::Map) {
                DrawMapTab(state, callbacks, s);
            } else if (state.tab == PanelTab::Actor) {
                DrawActorTab(state, callbacks, s);
            } else if (state.tab == PanelTab::Vehicle) {
                DrawVehicleTab(state, callbacks, s);
            } else if (state.tab == PanelTab::Remove) {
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
