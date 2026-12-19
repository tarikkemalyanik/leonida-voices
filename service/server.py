# Leonida Voices - service local : la voix tourne sur le PC (Whisper + Qwen3-TTS sur la carte graphique) ;
# seul le texte part vers Gemini. Lance et surveille par le mod (LeonidaVoices.asi), ecoute 127.0.0.1 uniquement.
#
#   GET  /health           etat des moteurs et des voix
#   POST /transcribe       {wav, lang}                          -> {text}                    (Whisper large-v3-turbo)
#   POST /tts              {text, voice, lang, sex}             -> audio/wav                 (Qwen3-TTS clone ; Piper en secours)
#   POST /chat             comme /turn, sans voix                -> NDJSON
#   POST /turn             {key, groq_key, wav|text, body, models, voice, lang, sex}
#                          models : [{id, thinking}] Gemini, ou {provider:"groq", id} Groq, dans l'ordre a essayer
#                          -> NDJSON : heard, sentence (wav de chaque phrase des qu'elle est prete), final, error
#   POST /cancel           arrete le tour en cours (le joueur reparle)
#   POST /voices/prepare   {key, voices:[{name, id, lang}]} : voix de reference tirees des echantillons Gemini
#
# Le corps de la requete Gemini est construit par le mod (meme consigne, meme schema, meme historique que sans le
# service) ; le texte transcrit remplace %%HEARD%%. Le flux de Gemini est lu au fil de l'eau : chaque phrase de
# "say" terminee part tout de suite en synthese, la suivante s'ecrit pendant que la premiere est jouee.
import argparse
import base64
import ctypes
import io
import json
import logging
import os
import queue
import re
import sys
import threading
import time
import urllib.error
import urllib.request
import wave
from pathlib import Path

ROOT = Path(os.environ.get("LV_HOME") or Path(__file__).resolve().parent)
os.environ.setdefault("HF_HOME", str(ROOT / "hf"))
os.environ.setdefault("HF_HUB_DISABLE_SYMLINKS_WARNING", "1")

import numpy as np  # noqa: E402
import soundfile as sf  # noqa: E402
from fastapi import FastAPI, Request  # noqa: E402
from fastapi.responses import Response, StreamingResponse  # noqa: E402

VOICES = ROOT / "voices"
LOG = logging.getLogger("lv")
app = FastAPI()
GPU = threading.Lock()  # Whisper et Qwen se partagent la carte : un calcul a la fois
LAST_USE = [time.time()]


# ---------------------------------------------------------------------------------------------------------------
# Whisper : ce que dit le joueur (0,3 s pour une phrase sur la carte graphique)
# ---------------------------------------------------------------------------------------------------------------
class Stt:
    def __init__(self, model="openai/whisper-large-v3-turbo"):
        self.model_id, self.pipe, self.error = model, None, ""

    def load(self):
        try:
            import torch
            from transformers import pipeline
            self.pipe = pipeline("automatic-speech-recognition", model=self.model_id, dtype=torch.float16, device="cuda:0")
            self.transcribe(np.zeros(16000, dtype=np.float32), "fr")
            LOG.info("whisper pret (%s)", self.model_id)
        except Exception as e:
            self.error = f"{type(e).__name__}: {e}"
            LOG.exception("whisper indisponible")

    def transcribe(self, audio, lang="fr", timestamps=False, hint=""):
        if self.pipe is None:
            raise RuntimeError("whisper pas pret" + (f" ({self.error})" if self.error else ""))
        gk = {"language": {"fr": "french", "tr": "turkish"}.get(lang, "english"), "task": "transcribe"}
        if hint:  # prenoms des gens autour : Whisper les ecrit juste (idee de ViceNET)
            try:
                gk["prompt_ids"] = self.pipe.tokenizer.get_prompt_ids(hint, return_tensors="pt").to(self.pipe.device)
            except Exception:
                LOG.warning("indice Whisper ignore", exc_info=True)
        with GPU:
            try:
                out = self.pipe({"raw": audio, "sampling_rate": 16000}, return_timestamps=timestamps, generate_kwargs=gk)
            except Exception:
                if "prompt_ids" not in gk:
                    raise
                gk.pop("prompt_ids")
                out = self.pipe({"raw": audio, "sampling_rate": 16000}, return_timestamps=timestamps, generate_kwargs=gk)
        text = out if timestamps else out["text"].strip()
        if hint and not timestamps and text.startswith(hint.strip()):  # certaines versions recopient l'indice
            text = text[len(hint.strip()):].strip()
        return text


# ---------------------------------------------------------------------------------------------------------------
# Qwen3-TTS 0.6B Base : clone la voix de reference du PNJ (faster-qwen3-tts : graphes CUDA ; fastloop.py : sans attentes)
# ---------------------------------------------------------------------------------------------------------------
class Qwen:
    warming = False

    def __init__(self, model="Qwen/Qwen3-TTS-12Hz-0.6B-Base"):
        self.model_id, self.model, self.error, self.warm = model, None, "", False

    def load(self):
        try:
            import torch
            from faster_qwen3_tts import FasterQwen3TTS
            import fastloop
            fastloop.install()  # boucle sans attentes de la carte a chaque pas (voir fastloop.py)
            self.model = FasterQwen3TTS.from_pretrained(self.model_id, device="cuda", dtype=torch.bfloat16)
            LOG.info("qwen3-tts charge (%s)", self.model_id)
            self.warming = True
            try:
                self.warmup()
            finally:
                self.warming = False
        except Exception as e:
            self.error = f"{type(e).__name__}: {e}"
            LOG.exception("qwen3-tts indisponible")

    def warmup(self):
        """La toute premiere phrase prepare les graphes CUDA (~20 s) : on la fait des qu'une voix existe."""
        if self.warm or self.model is None:
            return
        refs = ready_voices()
        if not refs:
            return
        t = time.time()
        try:
            self.say("Salut, ça va ?", refs[0], "fr")
            self.say("Ouais, tranquille.", refs[0], "fr")
            self.warm = True
            LOG.info("qwen3-tts pret (%.1f s de preparation)", time.time() - t)
        except Exception:
            LOG.exception("qwen3-tts : preparation")

    def say(self, text, voice, lang, xvec=True, mood=""):
        """(audio, frequence) ; None si Qwen s'est perdu (il bafouille sans fin : « je... je... je... »).

        xvec : timbre seul (empreinte de la voix). En imitation complete (extrait + son texte dans le contexte), Qwen
        recopiait l'extrait ou bafouillait sur une voix sur deux (mesure 2026-12-14 : 64 pas par phrase au lieu de 36,
        « Je... Je... Je... ») ; en timbre seul, 9 phrases sur 9 justes, 2x moins de calcul, l'extrait n'est plus decode."""
        import fastloop
        d = VOICES / voice
        ref_text = (d / "ref.txt").read_text(encoding="utf-8").strip()
        with GPU:
            fastloop.ABORT.clear()
            # 12 pas par seconde, ~14 caracteres dits par seconde : au plus ~2x la duree normale + 3 s
            fastloop.LIMIT[0] = int(len(text) * 1.6) + 36
            wavs, sr = self.model.generate_voice_clone(text=text, language="French" if lang == "fr" else "English",
                                                       ref_audio=str(d / "ref.wav"), ref_text=ref_text, xvec_only=xvec,
                                                       instruct=MOOD_TONE.get(mood))
            if fastloop.ABORT.is_set() or not len(wavs) or wavs[0] is None:
                raise RuntimeError("annule")
            lost = fastloop.STATS["steps"] >= fastloop.LIMIT[0]
            LOG.info("qwen%s : %d pas a %.1f ms%s", "" if xvec else " (imitation)", fastloop.STATS["steps"],
                     fastloop.STATS["ms_per_step"], " -> perdu, jete" if lost else "")
            if lost:
                return None
            return np.asarray(wavs[0], dtype=np.float32).reshape(-1), int(sr)


class Piper:
    """Secours sur le processeur : une voix homme et une voix femme par langue (rhasspy/piper-voices)."""
    MODELS = {("fr", "m"): "fr_FR-tom-medium", ("fr", "f"): "fr_FR-siwis-medium",
              ("en", "m"): "en_US-ryan-medium", ("en", "f"): "en_US-amy-medium"}

    def __init__(self):
        self.voices, self.lock = {}, threading.Lock()

    def say(self, text, lang, sex):
        from piper import PiperVoice
        key = (lang if lang in ("fr", "en") else "fr", sex if sex in ("m", "f") else "m")
        with self.lock:
            if key not in self.voices:
                self.voices[key] = PiperVoice.load(str(ROOT / "piper" / f"{self.MODELS[key]}.onnx"))
            buf = io.BytesIO()
            with wave.open(buf, "wb") as w:
                self.voices[key].synthesize_wav(text, w)
        buf.seek(0)
        data, sr = sf.read(buf, dtype="float32")
        return data, int(sr)


STT, QWEN, PIPER = Stt(), Qwen(), Piper()
WATCHDOG_S = 5.0       # phrase pas finie apres 5 s + 2x sa duree probable : elle est faite par Piper
SLOW = {"until": 0.0}  # Qwen trop lent (carte prise par le jeu) : Piper pendant un moment


def ready_voices():
    if not VOICES.exists():
        return []
    return sorted(p.name for p in VOICES.glob("*") if (p / "ref.wav").exists() and (p / "ref.txt").exists())


FAMILIES = [["haitian", "african", "antillais", "jamaican"], ["cuban", "latino", "brazilian"], ["american", "southern", "newyork"],
            ["british", "german", "italian", "russian", "quebec"]]


def pick_voice(voice, lang, sex):
    """La voix demandee, sinon une voix prete du meme sexe et de la meme langue (meme famille d'accent d'abord)."""
    refs = ready_voices()
    if voice in refs:
        return voice
    parts = voice.split("_")
    acc = parts[1] if len(parts) >= 3 else ""
    for fam in FAMILIES:
        if acc in fam:
            for a in fam:
                if f"{lang}_{a}_{sex}" in refs:
                    return f"{lang}_{a}_{sex}"
    same = [r for r in refs if r.startswith(lang + "_") and r.endswith("_" + sex)]
    return same[0] if same else ""


# Ton de la voix selon l'humeur du PNJ (consigne en anglais : mesure 2026-12-14, en colere la voix monte de ~128 a ~190 Hz
# et Whisper entend des points d'exclamation ; en francais la consigne ne change presque rien). Calme : voix normale.
MOOD_TONE = {
    "angry": "Speak in a very angry, aggressive, shouting voice.",
    "scared": "Speak in a terrified, panicked, trembling voice.",
    "sad": "Speak in a sad, low, tired voice.",
    "happy": "Speak in a cheerful, upbeat, happy voice.",
    "amused": "Speak in an amused voice, almost laughing.",
    "flirty": "Speak in a flirty, playful, seductive voice.",
    "suspicious": "Speak in a wary, suspicious, guarded voice.",
    "drunk": "Speak like a drunk person, slurring the words.",
}


def strip_tags(t):
    return re.sub(r"\s+", " ", re.sub(r"<[^>]*>|\*[^*]*\*|\[[^\]]*\]", " ", t)).strip()


def speak(text, voice, lang, sex, stop=None, imitate=False, mood=""):
    """(audio float32, frequence, moteur, ms). Qwen d'abord, chronometre ; Piper s'il est trop lent ou absent."""
    stop = stop or threading.Event()
    clean = strip_tags(text)
    t0 = time.time()
    if not clean:
        return np.zeros(1, np.float32), 24000, "none", 0
    v = pick_voice(voice, lang, sex)
    if QWEN.model is not None and v and time.time() >= SLOW["until"]:
        import fastloop
        box = {}

        def run():
            try:
                r = QWEN.say(clean, v, lang, xvec=not imitate, mood=mood)
                if r is not None:
                    box["r"] = r
                else:
                    box["e"] = "phrase ratee (bafouillage)"
            except Exception as e:
                box["e"] = e

        th = threading.Thread(target=run, daemon=True)
        th.start()
        # chronometre : 5 s + le double de la duree probable de la phrase (~14 caracteres par seconde de voix)
        budget = (WATCHDOG_S + 2.0 * len(clean) / 14.0) if QWEN.warm else 60
        deadline = time.time() + budget
        while th.is_alive() and time.time() < deadline and not stop.is_set():
            th.join(0.05)
        if th.is_alive():
            fastloop.ABORT.set()
            if not stop.is_set():
                SLOW["until"] = time.time() + 20
                LOG.warning("qwen : plus de %.1f s pour \"%s\", Piper pendant 20 s", budget, clean)
            th.join(10)
        elif "r" in box:
            QWEN.warm = True
            audio, sr = box["r"]
            return audio, sr, "qwen", int((time.time() - t0) * 1000)
        else:
            LOG.warning("qwen : %s", box.get("e"))
        if stop.is_set():
            return np.zeros(1, np.float32), 24000, "none", 0
    audio, sr = PIPER.say(clean, lang, sex)
    return audio, sr, "piper", int((time.time() - t0) * 1000)


def wav_bytes(audio, sr):
    buf = io.BytesIO()
    sf.write(buf, np.clip(audio, -1, 1), sr, format="WAV", subtype="PCM_16")
    return buf.getvalue()


def decode_wav(b64):
    data, sr = sf.read(io.BytesIO(base64.b64decode(b64)), dtype="float32")
    if data.ndim > 1:
        data = data.mean(axis=1)
    if sr != 16000:
        data = np.interp(np.linspace(0, len(data) - 1, int(len(data) * 16000 / sr)), np.arange(len(data)), data).astype(np.float32)
    return data


# ---------------------------------------------------------------------------------------------------------------
# Gemini en flux (texte seul) et decoupage de "say" phrase par phrase
# ---------------------------------------------------------------------------------------------------------------
def gemini_stream(key, model, body, stop):
    req = urllib.request.Request(
        f"https://generativelanguage.googleapis.com/v1beta/models/{model}:streamGenerateContent?alt=sse",
        data=body.encode("utf-8"), headers={"Content-Type": "application/json", "x-goog-api-key": key})
    with urllib.request.urlopen(req, timeout=5) as r:
        for raw in r:
            if stop.is_set():
                return
            line = raw.decode("utf-8", "replace").strip()
            if not line.startswith("data:") or line[5:].strip() == "[DONE]":
                continue
            ev = json.loads(line[5:])
            for part in (ev.get("candidates") or [{}])[0].get("content", {}).get("parts", []):
                if not part.get("thought") and part.get("text"):
                    yield "text", part["text"]
            if ev.get("usageMetadata"):
                yield "usage", ev["usageMetadata"]


# ---------------------------------------------------------------------------------------------------------------
# Groq (secours ou premier choix) : meme consigne que Gemini, convertie au format OpenAI. Reponse en un bloc (Groq ne
# garantit pas le JSON en flux) : il est assez rapide pour que ca ne se sente pas.
# ---------------------------------------------------------------------------------------------------------------
GROQ_URL = os.environ.get("LV_GROQ_URL", "https://api.groq.com/openai/v1/chat/completions")
REPLY_KEYS = "heard, mood, say, act, tgt, car, place, n, trust, fear"


def groq_messages(gbody):
    """Requete Gemini (texte) -> messages OpenAI."""
    g = json.loads(gbody)
    system = "\n".join(p.get("text", "") for p in g.get("systemInstruction", {}).get("parts", []))
    sch = g.get("generationConfig", {}).get("responseSchema", {})
    moods = sch.get("properties", {}).get("mood", {}).get("enum", [])
    keys = ", ".join(sch.get("propertyOrdering") or []) or REPLY_KEYS  # le mod donne l'ordre (bio, note...)
    system += ("\nAnswer with ONE JSON object only, keys in this order: " + keys +
               ". heard, say, act, place, note, bio: strings; tgt, car, n, trust, fear: integers" +
               (". mood: one of " + "/".join(moods) if moods else "") + ".")
    msgs = [{"role": "system", "content": system}]
    for c in g.get("contents", []):
        text = "\n".join(p["text"] for p in c.get("parts", []) if "text" in p)
        msgs.append({"role": "assistant" if c.get("role") == "model" else "user", "content": text})
    return msgs


def groq_call(key, model, gbody, stop):
    """Rend ("text", json) puis ("usage", {...}) comme gemini_stream."""
    payload = {"model": model, "messages": groq_messages(gbody), "max_completion_tokens": 700, "temperature": 0.7,
               "response_format": {"type": "json_object"}}
    if "gpt-oss" in model:
        payload["reasoning_effort"] = "low"  # il reflechit un peu avant de repondre : le minimum
    elif "qwen" in model:
        payload["reasoning_effort"] = "none"  # repond sans reflechir : ~0,5 s
    for attempt in (0, 1):
        req = urllib.request.Request(GROQ_URL, data=json.dumps(payload).encode("utf-8"),
                                     headers={"Content-Type": "application/json", "Authorization": "Bearer " + key,
                                              "User-Agent": "LeonidaVoices"})
        try:
            with urllib.request.urlopen(req, timeout=5) as r:
                out = json.loads(r.read())
            break
        except urllib.error.HTTPError as e:
            if e.code == 400 and attempt == 0 and "response_format" in payload:  # modele sans mode JSON : sans
                payload.pop("response_format")
                continue
            raise
    if stop.is_set():
        return
    text = (out.get("choices") or [{}])[0].get("message", {}).get("content") or ""
    a, z = text.find("{"), text.rfind("}")
    yield "text", text[a:z + 1] if a >= 0 and z > a else text
    u = out.get("usage", {})
    yield "usage", {"promptTokenCount": u.get("prompt_tokens", 0), "candidatesTokenCount": u.get("completion_tokens", 0)}


class SayExtractor:
    """Lit la valeur de "say" dans un JSON qui arrive par morceaux et rend chaque phrase terminee."""

    def __init__(self):
        self.buf, self.start, self.say, self.done, self.cut = "", -1, "", False, 0

    def feed(self, chunk):
        self.buf += chunk
        if self.done:
            return []
        if self.start < 0:
            m = re.search(r'"say"\s*:\s*"', self.buf)
            if not m:
                return []
            self.start = m.end()
        out, esc, i = [], False, self.start
        while i < len(self.buf):
            c = self.buf[i]
            if esc:
                if c == "u" and i + 4 < len(self.buf):
                    try:
                        out.append(chr(int(self.buf[i + 1:i + 5], 16)))
                    except ValueError:
                        out.append("�")
                    i += 4
                elif c == "u":
                    break  # sequence \uXXXX pas encore arrivee en entier
                else:
                    out.append({"n": " ", "t": " "}.get(c, c))
                esc = False
            elif c == "\\":
                esc = True
            elif c == '"':
                self.done = True
                break
            else:
                out.append(c)
            i += 1
        self.say = "".join(out).encode("utf-16-le", "surrogatepass").decode("utf-16-le", "replace")
        return self.sentences(final=self.done)

    def sentences(self, final=False):
        res = []
        while True:
            rest = self.say[self.cut:]
            m = re.search(r"[.!?…]+[\"'»)]*\s", rest)
            if final and not m:
                if strip_tags(rest):
                    res.append(rest.strip())
                self.cut = len(self.say)
                return res
            if not m:
                return res
            piece = rest[:m.end()].strip()
            self.cut += m.end()
            if len(strip_tags(piece)) >= 2:
                res.append(piece)
            elif res:
                res[-1] += " " + piece


def first_pieces(s):
    """Premiere phrase longue : coupee a la 1re virgule (ni trop tot ni trop tard) pour que la voix parte plus vite.
    Le debut (~1 s de voix) est pret en ~0,5 s ; la suite se fait pendant qu'il est joue."""
    clean = strip_tags(s)
    if len(clean) < 38:
        return [s]
    for m in re.finditer(r",\s", s):
        head, tail = s[:m.start() + 1].strip(), s[m.end():].strip()
        if 12 <= len(strip_tags(head)) and len(strip_tags(tail)) >= 10:
            return [head, tail]
    return [s]


TURN = {"id": 0, "stop": threading.Event()}


LIMITED = {}  # "fournisseur modele" -> heure jusqu'a laquelle on le saute (limite atteinte)


def validated_reply(raw, who, spoken=""):
    """Garder la parole seule si les metadonnees qui la suivent sont invalides."""
    start = raw.find("{")
    try:
        if start < 0:
            raise ValueError("objet absent")
        obj, _ = json.JSONDecoder().raw_decode(raw, start)
        say, act = obj.get("say"), obj.get("act")
        if not (isinstance(say, str) and say.strip()) and not (
                isinstance(act, str) and act.strip().lower() not in ("", "none", "listen")):
            raise ValueError("reponse vide")
        return json.dumps(obj, allow_nan=False)
    except ValueError as exc:
        # Meme champ que celui lu en flux. Ne pas redemarrer une voix deja jouee.
        match = re.search(r'"say"\s*:\s*"', raw)
        text = spoken
        if match:
            try:
                text, _ = json.JSONDecoder().raw_decode(raw, match.end() - 1)
            except ValueError:
                pass
        if not text.strip():
            raise ValueError("aucune phrase complete") from exc
        LOG.warning("IA %s : parole seule, JSON invalide a %s (%d caracteres)", who, getattr(exc, "pos", "?"), len(raw))
        return json.dumps({"say": text, "act": "none", "mood": "calm"})


def run_turn(req, turn_id, stop, with_voice=True):
    def ev(**k):
        return (json.dumps(k, ensure_ascii=False) + "\n").encode("utf-8")

    def alive():
        return TURN["id"] == turn_id and not stop.is_set()

    LAST_USE[0] = time.time()
    t0 = time.time()
    lang, voice, sex = req.get("lang", "fr"), req.get("voice", ""), req.get("sex", "m")
    heard = req.get("text", "")
    if req.get("wav"):
        try:
            heard = STT.transcribe(decode_wav(req["wav"]), lang, hint=req.get("hint", ""))
        except Exception as e:
            yield ev(t="error", msg=f"micro (Whisper) : {e}")
            return
        yield ev(t="heard", text=heard, ms=int((time.time() - t0) * 1000))
        if not heard:
            heard = "(says something you could not make out)"
    if not alive():
        return
    heard_json = json.dumps(heard, ensure_ascii=False)[1:-1]
    err = ""
    models = [m for m in req.get("models", []) if (req.get("groq_key") if m.get("provider") == "groq" else req.get("key"))]
    # Try the other provider after one failure if both keys are present.
    if models:
        first = models[0].get("provider", "gemini")
        for i, candidate in enumerate(models):
            if candidate.get("provider", "gemini") != first:
                models.insert(1, models.pop(i))
                break
    ready = [m for m in models if LIMITED.get(m.get("provider", "gemini") + " " + m["id"], 0) < time.time()]
    if ready:  # ceux qui ont atteint leur limite il y a moins d'une minute passent en dernier
        models = ready + [m for m in models if m not in ready]
    deadline = time.monotonic() + 10
    for k, m in enumerate(models):
        if not alive():
            return
        if k and time.monotonic() >= deadline:
            break
        body = req["body"].replace("%%HEARD%%", heard_json)
        groq = m.get("provider") == "groq"
        who = ("groq " if groq else "gemini ") + m["id"]
        if not groq:
            body = re.sub(r'"thinkingLevel":"[a-z]+"', f'"thinkingLevel":"{m.get("thinking", "minimal")}"', body)
        ex, raw, usage, sent, mood = SayExtractor(), "", {}, 0, ""
        try:
            src = groq_call(req["groq_key"], m["id"], body, stop) if groq else gemini_stream(req["key"], m["id"], body, stop)
            for kind, val in src:
                if not alive():
                    return
                if kind == "usage":
                    usage = val
                    continue
                raw += val
                if not mood:
                    mm = re.search(r'"mood"\s*:\s*"([a-z_]+)"', raw)
                    mood = mm.group(1) if mm else ""
                # Gemini arrive par morceaux : chaque phrase terminee est dite tout de suite. Groq arrive d'un bloc : ses
                # phrases attendent la fin, pour que l'action parte avant la synthese de toute la voix.
                for s0 in ex.feed(val) if with_voice and not groq else []:
                    for s in (first_pieces(s0) if sent == 0 else [s0]):
                        a, sr, engine, ms = speak(s, voice, lang, sex, stop, mood=mood)
                        if not alive():
                            return
                        sent += 1
                        LOG.info("phrase %d (%s, %d ms%s) : %s", sent, engine, ms, f", {mood}" if mood in MOOD_TONE else "", s)
                        yield ev(t="sentence", text=strip_tags(s), engine=engine, ms=ms, wav=base64.b64encode(wav_bytes(a, sr)).decode())
            if not alive():
                return
            raw = validated_reply(raw, who, ex.say[:ex.cut] if sent else "")
            if with_voice and (groq or ex.start < 0):
                got = ex.feed(raw) + ex.sentences(final=True)
            elif with_voice:
                got = ex.sentences(final=True) if ex.done else []
            else:
                got = []
            rest = [p for i, s0 in enumerate(got) for p in (first_pieces(s0) if sent == 0 and i == 0 else [s0])]
            out_tok = usage.get("candidatesTokenCount", 0) + usage.get("thoughtsTokenCount", 0)
            LOG.info("IA %s : %d ms depuis la transcription", who, int((time.monotonic() - deadline + 10) * 1000))
            if k:
                LOG.info("reponse par %s (apres : %s)", who, err)
            # la reponse est complete : le jeu lance l'action maintenant, la voix suit des que chaque phrase est prete
            yield ev(t="final", heard=heard, text=raw, model=k, provider="groq" if groq else "gemini", model_id=m["id"],
                     inTokens=usage.get("promptTokenCount", 0), outTokens=out_tok, ms=int((time.time() - t0) * 1000))
            for s in rest:
                try:
                    a, sr, engine, ms = speak(s, voice, lang, sex, stop, mood=mood)
                except Exception as e:
                    LOG.warning("voix : %s", e)
                    break
                if not alive():
                    return
                sent += 1
                LOG.info("phrase %d (%s, %d ms) : %s", sent, engine, ms, s)
                yield ev(t="sentence", text=strip_tags(s), engine=engine, ms=ms, wav=base64.b64encode(wav_bytes(a, sr)).decode())
            return
        except urllib.error.HTTPError as e:
            try:
                msg = json.loads(e.read()).get("error", {}).get("message", "")
            except Exception:
                msg = ""
            err = f"HTTP {e.code} ({who}) {msg[:160]}"
            LOG.warning("%s", err)
            if e.code in (502, 503, 504, 529):
                LIMITED[who] = time.time() + 30
            if e.code == 429:
                LIMITED[m.get("provider", "gemini") + " " + m["id"]] = time.time() + 60
            if sent:  # deja en train de parler : pas de deuxieme reponse par-dessus
                break
            # limite atteinte, serveur en panne, modele inconnu ou cle refusee : le suivant (autre modele / fournisseur)
        except Exception as e:
            if isinstance(e, (TimeoutError, urllib.error.URLError)):
                LIMITED[who] = time.time() + 30
            err = f"{type(e).__name__} ({who}): {e}"
            LOG.warning("%s", err)
            if sent:
                break
    yield ev(t="error", msg="IA : " + (err or "aucun modele"))


def new_turn():
    TURN["stop"].set()
    TURN["id"] += 1
    TURN["stop"] = threading.Event()
    return TURN["id"], TURN["stop"]


@app.post("/turn")
async def turn(request: Request):
    req = await request.json()
    tid, stop = new_turn()
    return StreamingResponse(run_turn(req, tid, stop), media_type="application/x-ndjson")


@app.post("/chat")
async def chat(request: Request):
    req = await request.json()
    tid, stop = new_turn()
    return StreamingResponse(run_turn(req, tid, stop, with_voice=False), media_type="application/x-ndjson")


@app.post("/cancel")
def cancel():
    new_turn()
    return {"ok": True}


@app.post("/transcribe")
def transcribe(req: dict):
    LAST_USE[0] = time.time()
    return {"text": STT.transcribe(decode_wav(req["wav"]), req.get("lang", "fr"))}


@app.post("/tts")
def tts(req: dict):
    LAST_USE[0] = time.time()
    a, sr, engine, ms = speak(req["text"], req.get("voice", ""), req.get("lang", "fr"), req.get("sex", "m"),
                              imitate=bool(req.get("imitate")), mood=req.get("mood", ""))
    return Response(wav_bytes(a, sr), media_type="audio/wav", headers={"X-Engine": engine, "X-Ms": str(ms)})


@app.get("/health")
def health():
    return {"stt": STT.pipe is not None, "stt_error": STT.error, "qwen": QWEN.model is not None and not QWEN.warming, "qwen_warm": QWEN.warm,
            "qwen_error": QWEN.error, "voices": ready_voices(), "preparing": PREP["running"],
            "piper_for": max(0, int(SLOW["until"] - time.time()))}


# ---------------------------------------------------------------------------------------------------------------
# Voix de reference : l'echantillon (~40 s) de chaque voix Gemini deja creee, recoupe a 5-10 s sur un silence
# et transcrit par Whisper (Qwen3-TTS a besoin du texte exact de l'extrait). Lecture gratuite (pas de tokens).
# ---------------------------------------------------------------------------------------------------------------
PREP = {"running": False, "done": 0, "failed": 0}


def cut_reference(data, sr):
    """Extrait de 5 a 10 s qui commence et finit dans un silence (le texte transcrit colle alors a l'audio)."""
    win = int(sr * 0.05)
    n = len(data) // win
    rms = np.sqrt(np.mean(data[:n * win].reshape(n, win) ** 2, axis=1))
    loud = rms > max(0.01, float(np.percentile(rms, 60)) * 0.15)
    first = int(np.argmax(loud)) if loud.any() else 0
    start = max(0, first - 2)  # 0,1 s de marge avant la premiere syllabe
    lo, hi = start + int(5 / 0.05), min(n - 1, start + int(10 / 0.05))
    if lo >= hi:
        return start * 0.05, n * 0.05
    cut = lo + int(np.argmin(rms[lo:hi]))  # le creux le plus silencieux entre 5 et 10 s
    return start * 0.05, (cut + 1) * 0.05


def prepare(key, items):
    PREP["running"] = True
    while STT.pipe is None and not STT.error:
        time.sleep(1)
    for it in items:
        name = it["name"]
        d = VOICES / name
        if (d / "ref.wav").exists() and (d / "ref.txt").exists():
            continue
        try:
            req = urllib.request.Request(f"https://generativelanguage.googleapis.com/v1beta/voices/{it['id']}",
                                         headers={"x-goog-api-key": key})
            with urllib.request.urlopen(req, timeout=60) as r:
                v = json.loads(r.read())
            data, sr = sf.read(io.BytesIO(base64.b64decode(v["sample_audio"]["data"])), dtype="float32")
            if data.ndim > 1:
                data = data.mean(axis=1)
            start, end = cut_reference(data, sr)
            clip = data[int(start * sr):int(end * sr)]
            m16 = np.interp(np.linspace(0, len(clip) - 1, int(len(clip) * 16000 / sr)), np.arange(len(clip)), clip).astype(np.float32)
            text = STT.transcribe(m16, it.get("lang", "fr"))
            if end - start < 3.0 or len(text.strip()) < 8:
                raise RuntimeError(f"extrait inutilisable ({end - start:.1f} s, \"{text.strip()}\")")
            d.mkdir(parents=True, exist_ok=True)
            sf.write(d / "ref.wav", clip, sr)
            (d / "ref.txt").write_text(text.strip(), encoding="utf-8")
            (d / "profile.json").write_text(json.dumps({"name": name, "gemini_voice": it["id"], "lang": it.get("lang", "fr"),
                                                        "seconds": round(end - start, 2), "ref_text": text.strip()},
                                                       ensure_ascii=False, indent=1), encoding="utf-8")
            PREP["done"] += 1
            LOG.info("voix de reference %s : %.1f s, \"%s\"", name, end - start, text.strip()[:70])
            QWEN.warmup()
        except Exception as e:
            PREP["failed"] += 1
            LOG.warning("voix de reference %s : %s", name, e)
    PREP["running"] = False


@app.post("/voices/prepare")
def voices_prepare(req: dict):
    if not PREP["running"]:
        threading.Thread(target=prepare, args=(req["key"], req["voices"]), daemon=True).start()
    return {"started": True}


# ---------------------------------------------------------------------------------------------------------------
def watch_parent(pid, idle_min):
    """S'arrete quand le jeu est ferme (libere la memoire de la carte graphique)."""
    k32 = ctypes.windll.kernel32
    h = k32.OpenProcess(0x00100000, False, pid) if pid else None  # SYNCHRONIZE
    while True:
        time.sleep(3)
        if h and k32.WaitForSingleObject(h, 0) == 0:
            LOG.info("jeu ferme : arret du service")
            os._exit(0)
        if not h and time.time() - LAST_USE[0] > idle_min * 60:
            LOG.info("inutilise depuis %d min : arret du service", idle_min)
            os._exit(0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--parent", type=int, default=0)
    ap.add_argument("--idle", type=int, default=30)
    a = ap.parse_args()
    ROOT.mkdir(parents=True, exist_ok=True)
    if sys.stdout is None or sys.stderr is None:  # pythonw : pas de console
        sys.stdout = sys.stderr = open(ROOT / "service-console.log", "w", encoding="utf-8", buffering=1)
    logging.basicConfig(filename=str(ROOT / "service.log"), filemode="w", level=logging.INFO,
                        format="%(asctime)s %(message)s", encoding="utf-8")
    LOG.info("demarrage (port %d, jeu %d)", a.port, a.parent)
    # Le jeu occupe deja tout le processeur : en priorite basse, Qwen (qui nourrit la carte pas a pas) etait 3 a 6 fois
    # plus lent en jeu qu'a vide. Priorite au-dessus de la normale : il ne travaille que pendant les repliques.
    ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x8000)  # ABOVE_NORMAL
    # Priorite d'ordonnancement de la carte graphique (WDDM) : sans elle, GTA prend ~95 % de la carte et un pas de Qwen
    # passe de 24 a 130 ms (phrase de 3 s : 10 s au lieu de 1,1 s). Temps reel (5), sinon haute (4).
    # Types obligatoires : sans eux, le handle du processus (-1) est tronque a 32 bits et l'appel echoue sans bruit.
    setgp = ctypes.windll.gdi32.D3DKMTSetProcessSchedulingPriorityClass
    setgp.argtypes, setgp.restype = [ctypes.c_void_p, ctypes.c_int], ctypes.c_long
    ctypes.windll.kernel32.GetCurrentProcess.restype = ctypes.c_void_p
    for cls in (5, 4):
        st = setgp(ctypes.windll.kernel32.GetCurrentProcess(), cls)
        if st == 0:
            LOG.info("priorite carte graphique : %s", "temps reel" if cls == 5 else "haute")
            break
        LOG.warning("priorite carte graphique %d refusee (0x%08X)", cls, st & 0xFFFFFFFF)
    threading.Thread(target=watch_parent, args=(a.parent, a.idle), daemon=True).start()

    def load():
        STT.load()
        QWEN.load()
    threading.Thread(target=load, daemon=True).start()
    import uvicorn
    uvicorn.run(app, host="127.0.0.1", port=a.port, log_config=None, access_log=False)


if __name__ == "__main__":
    main()
