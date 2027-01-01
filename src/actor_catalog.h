#pragma once

#include <cstdint>
#include <cstddef>

namespace damz::rmobj {

struct PedCatalogEntry {
    int32_t modelId;
    const char* name;
    const char* tag;
};

struct SpecialPedCatalogEntry {
    const char* specialName; // GTA SA internal model name in gta3.img (e.g. "truth", "maccer")
    const char* name;
    const char* tag;
};

struct AnimCatalogEntry {
    const char* category;
    const char* label;
    const char* block;
    const char* name;
    bool loop;
};

struct HeldPropEntry {
    int32_t modelId;
    const char* name;
    float offX;
    float offY;
    float offZ;
    float rotX;
    float rotY;
    float rotZ;
    const char* animBlock;
    const char* animName;
    const char* animLabel;
};

// ============================================================
// KATALOG AKTOR MALE (GTA SA Verified Ped IDs)
// ============================================================
inline constexpr PedCatalogEntry kMalePeds[] = {
    { 7,   "Pria Kasual 1 (Male01)",       "Kasual" },
    { 14,  "Pria Topi Koboi",              "Kasual" },
    { 15,  "Pria Jaket Hitam",             "Kasual" },
    { 17,  "Pria Jas Hitam",               "Bisnis" },
    { 18,  "Pria Pantai 1",                "Pantai" },
    { 19,  "Pria DJ / Kacamata",           "Kasual" },
    { 20,  "Pria Kemeja Putih",            "Bisnis" },
    { 21,  "Pria Hoodie",                  "Kasual" },
    { 22,  "Pria Kaos Putih",              "Kasual" },
    { 23,  "Pria Topi BMX",                "Sport" },
    { 24,  "Pria Jaket Hijau",             "Kasual" },
    { 25,  "Pria Kemeja Biru",             "Kasual" },
    { 26,  "Pria Backpacker",              "Kasual" },
    { 27,  "Pekerja Bangunan 1",           "Pekerja" },
    { 28,  "Pria Jaket Coklat",            "Kasual" },
    { 29,  "Pria Hoodie Abu",              "Kasual" },
    { 30,  "Pria Kaos Hitam",              "Kasual" },
    { 46,  "Pria Jas Abu",                 "Bisnis" },
    { 47,  "Pria Kaos Merah",              "Kasual" },
    { 50,  "Mekanik Bengkel 1",            "Pekerja" },
    { 59,  "Pria Jas Formal",              "Bisnis" },
    { 60,  "Pria Kemeja Garis",            "Kasual" },
    { 71,  "Satpam / Security",            "Polisi" },
    { 73,  "Pria Celana Loreng",           "Militer" },
    { 98,  "Pria Jas Coklat",              "Bisnis" },
    { 101, "Pria Jaket Denim",             "Kasual" },
    { 102, "Ballas 1 (Ungu)",              "Gang" },
    { 103, "Ballas 2 (Ungu)",              "Gang" },
    { 104, "Ballas 3 (Ungu)",              "Gang" },
    { 105, "Grove Street 1 (Hijau)",       "Gang" },
    { 106, "Grove Street 2 (Hijau)",       "Gang" },
    { 107, "Grove Street 3 (Hijau)",       "Gang" },
    { 108, "Vagos 1 (Kuning)",             "Gang" },
    { 114, "Aztecas 1 (Biru)",             "Gang" },
    { 120, "Triad Jas Hitam",              "Bisnis" },
    { 124, "Mafia Jas Hitam",              "Bisnis" },
    { 153, "Pekerja Konstruksi 2",         "Pekerja" },
    { 167, "Pekerja Cluckin Bell",         "Pekerja" },
    { 170, "Pria Muda Kasual",             "Kasual" },
    { 171, "Bartender / Kasir",            "Pekerja" },
    { 205, "Pekerja Burger Shot",          "Pekerja" },
    { 260, "Pekerja Proyek (Helm)",        "Pekerja" },
    { 261, "Supir Taksi",                  "Pekerja" },
    { 274, "Dokter / Medis",               "Medis" },
    { 277, "Pemadam Kebakaran",            "Darurat" },
    { 280, "Polisi Los Santos (LSPD)",     "Polisi" },
    { 281, "Polisi San Fierro (SFPD)",     "Polisi" },
    { 282, "Polisi Las Venturas (LVPD)",   "Polisi" },
    { 285, "Pasukan SWAT",                 "Polisi" },
    { 286, "Agen FBI",                     "Polisi" },
    { 287, "Tentara (Army)",               "Militer" },
};
inline constexpr size_t kMalePedCount = sizeof(kMalePeds) / sizeof(kMalePeds[0]);

// ============================================================
// KATALOG AKTOR FEMALE (GTA SA Verified Ped IDs)
// ============================================================
inline constexpr PedCatalogEntry kFemalePeds[] = {
    { 9,   "Wanita Bisnis 1",              "Bisnis" },
    { 10,  "Wanita Lansia 1",              "Kasual" },
    { 11,  "Kasir / Dealer Kasino",        "Pekerja" },
    { 12,  "Wanita Kaya 1 (Dress)",        "Bisnis" },
    { 13,  "Wanita Kasual 1",              "Kasual" },
    { 31,  "Wanita Desa 1",                "Kasual" },
    { 38,  "Wanita Lansia 2",              "Kasual" },
    { 40,  "Wanita Bisnis 2",              "Bisnis" },
    { 41,  "Wanita Muda 1",                "Kasual" },
    { 53,  "Wanita Lansia 3",              "Kasual" },
    { 55,  "Wanita Bisnis 3",              "Bisnis" },
    { 56,  "Wanita Sport / Kaos",          "Sport" },
    { 63,  "Wanita Street 1",              "Kasual" },
    { 64,  "Wanita Street 2",              "Kasual" },
    { 69,  "Wanita Kasual 2",              "Kasual" },
    { 76,  "Wanita Resepsionis",           "Bisnis" },
    { 85,  "Wanita Street 3",              "Kasual" },
    { 88,  "Wanita Lansia 4",              "Kasual" },
    { 90,  "Wanita Jogging",               "Sport" },
    { 91,  "Wanita Kaya 2 (Merah)",        "Bisnis" },
    { 92,  "Wanita Sepatu Roda",           "Sport" },
    { 93,  "Wanita Muda Kasual",           "Kasual" },
    { 129, "Wanita Lansia Desa",           "Kasual" },
    { 131, "Wanita Desa Muda",             "Kasual" },
    { 138, "Wanita Pantai 1",              "Pantai" },
    { 139, "Wanita Pantai 2",              "Pantai" },
    { 140, "Wanita Pantai 3",              "Pantai" },
    { 141, "Wanita Bisnis 4 (Jas)",        "Bisnis" },
    { 148, "Wanita Kantor Hitam",          "Bisnis" },
    { 150, "Wanita Kantor 2",              "Bisnis" },
    { 152, "Wanita Dress Pendek",          "Kasual" },
    { 169, "Wanita Muda Asia",             "Kasual" },
    { 172, "Kasir Kasino 2",               "Pekerja" },
    { 190, "Wanita Kasual 3",              "Kasual" },
    { 191, "Wanita Jaket Hitam",           "Kasual" },
    { 192, "Wanita Biker",                 "Kasual" },
    { 193, "Wanita Jaket Coklat",          "Kasual" },
    { 194, "Wanita Kantor 3",              "Bisnis" },
    { 195, "Wanita Street 4",              "Kasual" },
    { 211, "Pekerja Toko / Pelayan",       "Pekerja" },
    { 214, "Pelayan Restoran",             "Pekerja" },
    { 215, "Wanita Kasual 4",              "Kasual" },
    { 216, "Wanita Kaya 3",                "Bisnis" },
    { 219, "Wanita Kaya 4",                "Bisnis" },
    { 226, "Wanita Muda 2",                "Kasual" },
    { 233, "Wanita Muda 3",                "Kasual" },
    { 251, "Penjaga Pantai (Lifeguard)",   "Pantai" },
    { 263, "Wanita Asia Kasual",           "Kasual" },
};
inline constexpr size_t kFemalePedCount = sizeof(kFemalePeds) / sizeof(kFemalePeds[0]);

// ============================================================
// KATALOG AKTOR SPESIAL (GTA SA Special / Story Actors)
// Dimuat aman via CStreaming::RequestSpecialChar ke slot 0..9 (model 290..299)
// ============================================================
inline constexpr SpecialPedCatalogEntry kSpecialPeds[] = {
    { "truth",   "The Truth",             "Cerita" },
    { "maccer",  "Maccer",                "Cerita" },
    { "sweet",   "Sweet Johnson",         "Cerita" },
    { "smoke",   "Big Smoke",             "Cerita" },
    { "ryder",   "Ryder",                 "Cerita" },
    { "tenpen",  "Frank Tenpenny",        "CRASH" },
    { "pulaski", "Eddie Pulaski",         "CRASH" },
    { "hern",    "Jimmy Hernandez",       "CRASH" },
    { "cesar",   "Cesar Vialpando",       "Cerita" },
    { "kendl",   "Kendl Johnson",         "Cerita" },
    { "cat",     "Catalina",              "Cerita" },
    { "wuzimu",  "Wu Zi Mu (Woozie)",     "Triad" },
    { "torino",  "Mike Toreno",           "Cerita" },
    { "ogloc",   "OG Loc",                "Cerita" },
    { "maddogg", "Madd Dogg",             "Cerita" },
    { "zero",    "Zero",                  "Cerita" },
    { "jizzy",   "Jizzy B.",              "Loco" },
    { "tbone",   "T-Bone Mendez",         "Loco" },
    { "paul",    "Kent Paul",             "Cerita" },
    { "rose",    "Ken Rosenberg",         "Cerita" },
    { "sindaco", "Johnny Sindacco",       "Mafia" },
    { "emmet",   "Emmet",                 "Grove" },
    { "andre",   "Andre",                 "Cerita" },
    { "bb",      "Big Bear (Besar)",      "Cerita" },
    { "bbthin",  "Big Bear (Kurus)",      "Cerita" },
    { "jethro",  "Jethro",                "Cerita" },
    { "dwaine",  "Dwaine",                "Cerita" },
    { "janitor", "Janitor Kasino",        "Staf" },
};
inline constexpr size_t kSpecialPedCount = sizeof(kSpecialPeds) / sizeof(kSpecialPeds[0]);

// ============================================================
// KATALOG ANIMASI AKTOR (60+ Built-in GTA SA IFP Animations)
// ============================================================
inline constexpr const char* kAnimCategories[] = {
    "Semua",
    "Diam / Pose",
    "Duduk / Santai",
    "Joget / Musik",
    "Kerja / Aksi",
    "Obrolan / Sikap",
    "Sport / Jalan"
};
inline constexpr int kAnimCategoryCount = sizeof(kAnimCategories) / sizeof(kAnimCategories[0]);

inline constexpr AnimCatalogEntry kActorAnims[] = {
    // --- Diam / Pose ---
    { "Diam / Pose",     "Berdiri Normal",            "PED",         "IDLE_stance",       true },
    { "Diam / Pose",     "Berdiri Lelah",             "PED",         "IDLE_tired",        true },
    { "Diam / Pose",     "Berdiri Gaya Gang",         "PED",         "IDLE_gang1",        true },
    { "Diam / Pose",     "Bersandar (Lean)",          "GANGS",       "leanIDLE",          true },
    { "Diam / Pose",     "Pose Polisi Diam",          "COP_AMBIENT", "Coplook_loop",      true },
    { "Diam / Pose",     "Polisi Berpikir",           "COP_AMBIENT", "Coplook_think",     true },
    { "Diam / Pose",     "Polisi Lihat Jam",          "COP_AMBIENT", "Coplook_watch",     true },
    { "Diam / Pose",     "Polisi Mengangguk",         "COP_AMBIENT", "Coplook_nod",       true },
    { "Diam / Pose",     "Dealer Diam",               "DEALER",      "DEALER_IDLE",       true },
    { "Diam / Pose",     "Dealer Sikap 2",            "DEALER",      "DEALER_IDLE_02",    true },
    { "Diam / Pose",     "Angkat Tangan",             "PED",         "handsup",           true },
    { "Diam / Pose",     "Bersedekap / Menonton",     "OTB",         "wtchrace_loop",     true },
    { "Diam / Pose",     "Pose Tahan Pedang/Tongkat", "BASEBALL",    "Bat_IDLE",          true },

    // --- Duduk / Santai ---
    { "Duduk / Santai",  "Duduk Kursi Diam",          "PED",         "SEAT_idle",         true },
    { "Duduk / Santai",  "Duduk Turun",               "PED",         "SEAT_down",         false },
    { "Duduk / Santai",  "Duduk Taman (Pria)",        "BEACH",       "ParkSit_M_loop",    true },
    { "Duduk / Santai",  "Duduk Taman (Wanita)",      "BEACH",       "ParkSit_W_loop",    true },
    { "Duduk / Santai",  "Duduk Menunggu (Wanita)",   "BEACH",       "SitnWait_loop_W",   true },
    { "Duduk / Santai",  "Berjemur Pantai",           "BEACH",       "bather",            true },
    { "Duduk / Santai",  "Tiduran Telentang",         "BEACH",       "Lay_Bac_Loop",      true },
    { "Duduk / Santai",  "Tiduran Santai 2",          "SUNBATHE",    "batherdown",        true },
    { "Duduk / Santai",  "Lemas / Duduk Lantai",      "CRACK",       "crckidle2",         true },
    { "Duduk / Santai",  "Tidur / Pingsan",           "CRACK",       "crckidle4",         true },
    { "Duduk / Santai",  "Duduk Mobil Santai",        "LOWRIDER",    "lrgirl_l0_loop",    true },

    // --- Joget / Musik ---
    { "Joget / Musik",   "Joget Loop",                "DANCING",     "dance_loop",        true },
    { "Joget / Musik",   "Joget Bawah",               "DANCING",     "DAN_Down_A",        true },
    { "Joget / Musik",   "Joget Kiri",                "DANCING",     "DAN_Left_A",        true },
    { "Joget / Musik",   "Joget Tengah",              "DANCING",     "DAN_Loop_A",        true },
    { "Joget / Musik",   "Joget Kanan",               "DANCING",     "DAN_Right_A",       true },
    { "Joget / Musik",   "Joget Atas",                "DANCING",     "DAN_Up_A",          true },
    { "Joget / Musik",   "Joget Gaya 1 (M_a)",        "DANCING",     "dnce_M_a",          true },
    { "Joget / Musik",   "Joget Gaya 2 (M_b)",        "DANCING",     "dnce_M_b",          true },
    { "Joget / Musik",   "Joget Gaya 3 (M_c)",        "DANCING",     "dnce_M_c",          true },
    { "Joget / Musik",   "Joget Gaya 4 (M_d)",        "DANCING",     "dnce_M_d",          true },
    { "Joget / Musik",   "Joget Gaya 5 (M_e)",        "DANCING",     "dnce_M_e",          true },
    { "Joget / Musik",   "Joget Klub A",              "STRIP",       "strip_A",           true },
    { "Joget / Musik",   "Joget Klub B",              "STRIP",       "strip_B",           true },
    { "Joget / Musik",   "Joget Klub C",              "STRIP",       "strip_C",           true },
    { "Joget / Musik",   "Joget Klub D",              "STRIP",       "strip_D",           true },

    // --- Kerja / Aksi ---
    { "Kerja / Aksi",    "Jongkok Periksa / Kerja",   "BOMBER",      "BOM_Plant_Loop",    true },
    { "Kerja / Aksi",    "Periksa Bawah / Bersih",    "COP_AMBIENT", "Copbrowse_loop",    true },
    { "Kerja / Aksi",    "Cuci Tangan / Sapu Pel",    "BD_FIRE",     "wash_up",           true },
    { "Kerja / Aksi",    "Cuci Muka / Bersih",        "INT_HOUSE",   "wash_up",           true },
    { "Kerja / Aksi",    "CPR / Pertolongan Medis",   "MEDIC",       "CPR",               true },
    { "Kerja / Aksi",    "Merokok Bersandar (Pria)",  "SMOKING",     "M_smklean_loop",    true },
    { "Kerja / Aksi",    "Merokok Bersandar (Wanita)","SMOKING",     "F_smklean_loop",    true },
    { "Kerja / Aksi",    "Merokok Berdiri (Pria)",    "SMOKING",     "M_smkstnd_loop",    true },
    { "Kerja / Aksi",    "Minum Berdiri (Pria)",      "BAR",         "dnk_stndM_loop",    true },
    { "Kerja / Aksi",    "Minum Berdiri (Wanita)",    "BAR",         "dnk_stndF_loop",    true },
    { "Kerja / Aksi",    "Ambil / Pegang Koper",      "MISC",        "Case_pickup",       false },

    // --- Obrolan / Sikap ---
    { "Obrolan / Sikap", "Ngobrol Biasa",             "PED",         "IDLE_chat",         true },
    { "Obrolan / Sikap", "Ngobrol Gaya Gang 1",       "GANGS",       "prtial_gngtlkA",    true },
    { "Obrolan / Sikap", "Ngobrol Gaya Gang 2",       "GANGS",       "prtial_gngtlkB",    true },
    { "Obrolan / Sikap", "Ngobrol Gaya Gang 3",       "GANGS",       "prtial_gngtlkC",    true },
    { "Obrolan / Sikap", "Salaman Gang 1",            "GANGS",       "hndshkfa",          false },
    { "Obrolan / Sikap", "Salaman Gang 2",            "GANGS",       "hndshkba",          false },
    { "Obrolan / Sikap", "Melambai Tangan (Wave)",    "ON_LOOKERS",  "wave_loop",         true },
    { "Obrolan / Sikap", "Menunjuk Arah (Point)",     "ON_LOOKERS",  "point_loop",        true },
    { "Obrolan / Sikap", "Berteriak (Shout)",         "ON_LOOKERS",  "shout_01",          true },
    { "Obrolan / Sikap", "Geleng Kepala",             "MISC",        "plyr_shkhead",      false },
    { "Obrolan / Sikap", "Akhiri Obrolan",            "PED",         "endchat_03",        false },
    { "Obrolan / Sikap", "Jari Tengah (Taunt)",       "PED",         "FUCKU",             false },

    // --- Sport / Jalan ---
    { "Sport / Jalan",   "Shadow Boxing",             "GYMNASIUM",   "gym_shadowbox",     true },
    { "Sport / Jalan",   "Kuda-kuda Tinju",           "FIGHT_B",     "FightB_IDLE",       true },
    { "Sport / Jalan",   "Tinju Ringan",              "BOX",         "BOXHIPIN",          true },
    { "Sport / Jalan",   "Selebrasi Gym",             "BENCHPRESS",  "gym_bp_celebrate",  true },
    { "Sport / Jalan",   "Jalan Biasa (Pria)",        "PED",         "WALK_player",       true },
    { "Sport / Jalan",   "Jalan Gaya Gang",           "PED",         "WALK_gang1",        true },
    { "Sport / Jalan",   "Jalan Normal (Wanita)",     "PED",         "WOMAN_walknorm",    true },
    { "Sport / Jalan",   "Jalan Anggun (Wanita)",     "PED",         "WOMAN_walksexy",    true },
    { "Sport / Jalan",   "Lari di Tempat",            "PED",         "RUN_player",        true },
};
inline constexpr size_t kActorAnimCount = sizeof(kActorAnims) / sizeof(kActorAnims[0]);

// ============================================================
// KATALOG OBJEK PEGANGAN AKTOR (Handheld Props / Tools)
// ============================================================
inline constexpr HeldPropEntry kHeldProps[] = {
    { 18644, "Obeng (Screwdriver)",    0.04f,  0.02f, -0.02f,  90.0f,  0.0f,   0.0f, "CAR",         "Fixn_Car_Loop",    "Memperbaiki" },
    { 2712,  "Sapu (Broom)",           0.04f,  0.02f, -0.10f,   0.0f,  0.0f,   0.0f, "POOL",        "POOL_Idle_Stance", "Pegang Gagang" },
    { 337,   "Sekop (Shovel)",         0.04f,  0.02f, -0.10f,   0.0f,  0.0f,   0.0f, "BOMBER",      "BOM_Plant_Loop",   "Menggali / Bungkuk" },
    { 19631, "Linggis (Crowbar)",      0.04f,  0.02f,  0.00f,  90.0f,  0.0f,   0.0f, "CAR",         "Fixn_Car_Loop",    "Congkel / Kerja" },
    { 18635, "Palu (Hammer)",          0.04f,  0.02f,  0.00f,  90.0f,  0.0f,   0.0f, "BASEBALL",    "Bat_1",            "Ayun / Ketuk" },
    { 18633, "Kunci Inggris",          0.04f,  0.02f,  0.00f,  90.0f,  0.0f,   0.0f, "CAR",         "Fixn_Car_Loop",    "Perbaiki Baut" },
    { 18641, "Senter (Flashlight)",    0.04f,  0.04f,  0.00f,  90.0f,  0.0f,   0.0f, "COP_AMBIENT", "Coplook_loop",     "Jaga / Senter" },
    { 336,   "Tongkat Bisbol",         0.04f,  0.02f,  0.00f,   0.0f,  0.0f,   0.0f, "BASEBALL",    "Bat_IDLE",         "Pose Tongkat" },
    { 366,   "Pemadam Api",            0.05f,  0.05f, -0.05f,   0.0f,  0.0f,   0.0f, "SPRAYCAN",    "spraycan_fire",    "Semprot Pemadam" },
    { 367,   "Kamera",                 0.04f,  0.06f,  0.00f,   0.0f,  0.0f,   0.0f, "CAMERA",      "camstnd_idleloop", "Bidik Kamera" },
    { 330,   "HP / Ponsel",            0.03f,  0.02f,  0.00f,   0.0f,  0.0f,   0.0f, "PED",         "phone_talk",       "Telepon" },
    { 1485,  "Rokok / Cerutu",         0.02f,  0.02f,  0.00f,   0.0f,  0.0f,   0.0f, "SMOKING",     "M_smkstnd_loop",   "Merokok" },
    { 1486,  "Botol Minum",            0.03f,  0.02f,  0.00f,   0.0f,  0.0f,   0.0f, "BAR",         "dnk_stndM_loop",   "Minum" },
    { 19835, "Gelas Kopi",             0.03f,  0.03f,  0.00f,   0.0f,  0.0f,   0.0f, "BAR",         "dnk_stndM_loop",   "Minum Kopi" },
    { 1210,  "Koper / Tas",            0.05f,  0.00f, -0.22f,   0.0f,  0.0f,  90.0f, "CARRY",       "crry_prtial",      "Bawa Koper" },
    { 19610, "Mikrofon",               0.03f,  0.03f,  0.02f,   0.0f,  0.0f,   0.0f, "RAPPING",     "RAP_A_Loop",       "Rap / Nyanyi" },
    { 19579, "Papan Klip",             0.04f,  0.05f,  0.00f,  90.0f,  0.0f,   0.0f, "COP_AMBIENT", "Coplook_think",    "Cek Papan" },
    { 19317, "Gitar",                  0.06f,  0.06f,  0.00f,   0.0f,  0.0f,   0.0f, "RAPPING",     "RAP_A_Loop",       "Main Gitar" },
    { 19418, "Borgol",                 0.03f,  0.02f,  0.00f,   0.0f,  0.0f,   0.0f, "COP_AMBIENT", "Coplook_loop",     "Siaga Borgol" },
};
inline constexpr size_t kHeldPropCount = sizeof(kHeldProps) / sizeof(kHeldProps[0]);

} // namespace damz::rmobj
