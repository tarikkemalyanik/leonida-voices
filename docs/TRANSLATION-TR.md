# Turkish translation notes

Every in-game string that has a French version also has a Turkish one. English and French texts are unchanged.
Turkish is casual ("sen"), like the French ("tu"). Strings are UTF-8 and written as `\x` escapes in the source, like the French ones.

- The overlay (ViceHook) draws text with DirectWrite / GDI and Windows fonts (Segoe UI, Bahnschrift, Impact), which have the
  Turkish letters ç ğ ı İ ö ş ü. Menu, notifications and the mod's own subtitles use full Turkish.
- The game's own subtitle renderer (`subtitles_style=game`) is not known to have ğ ı İ ş, so in Turkish those four
  letters (and capitals) are sent to it as g i I s. ç ö ü are kept.
- Turkish word order differs from English, so a few messages put the name first or in brackets
  ("%s veriyor: %s (alan: %s)") rather than adding case endings to a name.

| English | Turkish | File |
|---|---|---|
| %s arrested the suspect | %s şüpheliyi tutukladı | actions.inc |
| %s gives you $%d (wallet: $%lld) | %s sana %d $ veriyor (cüzdan: %lld $) | actions.inc |
| %s wants to give you $%d: %s | %s sana %d $ vermek istiyor: %s | actions.inc |
| You give $%d to %s | %d $ veriyorsun (%s) | actions.inc |
| Couldn't pay $%d: %s | %d $ ödeyemedin: %s | actions.inc |
| not enough cash | yeterli paran yok | actions.inc |
| %s robbed you: -$%lld | %s seni soydu: -%lld $ | actions.inc |
| %s couldn't take anything | %s hiçbir şey alamadı | actions.inc |
| %s gives you: %s | %s sana veriyor: %s | actions.inc |
| %s couldn't hand you the weapon | %s silahını sana veremedi | actions.inc |
| You're not holding a weapon | Elinde silah yok | actions.inc |
| You give %s: %s | %s alıyor: %s | actions.inc |
| %s couldn't take the weapon | %s silahı alamadı | actions.inc |
| Hold your weapon to get ammo | Mermi almak için silahını eline al | actions.inc |
| %s gives you ammo | %s sana mermi veriyor | actions.inc |
| %s won the fight | %s kavgayı kazandı | actions.inc |
| %s lost the fight | %s kavgayı kaybetti | actions.inc |
| %s called %d friends | %s yardıma %d kankasını çağırdı | actions.inc |
| Their friends didn't show up | Kankaları gelmedi | actions.inc |
| Set a waypoint or name a district | GPS noktası koy ya da bir semt söyle | actions.inc |
| No car of yours around | Yakında senin araban yok | actions.inc |
| No free seat in your car | Arabanda boş yer yok | actions.inc |
| No car around | Etrafta araba yok | actions.inc |
| No car to steal around | Etrafta çalınacak araba yok | actions.inc |
| No car to come and get you | Seni almaya gelecek araba yok | actions.inc |
| They need a car: yours or theirs | Araba lazım: ya seninki ya onunki | actions.inc |
| They aren't driving | Arabayı o sürmüyor | actions.inc |
| No car | Araba yok | actions.inc |
| Car locked | Araba kilitlendi | actions.inc |
| Car unlocked | Arabanın kilidi açıldı | actions.inc |
| Wanted level cleared | Aranma seviyesi silindi | actions.inc |
| %s is here with a car | %s arabayla geldi | actions.inc |
| %s brought you a car | %s sana bir araba getirdi | actions.inc |
| %s is here, get in | %s geldi, bin | actions.inc |
| Let them drive: get out or move over | Direksiyonu ona bırak: in ya da yan koltuğa geç | actions.inc |
| Get in as a passenger | Yolcu koltuğuna bin | actions.inc |
| Set a waypoint (or name a district) | GPS noktası koy (ya da ona bir semt söyle) | actions.inc |
| We're here | Geldik | actions.inc |
| %s: this is it | %s: işte burası | actions.inc |
| %s is waiting for you | %s seni bekliyor | actions.inc |
| %s patched you up | %s yaralarını sardı | actions.inc |
| Get out of that car first | Önce o arabadan in | actions.inc |
| %s fixed the car | %s arabayı tamir etti | actions.inc |
| %s washed the car | %s arabayı yıkadı | actions.inc |
| %s opened the trunk | %s bagajı açtı | actions.inc |
| %s sabotaged the engine | %s motoru sabote etti | actions.inc |
| %s slashed the tires | %s lastikleri patlattı | actions.inc |
| Bomb planted: get away! | Bomba kuruldu: uzaklaş! | actions.inc |
| Bomb defused: you're in the car | Bomba devre dışı: sen arabadasın | actions.inc |
| Get away from the car! | Arabadan uzaklaş! | actions.inc |
| %s lost the target | %s hedefi kaybetti | actions.inc |
| Heads up, cops! Move! | Dikkat, polis! Kaç oradan! | actions.inc |
| Not in a car | Arabadayken olmaz | living.inc |
| %s gave you their number (F3 menu > Contacts) | %s sana numarasını verdi (F3 menüsü > Rehber) | living.inc |
| %s is coming | %s geliyor | living.inc |
| Calling %s... | %s aranıyor... | living.inc |
| %s doesn't pick up | %s açmıyor | living.inc |
| %s is on the way | %s yolda | living.inc |
| You're dating %s | %s ile çıkıyorsun | living.inc |
| You married %s | %s ile evlendin | living.inc |
| You and %s broke up | %s ile ayrıldınız | living.inc |
| Local service down: Groq can't hear you without it | Yerel servis çöktü: o olmadan Groq seni duyamaz | local.inc |
| not installed (service\install.ps1) | kurulu değil (service\install.ps1) | local_service.inc |
| error (see service.log) | hata (service.log dosyasına bak) | local_service.inc |
| ready, %d voices%s | hazır, %d ses%s | local_service.inc |
|  (+ preparing) |  (+ hazırlanıyor) | local_service.inc |
| loading models... | modeller yükleniyor... | local_service.inc |
| starting... | başlatılıyor... | local_service.inc |
| The police are already on their way | Polis zaten yolda | more.inc |
| Calling the police... | Polis aranıyor... | more.inc |
| The police aren't coming | Polis gelmiyor | more.inc |
| The police are on their way | Polis geliyor | more.inc |
| The police | Polis | more.inc |
| The police have arrived | Polis geldi | more.inc |
| %s has no car around here | %s: buralarda arabası yok | more.inc |
| %s's car isn't around | %s: arabası burada değil | more.inc |
| %s passed your message to %s | %s mesajını iletti (alan: %s) | more.inc |
| Couldn't change outfit | Kıyafet değiştirilemedi | more.inc |
| %s changed outfit | %s kıyafetini değiştirdi | more.inc |
| %s gives %s to %s | %s veriyor: %s (alan: %s) | more.inc |
| %s is shaking you down: $%d within 3 min, or else | %s sana haraç kesiyor: 3 dakikada %d $, yoksa... | more.inc |
| %s puts $%d on your tab (you owe $%d) | %s hesabına %d $ yazdı (ona %d $ borçlusun) | more.inc |
| %s wants their $%d within %d min | %s %d $ istiyor, %d dakika içinde | more.inc |
| %s lets your debt go%s | %s borcunu sildi%s | more.inc |
|  in part |  (bir kısmını) | more.inc |
| %s now calls you "%s" | %s artık sana "%s" diyor | more.inc |
| %s gave you %s's number (F3 > Contacts) | %s sana bir numara verdi: %s (F3 > Rehber) | more.inc |
| Group formation: %s | Grup dizilişi: %s | more.inc |
| %s's backup heads home | %s: destek ekibi evine dönüyor | more.inc |
| You didn't pay %s in time | %s: zamanında ödemedin | more.inc |
| %s doesn't have the money | %s: parası yok | more.inc |
| %s proposed to you | %s sana evlenme teklif etti | more.inc |
| %s confessed to cheating | %s seni aldattığını itiraf etti | more.inc |
| %s forgives you | %s seni affetti | more.inc |
| %s has no car at hand | %s: elinin altında araba yok | more.inc |
| %s isn't in a gang | %s bir çeteye üye değil | more.inc |
| You're in %s's crew: their people leave you alone | Artık %s çetesindesin: adamları sana dokunmaz | more.inc |
| You and %s: no strings attached | %s ile takılıyorsunuz, ciddi bir şey yok | more.inc |
| You're engaged to %s | %s ile nişanlandın | more.inc |
| %s called off the engagement | %s nişanı attı | more.inc |
| You and %s are divorced | %s ile boşandınız | more.inc |
| Wait for the answer... | Cevabını bekle... | voices.cpp |
| Add your API key in the menu (%s) | Menüden API anahtarını ekle (%s) | voices.cpp |
| Groq needs the Local (PC) voices: pick them in the menu (%s) | Türkçede Groq çalışmıyor: menüden Gemini anahtarı ekle (%s) | voices.cpp |
| Nobody in front of you to talk to | Önünde konuşacak kimse yok | voices.cpp |
| Groq needs the local service. Using Gemini for this turn. | Türkçede Groq kullanılamıyor, bu turu Gemini cevaplıyor | voices.cpp |
| The local service isn't ready: Groq can't hear you without it | Yerel servis hazır değil: o olmadan Groq seni duyamaz | voices.cpp |
| They are gone | Gitti bile | voices.cpp |
| No button pressed: cancelled | Tuşa basılmadı: ayar iptal | voices.cpp |
| Three buttons at most | En fazla üç tuş | voices.cpp |
| Already used for something else | Bu zaten başka bir şeye atanmış | voices.cpp |
| Windows default | Windows varsayılanı | voices.cpp |
| (unplugged) | (takılı değil) | voices.cpp |
| none | yok | voices.cpp |
| Yes | Evet | voices.cpp |
| No | Hayır | voices.cpp |
| Test the mic (3 s then playback) | Mikrofonu dene (3 sn, sonra dinlet) | voices.cpp |
| Mod enabled | Mod açık | voices.cpp |
| AI priority | Yapay zeka önceliği | voices.cpp |
| Groq first, Gemini when Groq hits its limit (Local voices) | Önce Groq, sınırına gelince Gemini (Yerel sesler) | voices.cpp |
| Gemini first, Groq when Gemini hits its limit (Local voices) | Önce Gemini, sınırına gelince Groq (Yerel sesler) | voices.cpp |
| Who answers first; the other takes over when its limit is hit | İlk kim cevap verir; sınırına gelince diğeri devralır | voices.cpp |
| Model | Model | voices.cpp |
| Gemini key | Gemini anahtarı | voices.cpp |
| Gemini key cleared | Gemini anahtarı silindi | voices.cpp |
| Copy your Gemini key first (aistudio.google.com/apikey) | Önce Gemini anahtarını kopyala (aistudio.google.com/apikey) | voices.cpp |
| Key saved (encrypted with your Windows account) | Anahtar kaydedildi (Windows hesabınla şifreli) | voices.cpp |
| Copy your key (aistudio.google.com/apikey), then Enter to paste | Anahtarını kopyala (aistudio.google.com/apikey), yapıştırmak için Enter'a bas | voices.cpp |
| Groq key | Groq anahtarı | voices.cpp |
| Groq key cleared | Groq anahtarı silindi | voices.cpp |
| Copy your Groq key first (console.groq.com/keys) | Önce Groq anahtarını kopyala (console.groq.com/keys) | voices.cpp |
| Groq key saved (encrypted with your Windows account) | Groq anahtarı kaydedildi (Windows hesabınla şifreli) | voices.cpp |
| Copy your key (console.groq.com/keys), then Enter to paste | Anahtarını kopyala (console.groq.com/keys), yapıştırmak için Enter'a bas | voices.cpp |
| Microphone | Mikrofon | voices.cpp |
| Voice output | Ses çıkışı | voices.cpp |
| speak... | konuş... | voices.cpp |
| playing | çalıyor | voices.cpp |
| Voice engine | Ses motoru | voices.cpp |
| Local (PC): Whisper + Qwen on your GPU, needed for Groq | Yerel (PC): ekran kartında Whisper + Qwen, Groq için gerekli. Türkçede Gemini sesleri kullanılır | voices.cpp |
| checking... | kontrol ediliyor... | voices.cpp |
|    Local service |    Yerel servis | voices.cpp |
| Accent voices ready | Hazır aksan sesleri | voices.cpp |
| %zu (+%d being made) | %zu (+%d hazırlanıyor) | voices.cpp |
| Making the common voices in the background | Sık kullanılan sesler arka planda hazırlanıyor | voices.cpp |
| Listen to an accent | Bir aksan dinle | voices.cpp |
| Voice being made (once), try again in 20 s | Ses hazırlanıyor (bir kerelik), 20 sn sonra tekrar dene | voices.cpp |
| Hey, you! What do you want? I don't have all day. <sigh> | Hey, sen! Ne istiyorsun? Bütün günüm sana mı kaldı? <sigh> | voices.cpp |
| NPC language | NPC dili | voices.cpp |
| NPC compliance | NPC'lerin uysallığı | voices.cpp |
| Easy: they accept everything. Normal: convince them. Hard: almost never | Kolay: her şeyi kabul ederler. Normal: ikna etmen lazım. Zor: neredeyse hiç | voices.cpp |
| Subtitles | Altyazı | voices.cpp |
| Subtitle style | Altyazı stili | voices.cpp |
| Game | Oyun | voices.cpp |
| Game subtitles not found in this version: the mod's stay | Bu sürümde oyunun altyazıları yok: modunkiler kalıyor | voices.cpp |
| Game: the game's own subtitles, bottom centre (follows the game's settings) | Oyun: oyunun kendi altyazıları, altta ortada (oyunun ayarlarına göre) | voices.cpp |
| Lip sync (game engine) | Dudak senkronu (oyun motoru) | voices.cpp |
| Animate the mouth without starting game dialogue | Oyunun diyaloğunu başlatmadan ağzı oynatır | voices.cpp |
| Running | Çalışıyor | voices.cpp |
| Start | Başlat | voices.cpp |
| Voices in 3D space | Sesler 3B ortamda | voices.cpp |
| Voice volume | Ses seviyesi | voices.cpp |
| Mute game voices around | Etraftaki oyun seslerini sustur | voices.cpp |
| While you talk, passers-by go quiet (never story characters) | Sen konuşurken etraftakiler susar (hikâye karakterleri hariç) | voices.cpp |
| Spontaneous reactions | Kendiliğinden tepkiler | voices.cpp |
| They react to gunfire, deaths, crashes, cops; companions bring things up | Silah sesine, ölümlere, kazalara, polise tepki verirler; arkadaşların laf açar | voices.cpp |
| No contacts yet | Rehberde henüz kimse yok | voices.cpp |
| Ask an NPC who likes you for their number | Seni seven bir NPC'den numarasını iste | voices.cpp |
| Call | Ara | voices.cpp |
| %s removed from contacts | %s rehberden silindi | voices.cpp |
| Enter: they come to you. Delete: forget this contact | Enter: yanına gelir. Delete: bu kişiyi unut | voices.cpp |
| Forget conversations | Konuşmaları unut | voices.cpp |
| Usage (AI + voice) | Kullanım (yapay zeka + ses) | voices.cpp |
| press... | bas... | voices.cpp |
| Enter, then press the new key (Esc cancels) | Enter'a bas, sonra yeni tuşa bas (Esc iptal eder) | voices.cpp |
| A / Cross, then the button or combination (3 at most). X / Square: none | A / Çarpı, sonra tuş ya da kombinasyon (en fazla 3). X / Kare: yok | voices.cpp |
| Opens a box to type to the NPC: Enter sends, ←/→ picks someone else | NPC'ye yazman için bir kutu açar: Enter gönderir, ←/→ başka birini seçer | voices.cpp |
| DISABLED | KAPALI | voices.cpp |
| LOCAL READY | YEREL HAZIR | voices.cpp |
| Nobody around to type to | Etrafta yazacak kimse yok | voices.cpp |
| this man | bu adam | voices.cpp |
| this woman | bu kadın | voices.cpp |
| Type to  | Yaz:  | voices.cpp |
| Enter send   ·   Esc cancel   ·   ←/→ someone else | Enter gönder   ·   Esc iptal   ·   ←/→ başka biri | voices.cpp |
| No sound: check the chosen mic | Ses gelmiyor: seçili mikrofonu kontrol et | voices.cpp |
| Mic OK (level %d%%), playing back... | Mikrofon tamam (seviye %%%d), dinletiyorum... | voices.cpp |
| Talking to %s | %s ile konuşuyorsun | voices.cpp |
| %s is thinking | %s düşünüyor | voices.cpp |
| Thinking | Düşünüyor | voices.cpp |
| ARTIFICIAL INTELLIGENCE | YAPAY ZEKA | voices.cpp |
| AUDIO | SES | voices.cpp |
| NPC VOICES | NPC SESLERİ | voices.cpp |
| NPCS | NPC'LER | voices.cpp |
| DISPLAY & SOUND | GÖRÜNTÜ VE SES | voices.cpp |
| CONTACTS | REHBER | voices.cpp |
| DATA | VERİLER | voices.cpp |
| CONTROLS | TUŞLAR | voices.cpp |
| Menu (keyboard) | Menü (klavye) | voices.cpp |
| Push-to-talk, hold (keyboard) | Konuş, basılı tut (klavye) | voices.cpp |
| Type to the NPC (keyboard) | NPC'ye yaz (klavye) | voices.cpp |
| Menu (gamepad) | Menü (oyun kolu) | voices.cpp |
| Push-to-talk, hold (gamepad) | Konuş, basılı tut (oyun kolu) | voices.cpp |
| English / Français | Türkçe | voices.cpp (NPC language value) |
| Gemini (accents) | Gemini (aksanlı) | voices.cpp |
| Local (PC) | Yerel (PC) | voices.cpp |
| (Turkish + Local engine) | Yerel (PC) → Gemini | voices.cpp (voice engine value) |
| (new notice) | Yerel ses motoru Türkçe bilmiyor: Gemini sesleri kullanılıyor | voices.cpp |
| Easy / Normal / Hard | Kolay / Normal / Zor | voices.cpp |
| Open relationship with %s | %s ile artık açık ilişki | more.inc |
| Exclusive again with %s | %s ile yine sadece ikiniz | more.inc |
| loose / line / column / wedge / circle | dağınık / yan yana / arka arkaya / V düzeni / çember | more.inc |
| (dating) (married) (ex) (lover) (engaged) | (sevgili) (evli) (eski) (kaçamak) (nişanlı) | voices.cpp |
| move / change / select / clear / close | gez / değiştir / seç / sil / kapat | voices.cpp (key bar) |
| Cross / Circle / Square / Triangle | Çarpı / Daire / Kare / Üçgen | pad_names.h |
| none (no button) | yok | pad_names.h |
