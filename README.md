# DamzRemoveObject64 (AML Plugin)

Plugin **Android Mod Loader (AML)** 64-bit (`arm64-v8a`) untuk menghapus objek/bangunan bawaan GTA San Andreas Android yang menghalangi mapping.

## Fitur Utama
- **Hapus Objek Berdasarkan Model ID + Koordinat + Radius** (`CWorld::Remove`).
- **Auto-Apply Persistent**: Semua aturan penghapusan disimpan otomatis ke `removed.json` (atomic save `.tmp` → `rename`) dan diterapkan ulang otomatis saat objek kembali ter-stream.
- **Scan Sekitar Player**: Memindai objek aktif di sekitar posisi pemain agar mudah memilih ID model dan posisi tanpa menebak.
- **Restore / Toggle ON-OFF**: Bisa mengaktifkan/menonaktifkan aturan hapus atau memulihkan objek kembali (`CWorld::Add` bila pointer masih aktif).
- **UI Mobile Transparan & Scalable**:
  - Chip kanan **`DEL OBJ`** (hanya muncul saat in-game, tidak muncul di main menu/pause/map).
  - Font sistem Android **Roboto TTF** yang tajam.
  - Pengaturan **Ukuran Menu (Scale `0.85x–2.20x`)** dan **Transparansi (Opacity `25%–100%`)** di tab `UI`.

## Lokasi Data di Perangkat
```
/storage/emulated/0/Android/data/com.rockstargames.gtasa/files/DamzMods/RemoveObject/
├── removed.json
└── DamzRemoveObject.log
```
(Fallback otomatis ke `Android_unprotected/...` bila path utama tidak dapat diakses.)

## Build
Build otomatis via GitHub Actions (`.github/workflows/build.yml`) menggunakan Android NDK `r26d`, CMake, Dear ImGui `v1.91.8`, dan header AML SDK.
