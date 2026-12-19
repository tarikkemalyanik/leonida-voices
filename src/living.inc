// Gestes, animations a deux, relation et repertoire, reactions spontanees (idees reprises de ViceNET, MIT,
// github.com/trevaun23/ViceNET). Inclus dans voices.cpp apres actions.inc.

// ---------------------------------------------------------------------------------------------------------------
// Animations jouees directement (PLAY_ENTITY_SCRIPTED_ANIM). Bloc d'arguments : celui du mod Paired Anim Player, repris
// par ViceNET (dict et clip en +0x08/+0x0C, phase, vitesse, poids, fondu, duree, drapeaux en +0x2C). Catalogue GTA VI
// 1.0.2.1 decode par RageMC (ViceNET PR #3) : dictionnaire, clip de celui qui fait, clip de celui qui recoit, duree (ms),
// distance face a face (m), rotation de celui qui vient (degres).
// ---------------------------------------------------------------------------------------------------------------
struct alignas(16) AnimBlock {
    uint8_t b[0x90];
};
void animBlock(AnimBlock& a, uint32_t dict, uint32_t clip, int ms) {
    memset(a.b, 0, sizeof(a.b));
    auto u32 = [&](int off, uint32_t v) { memcpy(a.b + off, &v, 4); };
    auto f32 = [&](int off, float v) { memcpy(a.b + off, &v, 4); };
    u32(0x08, dict), u32(0x0C, clip), f32(0x10, 0.f), f32(0x14, 1.f), f32(0x18, 1.f), u32(0x1C, 0);
    f32(0x20, 8.f), f32(0x24, -8.f);
    const int32_t d = ms > 0 ? ms : -1;
    memcpy(a.b + 0x28, &d, 4);
}

struct PairAnim {
    const char* act;
    uint32_t dict, clipA, clipB;
    int ms;
    float fwd, hdg;
};
const PairAnim kPairs[] = {
    {"hug", 0xb3c3f5d3, 0x615e042d, 0xe2c086f4, 7870, 0.55f, 180},      {"side_hug", 0x65d46c10, 0xabb1be67, 0x9f257afb, 4333, 0.65f, 0},
    {"kiss", 0x2534f4cb, 0x7fe29201, 0x459f350e, 4533, 0.60f, 180},     {"slap", 0xc59f8ec2, 0x3f3cd86f, 0xf350115d, 1667, 0.95f, 180},
    {"headbutt", 0x07375895, 0x94f7e7f7, 0x5780aa31, 2333, 0.95f, 180}, {"chest_bump", 0x9e4b173b, 0xc6725852, 0x4eef1d9b, 3500, 0.95f, 180},
    {"staredown", 0x2534f4cb, 0x1007524d, 0x6b8f2977, 4500, 1.00f, 180}, {"flip_off", 0x65d46c10, 0xaaa8d181, 0xd174fc16, 3400, 1.40f, 180},
    {"handshake", 0x0121b1a3, 0x2446f1b3, 0x2446f1b3, 3000, 1.10f, 180},
};
// Gestes seuls : clip d'homme et clip de femme (noms verifies avec SixNG dans anim.rpf ; les anciens hochements de tete
// et le "calme-toi" venaient d'animations assises, le rire et le haussement d'epaules d'animations du visage seul).
struct Gesture {
    const char* act;
    uint32_t dict, clip;
    int ms;
    uint32_t fDict = 0, fClip = 0;
    int fMs = 0;
};
const Gesture kGestures[] = {
    {"thumbs_up", 0x2534f4cb, 0x8c471d5b, 1700}, {"peace_sign", 0x2534f4cb, 0x6cf52f91, 1700}, {"heart_hands", 0x2534f4cb, 0xc19a24e5, 1700},
    {"call_me", 0x2534f4cb, 0x21814280, 1700},
    {"wave", 0xf7a1380e, 0x2446f1b3, 3000, 0xe29025e8, 0x94645f1b, 2830},          // m/f_pos_greet_frontmid_r_001
    {"laugh", 0xf7a1380e, 0xe4a35a10, 4370, 0xe29025e8, 0x59a5a9f8, 3830},         // m_pos_laugh_frontmid_lr_001 / f_pos_laugh_frontmid_r_002
    {"shrug", 0x420ce9cc, 0x8e30e2a0, 3200, 0xe29025e8, 0x27ab37cd, 3400},         // mnu_frustr_shrug_sidelow / f_neg_shrug_frontmid
    {"nod", 0xa7e58e6f, 0x7004e34e, 3000, 0x29f48f2f, 0x9bab12d9, 2600},           // shov_pos_nod_001 (debout) / common pos_nod_002
    {"shake_head", 0xf7a1380e, 0xea6c4756, 5470, 0xe29025e8, 0x6094c98d, 2400},    // m_neg_headshake_001 / f_headshake_001
    {"dismiss", 0x0121b1a3, 0x678ca090, 3800},
    {"calm_gesture", 0x420ce9cc, 0xf92ea509, 4830, 0x86191bfe, 0xf0e67237, 4500},  // neut_def_appease / neut_defuse_calm
};
const PairAnim* pairOf(const std::string& a) {
    for (const PairAnim& p : kPairs)
        if (a == p.act) return &p;
    return nullptr;
}
const Gesture* gestureOf(const std::string& a) {
    for (const Gesture& g : kGestures)
        if (a == g.act) return &g;
    return nullptr;
}
bool gestureAct(const std::string& a) {
    return pairOf(a) || gestureOf(a) || a == "give_number" || a == "start_dating" || a == "marry" || a == "break_up" || a == "show_weapon" ||
           a == "warning_shots";
}

// Les animations attendent le jeu (marcher jusqu'a l'autre, charger le dictionnaire) : leur propre fibre, pour ne pas
// bloquer les armes et l'argent de la fibre d'actions.
std::deque<std::function<void()>> g_animJobs;
void animFiber() {
    while (true) {
        if (!g_animJobs.empty()) {
            std::function<void()> job = std::move(g_animJobs.front());
            g_animJobs.pop_front();
            job();
        }
        WAIT(0);
    }
}

bool loadDict(uint32_t d) {
    if (!vh::invoke<bool>(id::DOES_ANIM_DICT_EXIST, d)) return false;
    const uint64_t until = now() + 2500;
    while (now() < until) {
        vh::invoke<void>(id::REQUEST_ANIM_DICT, d);
        if (vh::invoke<bool>(id::HAS_ANIM_DICT_LOADED, d)) return true;
        WAIT(50);
    }
    return false;
}
void playClip(const Ped& p, uint32_t dict, uint32_t clip, int ms) {
    AnimBlock a;
    animBlock(a, dict, clip, ms);
    safe<void>(id::PLAY_ENTITY_SCRIPTED_ANIM, p, reinterpret_cast<uint64_t>(&a));
}
void stopClip(const Ped& p, uint32_t dict, uint32_t clip) {
    if (exists(p)) safe<void>(id::STOP_ANIM_TASK, p, int(dict), int(clip), -4.f);
}

float angleGap(float a, float b);
// Le PNJ vient face a l'autre (le joueur ou quelqu'un de NEAR) et ils jouent l'animation a deux.
void runPair(Ped mover, Ped anchor, PairAnim pa) {
    if (!exists(mover) || !exists(anchor)) return;
    if (inVehicle(mover) || inVehicle(anchor)) return status(T3("Not in a car", "Pas dans une voiture", "Arabadayken olmaz"));
    if (anchor != me() && protectedPed(anchor)) return logf("a deux %s : l'autre est un personnage du scenario, ignore", pa.act);
    if (flat(coords(mover), coords(anchor)) > 1.8f) {
        vh::invoke<void>(id::CLEAR_PED_TASKS, mover, FALSE, FALSE);
        vh::invoke<void>(id::TASK_GO_TO_ENTITY, mover, anchor, 10000, 1.2f, 1.0f);
        const uint64_t until = now() + 10000;
        while (now() < until && exists(mover) && exists(anchor) && flat(coords(mover), coords(anchor)) > 1.7f) WAIT(100);
    }
    if (!exists(mover) || !exists(anchor) || inVehicle(mover) || inVehicle(anchor)) return;
    if (!loadDict(pa.dict)) return logf("a deux %s : animation introuvable dans ce jeu", pa.act);
    // place devant l'autre, tourne vers lui. Le cap du jeu peut etre en radians ou en degres : on compare a sa direction.
    const Vector3 ac = coords(anchor), f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, anchor);
    const float h = vh::invoke<float>(id::GET_ENTITY_HEADING, anchor);
    const float rad = std::atan2(-f.x, f.y);
    const bool isRad = std::fabs(h) <= 6.3f && angleGap(h, rad) < 0.3f;
    const float want = rad + pa.hdg * 0.01745329f;
    float set = isRad ? want : want * 57.29578f;
    if (!isRad) set = std::fmod(set + 720.f, 360.f);
    vh::invoke<void>(id::CLEAR_PED_TASKS, mover, FALSE, FALSE);
    safe<void>(id::SET_ENTITY_COORDS, mover, vec(ac.x + f.x * pa.fwd, ac.y + f.y * pa.fwd, ac.z), FALSE, FALSE, FALSE, FALSE, 0.f);
    safe<void>(id::SET_ENTITY_HEADING, mover, set);
    playClip(mover, pa.dict, pa.clipA, pa.ms);   // celui qui le fait
    playClip(anchor, pa.dict, pa.clipB, pa.ms);  // celui qui le recoit
    logf("a deux : %s", pa.act);
    WAIT(DWORD(pa.ms + 400));
    stopClip(mover, pa.dict, pa.clipA);
    stopClip(anchor, pa.dict, pa.clipB);
    if (exists(mover) && exists(anchor)) vh::invoke<void>(id::TASK_TURN_PED_TO_FACE_ENTITY, mover, me(), 4000, 0.f, 0.f, 0.f);
}

void runGesture(Ped p, Gesture g) {
    if (g.fDict && exists(p) && !vh::invoke<bool>(id::IS_PED_MALE, p)) g.dict = g.fDict, g.clip = g.fClip, g.ms = g.fMs;
    if (!exists(p) || !loadDict(g.dict)) return logf("geste %s : animation introuvable dans ce jeu", g.act);
    if (!inVehicle(p)) vh::invoke<void>(id::CLEAR_PED_TASKS, p, FALSE, FALSE);
    playClip(p, g.dict, g.clip, g.ms);
    WAIT(DWORD(g.ms + 300));
    stopClip(p, g.dict, g.clip);
}

// ---------------------------------------------------------------------------------------------------------------
// Actions ajoutees (appelees par applyOne) ; true = action connue
// ---------------------------------------------------------------------------------------------------------------
bool moreAct(Npc& n, const Act& r);  // more.inc : le reste des actions de ViceNET
bool livingAct(Npc& n, const Act& r) {
    const std::string& a = r.name;
    const Ped ped = n.ped;
    const uint64_t t = now();
    const bool follows = n.mode == Mode::Following || n.mode == Mode::Bodyguard;
    if (const PairAnim* pa = pairOf(a)) {
        const Ped other = nearTarget(r.tgt);
        const Ped anchor = other.valid() && exists(other) ? other : me();
        // pas d'attitude ni de suivi par-dessus (ex. "calin + suis-moi" : il suit apres) ; marche jusqu'a 10 s + l'animation
        n.pose = 0, n.poseAt = n.emoteUntil = t + 11500 + uint64_t(pa->ms);
        const PairAnim copy = *pa;
        const auto deadline = n.poseAt;
        g_animJobs.push_back([ped, anchor, copy, deadline] {
            runPair(ped, anchor, copy);
            if (Npc* m = findNpc(ped); m && m->poseAt == deadline) {
                m->poseAt = now();
                if (m->emoteUntil == deadline) m->emoteUntil = 0;
                m->poseOk = true;
            }
        });
        return true;
    }
    if (const Gesture* g = gestureOf(a)) {
        n.pose = 0, n.poseAt = t + uint64_t(g->ms) + 1500;
        n.emoteUntil = t + uint64_t(g->ms) + 2500;  // le dictionnaire peut mettre 2 s a charger
        const Gesture copy = *g;
        g_animJobs.push_back([ped, copy] { runGesture(ped, copy); });
        return true;
    }
    if (a == "sit_seat") {  // une chaise, un banc, un tabouret autour ; sinon par terre
        if (inVehicle(ped)) return true;
        vh::invoke<void>(id::CLEAR_PED_TASKS, ped, FALSE, FALSE);
        safe<void>(id::TASK_USE_NEAREST_SCENARIO_TO_COORD, ped, coords(ped), 12.f, -1, FALSE, TRUE, FALSE, FALSE);
        vh::invoke<void>(id::SET_PED_KEEP_TASK, ped, TRUE);
        n.pose = 0, n.mode = follows ? n.mode : Mode::Scenario;
        if (follows) n.emoteUntil = t + 20000;
        n.scenAct = a, n.scenTry = {scenHash("sit_ground"), scenHash("sit_ground_bored")}, n.scenCheck = t + 4000;
        return true;
    }
    if (a == "show_weapon") {  // sort son arme quelques secondes, puis la range
        armIfNeeded(ped);
        longJob([ped] {
            WAIT(8000);
            if (exists(ped)) equipFists(ped);
        });
        return true;
    }
    if (a == "warning_shots") {  // quelques balles en l'air
        armIfNeeded(ped);
        gameJob([ped] {
            WAIT(700);
            if (!exists(ped)) return;
            const Vector3 c = coords(ped), f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, ped);
            safe<void>(id::SET_PED_SHOOTS_AT_COORD, ped, vec(c.x + f.x * 4.f, c.y + f.y * 4.f, c.z + 14.f), 1800, 0, TRUE);
        });
        return true;
    }
    // relation avec le joueur : gardee dans le repertoire
    auto relation = [&](const char* rel, const char* fr, const char* en, const char* tr) {
        n.rel = rel;
        addContact(n);
        saveMemory(n);
        status(fmt(T3(en, fr, tr), n.name.c_str()), 6000);
    };
    if (a == "give_number") {
        if (n.rel.empty() || n.rel == "ex") n.rel = "contact";
        addContact(n);
        saveMemory(n);
        status(fmt(T3("%s gave you their number (F3 menu > Contacts)", "%s t'a donn\xC3\xA9 son num\xC3\xA9ro (menu F3 > Contacts)", "%s sana numaras\xC4\xB1n\xC4\xB1 verdi (F3 men\xC3\xBCs\xC3\xBC > Rehber)"), n.name.c_str()), 7000);
        return true;
    }
    if (a == "start_dating") return relation("dating", "Tu sors avec %s", "You're dating %s", "%s ile \xC3\xA7\xC4\xB1k\xC4\xB1yorsun"), true;
    if (a == "marry") return relation("married", "Tu es mari\xC3\xA9(e) \xC3\xA0 %s", "You married %s", "%s ile evlendin"), true;
    if (a == "break_up") return relation("ex", "%s et toi, c'est fini", "You and %s broke up", "%s ile ayr\xC4\xB1ld\xC4\xB1n\xC4\xB1z"), true;
    return moreAct(n, r);
}

// ---------------------------------------------------------------------------------------------------------------
// Repertoire : faire venir quelqu'un (il apparait un peu plus loin, avec son visage de modele, sa voix et ses souvenirs)
// ---------------------------------------------------------------------------------------------------------------
void callContact(int id) {
    const Contact* c = nullptr;
    for (const Contact& x : g_contacts)
        if (x.id == id) c = &x;
    if (!c) return;
    for (Npc& n : g_npcs)
        if (n.pid == id && alive(n.ped)) {
            n.target = me(), n.fast = false, n.greetOnArrive = true;
            startChain(n, Npc::Chain::Goto, "come");
            return status(fmt(T3("%s is coming", "%s arrive", "%s geliyor"), n.name.c_str()), 5000);
        }
    const uint64_t model = c->model;
    const std::string name = c->name;
    status(fmt(T3("Calling %s...", "Tu appelles %s...", "%s aran\xC4\xB1yor..."), name.c_str()), 4000);
    gameJob([id, model, name] {
        const Ped p = me();
        if (!exists(p)) return;
        const Vector3 pc = coords(p), f = vh::invoke<Vector3>(id::GET_ENTITY_FORWARD_VECTOR, p);
        const Vector3 at = roadNear(vec(pc.x - f.x * 35.f, pc.y - f.y * 35.f, pc.z), pc.z);  // derriere toi, au bord de la route
        Ped np;
        std::string why;
        if (!vspawn::ped(model, at, 0.f, &np, &why)) {
            logf("repertoire : %s ne vient pas (%s)", name.c_str(), why.c_str());
            return status(fmt(T3("%s doesn't pick up", "%s ne r\xC3\xA9pond pas", "%s a\xC3\xA7m\xC4\xB1yor"), name.c_str()), 6000);
        }
        vh::invoke<void>(id::SET_ENTITY_AS_MISSION_ENTITY, np, TRUE, TRUE);
        Npc& n = meet(np);
        applyContact(n, id);
        requestVoice(n.bucket, true);
        n.mission = true;
        n.lastTalk = now();
        n.target = p, n.fast = false, n.greetOnArrive = true;
        startChain(n, Npc::Chain::Goto, "come");
        logf("repertoire : %s arrive (%s, %zu souvenir(s))", n.name.c_str(), n.rel.c_str(), n.notes.size());
        status(fmt(T3("%s is on the way", "%s arrive", "%s yolda"), n.name.c_str()), 6000);
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Reactions spontanees : quelqu'un a qui on a parle reagit a ce qu'il voit (tirs, mort, accident, police) ; un compagnon
// lance un sujet de lui-meme de temps en temps ; un contact appele te salue en arrivant.
// ---------------------------------------------------------------------------------------------------------------
bool g_typing = false;
void remarkTick() {
    static uint64_t nextAny = 0;
    const uint64_t t = now();
    while (!g_fresh.empty() && t - g_fresh.front().t > 6000) g_fresh.pop_front();
    if (!C.enabled || g_paused || g_recording || g_waiting || g_typing || speechPending() || t < nextAny) return;
    const Ped p = me();
    if (!exists(p)) return;
    const Vector3 pc = coords(p);
    auto idle = [&](const Npc& n) { return alive(n.ped) && !n.foe.valid() && n.chain == Npc::Chain::None; };
    for (Npc& n : g_npcs)  // un contact appele arrive
        if (n.greetOnArrive && alive(n.ped) && dist(coords(n.ped), pc) < 4.5f) {
            n.greetOnArrive = false;
            faceAndListen(n);
            nextAny = t + 8000;
            return sendTurn(n, nullptr, "[you just came over because the player called you on the phone; greet them, in character]", false);
        }
    if (!C.remarks) return;
    if (!g_fresh.empty()) {
        const WorldEvent e = g_fresh.front();
        g_fresh.pop_front();
        Npc* best = nullptr;
        float bd = 60.f;
        for (Npc& n : g_npcs) {
            if (!idle(n) || t - n.lastTalk > 600000 || t < n.nextRemark) continue;
            const Vector3 c = coords(n.ped);
            if (dist(c, pc) > 25.f) continue;  // trop loin pour qu'on l'entende
            if (const float d = dist(c, e.at); d < bd) bd = d, best = &n;
        }
        if (best) {
            best->nextRemark = t + 45000, nextAny = t + 20000;
            return sendTurn(*best, nullptr, "[nobody spoke to you: you just saw this happen: " + e.what + ". React in one short line, in character]", false);
        }
    }
    for (Npc& n : g_npcs) {
        if ((n.mode != Mode::Following && n.mode != Mode::Bodyguard) || !idle(n)) continue;
        if (!n.nextRemark) {
            n.nextRemark = t + uint64_t(irand(150, 300)) * 1000;
            continue;
        }
        if (t < n.nextRemark) continue;
        n.nextRemark = t + uint64_t(irand(180, 360)) * 1000;
        if (t - n.lastTalk < 60000 || dist(coords(n.ped), pc) > 12.f) continue;
        nextAny = t + 20000;
        return sendTurn(n, nullptr,
                        "[nobody spoke to you for a while: bring something up yourself (where you are, what's going on, something on your "
                        "mind) or ask the player something; one short line]",
                        false);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Repliques du jeu des gens autour coupees pendant une discussion (jamais les personnages du scenario ni les missions) ;
// ceux qu'on tient (hold) ne marmonnent pas quand l'IA ne les fait pas parler.
struct Hush {
    Ped p;
    bool skip;
};
std::vector<Hush> g_hush;
uint64_t g_hushAt = 0;
void hushTick(bool talkingNow) {
    const uint64_t t = now();
    if (g_paused) return;
    uint64_t last = 0;
    for (const Npc& n : g_npcs) last = std::max(last, n.lastTalk);
    const bool active = C.muteAmbient && (talkingNow || g_recording || g_waiting || g_typing || t - last < 45000);
    if (!active || !nativeOk(id::STOP_CURRENT_PLAYING_AMBIENT_SPEECH)) return;
    if (t >= g_hushAt) {  // la liste des gens autour : toutes les 0,5 s
        g_hushAt = t + 500;
        g_hush.clear();
        const Ped p = me();
        const Vector3 pc = coords(p);
        for (const Ped& o : nearbyPeds(p))
            if (exists(o) && dist(pc, coords(o)) < 35.f) g_hush.push_back({o, protectedPed(o)});
    }
    for (const Hush& h : g_hush) {
        if (h.skip || !exists(h.p)) continue;
        if (safe<bool>(id::IS_AMBIENT_SPEECH_PLAYING, h.p)) safe<void>(id::STOP_CURRENT_PLAYING_AMBIENT_SPEECH, h.p, 0);
    }
}
