#pragma once

#include "remove_state.h"

#include <cstddef>
#include <cstdint>

namespace damz::rmobj {

struct VehicleCatalogEntry {
    int32_t modelId;
    const char* name;
    const char* tag;
};

// ============================================================
// KATALOG KENDARAAN: MOTOR (Motor, ATV, Sepeda)
// ============================================================
inline constexpr VehicleCatalogEntry kMotorVehicles[] = {
    { 522, "NRG-500",       "Sport" },
    { 521, "FCR-900",       "Sport" },
    { 461, "PCJ-600",       "Sport" },
    { 581, "BF-400",        "Sport" },
    { 468, "Sanchez",       "Trail" },
    { 463, "Freeway",       "Cruiser" },
    { 586, "Wayfarer",      "Cruiser" },
    { 462, "Faggio",        "Skuter" },
    { 448, "Pizza Boy",     "Kurir" },
    { 523, "HPV-1000",      "Polisi" },
    { 471, "Quad",          "ATV" },
    { 481, "BMX",           "Sepeda" },
    { 510, "Mountain Bike", "Sepeda" },
    { 509, "Bike",          "Sepeda" },
};
inline constexpr size_t kMotorVehicleCount = sizeof(kMotorVehicles) / sizeof(kMotorVehicles[0]);

// ============================================================
// KATALOG KENDARAAN: MOBIL (Sport, Tuner, Lowrider, SUV, Dinas)
// ============================================================
inline constexpr VehicleCatalogEntry kMobilVehicles[] = {
    { 411, "Infernus",      "Sport" },
    { 451, "Turismo",       "Sport" },
    { 541, "Bullet",        "Sport" },
    { 415, "Cheetah",       "Sport" },
    { 429, "Banshee",       "Sport" },
    { 480, "Comet",         "Sport" },
    { 477, "ZR-350",        "Sport" },
    { 506, "Super GT",      "Sport" },
    { 402, "Buffalo",       "Sport" },
    { 603, "Phoenix",       "Muscle" },
    { 560, "Sultan",        "Tuner" },
    { 562, "Elegy",         "Tuner" },
    { 559, "Jester",        "Tuner" },
    { 565, "Flash",         "Tuner" },
    { 558, "Uranus",        "Tuner" },
    { 561, "Stratum",       "Tuner" },
    { 567, "Savanna",       "Lowrider" },
    { 536, "Blade",         "Lowrider" },
    { 534, "Remington",     "Lowrider" },
    { 535, "Slamvan",       "Lowrider" },
    { 412, "Voodoo",        "Lowrider" },
    { 426, "Premier",       "Sedan" },
    { 445, "Admiral",       "Sedan" },
    { 405, "Sentinel",      "Sedan" },
    { 409, "Stretch (Limo)","Limo" },
    { 420, "Taxi",          "Layanan" },
    { 579, "Huntley",       "SUV" },
    { 495, "Sandking",      "Off-Road" },
    { 470, "Patriot",       "Militer" },
    { 444, "Monster",       "Off-Road" },
    { 596, "Police LS",     "Polisi" },
    { 597, "Police SF",     "Polisi" },
    { 598, "Police LV",     "Polisi" },
    { 599, "Police Ranger", "Polisi" },
    { 490, "FBI Rancher",   "Polisi" },
    { 416, "Ambulance",     "Darurat" },
    { 407, "Firetruck",     "Darurat" },
    { 431, "Bus",           "Umum" },
    { 432, "Rhino (Tank)",  "Militer" },
};
inline constexpr size_t kMobilVehicleCount = sizeof(kMobilVehicles) / sizeof(kMobilVehicles[0]);

// ============================================================
// KATALOG KENDARAAN: PESAWAT (Pesawat & Helikopter)
// ============================================================
inline constexpr VehicleCatalogEntry kPesawatVehicles[] = {
    { 520, "Hydra",           "Jet" },
    { 519, "Shamal",          "Jet" },
    { 577, "AT-400",          "Pesawat" },
    { 592, "Andromada",       "Pesawat" },
    { 553, "Nevada",          "Pesawat" },
    { 513, "Stuntplane",      "Pesawat" },
    { 476, "Rustler",         "Pesawat" },
    { 593, "Dodo",            "Pesawat" },
    { 460, "Skimmer",         "Amfibi" },
    { 511, "Beagle",          "Pesawat" },
    { 512, "Cropduster",      "Pesawat" },
    { 487, "Maverick",        "Heli" },
    { 497, "Police Maverick", "Heli" },
    { 425, "Hunter",          "Heli" },
    { 447, "Sea Sparrow",     "Heli" },
    { 469, "Sparrow",         "Heli" },
    { 417, "Leviathan",       "Heli" },
    { 548, "Cargobob",        "Heli" },
    { 563, "Raindance",       "Heli" },
};
inline constexpr size_t kPesawatVehicleCount = sizeof(kPesawatVehicles) / sizeof(kPesawatVehicles[0]);

// ============================================================
// KATALOG KENDARAAN: PERAHU (Speedboat, Yacht, Perahu)
// ============================================================
inline constexpr VehicleCatalogEntry kPerahuVehicles[] = {
    { 493, "Jetmax",      "Speedboat" },
    { 452, "Speeder",     "Speedboat" },
    { 446, "Squalo",      "Speedboat" },
    { 454, "Tropic",      "Yacht" },
    { 484, "Marquis",     "Kapal Layar" },
    { 453, "Reefer",      "Kapal" },
    { 473, "Dinghy",      "Perahu" },
    { 430, "Predator",    "Polisi" },
    { 472, "Coastguard",  "Darurat" },
    { 595, "Launch",      "Perahu" },
};
inline constexpr size_t kPerahuVehicleCount = sizeof(kPerahuVehicles) / sizeof(kPerahuVehicles[0]);

inline const char* GetVehicleCategoryLabel(VehicleCategory cat) {
    switch (cat) {
        case VehicleCategory::Motor:   return "MOTOR";
        case VehicleCategory::Mobil:   return "MOBIL";
        case VehicleCategory::Pesawat: return "PESAWAT";
        case VehicleCategory::Perahu:  return "PERAHU";
        default:                       return "MOBIL";
    }
}

inline const VehicleCatalogEntry* GetVehicleCatalogList(VehicleCategory cat, size_t& outCount) {
    switch (cat) {
        case VehicleCategory::Motor:
            outCount = kMotorVehicleCount;
            return kMotorVehicles;
        case VehicleCategory::Pesawat:
            outCount = kPesawatVehicleCount;
            return kPesawatVehicles;
        case VehicleCategory::Perahu:
            outCount = kPerahuVehicleCount;
            return kPerahuVehicles;
        case VehicleCategory::Mobil:
        default:
            outCount = kMobilVehicleCount;
            return kMobilVehicles;
    }
}

} // namespace damz::rmobj
