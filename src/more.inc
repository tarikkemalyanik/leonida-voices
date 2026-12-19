// Le reste des actions de ViceNET (MIT, github.com/trevaun23/ViceNET), refaites pour ce mod : dettes et racket, couple,
// tenue et objets, voiture a soi, commissions, surnoms, formation du groupe, ivresse, style de combat, bande.
// Inclus apres living.inc.

int g_formation = 0;  // 0 en vrac, 1 en ligne, 2 en file, 3 en V, 4 en cercle
float g_spacing = 2.f;
int g_pace = 0;  // 0 comme toi, 1 marche, 2 course, 3 sprint
std::vector<uint64_t> g_seenCars;               // modeles de voitures vus autour (voiture d'un PNJ croise a pied)
std::vector<std::pair<uint32_t, uint32_t>> g_gangs;  // bandes que le joueur a rejointes : (leur groupe, celui du joueur)

std::string lowerStr(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}
bool hasWord(const std::string& s, std::initializer_list<const char*> words) {
    const std::string l = lowerStr(s);
    for (const char* w : words)
        if (l.find(w) != std::string::npos) return true;
    return false;
}
void remember(Npc& n, const std::string& s) {
    if (s.empty()) return;
    n.notes.push_back(s.substr(0, 120));
    if (n.notes.size() > 12) n.notes.erase(n.notes.begin());
}
const char* drunkWord(float v) {
    return v >= 90 ? "wasted" : v >= 70 ? "very drunk" : v >= 45 ? "drunk" : v >= 20 ? "buzzed" : v > 0.5f ? "tipsy" : "sober";
}

// Place de chacun dans le groupe (formation) et allure.
Vector3 followOffset(const Npc& n) {
    int i = 0, count = 0;
    for (const Npc& o : g_npcs) {
        if (o.mode != Mode::Following && o.mode != Mode::Bodyguard) continue;
        if (&o == &n) i = count;
        ++count;
    }
    const float sp = g_spacing, side = (i % 2) ? -1.f : 1.f, k = float(i / 2 + 1);
    switch (g_formation) {
    case 1: return vec(side * sp * k, 0.f, 0.f);
    case 2: return vec(0.f, -sp * float(i + 1), 0.f);
    case 3: return vec(side * sp * k * 0.8f, -sp * k, 0.f);
    case 4: {
        const float a = 3.14159f + 6.28318f * float(i) / float(std::max(count, 1));
        return vec(std::sin(a) * sp * 1.3f, std::cos(a) * sp * 1.3f, 0.f);
    }
    }
    return vec(side * 0.9f, -1.3f - 0.9f * float(i / 2), 0.f);
}
float followSpeed(const Npc& n) {
    if (g_pace) return g_pace == 1 ? 1.0f : g_pace == 2 ? 2.0f : 3.0f;
    return n.hurry ? 3.0f : n.slow ? 1.0f : 1.6f;
}
void refollowAll() {
    for (Npc& o : g_npcs)
        if ((o.mode == Mode::Following || o.mode == Mode::Bodyguard) && o.chain == Npc::Chain::None && !o.emoteUntil && alive(o.ped)) startFollow(o);
}

bool deletePed(const Ped& p) {
    if (!exists(p) || p == me()) return false;
    vh::invoke<void>(id::SET_ENTITY_AS_MISSION_ENTITY, p, TRUE, TRUE);
    alignas(16) Entity ref = p;
    vh::invoke<void>(id::DELETE_PED, reinterpret_cast<uint64_t>(&ref));
    return !exists(p);
}

// Attente d'une tache qui se fait ailleurs (voiture qui arrive, commission) : les actions suivantes patientent.
void waitChain(Npc& n, const char* act, uint64_t ms) {
    startChain(n, Npc::Chain::Wait, act);
    n.waitUntil = now() + ms;
}
void endWait(const Ped& ped, const char* act, const char* why) {
    Npc* m = findNpc(ped);
    if (m && m->chain == Npc::Chain::Wait && m->chainAct == act) endChain(*m, why);
}

// ---------------------------------------------------------------------------------------------------------------
// Appeler la police : une vraie patrouille vient sur place (en voiture de police si on en a vu une, sinon a pied), et
// s'occupe de la personne signalee. Pas d'avis de recherche pour le joueur.
// ---------------------------------------------------------------------------------------------------------------
std::vector<uint64_t> g_copModels, g_copCars;  // flics et voitures de police vus dans le coin
bool g_copsBusy = false;

void releaseEntity(const Entity& e) {
    if (!e.valid() || !exists(e)) return;
    alignas(16) Entity ref = e;
    vh::invoke<void>(id::SET_PED_AS_NO_LONGER_NEEDED, reinterpret_cast<uint64_t>(&ref));
}

void callCops(const Ped& caller, const Ped& suspect) {
    if (g_copsBusy) return status(T3("The police are already on their way", "La police est d\xC3\xA9j\xC3\xA0 en route", "Polis zaten yolda"), 5000);
    g_copsBusy = true;
    status(T3("Calling the police...", "Appel \xC3\xA0 la police...", "Polis aran\xC4\xB1yor..."), 5000);
    longJob([caller, suspect] {
        WAIT(5000);  // le temps de l'appel
        const Ped p = me();
        const Vector3 scene = exists(caller) ? coords(caller) : coords(p);
        // ils arrivent de derriere le joueur, a ~90 m, sur la route
        const Vector3 f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, p);
        Vector3 at = roadNear(vec(scene.x - f.x * 90.f, scene.y - f.y * 90.f, scene.z), scene.z);
        if (flat(at, scene) < 35.f) at = roadNear(vec(scene.x + f.x * 90.f, scene.y + f.y * 90.f, scene.z), scene.z);
        auto pick = [](const std::vector<uint64_t>& v, uint64_t dflt) { return v.empty() ? dflt : v[size_t(irand(0, int(v.size()) - 1))]; };
        const uint64_t models[2] = {pick(g_copModels, 0x94158a5f6b0c450aull), pick(g_copModels, 0x1a9f44711fcc6bceull)};  // dispatch Vice Beach h/f
        Vehicle car;
        if (!g_copCars.empty()) {
            const uint64_t cm = pick(g_copCars, 0);
            if (spawnVehicle(cm, at, 0.f, &car) && car.valid()) vh::invoke<void>(id::SET_ENTITY_AS_MISSION_ENTITY, car, TRUE, TRUE);
            else logf("police : la voiture %016llX n'est pas apparue, ils viennent a pied", (unsigned long long)cm), car = Vehicle{};
        }
        Ped cops[2];
        int made = 0;
        for (int i = 0; i < 2; ++i) {
            std::string why;
            const Vector3 c = car.valid() ? coords(car) : at;
            if (!vspawn::ped(models[i], vec(c.x + 1.5f * i + 2.f, c.y + 1.f, c.z + 0.3f), 0.f, &cops[i], &why)) {
                logf("police : agent %d pas cree (%s)", i + 1, why.c_str());
                continue;
            }
            ++made;
            vh::invoke<void>(id::SET_ENTITY_AS_MISSION_ENTITY, cops[i], TRUE, TRUE);
            // ils ne reagissent qu'a leurs ordres : sinon le moindre coup de feu du coin les fait tirer sur tout le monde
            vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, cops[i], TRUE);
            vh::invoke<void>(id::SET_PED_KEEP_TASK, cops[i], TRUE);
            if (car.valid()) vh::invoke<void>(id::SET_PED_INTO_VEHICLE, cops[i], car, i == 0 ? -1 : 0);
        }
        if (!made) {
            g_copsBusy = false;
            if (car.valid()) releaseEntity(car);
            return status(T3("The police aren't coming", "La police ne vient pas", "Polis gelmiyor"), 5000);
        }
        logf("police : %d agent(s) %s, a %.0f m de la scene", made, car.valid() ? "en voiture" : "a pied", flat(at, scene));
        status(T3("The police are on their way", "La police arrive", "Polis geliyor"), 6000);
        if (car.valid() && cops[0].valid()) driveTo(cops[0], car, scene, true);
        else
            for (const Ped& c : cops)
                if (c.valid()) vh::invoke<void>(id::TASK_GO_TO_ENTITY, c, exists(caller) ? caller : p, 60000, 6.f, 2.0f);
        // en route (60 s au plus)
        for (int i = 0; i < 600; ++i) {
            const Ped lead = cops[0].valid() && alive(cops[0]) ? cops[0] : cops[1];
            if (!lead.valid() || !alive(lead)) break;
            if (dist(coords(lead), scene) < (car.valid() ? 20.f : 10.f)) break;
            WAIT(100);
        }
        if (car.valid())
            for (const Ped& c : cops)
                if (c.valid() && alive(c)) vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, c, 0, 0);
        WAIT(car.valid() ? 2500 : 0);
        bool target = suspect.valid() && exists(suspect) && !downed(suspect);
        // suspect arme ou qui se bat : ils le neutralisent ; sinon ils l'arretent (menottes), sans tirer
        const bool armed = target && (vh::invoke<bool>(id::IS_PED_ARMED, suspect, 6) || vh::invoke<bool>(id::IS_PED_IN_COMBAT, suspect, p) ||
                                      vh::invoke<bool>(id::IS_PED_SHOOTING, suspect));
        auto patrol = [&] {
            for (const Ped& c : cops)
                if (c.valid() && alive(c)) vh::invoke<void>(id::TASK_WANDER_IN_AREA, c, scene, 20.f, 2.f, 4.f, FALSE);
        };
        if (!target) patrol();
        else
            for (int i = 0; i < 2; ++i) {
                const Ped& c = cops[i];
                if (!c.valid() || !alive(c)) continue;
                if (armed) vh::invoke<void>(id::TASK_COMBAT_PED, c, suspect, 0u, 0, 0, 0);
                else if (i == 0 || !cops[0].valid()) arrestJob(c, suspect, T3("The police", "La police", "Polis"));
                else vh::invoke<void>(id::TASK_GO_TO_ENTITY, c, suspect, -1, 2.5f, 1.0f);  // le collegue couvre
            }
        logf("police : sur place, %s", !target ? "personne a arreter, ils patrouillent" : armed ? "suspect arme : ils le neutralisent" : "ils arretent le suspect");
        status(T3("The police have arrived", "La police est sur place", "Polis geldi"), 5000);
        g_copsBusy = false;  // sur place : on peut deja en rappeler d'autres
        for (int i = 0; i < 180; ++i) {  // 90 s, puis le jeu les reprend
            if (target && (!exists(suspect) || downed(suspect) || safe<bool>(id::IS_PED_CUFFED, suspect))) {
                target = false;
                logf("police : suspect %s, ils patrouillent", exists(suspect) && alive(suspect) ? "maitrise" : "a terre");
                patrol();
            }
            WAIT(500);
        }
        for (const Ped& c : cops)
            if (c.valid() && exists(c)) vh::invoke<void>(id::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, c, FALSE), releaseEntity(c);
        if (car.valid()) releaseEntity(car);
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Sa voiture : celle avec laquelle on l'a vu rouler, sinon une voiture comme celles du coin, amenee sur la route a cote.
// ---------------------------------------------------------------------------------------------------------------
void ownCarJob(Ped ped) {
    gameJob([ped] {
        Npc* m = findNpc(ped);
        if (!m || !alive(ped)) return;
        Vehicle v;
        if (m->ownCar.valid() && exists(m->ownCar) && dist(coords(m->ownCar), coords(ped)) < 90.f && !seatPed(m->ownCar, -1).valid()) v = m->ownCar;
        else {
            uint64_t model = m->carModel;
            if (!model && !g_seenCars.empty()) model = g_seenCars[size_t(irand(0, int(g_seenCars.size()) - 1))];
            if (!model) {
                status(fmt(T3("%s has no car around here", "%s n'a pas de voiture par ici", "%s: buralarda arabas\xC4\xB1 yok"), m->name.c_str()), 6000);
                return endWait(ped, "use_own_car", "pas de voiture");
            }
            const Vector3 c = coords(ped), f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, ped);
            const Vector3 at = roadNear(vec(c.x + f.x * 14.f, c.y + f.y * 14.f, c.z), c.z);
            Vehicle made;
            if (!spawnVehicle(model, at, 0.f, &made) || !made.valid()) {
                logf("voiture de %s : le jeu ne l'a pas fait apparaitre (%016llX)", m->name.c_str(), (unsigned long long)model);
                status(fmt(T3("%s's car isn't around", "La voiture de %s n'est pas l\xC3\xA0", "%s: arabas\xC4\xB1 burada de\xC4\x9Fil"), m->name.c_str()), 6000);
                return endWait(ped, "use_own_car", "voiture pas apparue");
            }
            vh::invoke<void>(id::SET_ENTITY_AS_MISSION_ENTITY, made, TRUE, TRUE);
            m = findNpc(ped);
            if (!m) return;
            m->ownCar = made, m->carModel = model, v = made;
            logf("voiture de %s : apparue sur la route a %.0f m", m->name.c_str(), dist(coords(made), coords(ped)));
        }
        m = findNpc(ped);
        if (!m || m->chain != Npc::Chain::Wait || m->chainAct != "use_own_car") return;  // ordre change entre-temps
        m->veh = v;
        enterVehicle(ped, v, -1, false, false);
        startChain(*m, Npc::Chain::StealCar, "use_car");  // finit "au volant", puis la suite
    });
}

// Il emmene quelqu'un (ou s'en va) : le passager monte, puis il roule.
void startRide(Npc& n, const Ped& pax, const std::string& place, bool leaving) {
    const Vehicle v = inVehicle(n.ped) ? vehicleOf(n.ped) : n.veh;
    n.rideVeh = v, n.ridePax = pax, n.ridePlace = place, n.leaving = leaving, n.rideStage = 1;
    if (pax.valid() && alive(pax) && !inVehicle(pax)) {
        const int s = freePassengerSeat(v);
        if (s != -2) enterVehicle(pax, v, s, false);
    }
    waitChain(n, "ride", 25000);
}

// ---------------------------------------------------------------------------------------------------------------
// Commission : aller dire quelque chose a quelqu'un d'autour, puis revenir
// ---------------------------------------------------------------------------------------------------------------
void deliverJob(Ped ped, Ped t, std::string msg) {
    g_animJobs.push_back([ped, t, msg] {
        auto stopped = [&] {
            const Npc* m = findNpc(ped);
            return !m || m->errandStop || !alive(ped) || !alive(t);
        };
        vh::invoke<void>(id::CLEAR_PED_TASKS, ped, FALSE, FALSE);
        vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, t, 20000, 1.8f, 1.0f);
        const uint64_t until = now() + 20000;
        while (!stopped() && now() < until && dist(coords(ped), coords(t)) > 2.2f) WAIT(150);
        if (stopped() || dist(coords(ped), coords(t)) > 3.f) return endWait(ped, "deliver_message", "pas arrive");
        vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, ped, t, 4000, 0.f, 0.f, 0.f);
        if (!protectedPed(t)) vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, t, ped, 4000, 0.f, 0.f, 0.f);
        WAIT(1200);
        if (const Gesture* g = gestureOf("calm_gesture")) runGesture(ped, *g);
        if (stopped()) return endWait(ped, "deliver_message", "annule");
        const std::string from = findNpc(ped)->name;
        Npc& m = meet(t);  // peut deplacer g_npcs
        remember(m, from + " told you, from the player: " + msg);
        saveMemory(m);
        status(fmt(T3("%s passed your message to %s", "%s a transmis ton message \xC3\xA0 %s", "%s mesaj\xC4\xB1n\xC4\xB1 iletti (alan: %s)"), from.c_str(), m.name.c_str()), 6000);
        logf("commission : %s -> %s : %s", from.c_str(), m.name.c_str(), msg.c_str());
        if (Npc* g = findNpc(ped)) remember(*g, "you told " + m.name + ": " + msg);
        vh::invoke<void>(id::TASK_GO_TO_ENTITY, ped, me(), 20000, 2.0f, 1.0f);
        endWait(ped, "deliver_message", "message transmis");
    });
}

// Change de tenue : le meme, a la meme place, dans une autre tenue que le jeu choisit (l'ancien est retire).
void outfitJob(Ped ped) {
    longJob([ped] {
        for (int i = 0; i < 300 && g_player.speaking(audioKey(ped)); ++i) WAIT(50);  // il finit sa phrase
        WAIT(600);
        Npc* m = findNpc(ped);
        if (!m || !alive(ped) || inVehicle(ped)) return;
        const Vector3 c = coords(ped);
        const float h = vh::invoke<float>(id::GET_ENTITY_HEADING, ped);
        const uint64_t model = m->model ? m->model : vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, ped);
        Ped f;
        std::string why;
        if (!vspawn::ped(model, c, h, &f, &why)) {
            logf("tenue de %s : %s", m->name.c_str(), why.c_str());
            return status(T3("Couldn't change outfit", "Pas pu changer de tenue", "K\xC4\xB1yafet de\xC4\x9Fi\xC5\x9Ftirilemedi"));
        }
        m = findNpc(ped);
        if (!m) return void(deletePed(f));
        vh::invoke<void>(id::SET_ENTITY_AS_MISSION_ENTITY, f, TRUE, TRUE);
        vh::invoke<void>(id::SET_PED_MONEY, f, m->wallet);
        const uint32_t w = currentWeapon(ped);
        deletePed(ped);
        m->ped = f, m->mission = true, m->nextLips = 0, m->pose = 0, m->badPose.clear(), m->foe = Entity{};
        if (g_talkTo == ped) g_talkTo = f;
        if (w) giveWeapon(f, w, false);
        if (m->mode == Mode::Following || m->mode == Mode::Bodyguard) startFollow(*m);
        else vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, f, me(), 4000, 0.f, 0.f, 0.f);
        status(fmt(T3("%s changed outfit", "%s a chang\xC3\xA9 de tenue", "%s k\xC4\xB1yafetini de\xC4\x9Fi\xC5\x9Ftirdi"), m->name.c_str()), 5000);
        logf("tenue : %s change de tenue", m->name.c_str());
    });
}

// Objet donne a quelqu'un d'autour : il va le lui tendre (poignee de main), puis l'arme ou l'argent change de mains.
void handOverJob(Ped ped, Ped t, std::string item, int cash) {
    g_animJobs.push_back([ped, t, item, cash] {
        if (const PairAnim* pa = pairOf("handshake")) runPair(ped, t, *pa);
        Npc* g = findNpc(ped);
        if (!g || !alive(t)) return;
        const std::string from = g->name;
        std::string what = item;
        if (cash > 0) {
            g->wallet = std::max(0, g->wallet - cash);
            vh::invoke<void>(id::SET_PED_MONEY, ped, g->wallet);
            what = fmt("$%d", cash);
        } else if (const uint32_t w = currentWeapon(ped); w && (item.empty() || hasWord(item, {"gun", "weapon", "pistol", "rifle", "knife", "arme", "flingue"}))) {
            if (giveWeapon(t, w, true)) removeOneWeapon(ped, w);
            what = weaponName(w).empty() ? "a weapon" : weaponName(w);
        }
        Npc& m = meet(t);
        if (cash > 0) m.wallet += cash, vh::invoke<void>(id::SET_PED_MONEY, t, m.wallet);
        remember(m, from + " gave you " + what);
        if (Npc* gg = findNpc(ped)) remember(*gg, "you gave " + m.name + " " + what);
        status(fmt(T3("%s gives %s to %s", "%s donne %s \xC3\xA0 %s", "%s veriyor: %s (alan: %s)"), from.c_str(), what.c_str(), m.name.c_str()), 6000);
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Les actions (appelees par livingAct) ; true = connue
// ---------------------------------------------------------------------------------------------------------------
bool moreInstant(const std::string& a) {
    static const char* const k[] = {"lend_money", "borrow_money", "repay_player", "put_on_tab", "demand_payment", "forgive_debt", "extort",
                                    "hook_up", "ask_out", "propose", "accept_proposal", "call_off_engagement", "divorce",
                                    "open_relationship", "close_relationship", "confess_affair", "expose_affair", "forgive_affair",
                                    "take_off", "put_on", "accept_item", "give_nickname", "share_number", "set_formation", "set_pace",
                                    "set_combat_style", "drunk_more", "drunk_less", "sober_up", "set_drunk", "send_backup_home",
                                    "join_gang", "switch_seat", "change_destination", "change_outfit"};
    for (const char* x : k)
        if (a == x) return true;
    return false;
}

bool moreAct(Npc& n, const Act& r) {
    const std::string& a = r.name;
    const Ped ped = n.ped, p = me();
    const uint64_t t = now();
    const bool follows = n.mode == Mode::Following || n.mode == Mode::Bodyguard;
    // parametre texte : entre parentheses (place), sinon rien
    const bool placeIsNum = !r.place.empty() && r.place.find_first_not_of("0123456789 ") == std::string::npos;
    const std::string text = placeIsNum ? std::string() : r.place;
    auto say = [&](const char* f, const char* e, const char* tr, uint64_t ms = 6000) { status(fmt(T3(e, f, tr), n.name.c_str()), ms); };
    auto keep = [&] { saveMemory(n); };

    // ---- dettes (le joueur doit : owed > 0 ; il doit au joueur : owed < 0)
    if (a == "lend_money" || a == "repay_player") {
        const int want = r.n > 0 ? r.n : a == "repay_player" ? -n.owed : std::min(50, n.wallet);
        const int amount = std::clamp(want, 0, n.wallet);
        if (amount <= 0) return say("%s n'a pas l'argent", "%s doesn't have the money", "%s: paras\xC4\xB1 yok"), true;
        n.wallet -= amount;
        vh::invoke<void>(id::SET_PED_MONEY, ped, n.wallet);
        payPlayer(n.name, amount);
        n.owed += amount;
        if (a == "lend_money") remember(n, fmt("you lent the player $%d", amount));
        else remember(n, fmt("you paid the player back $%d", amount));
        if (n.owed <= 0) n.dueAt = 0;
        return keep(), true;
    }
    if (a == "borrow_money") {
        const int amount = r.n > 0 ? r.n : 50;
        chargePlayer(n, amount, [ped, amount] {
            if (Npc* m = findNpc(ped)) m->owed -= amount, remember(*m, fmt("you borrowed $%d from the player", amount)), saveMemory(*m);
        });
        return true;
    }
    if (a == "put_on_tab" || a == "extort") {
        const int amount = r.n > 0 ? r.n : a == "extort" ? 100 : 20;
        n.owed += amount;
        if (a == "extort") {
            n.dueAt = t + 180000;
            armIfNeeded(ped);
            remember(n, fmt("you told the player to pay you $%d or else", amount));
            status(fmt(T3("%s is shaking you down: $%d within 3 min, or else", "%s te racke : %d $ dans 3 min, sinon...",
                          "%s sana hara\xC3\xA7 kesiyor: 3 dakikada %d $, yoksa..."), n.name.c_str(), amount), 7000);
        } else {
            remember(n, fmt("you put $%d on the player's tab", amount));
            status(fmt(T3("%s puts $%d on your tab (you owe $%d)", "%s te met %d $ sur ton ardoise (tu lui dois %d $)",
                          "%s hesab\xC4\xB1na %d $ yazd\xC4\xB1 (ona %d $ bor\xC3\xA7lusun)"), n.name.c_str(), amount, n.owed), 6000);
        }
        return keep(), true;
    }
    if (a == "demand_payment") {
        if (n.owed <= 0) return true;
        const int mins = std::clamp(r.n > 0 && r.n <= 60 ? r.n : 5, 1, 60);
        n.dueAt = t + uint64_t(mins) * 60000;
        remember(n, fmt("you told the player to pay back the $%d within %d min", n.owed, mins));
        status(fmt(T3("%s wants their $%d within %d min", "%s veut ses %d $ dans %d min", "%s %d $ istiyor, %d dakika i\xC3\xA7inde"), n.name.c_str(), n.owed, mins), 7000);
        return keep(), true;
    }
    if (a == "forgive_debt") {
        if (n.owed <= 0) return true;
        n.owed = r.n > 0 ? std::max(0, n.owed - r.n) : 0;
        if (!n.owed) n.dueAt = 0;
        remember(n, n.owed ? fmt("you let some of the debt go: the player still owes $%d", n.owed) : std::string("you forgave the player's debt"));
        status(fmt(T3("%s lets your debt go%s", "%s efface ta dette%s", "%s borcunu sildi%s"), n.name.c_str(),
                   n.owed ? T3(" in part", " en partie", " (bir k\xC4\xB1sm\xC4\xB1n\xC4\xB1)") : ""), 6000);
        return keep(), true;
    }

    // ---- couple
    auto setRel = [&](const char* rel, const char* frT, const char* enT, const char* trT, const char* note) {
        n.rel = rel;
        addContact(n);
        remember(n, note);
        keep();
        status(fmt(T3(enT, frT, trT), n.name.c_str()), 6000);
    };
    if (a == "hook_up") return setRel("lover", "%s et toi : sans prise de t\xC3\xAAte", "You and %s: no strings attached", "%s ile tak\xC4\xB1l\xC4\xB1yorsunuz, ciddi bir \xC5\x9F" "ey yok", "you and the player are lovers, nothing serious"), true;
    if (a == "accept_proposal") return setRel("engaged", "Tu es fianc\xC3\xA9(e) \xC3\xA0 %s", "You're engaged to %s", "%s ile ni\xC5\x9F" "anland\xC4\xB1n", "you said yes: you're engaged to the player"), true;
    if (a == "call_off_engagement") return setRel("dating", "%s annule les fian\xC3\xA7" "ailles", "%s called off the engagement", "%s ni\xC5\x9F" "an\xC4\xB1 att\xC4\xB1", "you called off the engagement"), true;
    if (a == "divorce") return setRel("ex", "%s et toi avez divorc\xC3\xA9", "You and %s are divorced", "%s ile bo\xC5\x9F" "and\xC4\xB1n\xC4\xB1z", "you divorced the player"), true;
    if (a == "ask_out") return remember(n, "you asked the player out"), keep(), true;
    if (a == "propose") return remember(n, "you asked the player to marry you"), keep(), say("%s te demande en mariage", "%s proposed to you", "%s sana evlenme teklif etti"), true;
    if (a == "open_relationship" || a == "close_relationship") {
        n.openRel = a == "open_relationship";
        remember(n, n.openRel ? "you and the player can see other people" : "you and the player are exclusive again");
        keep();
        return say(n.openRel ? "Couple libre avec %s" : "Plus de couple libre avec %s", n.openRel ? "Open relationship with %s" : "Exclusive again with %s",
                   n.openRel ? "%s ile art\xC4\xB1k a\xC3\xA7\xC4\xB1k ili\xC5\x9Fki" : "%s ile yine sadece ikiniz"), true;
    }
    if (a == "confess_affair") return remember(n, "you confessed to the player that you cheated"), keep(), say("%s avoue t'avoir tromp\xC3\xA9(e)", "%s confessed to cheating", "%s seni aldatt\xC4\xB1\xC4\x9F\xC4\xB1n\xC4\xB1 itiraf etti"), true;
    if (a == "expose_affair") {
        const std::string who = text.empty() ? "the player" : text;
        remember(n, "you know " + who + " cheated");
        if (who == "the player" || hasWord(who, {"player", "you", "toi"})) n.trust = std::max(-5, n.trust - 2);
        return keep(), true;
    }
    if (a == "forgive_affair") {
        remember(n, "you forgave the player for cheating");
        n.trust = std::min(5, n.trust + 1);
        return keep(), say("%s te pardonne", "%s forgives you", "%s seni affetti"), true;
    }

    // ---- tenue et objets
    if (a == "change_outfit") {
        if (inVehicle(ped) || (n.outfitAt && t - n.outfitAt < 600000)) return logf("tenue de %s : pas maintenant", n.name.c_str()), true;
        n.outfitAt = t;
        outfitJob(ped);
        return true;
    }
    if (a == "take_off") {
        vh::invoke<void>(id::KNOCK_OFF_PED_PROP, ped, TRUE, TRUE, TRUE, TRUE);
        if (!text.empty()) remember(n, "you took off your " + text);
        return true;
    }
    if (a == "put_on") return remember(n, "you put on your " + (text.empty() ? std::string("things") : text)), true;
    if (a == "give_item_to") {
        const Ped other = nearTarget(r.tgt);
        if (!other.valid() || !alive(other)) return logf("give_item_to : cible %d inconnue", r.tgt), true;
        const int cash = r.n > 0 ? std::min(r.n, n.wallet) : hasWord(text, {"$", "money", "cash", "dollar", "argent"}) ? std::min(20, n.wallet) : 0;
        n.pose = 0, n.poseAt = n.emoteUntil = t + 16000;
        handOverJob(ped, other, text, cash);
        return true;
    }
    if (a == "accept_item") {
        if (r.n > 0 || hasWord(text, {"$", "money", "cash", "dollar", "argent"})) {
            Act m = r;
            m.name = "take_money";
            applyOne(n, m);
        } else if (currentWeapon(p) && (text.empty() || hasWord(text, {"gun", "weapon", "pistol", "rifle", "knife", "arme", "flingue"}))) {
            npcTakesWeapon(n);
        } else {
            remember(n, "the player gave you " + (text.empty() ? std::string("something") : text));
            if (const PairAnim* pa = pairOf("handshake")) {
                const PairAnim copy = *pa;
                g_animJobs.push_back([ped, copy] { runPair(ped, me(), copy); });
            }
        }
        return true;
    }

    // ---- voiture
    if (a == "use_own_car" || a == "follow_in_car") {
        if (a == "follow_in_car") {
            n.carFollow = true, n.posted = t + 3600000, n.carTarget = Entity{};
            if (follows) n.mode = Mode::Acting;  // plus de suivi a pied (il descendrait de voiture)
        }
        if (isDriving(n)) {
            if (a == "follow_in_car") n.nextCarFollow = 0;
            return true;
        }
        waitChain(n, "use_own_car", 60000);
        if (a == "follow_in_car") n.resumeMode = Mode::Idle;  // il ne revient pas a pied a la fin
        ownCarJob(ped);
        return true;
    }
    if (a == "switch_seat") {
        const Vehicle v = inVehicle(ped) ? vehicleOf(ped) : Vehicle{};
        if (!v.valid()) return true;
        int cur = -3;
        for (int s = -1; s < 8; ++s)
            if (seatPed(v, s) == ped) { cur = s; break; }
        int maxp = vh::invoke<int>(id::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS, v);
        if (maxp < 1 || maxp > 15) maxp = 3;
        auto freeSeat = [&](int s) { return !seatPed(v, s).valid(); };
        int want = r.n > 0 && r.n < maxp ? r.n : -3;
        if (hasWord(text, {"driver", "wheel", "volant"})) want = -1;
        if (want == -3 || !freeSeat(want)) {
            want = -3;
            for (int k = 1; k <= maxp && want == -3; ++k) {
                const int s = (cur + k + maxp) % maxp;
                if (s != cur && freeSeat(s)) want = s;
            }
        }
        if (want == -3 || want == cur || !freeSeat(want)) return true;
        if (cur == 0 && want == -1) vh::invoke<void>(id::TASK_SHUFFLE_TO_NEXT_VEHICLE_SEAT, ped, v, 0);
        else vh::invoke<void>(id::SET_PED_INTO_VEHICLE, ped, v, want);
        return true;
    }
    if (a == "step_out") {
        if (!inVehicle(ped)) return true;
        const int mins = std::clamp(r.n > 0 ? r.n : 5, 1, 10);
        n.stepOutUntil = t + uint64_t(mins) * 60000;
        n.stayInCar = false;
        vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, ped, 0, 0);
        return true;
    }
    if (a == "change_destination") {
        if (n.chain == Npc::Chain::Drive || n.chain == Npc::Chain::Chauffeur) {
            n.chainPlace = r.place;
            n.hasDest = false;
            refreshDrive(n);
            logf("%s : nouvelle destination %s", n.name.c_str(), r.place.c_str());
        } else {
            Act m = r;
            m.name = "drive_to";
            applyOne(n, m);
        }
        return true;
    }
    if (a == "give_ride_to" || a == "leave_in_own_car") {
        const bool leaving = a == "leave_in_own_car";
        const Ped pax = nearTarget(r.tgt);
        if (isDriving(n) || (n.veh.valid() && exists(n.veh) && dist(coords(n.veh), coords(ped)) < 25.f)) {
            if (!isDriving(n)) enterVehicle(ped, n.veh, -1, false, false);
            startRide(n, pax, r.place, leaving);
            return true;
        }
        if (!leaving) return say("%s n'a pas de voiture sous la main", "%s has no car at hand", "%s: elinin alt\xC4\xB1nda araba yok"), true;
        // a pied : il va chercher sa voiture, puis s'en va avec
        waitChain(n, "use_own_car", 60000);
        n.resumeMode = Mode::Idle;
        Act next = r;
        next.name = "leave_in_own_car";
        n.queue.insert(n.queue.begin(), next);
        ownCarJob(ped);
        return true;
    }

    // ---- social
    if (a == "give_nickname") {
        if (text.empty()) return true;
        const Ped other = nearTarget(r.tgt);
        if (other.valid() && alive(other) && r.tgt > 0) {
            const std::string from = n.name;
            gameJob([ped, other, from, text] {  // meet() peut deplacer g_npcs : hors de applyOne
                if (!alive(other)) return;
                Npc& m = meet(other);
                m.aka = text;
                remember(m, from + " calls you " + text);
                const std::string got = m.name;
                if (Npc* g = findNpc(ped)) remember(*g, "you call " + got + " '" + text + "'");
            });
            return true;
        }
        n.nick = text;
        remember(n, "you call the player '" + text + "'");
        status(fmt(T3("%s now calls you \"%s\"", "%s t'appelle maintenant \xC2\xAB %s \xC2\xBB", "%s art\xC4\xB1k sana \"%s\" diyor"), n.name.c_str(), text.c_str()), 6000);
        return keep(), true;
    }
    if (a == "share_number") {
        const Ped other = nearTarget(r.tgt);
        if (!other.valid() || !alive(other)) return logf("share_number : cible %d inconnue", r.tgt), true;
        const std::string from = n.name;
        gameJob([ped, other, from] {  // meet() peut deplacer g_npcs : hors de applyOne
            if (!alive(other)) return;
            Npc& m = meet(other);
            if (m.rel.empty() || m.rel == "ex") m.rel = "contact";
            addContact(m);
            remember(m, from + " gave the player your number");
            saveMemory(m);
            const std::string got = m.name;
            if (Npc* g = findNpc(ped)) remember(*g, "you gave the player " + got + "'s number");
            status(fmt(T3("%s gave you %s's number (F3 > Contacts)", "%s t'a donn\xC3\xA9 le num\xC3\xA9ro de %s (F3 > Contacts)", "%s sana bir numara verdi: %s (F3 > Rehber)"), from.c_str(), got.c_str()), 7000);
        });
        return true;
    }
    if (a == "deliver_message") {
        const Ped other = nearTarget(r.tgt);
        if (!other.valid() || !alive(other) || inVehicle(ped)) return logf("deliver_message : cible %d inconnue", r.tgt), true;
        // le message : entre parentheses s'il fait une phrase, sinon ce que le joueur vient de dire
        std::string msg = std::count(text.begin(), text.end(), ' ') >= 2 ? text : std::string();
        if (msg.empty() && !n.hist.empty()) msg = n.hist.back().heard;
        if (msg.empty()) msg = "the player says hi";
        n.errandStop = false;
        waitChain(n, "deliver_message", 45000);
        deliverJob(ped, other, msg);
        return true;
    }
    if (a == "cancel_errand") {
        n.errandStop = true, n.carFollow = false, n.rideStage = 0;
        n.queue.clear();
        if (n.chain != Npc::Chain::None) endChain(n, "annule");
        vh::invoke<void>(id::CLEAR_PED_TASKS, ped, FALSE, FALSE);
        return true;
    }
    if (a == "use_nearby") {  // le distributeur, le banc, le comptoir... le plus proche (le jeu choisit)
        if (inVehicle(ped)) return true;
        vh::invoke<void>(id::CLEAR_PED_TASKS, ped, FALSE, FALSE);
        safe<void>(id::TASK_USE_NEAREST_SCENARIO_TO_COORD, ped, coords(ped), 25.f, -1, FALSE, TRUE, FALSE, FALSE);
        vh::invoke<void>(id::SET_PED_KEEP_TASK, ped, TRUE);
        n.pose = 0;
        if (follows) n.emoteUntil = t + 40000;
        else n.mode = Mode::Scenario, n.posted = t + 90000;
        if (!text.empty()) remember(n, "you went to get " + text);
        return true;
    }

    // ---- groupe
    if (a == "set_formation") {
        static const char* const kinds[] = {"loose", "line", "column", "wedge", "circle"};
        for (int i = 0; i < 5; ++i)
            if (hasWord(text, {kinds[i]})) g_formation = i;
        if (hasWord(text, {"v ", "arrow", "fleche"}) || text == "v") g_formation = 3;
        if (hasWord(text, {"file", "single"})) g_formation = 2;
        if (r.n >= 1 && r.n <= 6) g_spacing = float(r.n);
        refollowAll();
        static const char* const frN[] = {"en vrac", "en ligne", "en file", "en V", "en cercle"};
        static const char* const trN[] = {"da\xC4\x9F\xC4\xB1n\xC4\xB1k", "yan yana", "arka arkaya", "V d\xC3\xBCzeni", "\xC3\xA7" "ember"};
        status(fmt(T3("Group formation: %s", "Le groupe se met %s", "Grup dizili\xC5\x9Fi: %s"), T3(kinds[g_formation], frN[g_formation], trN[g_formation])), 5000);
        return true;
    }
    if (a == "set_pace") {
        g_pace = hasWord(text, {"sprint"}) ? 3 : hasWord(text, {"run", "cour"}) ? 2 : hasWord(text, {"walk", "march"}) ? 1 : 0;
        refollowAll();
        return true;
    }
    if (a == "set_combat_style") {
        const bool aggro = hasWord(text, {"aggress", "agress"}), careful = hasWord(text, {"cautio", "prud", "careful"});
        n.cstyle = aggro ? 1 : careful ? 2 : 0;
        vh::invoke<void>(id::SET_PED_COMBAT_ATTRIBUTES, ped, 7, aggro);    // toujours se battre
        vh::invoke<void>(id::SET_PED_COMBAT_ATTRIBUTES, ped, 43, aggro);   // ne fuit pas le combat
        vh::invoke<void>(id::SET_PED_COMBAT_ATTRIBUTES, ped, 8, careful);  // fuit quand ca tourne mal
        return true;
    }
    if (a == "drunk_more" || a == "drunk_less" || a == "sober_up" || a == "set_drunk") {
        const float before = n.drunk;
        if (a == "drunk_more") n.drunk += r.n > 0 ? float(r.n) : 12.f;
        else if (a == "drunk_less") n.drunk -= r.n > 0 ? float(r.n) : 10.f;
        else if (a == "sober_up") n.drunk = 0;
        else n.drunk = float(r.n);
        n.drunk = std::clamp(n.drunk, 0.f, 100.f);
        n.drunkAt = t;
        if (strcmp(drunkWord(before), drunkWord(n.drunk)) != 0) logf("ivresse : %s %s (%.0f)", n.name.c_str(), drunkWord(n.drunk), n.drunk);
        return true;
    }
    if (a == "send_backup_home") {
        int sent = 0;
        const Entity lead = n.lead.valid() ? n.lead : ped;
        for (Npc& m : g_npcs) {
            if (!(m.lead == lead || (n.lead.valid() && m.ped == ped)) || !alive(m.ped)) continue;
            m.aggro = m.defend = m.copHunter = false, m.foe = Entity{};
            m.mode = Mode::Gone, m.lastTalk = t;
            vh::invoke<void>(id::CLEAR_PED_TASKS, m.ped, FALSE, FALSE);
            vh::invoke<void>(id::TASK_WANDER_STANDARD, m.ped, 10.f, 10);
            ++sent;
        }
        if (sent) status(fmt(T3("%s's backup heads home", "Les renforts de %s rentrent chez eux", "%s: destek ekibi evine d\xC3\xB6n\xC3\xBCyor"), n.name.c_str()), 5000);
        return true;
    }
    if (a == "join_gang") {
        const uint32_t g = vh::invoke<uint32_t>(id::GET_PED_RELATIONSHIP_GROUP_HASH, ped), pg = vh::invoke<uint32_t>(id::GET_PED_RELATIONSHIP_GROUP_HASH, p);
        // une vraie bande seulement (GTA VI range aussi les passants par style : GEN_POP, CITY_URBAN, TOURIST_YOUNG...)
        const std::string gn = groupOf(ped);
        const bool gang = g != pg && (gn.find("GANG") != std::string::npos || gn.find("MAFIA") != std::string::npos || gn == "DEALER");
        if (!gang) {
            remember(n, "the player wanted to join your crew, but you're not in a gang");
            return say("%s n'est dans aucune bande", "%s isn't in a gang", "%s bir \xC3\xA7" "eteye \xC3\xBCye de\xC4\x9Fil"), true;
        }
        vh::invoke<void>(id::SET_RELATIONSHIP_BETWEEN_GROUPS, 1, g, pg);
        vh::invoke<void>(id::SET_RELATIONSHIP_BETWEEN_GROUPS, 1, pg, g);
        if (std::find(g_gangs.begin(), g_gangs.end(), std::make_pair(g, pg)) == g_gangs.end()) g_gangs.push_back({g, pg});
        remember(n, "the player joined your crew");
        keep();
        logf("bande : le joueur rejoint le groupe %08X de %s", g, n.name.c_str());
        return say("Tu fais partie de la bande de %s : ses potes ne t'attaquent plus", "You're in %s's crew: their people leave you alone", "Art\xC4\xB1k %s \xC3\xA7" "etesindesin: adamlar\xC4\xB1 sana dokunmaz"), true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// Ce qui tourne en continu : dettes a echeance, ivresse qui retombe, voiture qui te suit, trajets, sortie de voiture
// ---------------------------------------------------------------------------------------------------------------
void moreTick() {
    static uint64_t nextSlow = 0;
    const uint64_t t = now();
    if (g_paused) return;
    const Ped p = me();
    if (!exists(p)) return;
    const bool slow = t >= nextSlow;
    if (slow) {
        nextSlow = t + 2000;
        auto note = [](std::vector<uint64_t>& v, uint64_t m) {
            if (m && std::find(v.begin(), v.end(), m) == v.end()) {
                v.push_back(m);
                if (v.size() > 8) v.erase(v.begin());
            }
        };
        for (const Ped& o : nearbyPeds(p))  // flics du coin : ce sont eux que l'appel a la police fait venir
            if (exists(o) && isCop(groupOf(o)) && !inVehicle(o)) note(g_copModels, vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, o));
        for (const Vehicle& v : nearbyVehicles(p)) {  // modeles de voitures du coin (2 s)
            if (!exists(v) || !seatPed(v, -1).valid()) continue;
            if (isCop(groupOf(seatPed(v, -1)))) note(g_copCars, vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, v));
            const uint64_t m = vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, v);
            if (m && std::find(g_seenCars.begin(), g_seenCars.end(), m) == g_seenCars.end()) {
                g_seenCars.push_back(m);
                if (g_seenCars.size() > 24) g_seenCars.erase(g_seenCars.begin());
            }
        }
        static uint64_t gangAt = 0;
        if (t >= gangAt) {  // le jeu peut remettre les relations entre groupes : on les remet toutes les 15 s
            gangAt = t + 15000;
            for (const auto& [g, pg] : g_gangs)
                vh::invoke<void>(id::SET_RELATIONSHIP_BETWEEN_GROUPS, 1, g, pg), vh::invoke<void>(id::SET_RELATIONSHIP_BETWEEN_GROUPS, 1, pg, g);
        }
    }
    for (Npc& n : g_npcs) {
        if (!alive(n.ped)) continue;
        if (slow) {
            if (!n.carModel && isDriving(n)) {  // vu au volant : c'est sa voiture
                n.ownCar = vehicleOf(n.ped);
                n.carModel = vh::invoke<uint64_t>(id::GET_ENTITY_MODEL, n.ownCar);
            }
            if (n.drunk > 0 && n.drunkAt) {  // il dessoule : 0,4 point par minute
                n.drunk = std::max(0.f, n.drunk - 0.4f * float(t - n.drunkAt) / 60000.f);
                n.drunkAt = t;
            }
        }
        // dette a rendre a temps
        if (n.dueAt && t >= n.dueAt) {
            n.dueAt = 0;
            if (n.owed > 0) {
                n.trust = std::max(-5, n.trust - 2);
                remember(n, fmt("the player didn't pay you the $%d in time", n.owed));
                saveMemory(n);
                status(fmt(T3("You didn't pay %s in time", "Tu n'as pas pay\xC3\xA9 %s \xC3\xA0 temps", "%s: zaman\xC4\xB1nda \xC3\xB6" "demedin"), n.name.c_str()), 7000);
                if (dist(coords(n.ped), coords(p)) < 35.f && !inVehicle(n.ped) && !n.foe.valid()) n.fists = true, engage(n, p);
            }
        }
        // sorti de la voiture quelques minutes : il remonte quand le temps est passe ou quand tu demarres
        if (n.stepOutUntil && (t >= n.stepOutUntil || (inVehicle(p) && vh::invoke<float>(id::GET_ENTITY_SPEED, vehicleOf(p)) > 4.f)))
            n.stepOutUntil = 0, n.nextFollow = 0;
        // il te suit dans sa voiture
        if (n.carFollow && n.chain == Npc::Chain::None && isDriving(n) && t >= n.nextCarFollow) {
            const Entity target = inVehicle(p) ? Entity(vehicleOf(p)) : Entity(p);
            if (target != n.carTarget || t - n.carFollowAt > 30000) {
                vh::invoke<void>(id::TASK_VEHICLE_FOLLOW, n.ped, vehicleOf(n.ped), target, 30.f, uint32_t(kFastStyle), 10, FALSE);
                n.carTarget = target, n.carFollowAt = t;
            }
            n.nextCarFollow = t + 2000;
            n.lastTalk = std::max(n.lastTalk, t - 30000);  // pas rendu a sa vie tant qu'il te suit
        }
        // trajet : le passager monte (25 s au plus), puis il roule ; a l'arrivee le passager descend
        if (n.rideStage == 1 && n.chain == Npc::Chain::Wait && n.chainAct == "ride") {
            const bool paxIn = !n.ridePax.valid() || !alive(n.ridePax) || (inVehicle(n.ridePax) && vehicleOf(n.ridePax) == n.rideVeh);
            if ((isDriving(n) && paxIn) || t >= n.waitUntil) {
                n.rideStage = 2;
                n.veh = n.rideVeh;
                if (n.ridePlace.empty() && n.leaving) {
                    endChain(n, "il s'en va", Mode::Gone);
                    vh::invoke<void>(id::TASK_VEHICLE_DRIVE_WANDER, n.ped, n.rideVeh, 18.f, uint32_t(kCalmStyle), FALSE);
                    n.rideStage = 0;
                } else {
                    n.chainPlace = n.ridePlace, n.fast = false;
                    startChain(n, Npc::Chain::Drive, n.leaving ? "leave_in_own_car" : "give_ride_to");
                }
            }
        } else if (n.rideStage == 2 && n.chain == Npc::Chain::None) {
            n.rideStage = 0;
            if (n.ridePax.valid() && alive(n.ridePax) && !n.leaving) {
                vh::invoke<void>(id::TASK_LEAVE_ANY_VEHICLE, n.ridePax, 0, 0);
                if (Npc* m = findNpc(n.ridePax)) remember(*m, n.name + " gave you a ride");
            }
            if (n.leaving) n.mode = Mode::Gone, n.lastTalk = t;
        }
    }
}
