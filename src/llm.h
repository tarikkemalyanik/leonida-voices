// Client IA : requete HTTPS (WinHTTP), fournisseur Gemini (comprend la voix directement).
// La consigne est courte et fixe ; chaque echange n'envoie que la voix du joueur, une ligne d'etat du jeu et les
// derniers echanges avec ce PNJ (en texte), pour depenser le moins de tokens possible.
#pragma once
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "util.h"
#include "persona.h"

namespace lv {

struct HttpResult {
    int status = 0;
    std::string body, error;
};

inline HttpResult httpsRequest(const wchar_t* method, const std::wstring& host, const std::wstring& path,
                               const std::vector<std::wstring>& headers, const std::string& body, int timeoutMs = 25000);

inline HttpResult httpsPost(const std::wstring& host, const std::wstring& path, const std::vector<std::wstring>& headers,
                            const std::string& body, int timeoutMs = 25000) {
    return httpsRequest(L"POST", host, path, headers, body, timeoutMs);
}

inline HttpResult httpsRequest(const wchar_t* method, const std::wstring& host, const std::wstring& path,
                               const std::vector<std::wstring>& headers, const std::string& body, int timeoutMs) {
    HttpResult r;
    HINTERNET s = WinHttpOpen(L"LeonidaVoices/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET c = s ? WinHttpConnect(s, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET q = c ? WinHttpOpenRequest(c, method, path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    if (q) {
        WinHttpSetTimeouts(q, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
        std::wstring hs;
        for (const auto& h : headers) hs += h + L"\r\n";
        if (WinHttpSendRequest(q, hs.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hs.c_str(), hs.empty() ? 0 : DWORD(-1),
                               body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(), DWORD(body.size()), DWORD(body.size()), 0) &&
            WinHttpReceiveResponse(q, nullptr)) {
            DWORD code = 0, sz = sizeof(code);
            WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
            r.status = int(code);
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(q, &avail) && avail) {
                std::string chunk(avail, '\0');
                DWORD got = 0;
                if (!WinHttpReadData(q, chunk.data(), avail, &got) || !got) break;
                r.body.append(chunk.data(), got);
            }
        } else {
            r.error = "connexion impossible (" + std::to_string(GetLastError()) + ")";
        }
    } else {
        r.error = "WinHTTP indisponible (" + std::to_string(GetLastError()) + ")";
    }
    if (q) WinHttpCloseHandle(q);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return r;
}

// WAV PCM 16 bits mono -> echantillons ; on cherche le bloc "data" plutot que de supposer 44 octets d'en-tete.
inline bool wavToPcm(const std::vector<uint8_t>& wav, std::vector<int16_t>& pcm, int& rate) {
    size_t at = 12;
    while (at + 8 <= wav.size()) {
        uint32_t len;
        memcpy(&len, &wav[at + 4], 4);
        if (!memcmp(&wav[at], "fmt ", 4) && at + 16 <= wav.size()) memcpy(&rate, &wav[at + 12], 4);
        if (!memcmp(&wav[at], "data", 4)) {
            const size_t n = std::min<size_t>(len, wav.size() - at - 8) / 2;
            pcm.resize(n);
            memcpy(pcm.data(), &wav[at + 8], n * 2);
            return n > 0;
        }
        at += 8 + len + (len & 1);
    }
    return false;
}

// Un echange deja fait avec ce PNJ (texte seulement : la voix n'est envoyee qu'une fois).
struct Turn {
    std::string heard;  // ce que le joueur a dit (transcrit par l'IA)
    std::string reply;  // reponse JSON du PNJ telle que renvoyee
};

// Une action demandee. Une reponse peut en enchainer plusieurs ("follow+fight_all").
struct Act {
    std::string name, place;
    int tgt = -1, car = -1, n = 0;
};

struct Reply {
    bool ok = false;
    std::string error;
    std::string heard, say, act, mood;  // act : les noms joints par "+" (journal, memoire)
    std::vector<Act> acts;
    int tgt = -1, car = -1, n = 0, trust = 0, fear = 0;
    std::string place;
    std::string bio, note;  // qui il est (premiere rencontre) ; ce qu'il retient de cet echange
    std::string raw;  // JSON du PNJ (garde pour l'historique)
    int inTokens = 0, outTokens = 0;
};

struct Model {
    const char* id;
    const char* label;
    const char* thinking;  // niveau de reflexion le plus bas accepte par ce modele
};

inline const Model kGeminiModels[] = {
    {"gemini-3.5-flash-lite", "Gemini 3.5 Flash-Lite", "minimal"},
    {"gemini-3.6-flash", "Gemini 3.6 Flash", "minimal"},
    {"gemini-3.8-flash", "Gemini 3.8 Flash", "low"},
};

// Schema de la reponse : tout ce que le jeu doit faire tient dans quelques champs courts.
inline std::string replySchema(const std::vector<std::string>&) {
    // La liste des actions est dans la consigne ; le mod verifie l'action recue (pas d'enum ici : ~250 tokens de moins).
    return "{\"type\":\"OBJECT\",\"properties\":{"
           "\"heard\":{\"type\":\"STRING\"},\"say\":{\"type\":\"STRING\"},\"act\":{\"type\":\"STRING\"},"
           "\"tgt\":{\"type\":\"INTEGER\"},\"car\":{\"type\":\"INTEGER\"},\"place\":{\"type\":\"STRING\"},\"n\":{\"type\":\"INTEGER\"},"
           "\"mood\":{\"type\":\"STRING\",\"enum\":[\"calm\",\"happy\",\"amused\",\"scared\",\"angry\",\"suspicious\",\"sad\",\"flirty\",\"drunk\"]},"
           "\"trust\":{\"type\":\"INTEGER\"},\"fear\":{\"type\":\"INTEGER\"},\"bio\":{\"type\":\"STRING\"},\"note\":{\"type\":\"STRING\"}},"
           "\"required\":[\"heard\",\"say\",\"act\",\"mood\",\"trust\",\"fear\"],"
           // "mood" puis "say" juste apres "heard" : en flux (service local), la voix part des la premiere phrase ecrite, deja
           // avec le ton de l'humeur
           "\"propertyOrdering\":[\"heard\",\"mood\",\"say\",\"act\",\"tgt\",\"car\",\"place\",\"n\",\"trust\",\"fear\",\"note\",\"bio\"]}";
}

inline std::string geminiBody(const std::string& system, const std::vector<Turn>& history, const std::string& context,
                              const std::vector<uint8_t>* wav, const std::string& typed, const Model& model,
                              const std::vector<std::string>& actions, const char* audioNote = nullptr) {
    std::string b = "{\"systemInstruction\":{\"parts\":[{\"text\":" + jstr(system) + "}]},\"contents\":[";
    bool first = true;
    for (const Turn& t : history) {
        b += std::string(first ? "" : ",") + "{\"role\":\"user\",\"parts\":[{\"text\":" + jstr("PLAYER: " + t.heard) + "}]}";
        b += ",{\"role\":\"model\",\"parts\":[{\"text\":" + jstr(t.reply) + "}]}";
        first = false;
    }
    b += std::string(first ? "" : ",") + "{\"role\":\"user\",\"parts\":[";
    if (wav && audioNote) b += "{\"text\":" + jstr(audioNote) + "},";  // langue parlee (turc)
    if (wav) b += "{\"inlineData\":{\"mimeType\":\"audio/wav\",\"data\":\"" + base64(wav->data(), wav->size()) + "\"}},";
    else b += "{\"text\":" + jstr("PLAYER: " + typed) + "},";
    b += "{\"text\":" + jstr(context) + "}]}],";
    b += "\"generationConfig\":{\"responseMimeType\":\"application/json\",\"responseSchema\":" + replySchema(actions) +
         ",\"maxOutputTokens\":512,\"thinkingConfig\":{\"thinkingLevel\":\"" + model.thinking + "\"}}}";
    return b;
}

// "steal_car(2)+chauffeur(waypoint)" -> les actions, chacune avec son parametre (sinon ceux du JSON).
inline void splitActs(Reply& r) {
    std::vector<std::string> parts;
    std::string cur;
    int depth = 0;
    for (char c : r.act) {
        if (c == '(') ++depth;
        if (c == ')' && depth > 0) --depth;
        if (!depth && (c == '+' || c == ',' || c == ';' || c == '&' || c == '|')) {
            parts.push_back(cur), cur.clear();
            continue;
        }
        cur += c;
    }
    parts.push_back(cur);
    r.acts.clear();
    std::string joined;
    for (std::string part : parts) {
        std::string param;
        if (const size_t op = part.find('('); op != std::string::npos) {
            const size_t cl = part.find(')', op);
            param = part.substr(op + 1, cl == std::string::npos ? std::string::npos : cl - op - 1);
            part.erase(op);
        }
        std::string name;
        for (char c : part) {
            if (c == ' ' || c == '-') c = '_';
            if (c >= 'A' && c <= 'Z') c = char(c + 32);
            if ((c >= 'a' && c <= 'z') || c == '_' || (c >= '0' && c <= '9')) name += c;
        }
        while (!name.empty() && name.front() == '_') name.erase(0, 1);
        while (!name.empty() && name.back() == '_') name.pop_back();
        if (name.empty() || name == "none" || name == "listen") continue;
        if (name.find_first_not_of("0123456789") == std::string::npos) {  // "give_item_to(gun)+1" : le 1 est la cible
            if (!r.acts.empty()) r.acts.back().tgt = atoi(name.c_str());
            continue;
        }
        if (!actParam(name)) name = actAlias(name);
        if (!actParam(name)) {  // "give_ride_to1" : l'action collee a son numero
            const size_t e = name.find_last_not_of("0123456789_");
            if (e != std::string::npos && e + 1 < name.size()) {
                std::string base = name.substr(0, e + 1), digits;
                for (char c : name.substr(e + 1))
                    if (c != '_') digits += c;
                if (!actParam(base)) base = actAlias(base);
                if (actParam(base)) {
                    name = base;
                    if (param.empty()) param = digits;
                }
            }
        }
        Act a;
        a.name = name, a.tgt = r.tgt, a.car = r.car, a.place = r.place, a.n = r.n;
        while (!param.empty() && param.front() == ' ') param.erase(0, 1);
        while (!param.empty() && param.back() == ' ') param.pop_back();
        if (!param.empty()) {
            const char* kind = actParam(name);
            const std::string k = kind ? kind : "";
            const bool num = param.find_first_not_of("0123456789") == std::string::npos;
            if (!num) a.place = param;
            else if (k == "car") a.car = atoi(param.c_str());
            else if (k == "n") a.n = atoi(param.c_str());
            else a.tgt = atoi(param.c_str());
        }
        // l'IA met parfois le numero de la voiture dans tgt
        if ((std::string(actParam(name) ? actParam(name) : "") == "car") && a.car < 1 && a.tgt >= 1) a.car = a.tgt;
        bool dup = false;
        for (const Act& o : r.acts) dup = dup || o.name == a.name;
        if (dup || r.acts.size() >= 4) continue;
        joined += (joined.empty() ? "" : "+") + a.name;
        r.acts.push_back(a);
    }
    r.act = joined.empty() ? "none" : joined;
}

inline Reply parseReplyJson(const std::string& text) {
    Reply r;
    Json j;
    const size_t a = text.find('{');
    // Le parseur conserve les champs entierement lus avant une erreur de syntaxe.
    // Ne jamais appliquer les actions ou souvenirs d'une reponse tronquee.
    if (a == std::string::npos || !parseJson(text.substr(a), j) || j.kind != Json::Obj) {
        const auto say = j["say"].str();
        if (say.find_first_not_of(" \t\r\n") == std::string::npos) {
            r.error = "reponse illisible";
            return r;
        }
        r.say = say;
        r.heard = j["heard"].str();
        r.mood = "calm";
        r.act = "none";
        r.raw = "{\"say\":" + jstr(say) + ",\"act\":\"none\"}";
        r.ok = true;
        return r;
    }
    r.heard = j["heard"].str();
    r.say = j["say"].str();
    r.act = j["act"].str("none");
    r.mood = j["mood"].str("calm");
    r.tgt = j.has("tgt") ? int(j["tgt"].num(-1)) : -1;
    r.car = j.has("car") ? int(j["car"].num(-1)) : -1;
    r.place = j["place"].str();
    r.n = int(j["n"].num(0));
    r.trust = int(j["trust"].num(0));
    r.fear = int(j["fear"].num(0));
    r.bio = j["bio"].str();
    r.note = j["note"].str();
    splitActs(r);
    // memoire compacte : seulement ce que le PNJ a dit et fait
    r.raw = "{\"say\":" + jstr(r.say) + ",\"act\":" + jstr(r.act) + "}";
    r.ok = !r.say.empty() || !r.acts.empty();
    if (!r.ok) r.error = "reponse vide";
    return r;
}

inline Reply askGemini(const std::string& apiKey, const Model& model, const std::string& system, const std::vector<Turn>& history,
                       const std::string& context, const std::vector<uint8_t>* wav, const std::string& typed,
                       const std::vector<std::string>& actions, const char* audioNote = nullptr) {
    Reply r;
    const std::string body = geminiBody(system, history, context, wav, typed, model, actions, audioNote);
    const HttpResult h = httpsPost(L"generativelanguage.googleapis.com",
                                   L"/v1beta/models/" + widen(model.id) + L":generateContent",
                                   {L"Content-Type: application/json", L"x-goog-api-key: " + widen(apiKey)}, body, 6500);
    if (!h.error.empty()) {
        r.error = h.error;
        return r;
    }
    Json j;
    if (!parseJson(h.body, j)) {
        r.error = "HTTP " + std::to_string(h.status) + " : reponse illisible";
        return r;
    }
    if (h.status != 200) {
        r.error = "HTTP " + std::to_string(h.status) + " : " + j["error"]["message"].str("erreur");
        return r;
    }
    std::string text;
    const Json& parts = j["candidates"][size_t(0)]["content"]["parts"];
    for (const Json& p : parts.a)
        if (!p["thought"].b) text += p["text"].str();
    r = parseReplyJson(text);
    r.inTokens = int(j["usageMetadata"]["promptTokenCount"].num());
    r.outTokens = int(j["usageMetadata"]["candidatesTokenCount"].num() + j["usageMetadata"]["thoughtsTokenCount"].num());
    if (!r.ok && r.error.empty()) r.error = "reponse vide";
    if (!r.ok && text.empty()) r.error = "rien recu (" + j["candidates"][size_t(0)]["finishReason"].str("?") + ")";
    return r;
}

// ---- Synthese vocale Gemini (format verifie par tools/ttsprobe.cpp le 2026-12-13) ----
// generateContent sur un modele TTS : WAV 24 kHz mono 16 bits en reponse (inlineData), ~25 tokens audio par seconde.
constexpr const char* kTtsModel = "gemini-3.8-flash-lite-tts";
constexpr const char* kTtsModelBig = "gemini-3.8-flash-tts";

struct TtsResult {
    bool ok = false;
    std::string error;
    std::vector<int16_t> pcm;
    int rate = 24000, inTokens = 0, outTokens = 0;
};

inline TtsResult geminiSpeak(const std::string& apiKey, const std::string& voice, const std::string& text, const std::string& style,
                             const char* model = kTtsModel) {
    TtsResult t;
    std::string part = "{\"text\":" + jstr(text);
    if (!style.empty()) part += ",\"speech_metadata\":{\"style\":" + jstr(style) + "}";
    part += "}";
    const std::string body = "{\"contents\":[{\"role\":\"user\",\"parts\":[" + part +
                             "]}],\"generationConfig\":{\"responseModalities\":[\"AUDIO\"],\"speechConfig\":{\"voiceConfig\":{\"voice\":" + jstr(voice) + "}}}}";
    const HttpResult h = httpsPost(L"generativelanguage.googleapis.com", L"/v1beta/models/" + widen(model) + L":generateContent",
                                   {L"Content-Type: application/json", L"x-goog-api-key: " + widen(apiKey)}, body, 30000);
    if (!h.error.empty()) return t.error = h.error, t;
    Json j;
    if (!parseJson(h.body, j)) return t.error = "HTTP " + std::to_string(h.status) + " : reponse illisible", t;
    if (h.status != 200) return t.error = "HTTP " + std::to_string(h.status) + " : " + j["error"]["message"].str("erreur"), t;
    const std::vector<uint8_t> wav = unbase64(j["candidates"][size_t(0)]["content"]["parts"][size_t(0)]["inlineData"]["data"].str());
    wavToPcm(wav, t.pcm, t.rate);
    t.inTokens = int(j["usageMetadata"]["promptTokenCount"].num());
    t.outTokens = int(j["usageMetadata"]["candidatesTokenCount"].num());
    t.ok = !t.pcm.empty();
    if (!t.ok) t.error = "pas d'audio (" + j["candidates"][size_t(0)]["finishReason"].str("?") + ")";
    return t;
}

// Cree une voix a partir d'une description (accent, age, timbre). Gardee un an apres le dernier usage, 200 au plus.
inline std::string geminiDesignVoice(const std::string& apiKey, const std::string& name, const std::string& lang, bool male,
                                     const std::string& description, std::string& error) {
    const std::string body = "{\"store\":true,\"voice\":{\"type\":\"prompted\",\"display_name\":" + jstr(name) + ",\"language_code\":" + jstr(lang) +
                             ",\"gender\":\"" + (male ? "male" : "female") + "\",\"prompted\":{\"input\":" + jstr(description) + "}}}";
    const HttpResult h = httpsPost(L"generativelanguage.googleapis.com", L"/v1beta/voices",
                                   {L"Content-Type: application/json", L"x-goog-api-key: " + widen(apiKey)}, body, 90000);
    if (!h.error.empty()) return error = h.error, std::string();
    Json j;
    if (!parseJson(h.body, j)) return error = "HTTP " + std::to_string(h.status) + " : reponse illisible", std::string();
    if (h.status != 200) return error = "HTTP " + std::to_string(h.status) + " : " + j["error"]["message"].str("erreur"), std::string();
    return j["id"].str();
}

}  // namespace lv
