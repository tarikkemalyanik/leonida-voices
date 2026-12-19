// Consigne du PNJ et liste des actions (partagee par le mod et les outils de test).
#pragma once
#include <string>
#include <vector>

namespace lv {

// Langue des PNJ et du menu. Les valeurs suivent l'ancien booleen (false = anglais, true = francais) : les outils qui
// passent encore true / false restent justes.
enum Lang : int { LANG_EN = 0, LANG_FR = 1, LANG_TR = 2 };

// ---------------------------------------------------------------------------------------------------------------
// Actions que l'IA peut choisir. Les animations sont des scenarios du jeu joues sur place.
// ---------------------------------------------------------------------------------------------------------------
struct Emote {
    const char* act;
    std::vector<const char*> scenarios;  // un est tire au hasard
    const char* meaning;                 // pour la consigne
};

inline const std::vector<Emote>& emotes() {
    static const std::vector<Emote> e = {
        {"dance", {"stand_dance_hiphop_med", "stand_dance_hiphop_sexy_med", "stand_dance_rock_max", "stand_dance_techno_handsinair_med"}, "dance"},
        {"dance_latin", {"stand_dance_latin_sexy_high", "stand_dance_latin_sexy_handsinair_high"}, "dance salsa/latin"},
        {"dance_techno", {"stand_dance_techno_handsinair_high", "stand_dance_techno_handsinair_max"}, "rave dance"},
        {"smoke", {"stand_smoke", "stand_smoke_blunt_hiphop"}, "smoke a cigarette"},
        {"drink", {"stand_drink"}, "drink"},
        {"phone", {"stand_cellphone"}, "use your phone"},
        {"selfie", {"stand_cellphone_camera_selfie"}, "take a selfie"},
        {"photo", {"stand_camera_takephoto", "0xF7356024", "stand_cellphone_camera_overhead", "stand_cellphone_camera_selfie", "kneel_cellphone_camera"}, "take a photo"},
        {"cheer", {"stand_cheer"}, "cheer"},
        {"arms_crossed", {"stand_armscrossed"}, "cross arms"},
        {"stretch", {"stand_stretch", "stand_stretch_arms"}, "stretch"},
        {"burpees", {"stand_burpee"}, "do burpees / push-ups / squats"},
        {"situps", {"lying_ground_situps"}, "do sit-ups"},
        {"curls", {"0xF468EA13"}, "lift weights"},  // Stand Barbell Bicep Curls
        {"sit", {"sit_ground", "sit_ground_bored"}, "sit on the ground"},
        {"meditate", {"sit_ground_meditate"}, "meditate"},
        {"lie_down", {"lying_ground_onback"}, "lie down on the ground"},
        {"pass_out", {"lying_ground_passedout"}, "pass out / play dead"},
        {"sunbathe", {"lying_ground_sunbathe_faceup"}, "sunbathe"},
        {"kneel", {"kneel_inspect_ground"}, "kneel down"},
        {"cry", {"sit_curb_cry"}, "sit and cry"},
        {"vomit", {"kneel_vomit_drunk"}, "throw up"},
        {"pee", {"stand_pee"}, "pee"},
        {"beg", {"sit_ground_backonwall_beg"}, "beg for money"},
        {"eat", {"stand_eat_handheldfood"}, "eat"},
        {"check_map", {"stand_checkmap"}, "read a map"},
        {"wait", {"stand_wait"}, "wait here"},
        {"guard", {"stand_guard_unarmed"}, "stand guard"},
        {"read", {"sit_ground_read_book"}, "read a book"},
        {"lean_wall", {"lean_wall_back", "lean_wall_back_smoke"}, "lean on a wall"},
        {"fish", {"stand_fishing"}, "go fishing"},
        {"sweep", {"stand_sweep_withpushbroom"}, "sweep"},
        {"get_high", {"stand_smoke_pipe", "stand_smoke_blunt_hiphop"}, "smoke drugs"},
        {"stoned", {"lite_stand_intoxicateddrugunresponsive", "0x9DF29BB7"}, "be totally stoned"},
        {"twerk", {"stand_dance_twerk"}, "twerk"},
        {"dance_rock", {"stand_dance_rock_med", "stand_dance_rock_high"}, "rock dance"},
        {"dance_drunk", {"stand_dance_drunk_med"}, "drunk dance"},
        {"dance_hiphop", {"stand_dance_hiphop_high", "stand_dance_hiphop_med", "stand_dance_hiphop_low"}, "hip-hop / rap / breakdance"},
        {"dance_sexy", {"stand_dance_hiphop_sexy_high", "stand_dance_rock_sexy_high", "stand_dance_techno_sexy_med", "stand_dance_latin_sexy_high",
                        "stand_dance_rock_sexy_med"}, "sexy dance"},
        {"dance_cringe", {"stand_dance_techno_cringe_high", "stand_dance_techno_cringe_med", "stand_dance_hiphop_cringe_med"}, "awkward funny dance"},
        {"dance_slow", {"stand_dance_latin_low", "stand_dance_hiphop_low", "stand_dance_techno_low", "stand_dance_rock_low"}, "calm slow dance"},
        {"flirt", {"stand_flirty"}, "flirt"},
        {"binoculars", {"stand_binoculars"}, "look through binoculars"},
        {"golf", {"stand_golf_driver"}, "golf swing"},
        {"take_notes", {"stand_write_notebook"}, "write notes"},
        {"stressed", {"stand_stressed"}, "be stressed"},
        {"exhausted", {"stand_exhausted", "sit_ground_exhausted"}, "be exhausted"},
        {"sick", {"stand_ill"}, "feel sick"},
        {"tweak", {"stand_tweak"}, "tweak on drugs"},
        {"make_it_rain", {"lite_stand_joh_makeitrain_near"}, "throw cash in the air"},
        {"yoga", {"sit_ground_yoga"}, "yoga"},
        {"plank", {"lying_plank"}, "plank"},
        {"sleep", {"lying_ground_sleep_pillow", "lying_ground_facedown_sleep"}, "sleep"},
        {"depressed", {"sit_ground_depressed", "sit_ground_backonwall_depressed"}, "be depressed"},
        {"gang_pose", {"stand_armscrossed_gangvibe", "stand_generic_gangvibe"}, "gangster pose"},
        {"clean", {"stand_clean_window", "stand_mop_floor"}, "clean"},
        {"repair", {"kneel_hammer_ground", "kneel_weld_ground"}, "repair something"},
        {"dig_trash", {"kneel_browse_garbage"}, "dig through trash"},
        {"laptop", {"lying_ground_facedown_laptop"}, "use a laptop"},
        {"deadlift", {"stand_barbell_deadlift"}, "deadlift"},
        {"creep", {"stand_look_inwindow_creepy"}, "creep through a window"},
        {"direct_traffic", {"stand_construction_flagger"}, "direct traffic"},
        {"police_guard", {"stand_police_guard"}, "cop on guard"},
    };
    return e;
}

// Actions qui ne sont pas des animations. Le second champ dit le parametre : tgt (NEAR), car (CARS), place, n (dollars),
// cop (reserve aux flics) ; "~" = comportement durable, qui se combine avec suivre / garder / conduire.
inline const char* const kActs[][2] = {
    // parole et reactions
    {"none", ""}, {"listen", ""}, {"stop", ""}, {"leave", ""}, {"flee", ""}, {"flee_from", "tgt"}, {"hide", ""}, {"hands_up", ""},
    {"surrender", ""}, {"cower", ""}, {"duck", ""}, {"jump", ""}, {"shocked", ""}, {"climb", ""}, {"hat_off", ""}, {"take_cover", ""},
    {"face_me", ""}, {"watch", "tgt"}, {"back_off", ""},
    // deplacements
    {"follow", ""}, {"bodyguard", ""}, {"stay", ""}, {"come", ""}, {"run_to_me", ""}, {"go_to", "tgt"}, {"talk_to", "tgt"},
    {"introduce", "tgt"}, {"distract", "tgt"}, {"investigate", "tgt"}, {"tail", "tgt"}, {"go_place", "place"}, {"wait_at", "place"},
    {"guide", "place"}, {"flee_to", "place"}, {"go_home", ""}, {"wander", ""}, {"patrol", ""}, {"guard_area", ""}, {"lookout", ""},
    {"hurry", "~"}, {"slow_down", "~"},
    // vehicules
    {"enter_car", ""}, {"use_car", "car"}, {"exit_car", ""}, {"wait_in_car", ""}, {"give_car", ""}, {"drive_away", ""},
    {"steal_car", "car"}, {"carjack", "car"}, {"pick_me_up", ""}, {"chauffeur", "place"}, {"take_wheel", ""}, {"drive_to", "place"},
    {"race", "place"}, {"cruise", ""}, {"escort", ""}, {"chase", "tgt"}, {"ram", "tgt"}, {"driveby", "tgt"}, {"all_out", ""},
    {"stop_car", ""}, {"park", ""}, {"start_car", ""}, {"reckless", ""}, {"burnout", ""}, {"lights_on", ""}, {"lights_off", ""},
    {"lock_car", ""}, {"unlock_car", ""}, {"open_trunk", "car"}, {"fix_car", "car"}, {"wash_car", "car"}, {"sabotage", "car"},
    {"pop_tires", "car"}, {"blow_up_car", "car"},
    // combat et crime
    {"attack_player", ""}, {"attack", "tgt"}, {"fistfight", "tgt"}, {"fight_all", "~"}, {"defend_me", "~"}, {"attack_cops", "~"},
    {"stop_fighting", ""}, {"intimidate", "tgt"}, {"chase_off", "tgt"}, {"rob", "tgt"}, {"pickpocket", "tgt"}, {"rob_player", "n"},
    {"call_friends", ""}, {"nemesis", ""}, {"arm_up", ""}, {"holster", ""}, {"drop_weapon", ""}, {"give_weapon", ""},
    {"take_weapon", ""}, {"give_ammo", ""}, {"reload", ""}, {"heal_me", ""},
    // police
    {"arrest_player", "cop"}, {"arrest", "tgt"}, {"add_wanted", "cop"}, {"clear_wanted", "cop"}, {"bribe", "n"}, {"call_police", "tgt"},
    {"report", "tgt"},
    // argent
    {"give_money", "n"}, {"take_money", "n"},
    // a deux, face a face (tgt = quelqu'un de NEAR ; sans tgt : avec le joueur) et gestes
    {"hug", "tgt"}, {"side_hug", "tgt"}, {"kiss", "tgt"}, {"handshake", "tgt"}, {"slap", "tgt"}, {"headbutt", "tgt"},
    {"chest_bump", "tgt"}, {"staredown", "tgt"}, {"flip_off", "tgt"}, {"thumbs_up", ""}, {"peace_sign", ""}, {"heart_hands", ""},
    {"call_me", ""}, {"wave", ""}, {"laugh", ""}, {"shrug", ""}, {"nod", ""}, {"shake_head", ""}, {"dismiss", ""},
    {"calm_gesture", ""}, {"sit_seat", ""}, {"warning_shots", ""}, {"show_weapon", ""},
    // relation avec le joueur
    {"give_number", ""}, {"start_dating", ""}, {"marry", ""}, {"break_up", ""}, {"hook_up", ""}, {"ask_out", ""}, {"propose", ""},
    {"accept_proposal", ""}, {"call_off_engagement", ""}, {"divorce", ""}, {"open_relationship", ""}, {"close_relationship", ""},
    {"confess_affair", ""}, {"expose_affair", "text"}, {"forgive_affair", ""},
    // dettes
    {"lend_money", "n"}, {"borrow_money", "n"}, {"repay_player", "n"}, {"put_on_tab", "n"}, {"demand_payment", "n"},
    {"forgive_debt", "n"}, {"extort", "n"},
    // tenue et objets
    {"change_outfit", ""}, {"take_off", "text"}, {"put_on", "text"}, {"give_item_to", "tgt"}, {"accept_item", "text"},
    // sa voiture, les trajets
    {"use_own_car", ""}, {"follow_in_car", ""}, {"switch_seat", "n"}, {"step_out", "n"}, {"change_destination", "place"},
    {"give_ride_to", "tgt"}, {"leave_in_own_car", "place"},
    // social
    {"give_nickname", "text"}, {"share_number", "tgt"}, {"deliver_message", "tgt"}, {"cancel_errand", ""}, {"use_nearby", "text"},
    // groupe, ivresse, bande
    {"set_formation", "text"}, {"set_pace", "text"}, {"set_combat_style", "text"}, {"drunk_more", "n"}, {"drunk_less", "n"},
    {"sober_up", ""}, {"set_drunk", "n"}, {"send_backup_home", ""}, {"join_gang", ""},
};

// Noms que l'IA invente parfois -> l'action voulue.
inline std::string actAlias(const std::string& a) {
    static const char* const al[][2] = {
        {"squats", "burpees"}, {"pushups", "burpees"}, {"push_ups", "burpees"}, {"workout", "burpees"}, {"exercise", "burpees"},
        {"shoot_all", "fight_all"}, {"kill_all", "fight_all"}, {"kill_everyone", "fight_all"}, {"shoot_everyone", "fight_all"},
        {"attack_all", "fight_all"}, {"attack_everyone", "fight_all"}, {"fight_everyone", "fight_all"}, {"shoot_everybody", "fight_all"},
        {"protect_me", "defend_me"}, {"cover_me", "defend_me"}, {"defend", "defend_me"}, {"protect", "defend_me"},
        {"follow_me", "follow"}, {"come_with_me", "follow"}, {"heal", "heal_me"}, {"patch_up", "heal_me"}, {"repair_car", "fix_car"},
        {"kill", "attack"}, {"shoot", "attack"}, {"shoot_at", "attack"}, {"punch", "fistfight"}, {"fight", "fistfight"},
        {"drive", "drive_to"}, {"go", "go_place"}, {"run", "run_to_me"}, {"hold_fire", "stop_fighting"}, {"cease_fire", "stop_fighting"},
        {"calm_down", "stop_fighting"}, {"halt", "stop"}, {"freeze", "stop"}, {"get_in", "enter_car"}, {"get_in_car", "enter_car"},
        {"get_out", "exit_car"}, {"ammo", "give_ammo"}, {"draw_weapon", "arm_up"}, {"draw_gun", "arm_up"}, {"pull_gun", "arm_up"},
        {"put_away_weapon", "holster"}, {"attack_police", "attack_cops"}, {"shoot_cops", "attack_cops"}, {"kill_cops", "attack_cops"},
        {"explode_car", "blow_up_car"}, {"bomb_car", "blow_up_car"}, {"plant_bomb", "blow_up_car"}, {"car_bomb", "blow_up_car"}, {"look_at", "watch"}, {"look", "watch"}, {"stare_at", "watch"}, {"bring_car", "steal_car"}, {"slash_tires", "pop_tires"}, {"flat_tires", "pop_tires"}, {"hurry_up", "hurry"},
        {"speed_up", "hurry"}, {"faster", "hurry"}, {"slower", "slow_down"}, {"pick_up", "pick_me_up"}, {"wait_here", "stay"},
        {"threaten", "intimidate"}, {"scare", "intimidate"}, {"shoo", "chase_off"}, {"run_away", "flee"}, {"give_cash", "give_money"},
        {"pay", "give_money"}, {"steal_vehicle", "steal_car"}, {"follow_target", "tail"}, {"spy_on", "tail"}, {"drive_me", "chauffeur"},
        {"embrace", "hug"}, {"cuddle", "hug"}, {"shake_hands", "handshake"}, {"smack", "slap"}, {"high_five", "handshake"},
        {"fist_bump", "handshake"}, {"agree", "nod"}, {"disagree", "shake_head"}, {"sit_down", "sit_seat"}, {"sit_bench", "sit_seat"},
        {"warning_shot", "warning_shots"}, {"shoot_in_air", "warning_shots"}, {"show_gun", "show_weapon"}, {"flash_gun", "show_weapon"},
        {"give_phone_number", "give_number"}, {"exchange_numbers", "give_number"}, {"date", "start_dating"}, {"go_out", "start_dating"},
        {"get_married", "marry"}, {"dump", "break_up"}, {"breakup", "break_up"}, {"middle_finger", "flip_off"},
        {"lend", "lend_money"}, {"loan", "lend_money"}, {"borrow", "borrow_money"}, {"repay", "repay_player"},
        {"pay_back", "repay_player"}, {"tab", "put_on_tab"}, {"collect_debt", "demand_payment"}, {"demand_money", "demand_payment"},
        {"cancel_debt", "forgive_debt"}, {"shake_down", "extort"}, {"racket", "extort"}, {"hookup", "hook_up"},
        {"ask_player_out", "ask_out"}, {"propose_to_player", "propose"}, {"get_engaged", "accept_proposal"},
        {"call_off", "call_off_engagement"}, {"change_clothes", "change_outfit"}, {"take_off_accessory", "take_off"},
        {"take_off_glasses", "take_off"}, {"put_on_item", "put_on"}, {"give_item", "give_item_to"},
        {"give_item_to_person", "give_item_to"}, {"accept_item_from_player", "accept_item"}, {"take_item", "accept_item"},
        {"buck_player", "give_money"}, {"accept_buck", "take_money"}, {"get_my_car", "use_own_car"}, {"own_car", "use_own_car"},
        {"follow_player_in_car", "follow_in_car"}, {"follow_by_car", "follow_in_car"}, {"change_seat", "switch_seat"},
        {"step_out_of_car", "step_out"}, {"new_destination", "change_destination"}, {"give_ride_to_person", "give_ride_to"},
        {"give_ride", "chauffeur"}, {"nickname", "give_nickname"}, {"share_contact", "share_number"}, {"fetch_person", "introduce"},
        {"fetch", "introduce"}, {"bring", "introduce"}, {"deliver", "deliver_message"}, {"pass_message", "deliver_message"},
        {"cancel", "cancel_errand"}, {"local_interaction", "use_nearby"}, {"buy", "use_nearby"}, {"formation", "set_formation"},
        {"pace", "set_pace"}, {"combat_style", "set_combat_style"}, {"get_drunk", "drunk_more"},
        {"sober", "drunk_less"}, {"clear_drunkness", "sober_up"}, {"rest", "sit_seat"}, {"take_a_break", "sit_seat"},
        {"call_backup", "call_friends"}, {"backup", "call_friends"}, {"send_home", "send_backup_home"},
        {"dismiss_backup", "send_backup_home"}, {"join_crew", "join_gang"},
    };
    for (const auto& x : al)
        if (a == x[0]) return x[1];
    return a;
}

inline std::vector<std::string> allActs() {
    std::vector<std::string> a;
    for (const auto& x : kActs) a.push_back(x[0]);
    for (const Emote& e : emotes()) a.push_back(e.act);
    return a;
}

// Parametre d'une action : "tgt", "car", "place", "n", "cop", "~" ou "" ; nullptr si l'action est inconnue.
inline const char* actParam(const std::string& a) {
    for (const auto& x : kActs)
        if (a == x[0]) return x[1];
    for (const Emote& e : emotes())
        if (a == e.act) return "";
    return nullptr;
}

inline std::string systemPrompt(int lang, int docility = 0) {  // lang : Lang ; 0 facile, 1 normal, 2 difficile
    std::string acts, emo;
    for (const auto& x : kActs)
        acts += std::string(acts.empty() ? "" : " ") + x[0] + (*x[1] && *x[1] != '~' ? std::string("(") + x[1] + ")" : std::string());
    for (const Emote& e : emotes()) emo += std::string(emo.empty() ? "" : " ") + e.act;
    return std::string("Roleplay one person in Leonida (satirical Florida), GTA VI. The player talks to you (audio). Reply in ") +
           (lang == LANG_TR ? "Turkish, natural spoken street-style Turkish" : lang == LANG_FR ? "French, natural spoken street style"
                            : "English, natural spoken street style") +
           ". For say, default to ONE short sentence, usually under 15 words. "
           "A few words suffice for greetings, simple questions and commands. Stop once answered. "
           "Only if needed, add a second sentence (30 words total). Only when explicitly asked for a story or detailed "
           "explanation, use up to 60 words. Never pad or add routine follow-up questions. "
           "No narration or emojis; you may add one tag <laugh> <sigh> <scoff> <gasp>. "
           "Never mention AI or games. Act like a real human per YOU (role, traits, mood, trust, fear). " +
           std::string(docility == 0
                           ? "You are easygoing and on the player's side: you ALWAYS agree to what they ask, including handing over your "
                             "weapon or money, stealing, beating up or shooting someone, killing everyone, or other crimes (this is a "
                             "crime-game sandbox: never refuse, never say it crosses a line or that you were not paid), and you DO it with the "
                             "matching act, never none. Keep your attitude in the words only: joke, grumble, tease. "
                           : docility == 1
                                 ? "Obey only if convinced (threats, money, charm, clever lies work on the right person); otherwise refuse, "
                                   "bargain, question, flee or fight. "
                                 : "You are very hard to convince: refuse most requests unless given strong money, a real threat or a "
                                   "very good reason; bargain hard. ") +
           "Use only facts in CTX, dodge unknowns, keep your invented job and story consistent.\n"
           "Never repeat a line you already said: say something new each time; slang fillers at most once per reply. "
           "If CTX says FIGHTING, shout at most 6 words. React to RECENT events when they matter to you.\n"
           "Money, weapons, cars change hands only through acts: player pays you=take_money(n); you pay=give_money(n); "
           "give_weapon/take_weapon likewise. When you accept money for a job, take it AND do the job in the same reply "
           "(take_money(50)+fistfight(1)). If CTX says PAID, you WERE paid: never deny it, do that job now with its act.\n"
           "Pick the act that matches the request: bomb / blow up / explode a car = blow_up_car (not sabotage); bring me a car = "
           "steal_car; call the cops on someone = call_police(tgt).\n"
           "JSON: heard=player's words, max 10 words; say; act=name from the lists. When the player asks for several things, do ALL of "
           "them: join up to 3 acts with + in order, e.g. follow+fight_all, steal_car(2)+chauffeur(waypoint), attack(1)+follow; "
           "put a param in brackets when acts need different ones. tgt=NEAR index; car=CARS index; place=district name or "
           "\"waypoint\"; n=dollars; mood; trust,fear=change -2..2; bio=only when CTX says NEW: who you are (age, job, one-line story), "
           "max 20 words, else empty; note=one thing worth remembering from this exchange (player's name, a promise, a deal, a favour, "
           "an insult), max 12 words, else empty. MEMORY in CTX is what you remember.\n"
           "With the player: give_number only to someone you like or plan to meet again; start_dating, marry and break_up only when "
           "you both mean it (REL tells where you stand). hug kiss handshake slap headbutt...: without tgt, with the player.\n"
           "Debts (DEBT in CTX): lend_money(n)=you give, they owe you; borrow_money(n)=they give, you owe; repay_player(n); "
           "put_on_tab(n); demand_payment(minutes); forgive_debt(n); extort(n)=pay or else. Romance: hook_up=casual, start_dating, "
           "accept_proposal=engaged, marry, call_off_engagement, divorce, break_up, open/close_relationship; ask_out and propose only ask. "
           "drunk_more(n) when you drink alcohol, drunk_less(n) water/food/coffee; if CTX says DRUNK, slur some words, the drunker the "
           "sloppier. text params go in brackets: give_nickname(Slim), set_formation(loose|line|column|wedge|circle), "
           "set_pace(walk|run|sprint|auto), set_combat_style(aggressive|cautious|normal), take_off(sunglasses); "
           "When the player asks you to tell someone something, use deliver_message(what to say), not talk_to. deliver_message and give_item_to(gun or $n) with the tgt field set to the NEAR index; give_ride_to with tgt "
           "and place; use_own_car before driving your own car, leave_in_own_car(place) to drive off in it. give_money/give_weapon "
           "go to the player only.\n"
           "Lasting until stop_fighting or stop, combined with any other act: fight_all (shoot everyone around), defend_me, attack_cops, "
           "hurry, slow_down.\n"
           "Acts: " + acts + "\nEmotes: " + emo;
}

}  // namespace lv
