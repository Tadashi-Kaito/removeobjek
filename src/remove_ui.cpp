#include "remove_ui.h"
#include "samp_catalog.h"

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

        ImGui::BeginChild("##maps_list_scroll", ImVec2(0, -28.0f * s), false);
        if (state.maps.empty()) {
            ImGui::TextColored(kMuted, "Belum ada map. Tekan BUAT MAP.");
        } else {
            for (const MapProject& m : state.maps) {
                ImGui::PushID(static_cast<int>(m.id));
                const float delW = 62.0f * s;
                const float rowW = std::max(80.0f, ImGui::GetContentRegionAvail().x - delW - spacing);
                char rowLabel[128];
                std::snprintf(rowLabel, sizeof(rowLabel), "%s  (%zu objek)##open_map",
                              m.name.c_str(), m.objects.size());
                if (ImGui::Button(rowLabel, ImVec2(rowW, 38.0f * s)) && cb.onOpenMap) {
                    cb.onOpenMap(m.id);
                }
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.10f, 0.13f, 1.0f), btnAlpha));
                ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
                if (ImGui::Button("Hapus##del_map", ImVec2(delW, 38.0f * s)) && cb.onDeleteMap) {
                    cb.onDeleteMap(m.id);
                }
                ImGui::PopStyleColor(2);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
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

        ImGui::BeginChild("##map_objs_scroll", ImVec2(0, -28.0f * s), false);
        if (active->objects.empty()) {
            ImGui::TextColored(kMuted, "Belum ada objek. Tekan OBJEK.");
        } else {
            for (const PlacedObject& o : active->objects) {
                ImGui::PushID(static_cast<int>(o.id));
                const float delW = 56.0f * s;
                const float editW = std::max(80.0f, ImGui::GetContentRegionAvail().x - delW - spacing);
                char label[128];
                std::snprintf(label, sizeof(label), "%d - %s##edit_obj", o.modelId, o.name.c_str());
                if (ImGui::Button(label, ImVec2(editW, 34.0f * s)) && cb.onEditPlacedObject) {
                    cb.onEditPlacedObject(o.id);
                }
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
                if (ImGui::Button("Hapus##del_obj", ImVec2(delW, 34.0f * s)) && cb.onDeletePlacedObject) {
                    cb.onDeletePlacedObject(o.id);
                }
                ImGui::PopStyleColor();
                ImGui::TextColored(kMuted, "  (%.1f, %.1f, %.1f)  scale %.2fx",
                                   o.pos.x, o.pos.y, o.pos.z, o.scale);
                ImGui::Separator();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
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

        ImGui::BeginChild("##subcat_scroll", ImVec2(0, -68.0f * s), false);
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
            if (ImGui::Button(btnLbl, ImVec2(-1.0f, 38.0f * s)) && cb.onSelectSubCategory) {
                cb.onSelectSubCategory(cat);
            }
            ImGui::PopStyleColor(2);
        }
        ImGui::EndChild();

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

        static uint64_t s_lastTfKey = 0;
        static Vec3 s_posAnchor {};
        const uint64_t tfKey = (state.editingExistingObj ? 0x8000000000000000ULL : 0x4000000000000000ULL) ^
                               (state.draftObj.id * 1315423911ULL) ^
                               static_cast<uint64_t>(state.draftObj.modelId);
        if (tfKey != s_lastTfKey ||
            std::fabs(state.draftObj.pos.x - s_posAnchor.x) > 49.0f ||
            std::fabs(state.draftObj.pos.y - s_posAnchor.y) > 49.0f ||
            std::fabs(state.draftObj.pos.z - s_posAnchor.z) > 24.0f) {
            s_lastTfKey = tfKey;
            s_posAnchor = state.draftObj.pos;
        }

        ImGui::BeginChild("##transform_scroll", ImVec2(0, -96.0f * s), false);
        bool changed = false;
        static const char* moveSteps[] = { "0.05 m", "0.25 m", "0.5 m", "1 m", "5 m" };
        static const float moveVals[] = { 0.05f, 0.25f, 0.5f, 1.0f, 5.0f };
        static const char* sizeSteps[] = { "0.05", "0.1", "0.25", "0.5", "1.0" };
        static const float sizeVals[] = { 0.05f, 0.1f, 0.25f, 0.5f, 1.0f };
        static const char* rotSteps[] = { "1 deg", "5 deg", "15 deg", "45 deg", "90 deg" };
        static const float rotVals[] = { 1.0f, 5.0f, 15.0f, 45.0f, 90.0f };
        auto stepIndex = [](float value, const float* values, int count) {
            int best = 0; float diff = std::fabs(value - values[0]);
            for (int i = 1; i < count; ++i) if (std::fabs(value-values[i]) < diff) { best=i; diff=std::fabs(value-values[i]); }
            return best;
        };
        ImGui::Text("POSISI");
        int moveIdx = stepIndex(state.draftObj.moveStep, moveVals, 5);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::Combo("Langkah##move_step", &moveIdx, moveSteps, 5)) {
            state.draftObj.moveStep = moveVals[moveIdx]; changed = true;
        }
        const float moveW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2.0f) / 3.0f;
        auto moveButton = [&](const char* label, const char* id, Vec3& p, float dx, float dy, float dz) {
            ImGui::PushID(id);
            if (ImGui::Button(label, ImVec2(moveW, 34.0f*s))) {
                p.x = std::clamp(p.x + dx*state.draftObj.moveStep, s_posAnchor.x-50.0f, s_posAnchor.x+50.0f);
                p.y = std::clamp(p.y + dy*state.draftObj.moveStep, s_posAnchor.y-50.0f, s_posAnchor.y+50.0f);
                p.z = std::clamp(p.z + dz*state.draftObj.moveStep, s_posAnchor.z-25.0f, s_posAnchor.z+25.0f);
                changed = true;
            }
            ImGui::PopID();
        };
        moveButton("Maju (+Y)", "move_fwd", state.draftObj.pos, 0, 1, 0); ImGui::SameLine();
        moveButton("Mundur (-Y)", "move_back", state.draftObj.pos, 0, -1, 0); ImGui::SameLine();
        moveButton("Kiri (-X)", "move_left", state.draftObj.pos, -1, 0, 0);
        moveButton("Kanan (+X)", "move_right", state.draftObj.pos, 1, 0, 0); ImGui::SameLine();
        moveButton("Naik (+Z)", "move_up", state.draftObj.pos, 0, 0, 1); ImGui::SameLine();
        moveButton("Turun (-Z)", "move_down", state.draftObj.pos, 0, 0, -1);
        if (ImGui::Button("Taruh di Depan Player##tf_player_pos", ImVec2(-1.0f, 36.0f*s)) && cb.onUsePlayerPosForObject) {
            cb.onUsePlayerPosForObject(); s_posAnchor = state.draftObj.pos; changed = false;
        }

        ImGui::Separator();
        ImGui::Text("UKURAN (X / Y / Z)");
        int sizeIdx = stepIndex(state.draftObj.sizeStep, sizeVals, 5);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::Combo("Langkah Ukuran##size_step", &sizeIdx, sizeSteps, 5)) {
            state.draftObj.sizeStep = sizeVals[sizeIdx]; changed = true;
        }
        auto sizeButton = [&](const char* label, const char* id, float& v, float sign) {
            ImGui::PushID(id);
            if (ImGui::Button(label, ImVec2(moveW, 34.0f*s))) {
                v = std::clamp(v + sign*state.draftObj.sizeStep, 0.05f, 10.0f); changed = true;
            }
            ImGui::PopID();
        };
        sizeButton("Sempit (-L)", "sx-", state.draftObj.scale3.x, -1); ImGui::SameLine();
        sizeButton("Lebar (+L)", "sx+", state.draftObj.scale3.x, 1);
        sizeButton("Pendek (-P)", "sy-", state.draftObj.scale3.y, -1); ImGui::SameLine();
        sizeButton("Panjang (+P)", "sy+", state.draftObj.scale3.y, 1);
        sizeButton("Pendek (-T)", "sz-", state.draftObj.scale3.z, -1); ImGui::SameLine();
        sizeButton("Tinggi (+T)", "sz+", state.draftObj.scale3.z, 1);
        if (ImGui::Button("Semua -##sall_minus", ImVec2(moveW, 34.0f*s))) {
            state.draftObj.scale3.x = std::clamp(state.draftObj.scale3.x-state.draftObj.sizeStep, 0.05f, 10.0f);
            state.draftObj.scale3.y = std::clamp(state.draftObj.scale3.y-state.draftObj.sizeStep, 0.05f, 10.0f);
            state.draftObj.scale3.z = std::clamp(state.draftObj.scale3.z-state.draftObj.sizeStep, 0.05f, 10.0f);
            changed=true;
        } ImGui::SameLine();
        if (ImGui::Button("Semua +##sall_plus", ImVec2(moveW, 34.0f*s))) {
            state.draftObj.scale3.x = std::clamp(state.draftObj.scale3.x+state.draftObj.sizeStep, 0.05f, 10.0f);
            state.draftObj.scale3.y = std::clamp(state.draftObj.scale3.y+state.draftObj.sizeStep, 0.05f, 10.0f);
            state.draftObj.scale3.z = std::clamp(state.draftObj.scale3.z+state.draftObj.sizeStep, 0.05f, 10.0f);
            changed=true;
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset Ukuran (1.0x)", ImVec2(-1.0f, 34.0f*s))) {
            state.draftObj.scale3={1,1,1}; changed=true;
        }

        ImGui::Separator();
        ImGui::Text("ROTASI");
        int rotIdx = stepIndex(state.draftObj.rotateStep, rotVals, 5);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::Combo("Sudut##rotate_step", &rotIdx, rotSteps, 5)) {
            state.draftObj.rotateStep = rotVals[rotIdx]; changed = true;
        }
        auto rotButton = [&](const char* label, const char* id, float& v, float sign) {
            ImGui::PushID(id);
            if (ImGui::Button(label, ImVec2(moveW, 34.0f*s))) {
                v = std::clamp(v + sign*state.draftObj.rotateStep, -360.0f, 360.0f); changed=true;
            }
            ImGui::PopID();
        };
        rotButton("Putar Kiri (-Z)", "rz-", state.draftObj.rot.z, -1); ImGui::SameLine();
        rotButton("Putar Kanan (+Z)", "rz+", state.draftObj.rot.z, 1);
        rotButton("Miring Depan (-X)", "rx-", state.draftObj.rot.x, -1); ImGui::SameLine();
        rotButton("Miring Belakang (+X)", "rx+", state.draftObj.rot.x, 1);
        rotButton("Miring Kiri (-Y)", "ry-", state.draftObj.rot.y, -1); ImGui::SameLine();
        rotButton("Miring Kanan (+Y)", "ry+", state.draftObj.rot.y, 1);
        if (ImGui::Button("Reset Rotasi (0 deg)##reset_rot", ImVec2(-1.0f, 34.0f*s))) {
            state.draftObj.rot={0,0,0}; changed=true;
        }

        if (changed && cb.onTransformChanged) cb.onTransformChanged();
        ImGui::EndChild();

        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(kAccent, btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kText);
        if (ImGui::Button("SIMPAN##tf_save", ImVec2(halfW, 42.0f * s)) && cb.onTransformSave) cb.onTransformSave();
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, WithAlpha(ImVec4(0.32f, 0.12f, 0.15f, 1.0f), btnAlpha));
        ImGui::PushStyleColor(ImGuiCol_Text, kDanger);
        if (ImGui::Button("BATAL##tf_cancel", ImVec2(halfW, 42.0f * s)) && cb.onTransformCancel) cb.onTransformCancel();
        ImGui::PopStyleColor(2);
        ImGui::TextWrapped("%s", state.mapStatus.c_str());
    }}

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
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;

        if (ImGui::Begin("##DamzRmPanel", nullptr, flags)) {
            ImGui::Text("DAMZ MAPPING");
            const float closeSz = 30.0f * s;
            ImGui::SameLine();
            ImGui::SetCursorPosX(panelW - closeSz - 16.0f * s);
            if (ImGui::Button("X##close_panel", ImVec2(closeSz, closeSz))) {
                state.uiMode = UiMode::Chip;
            }

            const float tabH = 34.0f * s;
            const float tabW = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 3.0f) / 4.0f;
            if (DrawSegTab("Map##tab_map", state.tab == PanelTab::Map, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::Map;
            ImGui::SameLine();
            if (DrawSegTab("Hapus##tab_rm", state.tab == PanelTab::Remove, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::Remove;
            ImGui::SameLine();
            if (DrawSegTab("List##tab_ls", state.tab == PanelTab::List, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::List;
            ImGui::SameLine();
            if (DrawSegTab("UI##tab_ui", state.tab == PanelTab::Settings, state.uiOpacity, tabH, tabW)) state.tab = PanelTab::Settings;
            ImGui::Separator();

            if (state.tab == PanelTab::Map) {
                DrawMapTab(state, callbacks, s);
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
