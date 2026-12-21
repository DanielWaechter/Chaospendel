#include <Arduino.h>
#include <bluefruit.h>
#include <Adafruit_NeoPixel.h>
#include <LSM6DS3.h>
#include <math.h>
#include "Akkuschutz.h"
#include <semphr.h>
#include <PDM.h>

// FIT0471 versorgt den Ring dauerhaft. D1 bleibt frei.
// Die Messung erfasst nur einen an BAT+ und BAT- angeschlossenen Akku.
Akkuschutz schutz;
unsigned long letzteAkkuMessung = 0;

constexpr int RING_PIN = D2;
constexpr int TASTER_PIN = D3;
constexpr int LED_ANZAHL = 7;
constexpr uint8_t MAX_HELLIGKEIT = 64;
unsigned long nachlaufMs = 10000;
uint8_t schlafMinuten = 5;
unsigned long letzteSensorbewegung = 0;
bool schlaeft = true;
SemaphoreHandle_t wecker = nullptr;
uint8_t imuTyp = 0;
unsigned long schlafAnzahl = 0;
const char* weckgrund = "Start";
uint8_t tempoStufe = 4; // 1..12, je 25 %. Wie der Nachlauf nur im RAM.
constexpr unsigned long AUSBLENDEN_MS = 800;
constexpr unsigned long MESSINTERVALL_MS = 20;
constexpr unsigned long ENTPRELLZEIT_MS = 30;
constexpr unsigned long NEUSTART_MS = 5000;
constexpr unsigned long AKKU_ANZEIGE_MS = 10000;
float bewegungsschwelle = 5.0f; // Grad/s

constexpr float ZWEI_PI = 6.2831853f;

enum Lichtmodus { TempoWeiss, TempoFarbe, Lichtpendel, PulsWeiss, PulsFarbe,
                  Komet, Polarlicht, LiquidLight, SchallWeiss, SchallRegenbogen, RegenbogenKreis, AnzahlModi };
Lichtmodus modus = TempoWeiss;
Adafruit_NeoPixel ring(LED_ANZAHL, RING_PIN, NEO_GRB + NEO_KHZ800);
LSM6DS3 imu(I2C_MODE, 0x6A);

bool sensorBereit = false;
bool lichtAktiv = false;
bool tasterRoh = HIGH;
bool tasterStabil = HIGH;
unsigned long tasterGeaendert = 0;
unsigned long druckBeginn = 0;
bool druckAktiv = false;
unsigned long letzteBewegung = 0;
unsigned long letzteMessung = 0;
float ruheX = 0.0f;
float ruheY = 0.0f;
float ruheZ = 0.0f;
float tempo = 0.0f;
float tempospitze = (bewegungsschwelle + 0.01f);
// Ring7 V1.3: LED 1 in der Mitte, LED 2 rechts, dann im Uhrzeigersinn.
// Bei gedrehtem Einbau den Versatz in Schritten von 60 Grad einstellen.
constexpr float RING_VERSATZ_GRAD = 0.0f;
constexpr float DREHSINN = 1.0f;  // -1 bei spiegelverkehrter Montage
constexpr float PULS_DAUER = 5.0f;
float phase = 0.0f;
float nullwinkel = 0.0f, unten = 0.0f;
bool referenzGesetzt = false;
float lichtwinkel = 0.0f, schwung = 0.0f;
float drehrichtung = 1.0f;
float lokaleSpitze = 0, sperre = 0;
float richtungSpitze = 1;
bool diagnose = false;
int sektor = 0;
float kometTempo = 0, kometPos = 0, schweif[6] = {};
float wasserwinkel = 0, welle = 0;

void effektStart() {
  kometTempo = 0;
  kometPos = 0;
  for (float &spur : schweif) spur = 0;
  wasserwinkel = unten;
  welle = 0;
}

float normwinkel(float w) {
  return atan2f(sinf(w), cosf(w));
}

// XIAO nRF52840 Sense, Seeed nRF52 Boards 1.1.13: D23 = P0.17 (~CHG).
constexpr int LADESTATUS_PIN = 23;
bool akkuAnzeige = false;
unsigned long akkuStart = 0, akkuDauer = 0;
uint8_t akkuLeds = 0;

float akkuSpannung(float roh) {
  // Spannungsteiler 1 MOhm / 510 kOhm, 12 Bit, Messbereich 3.6 V.
  return roh * (3.6f / 4096) * (1510.0f / 510);
}

int akkuMillivolt() {
  analogRead(PIN_VBAT);
  unsigned long summe = 0;
  for (int i = 0; i < 16; ++i) {
    summe += analogRead(PIN_VBAT);
  }
  return roundf(akkuSpannung(summe / 16.0f) * 1000);
}

void akkuAnzeigen(float volt) {
  // Grobe Spannungsstufen fuer einen 1S-LiPo, keine Kapazitaetsmessung.
  constexpr float stufen[LED_ANZAHL - 1] = {3.60f, 3.70f, 3.77f, 3.85f, 3.95f, 4.10f};
  akkuLeds = 1;
  for (float grenze : stufen) {
    if (volt >= grenze) ++akkuLeds;
  }
  ring.clear();
  ring.fill(ring.Color(180, 180, 180), 0, akkuLeds);
  ring.show();
  akkuStart = millis();
  akkuAnzeige = true;
}

// 1 = VBUS liegt an, 0 = Akkubetrieb, -1 = Messung nicht verfuegbar.
int vbusStatus() {
  uint8_t aktiv = 0;
  if (sd_softdevice_is_enabled(&aktiv) != NRF_SUCCESS) return -1;
  uint32_t status = 0;
  if (aktiv) {
    if (sd_power_usbregstatus_get(&status) != NRF_SUCCESS) return -1;
  } else {
    status = NRF_POWER->USBREGSTATUS;
  }
  return (status & POWER_USBREGSTATUS_VBUSDETECT_Msk) != 0;
}

const char* ladeMeldung() {
  const int vbus = vbusStatus();
  if (vbus < 0) return "unbekannt";
  return vbus && digitalRead(LADESTATUS_PIN) == LOW ? "laedt" : "inaktiv";
}

// Seeed nRF52 1.1.13: D22 = P0.13. Ausgang LOW waehlt ca. 100 mA.
// Ruecklesen der GPIO-Konfiguration ist keine Strommessung.
int ladeSollMa() {
  const uint32_t maske = 1UL << 13;
  return (NRF_P0->DIR & maske) && !(NRF_P0->OUT & maske) ? 100 : 0;
}

// Geglaettete LED-Last auf der 5-V-Seite. Gesendete Pixel sind bereits
// helligkeitsskaliert. Modellwert 15 mA je Farbkanal bei 255.
float ledMittelMa = 0;
void ledLastErfassen() {
  static uint32_t letzter = 0, dauer = 0;
  const uint32_t jetzt = millis();
  const uint32_t dt = jetzt - letzter;
  if (dt < 40) return;
  letzter = jetzt;
  unsigned summe = 0;
  const uint8_t* farben = ring.getPixels();
  if (!schutz.gesperrt && farben) {
    for (int i = 0; i < LED_ANZAHL*3; ++i) summe += farben[i];
  }
  dauer = min(180000UL, dauer + (unsigned long)dt);
  const float gewicht = fminf(1.0f, float(dt)/dauer);
  ledMittelMa += gewicht * (summe * (15.0f/255) - ledMittelMa);
}

void akkuAbfragen() {
  const bool aktiv = digitalRead(LADESTATUS_PIN) == LOW;
  const int roh = analogRead(PIN_VBAT);
  const float volt = akkuSpannung(roh);
  Serial.print("CHG=");
  Serial.print(aktiv ? "LOW" : "HIGH");
  Serial.print(" VBUS=");
  Serial.print(vbusStatus());
  Serial.print(" Status=");
  Serial.print(ladeMeldung());
  Serial.print(" ISET_mA=");
  Serial.print(ladeSollMa());
  Serial.print(" LED5V_est_mA=");
  Serial.print(ledMittelMa, 1);
  Serial.print(" ADC=");
  Serial.print(roh);
  Serial.print(" BAT_V=");
  Serial.print(volt, 3);
  Serial.print(" Ring=");
  Serial.print(schlaeft || schutz.gesperrt ? "AUS" : schutz.gedimmt ? "HALB" : "NORMAL");
  Serial.print(" StartLED=");
  Serial.print(akkuLeds);
  Serial.print(" Anzeige_ms=");
  Serial.println(akkuAnzeige ? millis() - akkuStart : akkuDauer);
}

BLEUart funk;
bool funkBereit = false;
unsigned long sichtbarSeit = 0;
uint8_t helligkeit = MAX_HELLIGKEIT * 3 / 4; // 6 von 8 Stufen

// Nur lokale Pegelauswertung. Das Mikrofon liefert 16-ms-Bloecke.
bool mikroAn=false;
bool mikroTakt=false;
unsigned long mikroStart=0;
volatile uint32_t mikroBloecke=0, mikroLeistung=0;
float schall=0, hintergrundDb=0;
bool pegelBereit=false;

bool schallModus() {
  return modus==SchallWeiss || modus==SchallRegenbogen;
}

void mikroBlock() {
  static int16_t daten[256];
  int32_t summe=0;
  uint64_t quadrate=0;
  int n=0;
  while(PDM.available()>0) {
    const int anzahl=PDM.read(daten,sizeof daten)/2;
    if(anzahl<=0)break;
    for(int i=0;i<anzahl;i++){
      const int32_t v=daten[i];
      summe+=v;
      quadrate+=uint32_t(v*v);
    }
    n+=anzahl;
  }
  if(n){
    const int64_t s=summe;
    const uint32_t leistung=(quadrate-uint64_t(s*s)/n)/n;
    // Kurze Impulse auch zwischen zwei 20-ms-Bildern erfassen.
    const uint32_t rest=mikroLeistung/2;
    mikroLeistung=leistung>rest?leistung:rest;
    ++mikroBloecke;
  }
}

void mikroSchalten(bool an){
  if(an==mikroAn)return;
  schall=0;
  pegelBereit=false;
  mikroLeistung=0;
  if(an){
    mikroStart=millis();
    mikroBloecke=0;
    PDM.onReceive(mikroBlock);
    // Die lokale PDM-Bibliothek fordert bei Bedarf HFCLK an, gibt ihn
    // in end() aber nicht frei. Nur die eigene Anforderung zuruecknehmen.
    uint32_t lief=1;
    uint8_t sd=0;
    mikroTakt=sd_softdevice_is_enabled(&sd)==NRF_SUCCESS && sd &&
      sd_clock_hfclk_is_running(&lief)==NRF_SUCCESS && !lief;
    mikroAn=PDM.begin(1,16000)==1;
    if(mikroAn)PDM.setGain(30);
  }else{
    PDM.end();
    if(mikroTakt)sd_clock_hfclk_release();
    mikroTakt=false;
    pinMode(PIN_PDM_PWR,OUTPUT);
    digitalWrite(PIN_PDM_PWR,LOW);
    mikroAn=false;
  }
}

// Ring7: Index 0 ist die Mitte. Auch alte Farben der Aussen-LEDs loeschen.
void nurMitte(uint32_t farbe) {
  ring.clear();
  ring.setPixelColor(0, farbe);
}

void schallBild(unsigned long jetzt,float dt){
  if(!mikroAn || jetzt-mikroStart<200)return;
  const float rms=sqrtf(float(mikroLeistung));
  // Relativer RMS-Pegel. Kurze Spitzen heben den Hintergrund kaum an.
  const float db=20*log10f(fmaxf(1,rms));
  if(!pegelBereit){hintergrundDb=db;pegelBereit=true;}
  const float diff=db-hintergrundDb;
  hintergrundDb+=diff*(1-expf(-dt/(diff>0?2.0f:0.65f)));
  const float laut=constrain((hintergrundDb-24)/24,0.0f,1.0f);
  const float ziel=constrain((db-hintergrundDb-2-3*laut)/(16+12*laut),0.0f,1.0f);
  const float tau=ziel>schall?0.035f+laut*0.13f:0.21f+laut*0.24f;
  schall+=(ziel-schall)*(1-expf(-dt/tau));
  if(schall<0.012f)schall=0;
  const uint8_t wert=roundf(255*schall);
  if(modus==SchallWeiss)nurMitte(ring.Color(wert,wert,wert));
  else nurMitte(ring.ColorHSV(uint16_t(50000*(1-schall)),255,wert));
  ring.show();
}

void ringSperren() {
  mikroSchalten(false);
  ring.clear();
  // Die WS2812 behalten sonst den letzten Farbwert auch bei DIN LOW.
  ring.show();
  delay(1);
  ring.show();
  delay(1);
  digitalWrite(RING_PIN, LOW);
  lichtAktiv = akkuAnzeige = false;
}

void ringFreigeben() {
  ring.clear();
  ring.setBrightness(schutz.helligkeit(helligkeit));
  ring.show();
}

// 24 Stunden im RAM. Minutentakt ohne aufsummierte Schleifenverzoegerung.
struct Akkupunkt {
  uint32_t zeit;
  uint16_t mv;
  uint8_t zustand; // 0 Akku, 1 Ladesignal, 2 extern inaktiv, 3 unbekannt
};
constexpr int PLAETZE = 1441;
constexpr uint32_t FENSTER_MS = 86400000UL;
uint32_t raster = 0, summeMv = 0, anzahlMv = 0;
bool kompakt = false;
Akkupunkt protokoll[PLAETZE], kopie[PLAETZE+1], aktuell;
int naechster = 0, belegt = 0, menge = 0, paketNr = -1;
uint32_t letzteSendung = 0, stand = 0;

void akkuMerken(uint32_t jetzt, int mv) {
  const int v = vbusStatus();
  aktuell = {jetzt, uint16_t(mv), uint8_t(v<0 ? 3 : !v ? 0 : digitalRead(LADESTATUS_PIN)==LOW ? 1 : 2)};
  if (!belegt) raster=jetzt;
  else {
    static uint8_t letzterZustand=255;
    if (aktuell.zustand!=letzterZustand) summeMv=anzahlMv=0;
    letzterZustand=aktuell.zustand;
    summeMv+=mv;
    ++anzahlMv;
    if (jetzt-raster<60000UL) return;
    raster+=((jetzt-raster)/60000UL)*60000UL;
  }
  protokoll[naechster]=aktuell;
  if (anzahlMv) protokoll[naechster].mv=(summeMv+anzahlMv/2)/anzahlMv;
  summeMv=anzahlMv=0;
  naechster = (naechster+1)%PLAETZE;
  if (belegt<PLAETZE) ++belegt;
}

void verlaufStart(bool lang) {
  kompakt=lang;
  stand = aktuell.zeit;
  menge = 0;
  for (int i=0; i<belegt; ++i) {
    const Akkupunkt &p = protokoll[(naechster+PLAETZE-belegt+i)%PLAETZE];
    if (stand-p.zeit <= (lang?FENSTER_MS:3600000UL) && stand-p.zeit>=1000) kopie[menge++] = p;
  }
  kopie[menge++] = aktuell;
  paketNr = 0;
}

// Eine vollstaendige Zeile je BLE-Paket. Zeit relativ zur letzten Messung.
void verlaufZeile(char *s, int i) {
  if (i==0) snprintf(s,21,"H:%d\n",menge);
  else if (i>menge) snprintf(s,21,"H.\n");
  else {
    const Akkupunkt &p=kopie[i-1];
    snprintf(s,21,"H%d,%lu,%u,%u\n",i,(unsigned long)((stand-p.zeit)/1000),unsigned(p.mv),unsigned(p.zustand));
  }
}

// Drei 30-Bit-Werte je Paket: Alter in Sekunden (17), Zustand (2), mV ab 3000 (11).
// 4 Zeichen Index + 15 Datenzeichen + LF passen in 20 Byte.
void tagesZeile(char *s,int i) {
  static const char abc[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  if(i==0){snprintf(s,21,"H:%d\n",menge);return;}
  const int start=(i-1)*3;
  if(start>=menge){strcpy(s,"H.\n");return;}
  int pos=snprintf(s,21,"@%03X",unsigned(start));
  for(int k=start;k<menge&&k<start+3;++k){
    const Akkupunkt &p=kopie[k];
    const uint32_t code=p.mv>=3000&&p.mv<=4250?p.mv-3000:2047;
    const uint32_t bits=(((stand-p.zeit)/1000)<<13)|(uint32_t(p.zustand)<<11)|code;
    for(int shift=24;shift>=0;shift-=6)s[pos++]=abc[(bits>>shift)&63];
  }
  s[pos++]='\n';
  s[pos]=0;
}

void verlaufSenden(uint32_t jetzt) {
  if (paketNr<0 || jetzt-letzteSendung<15) return;
  if (!funk.notifyEnabled()) { paketNr=-1; return; }
  char s[21];
  if(kompakt)tagesZeile(s,paketNr);
  else verlaufZeile(s,paketNr);
  letzteSendung=jetzt;
  if (funk.write((const uint8_t*)s,strlen(s))==strlen(s)) {
    if(s[0]=='H'&&s[1]=='.') paketNr=-1;
    else ++paketNr;
  } else if(jetzt-stand>30000UL) paketNr=-1;
}

void akkuPruefen(bool start) {
  letzteAkkuMessung = millis();
  const int mv = akkuMillivolt();
  akkuMerken(letzteAkkuMessung,mv);
  const bool warAus = schutz.gesperrt;
  const bool warGedimmt = schutz.gedimmt;
  // System OFF startet den Sketch neu. Beim Ladestart erst die Freigabe abwarten.
  if (start && vbusStatus() == 1 && digitalRead(LADESTATUS_PIN) == LOW) schutz.gesperrt = true;
  schutz.pruefen(mv);
  if (schutz.gesperrt) {
    if (start || !warAus) ringSperren();
    // ~CHG ist beim Laden LOW. Kein sofortiges Wiederaufwachen ausloesen.
    if (mv <= Akkuschutz::SCHLAF && vbusStatus() == 0) {
      pinMode(PIN_LSM6DS3TR_C_POWER, OUTPUT);
      digitalWrite(PIN_LSM6DS3TR_C_POWER, LOW);
      // Bei bereits LOW liegendem CHG weckt VBUS oder der Taster.
      if (digitalRead(LADESTATUS_PIN) == HIGH) systemOff(LADESTATUS_PIN, LOW);
      else if (digitalRead(TASTER_PIN) == HIGH) systemOff(TASTER_PIN, LOW);
      else return;
      NVIC_SystemReset();
    }
  } else if ((start || warAus) && !schlaeft) {
    ringFreigeben();
    akkuAnzeigen(mv / 1000.0f);
  } else if (!schlaeft && warGedimmt != schutz.gedimmt) {
    ring.setBrightness(schutz.helligkeit(helligkeit));
    ring.show();
  }
}

void funkFenster(unsigned long jetzt) {
  if (!funkBereit || Bluefruit.connected()) return;
  sichtbarSeit = jetzt;
  if (!Bluefruit.Advertising.isRunning()) Bluefruit.Advertising.start(0);
}

void funkStart() {
  if (!Bluefruit.begin()) return;
  Bluefruit.autoConnLed(false);
  Bluefruit.setName("Chaospendel");
  if (funk.begin() != ERROR_NONE) return;
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addService(funk);
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(false);
  Bluefruit.Advertising.setInterval(48, 244);
  Bluefruit.Advertising.setFastTimeout(20);
  funkBereit = true;
}

void modusSetzen(int nummer, unsigned long jetzt) {
  modus = static_cast<Lichtmodus>(nummer % AnzahlModi);
  // Auch waehrend des Mikrofonstarts kein altes Ringbild stehen lassen.
  if(!akkuAnzeige){ring.clear();ring.show();}
  effektStart();
  phase = 0.0f;
  lichtwinkel = unten;
  schwung = 0;
  lokaleSpitze = sperre = 0;
  if (modus == Lichtpendel) {
    // Ein sichtbarer Umlauf als Funktionstest beim Einschalten.
    lichtAktiv = true;
    letzteBewegung = jetzt;
    schwung = 11.0f;
    sperre = 1.15f;
  }
  Serial.print("Modus ");
  Serial.println(static_cast<int>(modus) + 1);
}

// Kurze Zeilen passen auch in die kleinste BLE-UART-Nutzlast.
void funkStatus() {
  if (!funk.notifyEnabled()) return;
  char zeile[21];
  int summe = 0;
  for (int i = 0; i < 8; ++i) summe += analogRead(PIN_VBAT);
  const int mv = roundf(akkuSpannung(summe / 8.0f) * 1000);
  snprintf(zeile, sizeof zeile, "%d mV %s", mv, ladeMeldung());
  funk.println(zeile);
  snprintf(zeile, sizeof zeile, "C%d L%d R%d V%d", ladeSollMa(),
           int(roundf(ledMittelMa)), int(schutz.gesperrt), vbusStatus());
  funk.println(zeile);
  // Sollwerte vor der Modus-Bestaetigung, auch bei aktiver Akkusperre.
  snprintf(zeile, sizeof zeile, "N%lu T%d H%d Z%d MRP", nachlaufMs/1000, int(tempoStufe), helligkeit/8, int(schlafMinuten));
  funk.println(zeile);
  snprintf(zeile, sizeof zeile, "Modus %d  %d%%", int(modus)+1, schutz.helligkeit(helligkeit)*100/MAX_HELLIGKEIT);
  funk.println(zeile);
  snprintf(zeile, sizeof zeile, "%lu s / %d Grad/s", nachlaufMs/1000, int(bewegungsschwelle));
  funk.println(zeile);
}

void funkBefehl(uint8_t cmd, unsigned long jetzt) {
  if (cmd=='H'||cmd=='D') { verlaufStart(cmd=='D'); return; }
  if (cmd>=0xA0 && cmd<=0xBD) {
    schlafMinuten=cmd-0xA0+1;
    funkStatus();
    return;
  }
  // Absolute Reglerwerte als einzelnes UART-Byte, unabhaengig vom letzten Stand.
  if (cmd >= 0x80 && cmd <= 0x8B) {
    nachlaufMs = (cmd - 0x80 + 1) * 5000UL;
  } else if (cmd >= 0x90 && cmd <= 0x9B) {
    tempoStufe = cmd - 0x90 + 1;
  } else if (cmd == 'R') {
    modusSetzen(RegenbogenKreis, jetzt);
  } else if (cmd >= '0' && cmd <= '9') {
    modusSetzen(cmd=='0'?9:cmd-'1', jetzt);
  } else if (cmd == '<' || cmd == '>') {
    modusSetzen(modus + (cmd == '>' ? 1 : AnzahlModi - 1), jetzt);
  } else if (cmd == '+' || cmd == '-') {
    const int neu = helligkeit + (cmd == '+' ? 8 : -8);
    helligkeit = constrain(neu, 8, MAX_HELLIGKEIT);
    ring.setBrightness(schutz.helligkeit(helligkeit));
  } else if (cmd == 'N' || cmd == 'n') {
    const long neu = long(nachlaufMs) + (cmd == 'N' ? 5000 : -5000);
    nachlaufMs = constrain(neu, 5000L, 60000L);
  } else if (cmd == 'S' || cmd == 's') {
    const int neu = int(bewegungsschwelle) + (cmd == 'S' ? 1 : -1);
    bewegungsschwelle = constrain(neu, 2, 30);
    tempospitze = fmaxf(tempospitze, bewegungsschwelle + 0.01f);
  } else {
    if (cmd == 'B' || cmd == 'b' || cmd == '?') funkStatus();
    return;
  }
  lichtAktiv = true;
  letzteBewegung = jetzt;
  funkStatus();
}

// Bluefruit Connect Controller: !B, Taste, Zustand, Pruefsumme.
// Auch unbenutzte Sensorpakete ganz lesen, damit ihre Nutzdaten
// keine UART-Befehle ausloesen.
void funkLesen(unsigned long jetzt) {
  static uint8_t paket[19], anzahl = 0, laenge = 0;
  static unsigned long zuletzt = 0;
  static bool verbunden = false;
  if (!funkBereit) return;
  if (!Bluefruit.connected()) {
    paketNr=-1;
    anzahl = 0;
    if (verbunden) {
      verbunden = false;
      funk.flush();
      funkFenster(jetzt);
    }
    if (jetzt - sichtbarSeit >= 180000UL && Bluefruit.Advertising.isRunning())
      Bluefruit.Advertising.stop();
    return;
  }
  verbunden = true;
  verlaufSenden(jetzt);
  if (jetzt - zuletzt > 500) anzahl = 0;
  for (int i = 0; i < 64 && funk.available(); ++i) {
    const uint8_t c = funk.read();
    zuletzt = jetzt;
    if (!anzahl && c != '!') {
      // Nur eigenstaendige UART-Befehle, nie Bytes aus Controllerpaketen.
      if(c==0xC0 || c==0xC1) {
        ringSperren();
        funk.println(c==0xC0 ? "OK STANDBY" : "OK RESET");
        delay(150); // Benachrichtigung vor dem Verbindungsabbau senden
        if(c==0xC1) NVIC_SystemReset();
        schlafStart();
        return;
      }
      funkBefehl(c, jetzt);
      continue;
    }
    paket[anzahl++] = c;
    if (anzahl == 1) continue;
    if (anzahl == 2) {
      switch (c) {
        case 'B': laenge = 5; break;
        case 'C': laenge = 6; break;
        case 'A': case 'G': case 'M': case 'L': laenge = 15; break;
        case 'Q': laenge = 19; break;
        default: anzahl = 0; continue;
      }
    }
    if (anzahl < laenge) continue;
    anzahl = 0;
    uint8_t summe = 0;
    for (int j = 0; j < laenge; ++j) summe += paket[j];
    if (summe == 255 && paket[1] == 'B' && paket[3] == '1'
        && paket[2] >= '1' && paket[2] <= '8') {
      funkBefehl("1234+-<>"[paket[2]-'1'], jetzt);
    }
  }
}

void setup() {
  wecker=xSemaphoreCreateBinary();
  pinMode(PIN_LSM6DS3TR_C_INT1, INPUT);
  digitalWrite(PIN_CHARGING_CURRENT, LOW);
  pinMode(PIN_CHARGING_CURRENT, OUTPUT);
  digitalWrite(PIN_CHARGING_CURRENT, LOW);
  digitalWrite(VBAT_ENABLE, LOW);
  pinMode(VBAT_ENABLE, OUTPUT);
  pinMode(LADESTATUS_PIN, INPUT_PULLUP);
  analogReference(AR_INTERNAL);
  analogReadResolution(12);
  analogSampleTime(40);
  pinMode(TASTER_PIN, INPUT_PULLUP);
  // Beim Neustart noch gehaltene Taste bis zum Loslassen ignorieren.
  tasterStabil = tasterRoh = digitalRead(TASTER_PIN);
  ring.begin();
  ringSperren();
  Serial.begin(115200);
  delay(50);
  akkuPruefen(true);
  funkStart();

  imu.settings.gyroRange = 2000;
  sensorBereit = (imu.begin() == 0);
  if(sensorBereit) imu.readRegister(&imuTyp,0x0F);
  if (!sensorBereit) {
    Serial.println("Gyroskop nicht gefunden. Board und Bibliothek pruefen.");
    return;
  }

  // Das Pendel beim Einschalten rund zwei Sekunden stillhalten.
  delay(250);
  constexpr int RUHEMESSUNGEN = 60;
  float ax = 0, ay = 0, quadratSumme = 0;
  for (int i = 0; i < RUHEMESSUNGEN; ++i) {
    ax += imu.readFloatAccelX();
    ay += imu.readFloatAccelY();
    const float x=imu.readFloatGyroX(), y=imu.readFloatGyroY(), z=imu.readFloatGyroZ();
    ruheX+=x; ruheY+=y; ruheZ+=z;
    quadratSumme+=x*x+y*y+z*z;
    delay(MESSINTERVALL_MS);
  }
  // Beim Start senkrecht halten, USB-C oben. Flach liegend erst
  // beim ersten Aufrichten eine Referenz fuer die Ringebene setzen.
  referenzGesetzt = hypotf(ax, ay) > 0.45f * RUHEMESSUNGEN;
  if (referenzGesetzt) nullwinkel = atan2f(ay, ax);
  ruheX /= RUHEMESSUNGEN;
  ruheY /= RUHEMESSUNGEN;
  ruheZ /= RUHEMESSUNGEN;
  letzteMessung = millis();
  // Beim Einschalten kann das Pendel schon schwingen.
  // Ein stabiler Nullpunktversatz von rund 4 Grad/s ist am XIAO messbar.
  const float mittelQuadrat=ruheX*ruheX+ruheY*ruheY+ruheZ*ruheZ;
  if (mittelQuadrat>100 || quadratSumme/RUHEMESSUNGEN-mittelQuadrat>1.0f)
    ruheX=ruheY=ruheZ=0;
  schlafStart();
}

void tasterLesen(unsigned long jetzt) {
  const bool pegel = digitalRead(TASTER_PIN);
  if (pegel != tasterRoh) {
    tasterRoh = pegel;
    tasterGeaendert = jetzt;
  }
  // Bei einer Loslassflanke die Entprellzeit nicht zur Druckdauer zaehlen.
  const unsigned long bis = pegel == LOW ? jetzt : tasterGeaendert;
  if (druckAktiv && bis - druckBeginn >= NEUSTART_MS) {
    ring.clear();
    ring.show();
    NVIC_SystemReset();
  }
  if (pegel != tasterStabil && jetzt - tasterGeaendert >= ENTPRELLZEIT_MS) {
    tasterStabil = pegel;
    if (pegel == LOW) {
      druckBeginn = tasterGeaendert;
      druckAktiv = true;
    } else if (druckAktiv) {
      druckAktiv = false;
      funkFenster(jetzt);
      modusSetzen(modus + 1, jetzt);
    }
  }
}

// Der Gyro verfolgt schnelle Drehungen. Der Beschleunigungssensor
// korrigiert die Drift vor allem in ruhigen Phasen nahe 1 g.
void lageAktualisieren(float z, float dt) {
  const float ax = imu.readFloatAccelX();
  const float ay = imu.readFloatAccelY();
  const float az = imu.readFloatAccelZ();
  const float ebene = hypotf(ax, ay);
  const float g = hypotf(ebene, az);
  const float omega = fabsf(z)<0.35f ? 0 : DREHSINN * z * DEG_TO_RAD;
  unten = normwinkel(unten + omega * dt);
  if (ebene > 0.45f && fabsf(g - 1.0f) < 0.20f) {
    const float winkel = atan2f(ay, ax);
    if (!referenzGesetzt) {
      referenzGesetzt = true;
      nullwinkel = winkel;
      unten = 0;
    }
    const float ziel = DREHSINN * normwinkel(nullwinkel - winkel);
    const float tau = tempo < 15.0f ? 0.22f : 2.5f;
    unten = normwinkel(unten + (1.0f - expf(-dt / tau)) * normwinkel(ziel - unten));
  }
  if (fabsf(z) > 4.0f) drehrichtung = omega < 0 ? -1.0f : 1.0f;
}

// Modus 3 benutzt ausschliesslich die letzte Bremsphase, auch
// wenn in einem anderen Modus bereits viel schneller gedreht wurde.
void pendelZeigen(float dt, uint8_t wert) {
  sperre = fmaxf(0, sperre - dt);
  if (tempo > lokaleSpitze) {
    lokaleSpitze = tempo;
    richtungSpitze = drehrichtung;
  }
  if (sperre == 0 && lokaleSpitze >= 7 && tempo < 0.68f * lokaleSpitze) {
    schwung = richtungSpitze * (11.0f + fminf(2.0f, lokaleSpitze * 0.008f));
    sperre = 1.15f;
    lokaleSpitze = 0;
  }
  if (sperre > 0) lokaleSpitze = 0;

  // Bei Bewegung direkt der Schwerkraft folgen, beim Abbremsen
  // frei weiterlaufen und mit gedaempfter Gegenbewegung zurueckkehren.
  const float folgen = sperre > 0 ? 0 : fminf(1, tempo / 35.0f);
  const float fehler = normwinkel(unten - lichtwinkel);
  schwung += (10.0f * sinf(fehler) - (0.95f + 9 * folgen) * schwung) * dt;
  lichtwinkel = normwinkel(lichtwinkel + schwung * dt
                           + (1 - expf(-18 * folgen * dt)) * fehler);

  // Zwei Nachbarn teilen das Licht. Auch eine Drehung unter 30 Grad
  // verschiebt den Helligkeitsschwerpunkt sichtbar innerhalb des Paars.
  const float w = normwinkel(lichtwinkel + RING_VERSATZ_GRAD * DEG_TO_RAD);
  const float position = w * (6.0f / ZWEI_PI) + 7.5f;
  sektor = static_cast<int>(floorf(position));
  const float teil = position - sektor;
  const uint8_t a = roundf(wert * (1 - 0.92f * teil));
  const uint8_t b = roundf(wert * (0.08f + 0.92f * teil));
  sektor %= 6;
  ring.clear();
  ring.setPixelColor(1 + sektor, a, a, a);
  ring.setPixelColor(1 + (sektor + 1) % 6, b, b, b);
}

void kometZeigen(float dt, float blendung) {
  // Geschwindigkeit in LED-Abstaenden pro Sekunde. Die Spur bleibt
  // beim Richtungswechsel an den tatsaechlich besuchten Positionen.
  const float ziel = drehrichtung * fminf(12.0f, tempo * 0.048f);
  kometTempo += (ziel - kometTempo) * (1 - expf(-dt / (tempo < 5 ? 1.1f : 0.32f)));
  kometPos = fmodf(kometPos + kometTempo * dt + 6, 6);
  phase = fmodf(phase + dt / 12, 1.0f);
  const float abfall = expf(-dt / (0.18f + 0.02f * fabsf(kometTempo)));
  ring.clear();
  for (int i = 0; i < 6; ++i) {
    const float d = fabsf(kometPos - i);
    const float kopf = fmaxf(0, 1 - fminf(d, 6 - d));
    schweif[i] = fmaxf(kopf, schweif[i] * abfall);
    ring.setPixelColor(i + 1, ring.ColorHSV(uint16_t(phase * 65536),
                       255 - 130 * kopf, 255 * schweif[i] * blendung));
  }
}

void polarlichtZeigen(float dt, float blendung) {
  phase = fmodf(phase + dt * (0.22f + fminf(tempo / 500, 0.8f)), 2 * ZWEI_PI);
  for (int i = 0; i < LED_ANZAHL; ++i) {
    const float a = i ? (i - 1) * ZWEI_PI / 6 : 0.5f * phase;
    const float band = sinf(a - phase + 0.65f * sinf(2*a + 1.5f*phase));
    const float licht = 0.58f + 0.25f * band + 0.17f * cosf(2*a + phase);
    ring.setPixelColor(i, ring.ColorHSV(37500 + 12600 * band, 225,
                       250 * licht * blendung));
  }
}

void wasserZeigen(float dt, float blendung) {
  // Gedaempfte Wasseroberflaeche mit Ueberschwingen und hellem Saum.
  welle += (36 * normwinkel(unten - wasserwinkel) - 3.3f * welle) * dt;
  wasserwinkel = normwinkel(wasserwinkel + welle * dt);
  const float pegel = 0.09f * sinf(phase) + 0.17f * tanhf(welle / 5);
  phase = fmodf(phase + dt * 2.1f, ZWEI_PI);
  for (int i = 0; i < LED_ANZAHL; ++i) {
    const float a = (i - 1) * ZWEI_PI / 6 - wasserwinkel - RING_VERSATZ_GRAD * DEG_TO_RAD;
    const float tiefe = pegel + (i ? sinf(a) : 0);
    const float nass = fminf(1, fmaxf(0, 0.5f + 1.65f * tiefe));
    const float saum = expf(-12 * tiefe * tiefe);
    ring.setPixelColor(i, ring.ColorHSV(40500 - 11000 * saum, 250 - 110 * saum,
                       (145 * nass + 105 * saum) * blendung));
  }
}

void ringAnzeigen(float anteil, float blendung, float dt) {
  // Nur die Effektzeit skalieren. Bewegung, Nachlauf und Ausblenden bleiben in Echtzeit.
  dt *= tempoStufe * 0.25f;
  if (modus == Lichtpendel) {
    pendelZeigen(dt, roundf(255 * blendung));
  } else if (modus == RegenbogenKreis) {
    // Startwinkel herausrechnen. Sensor +X ist immer Rot, auch nach Neustart.
    float winkel=unten-DREHSINN*nullwinkel+RING_VERSATZ_GRAD*DEG_TO_RAD;
    float anteilKreis=winkel/ZWEI_PI;
    anteilKreis-=floorf(anteilKreis);
    nurMitte(ring.ColorHSV(uint16_t(anteilKreis*65536.0f),255,roundf(255*blendung)));
  } else if (modus == Komet) {
    kometZeigen(dt, blendung);
  } else if (modus == Polarlicht) {
    polarlichtZeigen(dt, blendung);
  } else if (modus == LiquidLight) {
    wasserZeigen(dt, blendung);
  } else {
    const bool puls = modus == PulsWeiss || modus == PulsFarbe;
    float licht = modus == TempoWeiss ? anteil : 1.0f;
    if (puls) {
      phase += dt / (3.0f * PULS_DAUER);
      phase -= floorf(phase);
      licht = 0.06f + 0.94f * (0.5f - 0.5f * cosf(3 * ZWEI_PI * phase));
    }
    const uint8_t wert = roundf(255 * licht * blendung);
    uint32_t farbe = ring.Color(wert, wert, wert);
    if (modus == TempoFarbe) {
      // Von Violett ueber Blau, Gruen und Gelb bis Rot, ohne Farbsprung.
      farbe = ring.ColorHSV(static_cast<uint16_t>((1 - anteil) * 50000), 255, wert);
    } else if (modus == PulsFarbe) {
      farbe = ring.ColorHSV(static_cast<uint16_t>(phase * 65536.0f), 255, wert);
    }
    nurMitte(farbe);
  }
  ring.show();
}

// Der Callback laeuft dank ISR_DEFERRED im Callback-Task, nicht im Interrupt.
void weckSignal() {
  if (wecker) xSemaphoreGive(wecker);
}

// LSM6DS3TR-C, ST AN5130 Abschnitt 5.3. INT1 ist intern mit D18 verbunden.
constexpr uint8_t registerListe[]={0x10,0x11,0x15,0x58,0x5B,0x5C,0x5E};
uint8_t vorher[sizeof registerListe];

bool imuSetzen(uint8_t reg, uint8_t wert) {
  uint8_t test=0;
  return imu.writeRegister(reg,wert)==0 && imu.readRegister(&test,reg)==0 && test==wert;
}

bool imuNormal() {
  bool ok=imuSetzen(0x5E,0);
  for (int i=sizeof registerListe-1; i>=0; --i)
    if (!imuSetzen(registerListe[i],vorher[i])) ok=false;
  delay(80); // Gyro einschwingen lassen, keine erneute Nullpunktkalibrierung.
  return ok;
}

bool weckInterrupt=false, basisGueltig=false;
int16_t basis[3];
bool lageRoh(int16_t* xyz) {
  return imu.readRegisterRegion((uint8_t*)xyz,0x28,6)==0;
}

bool weckerEinrichten() {
  if (!sensorBereit || !wecker || (imuTyp!=0x6A && imuTyp!=0x69)) return false;
  for (unsigned i=0;i<sizeof registerListe;++i)
    if (imu.readRegister(&vorher[i],registerListe[i])!=0) return false;
  // Gyro aus, Beschleunigung 26 Hz / +/-2 g, Slope-Filter und gelatchtes Wake-up.
  // Beim aelteren LSM6DS3 hat TAP_CFG Bit 7 eine andere Bedeutung.
  const uint8_t tap=imuTyp==0x6A ? 0x81 : 0x01;
  bool ok=imuSetzen(0x5E,0) && imuSetzen(0x11,0) &&
          imuSetzen(0x15,vorher[2]|0x10) && imuSetzen(0x10,0x20) &&
          imuSetzen(0x58,tap) && imuSetzen(0x5C,0) && imuSetzen(0x5B,1);
  uint8_t quelle=0;
  delay(200);
  xSemaphoreTake(wecker,0);
  ok=ok && imu.readRegister(&quelle,0x1B)==0 &&
     attachInterrupt(PIN_LSM6DS3TR_C_INT1,weckSignal,RISING|ISR_DEFERRED) &&
     imuSetzen(0x5E,0x20);
  if (!ok) {
    detachInterrupt(PIN_LSM6DS3TR_C_INT1);
    imuNormal();
    return false;
  }
  return true;
}

void schlafStart() {
  schlaeft=true;
  ringSperren();
  paketNr=-1;
  if (funkBereit) {
    Bluefruit.Advertising.stop();
    if (Bluefruit.connected()) Bluefruit.disconnect(Bluefruit.connHandle());
    funk.flush();
  }
  ++schlafAnzahl;
  weckInterrupt=weckerEinrichten();
  basisGueltig=sensorBereit && lageRoh(basis);
  if(Serial) Serial.println(weckInterrupt?"Ruhemodus INT1":"Ruhemodus Sensorabfrage");
}

void schlafSchritt() {
  // System ON mit RAM-Erhalt. Nur der Sensor darf den Betrieb starten.
  if(weckInterrupt){
    if(!digitalRead(PIN_LSM6DS3TR_C_INT1))
      xSemaphoreTake(wecker,pdMS_TO_TICKS(1000));
  } else delay(100);
  if(millis()-letzteAkkuMessung>=1000) akkuPruefen(false);
  // USB-Diagnose bleibt lesbar, Steuerbefehle im Schlaf verwerfen.
  for(int i=0;i<64 && Serial.available();i++){
    const int cmd=Serial.read();
    if(cmd=='I'){
      Serial.print("Ruhe=1 INT1=");Serial.print(weckInterrupt);
      Serial.print(" ADV=");Serial.print(funkBereit && Bluefruit.Advertising.isRunning());
      Serial.print(" PDM=");Serial.print(mikroAn);
      Serial.print(" Pixel=");Serial.print(ring.getPixelColor(0));
      Serial.print(" Schlafzyklen=");Serial.println(schlafAnzahl);
    }
    if(cmd=='B') akkuAbfragen();
  }
  if(!sensorBereit){
    delay(900);
    if(imu.begin()==0){
      sensorBereit=true;
      imu.readRegister(&imuTyp,0x0F);
      schlafStart();
    }
    return;
  }
  uint8_t quelle=0;
  bool bewegt=weckInterrupt && imu.readRegister(&quelle,0x1B)==0 && (quelle&8);
  // Langsame Neigung auch dann erkennen, wenn INT1 ausbleibt.
  int16_t xyz[3];
  if(lageRoh(xyz)){
    const int grenze=weckInterrupt?1200:2400/imu.settings.accelRange;
    if(!basisGueltig){memcpy(basis,xyz,sizeof basis);basisGueltig=true;}
    for(int i=0;i<3;i++) if(abs(int(xyz[i])-basis[i])>grenze) bewegt=true;
  }
  if(!bewegt){if(weckInterrupt && digitalRead(PIN_LSM6DS3TR_C_INT1))delay(40);return;}
  if(weckInterrupt){
    detachInterrupt(PIN_LSM6DS3TR_C_INT1);
    if(!imuNormal() && imu.begin()!=0){sensorBereit=false;weckInterrupt=false;return;}
  }
  weckgrund="IMU";
  schlaeft=false;
  unten=0;
  if(hypotf(imu.readFloatAccelX(),imu.readFloatAccelY())>0.45f)
    unten=DREHSINN*normwinkel(nullwinkel-atan2f(imu.readFloatAccelY(),imu.readFloatAccelX()));
  druckAktiv=false;
  tasterStabil=tasterRoh=digitalRead(TASTER_PIN);
  letzteSensorbewegung=letzteMessung=millis();
  tempo=0;
  tempospitze=bewegungsschwelle+0.01f;
  if(!schutz.gesperrt) {
    ringFreigeben();
    effektStart();lichtAktiv=true;letzteBewegung=letzteSensorbewegung;
  }
  funkFenster(letzteSensorbewegung);
}

void loop() {
  if(schlaeft){schlafSchritt();return;}
  ledLastErfassen();
  if (millis() - letzteAkkuMessung >= 1000) akkuPruefen(false);
  const unsigned long jetzt = millis();
  if (akkuAnzeige && jetzt - akkuStart >= AKKU_ANZEIGE_MS) {
    akkuAnzeige = false;
    akkuDauer = jetzt - akkuStart;
    ring.clear();
    ring.show();
  }
  if (!schutz.gesperrt) tasterLesen(jetzt);
  else if (digitalRead(TASTER_PIN)==LOW && tasterRoh==HIGH) funkFenster(jetzt);
  funkLesen(jetzt);
  if(schlaeft) return;
  mikroSchalten(schallModus() && !schutz.gesperrt && !akkuAnzeige);
  if (jetzt-letzteSensorbewegung>=schlafMinuten*60000UL) {
    schlafStart();
    return;
  }
  if (Serial && Serial.available()) {
    const int befehl = Serial.read();
    if ((befehl>=0xA0 && befehl<=0xBD) || befehl=='R' || (befehl>='0' && befehl<='9')) funkBefehl(befehl,jetzt);
    // USB-Funktionstest: denselben Ruhemodus ohne Wartezeit anfordern.
    if (befehl=='Z' && !akkuAnzeige && paketNr<0 && !druckAktiv) {
      schlafStart();
      return;
    }
    if ((befehl=='H'||befehl=='D') && paketNr<0) {
      verlaufStart(true);
      paketNr=-1;
      char s[21];
      const int ende=befehl=='D'?(menge+2)/3+1:menge+1;
      for(int i=0;i<=ende;++i) {
        if(befehl=='D')tagesZeile(s,i);
        else verlaufZeile(s,i);
        Serial.print(s);
      }
    }
    if (befehl == 'B') akkuAbfragen();
    if (befehl == 'I') {
      Serial.print("BLE=");
      Serial.print(funkBereit);
      Serial.print(" ADV=");
      Serial.print(funkBereit && Bluefruit.Advertising.isRunning());
      Serial.print(" CON=");
      Serial.print(funkBereit && Bluefruit.connected());
      Serial.print(" Modus=");
      Serial.print(int(modus)+1);
      Serial.print(" Nachlauf_ms=");
      Serial.print(nachlaufMs);
      Serial.print(" Tempo_pct=");
      Serial.print(tempoStufe*25);
      Serial.print(" Helligkeit=");
      Serial.print(helligkeit);
      Serial.print(" Schlaf_min=");Serial.print(schlafMinuten);
      Serial.print(" IMU=");Serial.print(imuTyp,HEX);
      Serial.print(" Schlafzyklen=");Serial.print(schlafAnzahl);
      Serial.print(" Ruhe_s=");Serial.print((jetzt-letzteSensorbewegung)/1000);
      Serial.print(" PDM=");Serial.print(mikroAn);
      Serial.print(" Bloecke=");Serial.print(mikroBloecke);
      Serial.print(" Wach=");Serial.println(weckgrund);
    }
    if (befehl == '?' || befehl == '!') diagnose = (befehl == '?');
  }
  if (schutz.gesperrt) {
    lichtAktiv = druckAktiv = false;
    tasterStabil = tasterRoh = digitalRead(TASTER_PIN);
    delay(20);
    return;
  }
  const unsigned long vergangen = jetzt - letzteMessung;
  if (!sensorBereit || vergangen < MESSINTERVALL_MS) {
    return;
  }
  letzteMessung = jetzt;
  const float sekunden = fminf(0.05f, vergangen / 1000.0f);
  const float x = imu.readFloatGyroX() - ruheX;
  const float y = imu.readFloatGyroY() - ruheY;
  const float z = imu.readFloatGyroZ() - ruheZ;
  const float drehgeschwindigkeit = sqrtf(x * x + y * y + z * z);
  tempo += (1.0f - expf(-sekunden / 0.075f)) * (drehgeschwindigkeit - tempo);
  lageAktualisieren(z, sekunden);
  static unsigned long ausgabe = 0;
  if (diagnose && Serial && jetzt - ausgabe >= 150) {
    ausgabe = jetzt;
    Serial.print("M="); Serial.print(int(modus) + 1);
    Serial.print(" g="); Serial.print(imu.readFloatAccelX());
    Serial.print(","); Serial.print(imu.readFloatAccelY());
    Serial.print(","); Serial.print(imu.readFloatAccelZ());
    Serial.print(" Z="); Serial.print(z);
    Serial.print(" Tempo="); Serial.print(tempo);
    Serial.print(" Lage="); Serial.print(unten * RAD_TO_DEG);
    Serial.print(" Licht="); Serial.print(lichtwinkel * RAD_TO_DEG);
    Serial.print(" Sektor="); Serial.println(sektor);
  }
  static uint8_t treffer=0;
  if(drehgeschwindigkeit<bewegungsschwelle) treffer=0;
  else if(treffer<3) ++treffer;
  if (treffer>=3) {
    letzteSensorbewegung=jetzt;
    if(funkBereit && !Bluefruit.connected()) funkFenster(jetzt);
    if (!lichtAktiv) effektStart();
    letzteBewegung = jetzt;
    lichtAktiv = true;
  }
  if(schallModus()){
    if(!akkuAnzeige)schallBild(jetzt,sekunden);
    return;
  }
  if (!lichtAktiv) {
    lichtwinkel = unten;
    return;
  }

  const unsigned long ruhezeit = jetzt - letzteBewegung;
  if (ruhezeit >= nachlaufMs + AUSBLENDEN_MS) {
    ring.clear();
    ring.show();
    lichtAktiv = false;
    lokaleSpitze = sperre = 0;
    schwung = 0;
    lichtwinkel = unten;
    tempospitze = (bewegungsschwelle + 0.01f);
    phase = 0.0f;
    return;
  }

  // Der Rekord bleibt bis zum Ende des Nachlaufs erhalten.
  tempospitze = fmaxf(tempo, tempospitze);
  const float relativtempo = constrain(
    (tempo - bewegungsschwelle) / (tempospitze - bewegungsschwelle), 0.0f, 1.0f);
  const float blendfaktor = ruhezeit < nachlaufMs
    ? 1.0f : 1.0f - (ruhezeit - nachlaufMs) / static_cast<float>(AUSBLENDEN_MS);
  if (!akkuAnzeige) ringAnzeigen(relativtempo, blendfaktor, sekunden);
}


