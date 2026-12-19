// Tour de parole par le service local : la voix du joueur part vers Whisper (sur le PC), le texte vers Gemini en
// flux, et chaque phrase de la reponse revient deja synthetisee (Qwen3-TTS) des qu'elle est ecrite.
// Les phrases sont jouees l'une apres l'autre, avec leur sous-titre ; parler de nouveau coupe tout (file videe,
// generation annulee cote service). Inclus dans voices.cpp apres onReply.

struct Line {
    uint32_t seq;
    std::vector<int16_t> pcm;
    int rate;
    std::string text;
    Ped who;
};
std::deque<Line> g_lines;
std::mutex g_linesM;
std::atomic<uint32_t> g_seq{0};  // numero du tour en cours ; tout ce qui porte un autre numero est jete
uint64_t g_lineEnd = 0;          // fin de la phrase en train d'etre jouee (fibre)

bool speechPending() {
    std::lock_guard<std::mutex> l(g_linesM);
    return !g_lines.empty() || now() < g_lineEnd;
}

// Le joueur reparle : on coupe la phrase en cours, on vide la file et le service arrete de generer.
void interruptSpeech() {
    const bool wasWaiting = g_waiting;
    ++g_seq;
    {
        std::lock_guard<std::mutex> l(g_linesM);
        g_lines.clear();
    }
    if (now() < g_lineEnd) g_player.stopAll();
    g_lineEnd = 0;
    g_sub.until = 0;
    g_waiting = false;
    if (wasWaiting) spawnTask([] { localHttp(L"POST", L"/cancel", "{}", 2000); });
    logf("interruption : file de voix videe%s", wasWaiting ? ", generation annulee" : "");
}

// Fibre : phrase suivante quand la precedente est finie ; le sous-titre suit la phrase jouee.
void pumpSpeech() {
    if (now() < g_lineEnd) return;
    Line ln;
    {
        std::lock_guard<std::mutex> l(g_linesM);
        while (!g_lines.empty() && g_lines.front().seq != g_seq) g_lines.pop_front();
        if (g_lines.empty()) return;
        ln = std::move(g_lines.front());
        g_lines.pop_front();
    }
    const uint64_t dur = ln.rate > 0 ? uint64_t(ln.pcm.size()) * 1000 / uint64_t(ln.rate) : 0;
    const Npc* n = findNpc(ln.who);
    g_player.play(std::move(ln.pcm), ln.rate, float(C.volume) / 100.f, audioKey(ln.who));
    g_lineEnd = now() + dur + 120;  // petite respiration entre deux phrases
    g_sub = {n ? n->name : std::string("?"), ln.text, n ? moodColor(n->mood) : kAccent, now() + dur + 900};
}

// Envoie un tour au service. Si le service ne repond pas du tout, Gemini (voix comprise) prend le relais.
void localTurn(const TurnIn& in) {
    const uint32_t seq = ++g_seq;
    const int count = int(std::size(kGeminiModels));
    // modeles dans l'ordre a essayer : Gemini puis Groq, ou l'inverse (menu "Priorite IA") ; le service passe au suivant
    // quand l'un atteint sa limite ou ne repond pas
    std::string gem, grq;
    for (int k = 0; k < count && !in.key.empty(); ++k) {
        const Model& m = kGeminiModels[(in.first + k) % count];
        gem += std::string(gem.empty() ? "" : ",") + "{\"id\":" + jstr(m.id) + ",\"thinking\":" + jstr(m.thinking) + "}";
    }
    if (!in.groqKey.empty()) {
        std::string list = C.groqModels, one;
        for (size_t i = 0; i <= list.size(); ++i) {
            if (i < list.size() && list[i] != ',') {
                if (list[i] != ' ') one += list[i];
                continue;
            }
            if (!one.empty()) grq += std::string(grq.empty() ? "" : ",") + "{\"provider\":\"groq\",\"id\":" + jstr(one) + "}";
            one.clear();
        }
    }
    const std::string models = C.aiOrder ? grq + (grq.empty() || gem.empty() ? "" : ",") + gem : gem + (gem.empty() || grq.empty() ? "" : ",") + grq;
    const std::string body = geminiBody(in.sys, in.hist, in.ctx, nullptr, "%%HEARD%%", kGeminiModels[in.first], in.acts);
    std::string req = "{\"key\":" + jstr(in.key) + ",\"groq_key\":" + jstr(in.groqKey) + ",\"lang\":\"" + langCode() + "\",\"voice\":" + jstr(localVoiceName(in.bucket)) +
                      ",\"sex\":\"" + (in.male ? "m" : "f") + "\",\"body\":" + jstr(body) + ",\"models\":[" + models + "]";
    if (in.greet) req += ",\"text\":" + jstr("[walks up and greets you without words]");
    else if (in.wav.empty()) req += ",\"text\":" + jstr(in.typed);
    else req += ",\"wav\":\"" + base64(in.wav.data(), in.wav.size()) + "\",\"hint\":" + jstr(in.hint);
    req += "}";
    spawnTask([in, seq, req = std::move(req), count] {
        const uint64_t t0 = now();
        int sentences = 0;
        bool done = false;
        const HttpResult h = localHttp(L"POST", L"/turn", req, 45000, [&](const std::string& line) {
            if (g_seq != seq) return false;  // le joueur a repris la parole
            Json e;
            if (!parseJson(line, e)) return true;
            const std::string t = e["t"].str();
            if (t == "heard") {
                logf("entendu (Whisper, %d ms) : \"%s\"", int(e["ms"].num()), e["text"].str().c_str());
            } else if (t == "sentence") {
                Line ln{seq, {}, 24000, e["text"].str(), in.who};
                if (wavToPcm(unbase64(e["wav"].str()), ln.pcm, ln.rate)) {
                    if (++sentences == 1) {
                        logf("premiere phrase a %llu ms (%s, %d ms de synthese)", (unsigned long long)(now() - t0), e["engine"].str().c_str(),
                             int(e["ms"].num()));
                        toGame([seq] {
                            if (g_seq == seq) g_waiting = false;
                        });
                    }
                    std::lock_guard<std::mutex> l(g_linesM);
                    g_lines.push_back(std::move(ln));
                }
            } else if (t == "final") {
                done = true;
                Reply r = parseReplyJson(e["text"].str());
                r.heard = e["heard"].str();
                r.inTokens = int(e["inTokens"].num());
                r.outTokens = int(e["outTokens"].num());
                const bool groq = e["provider"].str() == "groq";
                int used = in.first;  // le modele Gemini qui a repondu, retrouve par son nom
                for (int k = 0; k < count; ++k)
                    if (e["model_id"].str() == kGeminiModels[k].id) used = k;
                const std::string groqModel = groq ? e["model_id"].str() : std::string();
                const uint64_t ms = uint64_t(e["ms"].num());
                toGame([in, r, used, ms, seq, groqModel] {
                    if (g_seq != seq) return;
                    g_waiting = false;
                    if (!r.ok) {
                        status("IA : " + r.error, 8000);
                        if (Npc* m = findNpc(in.who); m && m->mode == Mode::Thinking) m->mode = Mode::Listening;
                        return;
                    }
                    onReply(in.who, r, in.greet, used, ms, true, groqModel);
                });
            } else if (t == "error") {
                done = true;
                const std::string msg = e["msg"].str();
                toGame([in, msg, seq] {
                    if (g_seq != seq) return;
                    g_waiting = false;
                    status(msg, 8000);
                    if (Npc* m = findNpc(in.who); m && m->mode == Mode::Thinking) m->mode = Mode::Listening;
                });
            }
            return true;
        });
        if (done || g_seq != seq) return;
        logf("service local : %s (HTTP %d), Gemini prend le relais", h.error.c_str(), h.status);
        g_svc = SvcStarting;
        g_svcCheckedAt = 0;
        if (sentences == 0) toGame([in, seq] {
            if (g_seq != seq) return;
            if (!in.key.empty()) return cloudTurn(in);
            g_waiting = false;  // Groq seul : sans le service, personne pour comprendre la voix
            status(T3("Local service down: Groq can't hear you without it", "Service local en panne : sans lui, Groq ne peut pas t'entendre", "Yerel servis \xC3\xA7\xC3\xB6kt\xC3\xBC: o olmadan Groq seni duyamaz"), 7000);
            if (Npc* m = findNpc(in.who); m && m->mode == Mode::Thinking) m->mode = Mode::Listening;
        });
    });
}
