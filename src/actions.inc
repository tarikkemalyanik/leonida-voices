// ---------------------------------------------------------------------------------------------------------------
// Actions des PNJ. Les actions simples sont des taches du jeu lancees tout de suite ; les enchainements (voler une
// voiture, chauffeur, racket...) avancent dans updateNpcs() ; ce qui doit attendre le jeu (armes, argent, renforts)
// passe par la fibre d'actions (gameJob). Reglages des taches : ceux de Kerosene (npc.cpp, autodrive.cpp), testes en jeu.
// ---------------------------------------------------------------------------------------------------------------
std::deque<std::function<void()>> g_gameJobs;  // executees dans actionFiber (peuvent attendre avec WAIT)
void gameJob(std::function<void()> f) { g_gameJobs.push_back(std::move(f)); }
// Taches longues (police, arrestation, tenue) : leurs propres fibres, pour ne pas bloquer l'argent, les armes et les
// autres actions pendant qu'elles attendent (la police attendait 90 s sur place et retardait tout le reste).
std::deque<std::function<void()>> g_longJobs;
void longJob(std::function<void()> f) { g_longJobs.push_back(std::move(f)); }
void longLoop() {
    while (true) {
        if (!g_longJobs.empty()) {
            std::function<void()> job = std::move(g_longJobs.front());
            g_longJobs.pop_front();
            job();
        }
        WAIT(0);
    }
}
void longFiber1() { longLoop(); }
void longFiber2() { longLoop(); }
void longFiber3() { longLoop(); }

constexpr uint32_t kDefaultPistol = 0x5875B5DCu;  // Klose K17, un vrai pistolet du jeu (boutique du mode zombie)
constexpr int kCalmStyle = 786603, kFastStyle = 786468, kWildStyle = 1074528293 | 256 | 512 | 2097152;

Vector3 vec(float x, float y, float z) {
    Vector3 v;
    v.x = x, v.y = y, v.z = z;
    return v;
}
float flat(Vector3 a, Vector3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }
void callCops(const Ped& caller, const Ped& suspect);
bool downed(const Ped& p);
// Arreter un PNJ. TASK_ARREST_PED ne marche que contre le joueur (les scripts du jeu ne l'utilisent que sur lui, vu avec
// SixNG) : pour un PNJ, on fait comme les missions du jeu. L'agent court vers lui, le suspect leve les mains, puis
// l'agent lui passe les menottes (CUFF_PED). Arme ou en train de se battre : l'agent le neutralise.
void arrestJob(Ped cop, Ped suspect, std::string copName) {
    longJob([cop, suspect, copName] {
        if (!exists(cop) || !exists(suspect) || downed(suspect)) return;
        const Ped p = me();
        if (suspect == p) {  // le joueur : la vraie arrestation du jeu (reglages repris des scripts)
            vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, cop, FALSE);
            vh::invoke<void>(id::SET_PED_CONFIG_FLAG, cop, 146, TRUE);
            return vh::invoke<void>(id::TASK_ARREST_PED, cop, p);
        }
        if (vh::invoke<bool>(id::IS_PED_ARMED, suspect, 6) || vh::invoke<bool>(id::IS_PED_SHOOTING, suspect)) {
            logf("arrestation : le suspect est arme, %s le neutralise", copName.c_str());
            return vh::invoke<void>(id::TASK_COMBAT_PED, cop, suspect, 0u, 0, 0, 0);
        }
        vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, cop, TRUE);
        vh::invoke<void>(id::CLEAR_PED_TASKS, cop, FALSE, FALSE);
        vh::invoke<void>(id::TASK_GO_TO_ENTITY, cop, suspect, 20000, 1.4f, 2.0f);
        // le suspect s'arrete et leve les mains face a l'agent
        vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, suspect, TRUE);
        vh::invoke<void>(id::CLEAR_PED_TASKS, suspect, FALSE, FALSE);
        vh::invoke<void>(id::TASK_HANDS_UP, suspect, 25000, cop, -1, 0);
        const uint64_t until = now() + 20000;
        while (now() < until && exists(cop) && exists(suspect) && alive(cop) && !downed(suspect) && dist(coords(cop), coords(suspect)) > 1.7f) WAIT(100);
        if (!exists(cop) || !exists(suspect) || !alive(cop) || downed(suspect)) return;
        if (dist(coords(cop), coords(suspect)) > 3.f) {
            vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, suspect, FALSE);
            return logf("arrestation : %s n'arrive pas jusqu'au suspect", copName.c_str());
        }
        vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, cop, suspect, 3000, 0.f, 0.f, 0.f);
        WAIT(800);
        vh::invoke<void>(id::SET_PED_CONFIG_FLAG, suspect, 237, TRUE);  // comme le script du jeu avant les menottes
        vh::invoke<void>(id::CLEAR_PED_TASKS, suspect, FALSE, FALSE);
        safe<void>(id::CUFF_PED, suspect);
        WAIT(1500);
        const bool cuffed = safe<bool>(id::IS_PED_CUFFED, suspect);
        logf("arrestation : %s %s", copName.c_str(), cuffed ? "a passe les menottes au suspect" : "a arrete le suspect (le jeu ne confirme pas les menottes)");
        status(fmt(T3("%s arrested the suspect", "%s a arr\xC3\xAAt\xC3\xA9 le suspect", "%s \xC5\x9F\xC3\xBCpheliyi tutuklad\xC4\xB1"), copName.c_str()), 5000);
        vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, cop, FALSE);
    });
}
bool g_actFailed = false;  // la derniere action n'a pas pu se faire (cible introuvable...)
Ped nearTarget(int idx) { return idx >= 1 && idx <= int(g_near.size()) ? g_near[size_t(idx - 1)] : Ped{}; }

// Point GPS de la carte (verifie par Kerosene, autodrive.cpp).
bool waypoint(Vector3* out) {
    if (!vh::invoke<bool>(id::IS_WAYPOINT_ACTIVE)) return false;
    *out = vh::invoke<Vector3>(id::GET_WAYPOINT_COORDS);
    return std::isfinite(out->x) && std::isfinite(out->y);
}

// Le noeud de route le plus proche (une tache de conduite ne sait aller que sur la route ; le GPS n'a souvent pas de z).
Vector3 roadNear(Vector3 at, float altZ) {
    Vector3 best = at;
    float bestD = 400.f;
    for (float z : {at.z, altZ}) {
        alignas(16) float pos[8] = {};
        alignas(16) float hdg[4] = {};
        if (!vh::invoke<bool>(id::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING, vec(at.x, at.y, z), reinterpret_cast<uint64_t>(pos),
                              reinterpret_cast<uint64_t>(hdg), 1, 3.0f, FALSE))
            continue;
        if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2])) continue;
        const Vector3 node = vec(pos[0], pos[1], pos[2]);
        const float d = flat(node, at);
        if (d < bestD) bestD = d, best = node;
    }
    return best;
}

std::string simplify(std::string t) {
    std::string o;
    for (size_t i = 0; i < t.size(); ++i) {
        unsigned char c = (unsigned char)t[i];
        if (c == 0xC3 && i + 1 < t.size()) {  // lettres accentuees les plus courantes -> sans accent
            const unsigned char d = (unsigned char)t[++i];
            c = d >= 0xA0 && d <= 0xA5 ? 'a' : d == 0xA7 ? 'c' : d >= 0xA8 && d <= 0xAB ? 'e' : d >= 0xAC && d <= 0xAF ? 'i'
              : d >= 0xB2 && d <= 0xB6 ? 'o' : d >= 0xB9 && d <= 0xBC ? 'u' : d >= 0x80 && d <= 0x85 ? 'a' : ' ';
        }
        o += char(c >= 'A' && c <= 'Z' ? c + 32 : (isalnum(c) ? c : ' '));
    }
    return o;
}

// Quartier connu le plus proche du nom dit (noms portugais du jeu + quelques equivalents francais / anglais).
bool districtCoords(const std::string& said, Vector3* out) {
    static const char* syn[][2] = {{"aeroport", "aeroporto"}, {"airport", "aeroporto"}, {"marais", "pantano"}, {"swamp", "pantano"},
                                   {"centre", "centro"}, {"downtown", "centro"}, {"chantier", "estaleiro"}, {"shipyard", "estaleiro"},
                                   {"sud", "lado sul"}, {"south side", "lado sul"}, {"sable", "areias"}, {"sands", "areias"},
                                   {"havana", "little cuba"}, {"cuba", "little cuba"}, {"plage", "beach"}};
    std::string q = " " + simplify(said) + " ";
    for (const auto& sy : syn)
        if (q.find(sy[0]) != std::string::npos) q += std::string(" ") + sy[1] + " ";
    const Vector3 pc = coords(me());
    std::string bestName;
    size_t bestScore = 0;
    for (const District& d : g_districts) {
        const std::string name = simplify(d.name);
        size_t score = 0;
        std::string word;
        for (char c : name + " ") {
            if (c == ' ') {
                if (word.size() >= 3 && q.find(" " + word + " ") != std::string::npos) score += word.size();
                word.clear();
            } else {
                word += c;
            }
        }
        if (score > bestScore) bestScore = score, bestName = d.name;
    }
    if (!bestScore) return false;
    float best = 1e12f;
    for (const District& d : g_districts)  // le point de ce quartier le plus proche du joueur
        if (d.name == bestName) {
            const float dd = (d.x - pc.x) * (d.x - pc.x) + (d.y - pc.y) * (d.y - pc.y);
            if (dd < best) best = dd, *out = vec(d.x, d.y, pc.z);
        }
    logf("destination \"%s\" -> quartier %s", said.c_str(), bestName.c_str());
    return true;
}

// Destination demandee : "waypoint"/GPS (ou rien dit) -> point GPS ; sinon un quartier connu.
bool placeCoords(const std::string& place, Vector3* out, bool* isWaypoint) {
    const std::string q = simplify(place);
    *isWaypoint = false;
    const bool wantGps = q.find("waypoint") != std::string::npos || q.find("gps") != std::string::npos ||
                         q.find("point") != std::string::npos || q.find("marker") != std::string::npos || q.find("map") != std::string::npos;
    if ((wantGps || place.empty()) && waypoint(out)) return *isWaypoint = true, true;
    if (!place.empty() && districtCoords(place, out)) return true;
    if (waypoint(out)) return *isWaypoint = true, true;
    return false;
}

bool isDriverOf(const Ped& p, const Vehicle& v) { return v.valid() && exists(v) && seatPed(v, -1) == p; }

void driveTo(const Ped& ped, const Vehicle& v, Vector3 dest, bool fast, bool slow = false) {
    const Vector3 road = roadNear(dest, coords(v).z);
    const float speed = fast ? 32.f : slow ? 10.f : 16.f;
    const int style = fast ? kFastStyle : kCalmStyle;
    vh::invoke<void>(id::TASK_VEHICLE_DRIVE_TO_COORD, ped, v, road, speed, 1, 0u, style, 7.5f, -1.f);
    vh::invoke<void>(id::SET_DRIVE_TASK_DRIVING_STYLE, ped, uint32_t(style));
    vh::invoke<void>(id::SET_DRIVE_TASK_CRUISE_SPEED, ped, speed);
}

void enterVehicle(const Ped& ped, const Vehicle& v, int seat, bool run, bool jack = false) {
    vh::invoke<void>(id::TASK_ENTER_VEHICLE, ped, v, 20000, seat, run ? 2.0f : 1.0f, jack ? 9 : 1);
}

int freePassengerSeat(const Vehicle& v) {
    const int maxP = vh::invoke<int>(id::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS, v);
    for (int s = 0; s < maxP; ++s)
        if (vh::invoke<bool>(id::IS_VEHICLE_SEAT_FREE, v, s)) return s;
    return -2;
}

bool isDriving(const Npc& n) { return inVehicle(n.ped) && isDriverOf(n.ped, vehicleOf(n.ped)); }

Vector3 followOffset(const Npc& n);  // more.inc : formation du groupe
float followSpeed(const Npc& n);
void startFollow(Npc& n) {
    if (inVehicle(n.ped)) {  // en voiture : updateNpcs le fait descendre (ou le garde assis si le joueur est dedans)
        n.nextFollow = now();
        return;
    }
    vh::invoke<void>(id::CLEAR_PED_TASKS, n.ped, FALSE, FALSE);
    vh::invoke<void>(id::TASK_FOLLOW_TO_OFFSET_OF_ENTITY, n.ped, me(), followOffset(n), followSpeed(n), -1, 2.0f, TRUE, FALSE, FALSE, FALSE, FALSE);
    vh::invoke<void>(id::SET_PED_KEEP_TASK, n.ped, TRUE);
    n.nextFollow = now() + 4000;
}

// Animation sur place. S'il suivait le joueur, il la joue 10 s puis reprend le suivi.
bool playScenario(Npc& n, const char* act) {
    for (const Emote& e : emotes()) {
        if (strcmp(e.act, act) != 0) continue;
        const bool follows = n.mode == Mode::Following || n.mode == Mode::Bodyguard;
        if (follows && inVehicle(n.ped)) return logf("animation %s ignoree : en voiture avec le joueur", act), true;
        // les variantes dans un ordre au hasard, puis le plus proche si le jeu refuse tout (une danse pour le twerk...)
        std::vector<uint32_t> tries;
        for (const char* s : e.scenarios) tries.push_back(scenHash(s));
        for (size_t i = tries.size(); i > 1; --i) std::swap(tries[i - 1], tries[size_t(irand(0, int(i) - 1))]);
        const std::string an = act;
        const char* closest = an.find("dance") != std::string::npos || an == "twerk" || an == "flirt" ? "dance"
                           : an == "burpees" || an == "curls" || an == "deadlift" || an == "stretch" ? "stretch"
                           : an == "get_high" || an == "stoned" ? "smoke" : nullptr;
        if (an == "twerk" || an == "flirt" || an == "dance_latin" || an == "dance_drunk" || an == "dance_sexy")  // danses sexy qui existent pour les deux
            for (uint32_t h : {0xEF048FFDu, 0xD5B73992u, 0x777E1C7Eu, 0x1A2F6C3Cu, 0x92CC5281u, 0x07A03705u, 0x05FC4868u})
                if (std::find(tries.begin(), tries.end(), h) == tries.end()) tries.push_back(h);
        for (const char* back : {closest, closest && strcmp(closest, "dance") == 0 ? "dance_rock" : nullptr, "cheer"}) {
            if (!back || an == back || (strcmp(back, "cheer") == 0 && !closest)) continue;
            for (const Emote& b : emotes())
                if (strcmp(b.act, back) == 0)
                    for (const char* s : b.scenarios)
                        if (std::find(tries.begin(), tries.end(), scenHash(s)) == tries.end()) tries.push_back(scenHash(s));
        }
        // le jeu n'a pas toutes les animations pour les deux sexes (twerk : femmes seulement) : celles qui n'existent pas pour
        // lui ne feraient rien, il prend la plus proche qui existe
        std::vector<uint32_t> fit;
        for (uint32_t h : tries)
            if (scenFits(h, n.male)) fit.push_back(h);
        if (!fit.empty() && !scenFits(tries.front(), n.male))
            logf("animation %s : pas d'animation %s dans le jeu, %s fait la plus proche", act, n.male ? "d'homme" : "de femme", n.name.c_str());
        if (!fit.empty()) tries.swap(fit);
        if (inVehicle(n.ped)) vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, n.ped, 0, 0);
        else vh::invoke<void>(id::CLEAR_PED_TASKS, n.ped, TRUE, FALSE);  // comme Kerosene : tout de suite
        vh::invoke<void>(id::TASK_START_SCENARIO_IN_PLACE_HASH, n.ped, tries.front(), -1, TRUE, 0u, -1.0f, FALSE);
        n.chain = Npc::Chain::None;
        n.pose = 0;
        if (follows) n.emoteUntil = now() + 10000;
        else n.mode = Mode::Scenario;
        n.scenAct = act, n.scenTry.assign(tries.begin() + 1, tries.end()), n.scenCheck = now() + (inVehicle(n.ped) ? 6000 : 3000);
        logf("scenario %s : %08X (%zu autre(s) si le jeu refuse)", act, tries.front(), n.scenTry.size());
        return true;
    }
    return false;
}

// ---- argent : le vrai portefeuille du jeu (wallet.h) ----
void payPlayer(const std::string& who, int amount) {
    gameJob([who, amount] {
        int64_t before = 0, after = 0;
        const wallet::Result r = wallet::credit(me(), amount, &before, &after);
        if (r == wallet::Result::Ok) status(fmt(T3("%s gives you $%d (wallet: $%lld)", "%s te donne %d $ (portefeuille : %lld $)", "%s sana %d $ veriyor (c\xC3\xBCzdan: %lld $)"), who.c_str(), amount, (long long)after), 6000);
        else status(fmt(T3("%s wants to give you $%d: %s", "%s veut te donner %d $ : %s", "%s sana %d $ vermek istiyor: %s"), who.c_str(), amount, wallet::text(r)), 7000);
        logf("argent : %s -> joueur %d $ : %s (%lld -> %lld)", who.c_str(), amount, wallet::text(r), (long long)before, (long long)after);
    });
}

void chargePlayer(Npc& n, int amount, std::function<void()> then = {}) {
    const Ped who = n.ped;
    const std::string name = n.name;
    gameJob([who, name, amount, then] {
        int64_t cash = 0;
        wallet::Result r = wallet::read(&cash);
        if (r == wallet::Result::Ok && cash - amount < 1) r = wallet::Result::Invalid;
        if (r == wallet::Result::Ok) r = wallet::set(cash - amount);
        if (r == wallet::Result::Ok) {
            if (Npc* m = findNpc(who)) m->wallet += amount;
            status(fmt(T3("You give $%d to %s", "Tu donnes %d $ \xC3\xA0 %s", "%d $ veriyorsun (%s)"), amount, name.c_str()), 5000);
            if (then) then();
        } else {
            status(fmt(T3("Couldn't pay $%d: %s", "Pas pu payer %d $ : %s", "%d $ \xC3\xB6" "deyemedin: %s"), amount, r == wallet::Result::Invalid ? (T3("not enough cash", "pas assez d'argent", "yeterli paran yok")) : wallet::text(r)), 6000);
        }
        logf("argent : joueur -> %s %d $ : %s", name.c_str(), amount, wallet::text(r));
    });
}

// Braquage du joueur : il prend ce qu'il peut (le montant demande, sinon un cinquieme du liquide, 20 a 500 $).
void robPlayerCash(Npc& n, int wanted) {
    const Ped who = n.ped;
    const std::string name = n.name;
    gameJob([who, name, wanted] {
        int64_t cash = 0;
        wallet::Result r = wallet::read(&cash);
        int64_t take = wanted > 0 ? wanted : std::clamp<int64_t>(cash / 5, 20, 500);
        take = std::min<int64_t>(take, cash - 1);
        if (r == wallet::Result::Ok && take > 0) r = wallet::set(cash - take);
        if (r == wallet::Result::Ok && take > 0) {
            if (Npc* m = findNpc(who)) m->wallet += int(take);
            status(fmt(T3("%s robbed you: -$%lld", "%s t'a braqu\xC3\xA9 : -%lld $", "%s seni soydu: -%lld $"), name.c_str(), (long long)take), 6000);
        } else {
            status(fmt(T3("%s couldn't take anything", "%s n'a rien pu te prendre", "%s hi\xC3\xA7" "bir \xC5\x9F" "ey alamad\xC4\xB1"), name.c_str()), 5000);
        }
        logf("braquage : %s prend %lld $ au joueur : %s", name.c_str(), (long long)take, wallet::text(r));
    });
}

// ---- armes : la methode du mode zombie (gameitems.h) ----
void removeAllWeapons(const Ped& p) {
    for (int cls : {3, 2, 1, 4, 0, 5}) vh::invoke<uint64_t>(id::REMOVE_PED_WEAPONS_OF_TYPE, p, cls);
}

uint32_t currentWeapon(const Ped& p) {
    if (!vh::invoke<bool>(id::IS_PED_ARMED, p, 6)) return 0;
    alignas(16) uint64_t cur[2] = {};
    if (vh::invoke<bool>(id::GET_CURRENT_PED_WEAPON, p, reinterpret_cast<uint64_t>(cur), 0, FALSE)) return uint32_t(cur[0]);
    return 0;
}

// Retire une seule arme : on retire sa classe de port, puis on rend les autres armes de cette classe.
void removeOneWeapon(const Ped& p, uint32_t w) {
    std::vector<uint32_t> others;
    for (const auto& x : kWeaponTable)
        if (x.hash != w && carried(p, x.hash) && std::find(others.begin(), others.end(), x.hash) == others.end()) others.push_back(x.hash);
    for (int cls : {3, 2, 1, 4, 0, 5}) {
        if (!carried(p, w)) break;
        vh::invoke<uint64_t>(id::REMOVE_PED_WEAPONS_OF_TYPE, p, cls);
        for (int f = 0; f < 20 && carried(p, w); ++f) WAIT(0);
    }
    for (uint32_t o : others)
        if (!carried(p, o)) giveWeapon(p, o, false);
}

void npcGivesWeapon(Npc& n) {
    const Ped ped = n.ped;
    const std::string name = n.name;
    gameJob([ped, name] {
        uint32_t w = currentWeapon(ped);
        if (!w || !weaponValid(w)) w = kDefaultPistol;
        removeAllWeapons(ped);
        const bool ok = giveWeapon(me(), w, true);
        const std::string wn = weaponName(w).empty() ? "une arme" : weaponName(w);
        status(ok ? fmt(T3("%s gives you: %s", "%s te donne : %s", "%s sana veriyor: %s"), name.c_str(), wn.c_str())
                  : fmt(T3("%s couldn't hand you the weapon", "%s n'a pas pu te donner son arme", "%s silah\xC4\xB1n\xC4\xB1 sana veremedi"), name.c_str()), 6000);
        logf("arme : %s -> joueur %08X %s", name.c_str(), w, ok ? "ok" : "ECHEC");
    });
}

void npcTakesWeapon(Npc& n) {
    const Ped ped = n.ped;
    const std::string name = n.name;
    gameJob([ped, name] {
        const uint32_t w = currentWeapon(me());
        if (!w) return status(T3("You're not holding a weapon", "Tu n'as pas d'arme en main", "Elinde silah yok"));
        const bool ok = giveWeapon(ped, w, true);
        if (ok) removeOneWeapon(me(), w);
        const std::string wn = weaponName(w).empty() ? "ton arme" : weaponName(w);
        status(ok ? fmt(T3("You give %s: %s", "Tu donnes \xC3\xA0 %s : %s", "%s al\xC4\xB1yor: %s"), name.c_str(), wn.c_str())
                  : fmt(T3("%s couldn't take the weapon", "%s n'a pas pu prendre l'arme", "%s silah\xC4\xB1 alamad\xC4\xB1"), name.c_str()), 6000);
        logf("arme : joueur -> %s %08X %s", name.c_str(), w, ok ? "ok" : "ECHEC");
    });
}

void armIfNeeded(const Ped& ped) {
    gameJob([ped] {
        if (!exists(ped)) return;
        const uint32_t w = currentWeapon(ped);
        if (!w) giveWeapon(ped, kDefaultPistol, true);
        else fillAmmo(ped, w);
    });
}

void equipFists(const Ped& p) {
    const uint32_t u = joaat("WEAPON_UNARMED");
    if (weaponValid(u)) equip(p, u);
}

// Lache son arme par terre (si le jeu refuse, elle disparait de ses mains quand meme).
void dropWeapon(const Ped& ped, const std::string& name) {
    gameJob([ped, name] {
        if (!exists(ped) || !currentWeapon(ped)) return;
        vh::invoke<Entity>(id::MAKE_PED_DROP_WEAPON, ped, TRUE, 0, TRUE, TRUE);
        for (int f = 0; f < 20 && currentWeapon(ped); ++f) WAIT(0);
        const bool dropped = !currentWeapon(ped);
        if (!dropped) removeAllWeapons(ped);
        logf("arme : %s la lache (%s)", name.c_str(), dropped ? "par terre" : "retiree");
    });
}

void giveAmmo(const std::string& name) {
    gameJob([name] {
        const uint32_t w = currentWeapon(me());
        if (!w) return status(T3("Hold your weapon to get ammo", "Sors ton arme pour qu'il te file des balles", "Mermi almak i\xC3\xA7in silah\xC4\xB1n\xC4\xB1 eline al"), 5000);
        fillAmmo(me(), w);
        status(fmt(T3("%s gives you ammo", "%s te file des munitions", "%s sana mermi veriyor"), name.c_str()), 5000);
        logf("munitions : %s -> joueur %08X", name.c_str(), w);
    });
}

void healPed(const Ped& p) {
    vh::invoke<void>(id::SET_ENTITY_HEALTH, p, vh::invoke<int>(id::GET_ENTITY_MAX_HEALTH, p, FALSE), Entity{}, FALSE, FALSE);
    for (int i = 0; i < 6; ++i) {  // les six jauges vitales {actuelle, max} (menu de ViceHook)
        const float mx = vh::invoke<float>(id::VI_GET_PED_VITAL_MAX, p, i);
        if (mx > 0) vh::invoke<void>(id::VI_SET_PED_VITAL, p, mx, i);
    }
}

// ---- combat durable : fight_all, defend_me, attack_cops, garde du corps, cible donnee ----
bool companion(const Ped& o) {
    const Npc* m = findNpc(o);
    return m && (m->mode == Mode::Following || m->mode == Mode::Bodyguard || m->aggro || m->defend || m->copHunter);
}

// Reglages de combat de GTA VI (numeros du jeu 1.0.2.1, table de Kerosene tools/re/combat, MIT) : se bat jusqu'au bout,
// ne fuit pas, poursuit et charge. A remettre apres chaque ordre de combat : l'ordre recharge le profil du PNJ, et
// celui d'un civil le fait fuir ou abandonner.
void fighterStyle(const Ped& p) {
    vh::invoke<void>(id::SET_PED_COMBAT_ABILITY, p, 2);        // professionnel
    vh::invoke<void>(id::SET_PED_COMBAT_MOVEMENT, p, 2);       // avance vers la cible
    vh::invoke<void>(id::SET_PED_COMBAT_RANGE, p, 1);          // moyenne distance
    vh::invoke<void>(id::SET_PED_TARGET_LOSS_RESPONSE, p, 1);  // ne lache jamais sa cible
    for (int f : {7, 43, 23, 38, 42, 17, 16, 48, 50}) vh::invoke<void>(id::SET_PED_COMBAT_ATTRIBUTES, p, f, TRUE);
    // AlwaysFight, DisableFleeFromCombat, CanFightArmedPedsWhenNotArmed, DisableBulletReactions, DisableEntryReactions,
    // CanChaseTargetOnFoot, CanCharge, DisablePinnedDown, DisableReactToBuddyShot
    for (int f : {8, 15, 161, 90, 102, 25, 76, 145, 13}) vh::invoke<void>(id::SET_PED_COMBAT_ATTRIBUTES, p, f, FALSE);
    // AlwaysFlee, CanBeOverwhelmed, IntimidatedWhenDisarmed, QuitWhenTargetFleesInteractionFight, UseCover, CanInvestigate,
    // MaintainMinDistanceToTarget, FleeIfAmbientAndInDifferentInteriorThanTarget, CanArrest
    vh::invoke<void>(id::SET_COMBAT_FLOAT, p, 8, 0.f);    // ChanceOfLastManFleeFromCombat
    vh::invoke<void>(id::SET_COMBAT_FLOAT, p, 44, 0.f);   // MinimumDistanceToTarget
    vh::invoke<void>(id::SET_COMBAT_FLOAT, p, 30, 100.f); // MaxShootingDistance
    vh::invoke<void>(id::SET_PED_FLEE_ATTRIBUTES, p, 0, FALSE);
}

void fightTask(Npc& n) {
    if (!n.foe.valid()) return;
    if (inVehicle(n.ped)) {  // en voiture : il tire par la fenetre au lieu de descendre
        vh::invoke<void>(id::TASK_DRIVE_BY, n.ped, n.foe, Entity{}, vec(0, 0, 0), 60.f, 70, TRUE, joaat("FIRING_PATTERN_FULL_AUTO"));
    } else {
        // une attitude ou une animation (scenario) en cours garde la main sur l'ordre de combat : on l'arrete net
        n.pose = 0, n.poseOk = false;
        if (vh::invoke<bool>(id::IS_PED_USING_ANY_SCENARIO, n.ped)) vh::invoke<void>(id::CLEAR_PED_TASKS, n.ped, TRUE, FALSE);
        if (n.fists) equipFists(n.ped);
        vh::invoke<void>(id::TASK_COMBAT_PED, n.ped, n.foe, 0u, 0, 0, 0);
    }
    fighterStyle(n.ped);
    vh::invoke<void>(id::SET_PED_KEEP_TASK, n.ped, TRUE);
}

int hp(const Ped& p) { return vh::invoke<int>(id::GET_ENTITY_HEALTH, p); }

// Hors de combat : mort, mourant, a terre en train d'agoniser, ou sous 100 PV (les PNJ meurent a 100 sur 200). Le jeu ne
// le compte pas toujours comme mort : sans ce test, le tireur reste a viser un corps.
bool downed(const Ped& p) {
    if (!alive(p)) return true;
    if (vh::invoke<bool>(id::IS_PED_A_PLAYER, p)) return false;
    return safe<bool>(id::IS_PED_FATALLY_INJURED, p) || safe<bool>(id::IS_PED_IN_WRITHE, p) ||
           (vh::invoke<int>(id::GET_ENTITY_MAX_HEALTH, p, FALSE) > 120 && hp(p) <= 100);
}

void engage(Npc& n, const Ped& f) {
    n.foe = f, n.foeAt = now(), n.nextFight = now() + 3000;
    n.foeHp = hp(f), n.foeCheck = now() + 12000;
    n.hpMe0 = hp(n.ped), n.hpFoe0 = n.foeHp;
    // sa bande (ex. la copine avec qui il se promene) : le jeu empeche de se battre dans son propre groupe
    vh::invoke<void>(id::REMOVE_PED_FROM_GROUP, n.ped);
    n.hunting = false, n.idleFight = 0;
    logf("combat %s : cible %llX (%s) a %.0f m, %d PV%s", n.name.c_str(), (unsigned long long)vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, f),
         groupOf(f).c_str(), dist(coords(n.ped), coords(f)), n.foeHp, n.fists ? ", aux poings" : "");
    fightTask(n);
}

// Jason et Lucia (l'autre heros, qui nous accompagne) : le jeu les rend increvables, inutile de les viser.
// Prochaine cible : celui que vise le joueur (s'il le defend), ceux qui s'en prennent au joueur ou a lui, puis selon le reglage
// (tout le monde / les flics), le plus proche d'abord.
Ped scanFoe(Npc& n) {
    const Ped p = me();
    const Vector3 nc = coords(n.ped);
    if (n.defend) {
        alignas(16) Entity aimed;
        if (vh::invoke<bool>(id::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT, vh::invoke<int>(id::GET_PLAYER_INDEX), reinterpret_cast<uint64_t>(&aimed)) &&
            aimed.valid() && aimed != n.ped && exists(aimed) && vh::invoke<bool>(id::IS_ENTITY_A_PED, aimed) && alive(aimed) &&
            vh::invoke<bool>(id::IS_PED_HUMAN, aimed) && !companion(aimed) && dist(nc, coords(aimed)) < 70.f)
            return aimed;
    }
    const float range = n.mode == Mode::Following || n.mode == Mode::Bodyguard ? 25.f : 30.f;  // plus loin, le combat ne prend pas
    // un flic, un soldat, un vigile... ne se bat pas contre son propre groupe (le jeu le laisse vise dans le vide)
    const uint32_t myGroup = vh::invoke<uint32_t>(id::GET_PED_RELATIONSHIP_GROUP_HASH, n.ped);
    const bool corps = isCop(n.group) || n.group == "ARMY" || n.group == "SECURITY_GUARD" || n.group == "PRIVATE_SECURITY" ||
                       n.group == "REL_GUARD" || n.group == "REL_BOUNCER" || n.group.rfind("REL_GANG", 0) == 0 ||
                       n.group == "FIREMAN" || n.group == "MEDIC";
    Ped best;
    float bestScore = 1e9f;
    for (const Ped& o : nearbyPeds(n.ped)) {
        if (o == p || o == n.ped || downed(o) || !vh::invoke<bool>(id::IS_PED_HUMAN, o) || vh::invoke<bool>(id::IS_PED_A_PLAYER, o) || companion(o) ||
            storyHero(o) || std::find(n.skip.begin(), n.skip.end(), o) != n.skip.end())
            continue;
        const float d = dist(nc, coords(o));
        if (d > range) continue;
        if (corps && vh::invoke<uint32_t>(id::GET_PED_RELATIONSHIP_GROUP_HASH, o) == myGroup) continue;
        const bool threat = vh::invoke<bool>(id::IS_PED_IN_COMBAT, o, p) || vh::invoke<bool>(id::IS_PED_IN_COMBAT, o, n.ped);
        if (!threat && !n.aggro && !(n.copHunter && isCop(groupOf(o)))) continue;
        // quelqu'un qu'il voit passe avant quelqu'un derriere un mur
        const bool seen = safe<bool>(id::HAS_ENTITY_CLEAR_LOS_TO_ENTITY, n.ped, o, FALSE, FALSE);
        const float score = d - (threat ? 30.f : 0.f) + (seen ? 0.f : 25.f);
        if (score < bestScore) bestScore = score, best = o;
    }
    return best;
}

// Reprend ce qu'il faisait avant le combat.
void repost(Npc& n) {
    const std::string& a = n.postAct;
    if (a == "patrol") vh::invoke<void>(id::TASK_WANDER_IN_AREA, n.ped, n.dest, 25.f, 2.f, 3.f, FALSE);
    else if (a == "guard_area" || a == "lookout" || a == "defend_me") vh::invoke<void>(id::TASK_GUARD_CURRENT_POSITION, n.ped, 15.f, 15.f, TRUE);
    else if (a == "stay") vh::invoke<void>(id::TASK_STAND_STILL, n.ped, 600000);
}

void resume(Npc& n) {
    if (!alive(n.ped)) return;
    if (n.mode == Mode::Following || n.mode == Mode::Bodyguard) return startFollow(n);
    if (n.posted > now() && !n.postAct.empty() && !inVehicle(n.ped)) return repost(n);
    if (!inVehicle(n.ped)) vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, n.ped, me(), 4000, 0.f, 0.f, 0.f);
}

void runActs(Npc& n, const std::vector<Act>& acts);

// "Tire sur tout le monde" sans personne a portee : il se balade pour en trouver (s'il ne suit pas le joueur et n'a pas
// ordre de rester), au lieu de rester plante l'arme a la main.
void hunt(Npc& n) {
    if (n.hunting || !(n.aggro || n.copHunter) || n.mode == Mode::Following || n.mode == Mode::Bodyguard || inVehicle(n.ped) ||
        (n.posted > now() && n.postAct == "stay") || !alive(n.ped))
        return;
    n.hunting = true;
    vh::invoke<void>(id::TASK_WANDER_STANDARD, n.ped, 10.f, 10);
    logf("combat %s : personne a portee, il part chercher", n.name.c_str());
}

// Vrai tant qu'il se bat (le suivi attend).
void calm(Npc& n);
bool combatTick(Npc& n, uint64_t t) {
    const Ped p = me();
    if (n.nemesis && !n.foe.valid() && t >= n.nextScan && dist(coords(n.ped), coords(p)) < 40.f) engage(n, p);
    if (n.foe.valid()) {
        const bool atPlayer = n.foe == p;
        const bool down = downed(n.foe);
        bool stuck = false;  // 12 s sans la blesser : increvable ou hors d'atteinte, il passe a la suivante
        if (!down && !atPlayer && t >= n.foeCheck) {
            const int h = hp(n.foe);
            // aux poings, le temps d'arriver au contact : tant qu'il est au corps a corps, il n'est pas bloque
            const bool brawling = n.fists && vh::invoke<bool>(id::IS_PED_IN_MELEE_COMBAT, n.ped) && t - n.foeAt < 40000;
            if (h >= n.foeHp && !brawling) {
                stuck = true;
                if (n.skip.size() > 30) n.skip.erase(n.skip.begin());
                n.skip.push_back(n.foe);
            }
            n.foeHp = h, n.foeCheck = t + 12000;
        }
        // ordre relance sans qu'il se batte : 3 fois (12 s), ou 2 fois si la cible est loin -> cible suivante
        if (!down && !atPlayer && !stuck && (n.idleFight >= 3 || (n.idleFight >= 2 && dist(coords(n.ped), coords(n.foe)) > 25.f))) {
            stuck = true;
            if (n.skip.size() > 30) n.skip.erase(n.skip.begin());
            n.skip.push_back(n.foe);
        }
        // bagarre a mains nues : finie quand l'un des deux est a la moitie de sa vie (idee de ViceNET ; les PNJ meurent a
        // 100 sur 200 : ce plancher n'est pas compte)
        if (n.fists && !down) {
            auto left = [](int h, int start) {
                const int floor = start > 120 ? 100 : 0;
                return start - floor <= 0 ? 1.f : std::max(0.f, float(h - floor) / float(start - floor));
            };
            const float me2 = left(hp(n.ped), n.hpMe0), foe2 = left(hp(n.foe), n.hpFoe0);
            if (me2 <= 0.5f || foe2 <= 0.5f) {
                const bool won = foe2 <= me2;
                const Npc* other = findNpc(n.foe);
                const std::string who = atPlayer ? std::string("the player") : other ? other->name : std::string("someone");
                n.fightNote = std::string(won ? "you won a fistfight against " : "you lost a fistfight against ") + who;
                n.fightAt = t;
                if (other) {
                    Npc* o = findNpc(n.foe);
                    o->fightNote = std::string(won ? "you lost a fistfight against " : "you won a fistfight against ") + n.name, o->fightAt = t;
                }
                logf("bagarre %s : finie (%s, %.0f%% / %.0f%%)", n.name.c_str(), won ? "gagnee" : "perdue", me2 * 100, foe2 * 100);
                status(won ? fmt(T3("%s won the fight", "%s a gagn\xC3\xA9 la bagarre", "%s kavgay\xC4\xB1 kazand\xC4\xB1"), n.name.c_str())
                           : fmt(T3("%s lost the fight", "%s a perdu la bagarre", "%s kavgay\xC4\xB1 kaybetti"), n.name.c_str()), 5000);
                const Ped f = n.foe;
                calm(n);
                vh::invoke<void>(id::CLEAR_PED_TASKS, n.ped, FALSE, FALSE);
                if (!atPlayer && exists(f)) {
                    vh::invoke<void>(id::CLEAR_PED_TASKS, f, FALSE, FALSE);
                    if (!won) vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, f, n.ped, 4000, 0.f, 0.f, 0.f);
                    else vh::invoke<void>(id::TASK_COWER, f, 6000, n.ped, 0);
                }
                vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, n.ped, me(), 4000, 0.f, 0.f, 0.f);
                resume(n);
                return false;
            }
        }
        if (down || stuck || dist(coords(n.ped), coords(n.foe)) > 90.f || t - n.foeAt > (atPlayer ? 180000ull : 90000ull)) {
            if (down) n.fightNote = std::string("you took down ") + (atPlayer ? "the player" : "the one you fought"), n.fightAt = t;
            logf("combat %s : %s", n.name.c_str(), down ? "cible a terre" : stuck ? "n'arrive pas a la blesser, cible suivante" : "abandonne");
            n.foe = Entity{};
            n.nextScan = t + (n.nemesis ? 8000 : 500);
            if (!n.queue.empty() && n.chain == Npc::Chain::None) {  // "bute-le et apres..." : la suite
                std::vector<Act> rest;
                rest.swap(n.queue);
                runActs(n, rest);
                return n.foe.valid();
            }
            const Ped next = (n.aggro || n.defend || n.copHunter) && n.chain == Npc::Chain::None ? scanFoe(n) : Ped{};
            if (next.valid()) {
                engage(n, next);
                return true;
            }
            if (n.aggro) logf("combat %s : plus personne a moins de 30 m, il cherche", n.name.c_str());
            resume(n);
            hunt(n);
            return false;
        }
        if (!inVehicle(n.ped) && vh::invoke<bool>(id::IS_PED_IN_COMBAT, n.ped, n.foe)) n.idleFight = 0;
        if (t >= n.nextFight && (inVehicle(n.ped) || !vh::invoke<bool>(id::IS_PED_IN_COMBAT, n.ped, n.foe))) {
            if (!inVehicle(n.ped)) ++n.idleFight;
            logf("combat %s : pas en combat, ordre relance (%.0f m, scenario %s)", n.name.c_str(), dist(coords(n.ped), coords(n.foe)),
                 vh::invoke<bool>(id::IS_PED_USING_ANY_SCENARIO, n.ped) ? "oui" : "non");
            fightTask(n);
            n.nextFight = t + 4000;
        }
        return true;
    }
    if (n.chain != Npc::Chain::None || !(n.aggro || n.defend || n.copHunter) || t < n.nextScan || isDriving(n)) return false;
    n.nextScan = t + 700;
    const Ped f = scanFoe(n);
    if (!f.valid()) {
        hunt(n);
        return false;
    }
    logf("combat %s : nouvelle cible a %.0f m", n.name.c_str(), dist(coords(n.ped), coords(f)));
    engage(n, f);
    return true;
}

void calm(Npc& n) {
    n.aggro = n.defend = n.copHunter = n.fists = n.nemesis = n.hunting = false;
    n.foe = Entity{};
    if (n.mode == Mode::Bodyguard) n.mode = Mode::Following;
}

// ---- renforts : deux potes du meme type apparaissent, te suivent et reprennent ses reglages de combat ----
Npc& meet(const Ped& p);
void callFriends(Npc& n) {
    const Ped ped = n.ped;
    const std::string name = n.name;
    gameJob([ped, name] {
        if (!exists(ped)) return;
        const uint64_t model = vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, ped);
        const Vector3 at = coords(ped);
        int made = 0;
        for (int i = 0; i < 2; ++i) {
            Ped f;
            std::string why;
            const float a = float(i) * 2.5f + 0.7f;
            if (!vspawn::ped(model, vec(at.x + 4.f * std::cos(a), at.y + 4.f * std::sin(a), at.z), 0.f, &f, &why)) {
                logf("renfort : %s", why.c_str());
                continue;
            }
            vh::invoke<void>(id::SET_ENTITY_AS_MISSION_ENTITY, f, TRUE, TRUE);
            giveWeapon(f, kDefaultPistol, true);
            const Npc* lead = findNpc(ped);
            const bool aggro = lead && lead->aggro, cops = lead && lead->copHunter, hurry = lead && lead->hurry;
            const Entity foe = lead && lead->foe.valid() && alive(lead->foe) ? lead->foe : Entity{};
            Npc& m = meet(f);  // peut deplacer g_npcs : plus de pointeur sur le chef apres ca
            m.mission = true;
            m.lead = ped;
            m.mode = Mode::Bodyguard;
            m.defend = true, m.aggro = aggro, m.copHunter = cops, m.hurry = hurry;
            m.lastTalk = now();
            vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, f, TRUE);
            if (foe.valid()) engage(m, foe);
            else startFollow(m);
            ++made;
        }
        status(made ? fmt(T3("%s called %d friends", "%s a appel\xC3\xA9 %d potes en renfort", "%s yard\xC4\xB1ma %d kankas\xC4\xB1n\xC4\xB1 \xC3\xA7" "a\xC4\x9F\xC4\xB1rd\xC4\xB1"), name.c_str(), made)
                    : (T3("Their friends didn't show up", "Ses potes ne sont pas venus", "Kankalar\xC4\xB1 gelmedi")), 6000);
    });
}

void startChain(Npc& n, Npc::Chain c, const std::string& act, int step = 0) {
    if (n.mode == Mode::Following || n.mode == Mode::Bodyguard) n.resumeMode = n.mode;  // il reprendra le suivi a la fin
    n.chain = c;
    n.chainAct = act;
    n.step = step;
    n.chainAt = now();
    n.chainNext = 0;
    n.warnedAt = 0;
    n.mode = Mode::Acting;
}

// Voiture visee. playersFirst : celle du joueur (ou sa derniere), puis celle ou il est, puis la liste CARS.
// Sinon : la voiture CARS demandee, ou la plus proche de la liste (jamais celle du joueur).
Vehicle pickCar(const Npc& n, const Act& r, bool playersFirst) {
    if (r.car >= 1 && r.car <= int(g_cars.size()) && exists(g_cars[size_t(r.car - 1)])) return g_cars[size_t(r.car - 1)];
    const Ped p = me();
    if (playersFirst) {
        if (inVehicle(p)) return vehicleOf(p);
        const Vehicle last = vh::invoke<Entity>(id::GET_PLAYERS_LAST_VEHICLE);
        if (last.valid() && exists(last) && dist(coords(last), coords(p)) < 40.f) return last;
        if (inVehicle(n.ped)) return vehicleOf(n.ped);
    }
    const Vehicle own = inVehicle(n.ped) ? vehicleOf(n.ped) : Vehicle{};
    for (const Vehicle& v : g_cars)
        if (exists(v) && v != own) return v;
    return Vehicle{};
}

// Relance la conduite en cours (vitesse changee).
void refreshDrive(Npc& n) {
    if (n.chain == Npc::Chain::Chauffeur && n.step >= 2) n.step = 1;
    else if (n.chain == Npc::Chain::Drive) n.step = 0;
    else if (n.chain == Npc::Chain::PickUp && n.step >= 2) n.step = 1;
    else if (n.chain == Npc::Chain::None && isDriving(n))
        vh::invoke<void>(id::SET_DRIVE_TASK_CRUISE_SPEED, n.ped, n.hurry ? 34.f : n.slow ? 10.f : 16.f);
}

// Gestes et reglages immediats : ils ne coupent pas ce qu'il fait (conduire, suivre, un enchainement en cours).
bool livingAct(Npc& n, const Act& r);  // living.inc : gestes, a deux, relation...
bool gestureAct(const std::string& a);
bool moreInstant(const std::string& a);  // more.inc
bool instantAct(const std::string& a) {
    if (gestureAct(a) || moreInstant(a)) return true;
    static const char* const k[] = {"give_money", "take_money", "give_weapon", "take_weapon", "give_ammo", "clear_wanted", "add_wanted",
                                    "bribe", "call_friends", "arm_up", "holster", "lights_on", "lights_off", "lock_car", "unlock_car",
                                    "start_car", "reload", "hat_off", "stop_fighting", "fight_all", "defend_me", "attack_cops", "hurry",
                                    "slow_down"};
    for (const char* x : k)
        if (a == x) return true;
    return false;
}

void applyOne(Npc& n, const Act& r) {
    const std::string& a = r.name;
    const Ped p = me();
    const Ped ped = n.ped;
    Ped t = nearTarget(r.tgt);
    bool tOk = t.valid() && exists(t);
    if (tOk) n.lastTgt = t;
    const Vehicle myVeh = inVehicle(ped) ? vehicleOf(ped) : Vehicle{};
    const Vehicle pVeh = inVehicle(p) ? vehicleOf(p) : Vehicle{};
    const bool driving = myVeh.valid() && isDriverOf(ped, myVeh);
    const bool follows = n.mode == Mode::Following || n.mode == Mode::Bodyguard;
    const uint64_t tm = now();
    auto clear = [&] { vh::invoke<void>(id::CLEAR_PED_TASKS, ped, FALSE, FALSE); };
    auto needTarget = [&] {
        // "vas-y, tape-le" : l'IA ne redit pas qui ; c'est la derniere personne designee, si elle est encore la
        if (!tOk && n.lastTgt.valid() && exists(n.lastTgt) && alive(n.lastTgt) && dist(coords(ped), coords(n.lastTgt)) < 40.f) {
            t = n.lastTgt, tOk = true;
            logf("action %s : cible %d inconnue, reprend la derniere designee", a.c_str(), r.tgt);
        }
        if (!tOk) logf("action %s : cible %d inconnue", a.c_str(), r.tgt), g_actFailed = true;
        return tOk;
    };
    auto post = [&](const char* what, uint64_t ms) { n.postAct = what, n.posted = tm + ms; };
    auto standGuard = [&] {  // pas de suivi : il reste la ou il est, sans etre rendu a sa vie tout de suite
        if (!follows && n.chain == Npc::Chain::None && n.posted < tm + 120000) post("", 180000);
    };
    if (a.empty() || a == "none" || a == "listen") return;
    if (playScenario(n, a.c_str())) return;
    const bool instant = instantAct(a);
    if (!instant) {
        n.chain = Npc::Chain::None;
        n.chainAct.clear();
        n.hunting = false;  // nouvel ordre : il ne se balade plus a la recherche d'une cible
        if (!follows) n.mode = Mode::Acting;
    }
    // --- arret, parole et reactions
    if (a == "stop") {
        calm(n), n.queue.clear(), n.stayInCar = driving || myVeh.valid();
        if (n.mode == Mode::Following || n.mode == Mode::Bodyguard) n.mode = Mode::Listening;
        if (driving) vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, myVeh, 1, 6000);
        else if (!myVeh.valid()) clear(), vh::invoke<void>(id::TASK_STAND_STILL, ped, 600000);
        n.mode = Mode::Listening, post("stay", 300000);
    }
    else if (a == "stop_fighting") {
        calm(n);
        if (n.mode == Mode::Following || n.mode == Mode::Bodyguard) startFollow(n);
        else if (!myVeh.valid()) clear(), vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, p, 4000, 0.f, 0.f, 0.f);
    }
    else if (a == "leave") calm(n), clear(), vh::invoke<void>(id::TASK_WALK_AWAY, ped, p), n.mode = Mode::Gone;
    else if (a == "flee") calm(n), clear(), vh::invoke<void>(id::TASK_FLEE_PED, ped, p, 0, 0), n.mode = Mode::Gone;
    else if (a == "flee_from") {
        calm(n), clear();
        vh::invoke<void>(id::TASK_FLEE_PED, ped, tOk ? t : p, 0, 0), n.mode = Mode::Gone;
    }
    else if (a == "hide") calm(n), startChain(n, Npc::Chain::Hide, a);
    else if (a == "hands_up") calm(n), clear(), vh::invoke<void>(id::TASK_HANDS_UP, ped, 20000, p, -1, 0), n.mode = Mode::Listening;
    else if (a == "surrender") {
        calm(n), clear(), dropWeapon(ped, n.name);
        vh::invoke<void>(id::TASK_HANDS_UP, ped, 30000, p, -1, 0);
        n.mode = Mode::Listening, post("", 40000);
    }
    else if (a == "cower") calm(n), clear(), vh::invoke<void>(id::TASK_COWER, ped, 20000, p, 0), n.mode = Mode::Listening;
    else if (a == "shocked") vh::invoke<void>(id::TASK_COWER, ped, 3000, p, 0);
    else if (a == "duck" || a == "take_cover") vh::invoke<void>(id::TASK_DUCK, ped, a == "duck" ? 8000 : 15000);
    else if (a == "jump") vh::invoke<void>(id::TASK_JUMP, ped, TRUE);
    else if (a == "climb") vh::invoke<void>(id::TASK_CLIMB, ped, FALSE);
    else if (a == "hat_off") vh::invoke<void>(id::KNOCK_OFF_PED_PROP, ped, TRUE, TRUE, TRUE, TRUE);
    else if (a == "face_me") { if (!myVeh.valid()) vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, p, 6000, 0.f, 0.f, 0.f); }
    else if (a == "watch") {
        if (needTarget() && !myVeh.valid()) vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, t, 25000, 0.f, 0.f, 0.f), n.mode = Mode::Listening, post("", 30000);
    }
    else if (a == "back_off") {
        const Vector3 pc = coords(p), nc = coords(ped);
        float dx = nc.x - pc.x, dy = nc.y - pc.y;
        const float l = std::sqrt(dx * dx + dy * dy);
        if (l > 0.1f) dx /= l, dy /= l;
        else dx = 1.f, dy = 0.f;
        clear(), vh::invoke<void>(id::TASK_GO_TO_COORD_ANY_MEANS, ped, vec(pc.x + dx * 9.f, pc.y + dy * 9.f, nc.z), 1.0f, Entity{}, FALSE, uint32_t(kCalmStyle), -1.f);
        n.mode = Mode::Listening, post("", 30000);
    }
    // --- deplacements
    else if (a == "follow") n.mode = Mode::Following, n.stayInCar = false, n.posted = 0, startFollow(n);
    else if (a == "bodyguard") {
        n.mode = Mode::Bodyguard, n.defend = true, n.stayInCar = false, n.posted = 0;
        armIfNeeded(ped);
        startFollow(n);
    }
    else if (a == "stay") {
        n.mode = Mode::Listening, post("stay", 600000);
        if (myVeh.valid()) n.stayInCar = true;
        else clear(), vh::invoke<void>(id::TASK_STAND_STILL, ped, 600000);
    }
    else if (a == "come" || a == "run_to_me") {
        if (n.mode == Mode::Following || n.mode == Mode::Bodyguard) startFollow(n);
        else n.target = p, n.fast = a == "run_to_me", startChain(n, Npc::Chain::Goto, a);
    }
    else if (a == "go_to") { if (needTarget()) n.target = t, n.fast = false, startChain(n, Npc::Chain::Goto, a); }
    else if (a == "talk_to" || a == "distract") {
        if (needTarget()) {
            vh::invoke<void>(id::TASK_WANDER_AND_CONVERSE_WITH_PED, ped, t, FALSE, FALSE);
            if (a == "distract") vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, t, ped, 20000, 0.f, 0.f, 0.f);
            n.mode = Mode::Acting, post("", 40000);
        }
    }
    else if (a == "introduce") { if (needTarget()) n.target = t, startChain(n, Npc::Chain::Introduce, a); }
    else if (a == "investigate") {
        Vector3 at = tOk ? coords(t) : coords(ped);
        bool wp = false;
        if (!tOk) placeCoords(r.place, &at, &wp);
        vh::invoke<void>(id::TASK_INVESTIGATE, ped, at, 0, 15000);
    }
    else if (a == "tail") { if (needTarget()) n.target = t, startChain(n, Npc::Chain::Tail, a); }
    else if (a == "go_place" || a == "flee_to" || a == "wait_at" || a == "guide") {
        Vector3 to;
        bool wp = false;
        if (!placeCoords(r.place, &to, &wp)) return status(T3("Set a waypoint or name a district", "Mets un point GPS ou dis un quartier", "GPS noktas\xC4\xB1 koy ya da bir semt s\xC3\xB6yle"));
        if (a == "flee_to") calm(n);
        if (driving && a == "guide" && pVeh == myVeh) n.chainPlace = r.place, n.veh = myVeh, startChain(n, Npc::Chain::Chauffeur, "chauffeur");
        else if (driving) n.chainPlace = r.place, n.veh = myVeh, n.fast = a == "flee_to", startChain(n, Npc::Chain::Drive, a);
        else n.target = Entity{}, n.dest = roadNear(to, coords(ped).z), n.fast = a == "flee_to", n.loot = 0, startChain(n, Npc::Chain::Goto, a);
    }
    else if (a == "go_home" || a == "wander") letGo(n, true);
    else if (a == "patrol") {
        n.dest = coords(ped), n.mode = Mode::Acting, post("patrol", 600000);
        clear(), repost(n);
    }
    else if (a == "guard_area") n.mode = Mode::Acting, post("guard_area", 600000), vh::invoke<void>(id::TASK_GUARD_CURRENT_POSITION, ped, 15.f, 15.f, TRUE);
    else if (a == "lookout") {
        vh::invoke<void>(id::TASK_GUARD_CURRENT_POSITION, ped, 10.f, 10.f, TRUE), startChain(n, Npc::Chain::Lookout, a);
        n.resumeMode = Mode::Idle, post("lookout", 600000);
    }
    else if (a == "hurry" || a == "slow_down") {
        n.hurry = a == "hurry", n.slow = a == "slow_down", n.fast = n.hurry;
        if (follows && !myVeh.valid()) startFollow(n);
        refreshDrive(n);
    }
    // --- vehicules
    else if (a == "enter_car" || a == "wait_in_car") {
        Vehicle v = pVeh;
        if (!v.valid()) {
            const Vehicle last = vh::invoke<Entity>(id::GET_PLAYERS_LAST_VEHICLE);
            if (last.valid() && exists(last) && dist(coords(last), coords(ped)) < 30.f) v = last;
        }
        if (a == "wait_in_car" && myVeh.valid()) v = myVeh;
        if (!v.valid()) return status(T3("No car of yours around", "Pas de voiture \xC3\xA0 toi par ici", "Yak\xC4\xB1nda senin araban yok"));
        if (a == "wait_in_car") n.stayInCar = true, post("", 600000);
        if (myVeh == v) return;
        const int seat = freePassengerSeat(v);
        if (seat == -2) return status(T3("No free seat in your car", "Plus de place dans ta voiture", "Arabanda bo\xC5\x9F yer yok"));
        clear(), enterVehicle(ped, v, seat, n.hurry), n.veh = v, n.nextFollow = tm + 14000;
    }
    else if (a == "use_car") {
        const Vehicle v = pickCar(n, r, false);
        if (!v.valid()) return status(T3("No car around", "Aucune voiture autour", "Etrafta araba yok"));
        n.veh = v;
        if (myVeh == v && driving) return;
        clear(), enterVehicle(ped, v, -1, true, seatPed(v, -1).valid());
        startChain(n, Npc::Chain::StealCar, a);
    }
    else if (a == "exit_car") {
        n.stayInCar = false;
        vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, ped, 0, 0);
        if (follows && pVeh.valid()) n.mode = Mode::Listening;
    }
    else if (a == "give_car") n.stayInCar = false, vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, ped, 0, 0), n.mode = Mode::Gone;
    else if (a == "drive_away" || a == "reckless") {
        if (myVeh.valid()) vh::invoke<void>(id::TASK_VEHICLE_DRIVE_WANDER, ped, myVeh, a == "reckless" ? 40.f : 18.f, uint32_t(a == "reckless" ? kWildStyle : kCalmStyle), FALSE);
        else vh::invoke<void>(id::TASK_WANDER_STANDARD, ped, 10.f, 10);
        n.mode = Mode::Gone;
    }
    else if (a == "steal_car" || a == "carjack") {
        const Vehicle v = pickCar(n, r, false);
        if (!v.valid() || !exists(v)) return status(T3("No car to steal around", "Aucune voiture \xC3\xA0 voler autour", "Etrafta \xC3\xA7" "al\xC4\xB1nacak araba yok"));
        n.veh = v;
        clear();
        enterVehicle(ped, v, -1, true, true);
        startChain(n, a == "carjack" ? Npc::Chain::Carjack : Npc::Chain::StealCar, a);
    }
    else if (a == "pick_me_up") {
        if (driving) n.veh = myVeh;
        else if (!(n.veh.valid() && exists(n.veh) && dist(coords(n.veh), coords(ped)) < 40.f)) n.veh = Vehicle{};
        if (n.veh.valid()) return startChain(n, Npc::Chain::PickUp, a);
        // pas de voiture : il en prend une et vient te chercher avec
        const Vehicle v = pickCar(n, r, false);
        if (!v.valid()) return status(T3("No car to come and get you", "Pas de voiture pour venir te chercher", "Seni almaya gelecek araba yok"));
        n.veh = v;
        clear(), enterVehicle(ped, v, -1, true, true);
        startChain(n, Npc::Chain::StealCar, a);
    }
    else if (a == "chauffeur" || a == "take_wheel" || a == "cruise") {
        n.chainPlace = r.place;
        n.veh = driving ? myVeh : pVeh.valid() ? pVeh : (n.veh.valid() && exists(n.veh)) ? n.veh : myVeh;
        if (!n.veh.valid()) return status(T3("They need a car: yours or theirs", "Il lui faut une voiture : la tienne ou la sienne", "Araba laz\xC4\xB1m: ya seninki ya onunki"));
        startChain(n, Npc::Chain::Chauffeur, a);
    }
    else if (a == "drive_to" || a == "race") {
        n.chainPlace = r.place, n.fast = a == "race" || n.hurry;
        if (driving) n.veh = myVeh, startChain(n, Npc::Chain::Drive, a);
        else {  // il ne conduit pas : il prend le volant de ta voiture (ou de la sienne)
            n.veh = pVeh.valid() ? pVeh : (n.veh.valid() && exists(n.veh)) ? n.veh : myVeh;
            if (!n.veh.valid()) return status(T3("They need a car: yours or theirs", "Il lui faut une voiture : la tienne ou la sienne", "Araba laz\xC4\xB1m: ya seninki ya onunki"));
            startChain(n, Npc::Chain::Chauffeur, a);
        }
    }
    else if (a == "escort") {
        if (myVeh.valid() && pVeh.valid()) vh::invoke<void>(id::TASK_VEHICLE_FOLLOW, ped, myVeh, pVeh, 30.f, uint32_t(kFastStyle), 10, FALSE);
        else n.mode = Mode::Following, startFollow(n);
    }
    else if (a == "chase") {
        if (!needTarget()) return;
        if (myVeh.valid()) vh::invoke<void>(id::TASK_VEHICLE_CHASE, ped, t, 0);
        else vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, t, -1, 1.0f, 3.0f);
    }
    else if (a == "ram") {
        if (needTarget() && myVeh.valid()) vh::invoke<void>(id::TASK_VEHICLE_MISSION_PED_TARGET, ped, myVeh, t, 2, 40.f, uint32_t(kWildStyle), 0.f, 0.f, FALSE);
    }
    else if (a == "all_out") { if (myVeh.valid()) vh::invoke<void>(id::TASK_EVERYONE_LEAVE_VEHICLE, myVeh, FALSE); }
    else if (a == "stop_car") { if (myVeh.valid()) vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, myVeh, 1, 5000); }
    else if (a == "park") {
        if (!driving) return status(T3("They aren't driving", "Il ne conduit pas", "Arabay\xC4\xB1 o s\xC3\xBCrm\xC3\xBCyor"));
        vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, myVeh, 1, 8000);
        n.stayInCar = true, n.mode = Mode::Listening, post("", 600000);
        const Vehicle v = myVeh;
        gameJob([v] {
            const uint64_t until = now() + 6000;
            while (now() < until && exists(v) && vh::invoke<float>(id::GET_ENTITY_SPEED, v) > 0.5f) WAIT(100);
            if (exists(v)) vh::invoke<void>(id::SET_VEHICLE_ENGINE_ON, v, FALSE, TRUE, FALSE);
        });
    }
    else if (a == "start_car") {
        const Vehicle v = myVeh.valid() ? myVeh : pVeh;
        if (v.valid()) vh::invoke<void>(id::SET_VEHICLE_ENGINE_ON, v, TRUE, TRUE, FALSE);
    }
    else if (a == "burnout") {
        if (!driving) return status(T3("They aren't driving", "Il ne conduit pas", "Arabay\xC4\xB1 o s\xC3\xBCrm\xC3\xBCyor"));
        const Vehicle v = myVeh;
        vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, v, 1, 4500);
        longJob([v] {
            vh::invoke<void>(id::SET_VEHICLE_BURNOUT, v, TRUE);
            WAIT(4000);
            if (exists(v)) vh::invoke<void>(id::SET_VEHICLE_BURNOUT, v, FALSE);
        });
    }
    else if (a == "lights_on" || a == "lights_off" || a == "lock_car" || a == "unlock_car") {
        const Vehicle v = myVeh.valid() ? myVeh : pickCar(n, r, true);
        if (!v.valid()) return status(T3("No car", "Pas de voiture", "Araba yok"));
        if (a == "lights_on" || a == "lights_off") vh::invoke<void>(id::SET_VEHICLE_LIGHTS, v, a == "lights_on" ? 3 : 1);
        else {
            vh::invoke<void>(id::SET_VEHICLE_DOORS_LOCKED, v, a == "lock_car" ? 2 : 1);
            status(a == "lock_car" ? (T3("Car locked", "Voiture verrouill\xC3\xA9" "e", "Araba kilitlendi")) : (T3("Car unlocked", "Voiture ouverte", "Araban\xC4\xB1n kilidi a\xC3\xA7\xC4\xB1ld\xC4\xB1")), 4000);
        }
    }
    else if (a == "open_trunk" || a == "fix_car" || a == "wash_car" || a == "sabotage" || a == "pop_tires" || a == "blow_up_car") {
        const bool mine = a == "open_trunk" || a == "fix_car" || a == "wash_car";
        const Vehicle v = pickCar(n, r, mine);
        if (!v.valid()) return status(T3("No car around", "Aucune voiture par ici", "Etrafta araba yok"));
        n.veh = v;
        startChain(n, Npc::Chain::CarWork, a);
    }
    // --- combat et crime
    else if (a == "attack_player") n.fists = false, armIfNeeded(ped), engage(n, p);
    else if (a == "attack" || a == "driveby") {
        if (!needTarget()) return;
        n.fists = false, armIfNeeded(ped), engage(n, t);
    }
    else if (a == "fistfight") { if (needTarget()) n.fists = true, engage(n, t); }
    else if (a == "fight_all") n.aggro = true, n.fists = false, n.nextScan = 0, n.skip.clear(), armIfNeeded(ped), standGuard();
    else if (a == "defend_me") {
        n.defend = true, n.nextScan = 0, armIfNeeded(ped);
        if (!follows && n.chain == Npc::Chain::None) {
            if (n.posted > tm) {  // poste (stay, guard_area...) : il defend depuis la
                if (n.postAct.empty()) n.postAct = "defend_me";
            } else {
                n.mode = Mode::Bodyguard, n.stayInCar = false, startFollow(n);  // sinon il te suit pour te proteger
            }
        }
    }
    else if (a == "attack_cops") n.copHunter = true, n.nextScan = 0, armIfNeeded(ped), standGuard();
    else if (a == "intimidate" || a == "chase_off") { if (needTarget()) n.target = t, startChain(n, Npc::Chain::Scare, a); }
    else if (a == "rob" || a == "pickpocket") {
        if (!needTarget()) return;
        n.target = t, n.loot = 0;
        clear(), vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, t, -1, 1.2f, a == "rob" ? 3.0f : 1.0f);
        startChain(n, a == "rob" ? Npc::Chain::Rob : Npc::Chain::Pickpocket, a);
    }
    else if (a == "rob_player") n.loot = r.n, armIfNeeded(ped), startChain(n, Npc::Chain::RobPlayer, a), n.resumeMode = Mode::Idle;
    else if (a == "call_friends") callFriends(n);
    else if (a == "nemesis") n.nemesis = true, armIfNeeded(ped), engage(n, p);
    else if (a == "arm_up") armIfNeeded(ped);
    else if (a == "holster" || a == "drop_weapon") {  // ranger ou lacher son arme : fin des combats
        const bool fought = n.foe.valid();
        calm(n);
        if (fought) resume(n);
        if (a == "holster") equipFists(ped);
        else dropWeapon(ped, n.name);
    }
    else if (a == "give_weapon") npcGivesWeapon(n);
    else if (a == "take_weapon") npcTakesWeapon(n);
    else if (a == "give_ammo") giveAmmo(n.name);
    else if (a == "reload") vh::invoke<void>(id::TASK_RELOAD_WEAPON, ped, TRUE);
    else if (a == "heal_me") startChain(n, Npc::Chain::Heal, a);
    // --- police
    else if (a == "arrest_player") vh::invoke<void>(id::TASK_ARREST_PED, ped, p);
    else if (a == "arrest") { if (needTarget()) clear(), arrestJob(ped, t, n.name); }
    else if (a == "add_wanted") vh::invoke<void>(id::VI_RAISE_PLAYER_WANTED_LEVEL, p, 1);
    else if (a == "call_police") {  // pas d'avis de recherche pour le joueur : une patrouille vient sur place
        vh::invoke<void>(id::TASK_START_SCENARIO_IN_PLACE_HASH, ped, joaat("stand_cellphone"), -1, TRUE, 0u, -1.0f, FALSE);
        const Ped suspect = tOk && t != p ? t : n.foe.valid() && n.foe != p && alive(n.foe) ? Ped(n.foe) : Ped{};
        callCops(ped, suspect);
    }
    else if (a == "clear_wanted") vh::invoke<void>(id::CLEAR_PLAYER_WANTED_LEVEL, p), status(T3("Wanted level cleared", "Avis de recherche effac\xC3\xA9", "Aranma seviyesi silindi"));
    else if (a == "bribe") {
        if (r.n > 0) chargePlayer(n, r.n, [] { vh::invoke<void>(id::CLEAR_PLAYER_WANTED_LEVEL, me()); });
    }
    else if (a == "report") {
        vh::invoke<void>(id::TASK_START_SCENARIO_IN_PLACE_HASH, ped, joaat("stand_cellphone"), -1, TRUE, 0u, -1.0f, FALSE);
        if (tOk) vh::invoke<void>(id::TASK_COWER, t, 15000, ped, 0);
    }
    // --- argent
    else if (a == "give_money") {
        const int amount = std::clamp(r.n > 0 ? r.n : std::min(50, n.wallet), 0, n.wallet);  // montant oublie : jusqu'a 50 $
        if (amount > 0) {
            n.wallet -= amount;
            vh::invoke<void>(id::SET_PED_MONEY, ped, n.wallet);
            if (!inVehicle(ped) && n.chain == Npc::Chain::None && !follows) vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, 6000, 1.0f, 1.0f);
            payPlayer(n.name, amount);
        }
    }
    else if (a == "take_money") {
        if (r.n > 0) {
            const Ped who = n.ped;
            const int amount = r.n;
            const std::string what = n.hist.empty() ? std::string() : n.hist.back().heard;  // la demande du joueur a ce tour
            chargePlayer(n, r.n, [who, amount, what] {
                if (Npc* m = findNpc(who)) {
                    m->paid += amount, m->paidAt = now(), m->paidFor = what.substr(0, 80);
                    if (m->owed > 0) {  // il te devait de l'argent : ca rembourse d'abord
                        m->owed = std::max(0, m->owed - amount);
                        if (!m->owed) m->dueAt = 0;
                    }
                }
            });
        }
    }
    else if (livingAct(n, r)) {}
    else if (a == "smirk") {
        n.mood = "amused";
        n.gestUntil = 0;
    }
    else {
        if (n.chain == Npc::Chain::None && n.emoteUntil <= now() && !n.foe.valid()) n.poseOk = true;
        logf("action inconnue : %s", a.c_str());
    }
    logf("action : %s -> %s (tgt %d, car %d, place \"%s\", n %d)", n.name.c_str(), a.c_str(), r.tgt, r.car, r.place.c_str(), r.n);
}

// Plusieurs actions dans une reponse : dans l'ordre. Si une lance un enchainement, les suivantes attendent qu'il finisse
// (sauf les gestes immediats et les reglages durables, appliques tout de suite).
bool foeAct(const std::string& a) { return a == "attack" || a == "fistfight" || a == "attack_player" || a == "driveby" || a == "nemesis"; }

void runActs(Npc& n, const std::vector<Act>& acts) {
    for (size_t i = 0; i < acts.size(); ++i) {
        g_actFailed = false;
        applyOne(n, acts[i]);
        // paye pour un service : une fois une vraie action lancee, l'IA n'a plus a s'en souvenir comme "a faire"
        const std::string& nm = acts[i].name;
        if (n.paid > 0 && !g_actFailed && !instantAct(nm) && nm != "take_money" && nm != "talk_to" && nm != "none" && !nm.empty())
            logf("%s : service paye fait (%s)", n.name.c_str(), nm.c_str()), n.paid = 0;
        const bool busy = n.chain != Npc::Chain::None || (foeAct(acts[i].name) && n.foe.valid());  // la suite attend la fin du combat
        if (!busy || i + 1 == acts.size()) continue;
        for (size_t j = i + 1; j < acts.size(); ++j) {
            if (instantAct(acts[j].name)) applyOne(n, acts[j]);
            else n.queue.push_back(acts[j]);
        }
        if (!n.queue.empty()) logf("%s : %zu action(s) apres \"%s\"", n.name.c_str(), n.queue.size(), acts[i].name.c_str());
        return;
    }
}

void applyAction(Npc& n, const Reply& r) {
    if (n.mode == Mode::Thinking) n.mode = Mode::Listening;
    // une meme action deux fois ne compte qu'une fois ; "donne ton flingue a la fille" : give_item_to, pas give_weapon (au joueur)
    std::vector<Act> acts;
    bool toOther = false;
    for (const Act& a : r.acts) toOther = toOther || a.name == "give_item_to";
    for (const Act& a : r.acts) {
        if (toOther && (a.name == "give_weapon" || a.name == "give_money")) continue;
        bool dup = false;
        for (const Act& b : acts) dup = dup || b.name == a.name;
        if (!dup) acts.push_back(a);
    }
    bool task = false;
    for (const Act& a : acts) task = task || !instantAct(a.name);
    if (task) n.queue.clear(), n.carFollow = false;  // nouvel ordre : l'ancienne file est oubliee
    runActs(n, acts);
}

// Fin d'un enchainement : les actions en attente, sinon il reprend le suivi s'il suivait le joueur.
void endChain(Npc& n, const char* why, Mode m = Mode::Listening) {
    logf("enchainement %s de %s : %s", n.chainAct.c_str(), n.name.c_str(), why);
    n.chain = Npc::Chain::None;
    n.chainAct.clear();
    n.lastTalk = now();
    const Mode back = n.resumeMode;
    n.resumeMode = Mode::Idle;
    if (!n.queue.empty()) {
        std::vector<Act> rest;
        rest.swap(n.queue);
        n.mode = back != Mode::Idle ? back : (m == Mode::Gone ? Mode::Acting : m);
        runActs(n, rest);
        if (n.chain == Npc::Chain::None && (n.mode == Mode::Following || n.mode == Mode::Bodyguard) && !n.foe.valid()) startFollow(n);
        return;
    }
    n.mode = m;
    if (m != Mode::Gone && (back == Mode::Following || back == Mode::Bodyguard)) {
        n.mode = back;
        startFollow(n);
    }
}

// A pied d'abord : faux tant qu'il descend de voiture.
bool onFoot(Npc& n, uint64_t tm) {
    if (!inVehicle(n.ped)) return true;
    vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, n.ped, 0, 0);
    n.chainNext = tm + 2500;
    return false;
}

// Enchainements : une etape toutes les ~0,5 s. Abandon apres 2 min (plus pour les longs trajets).
void stepChain(Npc& n) {
    const uint64_t tm = now();
    if (n.chain == Npc::Chain::None || tm < n.chainNext) return;
    n.chainNext = tm + 500;
    const Ped p = me();
    const Ped ped = n.ped;
    const Vector3 pc = coords(p), nc = coords(ped);
    using C_ = Npc::Chain;
    const uint64_t limit = n.chain == C_::Goto || n.chain == C_::Tail || n.chain == C_::PickUp ? 360000 : 120000;
    if (tm - n.chainAt > limit && n.chain != C_::Lookout && n.chain != C_::Chauffeur) return endChain(n, "trop long");
    switch (n.chain) {
    case C_::Wait:  // une tache qui se fait ailleurs (more.inc) : elle finit la chaine elle-meme
        if (tm > n.waitUntil + 5000) return endChain(n, "trop long");
        break;
    case C_::StealCar:
    case C_::Carjack: {
        if (!exists(n.veh)) return endChain(n, "voiture disparue");
        const bool inIt = vh::invoke<bool>(id::IS_PED_IN_VEHICLE, ped, n.veh, FALSE, FALSE, FALSE);
        if (n.step == 0) {
            if (!inIt) {
                if (tm - n.chainAt > 25000 && dist(nc, coords(n.veh)) < 4.f) vh::invoke<void>(id::SET_PED_INTO_VEHICLE, ped, n.veh, -1);
                return;
            }
            if (n.chainAct == "use_car") return endChain(n, "au volant");
            if (n.chain == C_::Carjack) {
                vh::invoke<void>(id::TASK_VEHICLE_DRIVE_WANDER, ped, n.veh, 30.f, uint32_t(kFastStyle), FALSE);
                return endChain(n, "voiture volee, il file", n.queue.empty() ? Mode::Gone : Mode::Listening);
            }
            driveTo(ped, n.veh, pc, true);
            n.dest = pc, n.step = 1;
            return;
        }
        if (n.step == 1) {
            if (!inIt) return endChain(n, "descendu en route");
            if (flat(n.dest, pc) > 30.f) driveTo(ped, n.veh, pc, true), n.dest = pc;  // le joueur a bouge
            if (flat(coords(n.veh), pc) < 14.f) {
                vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, n.veh, 1, 3000);
                // la suite (chauffeur...) ou "viens me chercher" : il reste au volant
                if (!n.queue.empty() || n.chainAct == "pick_me_up") {
                    n.stayInCar = true, n.postAct.clear(), n.posted = tm + 600000;
                    status(fmt(T3("%s is here with a car", "%s est l\xC3\xA0 avec une voiture", "%s arabayla geldi"), n.name.c_str()), 5000);
                    return endChain(n, "voiture amenee, il reste au volant");
                }
                n.step = 2, n.chainNext = tm + 2500;
            }
            return;
        }
        if (n.step == 2) {
            vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, ped, 0, 0);
            n.step = 3, n.chainNext = tm + 3000;
            return;
        }
        vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, 8000, 1.5f, 1.0f);
        status(fmt(T3("%s brought you a car", "%s t'a ramen\xC3\xA9 une voiture", "%s sana bir araba getirdi"), n.name.c_str()), 5000);
        return endChain(n, "voiture livree");
    }
    case C_::PickUp: {
        if (!exists(n.veh)) return endChain(n, "pas de voiture");
        if (!isDriverOf(ped, n.veh)) {
            if (n.step == 0) enterVehicle(ped, n.veh, -1, true), n.step = 1;
            if (tm - n.chainAt > 25000 && dist(nc, coords(n.veh)) < 4.f) vh::invoke<void>(id::SET_PED_INTO_VEHICLE, ped, n.veh, -1);
            return;
        }
        if (n.step < 2 || flat(n.dest, pc) > 30.f) driveTo(ped, n.veh, pc, !n.slow, n.slow), n.dest = pc, n.step = 2;
        if (flat(coords(n.veh), pc) < 14.f) {
            vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, n.veh, 1, 4000);
            n.stayInCar = true, n.postAct.clear(), n.posted = tm + 600000;
            status(fmt(T3("%s is here, get in", "%s est l\xC3\xA0, monte", "%s geldi, bin"), n.name.c_str()), 5000);
            return endChain(n, "arrive");
        }
        return;
    }
    case C_::Chauffeur: {
        if (!exists(n.veh)) return endChain(n, "voiture disparue");
        const bool drives = isDriverOf(ped, n.veh);
        if (!drives) {
            if (vh::invoke<bool>(id::IS_PED_IN_VEHICLE, ped, n.veh, FALSE, FALSE, FALSE)) return;  // en train de s'installer
            if (isDriverOf(p, n.veh)) {
                if (tm - n.warnedAt > 8000) n.warnedAt = tm, status(T3("Let them drive: get out or move over", "Laisse-lui le volant : sors ou passe c\xC3\xB4t\xC3\xA9 passager", "Direksiyonu ona b\xC4\xB1rak: in ya da yan koltu\xC4\x9F" "a ge\xC3\xA7"), 6000);
                return;
            }
            if (vh::invoke<bool>(id::IS_VEHICLE_SEAT_FREE, n.veh, -1) && n.step == 0) enterVehicle(ped, n.veh, -1, false), n.step = 1, n.chainAt = tm;
            if (n.step == 1 && tm - n.chainAt > 20000 && dist(nc, coords(n.veh)) < 4.f) vh::invoke<void>(id::SET_PED_INTO_VEHICLE, ped, n.veh, -1);
            return;
        }
        if (!vh::invoke<bool>(id::IS_PED_IN_VEHICLE, p, n.veh, FALSE, FALSE, FALSE)) {
            if (n.chainAct == "cruise" && n.step >= 2) return endChain(n, "le joueur est descendu");
            if (tm - n.warnedAt > 10000) n.warnedAt = tm, status(T3("Get in as a passenger", "Monte c\xC3\xB4t\xC3\xA9 passager", "Yolcu koltu\xC4\x9Funa bin"), 6000);
            return;
        }
        if (n.chainAct == "cruise") {  // balade sans destination
            if (n.step < 2) {
                vh::invoke<void>(id::TASK_VEHICLE_DRIVE_WANDER, ped, n.veh, n.hurry ? 30.f : n.slow ? 10.f : 16.f, uint32_t(n.hurry ? kFastStyle : kCalmStyle), FALSE);
                n.step = 2;
                logf("chauffeur %s : balade", n.name.c_str());
            }
            return;
        }
        Vector3 to;
        bool wp = false;
        if (!placeCoords(n.chainPlace, &to, &wp)) {
            if (tm - n.warnedAt > 10000) n.warnedAt = tm, status(T3("Set a waypoint (or name a district)", "Mets un point GPS (ou dis-lui un quartier)", "GPS noktas\xC4\xB1 koy (ya da ona bir semt s\xC3\xB6yle)"), 6000);
            return;
        }
        if (n.step < 2 || flat(to, n.dest) > 25.f) {
            driveTo(ped, n.veh, to, n.hurry || n.chainAct == "race", n.slow);
            n.dest = to, n.step = 2;
            logf("chauffeur %s : en route (%.0f, %.0f)%s", n.name.c_str(), to.x, to.y, wp ? " GPS" : "");
        }
        if (flat(coords(n.veh), to) < 20.f) {
            vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, n.veh, 1, 4000);
            status(T3("We're here", "Arriv\xC3\xA9s", "Geldik"), 4000);
            n.stayInCar = true;
            return endChain(n, "arrive");
        }
        return;
    }
    case C_::Drive: {
        if (!isDriverOf(ped, n.veh)) return endChain(n, "ne conduit plus");
        Vector3 to;
        bool wp = false;
        if (!placeCoords(n.chainPlace, &to, &wp)) return endChain(n, "pas de destination");
        if (n.step == 0 || flat(to, n.dest) > 25.f) driveTo(ped, n.veh, to, n.fast || n.hurry, n.slow), n.dest = to, n.step = 1;
        if (flat(coords(n.veh), to) < 20.f) {
            vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, n.veh, 1, 4000);
            const bool leaves = n.chainAct == "go_place" || n.chainAct == "flee_to";
            return endChain(n, "arrive", leaves && n.queue.empty() ? Mode::Gone : Mode::Listening);
        }
        return;
    }
    case C_::Goto: {  // a pied : vers le joueur, quelqu'un ou un lieu (go_place, wait_at, guide, flee_to)
        const bool toEnt = n.target.valid();
        if (toEnt && !alive(n.target)) return endChain(n, "cible perdue");
        const std::string& w = n.chainAct;
        const Vector3 to = toEnt ? coords(n.target) : n.dest;
        const float reach = toEnt ? (n.target == p && inVehicle(p) ? 5.f : 2.6f) : w == "guide" ? 12.f : 7.f;
        auto go = [&] {
            const float spd = n.fast ? 3.0f : n.hurry ? 2.0f : 1.0f;
            if (toEnt) vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, n.target, -1, reach - 1.f, spd);
            else vh::invoke<void>(id::TASK_GO_TO_COORD_ANY_MEANS, ped, n.dest, spd, Entity{}, FALSE, uint32_t(kCalmStyle), -1.f);
            n.warnedAt = tm;
        };
        if (n.step == 0) {
            if (!onFoot(n, tm)) return;
            go(), n.step = 1;
            return;
        }
        if (flat(nc, to) < reach) {
            if (toEnt) {
                if (!inVehicle(ped)) vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, n.target, 4000, 0.f, 0.f, 0.f);
                return endChain(n, "arrive");
            }
            if (w == "wait_at") {
                vh::invoke<void>(id::TASK_START_SCENARIO_IN_PLACE_HASH, ped, joaat("stand_wait"), -1, TRUE, 0u, -1.0f, FALSE);
                n.postAct = "", n.posted = tm + 600000;
                return endChain(n, "arrive, il attend");
            }
            if (w == "guide") {
                vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, p, 5000, 0.f, 0.f, 0.f);
                status(fmt(T3("%s: this is it", "%s : c'est ici", "%s: i\xC5\x9Fte buras\xC4\xB1"), n.name.c_str()), 5000);
                return endChain(n, "arrive");
            }
            if (w == "flee_to") return endChain(n, "arrive", n.queue.empty() ? Mode::Gone : Mode::Listening);
            n.postAct.clear(), n.posted = tm + 120000;  // go_place : il reste un moment sur place
            return endChain(n, "arrive");
        }
        if (w == "guide") {  // il ouvre la marche et attend le joueur s'il traine
            const float dp = flat(nc, pc);
            if (!n.loot && dp > 16.f) {
                vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, p, -1, 0.f, 0.f, 0.f);
                n.loot = 1;
                status(fmt(T3("%s is waiting for you", "%s t'attend", "%s seni bekliyor"), n.name.c_str()), 3000);
                return;
            }
            if (n.loot && dp < 7.f) n.loot = 0, go();
            if (n.loot) return;
        }
        if (tm - n.warnedAt > 3000 && vh::invoke<bool>(id::IS_PED_STILL, ped)) go();  // bloque ou tache perdue : on relance
        if (toEnt && n.target != p && tm - n.warnedAt > 6000) go();                    // la cible bouge
        return;
    }
    case C_::Heal: {
        if (n.step == 0) {
            if (!onFoot(n, tm)) return;
            vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, -1, 1.2f, 2.0f);
            n.step = 1, n.warnedAt = tm;
            return;
        }
        if (n.step == 1) {
            if (flat(nc, pc) > (inVehicle(p) ? 4.5f : 2.4f)) {
                if (tm - n.warnedAt > 3000 && vh::invoke<bool>(id::IS_PED_STILL, ped)) vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, -1, 1.2f, 2.0f), n.warnedAt = tm;
                return;
            }
            vh::invoke<void>(id::TASK_START_SCENARIO_IN_PLACE_HASH, ped, joaat("kneel_inspect"), -1, TRUE, 0u, -1.0f, FALSE);
            n.step = 2, n.chainNext = tm + 3500;
            return;
        }
        vh::invoke<void>(id::CLEAR_PED_TASKS, ped, FALSE, FALSE);
        healPed(p);
        status(fmt(T3("%s patched you up", "%s t'a soign\xC3\xA9", "%s yaralar\xC4\xB1n\xC4\xB1 sard\xC4\xB1"), n.name.c_str()), 5000);
        return endChain(n, "joueur soigne");
    }
    case C_::CarWork: {  // reparer, laver, ouvrir le coffre, saboter, crever les pneus, faire sauter
        if (!exists(n.veh)) return endChain(n, "voiture disparue");
        const Vector3 vc = coords(n.veh);
        const std::string& w = n.chainAct;
        const bool pInside = vh::invoke<bool>(id::IS_PED_IN_VEHICLE, p, n.veh, FALSE, FALSE, FALSE);
        if (n.step == 0) {
            if (!onFoot(n, tm)) return;
            if (w == "blow_up_car" && pInside) {
                status(T3("Get out of that car first", "Sors d'abord de cette voiture", "\xC3\x96nce o arabadan in"), 5000);
                return endChain(n, "joueur dans la voiture");
            }
            vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, n.veh, -1, 2.0f, 2.0f);
            n.step = 1, n.warnedAt = tm;
            return;
        }
        if (n.step == 1) {
            if (dist(nc, vc) > 4.3f) {
                if (tm - n.chainAt > 45000) return endChain(n, "voiture pas atteinte");
                if (tm - n.warnedAt > 3000 && vh::invoke<bool>(id::IS_PED_STILL, ped)) vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, n.veh, -1, 2.0f, 2.0f), n.warnedAt = tm;
                return;
            }
            const char* sc = w == "wash_car" ? "stand_clean_window" : w == "fix_car" ? "kneel_hammer_ground" : w == "open_trunk" ? nullptr : "kneel_inspect";
            if (sc) vh::invoke<void>(id::TASK_START_SCENARIO_IN_PLACE_HASH, ped, joaat(sc), -1, TRUE, 0u, -1.0f, FALSE);
            n.step = 2, n.chainNext = tm + (sc ? (w == "blow_up_car" ? 3000 : 5000) : 300);
            return;
        }
        if (n.step == 2) {
            vh::invoke<void>(id::CLEAR_PED_TASKS, ped, FALSE, FALSE);
            const char* done = "";
            if (w == "fix_car") {
                vh::invoke<void>(id::SET_VEHICLE_FIXED, n.veh);
                vh::invoke<void>(id::SET_VEHICLE_ENGINE_HEALTH, n.veh, 1000.f);
                vh::invoke<void>(id::SET_VEHICLE_BODY_HEALTH, n.veh, 1000.f);
                vh::invoke<void>(id::SET_VEHICLE_DIRT_LEVEL, n.veh, 0.f);
                done = T3("%s fixed the car", "%s a r\xC3\xA9par\xC3\xA9 la voiture", "%s arabay\xC4\xB1 tamir etti");
            } else if (w == "wash_car") {
                vh::invoke<void>(id::SET_VEHICLE_DIRT_LEVEL, n.veh, 0.f);
                done = T3("%s washed the car", "%s a lav\xC3\xA9 la voiture", "%s arabay\xC4\xB1 y\xC4\xB1kad\xC4\xB1");
            } else if (w == "open_trunk") {
                vh::invoke<void>(id::SET_VEHICLE_DOOR_OPEN, n.veh, 5, FALSE, FALSE);
                done = T3("%s opened the trunk", "%s a ouvert le coffre", "%s bagaj\xC4\xB1 a\xC3\xA7t\xC4\xB1");
            } else if (w == "sabotage") {
                vh::invoke<void>(id::SET_VEHICLE_ENGINE_HEALTH, n.veh, 0.f);
                vh::invoke<void>(id::SET_VEHICLE_UNDRIVEABLE, n.veh, TRUE);
                done = T3("%s sabotaged the engine", "%s a sabot\xC3\xA9 le moteur", "%s motoru sabote etti");
            } else if (w == "pop_tires") {
                vh::invoke<void>(id::SET_VEHICLE_TYRES_CAN_BURST, n.veh, TRUE);
                for (int wh = 0; wh < 6; ++wh) vh::invoke<void>(id::SET_VEHICLE_TYRE_BURST, n.veh, wh, TRUE, 1000.f);
                done = T3("%s slashed the tires", "%s a crev\xC3\xA9 les pneus", "%s lastikleri patlatt\xC4\xB1");
            } else {  // bombe posee : il s'eloigne, ca saute quand il est loin et toi aussi
                float dx = nc.x - vc.x, dy = nc.y - vc.y;
                const float l = std::sqrt(dx * dx + dy * dy);
                if (l > 0.1f) dx /= l, dy /= l;
                else dx = 1.f, dy = 0.f;
                vh::invoke<void>(id::TASK_GO_TO_COORD_ANY_MEANS, ped, vec(vc.x + dx * 30.f, vc.y + dy * 30.f, nc.z), 3.0f, Entity{}, FALSE, uint32_t(kCalmStyle), -1.f);
                status(T3("Bomb planted: get away!", "Bombe pos\xC3\xA9" "e : \xC3\xA9loigne-toi !", "Bomba kuruldu: uzakla\xC5\x9F!"), 5000);
                n.step = 3, n.chainAt = tm;
                return;
            }
            status(fmt(done, n.name.c_str()), 5000);
            return endChain(n, w.c_str());
        }
        if (pInside) {
            status(T3("Bomb defused: you're in the car", "Bombe d\xC3\xA9samorc\xC3\xA9" "e : tu es dans la voiture", "Bomba devre d\xC4\xB1\xC5\x9F\xC4\xB1: sen arabadas\xC4\xB1n"), 5000);
            return endChain(n, "annule, joueur dans la voiture");
        }
        if (dist(pc, vc) < 12.f) {
            if (tm - n.warnedAt > 4000) n.warnedAt = tm, status(T3("Get away from the car!", "\xC3\x89loigne-toi de la voiture !", "Arabadan uzakla\xC5\x9F!"), 3500);
            if (tm - n.chainAt > 40000) return endChain(n, "annule, joueur trop pres");
            return;
        }
        if (dist(nc, vc) < 15.f && tm - n.chainAt < 12000) return;
        vh::invoke<void>(id::EXPLODE_VEHICLE, n.veh, TRUE, FALSE, Entity{});
        return endChain(n, "voiture explosee");
    }
    case C_::Scare: {  // intimidate : mains en l'air puis il detale ; chase_off : il s'en va
        if (!alive(n.target)) return endChain(n, "cible perdue");
        const bool scare = n.chainAct == "intimidate";
        if (n.step == 0) {
            if (!onFoot(n, tm)) return;
            if (scare) armIfNeeded(ped);
            vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, n.target, -1, 2.0f, 2.0f);
            n.step = 1, n.warnedAt = tm;
            return;
        }
        if (n.step == 1) {
            if (dist(nc, coords(n.target)) > 3.5f) {
                if (tm - n.chainAt > 40000) return endChain(n, "pas rattrape");
                if (tm - n.warnedAt > 4000) vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, n.target, -1, 2.0f, 2.0f), n.warnedAt = tm;
                return;
            }
            vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, n.target, 4000, 0.f, 0.f, 0.f);
            if (scare) vh::invoke<void>(id::TASK_HANDS_UP, n.target, 5000, ped, -1, 0);
            else vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, n.target, ped, 2500, 0.f, 0.f, 0.f);
            n.step = 2, n.chainNext = tm + 3000;
            return;
        }
        if (scare) vh::invoke<void>(id::TASK_FLEE_PED, n.target, ped, 0, 0);
        else vh::invoke<void>(id::TASK_WALK_AWAY, n.target, ped);
        return endChain(n, scare ? "cible terrorisee" : "cible chassee");
    }
    case C_::Hide: {
        if (n.step == 0) {
            if (inVehicle(ped)) {
                if (isDriving(n)) {
                    vh::invoke<void>(id::TASK_VEHICLE_DRIVE_WANDER, ped, vehicleOf(ped), 35.f, uint32_t(kFastStyle), FALSE);
                    return endChain(n, "file en voiture", Mode::Gone);
                }
                if (!onFoot(n, tm)) return;
            }
            Ped danger = p;  // le danger le plus proche : un flic ou quelqu'un qui se bat, sinon le joueur
            float bd = 80.f;
            for (const Ped& o : nearbyPeds(ped))
                if (alive(o) && o != p && (isCop(groupOf(o)) || vh::invoke<bool>(id::IS_PED_IN_COMBAT, o, p)) && dist(nc, coords(o)) < bd)
                    bd = dist(nc, coords(o)), danger = o;
            n.target = danger;
            vh::invoke<void>(id::TASK_FLEE_PED, ped, danger, 0, 0);
            n.step = 1, n.chainNext = tm + 7000;
            return;
        }
        vh::invoke<void>(id::TASK_COWER, ped, 60000, exists(n.target) ? n.target : p, 0);
        n.postAct.clear(), n.posted = tm + 70000;
        return endChain(n, "cache");
    }
    case C_::RobPlayer: {
        if (n.step == 0) {
            if (!onFoot(n, tm)) return;
            vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, -1, 1.2f, 3.0f);
            n.step = 1, n.warnedAt = tm;
            return;
        }
        if (n.step == 1) {
            if (flat(nc, pc) > (inVehicle(p) ? 4.5f : 2.4f)) {
                if (tm - n.chainAt > 40000) return endChain(n, "pas rattrape");
                if (tm - n.warnedAt > 3000) vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, -1, 1.2f, 3.0f), n.warnedAt = tm;
                return;
            }
            vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, p, 2000, 0.f, 0.f, 0.f);
            n.step = 2, n.chainNext = tm + 1500;
            return;
        }
        robPlayerCash(n, n.loot);
        vh::invoke<void>(id::TASK_FLEE_PED, ped, p, 0, 0);
        return endChain(n, "joueur braque", Mode::Gone);
    }
    case C_::Tail: {  // filer quelqu'un, a pied ou en voiture, a bonne distance
        if (!alive(n.target)) return endChain(n, "cible perdue");
        const float dt = dist(nc, coords(n.target));
        if (dt > 160.f) {
            status(fmt(T3("%s lost the target", "%s a perdu la cible", "%s hedefi kaybetti"), n.name.c_str()), 5000);
            return endChain(n, "cible semee");
        }
        n.chainNext = tm + 2500;
        const bool tIn = inVehicle(n.target);
        if (isDriving(n)) {
            if (tIn && n.step != 1) vh::invoke<void>(id::TASK_VEHICLE_FOLLOW, ped, vehicleOf(ped), vehicleOf(n.target), 25.f, uint32_t(kCalmStyle), 20, FALSE), n.step = 1;
            else if (!tIn && n.step != 3) vh::invoke<void>(id::TASK_VEHICLE_TEMP_ACTION, ped, vehicleOf(ped), 1, 4000), n.step = 3;
            return;
        }
        if (!onFoot(n, tm)) return;
        if (n.step != 2 || (dt > 10.f && vh::invoke<bool>(id::IS_PED_STILL, ped))) {
            vh::invoke<void>(id::TASK_FOLLOW_TO_OFFSET_OF_ENTITY, ped, n.target, vec(0.f, -7.f, 0.f), tIn ? 3.0f : 1.0f, -1, 4.0f, TRUE, FALSE, FALSE, FALSE, FALSE);
            n.step = 2;
        }
        return;
    }
    case C_::Rob:
    case C_::Pickpocket: {
        if (!alive(n.target)) return endChain(n, "cible perdue");
        if (n.step == 0) {
            if (dist(nc, coords(n.target)) > 2.2f) {
                if (tm - n.warnedAt > 4000) vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, n.target, -1, 1.2f, n.chain == C_::Rob ? 3.0f : 1.0f), n.warnedAt = tm;
                return;
            }
            if (n.chain == C_::Rob) vh::invoke<void>(id::TASK_HANDS_UP, n.target, 8000, ped, -1, 0);
            vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, n.target, 3000, 0.f, 0.f, 0.f);
            n.step = 1, n.chainNext = tm + (n.chain == C_::Rob ? 4000 : 1500);
            return;
        }
        if (n.step == 1) {
            int m = int(vh::invoke<uint32_t>(id::GET_PED_MONEY, n.target));
            if (m <= 0 || m > 5000) m = n.chain == C_::Rob ? irand(40, 260) : irand(10, 90);
            vh::invoke<void>(id::SET_PED_MONEY, n.target, 0);
            if (n.chain == C_::Rob) vh::invoke<void>(id::TASK_FLEE_PED, n.target, ped, 0, 0);
            n.loot = m;
            vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, -1, 1.5f, n.chain == C_::Rob ? 3.0f : 1.0f);
            n.step = 2, n.warnedAt = tm;
            return;
        }
        if (dist(nc, pc) > 3.f) {
            if (tm - n.warnedAt > 4000) vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, -1, 1.5f, 2.0f), n.warnedAt = tm;
            return;
        }
        payPlayer(n.name, n.loot);
        return endChain(n, "butin rapporte");
    }
    case C_::Introduce: {
        if (!alive(n.target)) return endChain(n, "cible perdue");
        if (n.step == 0) {
            vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, n.target, -1, 1.5f, 1.0f);
            n.step = 1;
            return;
        }
        if (n.step == 1) {
            if (dist(nc, coords(n.target)) > 2.5f) return;
            vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, n.target, ped, 3000, 0.f, 0.f, 0.f);
            n.step = 2, n.chainNext = tm + 3000;
            return;
        }
        vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, p, -1, 1.5f, 1.0f);
        vh::invoke<void>(id::TASK_GO_TO_ENTITY, n.target, p, -1, 2.0f, 1.0f);
        return endChain(n, "presentation");
    }
    case C_::Lookout: {
        n.chainNext = tm + 2000;
        bool cops = vh::invoke<int>(id::GET_PLAYER_WANTED_LEVEL, p) > 0;
        for (const Ped& o : nearbyPeds(p))
            if (!cops && alive(o) && isCop(groupOf(o)) && dist(pc, coords(o)) < 60.f) cops = true;
        if (cops && tm - n.warnedAt > 30000) {
            n.warnedAt = tm;
            const std::string line = T3("Heads up, cops! Move!", "Attention, les flics ! Bouge de l\xC3\xA0 !", "Dikkat, polis! Ka\xC3\xA7 oradan!");
            g_sub = {n.name, line, 0xFF6B5BFF, tm + 4000};
            speak(n.voice, n.pitch, n.rate, line, voiceMode() == 1 ? n.voiceId : std::string(), "urgent, alarmed, shouting", n.bucket, n.ped, "scared");
        }
        return;
    }
    default: return;
    }
}

// Suivre le joueur a pied et en voiture ; combat durable ; rendre les PNJ dont on ne s'occupe plus.
void updateNpcs() {
    const Ped p = me();
    if (!exists(p)) return;
    const uint64_t t = now();
    const Vector3 pc = coords(p);
    for (size_t i = 0; i < g_npcs.size();) {
        Npc& n = g_npcs[i];
        if (!exists(n.ped)) {
            g_npcs.erase(g_npcs.begin() + long(i));
            continue;
        }
        const bool dead = vh::invoke<bool>(id::IS_PED_DEAD_OR_DYING, n.ped, TRUE);
        const float d = dist(pc, coords(n.ped));
        if (dead || (d > 150.f && n.chain == Npc::Chain::None)) {
            if (n.mission) letGo(n, false);
            if (dead || d > 300.f) {
                g_npcs.erase(g_npcs.begin() + long(i));
                continue;
            }
        }
        stepChain(n);
        const bool fighting = combatTick(n, t);
        const bool follows = n.mode == Mode::Following || n.mode == Mode::Bodyguard;
        if (follows && n.emoteUntil && t >= n.emoteUntil) n.emoteUntil = 0, startFollow(n);  // fin de l'animation : il reprend
        if (follows && !fighting && n.chain == Npc::Chain::None && !n.emoteUntil && t >= n.nextFollow && t >= n.stepOutUntil) {
            n.nextFollow = t + 1500;
            const bool pIn = inVehicle(p), nIn = inVehicle(n.ped);
            if (pIn && !nIn) {
                const Vehicle v = vehicleOf(p);
                const int s = freePassengerSeat(v);
                if (s != -2) {
                    // assis d'office s'il est tout pres et n'y arrive pas seul (Kerosene fait de meme pour ses gardes)
                    if (n.veh == v && d < 5.f && t > n.chainNext) vh::invoke<void>(id::SET_PED_INTO_VEHICLE, n.ped, v, s);
                    else enterVehicle(n.ped, v, s, true), n.veh = v, n.chainNext = t + 12000;
                    n.nextFollow = t + 4000;
                }
            } else if (!pIn && nIn && !n.stayInCar) {
                vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, n.ped, 0, 0);
                n.nextFollow = t + 3000;
            } else if (!pIn && !nIn && d > 3.5f) {
                startFollow(n);
            }
        }
        // monte dans ta voiture (enter_car) : assis d'office s'il est colle a la portiere et n'y arrive pas
        if (n.mode == Mode::Acting && n.veh.valid() && n.chain == Npc::Chain::None && n.nextFollow && t > n.nextFollow && exists(n.veh) &&
            !inVehicle(n.ped) && dist(coords(n.ped), coords(n.veh)) < 4.f) {
            const int s = freePassengerSeat(n.veh);
            if (s != -2) vh::invoke<void>(id::SET_PED_INTO_VEHICLE, n.ped, n.veh, s);
            n.nextFollow = 0;
        }
        // conversation finie depuis 40 s (et pas de suivi / poste / combat / enchainement) : il retourne a sa vie
        if ((n.mode == Mode::Listening || n.mode == Mode::Acting) && n.chain == Npc::Chain::None && !n.nemesis && !n.foe.valid() &&
            n.lastTalk && t - n.lastTalk > 40000 && t > n.posted && n.ped != g_talkTo)
            letGo(n, true);
        if (n.mode == Mode::Gone && n.chain == Npc::Chain::None && n.lastTalk && t - n.lastTalk > 15000) letGo(n, false);
        ++i;
    }
    if (g_talkTo.valid() && !g_recording && !g_waiting) {
        Npc* n = findNpc(g_talkTo);
        if (!n || t - n->lastTalk > 40000) g_talkTo = Entity{};
    }
}

// Fibre des actions qui attendent le jeu (armes, argent, renforts) : la fibre principale continue d'afficher.
void actionFiber() {
    while (true) {
        if (!g_gameJobs.empty()) {
            std::function<void()> job = std::move(g_gameJobs.front());
            g_gameJobs.pop_front();
            job();
        }
        WAIT(0);
    }
}
