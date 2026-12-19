// Service de voix locales (service/server.py) : Whisper + Qwen3-TTS sur la carte graphique, Gemini en texte seul.
// Le mod le lance (pythonw, sans fenetre), verifie qu'il repond, lui fait preparer les voix de reference a partir des
// voix Gemini deja creees, et lui parle en HTTP sur 127.0.0.1. Le service s'arrete tout seul quand le jeu se ferme.
// Inclus dans voices.cpp (espace anonyme) apres spawnTask.

// dossier du service : mods\LeonidaVoices\service (install.ps1), ou [local] home dans l'ini s'il est installe ailleurs
std::wstring localHome() { return iniStr(L"local", L"home", (g_dir + L"\\LeonidaVoices\\service").c_str()); }
int localPort() { return iniInt(L"local", L"port", 8765); }

// Requete HTTP vers le service. onLine recoit chaque ligne de la reponse (NDJSON) des qu'elle arrive et peut
// arreter la lecture en renvoyant false ; sans onLine, la reponse entiere est dans body.
HttpResult localHttp(const wchar_t* method, const std::wstring& path, const std::string& body, int timeoutMs,
                     const std::function<bool(const std::string&)>& onLine = nullptr) {
    HttpResult r;
    HINTERNET s = WinHttpOpen(L"LeonidaVoices/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET c = s ? WinHttpConnect(s, L"127.0.0.1", INTERNET_PORT(localPort()), 0) : nullptr;
    HINTERNET q = c ? WinHttpOpenRequest(c, method, path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0) : nullptr;
    if (q) {
        WinHttpSetTimeouts(q, 2000, 2000, timeoutMs, timeoutMs);
        const wchar_t* hs = L"Content-Type: application/json\r\n";
        if (WinHttpSendRequest(q, body.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hs, body.empty() ? 0 : DWORD(-1),
                               body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(), DWORD(body.size()), DWORD(body.size()), 0) &&
            WinHttpReceiveResponse(q, nullptr)) {
            DWORD code = 0, sz = sizeof(code);
            WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
            r.status = int(code);
            std::string pending;
            bool go = true;
            DWORD avail = 0;
            while (go && WinHttpQueryDataAvailable(q, &avail) && avail) {
                std::string chunk(avail, '\0');
                DWORD got = 0;
                if (!WinHttpReadData(q, chunk.data(), avail, &got) || !got) break;
                if (!onLine) {
                    r.body.append(chunk.data(), got);
                    continue;
                }
                pending.append(chunk.data(), got);
                for (size_t nl; go && (nl = pending.find('\n')) != std::string::npos;) {
                    const std::string line = pending.substr(0, nl);
                    pending.erase(0, nl + 1);
                    if (!line.empty()) go = onLine(line);
                }
            }
            if (go && onLine && !pending.empty()) onLine(pending);
        } else {
            r.error = "service local injoignable (" + std::to_string(GetLastError()) + ")";
        }
    } else {
        r.error = "WinHTTP indisponible (" + std::to_string(GetLastError()) + ")";
    }
    if (q) WinHttpCloseHandle(q);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return r;
}

enum Svc { SvcOff, SvcStarting, SvcReady, SvcFailed };
std::atomic<int> g_svc{SvcOff};
std::atomic<bool> g_svcBusy{false};
std::atomic<uint64_t> g_svcCheckedAt{0};
std::atomic<int> g_svcVoices{0};
std::atomic<bool> g_svcWarm{false};
uint64_t g_svcLaunchedAt = 0;  // seulement dans la tache de verification
bool g_svcPrepSent = false;
std::mutex g_svcM;
std::string g_svcInfo;  // ce que le menu affiche

void svcInfo(const std::string& s) {
    std::lock_guard<std::mutex> l(g_svcM);
    if (s != g_svcInfo) logf("service local : %s", s.c_str());
    g_svcInfo = s;
}
std::string svcInfoText() {
    std::lock_guard<std::mutex> l(g_svcM);
    return g_svcInfo;
}

bool launchService() {
    const std::wstring home = localHome(), py = home + L"\\venv\\Scripts\\pythonw.exe", script = home + L"\\server.py";
    if (GetFileAttributesW(py.c_str()) == INVALID_FILE_ATTRIBUTES || GetFileAttributesW(script.c_str()) == INVALID_FILE_ATTRIBUTES) {
        svcInfo(T3("not installed (service\\install.ps1)", "pas install\xC3\xA9 (service\\install.ps1)", "kurulu de\xC4\x9Fil (service\\install.ps1)"));
        return false;
    }
    std::wstring cmd = L"\"" + py + L"\" \"" + script + L"\" --port " + std::to_wstring(localPort()) + L" --parent " +
                       std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(py.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | ABOVE_NORMAL_PRIORITY_CLASS, nullptr,
                        home.c_str(), &si, &pi)) {
        svcInfo("lancement impossible (" + std::to_string(GetLastError()) + ")");
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    logf("service local lance (pid %lu) depuis %ls", pi.dwProcessId, home.c_str());
    return true;
}

// Voix Gemini deja creees -> liste pour /voices/prepare (le service en tire ses voix de reference, une fois).
std::string prepareList() {
    std::string v;
    std::lock_guard<std::mutex> l(g_voiceM);
    for (const auto& [lk, id] : g_voiceIds) {
        const std::string lang = lk.substr(0, 2), bucket = lk.substr(3);
        v += std::string(v.empty() ? "" : ",") + "{\"name\":" + jstr(lang + "_" + bucket) + ",\"id\":" + jstr(id) + ",\"lang\":" + jstr(lang) + "}";
    }
    return "[" + v + "]";
}

// Tache de fond : le service repond-il ? sinon on le lance ; une fois pret, on lui fait preparer les voix.
void svcCheck() {
    const HttpResult h = localHttp(L"GET", L"/health", "", 1500);
    Json j;
    if (h.error.empty() && h.status == 200 && parseJson(h.body, j)) {
        const bool stt = j["stt"].b, qwen = j["qwen"].b;
        const int voices = int(j["voices"].a.size());
        g_svcVoices = voices;
        g_svcWarm = j["qwen_warm"].b;
        if (!j["stt_error"].str().empty() || !j["qwen_error"].str().empty()) {
            g_svc = SvcFailed;
            svcInfo(T3("error (see service.log)", "erreur (voir service.log)", "hata (service.log dosyas\xC4\xB1na bak)"));
            logf("service local : %s / %s", j["stt_error"].str().c_str(), j["qwen_error"].str().c_str());
        } else if (stt && qwen) {
            g_svc = SvcReady;
            size_t want = 0;
            {
                std::lock_guard<std::mutex> l(g_voiceM);
                want = g_voiceIds.size();
            }
            const std::string key = apiKey();
            if (!j["preparing"].b && size_t(voices) < want && !key.empty() && !g_svcPrepSent) {
                g_svcPrepSent = true;
                localHttp(L"POST", L"/voices/prepare", "{\"key\":" + jstr(key) + ",\"voices\":" + prepareList() + "}", 5000);
            }
            svcInfo(fmt(T3("ready, %d voices%s", "pr\xC3\xAAt, %d voix%s", "haz\xC4\xB1r, %d ses%s"), voices,
                        j["preparing"].b ? (T3(" (+ preparing)", " (+ en pr\xC3\xA9paration)", " (+ haz\xC4\xB1rlan\xC4\xB1yor)")) : ""));
        } else {
            g_svc = SvcStarting;
            svcInfo(T3("loading models...", "chargement des mod\xC3\xA8les...", "modeller y\xC3\xBCkleniyor..."));
        }
        return;
    }
    // pas de reponse : lance (une fois toutes les 4 min au plus : le premier chargement peut etre long)
    if (g_svcLaunchedAt == 0 || now() - g_svcLaunchedAt > 240000) {
        if (g_svcLaunchedAt) logf("service local : toujours muet apres 4 min, nouvel essai");
        g_svcLaunchedAt = now();
        g_svc = launchService() ? SvcStarting : SvcFailed;
        if (g_svc == SvcStarting) svcInfo(T3("starting...", "d\xC3\xA9marrage...", "ba\xC5\x9Flat\xC4\xB1l\xC4\xB1yor..."));
    }
}

// Appelee par la fibre : verifie le service toutes les 3 s tant qu'il demarre, toutes les 20 s ensuite.
void svcTick() {
    if (!C.enabled || voiceMode() != 2) return;  // en turc, pas de service local (voix Gemini)
    const uint64_t every = g_svc == SvcReady ? 20000 : g_svc == SvcFailed ? 30000 : 3000;
    if (now() - g_svcCheckedAt < every || g_svcBusy.exchange(true)) return;
    g_svcCheckedAt = now();
    spawnTask([] {
        svcCheck();
        g_svcBusy = false;
    });
}

bool svcReady() { return voiceMode() == 2 && g_svc == SvcReady; }

std::string localVoiceName(const std::string& bucket) { return std::string(langCode()) + "_" + bucket; }

// Une replique hors conversation (alerte, essai d'accent) avec la voix locale : true si elle a ete jouee.
bool speakLocal(const std::string& bucket, const std::string& text, uint64_t tag = 0, const std::string& mood = {}) {
    const std::string body = "{\"text\":" + jstr(text) + ",\"voice\":" + jstr(localVoiceName(bucket)) + ",\"lang\":\"" +
                             langCode() + "\",\"sex\":\"" + (bucket.size() && bucket.back() == 'f' ? "f" : "m") + "\",\"mood\":" + jstr(mood) + "}";
    const HttpResult h = localHttp(L"POST", L"/tts", body, 30000);
    std::vector<int16_t> pcm;
    int rate = 24000;
    if (!h.error.empty() || h.status != 200 || !wavToPcm(std::vector<uint8_t>(h.body.begin(), h.body.end()), pcm, rate)) {
        logf("voix locale : %s", h.error.empty() ? ("HTTP " + std::to_string(h.status)).c_str() : h.error.c_str());
        return false;
    }
    g_player.play(std::move(pcm), rate, float(C.volume) / 100.f, tag);
    return true;
}
