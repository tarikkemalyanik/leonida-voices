// Leonida Voices : parler aux PNJ de GTA VI avec sa voix. Ils ecoutent, repondent avec une voix qui leur va et
// agissent (suivre, fuir, lever les mains, danser, monter en voiture, attaquer...) s'ils sont convaincus.
//
// Boucle : touche maintenue -> micro (audio.h) -> IA (llm.h, Gemini entend la voix directement) -> reponse JSON
// {heard, say, act, tgt, n, mood, trust, fear} -> sous-titre + voix Windows (tts.h) + action dans le jeu.
// Les appels reseau et la synthese tournent sur un thread a part ; les natives du jeu, seulement dans la fibre.
// Mode "Local (PC)" : Whisper + Qwen3-TTS tournent sur la carte graphique (service/server.py, local*.inc) ; Gemini
// ne recoit que du texte et la reponse est dite phrase par phrase pendant qu'elle s'ecrit.
#include <windows.h>
#include <share.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <vector>
#include <cctype>

#include "main.h"
#include "nativecaller.h"

#include "audio.h"
#include "llm.h"
#include "pad_names.h"
#include "persona.h"
#include "tts.h"
#include "util.h"

namespace {

#include "ids.inc"
#include "weapons_table.inc"  // table des armes (Kerosene, MIT)
#include "peds.inc"

using namespace lv;

// ---------------------------------------------------------------------------------------------------------------
// Journal, reglages
// ---------------------------------------------------------------------------------------------------------------
std::wstring g_dir;
FILE* g_log = nullptr;
std::mutex g_logM;

void logf(const char* f, ...) {
    std::lock_guard<std::mutex> l(g_logM);
    if (!g_log) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_log, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap;
    va_start(ap, f);
    vfprintf(g_log, f, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

std::string fmt(const char* f, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof(b), f, ap);
    va_end(ap);
    return b;
}

uint64_t now() { return GetTickCount64(); }

struct Config {
    bool enabled = true;
    int menuKey = VK_F3;
    int talkKey = 'B';
    int typeKey = 'T';         // ecrire au PNJ au lieu de parler
    int padMenu = 0x0002;      // manette : croix bas ouvre le menu (bits XINPUT_GAMEPAD_*, 0 = aucun) ; B / Rond le ferme
    int padTalk = 0x0008;      // manette : maintenir la croix droite pour parler
    bool muteAmbient = true;   // couper les repliques du jeu des gens autour pendant une discussion
    bool remarks = true;       // reactions spontanees (ce qu'ils voient, les compagnons qui lancent un sujet)
    Lang lang = LANG_EN;      // langue des PNJ (et du menu) : en, fr, tr
    bool subtitles = true;
    bool gameSubs = false;     // sous-titres du jeu (en bas au centre) au lieu de ceux du mod
    bool gameLips = true;      // animations faciales sans dialogue
    bool spatial = true;      // voix placees dans l'espace (distance, gauche / droite)
    int voiceMode = 1;         // 0 voix Windows, 1 voix Gemini (accents), 2 local : Whisper + Qwen3-TTS sur le PC
    bool geminiVoices = true;  // voix d'accent Gemini creees (aussi pour le mode local : elles servent de reference)
    int docility = 0;          // 0 facile, 1 normal, 2 difficile
    int volume = 90;          // %
    int model = 0;            // kGeminiModels
    std::string keyGemini;    // en clair en memoire seulement
    std::string keyGroq;      // idem (Groq : secours quand Gemini atteint sa limite, ou premier choix)
    int aiOrder = 0;          // 0 Gemini puis Groq, 1 Groq puis Gemini
    std::string groqModels = "qwen/qwen3.8-27b,openai/gpt-oss-120b";  // qwen : plus rapide, ne refuse pas (essai 2026-12-14)
    std::wstring input, output;
} C;

// Texte selon la langue : anglais, francais, turc.
const char* T3(const char* en, const char* fr, const char* tr) { return C.lang == LANG_TR ? tr : C.lang == LANG_FR ? fr : en; }
const char* langCode() { return C.lang == LANG_TR ? "tr" : C.lang == LANG_FR ? "fr" : "en"; }
// Moteur de voix effectif : Qwen3-TTS (service local) ne parle pas turc, alors en turc "Local" passe par les voix Gemini
// (le reglage enregistre ne change pas).
int voiceMode() { return C.voiceMode == 2 && C.lang == LANG_TR ? 1 : C.voiceMode; }
bool trLocalFallback() { return C.voiceMode == 2 && C.lang == LANG_TR; }
const char* const kTrLocalNotice = "Yerel ses motoru T\xC3\xBCrk\xC3\xA7" "e bilmiyor: Gemini sesleri kullan\xC4\xB1l\xC4\xB1yor";

std::wstring iniPath() { return g_dir + L"\\LeonidaVoices.ini"; }
bool gameSubsReady();    // sous-titres du jeu trouves (version 1.0.2.1)
std::string menuKeys();  // "F3 / RB + \xE2\x86\x90" : touches du menu, pour les messages

std::mutex g_keyM;  // la cle est lue par les threads de fond et changee depuis le menu
std::string apiKey() {
    std::lock_guard<std::mutex> l(g_keyM);
    return C.keyGemini;
}
void setApiKey(const std::string& k) {
    std::lock_guard<std::mutex> l(g_keyM);
    C.keyGemini = k;
}
std::string groqKey() {
    std::lock_guard<std::mutex> l(g_keyM);
    return C.keyGroq;
}
void setGroqKey(const std::string& k) {
    std::lock_guard<std::mutex> l(g_keyM);
    C.keyGroq = k;
}

std::wstring iniStr(const wchar_t* sec, const wchar_t* key, const wchar_t* def = L"") {
    wchar_t b[2048];
    GetPrivateProfileStringW(sec, key, def, b, 2048, iniPath().c_str());
    return b;
}
int iniInt(const wchar_t* sec, const wchar_t* key, int def) { return int(GetPrivateProfileIntW(sec, key, def, iniPath().c_str())); }
void iniSet(const wchar_t* sec, const wchar_t* key, const std::wstring& v) { WritePrivateProfileStringW(sec, key, v.c_str(), iniPath().c_str()); }

void loadConfig() {
    C.enabled = iniInt(L"general", L"enabled", 1) != 0;
    C.menuKey = iniInt(L"general", L"menu_key", VK_F3);
    C.talkKey = iniInt(L"general", L"talk_key", 'B');
    C.typeKey = iniInt(L"general", L"type_key", 'T');
    C.padMenu = iniInt(L"pad", L"menu", 0x0002) & 0xFFFF;
    if (C.padMenu == 0x0204) C.padMenu = 0x0002;  // ancien reglage par defaut (RB + gauche) : croix bas
    C.padTalk = iniInt(L"pad", L"talk", 0x0008) & 0xFFFF;
    C.muteAmbient = iniInt(L"general", L"mute_ambient", 1) != 0;
    C.remarks = iniInt(L"general", L"remarks", 1) != 0;
    {
        const std::wstring l = iniStr(L"general", L"language", L"en");  // anglais par defaut
        C.lang = l == L"fr" ? LANG_FR : l == L"tr" ? LANG_TR : LANG_EN;
    }
    C.subtitles = iniInt(L"general", L"subtitles", 1) != 0;
    C.gameSubs = iniStr(L"general", L"subtitles_style", L"mod") == L"game";
    C.gameLips = iniInt(L"general", L"game_lips", 1) != 0;
    C.spatial = iniInt(L"general", L"spatial", 1) != 0;
    {
        const std::wstring e = iniStr(L"voice", L"engine", L"gemini");
        C.voiceMode = e == L"windows" ? 0 : e == L"local" ? 2 : 1;
        C.geminiVoices = C.voiceMode != 0;
    }
    C.docility = std::clamp(iniInt(L"general", L"docility", 0), 0, 2);
    C.volume = std::clamp(iniInt(L"general", L"volume", 90), 0, 100);
    C.model = std::clamp(iniInt(L"ai", L"model", 0), 0, int(std::size(kGeminiModels)) - 1);
    C.keyGemini = unprotect(narrow(iniStr(L"ai", L"gemini_key")));
    C.keyGroq = unprotect(narrow(iniStr(L"ai", L"groq_key")));
    C.aiOrder = iniStr(L"ai", L"order", L"gemini") == L"groq" ? 1 : 0;
    if (const std::wstring gm = iniStr(L"ai", L"groq_models"); !gm.empty() && gm != L"openai/gpt-oss-120b,openai/gpt-oss-20b")
        C.groqModels = narrow(gm);  // (l'ancienne liste par defaut est remplacee)
    C.input = iniStr(L"audio", L"input");
    C.output = iniStr(L"audio", L"output");
}

void saveConfig() {
    iniSet(L"general", L"enabled", C.enabled ? L"1" : L"0");
    iniSet(L"general", L"menu_key", std::to_wstring(C.menuKey));
    iniSet(L"general", L"talk_key", std::to_wstring(C.talkKey));
    iniSet(L"general", L"type_key", std::to_wstring(C.typeKey));
    iniSet(L"pad", L"menu", std::to_wstring(C.padMenu));
    iniSet(L"pad", L"talk", std::to_wstring(C.padTalk));
    iniSet(L"general", L"mute_ambient", C.muteAmbient ? L"1" : L"0");
    iniSet(L"general", L"remarks", C.remarks ? L"1" : L"0");
    iniSet(L"general", L"language", C.lang == LANG_FR ? L"fr" : C.lang == LANG_TR ? L"tr" : L"en");
    iniSet(L"general", L"subtitles", C.subtitles ? L"1" : L"0");
    iniSet(L"general", L"subtitles_style", C.gameSubs ? L"game" : L"mod");
    iniSet(L"general", L"game_lips", C.gameLips ? L"1" : L"0");
    iniSet(L"general", L"spatial", C.spatial ? L"1" : L"0");
    iniSet(L"voice", L"engine", C.voiceMode == 0 ? L"windows" : C.voiceMode == 2 ? L"local" : L"gemini");
    iniSet(L"general", L"docility", std::to_wstring(C.docility));
    iniSet(L"general", L"volume", std::to_wstring(C.volume));
    iniSet(L"ai", L"provider", L"gemini");
    iniSet(L"ai", L"order", C.aiOrder ? L"groq" : L"gemini");
    iniSet(L"ai", L"groq_key", widen(protect(C.keyGroq)));
    iniSet(L"ai", L"groq_models", widen(C.groqModels));
    iniSet(L"ai", L"model", std::to_wstring(C.model));
    iniSet(L"ai", L"gemini_key", widen(protect(C.keyGemini)));
    iniSet(L"audio", L"input", C.input);
    iniSet(L"audio", L"output", C.output);
}

// ---------------------------------------------------------------------------------------------------------------
// Donnees : scenarios du jeu (nom -> hash) et quartiers
// ---------------------------------------------------------------------------------------------------------------
constexpr uint32_t speechContext(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        char c = *s;
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
        h += uint8_t(c);
        h += h << 10;
        h ^= h >> 6;
    }
    return h;
}

// Les contextes de parole utilisent le cumul avant la finalisation JOAAT.
// Valeurs verifiees sur la version 1.0.2.1 (dont le champ +0x130 en 0x2AA2665).
static_assert(speechContext("GENERIC_SHOCKED_HIGH") == 0x3780E306u);
static_assert(speechContext("GENERIC_CURSE_HIGH") == 0xD24FF087u);
static_assert(speechContext("GENERIC_FRIGHTENED_MED") == 0x5826C8E7u);

uint32_t joaat(const char* s) {
    uint32_t h = speechContext(s);
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

std::map<uint32_t, std::string> g_scenarioNames;
struct District {
    float x, y;
    std::string name;
};
std::vector<District> g_districts;

// Nom de scenario ("stand_smoke") ou hash ("0xF468EA13").
uint32_t scenHash(const char* s) {
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return uint32_t(strtoul(s + 2, nullptr, 16));
    return joaat(s);
}

// Sexe pour lequel le jeu a l'animation de chaque scenario (etiquettes de Kerosene) : 1 femme, 2 homme, 3 les deux.
// Le jeu accepte un scenario de femme sur un homme mais ne lui fait rien jouer : on prend alors la plus proche.
std::unordered_map<uint32_t, uint8_t> g_animSex;

bool scenFits(uint32_t h, bool male) {
    const auto it = g_animSex.find(h);
    return it == g_animSex.end() || (it->second & (male ? 2 : 1));
}

void loadData() {
    FILE* f = nullptr;
    char line[512];
    if (_wfopen_s(&f, (g_dir + L"\\LeonidaVoices\\scenarios.tsv").c_str(), L"r") == 0 && f) {
        while (fgets(line, sizeof line, f)) {
            char* tab = strchr(line, '\t');
            if (!tab) continue;
            std::string name = tab + 1;
            while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
            if (!name.empty() && name != "scenario") g_scenarioNames[joaat(name.c_str())] = name;
        }
        fclose(f);
    }
    if (_wfopen_s(&f, (g_dir + L"\\LeonidaVoices\\anims.tsv").c_str(), L"r") == 0 && f) {
        while (fgets(line, sizeof line, f)) {
            if (line[0] == '#') continue;
            const uint32_t h = uint32_t(strtoul(line, nullptr, 16));
            const char* par = strrchr(line, '(');
            if (!h || !par) continue;
            const bool fem = strstr(par, "Female") != nullptr, mal = strstr(par, "Male") != nullptr && (!fem || strstr(par, ", Male"));
            if (fem || mal) g_animSex[h] = uint8_t((fem ? 1 : 0) | (mal ? 2 : 0));
        }
        fclose(f);
    }
    if (_wfopen_s(&f, (g_dir + L"\\LeonidaVoices\\districts.tsv").c_str(), L"r") == 0 && f) {
        while (fgets(line, sizeof line, f)) {
            char name[256];
            float x, y;
            char* t1 = strchr(line, '\t');
            if (!t1) continue;
            *t1 = 0;
            if (sscanf_s(t1 + 1, "%f\t%f", &x, &y) == 2) g_districts.push_back({x, y, line});
        }
        fclose(f);
    }
    logf("donnees : %zu scenarios, %zu avec le sexe de leur animation, %zu points de quartiers", g_scenarioNames.size(), g_animSex.size(),
         g_districts.size());
}

std::string districtAt(float x, float y) {
    float best = 600.f * 600.f;
    std::string out;
    for (const District& d : g_districts) {
        const float dd = (d.x - x) * (d.x - x) + (d.y - y) * (d.y - y);
        if (dd < best) best = dd, out = d.name;
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Entites
// ---------------------------------------------------------------------------------------------------------------
std::mt19937 g_rng{GetTickCount()};
int irand(int a, int b) { return std::uniform_int_distribution<int>(a, b)(g_rng); }

Ped me() { return vh::invoke<Entity>(id::PLAYER_PED_ID); }
bool exists(const Entity& e) { return e.valid() && vh::invoke<bool>(id::DOES_ENTITY_EXIST, e); }
bool alive(const Entity& e) { return exists(e) && !vh::invoke<bool>(id::IS_PED_DEAD_OR_DYING, e, TRUE); }
Vector3 coords(const Entity& e) { return vh::invoke<Vector3>(id::GET_ENTITY_COORDS, e, FALSE); }
float dist(Vector3 a, Vector3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
bool inVehicle(const Ped& p) { return vh::invoke<bool>(id::IS_PED_IN_ANY_VEHICLE, p, FALSE, FALSE, FALSE); }
Vehicle vehicleOf(const Ped& p) { return vh::invoke<Entity>(id::GET_VEHICLE_PED_IS_USING, p, FALSE); }
Ped seatPed(const Vehicle& v, int s) { return vh::invoke<Entity>(id::GET_PED_IN_VEHICLE_SEAT, v, s); }

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}

uint64_t rd64(uint64_t p) { return readable(p, 8) ? *reinterpret_cast<uint64_t*>(p) : 0; }
uint32_t rd32(uint64_t p) { return readable(p, 4) ? *reinterpret_cast<uint32_t*>(p) : 0; }

#include "gameitems.h"  // armes et personnages par l'inventaire du jeu (repris du mode zombie)
#include "wallet.h"     // argent du joueur (Kerosene, MIT)

// GET_PED_NEARBY_PEDS ecrit dans la 1re case un pointeur vers le tableau du jeu (Kerosene, game.cpp).
std::vector<Ped> nearbyPeds(const Ped& p) {
    std::vector<Ped> out;
    alignas(16) uint64_t buf[8] = {};
    vh::invoke<void>(id::GET_PED_NEARBY_PEDS, p, reinterpret_cast<uint64_t>(buf), -1);
    const uint64_t arr = buf[0];
    if (!readable(arr, 0x30)) return out;
    const uint64_t* q = reinterpret_cast<const uint64_t*>(arr);
    const uint64_t count = q[2];
    if (count > 256 || !readable(arr + 0x28, size_t(count) * 16)) return out;
    for (uint64_t i = 0; i < count; ++i) {
        Entity e;
        e.a = q[5 + i * 2];
        e.b = q[6 + i * 2];
        if (e.valid() && e != p) out.push_back(e);
    }
    return out;
}

std::vector<Vehicle> nearbyVehicles(const Ped& p) {
    std::vector<Vehicle> out;
    alignas(16) uint64_t buf[8] = {};
    vh::invoke<void>(id::GET_PED_NEARBY_VEHICLES, p, reinterpret_cast<uint64_t>(buf));
    const uint64_t arr = buf[0];
    if (!readable(arr, 0x30)) return out;
    const uint64_t* q = reinterpret_cast<const uint64_t*>(arr);
    const uint64_t count = q[2];
    if (count > 256 || !readable(arr + 0x28, size_t(count) * 16)) return out;
    for (uint64_t i = 0; i < count; ++i) {
        Entity e;
        e.a = q[5 + i * 2];
        e.b = q[6 + i * 2];
        if (e.valid()) out.push_back(e);
    }
    return out;
}

std::string weaponName(uint32_t h) {
    for (const auto& w : kWeaponTable)
        if (w.hash == h) return w.name;
    return {};
}

// Arme en main du joueur (vide si aucune).
std::string heldWeapon(const Ped& p) {
    if (!vh::invoke<bool>(id::IS_PED_ARMED, p, 6)) return {};
    alignas(16) uint64_t cur[2] = {};
    if (vh::invoke<bool>(id::GET_CURRENT_PED_WEAPON, p, reinterpret_cast<uint64_t>(cur), 0, FALSE) && uint32_t(cur[0])) {
        const std::string n = weaponName(uint32_t(cur[0]));
        return n.empty() ? "a weapon" : n;
    }
    return "a weapon";
}

// Groupes connus (relations du jeu). Les inconnus sont notes dans le journal pour completer la liste.
std::string groupOf(const Ped& p) {
    const uint32_t h = vh::invoke<uint32_t>(id::GET_PED_RELATIONSHIP_GROUP_HASH, p);
    // groupes de GTA VI (noms retrouves dans common.rpf avec SixNG), puis ceux de GTA V au cas ou
    static const char* known[] = {"COP", "PLAYER", "CIV", "GEN_POP", "CITY_URBAN", "VICECITY_LOCALS", "TOURIST_YOUNG", "TOURIST_MID_OLD",
                                  "SNOBBY_FASHIONABLE", "SHABBY_HOMELESS", "REL_SERVICE", "REL_GUARD", "REL_BOUNCER", "REL_CONSTRUCTION",
                                  "REL_BOATING", "REL_PED_BRAWLERS", "REL_HATE_ALL_PEDS", "REL_HATE_ALL_PEDS_BUT_PLAYER", "REL_PLAYER_ENEMY",
                                  "REL_PLAYER_DISLIKE", "REL_PLAYER_LIKE", "REL_PLAYER_ALLY", "REL_PLAYER_COP", "REL_COMPANION_GROUP",
                                  "REL_RE_ENEMY", "REL_GANG", "REL_GANG_3AM_CLUB", "REL_GANG_CASHCITY", "REL_GANG_FAP", "REL_GANG_FINAL_CHAPTER",
                                  "REL_GANG_GRAVELLIS", "REL_GANG_GUARDIA", "REL_GANG_KINGFISHERS", "REL_GANG_KOLT_AND_ASSOCIATES",
                                  "REL_GANG_LA_POLILLA_NEGRA", "REL_GANG_M7", "REL_GANG_PTT", "REL_GANG_RUSSIANMAFIA", "REL_GANG_SAN_4_SAN",
                                  "REL_PILL_GANG", "REL_BILL_MAFIA", "REL_WILD_ANIMAL", "REL_WILD_ANIMAL_BIRD", "REL_WILD_ANIMAL_PREDATOR",
                                  "REL_DOMESTICATED_ANIMAL", "REL_DOMESTICATED_PET_ANIMAL", "REL_ALLIGATOR", "REL_BOAR", "REL_ARCADE_ZOMBIE",
                                  "POLICE", "SECURITY_GUARD", "PRIVATE_SECURITY", "ARMY", "FIREMAN", "MEDIC", "CIVMALE", "CIVFEMALE",
                                  "HATES_PLAYER", "DEALER", "PRISONER"};
    for (const char* k : known)
        if (joaat(k) == h) return k;
    static std::vector<uint32_t> seen;
    if (std::find(seen.begin(), seen.end(), h) == seen.end() && seen.size() < 64) seen.push_back(h), logf("groupe inconnu : %08X", h);
    return {};
}

bool isCop(const std::string& g) { return g == "COP" || g == "POLICE" || g == "REL_PLAYER_COP"; }
// Ce que le groupe dit de la personne, pour l'IA ("" : un passant ordinaire)
const char* groupTag(const std::string& g) {
    if (isCop(g)) return "cop ";
    if (g.find("GANG") != std::string::npos || g.find("MAFIA") != std::string::npos) return "gang member ";
    if (g == "REL_GUARD" || g == "REL_BOUNCER" || g == "SECURITY_GUARD" || g == "PRIVATE_SECURITY") return "security ";
    if (g.rfind("TOURIST", 0) == 0) return "tourist ";
    if (g == "SHABBY_HOMELESS") return "homeless ";
    if (g == "SNOBBY_FASHIONABLE") return "posh ";
    if (g == "REL_CONSTRUCTION") return "construction worker ";
    if (g == "REL_HATE_ALL_PEDS" || g == "REL_PLAYER_ENEMY") return "hostile ";
    return "";
}

// ---------------------------------------------------------------------------------------------------------------
// PNJ avec qui on a parle
// ---------------------------------------------------------------------------------------------------------------
enum class Mode { Idle, Listening, Thinking, Acting, Following, Bodyguard, Scenario, Gone };

struct Npc {
    Ped ped;
    std::string name, traits, group, was;  // was : ce qu'il faisait quand on est arrive
    std::string role = "local", accent = "american", bucket;  // profil (nom du modele) et voix Gemini (accent_sexe)
    std::string voiceId;                                       // voix Gemini choisie a sa premiere replique (gardee)
    char age = 'm';
    bool male = true;
    uint64_t model = 0;
    bool named = false;  // personnage du scenario : on se souvient de lui d'une partie a l'autre
    int voice = -1, pitch = 0, rate = 0;
    int trust = 0, fear = 0;
    std::string mood = "calm";
    int wallet = 0;
    std::vector<Turn> hist;
    Mode mode = Mode::Idle;
    uint64_t lastTalk = 0, nextFollow = 0;
    bool mission = false;
    // enchainements (voler une voiture, chauffeur, racket...) : etape, cible, vehicule, destination
    enum class Chain { None, StealCar, Carjack, Chauffeur, Drive, Rob, Pickpocket, Introduce, Lookout, Goto, Heal, CarWork, Scare, Hide,
                       RobPlayer, Tail, PickUp, Wait } chain = Chain::None;
    int step = 0, loot = 0;
    bool fast = false, nemesis = false, hasDest = false, followDest = false;
    Entity veh, target;
    Vector3 dest;
    uint64_t chainAt = 0, chainNext = 0, warnedAt = 0;
    std::string chainPlace, chainAct;  // chainAct : l'action qui a lance l'enchainement (variantes)
    Mode resumeMode = Mode::Idle;      // suivait le joueur avant l'enchainement : il reprend apres
    // comportements durables, qui se combinent avec suivre / garder / conduire (fight_all, defend_me, attack_cops, hurry...)
    bool aggro = false, defend = false, copHunter = false, hurry = false, slow = false, stayInCar = false, fists = false;
    bool hunting = false;        // parti chercher quelqu'un a combattre (fight_all sans cible)
    int idleFight = 0;           // ordres de combat relances d'affilee sans qu'il se batte
    Entity foe;                  // celui qu'il combat en ce moment
    Entity lastTgt;              // la derniere personne qu'on lui a designee ("tape-le" sans redire qui)
    uint64_t foeAt = 0, nextScan = 0, nextFight = 0, posted = 0, emoteUntil = 0;
    int paid = 0;           // argent recu du joueur pour un service (rappele a l'IA : il doit le faire)
    uint64_t paidAt = 0;
    std::string paidFor;    // ce que le joueur demandait quand il a paye
    // voix dans l'espace : volume, portee et etouffement lisses ; derniere ligne de vue ; levres ; pose d'humeur
    float vGain = 1.f, vRange = 1.f;
    bool wasSpeaking = false, poseOk = false, poseTalk = false;
    uint64_t nextLips = 0, poseAt = 0, nextFace = 0, poseCheck = 0, poseSince = 0;
    uint32_t pose = 0;
    std::vector<uint32_t> badPose;  // attitudes que le jeu a refusees pour ce PNJ
    uint64_t gestUntil = 0, gestReq = 0;  // geste de conversation en cours / dictionnaire demande a
    int gestWant = 0, lastGest = -1;      // geste en attente de son dictionnaire (index + 1), dernier joue
    // animation demandee : les scenarios a essayer encore si le jeu refuse celui en cours, et quand verifier
    std::vector<uint32_t> scenTry;
    uint64_t scenCheck = 0;
    std::string scenAct;
    // combat : vie de la cible au dernier controle ; cibles qu'il n'arrive pas a blesser (ignorees ensuite)
    int foeHp = 0;
    uint64_t foeCheck = 0;
    std::vector<Entity> skip;
    std::vector<Act> queue;      // actions demandees pour apres l'enchainement en cours
    std::string postAct;         // poste tenu (stay, guard_area, patrol, defend_me) : repris apres un combat
    // memoire (idee de ViceNET) : qui il est, ce qu'il retient, sa relation avec le joueur ; numero de contact
    std::string bio, rel;            // rel : "", contact, dating, married, ex
    std::vector<std::string> notes;  // souvenirs, les plus recents a la fin (12 au plus)
    int pid = 0;                     // fiche dans le repertoire (0 : aucune)
    std::string fightNote;           // comment s'est fini son dernier combat
    uint64_t fightAt = 0;
    int hpMe0 = 0, hpFoe0 = 0;       // vie au debut d'une bagarre a mains nues (elle s'arrete a la moitie)
    bool greetOnArrive = false;      // appele depuis le repertoire : il te salue en arrivant
    // Animation du visage pilotee par la voix IA
    bool lipWas = false, lipAlternate = false;
    uint64_t lastFaceLine = 0;
    uint64_t nextRemark = 0;
    // reprises de ViceNET (more.inc) : dette, surnoms, couple libre, ivresse, voiture a soi, trajets, commissions
    int owed = 0;                    // > 0 : le joueur lui doit ; < 0 : il doit au joueur
    uint64_t dueAt = 0;              // echeance de la dette (0 : aucune)
    std::string nick, aka;           // comment il appelle le joueur ; comment les autres l'appellent
    bool openRel = false, carFollow = false, leaving = false, errandStop = false;
    float drunk = 0.f;               // 0 sobre ... 100 ivre mort
    uint64_t drunkAt = 0, outfitAt = 0, stepOutUntil = 0, nextCarFollow = 0, carFollowAt = 0, waitUntil = 0;
    uint64_t carModel = 0;           // le modele de sa voiture
    Vehicle ownCar, rideVeh;
    Entity carTarget, lead;          // lead : celui qui l'a appele en renfort
    Ped ridePax;
    std::string ridePlace;
    int rideStage = 0, cstyle = 0;
};
std::vector<Npc> g_npcs;

const char* kMaleNames[] = {"Marco", "Tyrell", "Jake", "Luis", "Dwayne", "Kevin", "Carlos", "Brandon", "Andre", "Mike", "Jorge", "Travis",
                            "Derek", "Omar", "Ray", "Hector", "Darnell", "Cody", "Manny", "Earl", "Vince", "Reggie", "Tony", "Felix"};
const char* kFemaleNames[] = {"Maria", "Ashley", "Keisha", "Brittany", "Yolanda", "Jessica", "Carmen", "Tiffany", "Destiny", "Gloria",
                              "Amber", "Paola", "Shanice", "Kayla", "Rosa", "Tasha", "Megan", "Daniela", "Crystal", "Bev", "Nicole", "Lupe"};
const char* kTraits[] = {"naive", "suspicious", "brave", "cowardly", "aggressive", "friendly", "greedy", "rude", "chatty", "shy",
                         "paranoid", "flirty", "sarcastic", "nervous", "generous", "stingy", "tough", "gullible", "hot-headed",
                         "laid-back", "nosy", "religious", "party animal", "grumpy"};

void requestVoice(const std::string& bucket, bool urgent);  // voix Gemini de cet accent et de ce sexe (creee au besoin)

#include "world.inc"

// Memoire (LeonidaVoices-memoire.ini) : les personnages du scenario (une section par modele : ils sont uniques) et le
// repertoire de contacts (une section par fiche, idee de ViceNET) : prenom, caractere, accent, qui il est, ses souvenirs,
// sa relation avec le joueur et les 4 derniers echanges.
std::wstring memoryPath() { return g_dir + L"\\LeonidaVoices-memoire.ini"; }
std::string memGet(const std::wstring& sec, const wchar_t* k) {
    static wchar_t b[16384];
    GetPrivateProfileStringW(sec.c_str(), k, L"", b, 16384, memoryPath().c_str());
    return narrow(b);
}
void memSet(const std::wstring& sec, const wchar_t* k, const std::string& v) {
    WritePrivateProfileStringW(sec.c_str(), k, widen(v).c_str(), memoryPath().c_str());
}
std::string packList(const std::vector<std::string>& v) {
    std::string j;
    for (const std::string& x : v) j += (j.empty() ? "" : "\x1e") + x;
    return base64(reinterpret_cast<const uint8_t*>(j.data()), j.size());
}
std::vector<std::string> unpackList(const std::string& b64) {
    const std::vector<uint8_t> raw = unbase64(b64);
    const std::string t(raw.begin(), raw.end());
    std::vector<std::string> out;
    size_t at = 0;
    while (at <= t.size() && !t.empty()) {
        const size_t e = t.find('\x1e', at);
        out.push_back(t.substr(at, e == std::string::npos ? std::string::npos : e - at));
        if (e == std::string::npos) break;
        at = e + 1;
    }
    return out;
}
void readMind(Npc& n, const std::wstring& sec) {
    if (const std::string t = memGet(sec, L"traits"); !t.empty()) n.traits = t;
    if (const std::string a = memGet(sec, L"accent"); !a.empty()) n.accent = a, n.bucket = n.accent + "_" + (n.male ? "m" : "f");
    n.trust = atoi(memGet(sec, L"trust").c_str());
    n.bio = memGet(sec, L"bio");
    n.rel = memGet(sec, L"rel");
    n.notes = unpackList(memGet(sec, L"notes"));
    n.owed = atoi(memGet(sec, L"owed").c_str());
    n.nick = memGet(sec, L"nick");
    n.aka = memGet(sec, L"aka");
    n.openRel = memGet(sec, L"open") == "1";
    n.carModel = strtoull(memGet(sec, L"car").c_str(), nullptr, 16);
    n.hist.clear();
    for (int i = 0; i < 4; ++i) {
        const std::vector<uint8_t> raw = unbase64(memGet(sec, widen(fmt("t%d", i)).c_str()));
        const std::string t(raw.begin(), raw.end());
        const size_t sep = t.find('\x1f');
        if (sep != std::string::npos) n.hist.push_back({t.substr(0, sep), t.substr(sep + 1)});
    }
}
void writeMind(const Npc& n, const std::wstring& sec) {
    memSet(sec, L"name", n.name);
    memSet(sec, L"traits", n.traits);
    memSet(sec, L"accent", n.accent);
    memSet(sec, L"trust", std::to_string(n.trust));
    memSet(sec, L"bio", n.bio);
    memSet(sec, L"rel", n.rel);
    memSet(sec, L"notes", packList(n.notes));
    memSet(sec, L"owed", n.owed ? std::to_string(n.owed) : std::string());
    memSet(sec, L"nick", n.nick);
    memSet(sec, L"aka", n.aka);
    memSet(sec, L"open", n.openRel ? "1" : "");
    memSet(sec, L"car", n.carModel ? fmt("%016llX", (unsigned long long)n.carModel) : std::string());
    for (int i = 0; i < 4; ++i) {
        std::string v;
        if (i < int(n.hist.size())) {
            const std::string t = n.hist[size_t(i)].heard + "\x1f" + n.hist[size_t(i)].reply;
            v = base64(reinterpret_cast<const uint8_t*>(t.data()), t.size());
        }
        memSet(sec, widen(fmt("t%d", i)).c_str(), v);
    }
}
std::wstring modelSec(const Npc& n) { return widen(fmt("m%016llX", (unsigned long long)n.model)); }
std::wstring contactSec(int id) { return widen(fmt("c%d", id)); }

void loadMemory(Npc& n) {
    const std::wstring sec = modelSec(n);
    const std::string name = memGet(sec, L"name");
    if (name.empty()) return;
    n.name = name;
    readMind(n, sec);
    logf("memoire : %s se souvient de %zu echange(s), %zu souvenir(s)", n.name.c_str(), n.hist.size(), n.notes.size());
}

// Repertoire : les gens qui t'ont donne leur numero. On peut les faire venir depuis le menu (F3).
struct Contact {
    int id = 0;
    std::string name, rel;
    uint64_t model = 0;
    bool male = true;
    char age = 'm';
};
std::vector<Contact> g_contacts;
void writeContactList() {
    std::string l;
    for (const Contact& c : g_contacts) l += (l.empty() ? "" : ",") + std::to_string(c.id);
    memSet(L"contacts", L"list", l);
}
void loadContacts() {
    g_contacts.clear();
    const std::string l = memGet(L"contacts", L"list");
    for (size_t at = 0; at < l.size();) {
        const size_t e = l.find(',', at);
        const int id = atoi(l.substr(at, e == std::string::npos ? std::string::npos : e - at).c_str());
        if (id > 0) {
            const std::wstring sec = contactSec(id);
            Contact c;
            c.id = id, c.name = memGet(sec, L"name"), c.rel = memGet(sec, L"rel");
            c.model = std::strtoull(memGet(sec, L"model").c_str(), nullptr, 16);
            c.male = memGet(sec, L"male") != "0";
            const std::string ag = memGet(sec, L"age");
            c.age = ag.empty() ? 'm' : ag[0];
            if (c.model && !c.name.empty()) g_contacts.push_back(c);
        }
        if (e == std::string::npos) break;
        at = e + 1;
    }
    logf("repertoire : %zu contact(s)", g_contacts.size());
}
void saveContact(const Npc& n) {
    if (!n.pid) return;
    const std::wstring sec = contactSec(n.pid);
    memSet(sec, L"model", fmt("%016llX", (unsigned long long)n.model));
    memSet(sec, L"male", n.male ? "1" : "0");
    memSet(sec, L"age", std::string(1, n.age));
    writeMind(n, sec);
    for (Contact& c : g_contacts)
        if (c.id == n.pid) c.name = n.name, c.rel = n.rel;
}
void addContact(Npc& n) {
    if (n.pid || !n.model || n.named) return;  // personnage du scenario : sa memoire est deja gardee (et on ne le duplique pas)
    int next = std::max(1, atoi(memGet(L"contacts", L"next").c_str()));
    for (const Contact& c : g_contacts) next = std::max(next, c.id + 1);
    memSet(L"contacts", L"next", std::to_string(next + 1));
    n.pid = next;
    if (n.rel.empty()) n.rel = "contact";
    g_contacts.push_back({n.pid, n.name, n.rel, n.model, n.male, n.age});
    writeContactList();
    saveContact(n);
    logf("repertoire : %s ajoute (fiche %d)", n.name.c_str(), n.pid);
}
void forgetContact(int id) {
    g_contacts.erase(std::remove_if(g_contacts.begin(), g_contacts.end(), [id](const Contact& c) { return c.id == id; }), g_contacts.end());
    writeContactList();
    WritePrivateProfileStringW(contactSec(id).c_str(), nullptr, nullptr, memoryPath().c_str());  // efface la section
}
void applyContact(Npc& n, int id) {
    const std::wstring sec = contactSec(id);
    n.pid = id;
    n.name = memGet(sec, L"name");
    const std::string ag = memGet(sec, L"age");
    if (!ag.empty()) n.age = ag[0];
    readMind(n, sec);
}

void saveMemory(const Npc& n) {
    if (n.named) {
        const std::wstring sec = modelSec(n);
        writeMind(n, sec);
    }
    saveContact(n);
}

Npc* findNpc(const Ped& p) {
    for (Npc& n : g_npcs)
        if (n.ped == p) return &n;
    return nullptr;
}

std::vector<VoiceInfo> g_voices;  // rempli par le thread de travail
std::mutex g_voicesM;

int pickVoice(bool male) {
    std::lock_guard<std::mutex> l(g_voicesM);
    const LANGID want = C.lang == LANG_FR ? 0x40C : C.lang == LANG_TR ? 0x41F : 0x409;
    std::vector<int> same, lang;
    for (int i = 0; i < int(g_voices.size()); ++i) {
        if (g_voices[size_t(i)].lang != want) continue;
        lang.push_back(i);
        if (g_voices[size_t(i)].male == male) same.push_back(i);
    }
    const std::vector<int>& pool = !same.empty() ? same : !lang.empty() ? lang : std::vector<int>{};
    if (pool.empty()) return g_voices.empty() ? -1 : 0;
    return pool[size_t(irand(0, int(pool.size()) - 1))];
}

Npc& meet(const Ped& p) {
    if (Npc* n = findNpc(p)) return *n;
    if (g_npcs.size() >= 16) {  // on oublie le plus ancien
        auto old = std::min_element(g_npcs.begin(), g_npcs.end(), [](const Npc& a, const Npc& b) { return a.lastTalk < b.lastTalk; });
        g_npcs.erase(old);
    }
    Npc n;
    n.ped = p;
    n.male = vh::invoke<bool>(id::IS_PED_MALE, p);
    n.name = n.male ? kMaleNames[irand(0, int(std::size(kMaleNames)) - 1)] : kFemaleNames[irand(0, int(std::size(kFemaleNames)) - 1)];
    static const char* easy[] = {"naive", "friendly", "chatty", "generous", "laid-back", "gullible", "party animal", "flirty", "greedy", "nosy"};
    auto trait = [&]() -> const char* {
        if (C.docility == 0 && irand(0, 9) < 8) return easy[irand(0, int(std::size(easy)) - 1)];
        return kTraits[irand(0, int(std::size(kTraits)) - 1)];
    };
    const char* ta = trait();
    const char* tb = trait();
    for (int k = 0; k < 5 && !strcmp(ta, tb); ++k) tb = trait();
    n.traits = std::string(ta) + ", " + tb;
    n.trust = C.docility == 0 ? 2 : C.docility == 1 ? 0 : -1;
    n.group = groupOf(p);
    // profil d'apres le nom du modele (tools/gen_peds.py) : role, age, accents possibles
    const uint64_t model = vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, p);
    n.model = model;
    const PedProfile* prof = nullptr;
    for (const PedProfile& pp : kPedProfiles)
        if (pp.model == model) prof = &pp;
    int total = 0;
    if (prof) {
        n.role = prof->role;
        n.age = prof->age == 'x' ? (irand(0, 9) < 6 ? 'y' : 'm') : prof->age;
        for (uint8_t w : prof->w) total += w;
    } else {
        n.age = irand(0, 9) < 5 ? 'y' : 'm';
    }
    if (total > 0) {
        int r = irand(1, total);
        for (size_t k = 0; k < std::size(kAccentIds); ++k)
            if ((r -= prof->w[k]) <= 0) {
                n.accent = kAccentIds[k];
                break;
            }
    } else {
        static const char* fl[] = {"latino", "cuban", "haitian", "american", "southern", "african", "jamaican", "newyork"};
        n.accent = fl[irand(0, int(std::size(fl)) - 1)];
    }
    n.bucket = n.accent + "_" + (n.male ? "m" : "f");
    n.named = prof && prof->named;
    if (n.named) loadMemory(n);
    logf("modele %016llX : %s", (unsigned long long)model, prof ? prof->role : "inconnu");
    n.wallet = int(vh::invoke<uint32_t>(id::GET_PED_MONEY, p));
    if (n.wallet <= 0 || n.wallet > 5000) n.wallet = irand(5, 120);
    n.voice = pickVoice(n.male);
    // voix : chaque PNJ a sa hauteur et son debit
    n.pitch = n.male ? irand(-4, 2) : irand(-1, 4);
    n.rate = irand(-1, 1);
    // ce qu'il faisait (lu avant de l'interrompre)
    if (vh::invoke<bool>(id::IS_PED_USING_ANY_SCENARIO, p, FALSE)) {
        const uint32_t sc = uint32_t(vh::invoke<int>(id::GET_SCENARIO_POINT_TYPE_PED_IS_USING, p));
        auto it = g_scenarioNames.find(sc);
        if (it != g_scenarioNames.end()) n.was = it->second;
    }
    if (n.was.empty()) {
        if (vh::invoke<bool>(id::IS_PED_RUNNING_MOBILE_PHONE_TASK, p, FALSE)) n.was = "on the phone";
        else if (inVehicle(p)) n.was = "sitting in a vehicle";
        else if (vh::invoke<bool>(id::IS_PED_RUNNING, p)) n.was = "running";
        else if (vh::invoke<bool>(id::IS_PED_WALKING, p)) n.was = "walking down the street";
        else n.was = "standing around";
    }
    if (vh::invoke<bool>(id::IS_PED_DRUNK, p)) n.was += ", drunk";
    logf("rencontre : %s (%s), %s, %s, accent %s (%s), groupe %s, %d $, faisait : %s", n.name.c_str(), n.male ? "H" : "F",
         n.role.c_str(), n.traits.c_str(), n.accent.c_str(), n.bucket.c_str(), n.group.empty() ? "?" : n.group.c_str(), n.wallet, n.was.c_str());
    vh::invoke<void>(id::SET_PED_CAN_PLAY_GESTURE_ANIMS, p, TRUE, 0);  // gestes du jeu pendant qu'il parle
    vh::invoke<void>(id::SET_PED_CAN_HEAD_IK, p, TRUE);               // la tete suit ce qu'il regarde
    g_npcs.push_back(n);
    requestVoice(n.bucket, true);
    return g_npcs.back();
}

// Garder le PNJ (pas de disparition) tant qu'on s'en occupe.
void hold(Npc& n) {
    if (!n.mission) {
        vh::invoke<void>(id::SET_ENTITY_AS_MISSION_ENTITY, n.ped, TRUE, TRUE);
        n.mission = true;
    }
    vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, n.ped, TRUE);
    // Aucune replique du jeu lancee pour la bouche. Garder les gestes disponibles.
}

void letGo(Npc& n, bool wander) {
    n.aggro = n.defend = n.copHunter = n.hurry = n.slow = n.stayInCar = n.fists = false;
    n.foe = Entity{};
    n.queue.clear();
    n.posted = 0;
    if (!exists(n.ped)) return;
    vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, n.ped, FALSE);
    if (wander) {
        vh::invoke<void>(id::CLEAR_PED_TASKS, n.ped, FALSE, FALSE);
        vh::invoke<void>(id::TASK_WANDER_STANDARD, n.ped, 10.f, 10);
    }
    if (n.mission) {
        alignas(16) Entity ref = n.ped;
        vh::invoke<void>(id::SET_PED_AS_NO_LONGER_NEEDED, reinterpret_cast<uint64_t>(&ref));
        n.mission = false;
    }
    n.mode = Mode::Idle;
}

// ---------------------------------------------------------------------------------------------------------------
// Contexte envoye a l'IA (une ligne)
// ---------------------------------------------------------------------------------------------------------------
std::vector<Ped> g_near;      // NEAR du dernier contexte : l'IA s'y refere par index (tgt)
std::vector<Vehicle> g_cars;  // CARS du dernier contexte (car)

std::string direction(const Ped& from, Vector3 to) {
    const Vector3 a = coords(from), f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, from);
    const float dx = to.x - a.x, dy = to.y - a.y;
    const float ang = std::atan2(f.x * dy - f.y * dx, f.x * dx + f.y * dy) * 57.2958f;  // >0 : a gauche
    if (std::fabs(ang) < 40.f) return "ahead";
    if (std::fabs(ang) > 140.f) return "behind";
    return ang > 0 ? "left" : "right";
}

const char* drunkWord(float v);  // more.inc
std::string context(Npc& n) {
    const Ped p = me();
    const Vector3 pc = coords(p), nc = coords(n.ped);
    static const char* days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    const int h = vh::invoke<int>(id::GET_CLOCK_HOURS), m = vh::invoke<int>(id::GET_CLOCK_MINUTES);
    const int d = vh::invoke<int>(id::GET_CLOCK_DAY_OF_WEEK);
    std::string s = fmt("CTX %02d:%02d %s", h, m, d >= 0 && d < 7 ? days[d] : "");
    if (const std::string w = weatherNow(); !w.empty()) s += ", " + w;
    const std::string where = districtAt(nc.x, nc.y);
    if (!where.empty()) s += ". Place " + where;
    if (safe<int>(id::GET_INTERIOR_FROM_ENTITY, n.ped) != 0) s += ", indoors";
    s += fmt(". YOU %s, %s, %s%s, %s, $%d, mood %s, trust %d, fear %d, was %s", n.name.c_str(), n.male ? "man" : "woman", n.role.c_str(),
             isCop(n.group) ? " on duty" : "", n.traits.c_str(), n.wallet, n.mood.c_str(), n.trust, n.fear, n.was.c_str());
    if (n.bio.empty()) s += ". NEW: fill bio";
    else s += ". BIO " + n.bio;
    if (!n.rel.empty()) s += ". REL " + n.rel + (n.rel == "contact" ? " (you gave the player your number)" : "") + (n.openRel ? " (open)" : "");
    if (!n.nick.empty()) s += ". YOU CALL THE PLAYER \"" + n.nick + "\"";
    if (n.owed > 0) s += fmt(". DEBT the player owes you $%d%s", n.owed, n.dueAt ? fmt(", due in %d min", int((n.dueAt > now() ? n.dueAt - now() : 0) / 60000) + 1).c_str() : "");
    if (n.owed < 0) s += fmt(". DEBT you owe the player $%d", -n.owed);
    if (n.drunk >= 1.f) s += fmt(". DRUNK %s (%.0f/100)", drunkWord(n.drunk), n.drunk);
    if (!n.notes.empty()) {
        std::string mem;
        for (size_t i = n.notes.size() > 6 ? n.notes.size() - 6 : 0; i < n.notes.size(); ++i) mem += (mem.empty() ? "" : " | ") + n.notes[i];
        s += ". MEMORY " + mem;
    }
    if (!n.fightNote.empty() && now() - n.fightAt < 300000) s += ". LAST FIGHT " + n.fightNote;
    if (n.paid > 0 && now() - n.paidAt < 600000)
        s += fmt(". PAID: the player already gave you $%d for \"%s\": do it now when asked", n.paid, n.paidFor.c_str());
    if (n.mode == Mode::Following) s += ", now following the player";
    if (n.mode == Mode::Bodyguard) s += ", now the player's bodyguard";
    if (n.aggro) s += ", shooting everyone around";
    if (n.copHunter) s += ", attacking cops";
    if (n.defend && n.mode != Mode::Bodyguard) s += ", protecting the player";
    if (n.foe.valid() && alive(n.foe)) s += n.foe == p ? ", FIGHTING the player" : ", FIGHTING someone";
    if (n.hurry) s += ", hurrying";
    if (n.chain != Npc::Chain::None && !n.chainAct.empty()) s += ", busy: " + n.chainAct;
    if (inVehicle(n.ped)) s += ", in a vehicle";
    s += fmt(". PLAYER %s %.0fm", vh::invoke<bool>(id::IS_PED_MALE, p) ? "man" : "woman", dist(pc, nc));
    if (inVehicle(p)) {
        const Vehicle v = vehicleOf(p);
        s += fmt(", in car (%d seats)", vh::invoke<int>(id::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS, v));
    }
    const std::string w = heldWeapon(p);
    if (!w.empty()) {
        s += ", holding " + w;
        if (vh::invoke<bool>(id::IS_PLAYER_FREE_AIMING_AT_ENTITY, vh::invoke<int>(id::GET_PLAYER_INDEX), n.ped)) s += " AIMED AT YOU";
    }
    {
        const int hpP = vh::invoke<int>(id::GET_ENTITY_HEALTH, p), maxP = vh::invoke<int>(id::GET_ENTITY_MAX_HEALTH, p, FALSE);
        if (maxP > 0 && hpP * 100 < maxP * 40) s += ", badly hurt";
    }
    const int wanted = vh::invoke<int>(id::GET_PLAYER_WANTED_LEVEL, p);
    if (wanted > 0) s += fmt(", wanted %d", wanted);
    int64_t cash = 0;
    if (wallet::read(&cash) == wallet::Result::Ok) s += fmt(", cash $%lld", (long long)cash);
    if (vh::invoke<bool>(id::IS_WAYPOINT_ACTIVE)) s += ", has a map waypoint";
    // les autres autour (8 au plus, du plus proche au plus loin)
    std::vector<std::pair<float, Ped>> others;
    int bodies = 0;
    float bodyAt = 1e9f;
    for (const Ped& o : nearbyPeds(p)) {
        if (o == n.ped || !vh::invoke<bool>(id::IS_PED_HUMAN, o)) continue;
        const float dd = dist(nc, coords(o));
        if (!alive(o)) {
            if (dd < 30.f) ++bodies, bodyAt = std::min(bodyAt, dd);
            continue;
        }
        others.push_back({dd, o});
    }
    std::sort(others.begin(), others.end(), [](auto& a, auto& b) { return a.first < b.first; });
    g_near.clear();
    std::string nearTxt;
    for (const auto& [dd, o] : others) {
        if (g_near.size() >= 8 || dd > 40.f) break;
        g_near.push_back(o);
        const Npc* k = findNpc(o);  // quelqu'un qu'on connait : son prenom
        const std::string doing = g_near.size() <= 5 ? pedDoing(o) : std::string();
        nearTxt += fmt("%s%zu %s%s%s %.0fm %s%s%s%s", nearTxt.empty() ? "" : "; ", g_near.size(), groupTag(groupOf(o)),
                       vh::invoke<bool>(id::IS_PED_MALE, o) ? "man" : "woman", k ? (" " + k->name + (k->aka.empty() ? "" : " aka " + k->aka)).c_str() : "", dd,
                       direction(n.ped, coords(o)).c_str(), inVehicle(o) ? " in car" : "",
                       vh::invoke<bool>(id::IS_PED_ARMED, o, 6) ? " armed" : "", doing.empty() ? "" : (" " + doing).c_str());
    }
    if (!nearTxt.empty()) s += ". NEAR " + nearTxt;
    if (bodies) s += fmt(". %d dead bod%s nearby (%.0fm)", bodies, bodies > 1 ? "ies" : "y", bodyAt);
    if (const std::string ev = recentEvents(nc); !ev.empty()) s += ". RECENT " + ev;
    // voitures autour (5 au plus) : pour voler, chasser, percuter
    std::vector<std::pair<float, Vehicle>> cars;
    const Vehicle mine = inVehicle(p) ? vehicleOf(p) : Vehicle{};
    const Vehicle last = vh::invoke<Entity>(id::GET_PLAYERS_LAST_VEHICLE);
    for (const Vehicle& v : nearbyVehicles(p))
        if (v != mine && exists(v)) cars.push_back({dist(nc, coords(v)), v});
    std::sort(cars.begin(), cars.end(), [](auto& a, auto& b) { return a.first < b.first; });
    g_cars.clear();
    std::string carTxt;
    for (const auto& [dd, v] : cars) {
        if (g_cars.size() >= 5 || dd > 60.f) break;
        g_cars.push_back(v);
        const Ped drv = seatPed(v, -1);
        carTxt += fmt("%s%zu %.0fm %s%s%s", carTxt.empty() ? "" : "; ", g_cars.size(), dd, direction(n.ped, coords(v)).c_str(),
                      drv.valid() && exists(drv) ? " driver" : " empty", v == last ? " PLAYER'S CAR" : "");
    }
    if (!carTxt.empty()) s += ". CARS " + carTxt;
    return s + ".";
}

// ---------------------------------------------------------------------------------------------------------------
// Thread de travail : IA, synthese vocale, peripheriques
// ---------------------------------------------------------------------------------------------------------------
Player g_player;

// Etiquette d'une source de voix pour le lecteur (0 = au centre).
uint64_t audioKey(const Entity& e) { return e.valid() ? ((e.a * 0x9E3779B97F4A7C15ull) ^ e.b) | 1ull : 0; }
Capture g_cap;

struct Job {
    std::function<void()> run;
};
std::deque<Job> g_jobs;
std::mutex g_jobsM;
std::condition_variable g_jobsCv;
std::atomic<bool> g_quit{false}, g_workerUp{false};
std::atomic<uint64_t> g_lastTick{0};

void post(std::function<void()> f) {
    {
        std::lock_guard<std::mutex> l(g_jobsM);
        g_jobs.push_back({std::move(f)});
    }
    g_jobsCv.notify_one();
}

// Resultats rendus a la fibre du jeu.
std::deque<std::function<void()>> g_back;
std::mutex g_backM;
void toGame(std::function<void()> f) {
    std::lock_guard<std::mutex> l(g_backM);
    g_back.push_back(std::move(f));
}

std::vector<AudioDevice> g_inputs, g_outputs;
std::mutex g_devM;

// Le thread de travail garde le mod charge tant qu'il tourne et le relache en se terminant
// (FreeLibraryAndExitThread) : jamais d'attente dans DllMain. Il s'arrete seul quand la fibre du jeu ne tourne
// plus (rechargement par Inser, jeu en pause longue) et la fibre le relance au besoin.
void workerLoop() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (g_voices.empty()) {
        auto v = listVoices();
        std::lock_guard<std::mutex> l(g_voicesM);
        g_voices = v;
        for (const VoiceInfo& x : g_voices) logf("voix : %s (%04X, %s)", x.name.c_str(), x.lang, x.male ? "homme" : "femme");
    }
    if (!g_player.open(C.output) && !g_player.open(L"")) logf("sortie audio indisponible");
    g_player.setSpatial(C.spatial);
    logf("sortie audio : %u canaux, voix dans l'espace %s", g_player.channels(), C.spatial ? "oui" : "non");
    while (!g_quit) {
        if (now() - g_lastTick > 15000) {
            std::lock_guard<std::mutex> l(g_jobsM);
            if (g_jobs.empty()) break;
        }
        Job j;
        {
            std::unique_lock<std::mutex> l(g_jobsM);
            g_jobsCv.wait_for(l, std::chrono::milliseconds(200), [] { return !g_jobs.empty() || g_quit; });
            if (g_jobs.empty()) continue;
            j = std::move(g_jobs.front());
            g_jobs.pop_front();
        }
        try {
            j.run();
        } catch (...) {
            logf("tache : exception");
        }
    }
    g_player.close();
    CoUninitialize();
}

DWORD WINAPI workerEntry(LPVOID self) {
    workerLoop();
    g_workerUp = false;
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
}

void ensureWorker() {
    g_lastTick = now();
    if (g_workerUp.exchange(true)) return;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&workerEntry), &self);
    if (HANDLE h = CreateThread(nullptr, 0, workerEntry, self, 0, nullptr)) CloseHandle(h);
    else g_workerUp = false, FreeLibrary(self);
}

void refreshDevices() {
    post([] {
        auto in = listDevices(true), out = listDevices(false);
        std::lock_guard<std::mutex> l(g_devM);
        g_inputs = in;
        g_outputs = out;
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Voix Gemini avec accents. Une voix est creee une seule fois par accent x sexe x age (description tres marquee),
// gardee dans l'ini, puis reutilisee par tous les PNJ de ce type. Les replies ne coutent que le texte + l'audio.
// ---------------------------------------------------------------------------------------------------------------
struct Accent {
    const char* id;
    const char* who;     // qui parle
    const char* sound;   // ce qui rend l'accent tres marque
};
const Accent kAccents[] = {
    {"haitian", "a Haitian immigrant from Little Haiti, Miami", "a very thick, heavy Haitian Creole accent: strong Creole melody and rhythm, soft dropped Rs, open vowels, Creole intonation on every phrase"},
    {"african", "a West African immigrant from Abidjan and Dakar", "a very thick West African accent: strongly rolled Rs, staccato syllable-timed rhythm, emphatic rising tones, Abidjan street intonation"},
    {"antillais", "a man or woman from Martinique and Guadeloupe living in Miami", "a very strong French Caribbean Creole accent: sing-song intonation, swallowed Rs, Creole rhythm"},
    {"jamaican", "a Jamaican-born Miami local", "an extremely heavy Jamaican patois accent: Jamaican vowels, patois melody and rhythm, dropped Hs"},
    {"cuban", "a Cuban from Little Havana", "a very thick Cuban Spanish accent: fast Caribbean Spanish rhythm, aspirated or dropped S, Spanish vowels, rolled Rs"},
    {"latino", "a Latino from Miami (Puerto Rican, Colombian, Mexican roots)", "a very thick Latin American Spanish accent: Spanish vowels, strongly rolled Rs, Spanish rhythm and melody"},
    {"brazilian", "a Brazilian living in Florida", "a very thick Brazilian Portuguese accent: nasal vowels, Portuguese melody, soft sh sounds"},
    {"southern", "a rural Southern American from the Florida backcountry", "an extremely thick American Southern drawl: long drawn-out vowels, nasal twang, slow lazy rhythm, hard English Rs"},
    {"american", "an American from Florida who barely masters the language", "an extremely thick American English accent: hard American Rs, anglicized vowels, flat English intonation"},
    {"newyork", "a loud Italian-American New Yorker retired to Florida", "a very thick Brooklyn and Bronx accent: brash, fast, nasal, dropped Rs, New York melody"},
    {"quebec", "a Quebecer on vacation in Florida", "a very strong Quebec joual accent: diphthongized vowels, affricated t and d, Quebec melody"},
    {"british", "a British tourist", "a very thick British English accent: posh clipped vowels, English intonation"},
    {"german", "a German tourist", "a very thick German accent: hard consonants, German R and vowels, clipped rhythm"},
    {"italian", "an Italian tourist", "a very thick Italian accent: musical intonation, rolled Rs, vowels added at word ends, expressive"},
    {"russian", "a Russian living in Miami", "a very thick Russian accent: hard rolled Rs, heavy consonants, flat stern intonation"},
};

const Accent* accentInfo(const std::string& id) {
    for (const Accent& a : kAccents)
        if (id == a.id) return &a;
    return &kAccents[8];
}

// Timbre, pour que deux voix du meme accent ne se ressemblent pas trop.
const char* timbre(const std::string& bucket, bool male) {
    static const char* m[] = {"deep, slightly raspy", "gravelly, low", "nasal, mid-pitched", "warm, husky", "high, energetic", "rough, smoker's voice"};
    static const char* f[] = {"husky, low", "bright, sharp", "warm, smoky", "high, lively", "raspy, tired", "sweet but loud"};
    const uint32_t h = joaat(bucket.c_str());
    return male ? m[h % std::size(m)] : f[h % std::size(f)];
}

std::string voiceDescription(const std::string& bucket, int lang) {
    // bucket = accent_sexe (l'age passe par le style de chaque replique)
    const size_t a = bucket.find('_');
    const std::string acc = bucket.substr(0, a);
    const bool male = bucket.size() > a + 1 && bucket[a + 1] == 'm';
    const Accent* x = accentInfo(acc);
    const char* ageTxt = "in their thirties";
    return fmt("%s %s, %s, speaking %s with %s. Natural everyday street voice, %s, very expressive, the accent must be strong and obvious in every word.",
               male ? "A man" : "A woman", ageTxt, x->who, lang == LANG_TR ? "Turkish" : lang == LANG_FR ? "French" : "English", x->sound, timbre(bucket, male));
}

std::map<std::string, std::string> g_voiceIds;  // "fr:haitian_m_m" -> "voice_..."
std::vector<std::string> g_designing;
std::mutex g_voiceM;
std::atomic<int> g_designDone{0}, g_designFail{0};
std::atomic<uint64_t> g_ttsIn{0}, g_ttsOut{0}, g_designTok{0};

std::string langKey(const std::string& bucket) { return std::string(langCode()) + ":" + bucket; }

void loadVoiceIds() {
    for (const char* lang : {"fr", "en", "tr"}) {
        const std::wstring sec = L"voices_" + widen(lang);
        wchar_t buf[16384];
        const DWORD n = GetPrivateProfileSectionW(sec.c_str(), buf, 16384, iniPath().c_str());
        for (const wchar_t* q = buf; q < buf + n && *q; q += wcslen(q) + 1) {
            const std::wstring line = q;
            const size_t eq = line.find(L'=');
            if (eq == std::wstring::npos) continue;
            std::string k = narrow(line.substr(0, eq));
            const std::string id = narrow(line.substr(eq + 1));
            bool oldMid = false;
            if (std::count(k.begin(), k.end(), '_') == 2) oldMid = k.back() == 'm', k.erase(k.rfind('_'));  // ancien format avec l'age
            const std::string lk = std::string(lang) + ":" + k;
            if (!g_voiceIds.count(lk) || oldMid) g_voiceIds[lk] = id;
        }
    }
    logf("voix Gemini deja creees : %zu", g_voiceIds.size());
}

std::string voiceIdFor(const std::string& bucket) {
    std::lock_guard<std::mutex> l(g_voiceM);
    auto it = g_voiceIds.find(langKey(bucket));
    return it == g_voiceIds.end() ? std::string() : it->second;
}

bool designing(const std::string& bucket) {
    std::lock_guard<std::mutex> l(g_voiceM);
    return std::find(g_designing.begin(), g_designing.end(), langKey(bucket)) != g_designing.end();
}

// Tache dans son propre thread (la creation d'une voix prend du temps : elle ne doit pas bloquer les reponses).
// Le thread garde le mod charge et le relache en se terminant.
struct Task {
    std::function<void()> f;
    HMODULE self;
};
DWORD WINAPI taskEntry(LPVOID p) {
    Task* t = static_cast<Task*>(p);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    try {
        t->f();
    } catch (...) {
        logf("tache de fond : exception");
    }
    CoUninitialize();
    const HMODULE self = t->self;
    delete t;
    FreeLibraryAndExitThread(self, 0);
}
void spawnTask(std::function<void()> f) {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&taskEntry), &self);
    Task* t = new Task{std::move(f), self};
    if (HANDLE h = CreateThread(nullptr, 0, taskEntry, t, 0, nullptr)) CloseHandle(h);
    else FreeLibrary(self), delete t;
}

#include "local_service.inc"

// Cree les voix demandees une par une (un seul thread de creation a la fois).
std::deque<std::string> g_designQueue;
std::atomic<bool> g_designerUp{false};

void designerLoop() {
    while (true) {
        std::string lk;
        {
            std::lock_guard<std::mutex> l(g_voiceM);
            if (g_designQueue.empty()) {
                g_designerUp = false;
                return;
            }
            lk = g_designQueue.front();
            g_designQueue.pop_front();
        }
        const std::string lang = lk.substr(0, 2), bucket = lk.substr(3);
        const bool male = bucket.find("_m_") != std::string::npos;
        std::string err;
        const std::string desc = voiceDescription(bucket, lang == "fr" ? LANG_FR : lang == "tr" ? LANG_TR : LANG_EN), key = apiKey();
        const uint64_t t0 = now();
        const std::string id = key.empty() ? std::string() : geminiDesignVoice(key, "lv-" + lang + "-" + bucket, lang == "fr" ? "fr-FR" : lang == "tr" ? "tr-" : "en-US", male, desc, err);
        {
            std::lock_guard<std::mutex> l(g_voiceM);
            g_designing.erase(std::remove(g_designing.begin(), g_designing.end(), lk), g_designing.end());
            if (!id.empty()) g_voiceIds[lk] = id;
        }
        if (!id.empty()) {
            WritePrivateProfileStringW((L"voices_" + widen(lang)).c_str(), widen(bucket).c_str(), widen(id).c_str(), iniPath().c_str());
            ++g_designDone;
            g_designTok += 1250;  // ~1 000 tokens audio pour l'echantillon + texte (mesure du 2026-12-13)
            logf("voix creee %s -> %s en %llu ms", lk.c_str(), id.c_str(), (unsigned long long)(now() - t0));
        } else {
            ++g_designFail;
            logf("voix %s : echec de creation (%s)", lk.c_str(), err.c_str());
            static std::vector<std::string> retried;
            if (std::find(retried.begin(), retried.end(), lk) == retried.end()) {  // erreur passagere (503, delai) : une 2e chance
                retried.push_back(lk);
                std::lock_guard<std::mutex> l(g_voiceM);
                g_designing.push_back(lk);
                g_designQueue.push_back(lk);
            }
            if (err.find("429") != std::string::npos) Sleep(20000);  // quota : on souffle avant la suivante
        }
    }
}

void requestVoice(const std::string& bucket, bool urgent = true) {
    if (!C.geminiVoices || apiKey().empty() || bucket.empty()) return;
    const std::string lk = langKey(bucket);
    {
        std::lock_guard<std::mutex> l(g_voiceM);
        if (g_voiceIds.count(lk)) return;
        const bool queued = std::find(g_designing.begin(), g_designing.end(), lk) != g_designing.end();
        if (queued) {  // deja en file : un PNJ en a besoin maintenant, on la remonte en tete
            auto it = std::find(g_designQueue.begin(), g_designQueue.end(), lk);
            if (urgent && it != g_designQueue.end() && it != g_designQueue.begin()) g_designQueue.erase(it), g_designQueue.push_front(lk);
            return;
        }
        g_designing.push_back(lk);
        if (urgent) g_designQueue.push_front(lk);
        else g_designQueue.push_back(lk);
    }
    if (!g_designerUp.exchange(true)) spawnTask(designerLoop);
}

// Les voix les plus frequentes en Floride, creees d'avance (une fois pour toutes).
void prepareCommonVoices() {
    for (const char* acc : {"latino", "cuban", "haitian", "american", "southern", "african", "jamaican", "antillais", "newyork", "quebec",
                            "brazilian", "british", "german", "italian", "russian"})
        for (const char* g : {"m", "f"}) requestVoice(std::string(acc) + "_" + g, false);
}

// Voix deja prete la plus proche : meme sexe, meme famille d'accent si possible (jamais d'attente).
std::string closestReadyVoice(const std::string& bucket) {
    static const char* fam[][5] = {{"haitian", "african", "antillais", "jamaican", nullptr}, {"cuban", "latino", "brazilian", nullptr, nullptr},
                                   {"american", "southern", "newyork", nullptr, nullptr}, {"british", "german", "italian", "russian", "quebec"}};
    const size_t us = bucket.find('_');
    const std::string acc = bucket.substr(0, us), sex = bucket.substr(us);
    const std::string pre = std::string(langCode()) + ":";
    std::lock_guard<std::mutex> l(g_voiceM);
    auto get = [&](const std::string& a) -> std::string {
        auto it = g_voiceIds.find(pre + a + sex);
        return it == g_voiceIds.end() ? std::string() : it->second;
    };
    for (const auto& f : fam) {
        bool in = false;
        for (const char* a : f) in = in || (a && acc == a);
        if (!in) continue;
        for (const char* a : f)
            if (a) {
                const std::string id = get(a);
                if (!id.empty()) return id;
            }
    }
    for (const auto& kv : g_voiceIds)
        if (kv.first.compare(0, 3, pre) == 0 && kv.first.size() > sex.size() && kv.first.compare(kv.first.size() - sex.size(), sex.size(), sex) == 0)
            return kv.second;
    return {};
}

const char* ageStyle(char age) { return age == 'y' ? "young voice, early twenties" : age == 'o' ? "older voice, in their sixties" : ""; }

std::string moodStyle(const std::string& m) {
    if (m == "scared") return "terrified, shaky, panicked";
    if (m == "angry") return "angry, aggressive, loud";
    if (m == "happy") return "cheerful, upbeat";
    if (m == "amused") return "amused, chuckling";
    if (m == "suspicious") return "suspicious, wary, guarded";
    if (m == "sad") return "sad, low energy";
    if (m == "flirty") return "flirty, playful";
    if (m == "drunk") return "drunk, slurring";
    return "casual, relaxed";
}

// Balises <laugh> etc. : gardees pour la voix, retirees des sous-titres.
std::string stripTags(const std::string& t) {
    std::string o;
    bool in = false;
    for (char c : t) {
        if (c == '<') in = true;
        else if (c == '>') in = false;
        else if (!in) o += c;
    }
    while (o.find("  ") != std::string::npos) o.erase(o.find("  "), 1);
    const size_t a = o.find_first_not_of(' ');
    return a == std::string::npos ? std::string() : o.substr(a);
}

void speakWindows(int voice, int pitch, int rate, const std::string& text, uint64_t tag = 0) {
    VoiceInfo v;
    {
        std::lock_guard<std::mutex> l(g_voicesM);
        if (voice < 0 || voice >= int(g_voices.size())) return;
        v = g_voices[size_t(voice)];
    }
    auto pcm = synthesize(v, stripTags(text), pitch, rate);
    if (!pcm.empty()) g_player.play(std::move(pcm), kTtsRate, float(C.volume) / 100.f, tag);
}

// voiceId : voix Gemini deja choisie (vide = voix Windows). style : humeur + age.
// bucket : accent_sexe du PNJ (voix locale en mode Local).
// who : le PNJ qui parle (sa voix vient de lui) ; vide = au centre.
void speak(int voice, int pitch, int rate, const std::string& text, const std::string& voiceId = {}, const std::string& style = {},
           const std::string& bucket = {}, const Ped& who = {}, const std::string& mood = {}) {
    const uint64_t tag = audioKey(who);
    const std::string key = apiKey();
    const bool gem = voiceMode() == 1 && !key.empty() && !voiceId.empty();
    const bool local = svcReady() && !bucket.empty();
    post([=] {
        if (local && speakLocal(bucket, text, tag, mood)) return;
        if (gem) {
            const std::string& id = voiceId;
            {
                TtsResult t = geminiSpeak(key, id, text, style);
                if (!t.ok && (t.error.find("429") != std::string::npos || t.error.find("503") != std::string::npos)) {
                    logf("voix Gemini (%s) : %s, essai du modele TTS standard", kTtsModel, t.error.c_str());
                    t = geminiSpeak(key, id, text, style, kTtsModelBig);
                }
                if (t.ok) {
                    g_ttsIn += uint64_t(t.inTokens), g_ttsOut += uint64_t(t.outTokens);
                    g_player.play(std::move(t.pcm), t.rate, float(C.volume) / 100.f, tag);
                    return;
                }
                logf("voix Gemini : %s, voix Windows a la place", t.error.c_str());
            }
        }
        speakWindows(voice, pitch, rate, text, tag);
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Affichage
// ---------------------------------------------------------------------------------------------------------------
// theme noir et blanc (comme les images du depot)
const uint32_t kAccent = 0xFFFFFFFF, kText = 0xF2F2F2FF, kGrey = 0x9A9A9AFF, kWarn = 0xC8C8C8FF, kBad = 0xFFFFFFFF;

struct Subtitle {
    std::string who, text;
    uint32_t color = kAccent;
    uint64_t until = 0;
};
Subtitle g_sub;
std::string g_status;  // ligne d'etat (ecoute, reflexion, erreurs)
uint64_t g_statusUntil = 0;

// Notifications : cartes empilees en haut a droite (3 au plus), la meme ligne repetee prolonge sa carte.
struct Toast {
    std::string text;
    uint64_t at = 0, until = 0;
    float y = -1.f;  // position affichee (glisse vers sa place)
};
std::deque<Toast> g_toasts;

void status(const std::string& s, uint64_t ms = 4000) {
    g_status = s;
    g_statusUntil = now() + ms;
    logf("etat : %s", s.c_str());
    if (s.empty()) return;
    const uint64_t t = now();
    for (Toast& o : g_toasts)
        if (o.text == s && t < o.until) return void(o.until = std::max(o.until, t + ms));
    g_toasts.push_back({s, t, t + std::max<uint64_t>(ms, 1800)});
    while (g_toasts.size() > 3) g_toasts.pop_front();
}

std::vector<std::string> wrapText(const std::string& t, size_t width) {
    std::vector<std::string> lines;
    std::string cur, word;
    auto flush = [&] {
        if (word.empty()) return;
        if (!cur.empty() && cur.size() + 1 + word.size() > width) lines.push_back(cur), cur.clear();
        cur += (cur.empty() ? "" : " ") + word;
        word.clear();
    };
    for (char c : t) {
        if (c == ' ' || c == '\n') flush();
        else word += c;
    }
    flush();
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

uint32_t moodColor(const std::string& m) {
    if (m == "scared") return 0x9FB7FFFF;
    if (m == "angry") return 0xFF6B5BFF;
    if (m == "happy" || m == "amused") return 0xFFD166FF;
    if (m == "suspicious") return 0xC9A0FFFF;
    if (m == "flirty") return 0xFF8FC7FF;
    return kAccent;
}


// ---------------------------------------------------------------------------------------------------------------
// Conversation : touche maintenue -> enregistrement -> IA -> reponse
// ---------------------------------------------------------------------------------------------------------------
Ped g_talkTo;
uint64_t g_talkSince = 0;
bool g_recording = false, g_waiting = false;
int g_model = -1;  // modele qui a repondu en dernier (essaye en premier)
uint64_t g_tokIn = 0, g_tokOut = 0;
double g_cost = 0;

// PNJ vise : le plus proche devant le joueur (dans l'axe camera -> joueur), a portee de voix.
Ped pickTarget() {
    const Ped p = me();
    const Vector3 pc = coords(p);
    const Vector3 cam = vh::invoke<Vector3>(id::GET_FINAL_RENDERED_CAM_COORD);
    float fx = pc.x - cam.x, fy = pc.y - cam.y;
    float len = std::sqrt(fx * fx + fy * fy);
    if (len < 0.5f) {  // premiere personne : on prend le regard du personnage
        const Vector3 f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, p);
        fx = f.x, fy = f.y, len = std::sqrt(fx * fx + fy * fy);
    }
    if (len > 0.f) fx /= len, fy /= len;
    Ped best;
    float bestScore = 1e9f;
    for (const Ped& o : nearbyPeds(p)) {
        if (!alive(o) || !vh::invoke<bool>(id::IS_PED_HUMAN, o) || vh::invoke<bool>(id::IS_PED_A_PLAYER, o)) continue;
        const Vector3 oc = coords(o);
        const float dx = oc.x - pc.x, dy = oc.y - pc.y, d = std::sqrt(dx * dx + dy * dy);
        if (d > 9.f || d < 0.1f) continue;
        const float cosA = (dx * fx + dy * fy) / d;
        if (cosA < 0.35f && d > 2.2f) continue;  // derriere ou trop sur le cote (sauf colle au joueur)
        float score = d * (2.f - cosA);
        if (o == g_talkTo) score *= 0.6f;  // on continue avec la meme personne
        if (score < bestScore) bestScore = score, best = o;
    }
    return best;
}

void faceAndListen(Npc& n) {
    hold(n);
    // il marche avec nous, se bat, conduit ou fait ce qu'on lui a demande : ne pas l'arreter
    if (n.mode == Mode::Following || n.mode == Mode::Bodyguard || n.chain != Npc::Chain::None || n.foe.valid() || n.posted > now()) return;
    if (n.hist.empty() && !inVehicle(n.ped)) vh::invoke<void>(id::CLEAR_PED_TASKS, n.ped, FALSE, FALSE);
    if (!inVehicle(n.ped)) vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, n.ped, me(), 15000, 0.f, 0.f, 0.f);
    n.mode = Mode::Listening;
    n.poseOk = true, n.pose = 0, n.poseAt = now() + 1500;  // le temps de se tourner vers nous
}

// Langage du corps pendant la discussion : au lieu de rester fige, le PNJ prend une attitude vivante (scenarios du jeu :
// GTA VI n'a pas de commande pour jouer une animation seule), choisie selon son humeur, et se retourne si on tourne
// autour de lui. Seulement s'il discute sans rien faire d'autre (pas en suivant, en combat, en voiture, mains en l'air...).
// Attitudes possibles selon l'humeur (hash des scenarios, etiquettes de Kerosene : ce que le jeu joue vraiment).
// A chaque replique il en change, pour bouger en parlant (le jeu n'a pas de gestes "parler" jouables seuls).
std::vector<uint32_t> posePool(const Npc& n) {
    // seulement des postures "debout a discuter" : pas de squats, de musculation, de rayon de magasin ni d'objet a utiliser
    // (noms verifies dans data/scenarios.tsv et data/anims.tsv)
    const bool gang = n.group.find("GANG") != std::string::npos || n.group == "DEALER" || n.group == "HATES_PLAYER";
    const std::vector<uint32_t> generic = {0x1704788Au, 0x80577B32u, 0x219B88D6u,  // stand_generic #1 #2 #3
                                           0x27800188u, 0xC6315488u};              // stand_wait #1 #2
    const std::vector<uint32_t> crossed = {0x03F4C5C7u, 0x240964F6u, 0xD80F2705u};  // stand_armscrossed #1 #2 #3
    const std::vector<uint32_t> gangVibe = {0xE6B77638u, 0x5C7082E0u, 0x209CE39Du};  // stand_generic_gangvibe, armscrossed_gangvibe
    if (n.mood == "angry" || n.mood == "suspicious") return gang ? gangVibe : crossed;
    if (n.mood == "scared") return {0x151CCB19u};                    // stand_stressed
    if (n.mood == "drunk") return {0x3F43F172u, 0x2C43D2FFu};        // stand_drink_drunk, stand_smoke_drunk
    if (n.mood == "flirty") return n.male ? (gang ? gangVibe : generic) : std::vector<uint32_t>{0x08F52994u};  // stand_flirty
    if (n.mood == "sad") return {0x27800188u, 0xC6315488u, 0x240964F6u};  // attendre, bras croises
    return gang ? gangVibe : generic;
}

// En parlant : gestes de conversation du jeu (mains, epaules, tete) choisis selon l'humeur, l'un apres l'autre.
#include "talkclips.inc"
void playClip(const Ped& p, uint32_t dict, uint32_t clip, int ms);
int g_gestFails = 0;  // dictionnaires de gestes jamais charges : au bout de 3, retour aux attitudes
uint8_t moodBit(const std::string& m) {
    if (m == "happy" || m == "amused" || m == "flirty") return 2;
    if (m == "angry") return 4;
    if (m == "suspicious") return 8;
    if (m == "scared") return 16;
    if (m == "sad") return 32;
    return 1;
}
void talkGesture(Npc& n, uint64_t t, bool talking) {
    // Memoire partagee pour varier les gestes meme entre deux interlocuteurs.
    static std::deque<int> recent;
    if (n.gestWant) {  // le dictionnaire se charge
        const TalkClip& c = kTalkClips[n.gestWant - 1];
        if (!vh::invoke<bool>(id::HAS_ANIM_DICT_LOADED, c.dict)) {
            if (t - n.gestReq < 2500) return vh::invoke<void>(id::REQUEST_ANIM_DICT, c.dict);
            n.gestWant = 0, n.gestUntil = t + 3000;
            if (++g_gestFails == 3) logf("gestes : dictionnaires introuvables, retour aux attitudes");
            return;
        }
        if (talking) {
            playClip(n.ped, c.dict, c.clip, c.ms);
            n.lastGest = n.gestWant - 1;
            recent.push_back(n.lastGest);
            if (recent.size() > 8) recent.pop_front();
            n.gestUntil = t + c.ms + uint64_t(irand(150, 700));
            logf("geste conversation : %08X (%s)", c.clip, n.mood.c_str());
        }
        n.gestWant = 0;
        return;
    }
    if (!talking || t < n.gestUntil) return;
    const uint8_t bit = moodBit(n.mood);
    const char sex = n.male ? 'm' : 'f';
    std::vector<int> ok, neutral, fallback;
    for (int i = 0; i < int(std::size(kTalkClips)); ++i) {
        const auto& c = kTalkClips[i];
        if (c.sex != sex || i == n.lastGest) continue;
        if (c.mood & bit) fallback.push_back(i);
        if (std::find(recent.begin(), recent.end(), i) != recent.end()) continue;
        if (c.mood & bit) ok.push_back(i);
        else if (c.mood & 1) neutral.push_back(i);
    }
    if (!neutral.empty() && (ok.empty() || (bit == 2 && irand(0, 3) == 0))) ok.swap(neutral);
    if (ok.empty()) ok.swap(fallback);
    if (ok.empty()) return;
    const int i = ok[size_t(irand(0, int(ok.size()) - 1))];
    vh::invoke<void>(id::REQUEST_ANIM_DICT, kTalkClips[i].dict);
    n.gestWant = i + 1, n.gestReq = t;
}

void talkPose(Npc& n, uint64_t t, bool talking) {
    const bool chatting = (n.mode == Mode::Listening || n.mode == Mode::Thinking) && n.poseOk && n.chain == Npc::Chain::None &&
                          !n.foe.valid() && n.posted <= t && !n.aggro && !n.defend;
    if (!chatting || !alive(n.ped) || inVehicle(n.ped)) {
        n.pose = 0;
        return;
    }
    if (t < n.poseAt) return;
    const Vector3 a = coords(n.ped), b = coords(me());
    if (dist(a, b) > 12.f) return;
    if (t >= n.nextFace) {  // on lui tourne autour : il se retourne, puis reprend son attitude
        n.nextFace = t + 600;
        const Vector3 f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, n.ped);
        const float dx = b.x - a.x, dy = b.y - a.y, l = std::sqrt(dx * dx + dy * dy), fl = std::sqrt(f.x * f.x + f.y * f.y);
        if (l > 0.5f && fl > 0.f && (dx * f.x + dy * f.y) / (l * fl) < 0.35f) {  // plus de ~70 degres
            vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, n.ped, me(), 15000, 0.f, 0.f, 0.f);
            n.pose = 0, n.poseAt = t + 1500;
            return;
        }
    }
    // gestes de conversation (le jeu les a pour tous) ; ivre : sa posture d'ivrogne
    if (g_gestFails < 3 && n.mood != "drunk") {
        if (n.pose) vh::invoke<void>(id::CLEAR_PED_TASKS, n.ped, FALSE, FALSE), n.pose = 0;
        return talkGesture(n, t, talking);
    }
    if (n.pose && n.poseCheck && t >= n.poseCheck) {  // le jeu l'a-t-il vraiment lancee ?
        n.poseCheck = 0;
        if (!vh::invoke<bool>(id::IS_PED_USING_ANY_SCENARIO, n.ped)) {
            logf("attitude %08X refusee par le jeu pour %s, une autre", n.pose, n.name.c_str());
            n.badPose.push_back(n.pose), n.pose = 0;
        }
    }
    std::vector<uint32_t> pool = posePool(n), ok;
    for (uint32_t h : pool)
        if (scenFits(h, n.male) && std::find(n.badPose.begin(), n.badPose.end(), h) == n.badPose.end()) ok.push_back(h);
    if (ok.empty()) return;
    const bool inPool = std::find(ok.begin(), ok.end(), n.pose) != ok.end();
    // nouvelle replique (ou longue tirade) : il change d'attitude ; humeur changee : attitude de la nouvelle humeur
    n.poseTalk = talking;
    if (n.pose && inPool) return;  // meme humeur : il garde sa posture (changer a chaque replique faisait des gestes sans rapport)
    uint32_t h = ok[size_t(irand(0, int(ok.size()) - 1))];
    if (h == n.pose && ok.size() > 1) h = ok[(size_t(std::find(ok.begin(), ok.end(), h) - ok.begin()) + 1) % ok.size()];
    vh::invoke<void>(id::TASK_START_SCENARIO_IN_PLACE_HASH, n.ped, h, -1, TRUE, 0u, -1.0f, FALSE);
    n.pose = h, n.poseSince = t, n.poseCheck = t + 3000;
    logf("attitude de %s (%s) : %08X", n.name.c_str(), n.mood.c_str(), h);
}

// Animation demandee : si le jeu ne l'a pas lancee au bout de 3 s, il essaie la suivante (autre variante, puis la plus
// proche : une autre danse, des etirements...).
void scenarioTick(Npc& n, uint64_t t) {
    if (!n.scenCheck || t < n.scenCheck) return;
    n.scenCheck = 0;
    if (!(n.mode == Mode::Scenario || n.emoteUntil > t) || !alive(n.ped)) return;
    if (vh::invoke<bool>(id::IS_PED_USING_ANY_SCENARIO, n.ped)) return logf("animation %s de %s : en cours", n.scenAct.c_str(), n.name.c_str());
    if (n.scenTry.empty()) return logf("animation %s de %s : le jeu refuse toutes les variantes", n.scenAct.c_str(), n.name.c_str());
    const uint32_t h = n.scenTry.front();
    n.scenTry.erase(n.scenTry.begin());
    if (inVehicle(n.ped)) vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, n.ped, 0, 0);
    else vh::invoke<void>(id::CLEAR_PED_TASKS, n.ped, TRUE, FALSE);
    vh::invoke<void>(id::TASK_START_SCENARIO_IN_PLACE_HASH, n.ped, h, -1, TRUE, 0u, -1.0f, FALSE);
    n.scenCheck = t + 3000;
    logf("animation %s de %s : refusee par le jeu, essai de %08X", n.scenAct.c_str(), n.name.c_str(), h);
}

// Corps des PNJ : attitude pendant la discussion, animations demandees verifiees.
void updateBodies() {
    const uint64_t t = now();
    for (Npc& n : g_npcs) {
        if (!exists(n.ped)) continue;
        talkPose(n, t, g_player.speaking(audioKey(n.ped)));
        scenarioTick(n, t);
    }
}

bool speechPending();
void interruptSpeech();

void startTalk() {
    if (!C.enabled || g_recording) return;
    if (voiceMode() == 2 && (g_waiting || speechPending())) interruptSpeech();  // couper le PNJ pour lui repondre
    if (g_waiting) {
        status(T3("Wait for the answer...", "Attends sa r\xC3\xA9ponse...", "Cevab\xC4\xB1n\xC4\xB1 bekle..."));
        return;
    }
    if (C.keyGemini.empty() && (C.keyGroq.empty() || voiceMode() != 2)) {
        status(fmt(C.keyGroq.empty() ? T3("Add your API key in the menu (%s)", "Ajoute ta cl\xC3\xA9 API dans le menu (%s)", "Men\xC3\xBC" "den API anahtar\xC4\xB1n\xC4\xB1 ekle (%s)")
                                     : T3("Groq needs the Local (PC) voices: pick them in the menu (%s)",
                                          "Groq marche avec les voix Local (PC) : choisis-les dans le menu (%s)",
                                          "T\xC3\xBCrk\xC3\xA7" "ede Groq \xC3\xA7" "al\xC4\xB1\xC5\x9Fm\xC4\xB1yor: men\xC3\xBC" "den Gemini anahtar\xC4\xB1 ekle (%s)"),
                   menuKeys().c_str()),
               6000);
        return;
    }
    static bool noticed = false;  // une fois par partie
    if (trLocalFallback() && !noticed) noticed = true, status(kTrLocalNotice, 6000);
    const Ped t = pickTarget();
    if (!t.valid()) {
        status(T3("Nobody in front of you to talk to", "Personne \xC3\xA0 qui parler devant toi", "\xC3\x96n\xC3\xBCnde konu\xC5\x9F" "acak kimse yok"));
        return;
    }
    Npc& n = meet(t);
    faceAndListen(n);
    g_talkTo = t;
    g_talkSince = now();
    g_cap.start(C.input);
    g_recording = true;
}

void applyAction(Npc& n, const Reply& r);

// Ce qu'il faut pour un tour de parole (copie : la tache de fond ne touche pas aux donnees de la fibre).
struct TurnIn {
    Ped who;
    bool greet = false, male = true;
    std::vector<uint8_t> wav;
    std::string ctx, sys, key, groqKey, bucket;
    std::string typed;  // ecrit au clavier, ou reaction spontanee ("[...]") : remplace la voix
    std::string hint;   // prenoms autour, pour que Whisper les ecrive juste
    std::vector<Turn> hist;
    std::vector<std::string> acts;
    int first = 0;
    const char* audioNote = nullptr;  // indice de langue envoye a Gemini avec la voix (turc)
};
constexpr const char* kTrAudioNote = "The player speaks Turkish (tr-TR): understand and transcribe the audio as Turkish.";

void onReply(Ped who, const Reply& r, bool greet, int used, uint64_t ms, bool spoken, const std::string& groqModel = {});

// Anti-repetition (idee de ViceNET) : une reponse presque identique a une de ses repliques recentes est redemandee une fois.
std::vector<std::string> wordsOf(const std::string& t) {
    std::vector<std::string> w;
    std::string cur;
    for (char c : t) {
        const unsigned char u = uint8_t(c);
        if (std::isalnum(u) || u >= 0x80 || c == '\'') cur += char(std::tolower(u));
        else if (!cur.empty()) w.push_back(cur), cur.clear();
    }
    if (!cur.empty()) w.push_back(cur);
    return w;
}
float likeness(const std::string& a, const std::string& b) {
    const std::vector<std::string> x = wordsOf(a), y = wordsOf(b);
    if (x.size() < 3 || y.size() < 3) return a == b ? 1.f : 0.f;
    int same = 0;
    for (const std::string& w : x) same += std::find(y.begin(), y.end(), w) != y.end();
    return float(same) / float(std::max(x.size(), y.size()));
}
bool repeatsItself(const std::string& say, const std::vector<Turn>& hist) {
    for (const Turn& t : hist) {
        Json j;
        if (parseJson(t.reply, j) && likeness(say, j["say"].str()) > 0.7f) return true;
    }
    return false;
}

// Gemini ecoute la voix du joueur et repond ; la voix du PNJ est faite ensuite (Gemini TTS ou Windows).
void cloudTurn(const TurnIn& in) {
    g_waiting = true;
    post([in] {
        // modele choisi d'abord, puis les autres si celui-ci refuse (quota, surcharge)
        Reply r;
        int used = in.first;
        const int count = int(std::size(kGeminiModels));
        const uint64_t t0 = now();
        for (int k = 0; k < count; ++k) {
            used = (in.first + k) % count;
            const std::string said = in.greet ? std::string("[walks up and greets you without words]") : in.typed;
            const std::vector<uint8_t>* voice = in.wav.empty() ? nullptr : &in.wav;
            r = askGemini(in.key, kGeminiModels[used], in.sys, in.hist, in.ctx, voice, said, in.acts, in.audioNote);
            if (r.ok && repeatsItself(r.say, in.hist)) {
                logf("IA : \"%s\" repete une replique recente, redemande", r.say.c_str());
                Reply again = askGemini(in.key, kGeminiModels[used], in.sys, in.hist,
                                        in.ctx + " NOTE: your last answer repeated what you already said: say something new.", voice, said, in.acts, in.audioNote);
                if (again.ok) again.heard = r.heard, r = again;
            }
            if (r.ok) break;
            logf("IA %s : %s", kGeminiModels[used].id, r.error.c_str());
            const bool retry = r.error.find("429") != std::string::npos || r.error.find("503") != std::string::npos ||
                               r.error.find("500") != std::string::npos || r.error == "reponse vide" || r.error.find("illisible") != std::string::npos || r.error.find("connexion") != std::string::npos;
            if (!retry) break;
        }
        const uint64_t ms = now() - t0;
        toGame([in, r, used, ms] {
            g_waiting = false;
            if (!r.ok) {
                status("IA : " + r.error, 8000);
                if (Npc* m = findNpc(in.who); m && m->mode == Mode::Thinking) m->mode = Mode::Listening;
                return;
            }
            onReply(in.who, r, in.greet, used, ms, false);
        });
    });
}

// Reponse recue : memoire, humeur, sous-titre et voix (sauf si deja dite par le service local), puis l'action.
// La danse demandee : l'IA prend souvent "dance" au hasard quand le joueur nomme un style. Les mots du joueur decident.
void matchDance(Reply& r) {
    std::string h;
    for (char c : r.heard) h += char(std::tolower(static_cast<unsigned char>(c)));
    auto has = [&](std::initializer_list<const char*> ws) {
        for (const char* w : ws)
            if (h.find(w) != std::string::npos) return true;
        return false;
    };
    const char* want = has({"twerk"})                                                             ? "twerk"
                       : has({"salsa", "latin", "bachata", "merengue", "reggaeton", "zouk", "kizomba"}) ? "dance_latin"
                       : has({"hip hop", "hip-hop", "hiphop", "rap", "break", "smurf", "krump"})       ? "dance_hiphop"
                       : has({"techno", "rave", "electro", "house", "teuf"})                          ? "dance_techno"
                       : has({"rock", "metal", "headbang", "pogo"})                                   ? "dance_rock"
                       : has({"sexy", "sensuel", "lap dance", "lapdance", "strip", "seduc"})          ? "dance_sexy"
                       : has({"bourr", "drunk", "ivre", "torche"})                                    ? "dance_drunk"
                       : has({"ridicule", "bizarre", "cringe", "chelou", "robot", "funny", "weird", "awkward", "nulle"}) ? "dance_cringe"
                       : has({"slow", "doucement", "calme", "tranquille"})                            ? "dance_slow"
                                                                                                      : nullptr;
    if (!want) return;
    for (Act& a : r.acts)
        if ((a.name.rfind("dance", 0) == 0 || a.name == "twerk") && a.name != want) {
            logf("danse : \"%s\" demande -> %s au lieu de %s", r.heard.c_str(), want, a.name.c_str());
            a.name = want;
        }
}

void onReply(Ped who, const Reply& r0, bool greet, int used, uint64_t ms, bool spoken, const std::string& groqModel) {
    Reply r = r0;
    matchDance(r);
    Npc* m = findNpc(who);
    const bool groq = !groqModel.empty();
    g_tokIn += uint64_t(r.inTokens), g_tokOut += uint64_t(r.outTokens);
    if (!groq) {  // Groq : gratuit
        g_model = used;
        const bool lite = std::string(kGeminiModels[used].id).find("lite") != std::string::npos;
        g_cost += (double(r.inTokens) * (lite ? 0.30 : 0.75) + double(r.outTokens) * (lite ? 2.50 : 3.75)) / 1e6;
    }
    logf("reponse en %llu ms (%s, %d+%d tokens%s) : entendu \"%s\" -> \"%s\" [%s tgt %d n %d %s]", (unsigned long long)ms,
         groq ? ("groq " + groqModel).c_str() : kGeminiModels[used].id, r.inTokens, r.outTokens, spoken ? ", voix locale" : "", r.heard.c_str(), r.say.c_str(), r.act.c_str(),
         r.tgt, r.n, r.mood.c_str());
    if (!m || !exists(m->ped)) return;
    m->hist.push_back({greet ? "(greets you without words)" : r.heard, r.raw});
    if (m->hist.size() > 4) m->hist.erase(m->hist.begin());
    if (m->bio.empty() && !r.bio.empty()) m->bio = r.bio.substr(0, 200), logf("fiche de %s : %s", m->name.c_str(), m->bio.c_str());
    if (!r.note.empty() && r.note != "none" && r.note != "-") {
        m->notes.push_back(r.note.substr(0, 120));
        if (m->notes.size() > 12) m->notes.erase(m->notes.begin());
        logf("souvenir de %s : %s", m->name.c_str(), r.note.c_str());
    }
    saveMemory(*m);
    m->trust = std::clamp(m->trust + std::clamp(r.trust, -2, 2), -5, 5);
    m->fear = std::clamp(m->fear + std::clamp(r.fear, -2, 2), -5, 5);
    m->mood = r.mood;
    m->lastTalk = now();
    if (spoken) {
        if (now() < g_sub.until) g_sub.color = moodColor(r.mood);
    } else {
        g_sub = {m->name, stripTags(r.say), moodColor(r.mood), now() + 2500 + 70 * r.say.size()};
        if (voiceMode() == 1 && m->voiceId.empty()) {
            m->voiceId = voiceIdFor(m->bucket);
            if (m->voiceId.empty()) {
                m->voiceId = closestReadyVoice(m->bucket);
                logf("voix %s pas encore creee : %s prend la voix la plus proche (%s)", m->bucket.c_str(), m->name.c_str(),
                     m->voiceId.empty() ? "aucune, voix Windows" : m->voiceId.c_str());
            }
        }
        if (!r.say.empty()) {
            const std::string mood = m->drunk >= 45.f ? std::string("drunk") : r.mood;  // ivre : sa voix aussi
            std::string style = moodStyle(mood);
            if (*ageStyle(m->age)) style += std::string(", ") + ageStyle(m->age);
            speak(m->voice, m->pitch, m->rate, r.say, voiceMode() == 1 ? m->voiceId : std::string(), style, m->bucket, m->ped, mood);
        }
    }
    // une vraie action (mains en l'air, s'asseoir, suivre...) garde sa propre animation ; parler seulement : attitude
    bool talkOnly = true;
    for (const Act& a : r.acts) talkOnly = talkOnly && (a.name == "talk_to" || a.name == "none" || a.name == "smirk" || a.name.empty());
    m->poseOk = talkOnly;
    if (talkOnly && m->emoteUntil <= now()) m->poseAt = 0;
    if (!talkOnly) m->pose = 0;
    applyAction(*m, r);
}

#include "local.inc"

// Prenoms des gens autour (et de la personne a qui on parle) : indice pour Whisper.
std::string namesHint(const Npc& n) {
    std::string h = n.name;
    const Vector3 c = coords(n.ped);
    for (const Npc& o : g_npcs)
        if (&o != &n && exists(o.ped) && dist(c, coords(o.ped)) < 25.f && h.find(o.name) == std::string::npos) h += ", " + o.name;
    return h + ".";
}

// Un tour de parole : la voix enregistree (pcm), un texte ecrit au clavier, ou une reaction spontanee ("[...]").
void sendTurn(Npc& n, const std::vector<int16_t>* pcm, const std::string& typed, bool greet) {
    TurnIn in;
    in.who = n.ped;
    in.greet = greet;
    if (pcm && !greet) in.wav = wavBytes(*pcm, 16000);
    in.typed = typed;
    in.hint = namesHint(n);
    in.ctx = context(n);
    in.sys = systemPrompt(C.lang, C.docility);
    in.audioNote = C.lang == LANG_TR ? kTrAudioNote : nullptr;  // indice de langue pour la transcription de la voix
    in.hist = n.hist;
    in.acts = allActs();
    in.key = apiKey();
    in.groqKey = groqKey();
    in.first = g_model >= 0 ? g_model : C.model;
    in.bucket = n.bucket;
    in.male = n.male;
    if (n.mode == Mode::Idle || n.mode == Mode::Listening) n.mode = Mode::Thinking;  // garde suivre / garde du corps / action
    n.lastTalk = now();
    const bool local = svcReady();
    if (C.aiOrder && !local && !in.key.empty())
        status(T3("Groq needs the local service. Using Gemini for this turn.", "Groq indisponible sans service local actif. Relais par Gemini.",
                  "T\xC3\xBCrk\xC3\xA7" "ede Groq kullan\xC4\xB1lam\xC4\xB1yor, bu turu Gemini cevapl\xC4\xB1yor"), 4500);
    logf("question : %s, %s, contexte %zu car., %s", n.name.c_str(),
         !typed.empty() ? ("ecrit \"" + typed + "\"").c_str() : pcm ? fmt("%.1f s de voix", double(pcm->size()) / 16000.0).c_str() : "salut",
         in.ctx.size(), local ? "service local" : "Gemini (voix)");
    if (!local && in.key.empty()) {  // Groq seul : il lui faut le service local (Whisper pour la voix, Qwen pour parler)
        status(T3("The local service isn't ready: Groq can't hear you without it", "Le service local n'est pas pr\xC3\xAAt : sans lui, Groq ne peut pas t'entendre",
                  "Yerel servis haz\xC4\xB1r de\xC4\x9Fil: o olmadan Groq seni duyamaz"), 6000);
        if (n.mode == Mode::Thinking) n.mode = Mode::Listening;
        return;
    }
    g_waiting = true;
    if (local) localTurn(in);
    else cloudTurn(in);
}

void finishTalk() {
    if (!g_recording) return;
    g_recording = false;
    std::vector<int16_t> pcm = g_cap.stop();
    Npc* np = findNpc(g_talkTo);
    if (!np || !exists(np->ped)) {
        status(T3("They are gone", "La personne est partie", "Gitti bile"));
        return;
    }
    if (!g_cap.error().empty()) status("Micro : " + g_cap.error(), 6000);
    const bool greet = now() - g_talkSince < 300 || pcm.size() < 16000 / 4;
    sendTurn(*np, &pcm, "", greet);
}

#include "actions.inc"
namespace apuTrace { void mark(uint64_t); void tick(); extern std::atomic<bool> enabled; }
#include "living.inc"
#include "more.inc"

// ---------------------------------------------------------------------------------------------------------------
// Menu
// ---------------------------------------------------------------------------------------------------------------
bool g_menuOpen = false, g_waitKey = false;
int g_waitWhich = 0;  // touche du clavier attendue : 0 parler, 1 ecrire, 2 menu
int g_sel = 0;
struct KeyEv {
    DWORD key;
    bool down;
    wchar_t ch;        // caractere tape (seulement pendant la saisie au clavier)
    bool pad = false;  // vient de la manette (traduit par padTick)
};
std::deque<KeyEv> g_keys;
std::atomic<bool> g_typingNow{false};  // copie de g_typing lisible depuis le fil du clavier
std::mutex g_keysM;

enum class MicTest { Off, Recording, Playing };
MicTest g_micTest = MicTest::Off;
uint64_t g_micTestAt = 0;
float g_micPeak = 0.f;

std::string keyName(int vk) {
    wchar_t b[64] = {};
    const UINT sc = MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC);
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if (GetKeyNameTextW(LONG(sc << 16), b, 64) > 0) return narrow(b);
    return fmt("0x%02X", vk);
}

// ---- Manette (Xbox et PlayStation) ----
// Etat lu par getPadState de ViceHook : manettes XInput (Xbox, ou ce que DS4Windows / Steam montre comme telle) et, sous
// VODKA / larp, toutes les manettes que lit SDL 3, PlayStation comprises. Sans getPadState (ViceHook ancien), XInput
// directement. Boutons : bits XINPUT_GAMEPAD_* ; les gachettes prennent les deux bits libres 0x0400 / 0x0800.
constexpr int kPadShoulders = 0x0100 | 0x0200;
constexpr int kStickUp = 0x10000, kStickDown = 0x20000;
constexpr DWORD kKeyPadMenu = 0x10001, kKeyPadTalk = 0x10002;  // evenements de la manette (hors codes VK)

struct PadRaw {  // = VhPad = XINPUT_GAMEPAD
    WORD buttons;
    BYTE lt, rt;
    SHORT lx, ly, rx, ry;
};

int readPad() {
    using GetPad = BOOL (*)(PadRaw*);
    using XGet = DWORD(WINAPI*)(DWORD, void*);
    static GetPad vh = nullptr;
    static XGet xget = nullptr;
    static bool resolved = false;
    if (!resolved) {
        resolved = true;
        if (HMODULE m = GetModuleHandleW(L"ViceHook.dll")) vh = reinterpret_cast<GetPad>(GetProcAddress(m, "getPadState"));
        if (!vh)
            for (const wchar_t* dll : {L"xinput1_4.dll", L"xinput9_1_0.dll"})
                if (HMODULE m = LoadLibraryW(dll); m && (xget = reinterpret_cast<XGet>(GetProcAddress(m, "XInputGetState")))) break;
        logf("manette : %s", vh ? "getPadState de ViceHook" : xget ? "XInput" : "aucune lecture possible");
    }
    PadRaw p{};
    if (vh) {
        if (!vh(&p)) return 0;
    } else if (xget) {
        int all = 0;
        for (DWORD i = 0; i < 4; ++i) {
            struct {
                DWORD packet;
                PadRaw pad;
            } st{};
            if (xget(i, &st) != 0) continue;
            all |= st.pad.buttons & ~(kPadLT | kPadRT);
            if (st.pad.lt > 120) all |= kPadLT;
            if (st.pad.rt > 120) all |= kPadRT;
            if (st.pad.ly > 20000) all |= kStickUp;
            if (st.pad.ly < -20000) all |= kStickDown;
        }
        return all;
    } else {
        return 0;
    }
    int b = p.buttons & ~(kPadLT | kPadRT);
    if (p.lt > 120) b |= kPadLT;
    if (p.rt > 120) b |= kPadRT;
    // le stick gauche sert aussi a naviguer dans le menu (haut / bas) ; hors des 16 bits des touches configurables
    if (p.ly > 20000) b |= kStickUp;
    if (p.ly < -20000) b |= kStickDown;
    return b;
}

std::string padName(int mask) { return formatPadName(mask, C.lang); }

std::string menuKeys() { return C.padMenu ? keyName(C.menuKey) + " / " + padName(C.padMenu) : keyName(C.menuKey); }

struct PadWait {
    int which = 0;       // bouton de manette attendu : 1 menu, 2 parler
    bool armed = false;  // tout a ete relache depuis la demande
    int got = 0;         // boutons tenus pendant la saisie (combinaison)
    uint64_t since = 0;
} g_padWait;
int g_padPrev = 0;
bool g_padTalking = false;
bool g_lastPad = false;  // derniere touche venue de la manette : l'aide du menu montre les boutons
int g_padRepeat = 0;     // direction tenue (repetition)
uint64_t g_padRepeatAt = 0;

// La combinaison est tenue, sans autre bouton (les gachettes ne comptent pas si elles n'en font pas partie : viser
// en parlant reste possible).
bool padExact(int held, int mask) {
    if (!mask) return false;
    return (held & 0xFFFF & ~((kPadLT | kPadRT) & ~mask)) == mask;
}

void pushPad(DWORD k, bool down) {
    std::lock_guard<std::mutex> l(g_keysM);
    if (g_keys.size() < 32) g_keys.push_back({k, down, 0, true});
}

// Lit la manette a chaque image et la traduit en touches du menu : croix (ou stick gauche) = fleches, A / Croix =
// Entree, B / Rond = retour, X / Carre = Suppr. Plus le bouton du menu et celui pour parler (reglables).
void padTick() {
    const int held = readPad();
    const int prev = g_padPrev;
    g_padPrev = held;
    const int pressed = held & ~prev;
    if (pressed & 0xFFFF) g_lastPad = true;
    const uint64_t t = now();
    if ((held ^ prev) & 0xFFFF) {  // ce que la manette envoie (les 300 premiers changements) : pour comprendre un bouton qui ne repond pas
        static int said = 0;
        if (said < 300) ++said, logf("manette : %04X (%s)%s", held & 0xFFFF, padName(held & 0xFFFF).c_str(), padExact(held, C.padMenu) ? " = menu" : "");
    }

    if (g_padWait.which) {  // reglage d'un bouton : on attend que tout soit relache, puis la combinaison
        if (t - g_padWait.since > 8000) {
            g_padWait = {};
            status(T3("No button pressed: cancelled", "Aucun bouton : r\xC3\xA9glage annul\xC3\xA9", "Tu\xC5\x9F" "a bas\xC4\xB1lmad\xC4\xB1: ayar iptal"));
            return;
        }
        const int b = held & 0xFFFF;
        if (!g_padWait.armed) {
            if (!b) g_padWait.armed = true;
            return;
        }
        g_padWait.got |= b;
        if (b || !g_padWait.got) return;
        const int m = g_padWait.got, which = g_padWait.which;
        g_padWait = {};
        int n = 0;
        for (int i = 0; i < 16; ++i) n += (m >> i) & 1;
        if (n > 3) return status(T3("Three buttons at most", "Trois boutons au plus", "En fazla \xC3\xBC\xC3\xA7 tu\xC5\x9F"));
        if (m == (which == 1 ? C.padTalk : C.padMenu))
            return status(T3("Already used for something else", "D\xC3\xA9j\xC3\xA0 utilis\xC3\xA9 pour autre chose", "Bu zaten ba\xC5\x9Fka bir \xC5\x9F" "eye atanm\xC4\xB1\xC5\x9F"));
        (which == 1 ? C.padMenu : C.padTalk) = m;
        saveConfig();
        logf("manette : %s = %s", which == 1 ? "menu" : "parler", padName(m).c_str());
        return;
    }

    // parler : tant que les boutons restent tenus (d'autres boutons appuyes ensuite ne coupent pas)
    if (g_padTalking) {
        blockGameInput(VH_BLOCK_PAD_NAV);
        if ((held & C.padTalk) != C.padTalk) g_padTalking = false, pushPad(kKeyPadTalk, false);
    } else if (!g_menuOpen && !g_typingNow && padExact(held, C.padTalk) && !padExact(prev, C.padTalk)) {
        g_padTalking = true;
        pushPad(kKeyPadTalk, true);
    }

    // menu ouvert et bouton du menu qui sert aussi a naviguer (croix, A, B, X) : il navigue, B / Rond ferme
    const bool menuIsNav = (C.padMenu & 0xF00F) && !(C.padMenu & ~0xF00F & 0xFFFF);
    if (padExact(held, C.padMenu) && !padExact(prev, C.padMenu) && !((g_menuOpen || g_typingNow) && menuIsNav)) {
        pushPad(kKeyPadMenu, true);
        g_padRepeat = 0;
        return;
    }

    if (!g_menuOpen && !g_typingNow) {
        g_padRepeat = 0;
        return;
    }
    static const struct {
        int bits;
        DWORD vk;
        bool repeat;
    } kNav[] = {{0x0001 | kStickUp, VK_UP, true},     {0x0002 | kStickDown, VK_DOWN, true}, {0x0004, VK_LEFT, true}, {0x0008, VK_RIGHT, true},
                {0x1000, VK_RETURN, false},           {0x2000, VK_ESCAPE, false},           {0x4000, VK_DELETE, false}};
    for (const auto& k : kNav) {
        if (!(pressed & k.bits)) continue;
        if (held & C.padMenu & ~k.bits & 0xFFFF) continue;  // une combinaison du menu est en cours (RB + ...)
        pushPad(k.vk, true);
        if (k.repeat) g_padRepeat = k.bits, g_padRepeatAt = t + 350;
    }
    if (g_padRepeat && !(held & g_padRepeat)) g_padRepeat = 0;
    if (g_padRepeat && !(pressed & g_padRepeat) && t >= g_padRepeatAt) {
        for (const auto& k : kNav)
            if (k.bits == g_padRepeat) pushPad(k.vk, true);
        g_padRepeatAt = t + 90;
    }
}

std::string deviceName(const std::vector<AudioDevice>& list, const std::wstring& id) {
    if (id.empty()) return T3("Windows default", "Par d\xC3\xA9" "faut (Windows)", "Windows varsay\xC4\xB1lan\xC4\xB1");
    for (const AudioDevice& d : list)
        if (d.id == id) return d.name;
    return T3("(unplugged)", "(d\xC3\xA9" "branch\xC3\xA9)", "(tak\xC4\xB1l\xC4\xB1 de\xC4\x9Fil)");
}

void cycleDevice(bool input, int dir) {
    std::lock_guard<std::mutex> l(g_devM);
    const auto& list = input ? g_inputs : g_outputs;
    if (list.empty()) return;
    std::wstring& cur = input ? C.input : C.output;
    int at = 0;
    for (int i = 0; i < int(list.size()); ++i)
        if (list[size_t(i)].id == cur) at = i;
    at = (at + dir + int(list.size())) % int(list.size());
    cur = list[size_t(at)].id;
    if (!input) {
        const std::wstring dev = cur;
        post([dev] {
            if (!g_player.open(dev)) logf("sortie audio : ouverture impossible");
        });
    }
    saveConfig();
}

struct Row {
    std::string label, value;
    std::function<void(int)> act;  // 0 = Entree, -1/+1 = gauche/droite, 2 = Suppr (effacer)
    bool enabled = true;
    bool header = false;   // titre de section (pas selectionnable)
    bool clearable = false;  // Suppr efface (cles API)
    std::string hint;      // aide affichee en bas quand la ligne est choisie
};

Row section(const char* fr, const char* en, const char* tr) {
    Row r{T3(en, fr, tr), "", nullptr};
    r.header = true;
    return r;
}

std::string maskedKey(const std::string& k) {
    if (k.empty()) return T3("none", "aucune", "yok");
    return "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2" + k.substr(k.size() > 4 ? k.size() - 4 : 0);
}

const char* yesNo(bool on) { return on ? T3("Yes", "Oui", "Evet") : T3("No", "Non", "Hay\xC4\xB1r"); }

std::string micTestLabel() { return T3("Test the mic (3 s then playback)", "Tester le micro (3 s puis r\xC3\xA9\xC3\xA9" "coute)", "Mikrofonu dene (3 sn, sonra dinlet)"); }

std::vector<Row> rows() {
    std::vector<Row> r;
    r.push_back({T3("Mod enabled", "Mod actif", "Mod a\xC3\xA7\xC4\xB1k"), yesNo(C.enabled), [](int) { C.enabled = !C.enabled, saveConfig(); }});
    r.push_back(section("INTELLIGENCE ARTIFICIELLE", "ARTIFICIAL INTELLIGENCE", "YAPAY ZEKA"));
    r.push_back({T3("AI priority", "Priorit\xC3\xA9 IA", "Yapay zeka \xC3\xB6nceli\xC4\x9Fi"), C.aiOrder ? "Groq \xE2\x86\x92 Gemini" : "Gemini \xE2\x86\x92 Groq", [](int) {
                     C.aiOrder = 1 - C.aiOrder;
                     if (C.aiOrder && !C.keyGroq.empty() && C.voiceMode != 2) {
                         C.voiceMode = 2;
                         C.geminiVoices = true;
                         g_svcCheckedAt = 0;
                         prepareCommonVoices();
                     }
                     saveConfig();
                     status(C.aiOrder ? T3("Groq first, Gemini when Groq hits its limit (Local voices)",
                                           "Groq d'abord, Gemini quand Groq atteint sa limite (voix Local)",
                                           "\xC3\x96nce Groq, s\xC4\xB1n\xC4\xB1r\xC4\xB1na gelince Gemini (Yerel sesler)")
                                      : T3("Gemini first, Groq when Gemini hits its limit (Local voices)",
                                           "Gemini d'abord, Groq quand Gemini atteint sa limite (voix Local)",
                                           "\xC3\x96nce Gemini, s\xC4\xB1n\xC4\xB1r\xC4\xB1na gelince Groq (Yerel sesler)"),
                            6000);
                 }});
    r.back().hint = T3("Who answers first; the other takes over when its limit is hit",
                       "Qui r\xC3\xA9pond en premier ; l'autre prend le relais si sa limite est atteinte",
                       "\xC4\xB0lk kim cevap verir; s\xC4\xB1n\xC4\xB1r\xC4\xB1na gelince di\xC4\x9F" "eri devral\xC4\xB1r");
    r.push_back({T3("Model", "Mod\xC3\xA8le", "Model"), kGeminiModels[C.model].label, [](int d) {
                     const int n = int(std::size(kGeminiModels));
                     C.model = (C.model + (d ? d : 1) + n) % n;
                     g_model = -1;
                     saveConfig();
                 }});
    r.push_back({T3("Gemini key", "Cl\xC3\xA9 Gemini", "Gemini anahtar\xC4\xB1"), maskedKey(C.keyGemini), [](int d) {
                     if (d == 2) return setApiKey(""), saveConfig(), status(T3("Gemini key cleared", "Cl\xC3\xA9 Gemini effac\xC3\xA9" "e", "Gemini anahtar\xC4\xB1 silindi"));
                     if (d) return;
                     const std::string k = clipboardText();
                     if (k.size() < 20 || k.find(' ') != std::string::npos) {
                         status(T3("Copy your Gemini key first (aistudio.google.com/apikey)", "Copie d'abord ta cl\xC3\xA9 Gemini (aistudio.google.com/apikey)",
                                   "\xC3\x96nce Gemini anahtar\xC4\xB1n\xC4\xB1 kopyala (aistudio.google.com/apikey)"), 6000);
                         return;
                     }
                     setApiKey(k);
                     saveConfig();
                     prepareCommonVoices();
                     status(T3("Key saved (encrypted with your Windows account)", "Cl\xC3\xA9 enregistr\xC3\xA9" "e (chiffr\xC3\xA9" "e avec ton compte Windows)",
                               "Anahtar kaydedildi (Windows hesab\xC4\xB1nla \xC5\x9Fifreli)"), 5000);
                 }});
    r.back().clearable = true;
    r.back().hint = T3("Copy your key (aistudio.google.com/apikey), then Enter to paste", "Copie ta cl\xC3\xA9 (aistudio.google.com/apikey) puis Entr\xC3\xA9" "e pour la coller",
                       "Anahtar\xC4\xB1n\xC4\xB1 kopyala (aistudio.google.com/apikey), yap\xC4\xB1\xC5\x9Ft\xC4\xB1rmak i\xC3\xA7in Enter'a bas");
    r.push_back({T3("Groq key", "Cl\xC3\xA9 Groq", "Groq anahtar\xC4\xB1"), maskedKey(C.keyGroq), [](int d) {
                     if (d == 2) return setGroqKey(""), saveConfig(), status(T3("Groq key cleared", "Cl\xC3\xA9 Groq effac\xC3\xA9" "e", "Groq anahtar\xC4\xB1 silindi"));
                     if (d) return;
                     const std::string k = clipboardText();
                     if (k.size() < 20 || k.find(' ') != std::string::npos) {
                         status(T3("Copy your Groq key first (console.groq.com/keys)", "Copie d'abord ta cl\xC3\xA9 Groq (console.groq.com/keys)",
                                   "\xC3\x96nce Groq anahtar\xC4\xB1n\xC4\xB1 kopyala (console.groq.com/keys)"), 6000);
                         return;
                     }
                     setGroqKey(k);
                     saveConfig();
                     status(T3("Groq key saved (encrypted with your Windows account)", "Cl\xC3\xA9 Groq enregistr\xC3\xA9" "e (chiffr\xC3\xA9" "e avec ton compte Windows)",
                               "Groq anahtar\xC4\xB1 kaydedildi (Windows hesab\xC4\xB1nla \xC5\x9Fifreli)"), 5000);
                 }});
    r.back().clearable = true;
    r.back().hint = T3("Copy your key (console.groq.com/keys), then Enter to paste", "Copie ta cl\xC3\xA9 (console.groq.com/keys) puis Entr\xC3\xA9" "e pour la coller",
                       "Anahtar\xC4\xB1n\xC4\xB1 kopyala (console.groq.com/keys), yap\xC4\xB1\xC5\x9Ft\xC4\xB1rmak i\xC3\xA7in Enter'a bas");
    r.push_back(section("AUDIO", "AUDIO", "SES"));
    {
        std::lock_guard<std::mutex> l(g_devM);
        r.push_back({T3("Microphone", "Micro", "Mikrofon"), deviceName(g_inputs, C.input), [](int d) { cycleDevice(true, d ? d : 1); }});
        r.push_back({T3("Voice output", "Sortie de la voix", "Ses \xC3\xA7\xC4\xB1k\xC4\xB1\xC5\x9F\xC4\xB1"), deviceName(g_outputs, C.output), [](int d) { cycleDevice(false, d ? d : 1); }});
    }
    r.push_back({micTestLabel(),
                 g_micTest == MicTest::Recording ? T3("speak...", "parle...", "konu\xC5\x9F...")
                 : g_micTest == MicTest::Playing ? T3("playing", "\xC3\xA9" "coute", "\xC3\xA7" "al\xC4\xB1yor") : "",
                 [](int d) {
                     if (d || g_micTest != MicTest::Off) return;
                     g_cap.start(C.input);
                     g_micTest = MicTest::Recording;
                     g_micTestAt = now();
                     g_micPeak = 0.f;
                 }});
    r.push_back(section("VOIX DES PNJ", "NPC VOICES", "NPC SESLER\xC4\xB0"));
    static const char* modeFr[] = {"Windows", "Gemini (accents)", "Local (PC)"}, *modeEn[] = {"Windows", "Gemini (accents)", "Local (PC)"};
    static const char* modeTr[] = {"Windows", "Gemini (aksanl\xC4\xB1)", "Yerel (PC)"};
    r.push_back({T3("Voice engine", "Moteur de voix", "Ses motoru"),
                 trLocalFallback() ? "Yerel (PC) \xE2\x86\x92 Gemini" : T3(modeEn[C.voiceMode], modeFr[C.voiceMode], modeTr[C.voiceMode]), [](int d) {
                     C.voiceMode = (C.voiceMode + (d ? d : 1) + 3) % 3;
                     C.geminiVoices = C.voiceMode != 0;
                     saveConfig();
                     if (C.geminiVoices) prepareCommonVoices();
                     if (C.voiceMode == 2) g_svcCheckedAt = 0;
                     if (trLocalFallback()) status(kTrLocalNotice, 6000);
                 }});
    r.back().hint = T3("Local (PC): Whisper + Qwen on your GPU, needed for Groq", "Local (PC) : Whisper + Qwen sur ta carte graphique, n\xC3\xA9" "cessaire pour Groq",
                       "Yerel (PC): ekran kart\xC4\xB1nda Whisper + Qwen, Groq i\xC3\xA7in gerekli. T\xC3\xBCrk\xC3\xA7" "ede Gemini sesleri kullan\xC4\xB1l\xC4\xB1r");
    if (voiceMode() == 2) {
        const int sv = g_svc;
        std::string v = svcInfoText();
        if (v.empty()) v = T3("checking...", "vÃ©rification...", "kontrol ediliyor...");
        r.push_back({T3("   Local service", "   Service local", "   Yerel servis"), v, [sv](int d) {
                         if (d) return;
                         g_svcPrepSent = false;  // Entree : reverifie et complete les voix de reference
                         g_svcCheckedAt = 0;
                         if (sv == SvcFailed) g_svc = SvcOff;
                     }});
    }
    {
        size_t ready = 0;
        int pending = 0;
        {
            std::lock_guard<std::mutex> l(g_voiceM);
            for (const auto& kv : g_voiceIds) ready += kv.first.compare(0, 3, std::string(langCode()) + ":") == 0;
            pending = int(g_designing.size());
        }
        r.push_back({T3("Accent voices ready", "Voix d'accent pr\xC3\xAAtes", "Haz\xC4\xB1r aksan sesleri"),
                     fmt(pending ? T3("%zu (+%d being made)", "%zu (+%d en cr\xC3\xA9" "ation)", "%zu (+%d haz\xC4\xB1rlan\xC4\xB1yor)") : "%zu", ready, pending),
                     [](int d) {
                         if (!d)
                             prepareCommonVoices(), status(T3("Making the common voices in the background",
                                                              "Cr\xC3\xA9" "ation des voix courantes en arri\xC3\xA8re-plan",
                                                              "S\xC4\xB1k kullan\xC4\xB1lan sesler arka planda haz\xC4\xB1rlan\xC4\xB1yor"));
                     }});
    }
    static int s_accent = 0;
    r.push_back({T3("Listen to an accent", "\xC3\x89" "couter un accent", "Bir aksan dinle"), kAccents[s_accent].id, [](int d) {
                     const int n = int(std::size(kAccents));
                     if (d) {
                         s_accent = (s_accent + d + n) % n;
                         return;
                     }
                     const bool male = irand(0, 1) == 1;
                     const std::string bucket = std::string(kAccents[s_accent].id) + (male ? "_m" : "_f");
                     std::string id = voiceIdFor(bucket);
                     if (id.empty() && !svcReady()) {
                         requestVoice(bucket, true);
                         status(T3("Voice being made (once), try again in 20 s", "Voix en cr\xC3\xA9" "ation (une fois pour toutes), r\xC3\xA9" "essaie dans 20 s",
                                   "Ses haz\xC4\xB1rlan\xC4\xB1yor (bir kerelik), 20 sn sonra tekrar dene"), 6000);
                         return;
                     }
                     speak(pickVoice(male), 0, 0,
                           T3("Hey, you! What do you want? I don't have all day. <sigh>",
                              "Eh, toi l\xC3\xA0 ! Qu'est-ce que tu me veux ? J'ai pas toute la journ\xC3\xA9" "e, moi. <sigh>",
                              "Hey, sen! Ne istiyorsun? B\xC3\xBCt\xC3\xBCn g\xC3\xBCn\xC3\xBCm sana m\xC4\xB1 kald\xC4\xB1? <sigh>"),
                           id, "annoyed", bucket);
                 }});
    r.push_back(section("PNJ", "NPCS", "NPC'LER"));
    r.push_back({T3("NPC language", "Langue des PNJ", "NPC dili"), C.lang == LANG_TR ? "T\xC3\xBCrk\xC3\xA7" "e" : C.lang == LANG_FR ? "Fran\xC3\xA7" "ais" : "English", [](int d) {
                     C.lang = Lang((C.lang + (d ? d : 1) + 3) % 3);  // EN -> FR -> TR
                     saveConfig();
                     if (trLocalFallback()) status(kTrLocalNotice, 6000);
                     for (Npc& n : g_npcs) n.voice = pickVoice(n.male), n.hist.clear(), n.voiceId.clear();
                     prepareCommonVoices();
                 }});
    static const char* docFr[] = {"Facile", "Normal", "Difficile"}, *docEn[] = {"Easy", "Normal", "Hard"}, *docTr[] = {"Kolay", "Normal", "Zor"};
    r.push_back({T3("NPC compliance", "Docilit\xC3\xA9 des PNJ", "NPC'lerin uysall\xC4\xB1\xC4\x9F\xC4\xB1"), T3(docEn[C.docility], docFr[C.docility], docTr[C.docility]), [](int d) {
                     C.docility = (C.docility + (d ? d : 1) + 3) % 3;
                     saveConfig();
                 }});
    r.back().hint = T3("Easy: they accept everything. Normal: convince them. Hard: almost never",
                       "Facile : ils acceptent tout. Normal : il faut les convaincre. Difficile : presque jamais",
                       "Kolay: her \xC5\x9F" "eyi kabul ederler. Normal: ikna etmen laz\xC4\xB1m. Zor: neredeyse hi\xC3\xA7");
    r.push_back(section("AFFICHAGE & SON", "DISPLAY & SOUND", "G\xC3\x96R\xC3\x9CNT\xC3\x9C VE SES"));
    r.push_back({T3("Subtitles", "Sous-titres", "Altyazı"), yesNo(C.subtitles), [](int) { C.subtitles = !C.subtitles, saveConfig(); }});
    r.push_back({T3("Subtitle style", "Style des sous-titres", "Altyaz\xC4\xB1 stili"), C.gameSubs ? T3("Game", "Jeu", "Oyun") : "Mod", [](int) {
                     C.gameSubs = !C.gameSubs;
                     saveConfig();
                     if (C.gameSubs && !gameSubsReady())
                         status(T3("Game subtitles not found in this version: the mod's stay", "Sous-titres du jeu introuvables dans cette version : ceux du mod restent",
                                   "Bu s\xC3\xBCr\xC3\xBCmde oyunun altyaz\xC4\xB1lar\xC4\xB1 yok: modunkiler kal\xC4\xB1yor"), 6000);
                 }});
    r.back().hint = T3("Game: the game's own subtitles, bottom centre (follows the game's settings)",
                       "Jeu : les sous-titres du jeu, en bas au centre (selon les r\xC3\xA9glages du jeu)",
                       "Oyun: oyunun kendi altyaz\xC4\xB1lar\xC4\xB1, altta ortada (oyunun ayarlar\xC4\xB1na g\xC3\xB6re)");
    {
        std::string v = yesNo(C.gameLips);
        r.push_back({T3("Lip sync (game engine)", "L\xC3\xA8vres synchronis\xC3\xA9" "es (jeu)", "Dudak senkronu (oyun motoru)"), v, [](int) { C.gameLips = !C.gameLips, saveConfig(); }});
        r.back().hint = T3("Animate the mouth without starting game dialogue", "Anime la bouche sans lancer les dialogues du jeu", "Oyunun diyalo\xC4\x9Funu ba\xC5\x9Flatmadan a\xC4\x9Fz\xC4\xB1 oynat\xC4\xB1r");
    }
    r.push_back({"Diagnostic XApu (60 s)", apuTrace::enabled ? T3("Running", "En cours", "\xC3\x87" "al\xC4\xB1\xC5\x9F\xC4\xB1yor") : T3("Start", "Lancer", "Ba\xC5\x9Flat"),
                 [](int) { apuTrace::enabled = true; }});
    r.push_back({T3("Voices in 3D space", "Voix dans l'espace (3D)", "Sesler 3B ortamda"), yesNo(C.spatial),
                 [](int) { C.spatial = !C.spatial, g_player.setSpatial(C.spatial), saveConfig(); }});
    r.push_back({T3("Voice volume", "Volume des voix", "Ses seviyesi"), std::to_string(C.volume) + " %", [](int d) {
                     C.volume = std::clamp(C.volume + (d ? d : 1) * 10, 0, 100);
                     saveConfig();
                 }});
    r.push_back({T3("Mute game voices around", "Couper les voix du jeu autour", "Etraftaki oyun seslerini sustur"), yesNo(C.muteAmbient),
                 [](int) { C.muteAmbient = !C.muteAmbient, saveConfig(); }});
    r.back().hint = T3("While you talk, passers-by go quiet (never story characters)",
                       "Pendant une discussion, les passants se taisent (jamais les personnages de l'histoire)",
                       "Sen konu\xC5\x9Furken etraftakiler susar (hik\xC3\xA2ye karakterleri hari\xC3\xA7)");
    r.push_back({T3("Spontaneous reactions", "R\xC3\xA9" "actions spontan\xC3\xA9" "es", "Kendili\xC4\x9Finden tepkiler"), yesNo(C.remarks),
                 [](int) { C.remarks = !C.remarks, saveConfig(); }});
    r.back().hint = T3("They react to gunfire, deaths, crashes, cops; companions bring things up",
                       "Ils r\xC3\xA9" "agissent aux tirs, morts, accidents, police ; tes compagnons lancent des sujets",
                       "Silah sesine, \xC3\xB6l\xC3\xBCmlere, kazalara, polise tepki verirler; arkada\xC5\x9Flar\xC4\xB1n laf a\xC3\xA7" "ar");
    r.push_back(section("CONTACTS", "CONTACTS", "REHBER"));
    if (g_contacts.empty())
        r.push_back({T3("No contacts yet", "Aucun contact pour l'instant", "Rehberde hen\xC3\xBCz kimse yok"), "", nullptr}),
            r.back().hint = T3("Ask an NPC who likes you for their number", "Demande son num\xC3\xA9ro \xC3\xA0 un PNJ qui t'aime bien",
                               "Seni seven bir NPC'den numaras\xC4\xB1n\xC4\xB1 iste");
    for (const Contact& c : g_contacts) {
        struct RelName { const char *fr, *en, *tr; };
        static const std::map<std::string, RelName> relName = {
            {"contact", {"", "", ""}}, {"dating", {" (couple)", " (dating)", " (sevgili)"}}, {"married", {" (mari\xC3\xA9)", " (married)", " (evli)"}},
            {"ex", {" (ex)", " (ex)", " (eski)"}}, {"lover", {" (aventure)", " (lover)", " (ka\xC3\xA7" "amak)"}}, {"engaged", {" (fianc\xC3\xA9)", " (engaged)", " (ni\xC5\x9F" "anl\xC4\xB1)"}}};
        auto it = relName.find(c.rel);
        const std::string label = c.name + (it != relName.end() ? T3(it->second.en, it->second.fr, it->second.tr) : "");
        const int id = c.id;
        r.push_back({label, T3("Call", "Appeler", "Ara"), [id](int d) {
                         if (d == 2) {
                             for (const Contact& x : g_contacts)
                                 if (x.id == id) status(fmt(T3("%s removed from contacts", "%s supprim\xC3\xA9(e) du r\xC3\xA9pertoire", "%s rehberden silindi"), x.name.c_str()));
                             return forgetContact(id);
                         }
                         if (!d) g_menuOpen = false, callContact(id);
                     }});
        r.back().clearable = true;
        r.back().hint = T3("Enter: they come to you. Delete: forget this contact", "Entr\xC3\xA9" "e : il ou elle vient te voir. Suppr : oublier ce contact",
                           "Enter: yan\xC4\xB1na gelir. Delete: bu ki\xC5\x9Fiyi unut");
    }
    r.push_back(section("DONN\xC3\x89" "ES", "DATA", "VER\xC4\xB0LER"));
    r.push_back({T3("Forget conversations", "Oublier les conversations", "Konu\xC5\x9Fmalar\xC4\xB1 unut"), std::to_string(g_npcs.size()), [](int d) {
                     if (d) return;
                     for (Npc& n : g_npcs) letGo(n, true);
                     g_npcs.clear();
                 }});
    const double voiceCost = (double(g_ttsIn) * 0.50 + double(g_ttsOut) * 6.0 + double(g_designTok) * 9.0) / 1e6;
    r.push_back({T3("Usage (AI + voice)", "Utilisation (IA + voix)", "Kullanım (yapay zeka + ses)"), fmt("%llu tok \xE2\x89\x88 %.3f $", (unsigned long long)(g_tokIn + g_tokOut + g_ttsIn + g_ttsOut + g_designTok), g_cost + voiceCost), nullptr});
    // ---- touches (en bas) : clavier et manette ----
    r.push_back(section("TOUCHES", "CONTROLS", "TU\xC5\x9ELAR"));
    const char* press = T3("press...", "appuie...", "bas...");
    auto keyRow = [&](const char* lfr, const char* len, const char* ltr, int which, int vk) {
        r.push_back({T3(len, lfr, ltr), g_waitKey && g_waitWhich == which ? press : keyName(vk), [which](int d) {
                         if (!d) g_waitKey = true, g_waitWhich = which, g_padWait = {};
                     }});
        r.back().hint = T3("Enter, then press the new key (Esc cancels)", "Entr\xC3\xA9" "e puis appuie sur la nouvelle touche (\xC3\x89" "chap annule)",
                           "Enter'a bas, sonra yeni tu\xC5\x9F" "a bas (Esc iptal eder)");
    };
    auto padRow = [&](const char* lfr, const char* len, const char* ltr, int which, int mask) {
        r.push_back({T3(len, lfr, ltr), g_padWait.which == which ? press : padName(mask), [which](int d) {
                         if (d == 2) (which == 1 ? C.padMenu : C.padTalk) = 0, saveConfig();
                         else if (!d) g_padWait = {which, false, 0, now()}, g_waitKey = false;
                     }});
        r.back().clearable = true;
        r.back().hint = T3("A / Cross, then the button or combination (3 at most). X / Square: none",
                           "A / Croix puis le bouton ou la combinaison (3 au plus). X / Carr\xC3\xA9 : aucun",
                           "A / \xC3\x87" "arp\xC4\xB1, sonra tu\xC5\x9F ya da kombinasyon (en fazla 3). X / Kare: yok");
    };
    keyRow("Menu (clavier)", "Menu (keyboard)", "Men\xC3\xBC (klavye)", 2, C.menuKey);
    padRow("Menu (manette)", "Menu (gamepad)", "Men\xC3\xBC (oyun kolu)", 1, C.padMenu);
    keyRow("Parler, maintenir (clavier)", "Push-to-talk, hold (keyboard)", "Konu\xC5\x9F, bas\xC4\xB1l\xC4\xB1 tut (klavye)", 0, C.talkKey);
    padRow("Parler, maintenir (manette)", "Push-to-talk, hold (gamepad)", "Konu\xC5\x9F, bas\xC4\xB1l\xC4\xB1 tut (oyun kolu)", 2, C.padTalk);
    keyRow("\xC3\x89" "crire au PNJ (clavier)", "Type to the NPC (keyboard)", "NPC'ye yaz (klavye)", 1, C.typeKey);
    r.back().hint = T3("Opens a box to type to the NPC: Enter sends, \xE2\x86\x90/\xE2\x86\x92 picks someone else",
                       "Ouvre une case pour \xC3\xA9" "crire au PNJ : Entr\xC3\xA9" "e envoie, \xE2\x86\x90/\xE2\x86\x92 change de personne",
                       "NPC'ye yazman i\xC3\xA7in bir kutu a\xC3\xA7" "ar: Enter g\xC3\xB6nderir, \xE2\x86\x90/\xE2\x86\x92 ba\xC5\x9Fka birini se\xC3\xA7" "er");
    return r;
}

// ---- Dessin du menu : panneau sombre arrondi, sections, interrupteurs, defilement, touches en bas ----
float g_aspect = 16.f / 9.f;  // largeur / hauteur de la fenetre du jeu (les coins ronds restent ronds)
uint64_t g_menuAt = 0;        // ouverture (petite animation)
float g_selY = -1.f;          // position affichee de la selection (glisse vers la ligne choisie)
int g_scroll = 0;

BOOL CALLBACK findGameWin(HWND h, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    RECT rc;
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && GetClientRect(h, &rc) && rc.bottom > 200) {
        auto* best = reinterpret_cast<std::pair<HWND, long>*>(lp);
        if (rc.right * rc.bottom > best->second) *best = {h, rc.right * rc.bottom};
    }
    return TRUE;
}

void updateAspect() {
    static uint64_t at = 0;
    if (at && now() - at < 3000) return;
    at = now();
    std::pair<HWND, long> best{nullptr, 0};
    EnumWindows(findGameWin, reinterpret_cast<LPARAM>(&best));
    RECT rc;
    if (best.first && GetClientRect(best.first, &rc) && rc.bottom > 0) g_aspect = float(rc.right) / float(rc.bottom);
}

uint32_t fade(uint32_t c, float a) { return (c & 0xFFFFFF00u) | uint32_t(float(c & 0xFF) * std::clamp(a, 0.f, 1.f)); }

// Rectangle aux coins arrondis ; r en hauteur d'ecran.
void roundRect(float x, float y, float w, float h, float r, uint32_t c) {
    if ((c & 0xFF) == 0 || w <= 0.f || h <= 0.f) return;
    r = std::min({r, h * 0.5f, w * g_aspect * 0.5f});
    const float rx = r / g_aspect, ry = r;
    float xy[4 * 7 * 2];
    int n = 0;
    const float cx[4] = {x + w - rx, x + rx, x + rx, x + w - rx}, cy[4] = {y + ry, y + ry, y + h - ry, y + h - ry};
    for (int k = 0; k < 4; ++k)
        for (int i = 0; i <= 6; ++i) {
            const float t = (float(k) + float(i) / 6.f) * 1.5707963f;  // de 0 a 2 pi, sens trigo (haut droite d'abord)
            xy[n++] = cx[k] + std::cos(t) * rx;
            xy[n++] = cy[k] - std::sin(t) * ry;
        }
    drawPoly(xy, n / 2, c);
}

void menuText(const std::string& s, float x, float y, float size, uint32_t c, int align, int font) { drawTextFont(s.c_str(), x, y, size, c, align, font); }

// largeur approximative d'un texte Bahnschrift (pas de mesure dans l'overlay)
float textW(const std::string& s, float size, float k = 0.46f) {
    size_t chars = 0;
    for (unsigned char ch : s) chars += (ch & 0xC0) != 0x80;
    return float(chars) * size * k / g_aspect;
}

bool isToggle(const std::string& v) { return v == "Oui" || v == "Non" || v == "Yes" || v == "No" || v == "Evet" || v == "Hay\xC4\xB1r"; }

void drawMenu() {
    updateAspect();
    const std::vector<Row> r = rows();
    const int n = int(r.size());
    g_sel = std::clamp(g_sel, 0, n - 1);
    while (r[size_t(g_sel)].header && g_sel + 1 < n) ++g_sel;
    const float a = std::min(1.f, float(now() - g_menuAt) / 160.f);  // ouverture : fondu + glissement
    const float ease = 1.f - (1.f - a) * (1.f - a);

    const uint32_t kBg = 0x0A0A0AF2, kHead = 0x141414F6, kLine = 0xFFFFFF16, kSub = 0x8E8E8EFF, kSec = 0x626262FF;
    const float W = 0.245f, x = 0.026f - 0.012f * (1.f - ease), y0 = 0.105f, padX = 0.0105f;
    const float rowH = 0.0262f, secH = 0.0255f, headH = 0.066f;
    const int maxVis = 17;

    // lignes visibles (defilement qui garde la selection a l'ecran)
    if (g_sel < g_scroll + 1) g_scroll = std::max(0, g_sel - 1);
    if (g_sel >= g_scroll + maxVis - 1) g_scroll = g_sel - maxVis + 2;
    g_scroll = std::clamp(g_scroll, 0, std::max(0, n - maxVis));
    if (g_scroll > 0 && r[size_t(g_scroll)].header == false && r[size_t(g_scroll - 1)].header) --g_scroll;  // garder le titre
    const int last = std::min(n, g_scroll + maxVis);
    float listH = 0.f;
    for (int i = g_scroll; i < last; ++i) listH += r[size_t(i)].header ? secH : rowH;
    // aide de la ligne choisie, coupee en lignes qui tiennent dans le panneau
    std::vector<std::string> hint;
    {
        std::string cur, word;
        const std::string& h = r[size_t(g_sel)].hint;
        for (size_t i = 0; i <= h.size(); ++i) {
            if (i < h.size() && h[i] != ' ') {
                word += h[i];
                continue;
            }
            const std::string t = cur.empty() ? word : cur + " " + word;
            if (!cur.empty() && textW(t, 0.0138f) > W - 2.f * padX) hint.push_back(cur), cur = word;
            else cur = t;
            word.clear();
        }
        if (!cur.empty()) hint.push_back(cur);
    }
    const float hintH = hint.empty() ? 0.f : 0.008f + 0.0185f * float(hint.size()), footH = 0.034f;
    const float H = headH + 0.008f + listH + 0.006f + hintH + footH;

    // ombre douce + panneau
    for (int i = 3; i >= 1; --i) roundRect(x - 0.002f * i / g_aspect, y0 - 0.002f * i + 0.004f, W + 0.004f * i / g_aspect, H + 0.004f * i, 0.016f, fade(0x00000026, a));
    roundRect(x, y0, W, H, 0.012f, fade(kBg, a));
    // en-tete
    roundRect(x, y0, W, headH, 0.012f, fade(kHead, a));
    drawRect(x, y0 + headH - 0.012f, W, 0.012f, fade(kHead, a));  // bas de l'en-tete droit
    menuText("L E O N I D A", x + padX, y0 + 0.011f, 0.0135f, fade(kAccent, a), 0, 3);
    menuText("VOICES", x + padX, y0 + 0.0235f, 0.034f, fade(0xFFFFFFFF, a), 0, 2);
    menuText("dev by syst3m", x + padX + textW("VOICES", 0.034f, 0.47f) + 0.006f, y0 + 0.0405f, 0.0118f, fade(kSec, a), 0, 4);
    // etat a droite : moteur + service
    {
        std::string st;
        uint32_t dot;
        if (!C.enabled) st = T3("DISABLED", "D\xC3\x89SACTIV\xC3\x89", "KAPALI"), dot = 0x5A5A5AFF;
        else if (voiceMode() == 2) {
            const bool ok = svcReady();
            st = ok ? T3("LOCAL READY", "LOCAL PR\xC3\x8AT", "YEREL HAZIR") : "LOCAL...";
            dot = ok ? 0xFFFFFFFF : fade(0xFFFFFFFF, 0.35f + 0.65f * float(now() / 400 % 2));
        } else st = voiceMode() == 1 ? "GEMINI" : "WINDOWS", dot = kAccent;
        const std::string ai = C.aiOrder ? "GROQ  \xC2\xBB  GEMINI" : "GEMINI  \xC2\xBB  GROQ";
        const float xr = x + W - padX;
        roundRect(xr - 0.0085f / g_aspect, y0 + 0.0175f, 0.0085f / g_aspect, 0.0085f, 0.0043f, fade(dot, a));
        menuText(st, xr - 0.014f / g_aspect, y0 + 0.0135f, 0.0145f, fade(0xDCDCDCFF, a), 2, 3);
        menuText(ai, xr, y0 + 0.036f, 0.0128f, fade(kSub, a), 2, 3);
    }
    // filet degrade sous l'en-tete
    for (int i = 0; i < 24; ++i)
        drawRect(x + W * float(i) / 24.f, y0 + headH - 0.0022f, W / 24.f + 0.0005f, 0.0022f, fade(kAccent, a * (1.f - float(i) / 24.f)));

    // lignes
    float y = y0 + headH + 0.008f;
    float selTop = y;
    std::vector<float> top(size_t(n), 0.f);
    {
        float yy = y;
        for (int i = g_scroll; i < last; ++i) top[size_t(i)] = yy, yy += r[size_t(i)].header ? secH : rowH;
        selTop = top[size_t(g_sel)];
    }
    if (g_selY < 0.f || std::fabs(g_selY - selTop) > 0.2f) g_selY = selTop;
    g_selY += (selTop - g_selY) * 0.35f;
    roundRect(x + 0.005f, g_selY + 0.0012f, W - 0.010f, rowH - 0.0024f, 0.006f, fade((kAccent & 0xFFFFFF00u) | 0x24u, a));
    roundRect(x + 0.005f, g_selY + 0.005f, 0.0032f / g_aspect * 1.6f, rowH - 0.010f, 0.0016f, fade(kAccent, a));
    for (int i = g_scroll; i < last; ++i) {
        const Row& row = r[size_t(i)];
        const float ty = top[size_t(i)];
        if (row.header) {
            menuText(row.label, x + padX, ty + 0.0085f, 0.0128f, fade(kSec, a), 0, 3);
            drawRect(x + padX + textW(row.label, 0.0128f, 0.5f) + 0.006f, ty + 0.0155f, W - 2.f * padX - textW(row.label, 0.0128f, 0.5f) - 0.006f, 0.0011f, fade(kLine, a));
            continue;
        }
        const bool sel = i == g_sel;
        std::string label = row.label;
        float lx = x + padX + 0.006f;
        if (label.rfind("   ", 0) == 0) {  // sous-ligne
            label = label.substr(3);
            menuText("\xE2\x80\xBA", lx, ty + 0.0045f, 0.0175f, fade(kSec, a), 0, 3);
            lx += 0.009f;
        }
        const uint32_t lc = !row.enabled ? 0x5A5A5AFF : sel ? 0xFFFFFFFF : 0xD6D6D6FF;
        menuText(label, lx, ty + 0.0045f, 0.0178f, fade(lc, a), 0, 3);
        const float xr = x + W - padX - 0.004f;
        if (row.label == micTestLabel() && g_micTest == MicTest::Recording) {
            const float bw = 0.07f;
            roundRect(xr - bw, ty + 0.0105f, bw, 0.005f, 0.0025f, fade(0x2C2C2CFF, a));
            roundRect(xr - bw, ty + 0.0105f, bw * std::min(1.f, g_cap.level() * 3.f), 0.005f, 0.0025f, fade(kAccent, a));
            continue;
        }
        if (isToggle(row.value)) {  // interrupteur
            const bool on = row.value == "Oui" || row.value == "Yes" || row.value == "Evet";
            const float th = 0.0135f, tw = 0.026f / g_aspect;
            roundRect(xr - tw, ty + (rowH - th) / 2.f, tw, th, th / 2.f, fade(on ? 0xFFFFFFFF : 0x383838FF, a));
            const float k = th - 0.0036f, kx = on ? xr - k / g_aspect - 0.0018f / g_aspect : xr - tw + 0.0018f / g_aspect;
            roundRect(kx, ty + (rowH - k) / 2.f, k / g_aspect, k, k / 2.f, fade(on ? 0x0A0A0AFF : 0x9A9A9AFF, a));
            continue;
        }
        std::string v = row.value;
        if (v.size() > 26) v = v.substr(0, 24) + "...";
        if (!v.empty()) {
            const bool cyc = sel && row.act && row.enabled && !row.clearable;
            const float vx = cyc ? xr - 0.010f : xr;
            menuText(v, vx, ty + 0.0055f, 0.0162f, fade(sel ? kAccent : kSub, a), 2, 3);
            if (cyc) {
                menuText("\xE2\x80\xBA", xr, ty + 0.0045f, 0.0175f, fade(kAccent, a), 2, 3);
                menuText("\xE2\x80\xB9", vx - textW(v, 0.0162f) - 0.008f, ty + 0.0045f, 0.0175f, fade(kAccent, a), 2, 3);
            }
        } else if (sel && row.act) {
            menuText("\xE2\x86\xB5", xr, ty + 0.004f, 0.0175f, fade(kAccent, a), 2, 0);
        }
    }
    // barre de defilement
    if (n > maxVis) {
        const float sy = y0 + headH + 0.008f, sh = listH, bh = sh * float(maxVis) / float(n);
        const float by = sy + (sh - bh) * float(g_scroll) / float(n - maxVis);
        roundRect(x + W - 0.0042f / g_aspect * 1.3f, sy, 0.0026f / g_aspect * 1.3f, sh, 0.0013f, fade(0xFFFFFF10, a));
        roundRect(x + W - 0.0042f / g_aspect * 1.3f, by, 0.0026f / g_aspect * 1.3f, bh, 0.0013f, fade(0xFFFFFF55, a));
    }
    y += listH + 0.006f;
    for (size_t i = 0; i < hint.size(); ++i) menuText(hint[i], x + padX, y + 0.004f + 0.0185f * float(i), 0.0138f, fade(kSub, a), 0, 3);
    y += hintH;
    // touches
    drawRect(x + padX, y, W - 2.f * padX, 0.0011f, fade(kLine, a));
    struct Key { const char* cap; const char* fr; const char* en; const char* tr; };
    std::vector<Key> keys = {{"\xE2\x86\x91\xE2\x86\x93", "naviguer", "move", "gez"}, {"\xE2\x86\x90\xE2\x86\x92", "r\xC3\xA9gler", "change", "de\xC4\x9Fi\xC5\x9Ftir"},
                             {g_lastPad ? "A" : "\xE2\x86\xB5", "valider", "select", "se\xC3\xA7"}};
    if (r[size_t(g_sel)].clearable) keys.push_back({g_lastPad ? "X" : "Suppr", "effacer", "clear", "sil"});
    const std::string closeCap = g_lastPad ? "B" : keyName(C.menuKey);
    keys.push_back({closeCap.c_str(), "fermer", "close", "kapat"});
    float kx = x + padX;
    for (const Key& k : keys) {
        const float cw = std::max(0.018f / g_aspect * 1.2f, textW(k.cap, 0.0125f, 0.55f) + 0.009f / g_aspect * 1.2f);
        roundRect(kx, y + 0.0095f, cw, 0.0165f, 0.004f, fade(0x262626FF, a));
        menuText(k.cap, kx + cw / 2.f, y + 0.0115f, 0.0125f, fade(0xEDEDEDFF, a), 1, (unsigned char)k.cap[0] >= 0x80 ? 0 : 3);
        const std::string t = T3(k.en, k.fr, k.tr);
        menuText(t, kx + cw + 0.004f, y + 0.0115f, 0.0128f, fade(kSub, a), 0, 3);
        kx += cw + 0.004f + textW(t, 0.0128f) + 0.010f;
    }
}

// ---- Sous-titres, notifications, bandeaux (noir et blanc) ----
std::string spaced(const std::string& s) {  // "Vince" -> "V I N C E"
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = (unsigned char)s[i];
        if (i && (c & 0xC0) != 0x80) o += ' ';
        o += char(c < 0x80 ? std::toupper(c) : c);
    }
    return o;
}

std::vector<std::string> wrapW(const std::string& t, float size, float maxW, float k = 0.46f) {
    std::vector<std::string> lines;
    std::string cur, word;
    for (size_t i = 0; i <= t.size(); ++i) {
        if (i < t.size() && t[i] != ' ' && t[i] != '\n') {
            word += t[i];
            continue;
        }
        if (word.empty()) continue;
        const std::string c2 = cur.empty() ? word : cur + " " + word;
        if (!cur.empty() && textW(c2, size, k) > maxW) lines.push_back(cur), cur = word;
        else cur = c2;
        word.clear();
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

// texte avec une ombre douce dessous (lisible sur le ciel comme sur la route)
void shadowText(const std::string& s, float x, float y, float size, uint32_t c, int align, int font, float a) {
    menuText(s, x + 0.0009f, y + 0.0016f, size, fade(0x000000B0, a), align, font);
    menuText(s, x, y, size, fade(c, a), align, font);
}

// ---- Sous-titres du jeu ----
// GTA VI 1.0.2.1 (game_scarlett_master.exe) : GetSubtitleData() rend l'objet des sous-titres, SubtitleData::AddSubtitle
// (sd, duree_ms, texte_utf8) ajoute une ligne (texte copie, file sans verrou : appelable depuis le script). Adresses de
// heavy-chassis (issue #1), verifiees octet par octet avant usage : une autre version du jeu garde les sous-titres du mod.
using GetSubtitleDataFn = void* (*)();
using AddSubtitleFn = int (*)(void*, uint32_t, const char*);
GetSubtitleDataFn g_getSubData = nullptr;
AddSubtitleFn g_addSub = nullptr;

bool codeMatches(const uint8_t* at, const char* hex) {  // "48 8b 05 ?? c3"
    MEMORY_BASIC_INFORMATION mi{};
    if (!VirtualQuery(at, &mi, sizeof mi) || mi.State != MEM_COMMIT || !(mi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
        return false;
    for (const char* p = hex; *p;) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (p[0] != '?') {
            if (*at != uint8_t(std::strtoul(std::string(p, 2).c_str(), nullptr, 16))) return false;
        }
        ++at, p += 2;
    }
    return true;
}

HMODULE gameModule() {
    // VODKA maps the title separately from the launcher executable.
    if (void* base = getGameBase()) return static_cast<HMODULE>(base);
    return GetModuleHandleW(L"game_scarlett_master.exe");
}

bool gameSubsReady() {
    static int state = 0;  // 0 pas cherche, 1 trouves, 2 absents
    if (!state) {
        const auto* base = reinterpret_cast<const uint8_t*>(gameModule());
        const bool ok = base && codeMatches(base + 0x22D3360, "48 8b 05 ?? ?? ?? ?? c3") &&
                        codeMatches(base + 0x27F76F0, "41 56 56 57 55 53 48 83 ec 20 4d 89 c6 89 d5 48 89 ce");
        if (ok) g_getSubData = reinterpret_cast<GetSubtitleDataFn>(base + 0x22D3360), g_addSub = reinterpret_cast<AddSubtitleFn>(base + 0x27F76F0);
        state = ok ? 1 : 2;
        logf("sous-titres du jeu : %s", ok ? "trouves (1.0.2.1)" : "absents de cette version du jeu");
    }
    return state == 1;
}

// Lettres turques propres (g breve, i sans point, I point, s cedille) -> ASCII ; c cedille, o et u trema restent (latin-1).
std::string asciiTurkish(const std::string& s) {
    static const char* const map[][2] = {{"\xC4\x9F", "g"}, {"\xC4\x9E", "G"}, {"\xC4\xB1", "i"}, {"\xC4\xB0", "I"}, {"\xC5\x9F", "s"}, {"\xC5\x9E", "S"}};
    std::string o;
    for (size_t i = 0; i < s.size();) {
        bool done = false;
        for (const auto& m : map)
            if (s.compare(i, 2, m[0]) == 0) {
                o += m[1], i += 2, done = true;
                break;
            }
        if (!done) o += s[i++];
    }
    return o;
}

// Envoie au jeu chaque nouvelle ligne une fois. Vrai si le jeu l'affiche (le mod ne dessine pas la sienne).
bool gameSubtitle(uint64_t t) {
    if (!C.gameSubs || !gameSubsReady()) return false;
    static std::string sent;
    static uint64_t sentUntil = 0;
    std::string line = g_sub.who.empty() ? g_sub.text : g_sub.who + ": " + g_sub.text;
    if (C.lang == LANG_TR) line = asciiTurkish(line);  // police du jeu : pas sure pour g, i sans point, I avec point, s cedille
    if (line == sent && g_sub.until == sentUntil) return true;
    void* sd = g_getSubData();
    if (!sd) return false;  // pas encore pret : le mod dessine, on reessaie a l'image suivante
    sent = line, sentUntil = g_sub.until;
    g_addSub(sd, uint32_t(std::min<uint64_t>(g_sub.until - t, 30000)), line.c_str());
    return true;
}

#include "lipsync.inc"
#include "apu_trace.inc"

void drawSubtitle() {
    const uint64_t t = now();
    static uint64_t since = 0, lastFrame = 0;
    if (!C.subtitles || t >= g_sub.until || g_sub.text.empty()) return;
    if (gameSubtitle(t)) return;
    updateAspect();
    if (t - lastFrame > 300) since = t;  // il vient d'apparaitre : fondu d'entree
    lastFrame = t;
    const float a = std::min({1.f, float(t - since) / 180.f, float(g_sub.until - t) / 260.f});
    const float ease = 1.f - (1.f - a) * (1.f - a);

    const float size = 0.0255f, lh = 0.0325f, maxW = 0.50f, padX = 0.020f, padT = 0.013f;
    const std::vector<std::string> lines = wrapW(g_sub.text, size, maxW);
    const std::string name = spaced(g_sub.who);
    float w = textW(name, 0.0118f, 0.55f);
    for (const std::string& l : lines) w = std::max(w, textW(l, size));
    const float W = w + 2.f * padX, nameH = 0.0215f;
    const float H = padT + nameH + lh * float(lines.size()) + 0.010f;
    const float bottom = 0.905f + 0.008f * (1.f - ease), x = 0.5f - W / 2.f, y = bottom - H;

    for (int i = 3; i >= 1; --i)  // ombre portee
        roundRect(x - 0.0025f * i / g_aspect, y - 0.0025f * i + 0.004f, W + 0.005f * i / g_aspect, H + 0.005f * i, 0.014f, fade(0x0000001E, a));
    roundRect(x, y, W, H, 0.011f, fade(0x0A0A0AD6, a));
    roundRect(x, y, W, H * 0.45f, 0.011f, fade(0xFFFFFF07, a));  // reflet discret en haut

    // nom : majuscules espacees, puis un petit filet
    menuText(name, 0.5f, y + padT - 0.002f, 0.0118f, fade(0xFFFFFFFF, a), 1, 2);
    const float lw = 0.028f;
    drawRect(0.5f - lw / 2.f, y + padT + 0.0145f, lw, 0.0012f, fade(0xFFFFFF70, a));
    for (size_t i = 0; i < lines.size(); ++i)
        shadowText(lines[i], 0.5f, y + padT + nameH + lh * float(i), size, 0xF4F4F4FF, 1, 3, a);
}

void drawToasts() {
    const uint64_t t = now();
    while (!g_toasts.empty() && t >= g_toasts.front().until) g_toasts.pop_front();
    if (g_toasts.empty()) return;
    updateAspect();
    const float right = 0.982f, size = 0.0158f, lh = 0.0205f, padX = 0.012f, maxW = 0.21f;
    float target = 0.115f;
    for (Toast& o : g_toasts) {
        const std::vector<std::string> lines = wrapW(o.text, size, maxW);
        float w = textW("LEONIDA VOICES", 0.0098f, 0.6f);
        for (const std::string& l : lines) w = std::max(w, textW(l, size));
        const float bar = 0.0030f / g_aspect * 1.4f;
        const float W = std::max(0.13f, w + 2.f * padX + bar), H = 0.0125f + 0.0135f + lh * float(lines.size()) + 0.0105f;
        if (o.y < 0.f) o.y = target;
        o.y += (target - o.y) * 0.25f;
        const float in = std::min(1.f, float(t - o.at) / 220.f), out = std::min(1.f, float(o.until - t) / 300.f);
        const float a = std::min(in, out), slide = (1.f - in) * (1.f - in) * 0.05f;
        const float x = right - W + slide, y = o.y;

        for (int i = 2; i >= 1; --i)
            roundRect(x - 0.002f * i / g_aspect, y - 0.002f * i + 0.003f, W + 0.004f * i / g_aspect, H + 0.004f * i, 0.011f, fade(0x00000020, a));
        roundRect(x, y, W, H, 0.008f, fade(0x0A0A0AE6, a));
        roundRect(x, y + 0.007f, bar, H - 0.014f, bar * g_aspect / 2.f, fade(0xFFFFFFFF, a));  // trait blanc a gauche
        const float tx = x + bar + padX;
        menuText("L E O N I D A   V O I C E S", tx, y + 0.0105f, 0.0098f, fade(0x8A8A8AFF, a), 0, 3);
        for (size_t i = 0; i < lines.size(); ++i) menuText(lines[i], tx, y + 0.0245f + lh * float(i), size, fade(0xF4F4F4FF, a), 0, 3);
        // temps restant : un fil qui raccourcit
        const float left = std::clamp(float(o.until - t) / float(std::max<uint64_t>(1, o.until - o.at)), 0.f, 1.f);
        drawRect(tx, y + H - 0.0045f, (W - (tx - x) - padX) * left, 0.0011f, fade(0xFFFFFF55, a));
        target += H + 0.008f;
    }
}

// bandeau en haut au centre : point blanc qui bat + texte (+ niveau du micro)
void topPill(const std::string& text, float level, bool pulse) {
    updateAspect();
    const float size = 0.0150f, W = std::max(0.17f, textW(text, size, 0.5f) + 0.05f), H = level >= 0.f ? 0.046f : 0.034f;
    const float x = 0.5f - W / 2.f, y = 0.045f;
    roundRect(x - 0.002f / g_aspect, y - 0.002f + 0.003f, W + 0.004f / g_aspect, H + 0.004f, 0.019f, 0x00000024);
    roundRect(x, y, W, H, std::min(0.017f, H / 2.f), 0x0A0A0AE6);
    const float d = 0.0085f, ph = pulse ? 0.55f + 0.45f * std::sin(float(now() % 1000) / 1000.f * 6.2832f) : 1.f;
    const float tw = textW(text, size, 0.5f), sx = 0.5f - (tw + d / g_aspect + 0.008f) / 2.f;
    roundRect(sx, y + 0.0128f, d / g_aspect, d, d / 2.f, fade(0xFFFFFFFF, ph));
    menuText(text, sx + d / g_aspect + 0.008f, y + 0.0085f, size, 0xF4F4F4FF, 0, 3);
    if (level >= 0.f) {
        const float bw = W - 0.04f, bx = 0.5f - bw / 2.f, by = y + H - 0.0115f;
        roundRect(bx, by, bw, 0.0040f, 0.002f, 0x2C2C2CFF);
        roundRect(bx, by, bw * std::clamp(level, 0.f, 1.f), 0.0040f, 0.002f, 0xFFFFFFFF);
    }
}

// ---- Ecrire au PNJ (idee de ViceNET) : une case de texte en bas de l'ecran ----
std::string g_typed;           // UTF-8
std::vector<Ped> g_typeCands;  // gens a qui ecrire, du plus probable au moins probable
size_t g_typeSel = 0;
uint64_t g_typeAt = 0;

// Gens a portee, du plus en face au moins en face (le meme calcul que pour parler, plus loin).
std::vector<Ped> talkCandidates(float range) {
    const Ped p = me();
    const Vector3 pc = coords(p), cam = vh::invoke<Vector3>(id::GET_FINAL_RENDERED_CAM_COORD);
    float fx = pc.x - cam.x, fy = pc.y - cam.y, len = std::sqrt(fx * fx + fy * fy);
    if (len < 0.5f) {
        const Vector3 f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, p);
        fx = f.x, fy = f.y, len = std::sqrt(fx * fx + fy * fy);
    }
    if (len > 0.f) fx /= len, fy /= len;
    std::vector<std::pair<float, Ped>> l;
    for (const Ped& o : nearbyPeds(p)) {
        if (!alive(o) || !vh::invoke<bool>(id::IS_PED_HUMAN, o) || vh::invoke<bool>(id::IS_PED_A_PLAYER, o)) continue;
        const Vector3 oc = coords(o);
        const float dx = oc.x - pc.x, dy = oc.y - pc.y, d = std::sqrt(dx * dx + dy * dy);
        if (d > range || d < 0.1f) continue;
        const float cosA = (dx * fx + dy * fy) / d;
        float score = d * (2.f - cosA);
        if (o == g_talkTo) score *= 0.6f;
        l.push_back({score, o});
    }
    std::sort(l.begin(), l.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::vector<Ped> out;
    for (auto& [sc, o] : l)
        if (out.size() < 6) out.push_back(o);
    return out;
}

void setTyping(bool on) {
    g_typing = on;
    g_typingNow = on;
}

void openTyping() {
    if (!C.enabled) return;
    if (C.keyGemini.empty() && (C.keyGroq.empty() || voiceMode() != 2))
        return status(fmt(T3("Add your API key in the menu (%s)", "Ajoute ta cl\xC3\xA9 API dans le menu (%s)", "Men\xC3\xBC" "den API anahtar\xC4\xB1n\xC4\xB1 ekle (%s)"), menuKeys().c_str()), 6000);
    g_typeCands = talkCandidates(14.f);
    if (g_typeCands.empty()) return status(T3("Nobody around to type to", "Personne \xC3\xA0 qui \xC3\xA9" "crire autour de toi", "Etrafta yazacak kimse yok"));
    g_typeSel = 0, g_typed.clear(), g_typeAt = now();
    setTyping(true);
}

void sendTyped() {
    std::string text = g_typed;
    while (!text.empty() && text.back() == ' ') text.pop_back();
    while (!text.empty() && text.front() == ' ') text.erase(0, 1);
    if (text.empty()) return setTyping(false);
    const Ped t = g_typeSel < g_typeCands.size() ? g_typeCands[g_typeSel] : Ped{};
    if (!alive(t)) return status(T3("They are gone", "La personne est partie", "Gitti bile")), setTyping(false);
    if (voiceMode() == 2 && (g_waiting || speechPending())) interruptSpeech();
    if (g_waiting) return status(T3("Wait for the answer...", "Attends sa r\xC3\xA9ponse...", "Cevab\xC4\xB1n\xC4\xB1 bekle..."));
    setTyping(false);
    Npc& n = meet(t);
    faceAndListen(n);
    g_talkTo = t;
    g_talkSince = now();
    sendTurn(n, nullptr, text, false);
}

void typingKey(DWORD k, wchar_t ch) {
    if (k == VK_ESCAPE) return setTyping(false);
    if (k == VK_RETURN) return sendTyped();
    if (k == VK_BACK) {
        while (!g_typed.empty() && (uint8_t(g_typed.back()) & 0xC0) == 0x80) g_typed.pop_back();  // octets de suite UTF-8
        if (!g_typed.empty()) g_typed.pop_back();
        return;
    }
    if ((k == VK_LEFT || k == VK_RIGHT || k == VK_TAB) && !g_typeCands.empty()) {
        g_typeSel = (g_typeSel + (k == VK_LEFT ? g_typeCands.size() - 1 : 1)) % g_typeCands.size();
        return;
    }
    if (!ch || g_typed.size() > 240) return;
    const unsigned c = ch;
    if (c < 0x80) g_typed += char(c);
    else if (c < 0x800) g_typed += char(0xC0 | (c >> 6)), g_typed += char(0x80 | (c & 0x3F));
    else g_typed += char(0xE0 | (c >> 12)), g_typed += char(0x80 | ((c >> 6) & 0x3F)), g_typed += char(0x80 | (c & 0x3F));
}

void drawTyping() {
    if (!g_typing) return;
    blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
    // la personne choisie est partie : la suivante
    while (g_typeSel < g_typeCands.size() && !alive(g_typeCands[g_typeSel])) g_typeCands.erase(g_typeCands.begin() + long(g_typeSel));
    if (g_typeCands.empty()) return status(T3("They are gone", "La personne est partie", "Gitti bile")), setTyping(false);
    if (g_typeSel >= g_typeCands.size()) g_typeSel = 0;
    const Npc* n = findNpc(g_typeCands[g_typeSel]);
    const std::string who = n ? n->name : std::string(vh::invoke<bool>(id::IS_PED_MALE, g_typeCands[g_typeSel]) ? T3("this man", "cet homme", "bu adam") : T3("this woman", "cette femme", "bu kad\xC4\xB1n"));
    const float W = 0.42f, H = 0.088f, x = 0.5f - W / 2.f, y = 0.80f;
    updateAspect();
    roundRect(x, y, W, H, 0.010f, 0x0B0B0BEE);
    roundRect(x, y, 0.0032f / g_aspect * 1.6f, H, 0.0016f, kAccent);
    std::string title = T3("Type to ", "\xC3\x89" "crire \xC3\xA0 ", "Yaz: ") + who;
    if (g_typeCands.size() > 1) title += fmt("   \xE2\x86\x90 %zu/%zu \xE2\x86\x92", g_typeSel + 1, g_typeCands.size());
    menuText(title, x + 0.012f, y + 0.008f, 0.0125f, kAccent, 0, 4);
    std::string shown = g_typed;
    while (textW(shown, 0.0175f) > W - 0.03f && !shown.empty()) {  // trop long : on montre la fin
        shown.erase(0, 1);
        while (!shown.empty() && (uint8_t(shown.front()) & 0xC0) == 0x80) shown.erase(0, 1);
    }
    if ((now() - g_typeAt) / 500 % 2 == 0) shown += "|";
    menuText(shown.empty() && (now() - g_typeAt) / 500 % 2 ? "..." : shown, x + 0.012f, y + 0.032f, 0.0175f, kText, 0, 0);
    menuText(T3("Enter send   \xC2\xB7   Esc cancel   \xC2\xB7   \xE2\x86\x90/\xE2\x86\x92 someone else",
                "Entr\xC3\xA9" "e envoyer   \xC2\xB7   \xC3\x89" "chap annuler   \xC2\xB7   \xE2\x86\x90/\xE2\x86\x92 autre personne",
                "Enter g\xC3\xB6nder   \xC2\xB7   Esc iptal   \xC2\xB7   \xE2\x86\x90/\xE2\x86\x92 ba\xC5\x9Fka biri"),
             x + 0.012f, y + H - 0.022f, 0.0105f, kGrey, 0, 0);
}

void onKey(DWORD key, WORD, BYTE scan, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (key >= 0xC3 && key <= 0xDA) return;  // VK_GAMEPAD_* : la manette est lue par padTick
    wchar_t ch = 0;
    const bool typing = g_typingNow.load();
    if (typing && !isUpNow) {  // le caractere selon la disposition du clavier (AZERTY, accents)
        BYTE st[256] = {};
        for (int k : {VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU})
            st[k] = (GetAsyncKeyState(k) & 0x8000) ? 0x80 : 0;
        st[VK_CAPITAL] = BYTE(GetKeyState(VK_CAPITAL) & 1);
        wchar_t buf[8] = {};
        const HKL kl = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
        const int got = ToUnicodeEx(UINT(key), UINT(scan), st, buf, 8, 0, kl);
        if (got >= 1 && buf[got - 1] >= 32) ch = buf[got - 1];
    }
    std::lock_guard<std::mutex> l(g_keysM);
    if (g_keys.size() >= 32) return;
    if (isUpNow) g_keys.push_back({key, false, 0});
    else if (!wasDownBefore || typing) g_keys.push_back({key, true, ch});
}

void handleKeys() {
    std::deque<KeyEv> keys;
    {
        std::lock_guard<std::mutex> l(g_keysM);
        keys.swap(g_keys);
    }
    for (const KeyEv& ev : keys) {
        const DWORD k = ev.key;
        const bool down = ev.down;
        if (!ev.pad && down) g_lastPad = false;
        if (g_waitKey) {  // reglage d'une touche du clavier
            if (!down) continue;
            if (ev.pad && k != VK_ESCAPE) continue;
            g_waitKey = false;
            if (ev.pad || k == VK_ESCAPE) continue;
            int* const slots[3] = {&C.talkKey, &C.typeKey, &C.menuKey};
            bool clash = false;
            for (int i = 0; i < 3; ++i) clash |= i != g_waitWhich && *slots[i] == int(k);
            int* const slot = slots[std::clamp(g_waitWhich, 0, 2)];
            if (clash) {
                status(T3("Already used for something else", "D\xC3\xA9j\xC3\xA0 utilis\xC3\xA9" "e pour autre chose", "Bu zaten ba\xC5\x9Fka bir \xC5\x9F" "eye atanm\xC4\xB1\xC5\x9F"));
                continue;
            }
            *slot = int(k);
            saveConfig();
            continue;
        }
        if (g_padWait.which) {  // reglage d'un bouton de manette : Echap annule
            if (down && !ev.pad && k == VK_ESCAPE) g_padWait = {};
            continue;
        }
        if (k == kKeyPadTalk) {
            if (down && !g_menuOpen && !g_typing) startTalk();
            else if (!down) finishTalk();
            continue;
        }
        if (g_typing) {
            if (down) typingKey(k, ev.ch);
            continue;
        }
        if (int(k) == C.typeKey && !g_menuOpen && down && !g_recording) {
            openTyping();
            continue;
        }
        if (int(k) == C.talkKey && !g_menuOpen) {
            if (down) startTalk();
            else finishTalk();
            continue;
        }
        if (!down) continue;
        if (int(k) == C.menuKey || k == kKeyPadMenu) {
            g_menuOpen = !g_menuOpen;
            if (g_menuOpen) refreshDevices(), g_menuAt = now(), g_selY = -1.f;
            continue;
        }
        if (!g_menuOpen) continue;
        std::vector<Row> r = rows();
        const int n = int(r.size());
        g_sel = std::clamp(g_sel, 0, n - 1);
        if (k == VK_UP || k == VK_DOWN) {
            const int step = k == VK_UP ? n - 1 : 1;
            do g_sel = (g_sel + step) % n;
            while (r[size_t(g_sel)].header);
        } else if ((k == VK_LEFT || k == VK_RIGHT) && r[size_t(g_sel)].act) r[size_t(g_sel)].act(k == VK_RIGHT ? 1 : -1);
        else if (k == VK_RETURN && r[size_t(g_sel)].act) r[size_t(g_sel)].act(0);
        else if (k == VK_DELETE && r[size_t(g_sel)].clearable && r[size_t(g_sel)].act) r[size_t(g_sel)].act(2);
        else if (k == VK_BACK || k == VK_ESCAPE) g_menuOpen = false;
    }
}

void updateMicTest() {
    if (g_micTest == MicTest::Recording) {
        g_micPeak = std::max(g_micPeak, g_cap.level());
        if (now() - g_micTestAt > 3000) {
            std::vector<int16_t> pcm = g_cap.stop();
            logf("test du micro : %.1f s, crete %.3f%s", double(pcm.size()) / 16000.0, g_micPeak,
                 g_cap.error().empty() ? "" : (" (" + g_cap.error() + ")").c_str());
            if (!g_cap.error().empty()) {
                status("Micro : " + g_cap.error(), 6000), g_micTest = MicTest::Off;
                return;
            }
            status(g_micPeak < 0.01f ? std::string(T3("No sound: check the chosen mic", "Aucun son capt\xC3\xA9 : v\xC3\xA9rifie le micro choisi",
                                                      "Ses gelmiyor: se\xC3\xA7ili mikrofonu kontrol et"))
                                     : fmt(T3("Mic OK (level %d%%), playing back...", "Micro OK (niveau %d %%), r\xC3\xA9\xC3\xA9" "coute...",
                                              "Mikrofon tamam (seviye %%%d), dinletiyorum..."), int(g_micPeak * 100)),
                   5000);
            post([pcm] { g_player.play(pcm, 16000, float(C.volume) / 100.f); });
            g_micTest = MicTest::Playing;
            g_micTestAt = now();
        }
    } else if (g_micTest == MicTest::Playing && now() - g_micTestAt > 3500) {
        g_micTest = MicTest::Off;
    }
}

void drawRecording() {
    if (!g_recording) return;
    const Npc* n = findNpc(g_talkTo);
    const std::string who = n ? n->name : "?";
    topPill(fmt(T3("Talking to %s", "Tu parles \xC3\xA0 %s", "%s ile konu\xC5\x9Fuyorsun"), who.c_str()), std::min(1.f, g_cap.level() * 3.f), true);
}

void drawThinking() {
    if (!g_waiting || g_recording) return;
    const Npc* n = findNpc(g_talkTo);
    std::string s = n ? fmt(T3("%s is thinking", "%s r\xC3\xA9" "fl\xC3\xA9" "chit", "%s d\xC3\xBC\xC5\x9F\xC3\xBCn\xC3\xBCyor"), n->name.c_str())
                      : std::string(T3("Thinking", "R\xC3\xA9" "flexion", "D\xC3\xBC\xC5\x9F\xC3\xBCn\xC3\xBCyor"));
    const int dots = int(now() / 350 % 4);
    for (int i = 0; i < 3; ++i) s += i < dots ? "." : " ";
    topPill(s, -1.f, true);
}

// ---------------------------------------------------------------------------------------------------------------
// Fibre principale
// ---------------------------------------------------------------------------------------------------------------
// ---------------------------------------------------------------------------------------------------------------
// Voix dans l'espace : les oreilles sont a la tete du joueur, tournees comme la camera (ce qui est a gauche de l'ecran
// s'entend a gauche) ; chaque PNJ parle depuis sa bouche. Angles de camera : la methode du mode zombie.
// ---------------------------------------------------------------------------------------------------------------
int g_rotDeg = -1;  // angles de la camera : -1 inconnu, 0 radians, 1 degres

float angleGap(float a, float b) {
    float d = std::fmod(std::fabs(a - b), 6.2831853f);
    return d > 3.14159265f ? 6.2831853f - d : d;
}

// Force de la voix d'un PNJ qui parle (le ton lui-meme vient de Qwen, qui recoit l'humeur) :
// - crie (plus fort, porte 2x plus loin) : en colere, apeure, en combat, en fuite, ou loin du joueur (> 14 m) ;
// - chuchote (moins fort, porte 3x moins loin) : cache, ou le joueur accroupi tout pres.
void voiceSituation(Npc& n, const Ped& me, float d, float& gain, float& range, const char*& tone) {
    const bool loud = n.mood == "angry" || n.mood == "scared" || n.foe.valid() || n.aggro || n.copHunter ||
                      vh::invoke<bool>(id::IS_PED_FLEEING, n.ped) || d > 14.f;
    const bool quiet = !loud && (n.chain == Npc::Chain::Hide || (d < 8.f && vh::invoke<bool>(id::IS_PED_DUCKING, me)));
    if (loud) gain = 1.35f, range = 2.f, tone = "crie";
    else if (quiet) gain = 0.6f, range = 0.35f, tone = "chuchote";
}

uint32_t hashOrName(const std::wstring& w) {
    if (w.empty()) return 0;
    if (w.size() > 2 && w[0] == L'0' && (w[1] == L'x' || w[1] == L'X')) return uint32_t(std::wcstoul(w.c_str() + 2, nullptr, 16));
    return joaat(narrow(w).c_str());
}

// Visage seul. Ne jamais declencher une replique audio pour faire bouger la bouche.
void lipsAll() {
    if (!C.gameLips || g_paused) return;
    static const uint32_t customDict = hashOrName(iniStr(L"lips", L"dict"));
    static const uint32_t customAnim = hashOrName(iniStr(L"lips", L"anim"));
    static const bool custom = customDict && customAnim;
    static const uint32_t dict = custom ? customDict : joaat("face@face_human@gen_male@moods@layering");
    static const uint32_t open = joaat("gm_mouthopen_and_close_01");
    static const uint32_t close = joaat("gm_mouthclose_and_open_01_m");
    static uint64_t requested = 0;
    const uint64_t t = now();
    for (Npc& n : g_npcs) {
        if (!exists(n.ped) || storyCharacter(n.ped)) continue;
        const auto tag = audioKey(n.ped);
        if (!g_player.speaking(tag)) {
            n.nextLips = 0;
            n.lipWas = false;
            continue;
        }
        if (!n.lipWas) {
            n.lipWas = true;
            apuTrace::mark(tag);
            if (safe<bool>(id::IS_AMBIENT_SPEECH_PLAYING, n.ped))
                safe<void>(id::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, n.ped, 0);
        }
        if (!custom && lips::playLine(n.ped, tag, n.lastFaceLine)) continue;
        if (t < n.nextLips) continue;
        if (!safe<bool>(id::HAS_ANIM_DICT_LOADED, dict)) {
            if (!requested || t - requested >= 1000) {
                requested = t;
                safe<void>(id::REQUEST_ANIM_DICT, dict);
                logf("levres silencieuses : demande dictionnaire %08X", dict);
            }
            continue;
        }
        if (!g_player.voiced(tag)) continue;
        const auto clip = custom ? customAnim : n.lipAlternate ? close : open;
        safe<void>(id::PLAY_FACIAL_ANIM, n.ped, clip, dict);
        logf("levres silencieuses : animation %08X demandee, dictionnaire %08X charge", clip, dict);
        n.nextLips = t + (custom ? 900 : n.lipAlternate ? 1760 : 1540);
        n.lipAlternate = !n.lipAlternate;
    }
}

void updateVoices3d() {
    if (!C.spatial) return;
    const Ped p = me();
    if (!exists(p)) return;
    const Vector3 cp = vh::invoke<Vector3>(id::GET_FINAL_RENDERED_CAM_COORD);
    const Vector3 cr = vh::invoke<Vector3>(id::GET_FINAL_RENDERED_CAM_ROT, 2);
    const Vector3 pc = coords(p);
    // unite des angles : deduite une fois en comparant a la direction camera -> joueur (3e personne)
    float camToMe = 0.f;
    bool haveRef = false;
    const float dx = pc.x - cp.x, dy = pc.y - cp.y;
    if (dx * dx + dy * dy > 1.f) camToMe = std::atan2(-dx, dy), haveRef = true;
    if (g_rotDeg < 0) {
        if (std::fabs(cr.x) > 3.3f || std::fabs(cr.z) > 3.3f) g_rotDeg = 1;
        else if (haveRef) {
            const float eRad = angleGap(cr.z, camToMe), eDeg = angleGap(cr.z * 0.01745329f, camToMe);
            if (eRad < 0.6f && eDeg > 1.2f) g_rotDeg = 0;
            else if (eDeg < 0.6f && eRad > 1.2f) g_rotDeg = 1;
        }
        if (g_rotDeg >= 0) logf("camera : angles en %s", g_rotDeg ? "degres" : "radians");
    }
    float yaw = camToMe, pitch = 0.f;
    if (g_rotDeg >= 0) {
        const float k = g_rotDeg ? 0.01745329f : 1.f;
        yaw = cr.z * k, pitch = cr.x * k;
    } else if (!haveRef) {
        return;
    }
    const float f[3] = {-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
    const float r[3] = {std::cos(yaw), std::sin(yaw), 0.f};
    const float u[3] = {r[1] * f[2], -r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    g_player.setListener(pc.x, pc.y, pc.z + 0.6f, f[0], f[1], f[2], u[0], u[1], u[2]);
    const uint64_t t = now();
    static uint64_t last = t;
    const float k = std::min(1.f, float(t - last) / 1000.f * 6.f);  // lissage (~170 ms) : pas de saut de volume
    last = t;
    for (Npc& n : g_npcs) {
        if (!exists(n.ped)) continue;
        const Vector3 c = coords(n.ped);
        const uint64_t tag = audioKey(n.ped);
        const bool talking = g_player.speaking(tag);
        float gain = 1.f, range = 1.f;
        const char* tone = "normal";
        if (talking) voiceSituation(n, p, dist(pc, c), gain, range, tone);
        if (talking && !n.wasSpeaking) {  // debut de replique : de quoi verifier en jeu
            n.vGain = gain, n.vRange = range;  // pas de lissage au premier mot
            logf("voix de %s : %.0f m, %s, humeur %s", n.name.c_str(), dist(pc, c), tone, n.mood.c_str());
        }
        n.wasSpeaking = talking;
        n.vGain += (gain - n.vGain) * k, n.vRange += (range - n.vRange) * k;
        g_player.setSource(tag, c.x, c.y, c.z + 0.6f, n.vGain, n.vRange);  // a hauteur de bouche
    }
    g_player.update();
}

void mainFiber() {
    logf("fibre principale demarree (ViceHook %06X, jeu %u)", getHookVersion(), getGameVersion());
    prepareCommonVoices();
    while (true) {
        ensureWorker();
        apuTrace::tick();
        if (C.gameLips) lips::prepare();
        padTick();
        handleKeys();
        {
            std::deque<std::function<void()>> back;
            {
                std::lock_guard<std::mutex> l(g_backM);
                back.swap(g_back);
            }
            for (auto& f : back) f();
        }
        if (g_recording && now() - g_talkSince > 20000) finishTalk();  // 20 s au plus
        if (g_recording) {  // le PNJ reste tourne vers nous pendant qu'on parle
            if (Npc* n = findNpc(g_talkTo); n && !exists(n->ped)) g_recording = false, g_cap.stop();
        }
        pauseTick();
        updateMicTest();
        svcTick();
        pumpSpeech();
        updateNpcs();
        updateVoices3d();
        lipsAll();
        hushTick(speechPending());
        eventsTick();
        remarkTick();
        moreTick();
        updateBodies();
        drawSubtitle();
        drawToasts();
        drawRecording();
        drawThinking();
        drawTyping();
        if (g_menuOpen) {
            drawMenu();
            blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
        }
        scriptWait(0);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(module, path, MAX_PATH);
        g_dir = path;
        g_dir.resize(g_dir.find_last_of(L"\\/"));
        g_log = _wfsopen((g_dir + L"\\LeonidaVoices.log").c_str(), L"w", _SH_DENYNO);
        logf("LeonidaVoices 1.3.1 charge depuis %ls", g_dir.c_str());
        loadConfig();
        loadContacts();
        loadData();
        loadVoiceIds();
        g_quit = false;
        g_lastTick = now();
        refreshDevices();  // traite des que la fibre lance le thread de travail
        scriptRegister(module, mainFiber);
        scriptRegister(module, actionFiber);
        scriptRegister(module, animFiber);
        scriptRegister(module, longFiber1);
        scriptRegister(module, longFiber2);
        scriptRegister(module, longFiber3);
        g_onVoicePcm = &lips::onVoice;
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH) {
        // Ici, plus aucun thread du mod ne tourne (ils tiennent une reference sur le module). Fin du processus :
        // on ne touche a rien.
        if (!reserved) {
            keyboardHandlerUnregister(onKey);
            if (g_log) fclose(g_log), g_log = nullptr;
        }
    }
    return TRUE;
}
