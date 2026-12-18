// TinyTown – lebendige Miniatur-Stadt
// Schritt 4: Straßen ziehen (Kurven, Kreuzungen) und freie Grundstücke mit Einrasten.
//
// Tasten:  1 Straße  |  2 Grundstück  |  3 Abreißen  (Details: game/BuildTools.h)
//          T = Stil-Shader an/aus
//          Kamera: siehe game/CameraController.h
//
// Start mit --testscene baut eine kleine Beispielstadt (zum Prüfen ohne Maus).

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "city/Lots.h"
#include "city/Nature.h"
#include "assets/Kit.h"
#include "city/HouseBuilder.h"
#include "city/HouseStyle.h"
#include "city/RoadNetwork.h"
#include "city/Terrain.h"
#include "city/Bridges.h"
#include "geometry/Polygon.h"
#include "geometry/Skeleton.h"
#include "game/BuildTools.h"
#include "game/Construction.h"
#include "game/SaveGame.h"
#include "game/CameraController.h"
#include "game/FirstPerson.h"
#include "game/Weather.h"
#include "game/Settings.h"
#include "audio/Audio.h"
#include "audio/Soundscape.h"
#include "ui/MainMenu.h"
#include "game/DayNight.h"
#include "game/Picking.h"
#include "game/Traffic.h"
#include "game/Emergency.h"
#include "game/Utilities.h"
#include "game/Transit.h"
#include "game/Railway.h"
#include "game/Trade.h"
#include "game/CityStats.h"
#include "game/Budget.h"
#include "game/People.h"
#include "assets/SkinnedModel.h"
#include "render/RenderTypes.h"
#include "render/Renderer.h"
#include "render/Materials.h"
#include "render/VulkanContext.h"
#include "ui/Ui.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <thread>
#include <unordered_map>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <optional>
#include <string>
#include <vector>

namespace {

// Feste Kameraansicht von der Kommandozeile (--view)
float g_view[5] = {};
bool g_hasView = false;
bool g_selectDemo = false; // --selectdemo: Haus am Kameraziel auswählen (Screenshots)
bool g_selectBlock = false; // --selectblock: wie --selectdemo, aber nur Blöcke des Blockrands
int g_selFloors = 0;        // --selfloors d: ausgewähltes Haus/Block um d Geschosse auf-/abstocken
int g_selUpgrade = -1;      // --selupgrade typ: ausgewähltes Haus/Block zu diesem Typ ausbauen (BuildingType)
bool g_selRuin = false;     // --selruin: ausgewähltes Haus/Block abbrennen lassen
int g_housePage = -1;       // --housepage n: Seite des Hausfensters (0 Form .. 4 Ausbau)
bool g_roadTest = false;   // --roadtest: viele Kreuzungsarten zum Prüfen
bool g_walkTest = false;   // --walktest: Gehwege, Fußwege, Zebrastreifen
bool g_cityTest = false;   // --cities: vier Städte mit eigenem Stil, die zusammenwachsen
float g_startHour = 19.0f; // --time h: Uhrzeit beim Start (dann angehalten, für Screenshots)
bool g_fixedTime = false;
bool g_upgradeTest = false; // --upgradetest: Häuser der Testszene in verschiedene Stufen ausbauen
bool g_civicBump = false;  // --civicbump: öffentliche Test-Gebäude danach eine Stufe hoch (Anbauten zählen)
bool g_gardenTest = false; // --gardentest: Gärten mit Anbauten in allen Stufen bebauen
int g_gardenPanel = -1;     // --gardenpanel N: Auswahlfenster für Bauplatz N öffnen (Test)
uint32_t g_terrainSeed = 7; // --terrainseed N: andere Hügel
std::vector<glm::vec4> g_terrainRaise; // --terrainraise x z radius stufen (Test, mehrfach)
std::vector<glm::vec2> g_lotPreview; // --lotpreview x z x z ...: Grundstück wird gerade gezeichnet (Screenshot)
bool g_lotPreviewCurve = false;     // --lotcurve: Vorschau im Modus Kurve (alle Ecken rund)
glm::vec2 g_lotSweep(0.0f);         // --lotsweep radius schritt: Mauszeiger rasterweise bewegen, Zeit messen (Test)
// Formen am ausgewählten Haus, in Reihenfolge der Kommandozeile. Lokale Meter ab Hausmitte
// (x entlang der Straße, y von der Straße weg):
//   --shape cut x0 y0 x1 y1                        Kasten anbauen (cut 0) / wegschneiden (cut 1)
//   --block x0 y0 x1 y1 x2 y2 x3 y3 geschosse cut  Block mit vier Ecken anbauen / wegschneiden
//   --blockedit x0 y0 ... x3 y3 geschosse wahl hover  Block als stehende Vorschau (wahl 0..3 Ecke, 4 ganz;
//                                                  hover -1 keiner, 0..4, 10/11 Pfeile, 12 hoch, 13 drehen)
struct TestShape {
    int kind = 0; // 0 Kasten, 1 Block, 2 Block-Vorschau
    bool cut = false;
    glm::vec2 a{0.0f};
    glm::vec2 b{0.0f};
    std::array<glm::vec2, 4> q{};
    int floors = 1;
    int sel = 4;
    int hover = -1;
};
std::vector<TestShape> g_testShapes;
// --wing x y d: danach den Flügel an diesem Punkt (lokale Meter) auswählen und um d Geschosse ändern
struct TestWing { glm::vec2 p{0.0f}; int delta = 0; };
std::vector<TestWing> g_testWings;
bool g_blockSpawn = false; // --blockspawn: am Ende "Neuer Block" am ausgewählten Haus (wie der Knopf)
// Fenster am ausgewählten Haus:
//   --facadetest                         vorne ein Fenster zum großen Bogenfenster mit Läden, eins entfernt,
//                                        rechts ein neues Fenster mit Balkon und eine Tür
//   --windowsel n griff                  Fenster Nummer n (siehe Ausgabe "Fenster n: ...") auswählen, Griff hervorheben
//                                        (-1 keiner, 20 Seite, 21 hoch, 22 Größe)
//   --windowadd art wand entlang höhe    Vorschau "neues Fenster" (art 0 hoch, 1 klein, 2 Bogen, 3 Tür) auf Wand Nummer wand
bool g_facadeTest = false;
std::optional<glm::ivec2> g_windowSel;
struct TestWindowAdd {
    int kind = 0;
    int wall = 0;
    float along = 0.0f;
    float height = 0.0f;
};
std::optional<TestWindowAdd> g_windowAdd;
// --deco werkzeug wand entlang höhe höhe2 klick   Deko-Werkzeug am ausgewählten Haus (mehrmals möglich, der letzte
//                                                bleibt als Vorschau): werkzeug 0 Efeu malen, 1 Efeu wächst,
//                                                2 Eiszapfen, 3 Blumenkasten, 4 Radierer; klick 1 = ausführen
//                                                (Malen/Radieren: Strich von höhe bis höhe2)
struct TestDeco {
    int tool = 0;
    int wall = 0;
    float along = 0.0f;
    float height = 0.0f;
    float height2 = 0.0f;
    bool apply = false;
};
std::vector<TestDeco> g_decoTests;
// --roof form neigung überstand first deckung   Dach des ausgewählten Hauses (form -1 auto, 0 Sattel, 2 Walm,
//                                               3 Mansarde, 4 Flach, 5 Treppengiebel; neigung 0 / überstand -1 = auto)
std::optional<tt::RoofSettings> g_roofTest;
// --roofitem art fx fz klick   Aufbau (0 Gaube, 1 Schornstein, 2 Dachfenster) an der Stelle fx/fz (Anteil der halben
//                              Hausmaße entlang/quer, -1..1); klick 1 = setzen, sonst Vorschau (mehrmals möglich)
struct TestRoofItem {
    int kind = 0;
    glm::vec2 f{0.0f};
    bool apply = false;
};
std::vector<TestRoofItem> g_roofItems;
int g_roofSel = -2; // --roofsel n: Aufbau Nummer n im Bericht auswählen (-1 = nur Dach-Tab)
float g_buildFreeze = -1.0f; // --buildfreeze s: Bauanimation bei s Sekunden anhalten (mit --latelot)
int g_uiTab = -1; // --uitab n: Werkzeugreihe n der Leiste aufklappen (Screenshots)
std::vector<std::pair<float, std::vector<glm::vec2>>> g_testRivers; // --river halbeBreite x z x z ...: Fluss zeichnen (Test)
std::vector<glm::vec3> g_testFills; // --fill x z radius: Fluss auffüllen (Test, mehrfach)
std::vector<std::pair<int, std::vector<glm::vec2>>> g_testRoads; // --road typ(0 Gasse,1 Straße,2 Haupt) x z x z ...: Straße (Test)
std::vector<std::vector<glm::vec2>> g_testLots; // --lot x z x z x z ...: Grundstück (Test, Ecken)
std::vector<std::vector<glm::vec2>> g_testLotsLate; // --latelot x z ...: Grundstück erst nach dem Start bauen (wie im Spiel)
struct LateRoad { float t; int type; std::vector<glm::vec2> pts; bool remove; bool done; };
std::vector<LateRoad> g_lateRoads; // --roadat t typ x z x z ... / --removeat t x z: Straße zur Zeit t bauen/abreißen (Test)
int g_testLotStyle = -1; // --lotstyle N: Stadt-Stil der Test-Grundstücke (-1 = automatisch)
std::vector<std::vector<glm::vec2>> g_testCurveLots; // --curvelot x z ...: Grundstück mit lauter runden Ecken (Test)
std::vector<glm::vec4> g_testCircles; // --circle art x z radius: 0 Kreisverkehr, 1 Sternplatz, 2 runder Platz (Test)
std::vector<glm::vec4> g_testRoadDrags; // --roaddrag fx fz tx tz: Straße anfassen und ziehen (Test)
struct TestCivic { int type = 1, level = 1, style = -1, addons = 0; std::vector<glm::vec2> pts; };
std::vector<TestCivic> g_testCivics; // --civic typ stufe stil anbauten x z ...: öffentliches Gebäude (Test)
// --district regeln x z x z ...: Stadtteil (Test), regeln = Bitmaske (1 Tempo 30, 2 Durchfahrt, 4 Rauchen, 8 Nachtruhe)
std::vector<std::pair<int, std::vector<glm::vec2>>> g_testDistricts;
int g_districtClaim = 0; // --districtclaim n: Überlappungen dem n-ten Test-Stadtteil zuordnen
int g_districtSel = 0;   // --districtsel n: n-ten Test-Stadtteil auswählen (Stadtteil-Fenster)
int g_testTraffic = -1; // --traffic N: N Fahrzeuge (statt automatisch), sofort verteilt (Test)
bool g_peopleLog = false; // --peoplelog: Leute-Zahlen alle 5 s ins Log (Test)
int g_testPeople = -1; // --people N: N Leute (statt nach Stadt und Uhrzeit), sofort verteilt (Test)
int g_peopleScene = -1; // --peoplescene k: dieses Leute-Ereignis immer wieder in der Bildmitte (Test, 0..8)
bool g_peopleShow = false; // --peopleshow x z: alle Figuren mit allen Tätigkeiten in Reihen (Test)
glm::vec2 g_peopleShowAt{0.0f};
bool g_vehicleShow = false; // --vehicleshow: alle Fahrzeugmodelle nebeneinander am Ursprung (Test)
int g_watchAct = -1;        // --watchact n: Kamera folgt einer Person mit Tätigkeit n (Test, Activity als Zahl)
float g_doorShow = -1.0f;   // --doorshow w: in der Ausstellung Türen offen (0..1, Test)
// --emergency art x z: Einsatz sofort auslösen (Test; art 0 Hausbrand .. 6 Unfall), --eventrate f: Häufigkeit mal f
struct TestEmergency {
    int kind = 0;
    glm::vec2 at{0.0f};
};
std::vector<TestEmergency> g_testEmergencies;
float g_eventRate = 1.0f;
// Versorgung (Test): --line bits x z (Leitung auf die Straße bei x z; bits 1 Strom, 2 Wasser), --lineall bits,
// --utilreport (Stand alle 10 s), --garbagerate f, --garbagefill g (alle Tonnen auf g), --utilview (Ansicht an)
struct TestLine {
    int bits = 1;
    glm::vec2 at{0.0f};
};
std::vector<TestLine> g_testLines;
std::vector<glm::vec2> g_testBusStops;              // --busstop x z: Haltestelle (Test)
std::vector<glm::vec2> g_testTramTracks;            // --tramtrack x z: Straßenbahngleise auf die Straße dort (Test)
std::vector<std::vector<glm::vec2>> g_testRails;     // --rail x z x z ...: Bahngleis (Test)
std::vector<std::vector<glm::vec2>> g_testTrainLines; // --trainline x z x z ...: Bahnhöfe (Punkte in den Grundstücken)
std::vector<std::vector<glm::vec2>> g_testBusLines; // --busline depotX depotZ x z ...: Linie über die Haltestellen nahe der Punkte
int g_lineAll = 0;
bool g_utilReport = false;
float g_garbageRate = 1.0f;
float g_garbageFill = -1.0f;
bool g_utilView = false;
int g_statMap = 0;          // --statmap n: Übersichtskarte zeigen (1 Zufriedenheit .. 11 Lärm)
bool g_statsReport = false; // --statsreport: Stadtwerte alle 10 s nach stderr
double g_startMoney = 0.0;  // --money m: Test, so viel Geld gutschreiben
float g_moveRate = 1.0f;     // --moverate f: Test, Zuzug/Wegzug f-mal so schnell
bool g_sandbox = false;      // --sandbox: Test, unbegrenztes Geld
bool g_zoneTest = false;     // --zonetest: drei Grundstücke werden Zonen (W/G/I), Häuser entstehen von selbst
bool g_longTest = false;     // --longtest: Langzeit-Wirtschaft im Zeitraffer (Versorgung + Zonen automatisch, Log je Spielminute)
bool g_longTestGrow = false; // --longtest grow: Gewerbe/Industrie bekommen zusätzlich Nachfrage (Stufen-Test)
bool g_costTest = false;     // --costtest: Test, baut nach ein paar Bildern einen Platz und reißt ihn wieder ab
uint32_t g_costLot = 0;
bool g_panels = false;  // --panels: Haushalt + Statistik beim Start offen (Screenshots)
float g_simSpeed = 1.0f; // --simspeed f: Verkehr und Einsätze f-mal so schnell (nur für Tests)
bool g_overlapCheck = false; // --overlapcheck: ineinander stehende Fahrzeuge melden (Test)
bool g_fpsLog = false; // --fpslog: Bildrate alle 2 s nach stderr (Test; mit --novsync ungebremst)
bool g_noFar = false;  // --nofar: wie vor dem weiten Zoom (keine Fern-Landschaft, Dunst-Rand 280 m), zum Vergleichen
bool g_fpView = false;        // --fpview x z drehungGrad neigungGrad: im Ego-Modus starten (Screenshots)
float g_fpViewArgs[4] = {};
int g_weather = -2;           // --weather k: Wetter fest (0 klar, 1 Schnee, 2 Nebel, 3 Sturm), -1 = automatisch
std::atomic<unsigned> g_watchBeat{0}; // zählt Bilder; der Test-Wachhund prüft, ob es weitergeht

// Test-Wachhund: hängt das Spiel 10 s lang, meldet er, wo, und beendet es (statt ewig zu warten)
void startWatchdog() {
    std::thread([] {
        unsigned last = g_watchBeat.load();
        int still = 0;
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            const unsigned now = g_watchBeat.load();
            still = (now == last && now > 0) ? still + 1 : 0;
            last = now;
            if (still >= 10) {
                std::fprintf(stderr, "[Haenger] seit 10 s kein Bild: Abschnitt %d, Fahrzeug #%d\n", tt::g_watchStage.load(),
                             tt::g_watchVehicle.load());
                std::fflush(stderr);
                std::_Exit(3);
            }
        }
    }).detach();
}

// Test: Fahrzeuge, deren Grundrisse sich überschneiden (0.25 m Toleranz rundum), nach stderr
void reportOverlaps(const tt::Traffic& traffic, const std::vector<tt::VehicleView>& views, float now) {
    struct Box { glm::vec2 c, f, r; float hl, hw; };
    std::vector<Box> boxes;
    boxes.reserve(views.size());
    for (const tt::VehicleView& v : views) {
        const glm::vec2 c(v.transform[3].x, v.transform[3].z);
        glm::vec2 f(v.transform[2].x, v.transform[2].z);
        f = glm::length(f) > 1e-4f ? glm::normalize(f) : glm::vec2(0.0f, 1.0f);
        const glm::vec2 r(f.y, -f.x);
        boxes.push_back({c, f, r, v.length * 0.5f - 0.25f, v.width * 0.5f - 0.25f});
    }
    auto proj = [](const Box& b, glm::vec2 axis) {
        return b.hl * std::abs(glm::dot(b.f, axis)) + b.hw * std::abs(glm::dot(b.r, axis));
    };
    int count = 0;
    for (size_t i = 0; i < boxes.size(); ++i) {
        for (size_t j = i + 1; j < boxes.size(); ++j) {
            const Box& a = boxes[i];
            const Box& b = boxes[j];
            const glm::vec2 d = b.c - a.c;
            if (glm::dot(d, d) > 100.0f) {
                continue;
            }
            bool sep = false;
            for (glm::vec2 axis : {a.f, a.r, b.f, b.r}) {
                if (std::abs(glm::dot(d, axis)) > proj(a, axis) + proj(b, axis)) {
                    sep = true;
                    break;
                }
            }
            if (!sep) {
                ++count;
                const tt::VehicleView& va = views[i];
                const tt::VehicleView& vb = views[j];
                std::fprintf(stderr, "[Ueberlappung] t=%.0f #%u%s%s %s und #%u%s%s %s bei (%.1f, %.1f)\n", now, va.id,
                             va.parked ? " geparkt" : "", va.siren ? " Blaulicht" : "", traffic.debugDescribe(va.id).c_str(), vb.id, vb.parked ? " geparkt" : "",
                             vb.siren ? " Blaulicht" : "", traffic.debugDescribe(vb.id).c_str(), a.c.x, a.c.y);
            }
        }
    }
    (void)count;
}
std::vector<glm::vec3> g_testLanes; // --lanes x z n: Straße bei (x,z) bekommt n Fahrstreifen je Richtung (Test)
std::vector<glm::vec3> g_testOneWays; // --oneway x z umdrehen: Straße bei (x,z) wird Einbahnstraße (1 = Richtung umdrehen) (Test)
struct TestJunction { glm::vec2 at{0.0f}; int rule = 0; int stop = 0; };
std::vector<TestJunction> g_testJunctions; // --junction x z regel stop: 0 rechts vor links, 1 Vorfahrtstraße, 2 Ampel, 3 Stop überall (Test)
struct TestForbid { glm::vec2 node{0.0f}; glm::vec2 approach{0.0f}; char turn = 'L'; };
std::vector<TestForbid> g_testForbids; // --jforbid kx kz zx zz L/R/S: an der Kreuzung (kx,kz) von der Zufahrt nahe (zx,zz) Abbiegen sperren (Test)
glm::vec3 g_jSelect{0.0f}; bool g_hasJSelect = false; // --jselect x z phase: Kreuzung auswählen (Editor, Screenshots), phase -1 = Fahrwege
glm::vec2 g_roadSel{0.0f}; bool g_hasRoadSel = false; // --roadsel x z: Straße auswählen (Screenshots)
glm::ivec3 g_jDebug{-1}; bool g_hasJDebug = false; // --jdebug pfeil von nach: Pfeil hervorheben / Ziehen zeigen (Screenshots)
std::string g_saveAs;   // --saveas Name: nach 60 Bildern so speichern (Test)
std::string g_loadSave; // --loadsave Name: beim Start diesen Spielstand laden (Test)
bool g_menu = false;      // Hauptmenü beim Start (normaler Start ohne Argumente, oder --menu)
int g_menuPage = -1;      // --menupage n: Seite des Menüs vorwählen (Test)
bool g_menuPause = false; // --menupause: Pause-Menü zeigen (Test)
bool g_mute = false;      // --mute: kein Ton
bool g_sound = false;     // --sound: Ton auch bei Test-Starts
bool g_audioTest = false; // --audiotest: Ton-Ausgabe mit Lautstärke 0 starten, Musik prüfen (stumm)
bool g_openSaves = false; // --saves: Spielstände-Fenster offen (Screenshots)
bool g_dumpRoads = false; // --dumproads: Kreuzungen mit Höhen ausgeben (Test)
int g_saveTestFrame = 0;
std::string g_transitSaveTest; // --transitsavetest Name: Nahverkehr speichern, laden und vergleichen (Test)
std::string g_transitSigBefore;
int g_gardenKind = -1;      // --gardenkind K STUFE: Anbau K überall bauen, wo er hinpasst (Test), Kamera auf den größten
int g_gardenLevel = 3;

// Kann man von 'from' über Ausbaustufen 'to' erreichen?
bool reachable(tt::BuildingType from, tt::BuildingType to) {
    if (from == to) {
        return true;
    }
    for (tt::BuildingType n : tt::stageInfo(from).next) {
        if (reachable(n, to)) {
            return true;
        }
    }
    return false;
}

// Haus Stufe für Stufe bis 'target' ausbauen (wie ein Spieler, der mehrmals klickt), dann aufstocken
void climbTo(tt::LotCollection& lots, uint32_t lot, uint32_t house, tt::BuildingType target, int extraFloors) {
    for (int step = 0; step < 6; ++step) {
        const auto h = lots.houseAt(lot, house);
        if (!h || h->type == target) {
            break;
        }
        bool moved = false;
        for (tt::BuildingType n : tt::stageInfo(h->type).next) {
            if (reachable(n, target)) {
                moved = lots.upgradeTo(lot, house, n);
                break;
            }
        }
        if (!moved) {
            return;
        }
    }
    for (int i = 0; i < extraFloors; ++i) {
        lots.changeFloors(lot, house, 1);
    }
}

void applyUpgradeTest(tt::LotCollection& lots) {
    const std::vector<tt::LotCollection::HouseHit> hits = lots.houseHits();
    const tt::BuildingType targets[] = {tt::BuildingType::Skyscraper, tt::BuildingType::Tower,
                                        tt::BuildingType::Mansion, tt::BuildingType::Commercial};
    for (size_t i = 0; i < hits.size(); i += 3) {
        // erst mit einem Nachbarn zusammenwachsen (falls einer da ist), dann ausbauen
        if ((i / 3) % 2 == 1) {
            for (const auto& n : lots.neighbors(hits[i].lot, hits[i].house)) {
                if (lots.mergeWith(hits[i].lot, hits[i].house, n.house)) {
                    break;
                }
            }
        }
        climbTo(lots, hits[i].lot, hits[i].house, targets[(i / 3) % 4], static_cast<int>(i % 7));
    }
}

// Laterne aus dem Kit: Höhe des Lichtpunkts im Glas (muss zu tools/blender/make_kit.py passen)
constexpr float kLampLightHeight = 3.72f;
const glm::vec3 kLampColor(1.0f, 0.70f, 0.32f); // warmes Natriumdampf-Gelb
// Schornstein aus dem Kit: Höhe, an der der Rauch aufsteigt (Rauchrohre mit Hut, make_kit.py)
constexpr float kChimneySmokeHeight = 2.22f;
constexpr uint32_t kSnowflakes = 9000;   // fallende Flocken (Anteil sichtbar je nach Schneefall-Regler)
constexpr int kSmokePuffs = 8;           // Rauchwolken pro Schornstein
// Fahrzeuge aus dem Kit (tools/blender/vehicle_kit.py) und Höhe ihrer Scheinwerfer über der Straße
// (Liste, Maße und Häufigkeit: src/game/VehicleCatalog.cpp)

// Nächster Punkt auf einem Straßenrand (wie beim Einrasten mit der Maus)
glm::vec2 onRoadEdge(const tt::RoadNetwork& roads, glm::vec2 p) {
    tt::ClosestPoint best;
    for (const tt::RoadNetwork::Boundary& b : roads.boundaries()) {
        const tt::ClosestPoint cp = tt::closestPointOnPolyline(b.line, p);
        if (cp.distance < best.distance) {
            best = cp;
        }
    }
    return best.point;
}

glm::vec2 onRoadCorner(const tt::RoadNetwork& roads, glm::vec2 p) {
    glm::vec2 best = p;
    float bestDist = 1e30f;
    for (glm::vec2 c : roads.corners()) {
        if (glm::distance(c, p) < bestDist) {
            bestDist = glm::distance(c, p);
            best = c;
        }
    }
    return best;
}

// Kleine Beispielstadt mit allen Straßen- und Gebäudetypen.
// Kleines Wäldchen der Teststadt (von Hand gesetzte Natur)
void plantTestForest(tt::NatureCollection& nature) {
    const char* forest[] = {"tree_conifer", "tree_fir", "tree_round", "tree_poplar",
                            "bush",         "tree_conifer", "tree_round_b", "bush_berry"};
    for (uint32_t i = 0; i < 40; ++i) {
        const float a = static_cast<float>(i) * 2.39996f;
        const float r = 2.2f * std::sqrt(static_cast<float>(i));
        tt::NatureItem item;
        item.piece = forest[(i * 7u + i / 3u) % 8u];
        item.position = glm::vec2(-62.0f, 58.0f) + glm::vec2(std::cos(a), std::sin(a)) * r;
        item.yaw = a * 3.0f;
        item.scale = 0.8f + 0.4f * static_cast<float>((i * 37u) % 10u) / 10.0f;
        item.palette = tt::pickNaturePalette(i * 13u);
        nature.add(item);
    }
}

void buildTestScene(tt::RoadNetwork& roads, tt::LotCollection& lots) {
    using tt::RoadType;
    roads.addRoad({{-130, 0}, {80, 0}}, RoadType::Street);
    roads.addRoad({{0, -100}, {0, 50}}, RoadType::Avenue);                         // Kreuzung
    roads.addRoad({{25, 0}, {42, 14}, {38, 34}, {0, 38}}, RoadType::Alley);         // Gasse als Kurve

    // Einzelhaus/Villa: an Kreuzungsecke und zwei Straßenrändern eingerastet
    lots.add({onRoadCorner(roads, {-5.5f, 3.5f}), onRoadEdge(roads, {-28, 3.5f}), {-28, 24},
              onRoadEdge(roads, {-5.5f, 24})},
             roads, 0); // Hansestadt; die übrigen Grundstücke übernehmen den Stil
    // Absichtlich schlampig: über die Hauptstraße und über das Einzelhaus-Grundstück gezeichnet
    lots.add({{-2, 10}, {-45, 10}, {-45, 36}, {-2, 36}}, roads);
    // Langes Eck-Grundstück an Straße und Hauptstraße: Häuserzeile, Eckladen zur Hauptstraße
    lots.add({onRoadCorner(roads, {5.5f, -3.5f}), onRoadEdge(roads, {72, -3.5f}), {72, -24},
              onRoadEdge(roads, {5.5f, -24})},
             roads);
    // Tief an der Hauptstraße: Wohnzeile vorne, Gärten, Gasse, dahinter weiter bebaut
    lots.add({onRoadEdge(roads, {5.5f, -30}), {62, -30}, {62, -92}, onRoadEdge(roads, {5.5f, -92})}, roads);
    // Groß: Teile mit Gassen -> Wohnblöcke
    lots.add({onRoadCorner(roads, {-5.5f, -3.5f}), onRoadEdge(roads, {-75, -3.5f}), {-75, -42},
              onRoadEdge(roads, {-5.5f, -42})},
             roads);
    // Lang und flach an der Straße: Reihenhäuser
    lots.add({onRoadEdge(roads, {-80, -3.5f}), onRoadEdge(roads, {-128, -3.5f}), {-128, -21}, {-80, -21}}, roads);
    // Außen an der Kurve
    lots.add({onRoadEdge(roads, {48, 10}), onRoadEdge(roads, {44, 36}), {58, 44}, {62, 6}}, roads);
    // Innen in der Kurve, fünf Ecken
    lots.add({onRoadEdge(roads, {29, 4}), onRoadEdge(roads, {35, 15}), onRoadEdge(roads, {31, 30}),
              onRoadEdge(roads, {7, 34}), onRoadCorner(roads, {5.5f, 3.5f})},
             roads);
    // Winzig, ohne Straße: Hütte
    lots.add({{-90, 20}, {-80, 20}, {-80, 31}, {-90, 31}}, roads);
    // Frei, L-Form
    lots.add({{-125, 40}, {-100, 40}, {-100, 52}, {-90, 52}, {-90, 72}, {-125, 72}}, roads);

    // Gasse bündig an der Unterkante der L-Form (Einrasten an Grundstücksecken)
    const float hw = tt::roadWidth(RoadType::Alley) * 0.5f;
    const auto a = lots.snapRoadAlong({-125.5f, 39.5f}, 2.0f, hw);
    const auto b = lots.snapRoadAlong({-99.5f, 39.5f}, 2.0f, hw);
    if (a && b) {
        roads.addRoad({a->point, b->point}, RoadType::Alley, {true, true});
        lots.rebuildOutlines(roads);
    }

    // Straßen quer durch Grundstücke: Grundstücke werden zerschnitten
    auto cutRoad = [&](std::vector<glm::vec2> pts, RoadType type) {
        roads.addRoad(pts, type);
        lots.cutByRoad(tt::samplePath(pts, {}, 2.0f), tt::roadWidth(type) * 0.5f, roads);
        lots.rebuildOutlines(roads);
    };
    cutRoad({{-40, 0}, {-40, -55}}, RoadType::Alley);                    // gerade durch den großen Block
    cutRoad({{-132, 56}, {-108, 62}, {-84, 57}}, RoadType::Street);       // Kurve durch die L-Form

    // Selbsttest der Straßenprüfung (nur Ausgabe, nichts wird gebaut)
    struct Case {
        const char* name;
        std::vector<glm::vec2> pts;
        bool expectOk;
    };
    const Case cases[] = {
        {"parallel zu nah", {{-100, 6}, {-60, 6}}, false},
        {"saubere Kreuzung", {{-100, -30}, {-100, 30}}, true},
        {"spitze Kreuzung", {{-120, -10}, {-60, 10}}, false},
        {"Einmündung (T)", {{-110, 0}, {-110, -30}}, true},
        {"spitz vom Knoten", {{0, 0}, {40, 8}}, false},
    };
    for (const Case& c : cases) {
        const auto check = roads.checkRoad(c.pts, RoadType::Street);
        std::printf("[Pruefung] %-18s -> %s %s %s\n", c.name, check.ok ? "ok    " : "NICHT ok",
                    check.ok == c.expectOk ? "(wie erwartet)" : "(FALSCH!)", check.reason);
    }
    std::fflush(stdout);
}

// Gehwege, Fußwege und Zebrastreifen (--walktest)
void buildWalkTest(tt::RoadNetwork& roads, tt::LotCollection& lots) {
    using tt::RoadType;
    auto check = [&](const char* name, std::vector<glm::vec2> pts, RoadType type, bool walk) {
        const auto c = roads.checkRoad(pts, type, {}, 1, walk);
        std::fprintf(stderr, "[Gehwegtest] %-28s %s %s\n", name, c.ok ? "ok" : "NICHT ok", c.reason);
        if (c.ok) {
            roads.addRoad(pts, type, {}, 1, walk);
        }
    };
    check("Straße mit Gehweg", {{-70, 0}, {70, 0}}, RoadType::Street, true);
    check("Hauptstraße mit Gehweg", {{0, -60}, {0, 40}}, RoadType::Avenue, true);
    check("Straße ohne Gehweg", {{-70, 40}, {70, 40}}, RoadType::Street, false);
    check("Gehweg neben Straße", {{-65, 35.2f}, {-9, 35.2f}}, RoadType::Footpath, false);
    check("Gehweg über Straße (Zebra)", {{-30, -25}, {-30, 35.2f}}, RoadType::Footpath, false);
    check("Gehweg über Hauptstraße", {{-25, -30}, {25, -30}}, RoadType::Footpath, false);
    check("Gehweg auf der Straße (falsch)", {{-60, 1}, {-40, 1}}, RoadType::Footpath, false);
    check("Gehweg schräg (falsch)", {{20, -10}, {50, 6}}, RoadType::Footpath, false);
    std::fprintf(stderr, "[Gehwegtest] %zu Zebrastreifen\n", roads.zebras().size());
    for (const auto& z : roads.zebras()) {
        std::fprintf(stderr, "[Gehwegtest]   Zebra bei (%.1f %.1f) Straße %u, halbe Breite %.1f\n", z.pos.x, z.pos.y, z.edge, z.half);
    }
    auto edgeAt = [&](glm::vec2 p) { return onRoadEdge(roads, p); };
    lots.add({onRoadCorner(roads, {-8, 8}), edgeAt({-28, 8}), {-28, 30}, edgeAt({-8, 30})}, roads, 0);
    lots.add({edgeAt({-33, 8}), edgeAt({-66, 8}), {-66, 32}, {-33, 32}}, roads);
    lots.add({onRoadCorner(roads, {8, -8}), edgeAt({60, -8}), {60, -26}, edgeAt({8, -26})}, roads);
    lots.add({onRoadCorner(roads, {-8, -8}), edgeAt({-60, -8}), {-60, -24}, edgeAt({-8, -24})}, roads);
    lots.add({onRoadCorner(roads, {8, 8}), edgeAt({60, 8}), {60, 30}, edgeAt({8, 30})}, roads);
    lots.add({edgeAt({-60, 46}), edgeAt({60, 46}), {60, 66}, {-60, 66}}, roads);
}

// Vier Städte mit eigenem Stil, die zur Mitte hin zusammenwachsen (--cities).
// Zuerst je ein Grundstück außen (gründet die Stadt), dann wächst jede Stadt nach innen;
// in der Mitte treffen sie sich und die Stile mischen sich.
void buildCityTest(tt::RoadNetwork& roads, tt::LotCollection& lots) {
    using tt::RoadType;
    roads.addRoad({{-120, 0}, {120, 0}}, RoadType::Avenue);
    roads.addRoad({{0, -120}, {0, 120}}, RoadType::Street);
    const glm::vec2 signs[4] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
    // Stile der Gründer: London, New York, Moderne Stadt, Bunte Altstadt (Index in builtinCityStyles)
    const int founders[4] = {1, 2, 4, 5};
    for (glm::vec2 s : signs) {
        roads.addRoad({glm::vec2(8, 45) * s, glm::vec2(120, 45) * s}, RoadType::Street);
        roads.addRoad({glm::vec2(60, 8) * s, glm::vec2(60, 120) * s}, RoadType::Street);
    }
    // Rechteck in Quadrant-Koordinaten (|x|, |z|) -> Weltkoordinaten
    auto block = [&](glm::vec2 s, float x0, float z0, float x1, float z1, int style) {
        lots.add({glm::vec2(x0, z0) * s, glm::vec2(x1, z0) * s, glm::vec2(x1, z1) * s, glm::vec2(x0, z1) * s}, roads,
                 style);
    };
    for (int q = 0; q < 4; ++q) {
        block(signs[q], 60, 45, 118, 118, founders[q]); // Gründer außen
    }
    for (int q = 0; q < 4; ++q) {
        block(signs[q], 60, 0, 118, 45, -1); // wächst an der Hauptstraße entlang
        block(signs[q], 0, 45, 60, 118, -1);
    }
    for (int q = 0; q < 4; ++q) {
        block(signs[q], 30, 0, 60, 45, -1); // zur Mitte hin: hier treffen sich die Städte
    }
    for (int q = 0; q < 4; ++q) {
        block(signs[q], 0, 0, 30, 45, -1);
    }
}

// Stil-Test: drei Häuser aus demselben Blender-Kit, mit verschiedenen Stil-Sätzen und Farbvarianten
void buildStyleTest(const tt::Kit& kit, tt::MeshData& mesh, std::vector<tt::PiecePlacement>& pieces) {
    const tt::Polyline plate{{-25, -8}, {23, -8}, {23, 9}, {-25, 9}};
    tt::appendPolygon(mesh, plate, 0.16f, glm::vec3(0.62f, 0.62f, 0.64f));
    tt::appendPolygonWalls(mesh, plate, 0.0f, 0.16f, glm::vec3(0.57f));

    struct Example {
        const char* style;
        const char* palette;
        glm::vec2 center;
        glm::vec2 half;
        int floors;
    };
    const Example examples[] = {
        {"Stadthaus", "Backstein rot", {-15.5f, 0.0f}, {6.0f, 4.5f}, 3},
        {"Chalet", "Alpen", {0.0f, 0.5f}, {5.0f, 4.5f}, 2},
        {"Stadthaus", "Putz pfirsich", {13.5f, 0.0f}, {4.5f, 4.0f}, 2},
    };
    uint32_t seed = 1;
    for (const Example& e : examples) {
        tt::HouseSpec spec;
        spec.center = e.center;
        spec.halfSize = e.half;
        spec.floors = e.floors;
        spec.baseY = 0.16f;
        spec.seed = seed++;
        tt::buildHouse(mesh, pieces, kit, *tt::findStyle(e.style), std::max(0, tt::findPaletteIndex(e.palette)), spec);
    }
}

// Straßen-Test: viele Kreuzungsarten nebeneinander (je Feld 90 m Abstand)
void buildRoadTest(tt::RoadNetwork& realRoads) {
    using tt::RoadType;
    auto at = [](float cx, float cz, float a, float d) {
        return glm::vec2(cx + std::cos(glm::radians(a)) * d, cz + std::sin(glm::radians(a)) * d);
    };
    // Alles um (-90, -90) verschieben, damit es in den Kamerabereich (±120 m) passt
    struct Shifted {
        tt::RoadNetwork& r;
        void addRoad(std::vector<glm::vec2> pts, RoadType t) {
            for (glm::vec2& p : pts) p -= glm::vec2(90.0f, 90.0f);
            r.addRoad(pts, t);
        }
    } roads{realRoads};
    // 1: T im rechten Winkel
    roads.addRoad({{-30, 0}, {30, 0}}, RoadType::Street);
    roads.addRoad({{0, 0}, {0, 30}}, RoadType::Street);
    // 2: T unter 30°
    roads.addRoad({{60, 0}, {120, 0}}, RoadType::Street);
    roads.addRoad({{90, 0}, at(90, 0, 30, 32)}, RoadType::Street);
    // 3: Kreuzung unter 45°
    roads.addRoad({{150, 0}, {210, 0}}, RoadType::Street);
    roads.addRoad({at(180, 0, 225, 25), at(180, 0, 45, 25)}, RoadType::Street);
    // 4: Y-Kreuzung (drei Straßen vom Mittelpunkt)
    roads.addRoad({{0, 90}, at(0, 90, 0, 30)}, RoadType::Street);
    roads.addRoad({{0, 90}, at(0, 90, 140, 30)}, RoadType::Street);
    roads.addRoad({{0, 90}, at(0, 90, 220, 30)}, RoadType::Street);
    // 5: Kurve mündet in eine Gerade
    roads.addRoad({{60, 90}, {120, 90}}, RoadType::Street);
    roads.addRoad({{90, 90}, {104, 104}, {92, 120}}, RoadType::Street);
    // 6: Gasse an Hauptstraße, rechtwinklig und schräg
    roads.addRoad({{150, 90}, {210, 90}}, RoadType::Avenue);
    roads.addRoad({{165, 90}, {165, 118}}, RoadType::Alley);
    roads.addRoad({{190, 90}, at(190, 90, 60, 28)}, RoadType::Alley);
    // 7: enge Kurve (Gasse)
    roads.addRoad({{-20, 170}, {10, 170}, {18, 180}, {10, 190}, {-20, 190}}, RoadType::Alley);
    // 8: zwei Kreuzungen dicht hintereinander
    roads.addRoad({{60, 180}, {120, 180}}, RoadType::Street);
    roads.addRoad({{84, 160}, {84, 200}}, RoadType::Street);
    roads.addRoad({{94, 160}, {94, 200}}, RoadType::Street);
    // 9: Straße endet an einer Straßenecke / Knoten mit vier Ästen, verschiedene Breiten
    roads.addRoad({{150, 180}, {210, 180}}, RoadType::Avenue);
    roads.addRoad({{180, 150}, {180, 210}}, RoadType::Alley);
}

std::string makeTitle(const tt::BuildTools&, bool) {
    return "TinyTown"; // Hinweise stehen in den Tooltips, der Fenstertitel bleibt ruhig
}

// Leute (tools/blender/people_kit.py): Materialname -> Platz in der Farbtabelle (Paletten "Leute", HouseStyle.cpp)
int peopleRole(const std::string& material) {
    struct Entry {
        const char* name;
        tt::Role role;
    };
    static const Entry table[] = {
        {"Haut", tt::Role::Wall},     {"Haar", tt::Role::Plinth},    {"Augen", tt::Role::Sign},
        {"Mantel", tt::Role::Frame},  {"Besatz", tt::Role::Shutter}, {"Hose", tt::Role::Door},
        {"Schuhe", tt::Role::Accent}, {"Muetze", tt::Role::Metal},   {"Schal", tt::Role::Roof},
        {"Handschuh", tt::Role::Chimney}, {"Tasche", tt::Role::Box}, {"Stiel", tt::Role::Timber},
        {"Blatt", tt::Role::Quoin},
    };
    for (const Entry& e : table) {
        if (material.rfind(e.name, 0) == 0) { // Blender hängt bei Kopien ".001" an
            return static_cast<int>(e.role);
        }
    }
    return static_cast<int>(tt::Role::Frame);
}

int run(bool testScene, bool noInput, bool styleTest) {
    // Testläufe (--noinput): Fenster außerhalb des Bildschirms und ohne Fokus, damit es beim Nutzer nicht aufpoppt
    SDL_WindowFlags winFlags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (noInput) {
        winFlags |= SDL_WINDOW_NOT_FOCUSABLE;
    }
    SDL_Window* window = SDL_CreateWindow("TinyTown", 1280, 720, winFlags);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    if (noInput) {
        SDL_SetWindowPosition(window, -6000, 100);
    }

    {
        tt::VulkanContext ctx(window);
        tt::Renderer renderer(ctx);
        tt::Ui ui(window, ctx, tt::Renderer::kDepthFormat);
        if (g_uiTab >= 0) {
            ui.openCategory(g_uiTab);
        }

        tt::RoadNetwork roads;
        tt::LotCollection lots;
        tt::NatureCollection nature;
        tt::BuildTools tools(roads, lots, nature);
        tt::Terrain terrain(g_terrainSeed); // endloses Gelände in Höhenstufen, mit Flüssen
        tools.setTerrain(&terrain);
        lots.setTerrain(&terrain); // Grundstücke am Hang bekommen Terrassen
        tt::CameraController cameraController;
        // Häuser und Hügel: die Kamera fliegt nicht hinein
        cameraController.setCollider([&lots, &terrain](glm::vec2 groundPos) {
            return std::max(lots.clearHeightAt(groundPos, 1.5f), terrain.heightAt(groundPos) + 2.0f);
        });
        cameraController.setGround([&terrain](glm::vec2 p) { return terrain.heightAt(p); });

        // Bauteil-Kit aus Blender: damit bauen die Grundstücke echte Häuser
        const std::string kitPath = std::string(TT_ASSET_DIR) + "/kit/tt_kit.glb";
        tt::Kit kit;
        std::string kitError;
        if (!kit.load(kitPath, kitError)) {
            std::fprintf(stderr, "[TinyTown] %s\n", kitError.c_str());
        }
        lots.setKit(&kit);

        // Farbtabelle (alle Farbvarianten) auf die Grafikkarte
        {
            std::vector<glm::vec4> table(tt::Renderer::kPaletteTableEntries, glm::vec4(0.6f));
            const auto& palettes = tt::builtinPalettes();
            std::fprintf(stderr, "[TinyTown] Farbvarianten: %zu von %d\n", palettes.size(), tt::kMaxPalettes);
            for (size_t p = 0; p < palettes.size() && p < static_cast<size_t>(tt::kMaxPalettes); ++p) {
                for (int r = 0; r < tt::kRoleCount; ++r) {
                    // rgb = Farbe, a = Oberflächen-Material (für Kit-Bauteile)
                    table[p * tt::kRoleStride + static_cast<size_t>(r)] =
                        glm::vec4(palettes[p].colors[static_cast<size_t>(r)],
                                  tt::materialValue(palettes[p].materials[static_cast<size_t>(r)]) +
                                      (palettes[p].indoor[static_cast<size_t>(r)] ? 32.0f : 0.0f)); // +32 = drinnen
                }
            }
            renderer.setPaletteTable(table);
        }

        if (testScene) {
            buildTestScene(roads, lots);
            if (g_upgradeTest) {
                applyUpgradeTest(lots);
            }
            plantTestForest(nature);
            cameraController.setView(glm::vec3(-20.0f, 0.0f, -10.0f), 1.2f, glm::radians(55.0f), 190.0f);
        }
        if (g_roadTest) {
            buildRoadTest(roads);
        }
        if (g_walkTest) {
            buildWalkTest(roads, lots);
            cameraController.setView(glm::vec3(0.0f, 0.0f, 0.0f), 0.8f, glm::radians(50.0f), 120.0f);
        }
        if (g_cityTest) {
            buildCityTest(roads, lots);
            cameraController.setView(glm::vec3(0.0f, 0.0f, 0.0f), 0.8f, glm::radians(50.0f), 230.0f);
        }
        if (g_gardenTest) {
            // Jeder Bauplatz bekommt einen der vorgeschlagenen Anbauten, Stufen 1..3 reihum
            uint32_t n = 0;
            for (const tt::LotCollection::SlotRef& ref : lots.allGardenSlots()) {
                const std::vector<tt::AddonKind> choices = lots.addonChoices(ref.lot, ref.slot);
                if (choices.empty()) {
                    continue;
                }
                lots.buildAddon(ref.lot, ref.slot, choices[n % choices.size()]);
                std::printf("[TinyTown] Anbau %s Stufe %u bei %.0f %.0f (%.0fx%.0f m)\n",
                            tt::addonInfo(choices[n % choices.size()]).name, n % 3u + 1u, ref.shape.center.x,
                            ref.shape.center.y, 2.0f * ref.shape.halfSize.x, 2.0f * ref.shape.halfSize.y);
                for (uint32_t k = 0; k < n % 3u; ++k) {
                    lots.upgradeAddon(ref.lot, ref.slot);
                }
                ++n;
            }
            std::printf("[TinyTown] Gartentest: %u Anbauten\n", n);
        }
        if (g_gardenKind >= 0) {
            const tt::LotCollection::SlotRef* best = nullptr;
            const std::vector<tt::LotCollection::SlotRef> slots = lots.allGardenSlots();
            for (const tt::LotCollection::SlotRef& ref : slots) {
                if (lots.forceAddon(ref.lot, ref.slot, static_cast<tt::AddonKind>(g_gardenKind), g_gardenLevel)) {
                    std::printf("[TinyTown] %s bei %.0f %.0f (%.0fx%.0f m)\n", tt::addonInfo(static_cast<tt::AddonKind>(g_gardenKind)).name,
                                ref.shape.center.x, ref.shape.center.y, 2.0f * ref.shape.halfSize.x, 2.0f * ref.shape.halfSize.y);
                    if (!best || ref.shape.halfSize.x * ref.shape.halfSize.y > best->shape.halfSize.x * best->shape.halfSize.y) {
                        best = &ref;
                    }
                }
            }
            if (best) {
                const float r = std::max(best->shape.halfSize.x, best->shape.halfSize.y);
                cameraController.setView(glm::vec3(best->shape.center.x, 0.0f, best->shape.center.y), 0.7f,
                                         glm::radians(40.0f), 10.0f + r * 2.6f);
            }
        }
        if (g_gardenPanel >= 0) {
            const std::vector<tt::LotCollection::SlotRef> slots = lots.allGardenSlots();
            if (static_cast<size_t>(g_gardenPanel) < slots.size()) {
                const tt::LotCollection::SlotRef& ref = slots[static_cast<size_t>(g_gardenPanel)];
                ui.openGarden(ref.lot, ref.slot);
                cameraController.setView(glm::vec3(ref.shape.center.x, 0.0f, ref.shape.center.y), 0.6f,
                                         glm::radians(50.0f), 40.0f);
            }
        }
        if (styleTest) {
            roads.addRoad({{-40, -11.5f}, {40, -11.5f}}, tt::RoadType::Street);
            cameraController.setView(glm::vec3(-1.0f, 0.0f, -2.0f), -1.75f, glm::radians(22.0f), 46.0f);
        }
        if (g_hasView) {
            cameraController.setView(glm::vec3(g_view[0], 0.0f, g_view[1]), glm::radians(g_view[2]),
                                     glm::radians(g_view[3]), g_view[4]);
        }
        // Meshes: Boden fest, Straßen/Grundstücke/Vorschau werden bei Änderungen ersetzt
        // Gelände: endlose Welt, unter Straßen und Grundstücken eben
        for (const auto& [type, pts] : g_testRoads) { // Test: wie mit dem Straßen-Werkzeug gezeichnet
            roads.addRoad(pts, static_cast<tt::RoadType>(std::clamp(type, 0, 2)));
        }
        for (const glm::vec3& l : g_testLanes) { // Test: Fahrstreifen wie im Straßenfenster eingestellt
            if (const uint32_t e = roads.edgeAt(glm::vec2(l.x, l.y))) {
                roads.setLanes(e, static_cast<int>(l.z));
            } else {
                std::fprintf(stderr, "[TinyTown] --lanes: keine Straße bei (%.1f, %.1f)\n", l.x, l.y);
            }
        }
        for (const glm::vec3& o : g_testOneWays) { // Test: Einbahnstraße wie im Straßenfenster eingestellt
            if (const uint32_t e = roads.edgeAt(glm::vec2(o.x, o.y))) {
                roads.setOneWay(e, true);
                if (o.z != 0.0f) {
                    roads.reverseEdge(e);
                }
            } else {
                std::fprintf(stderr, "[TinyTown] --oneway: keine Straße bei (%.1f, %.1f)\n", o.x, o.y);
            }
        }
        for (const glm::vec4& r : g_terrainRaise) { // Test: wie mit dem Werkzeug geklickt
            for (int k = 0; k < static_cast<int>(std::abs(r.w)); ++k) {
                terrain.raise(glm::vec2(r.x, r.y), r.z, r.w > 0.0f ? 1 : -1,
                              [&](glm::vec2 p) { return tt::nearBuilt(p, roads, lots, 3.0f); });
            }
        }
        for (const auto& [halfWidth, pts] : g_testRivers) { // Test: wie mit dem Fluss-Werkzeug gezeichnet
            terrain.addRiver(tt::samplePath(pts, std::vector<bool>(pts.size(), false), 2.0f), halfWidth);
        }
        for (const glm::vec3& f : g_testFills) {
            terrain.fillRiver(glm::vec2(f.x, f.y), f.z);
        }
        for (const auto& pts : g_testLots) { // Test: wie mit dem Grundstücks-Werkzeug gezeichnet
            lots.add(pts, roads, g_testLotStyle);
        }
        for (const auto& pts : g_testCurveLots) {
            lots.add(pts, roads, g_testLotStyle, tt::CivicType::None, std::vector<bool>(pts.size(), true));
        }
        for (const TestCivic& c : g_testCivics) {
            const uint32_t id = lots.add(c.pts, roads, c.style, static_cast<tt::CivicType>(c.type));
            if (c.level > 1) {
                lots.setCivicLevel(id, c.level, roads);
            }
            if (const tt::Lot* l = lots.lot(id); l && c.addons > 0) {
                for (uint32_t s = 0; s < l->layout.gardenSlots.size(); ++s) {
                    const std::vector<tt::AddonKind> choices = lots.addonChoices(id, s);
                    if (!choices.empty()) {
                        lots.forceAddon(id, s, choices[s % std::min<size_t>(choices.size(), 2)], c.addons);
                    }
                }
            }
            if (g_civicBump) { // Test: eine Stufe hoch, Anbauten vorher/nachher zählen
                const tt::Lot* l = lots.lot(id);
                if (l && l->civicLevel < tt::kCivicMaxLevel) {
                    const int level = l->civicLevel;
                    const size_t before = l->addons.size();
                    const size_t slotsBefore = l->layout.gardenSlots.size();
                    lots.setCivicLevel(id, level + 1, roads);
                    l = lots.lot(id);
                    std::printf("[TinyTown] Stufe %d->%d: Anbauten %zu -> %zu (Plaetze %zu -> %zu)\n", level, level + 1,
                                before, l->addons.size(), slotsBefore, l->layout.gardenSlots.size());
                }
            }
        }
        // Test: Leitungen auf Straßen legen
        if (g_lineAll != 0) {
            std::vector<uint32_t> ids;
            for (const auto& [eid, e] : roads.edges()) {
                ids.push_back(eid);
            }
            for (uint32_t eid : ids) {
                roads.setUtilities(eid, static_cast<uint8_t>(roads.edge(eid)->utilities | g_lineAll));
            }
        }
        for (const TestLine& l : g_testLines) {
            if (const uint32_t eid = roads.edgeAt(l.at)) {
                roads.setUtilities(eid, static_cast<uint8_t>(roads.edge(eid)->utilities | l.bits));
            } else {
                std::fprintf(stderr, "[TinyTown] --line: keine Straße bei (%.1f, %.1f)\n", l.at.x, l.at.y);
            }
        }
        if (!g_testLots.empty() || !g_testCurveLots.empty()) { // Test: Aufteilung der Grundstücke ausgeben
            for (const auto& [id, l] : lots.lots()) {
                std::fprintf(stderr, "lot %u: stil %d, umriss %zu punkte, flaeche %.0f, haeuser %zu, bloecke %zu\n", id,
                             l.cityStyle, l.outline.size(), std::abs(tt::signedArea(l.outline)), l.layout.houses.size(),
                             l.layout.blocks.size());
                for (const auto& b : l.layout.blocks) {
                    std::fprintf(stderr, "  block %zu punkte, %d geschosse, laden %d, ecke %d\n", b.outline.size(), b.floors,
                                 b.shop ? 1 : 0, b.corner ? 1 : 0);
                }
            }
        }
        for (const glm::vec4& c : g_testCircles) { // Test: Kreis-Werkzeug
            const bool ok = tools.buildCircle(static_cast<tt::CircleKind>(static_cast<int>(c.x)), glm::vec2(c.y, c.z), c.w);
            std::fprintf(stderr, "circle %d bei %.1f %.1f r %.1f: %s\n", static_cast<int>(c.x), c.y, c.z, c.w,
                         ok ? "ok" : "abgelehnt");
        }
        for (const glm::vec4& d : g_testRoadDrags) { // Test: Straße anfassen und ziehen
            const bool ok = tools.debugRoadDrag(glm::vec2(d.x, d.y), glm::vec2(d.z, d.w));
            std::fprintf(stderr, "roaddrag %.1f %.1f -> %.1f %.1f: %s\n", d.x, d.y, d.z, d.w, ok ? "ok" : "abgelehnt");
        }
        if (g_selectDemo) {
            // Für Screenshots: das Haus, das dem Kameraziel am nächsten ist, auswählen
            const glm::vec2 target(g_view[0], g_view[1]);
            const tt::LotCollection::HouseHit* best = nullptr;
            for (const auto& h : lots.houseHits()) {
                if (g_selectBlock && !tt::LotCollection::isBlock(h.house)) {
                    continue;
                }
                if (!best || glm::distance(h.center, target) < glm::distance(best->center, target)) {
                    best = &h;
                }
            }
            if (best) {
                tools.select({best->lot, best->house});
                std::fprintf(stderr, "Ausgewählt: Grundstück %u, %s %u (%s, %d Geschosse) bei %.1f %.1f\n", best->lot,
                             tt::LotCollection::isBlock(best->house) ? "Block" : "Haus",
                             tt::LotCollection::isBlock(best->house) ? tt::LotCollection::blockIndex(best->house)
                                                                     : best->house,
                             tt::buildingTypeName(best->type), best->floors, best->center.x, best->center.y);
            }
        }
        if (const auto sel = tools.selected(); sel && (g_selFloors != 0 || g_selUpgrade >= 0 || g_selRuin)) {
            // Test: Ausbau am ausgewählten Haus bzw. Block (wie Knöpfe im Hausfenster)
            if (g_selUpgrade >= 0) {
                const bool ok = lots.upgradeTo(sel->lot, sel->house, static_cast<tt::BuildingType>(g_selUpgrade));
                std::fprintf(stderr, "Ausbauen zu %s: %s\n",
                             tt::buildingTypeName(static_cast<tt::BuildingType>(g_selUpgrade)), ok ? "ok" : "geht nicht");
            }
            for (int k = 0; k < std::abs(g_selFloors); ++k) {
                const bool ok = lots.changeFloors(sel->lot, sel->house, g_selFloors > 0 ? 1 : -1);
                if (!ok) {
                    std::fprintf(stderr, "Geschosse: Grenze erreicht\n");
                    break;
                }
            }
            if (g_selRuin) {
                std::fprintf(stderr, "Abbrennen: %s\n", lots.setRuin(sel->lot, sel->house, true) ? "ok" : "geht nicht");
            }
            if (const auto h = lots.houseAt(sel->lot, sel->house)) {
                std::fprintf(stderr, "Jetzt: %s, %d Geschosse, Laden %s\n", tt::buildingTypeName(h->type), h->floors,
                             lots.isShop(sel->lot, sel->house) ? "ja" : "nein");
            }
        }
        if (g_housePage >= 0) {
            ui.requestHousePage(g_housePage);
        }
        if (const auto sel = tools.selected(); sel && !g_testShapes.empty()) {
            if (const std::optional<tt::HouseShape> s = lots.currentShape(sel->lot, sel->house)) {
                std::fprintf(stderr, "Form Haus: Mitte %.1f %.1f, Achse x %.2f %.2f, halbe Größe %.1f %.1f\n", s->center.x,
                             s->center.y, s->axisX.x, s->axisX.y, s->halfSize.x, s->halfSize.y);
            }
            // Test: ausgewähltes Haus mit Kästen und Blöcken formen (lokale Meter), --blockedit als stehende Vorschau
            for (const TestShape& s : g_testShapes) {
                const std::optional<tt::HouseShape> shape = lots.currentShape(sel->lot, sel->house);
                if (!shape) {
                    break;
                }
                if (s.kind == 0) {
                    const tt::ShapeEdit r = lots.applyShape(sel->lot, sel->house, tt::shapeWorld(*shape, s.a),
                                                            tt::shapeWorld(*shape, s.b), s.cut);
                    std::fprintf(stderr, "Form %s: %s (%zu Flügel)\n", s.cut ? "wegschneiden" : "anbauen",
                                 r.ok ? "ok" : r.problem.c_str(), r.ok ? r.shape.wings.size() : size_t{0});
                    continue;
                }
                std::array<glm::vec2, 4> corners{};
                for (size_t i = 0; i < 4; ++i) {
                    corners[i] = tt::shapeWorld(*shape, s.q[i]);
                }
                if (s.kind == 2) {
                    tools.debugBlock(corners, s.floors, s.sel, s.hover);
                    std::fprintf(stderr, "Vorschau Block: anbauen %s, wegschneiden %s\n",
                                 tools.blockProblem(false).empty() ? "ok" : tools.blockProblem(false).c_str(),
                                 tools.blockProblem(true).empty() ? "ok" : tools.blockProblem(true).c_str());
                    continue;
                }
                const tt::ShapeEdit r = lots.applyBlock(sel->lot, sel->house, corners, s.floors, s.cut);
                std::fprintf(stderr, "Form Block %s: %s (%zu Flügel, %zu Blöcke, %zu Schnitte)\n",
                             s.cut ? "wegschneiden" : "anbauen", r.ok ? "ok" : r.problem.c_str(),
                             r.ok ? r.shape.wings.size() : size_t{0}, r.ok ? r.shape.blocks.size() : size_t{0},
                             r.ok ? r.shape.cuts.size() : size_t{0});
            }
        }
        if (const auto sel = tools.selected(); sel && !g_testWings.empty()) {
            for (const TestWing& w : g_testWings) {
                const std::optional<tt::HouseShape> shape = lots.currentShape(sel->lot, sel->house);
                if (!shape) {
                    break;
                }
                tools.selectWingAt(tt::shapeWorld(*shape, w.p));
                const std::optional<size_t> wing = tools.selectedWing();
                if (!wing) {
                    std::fprintf(stderr, "Form Flügel: keiner bei (%.1f, %.1f)\n", w.p.x, w.p.y);
                    continue;
                }
                const bool ok = w.delta == 0 || lots.changeWingFloors(sel->lot, sel->house, *wing, w.delta);
                std::fprintf(stderr, "Form Flügel %zu: %s, jetzt %d Geschosse\n", *wing + 1, ok ? "ok" : "geht nicht",
                             lots.floorsOfWing(sel->lot, sel->house, *wing));
            }
        }
        if (g_blockSpawn && tools.selected()) {
            tools.spawnBlock(); // wie der Knopf "Neuer Block"
            std::fprintf(stderr, "Vorschau Block (neu, %s): anbauen %s, wegschneiden %s\n",
                         tools.hasBlock() ? "da" : "fehlt",
                         tools.blockProblem(false).empty() ? "ok" : tools.blockProblem(false).c_str(),
                         tools.blockProblem(true).empty() ? "ok" : tools.blockProblem(true).c_str());
        }
        if (const auto sel = tools.selected(); sel && g_facadeTest) {
            const std::optional<tt::LotLayout::House> house = lots.houseAt(sel->lot, sel->house);
            const tt::FacadeReport* rep = lots.facadeOf(sel->lot, sel->house);
            if (house && rep) {
                // vorne: die Fenster im obersten Geschoss (Kopien, jede Änderung baut neu)
                std::vector<tt::FacadeOpening> fronts;
                for (const tt::FacadeOpening& o : rep->openings) {
                    if (glm::dot(o.window.normal, -house->axisY) > 0.9f && o.window.kind != tt::OpeningKind::Door) {
                        fronts.push_back(o);
                    }
                }
                std::sort(fronts.begin(), fronts.end(), [&](const tt::FacadeOpening& a, const tt::FacadeOpening& b) {
                    return a.window.y != b.window.y ? a.window.y > b.window.y
                                                    : glm::dot(a.window.pos, house->axisX) < glm::dot(b.window.pos, house->axisX);
                });
                if (fronts.size() >= 2) {
                    tt::FacadeWindow big = fronts[0].window;
                    big.kind = tt::OpeningKind::Arch;
                    big.scale = glm::vec2(1.3f, 1.25f);
                    big.shutters = true;
                    const int changed = lots.setWindow(sel->lot, sel->house, fronts[0], big);
                    const auto t0 = std::chrono::steady_clock::now();
                    const bool removed = lots.removeWindow(sel->lot, sel->house, fronts[1]);
                    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    std::fprintf(stderr, "Fenster vorne: Bogenfenster %s, entfernt %s (neu bauen %.1f ms)\n",
                                 changed >= 0 ? "ok" : "geht nicht", removed ? "ok" : "geht nicht", ms);
                }
                rep = lots.facadeOf(sel->lot, sel->house);
                for (const tt::FacadeWall& wall : rep ? rep->walls : std::vector<tt::FacadeWall>{}) {
                    if (glm::dot(wall.normal, house->axisX) < 0.9f) {
                        continue;
                    }
                    const float len = glm::distance(wall.a, wall.b);
                    const glm::vec2 dir = (wall.b - wall.a) / len;
                    tt::FacadeWindow w;
                    w.normal = wall.normal;
                    w.pos = wall.a + dir * (len * 0.3f);
                    w.y = 3.9f;
                    w.balcony = true;
                    w.flowerbox = true;
                    tt::FacadeWindow door;
                    door.normal = wall.normal;
                    door.pos = wall.a + dir * (len * 0.72f);
                    door.kind = tt::OpeningKind::Door;
                    const int a = lots.addWindow(sel->lot, sel->house, w);
                    const int d = lots.addWindow(sel->lot, sel->house, door);
                    std::fprintf(stderr, "Fenster rechts: neues %s, Tür %s\n", a >= 0 ? "ok" : "geht nicht",
                                 d >= 0 ? "ok" : "geht nicht");
                    break;
                }
            }
        }
        if (const auto sel = tools.selected(); sel && (g_windowSel || g_windowAdd)) {
            if (const tt::FacadeReport* rep = lots.facadeOf(sel->lot, sel->house)) {
                for (size_t i = 0; i < rep->walls.size(); ++i) {
                    const tt::FacadeWall& w = rep->walls[i];
                    std::fprintf(stderr, "Fenster Wand %zu: Länge %.1f, außen %.2f %.2f, Höhe %.1f\n", i,
                                 glm::distance(w.a, w.b), w.normal.x, w.normal.y, w.top);
                }
                for (size_t i = 0; i < rep->openings.size(); ++i) {
                    const tt::FacadeOpening& o = rep->openings[i];
                    std::fprintf(stderr, "Fenster %zu: Art %d, außen %.2f %.2f, Höhe %.1f, eigenes %d\n", i,
                                 static_cast<int>(o.window.kind), o.window.normal.x, o.window.normal.y, o.window.y, o.edited);
                }
            }
            if (g_windowSel) {
                tools.debugWindow(g_windowSel->x, g_windowSel->y);
            }
            if (g_windowAdd) {
                tools.debugAddGhost(static_cast<tt::OpeningKind>(std::clamp(g_windowAdd->kind, 0, 3)), g_windowAdd->wall,
                                    g_windowAdd->along, g_windowAdd->height);
            }
        }
        if (tools.selected() && !g_decoTests.empty()) {
            for (const TestDeco& d : g_decoTests) {
                tools.debugDeco(static_cast<tt::BuildTools::DecoTool>(std::clamp(d.tool, 0, 4)), d.wall, d.along, d.height,
                                d.apply, d.height2);
            }
            const tt::FacadeEdits* e = lots.facadeEdits(tools.selected()->lot, tools.selected()->house);
            std::fprintf(stderr, "Deko: %zu Teile, %zu radierte Stellen\n", e ? e->deco.size() : size_t{0},
                         e ? e->erased.size() : size_t{0});
        }
        if (const auto sel = tools.selected(); sel && (g_roofTest || !g_roofItems.empty() || g_roofSel >= -1)) {
            const auto t0 = std::chrono::steady_clock::now();
            if (g_roofTest) {
                lots.setRoofSettings(sel->lot, sel->house, -1, *g_roofTest);
            }
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            const std::optional<tt::LotLayout::House> house = lots.houseAt(sel->lot, sel->house);
            for (const TestRoofItem& it : g_roofItems) {
                if (!house) {
                    break;
                }
                const glm::vec2 at = house->center + house->axisX * (it.f.x * house->halfSize.x) +
                                     house->axisY * (it.f.y * house->halfSize.y);
                tools.debugRoof(-1, static_cast<tt::RoofItemKind>(std::clamp(it.kind, 0, 2)), at, it.apply);
            }
            if (g_roofItems.empty() || g_roofSel >= 0) {
                tools.debugRoof(g_roofSel, std::nullopt, glm::vec2(0.0f), false);
            }
            if (const tt::FacadeReport* rep = lots.facadeOf(sel->lot, sel->house)) {
                std::fprintf(stderr, "Dach: %zu Flächen, %zu Aufbauten (Dach neu bauen %.1f ms)\n", rep->roofFaces.size(),
                             rep->roofItems.size(), ms);
                for (size_t i = 0; i < rep->roofItems.size(); ++i) {
                    const tt::RoofItemInfo& r = rep->roofItems[i];
                    std::fprintf(stderr, "Dach Aufbau %zu: Art %d bei %.1f %.1f %.1f, eigener %d\n", i, static_cast<int>(r.kind),
                                 r.pos.x, r.pos.y, r.pos.z, r.edited);
                }
            }
        }
        lots.retrace(); // Terrassen der schon vorhandenen Grundstücke aus dem Gelände
        // Grundstücke ans Gelände melden: darunter keine Straßenböschung, Boden nie über der Platte
        auto syncCovers = [&]() {
            std::vector<tt::Terrain::Cover> covers;
            for (const auto& [id, lot] : lots.lots()) {
                tt::Terrain::Cover c;
                c.outline = lot.outline;
                c.axis = lot.terraces.axis;
                c.cuts = lot.terraces.cuts;
                c.levels = lot.terraces.levels;
                c.plateOffset = tt::LotCollection::kLotHeight;
                covers.push_back(std::move(c));
            }
            terrain.setCovers(std::move(covers));
        };
        syncCovers();
        if (!g_lotPreview.empty()) { // Test: Grundstück wird gerade gezeichnet (nach den Test-Straßen, damit es einrastet)
            tools.debugLotPreview(g_lotPreview, g_lotPreviewCurve);
            if (g_lotSweep.x > 0.0f && g_lotSweep.y > 0.0f) {
                tools.debugLotSweep(g_lotSweep.x, g_lotSweep.y);
            }
        }
        tt::levelUnderBuildings(terrain, roads, lots, 3.0f);
        roads.updateHeights(&terrain); // Rampen und Brücken
        terrain.setCorridors(roads.corridors());
        terrain.takeDirtyChunks();
        // Gelände-Meshes: feste Plätze (Chunks à 64 m) rund um die Kamera, die beim Bewegen neu
        // belegt werden. Jeder Platz hat ein Boden- und ein Wasser-Mesh.
        constexpr int kViewChunks = 5; // Radius in Chunks (320 m)
        struct TerrainSlot {
            tt::MeshHandle ground;
            tt::MeshHandle water;
            tt::Terrain::ChunkKey key;
            bool used = false;
        };
        std::vector<TerrainSlot> terrainSlots;
        std::unordered_map<int64_t, size_t> terrainSlotOf; // Chunk -> Platz
        auto chunkId = [](tt::Terrain::ChunkKey k) { return (static_cast<int64_t>(k.x) << 32) ^ static_cast<uint32_t>(k.z); };
        for (int i = 0; i < (2 * kViewChunks + 1) * (2 * kViewChunks + 1); ++i) {
            terrainSlots.push_back({renderer.createMesh({}), renderer.createMesh({}), {}, false});
        }
        // Lädt fehlende Chunks um die Kamera (nächste zuerst), höchstens budget Stück; geänderte sofort
        uint32_t terrainSlotGen = 0; // zählt jede Änderung der geladenen Chunks (für die Fern-Landschaft)
        // Liefert, wie viele Chunks in Reichweite noch fehlen
        auto streamTerrain = [&](glm::vec2 focus, double budgetMs) -> int { // budgetMs: Rechenzeit je Aufruf (mind. 1 Chunk)
            const auto streamStart = std::chrono::steady_clock::now();
            int built = 0;
            for (const tt::Terrain::ChunkKey& k : terrain.takeDirtyChunks()) {
                auto it = terrainSlotOf.find(chunkId(k));
                if (it != terrainSlotOf.end()) {
                    const tt::Terrain::ChunkMesh cm = terrain.buildChunk(k);
                    renderer.updateMesh(terrainSlots[it->second].ground, cm.ground);
                    renderer.updateMesh(terrainSlots[it->second].water, cm.water);
                }
            }
            const tt::Terrain::ChunkKey c = tt::Terrain::chunkOf(focus);
            // Plätze außerhalb der Reichweite freigeben
            for (TerrainSlot& s : terrainSlots) {
                if (s.used && (std::abs(s.key.x - c.x) > kViewChunks || std::abs(s.key.z - c.z) > kViewChunks)) {
                    terrainSlotOf.erase(chunkId(s.key));
                    ++terrainSlotGen;
                    s.used = false;
                }
            }
            std::vector<tt::Terrain::ChunkKey> wanted;
            for (int dz = -kViewChunks; dz <= kViewChunks; ++dz) {
                for (int dx = -kViewChunks; dx <= kViewChunks; ++dx) {
                    const tt::Terrain::ChunkKey k{c.x + dx, c.z + dz};
                    if (!terrainSlotOf.count(chunkId(k))) {
                        wanted.push_back(k);
                    }
                }
            }
            std::sort(wanted.begin(), wanted.end(), [&](const tt::Terrain::ChunkKey& a, const tt::Terrain::ChunkKey& b) {
                return (a.x - c.x) * (a.x - c.x) + (a.z - c.z) * (a.z - c.z) < (b.x - c.x) * (b.x - c.x) + (b.z - c.z) * (b.z - c.z);
            });
            size_t free = 0;
            for (const tt::Terrain::ChunkKey& k : wanted) {
                if (built > 0 && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - streamStart).count() >= budgetMs) {
                    break;
                }
                ++built;
                while (free < terrainSlots.size() && terrainSlots[free].used) {
                    ++free;
                }
                if (free == terrainSlots.size()) {
                    break;
                }
                TerrainSlot& s = terrainSlots[free];
                const tt::Terrain::ChunkMesh cm = terrain.buildChunk(k);
                renderer.updateMesh(s.ground, cm.ground);
                renderer.updateMesh(s.water, cm.water);
                s.key = k;
                s.used = true;
                terrainSlotOf[chunkId(k)] = free;
                ++terrainSlotGen;
            }
            return static_cast<int>(wanted.size()) - built;
        };
        {
            const glm::vec3 t = cameraController.camera().target;
            streamTerrain(glm::vec2(t.x, t.z), 1e9); // Start: alles in Reichweite sofort
        }
        // Fern-Landschaft (weites Rauszoomen): grobes Gitter um die Detail-Chunks, wächst mit der Entfernung
        const tt::MeshHandle farGroundMesh = renderer.createMesh({});
        const tt::MeshHandle farWaterMesh = renderer.createMesh({});
        glm::vec2 farOrigin(1e9f);
        float farCell = 0.0f;
        uint32_t farSlotGen = ~0u;
        uint32_t farTerrainVersion = ~0u;
        double farBuildMs = 0.0; // Rechenzeit der letzten Fern-Landschaft (über alle Bilder verteilt)
        std::optional<tt::Terrain::FarJob> farJob;
        double farJobMs = 0.0;
        auto updateFar = [&](glm::vec2 focus, float distance, int missing, double budgetMs) {
            if (g_noFar) {
                return;
            }
            constexpr int kFarCells = 128;
            const float radius = tt::CameraController::viewRadius(distance);
            float cell = 8.0f;
            while (cell * static_cast<float>(kFarCells) < 2.0f * radius) {
                cell *= 2.0f;
            }
            const float snap = cell * 8.0f;
            const glm::vec2 origin = glm::floor(focus / snap) * snap + snap * 0.5f - glm::vec2(cell * kFarCells * 0.5f);
            const bool moved = origin != farOrigin || cell != farCell;
            // Neu, wenn das Gitter wandert, oder wenn neue Detail-Chunks fertig geladen sind (Loch anpassen)
            const bool settled = missing == 0 && (farSlotGen != terrainSlotGen || farTerrainVersion != terrain.version());
            if (moved || settled) {
                farOrigin = origin;
                farCell = cell;
                farSlotGen = terrainSlotGen;
                farTerrainVersion = terrain.version();
                const auto t0 = std::chrono::steady_clock::now();
                farJob = terrain.startFar(origin, cell, kFarCells, [&](tt::Terrain::ChunkKey k) {
                    return terrainSlotOf.count(chunkId(k)) != 0;
                });
                farJobMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            }
            if (!farJob) {
                return;
            }
            // In Häppchen rechnen; die alte Fern-Landschaft bleibt so lange sichtbar
            const auto t0 = std::chrono::steady_clock::now();
            const bool done = terrain.stepFar(*farJob, budgetMs);
            if (done) {
                const tt::Terrain::ChunkMesh fm = terrain.finishFar(*farJob);
                renderer.updateMesh(farGroundMesh, fm.ground);
                renderer.updateMesh(farWaterMesh, fm.water);
                farJob.reset();
            }
            farJobMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (done) {
                farBuildMs = farJobMs;
            }
        };
        {
            const glm::vec3 t = cameraController.camera().target;
            updateFar(glm::vec2(t.x, t.z), cameraController.distance(), 0, 1e9);
        }
        uint32_t terrainLevelFor = 0; // für welchen Stand von Straßen/Grundstücken schon eingeebnet wurde
        uint32_t roadHeightsFor = terrain.version();
        const tt::MeshHandle roadMesh = renderer.createMesh(roads.mesh());
        const tt::MeshHandle lotMesh = renderer.createMesh(lots.mesh());
        const tt::MeshHandle previewMesh = renderer.createMesh({});
        // Brücken über Flüsse (aus den Straßen, die Wasser kreuzen)
        std::vector<tt::RoadNetwork::Lamp> bridgeLamps;
        const tt::MeshHandle bridgeMesh = renderer.createMesh({});
        tt::MeshData bridgeMeshData; // für die Kollision im Ego-Modus
        tt::MeshData utilityMeshData;
        auto refreshBridges = [&] {
            tt::BridgeGeometry g = tt::buildBridges(roads, terrain);
            renderer.updateMesh(bridgeMesh, g.mesh);
            bridgeMeshData = std::move(g.mesh);
            bridgeLamps = std::move(g.lamps);
        };
        refreshBridges();
        uint32_t roadVersion = roads.version();
        uint32_t lotVersion = lots.version();
        uint32_t natureVersion = 0;

        std::vector<tt::SceneObject> scene(4);
        scene[0].mesh = terrainSlots[0].ground;
        scene[0].color = glm::vec3(1.0f); // Farben (Wiese, Fels) stehen in den Ecken
        scene[1].mesh = lotMesh;
        scene[2].mesh = roadMesh;
        scene[3].mesh = previewMesh;
        for (size_t i = 0; i < terrainSlots.size(); ++i) { // weitere Gelände-Chunks und alle Wasserflächen
            tt::SceneObject chunk;
            chunk.color = glm::vec3(1.0f);
            if (i > 0) {
                chunk.mesh = terrainSlots[i].ground;
                scene.push_back(chunk);
            }
            chunk.mesh = terrainSlots[i].water;
            scene.push_back(chunk);
        }
        {
            tt::SceneObject bridges;
            bridges.mesh = bridgeMesh;
            bridges.color = glm::vec3(1.0f);
            scene.push_back(bridges);
            bridges.mesh = farGroundMesh; // Fern-Landschaft
            scene.push_back(bridges);
            bridges.mesh = farWaterMesh;
            scene.push_back(bridges);
        }
        // Durchsichtiger Kasten beim Formen eines Hauses (eigener Durchgang nach allem Festen)
        const tt::MeshHandle ghostMesh = renderer.createMesh({});
        {
            tt::SceneObject ghost;
            ghost.mesh = ghostMesh;
            ghost.color = glm::vec3(1.0f);
            ghost.ghost = true;
            scene.push_back(ghost);
        }
        // Bauanimation: Gerüst (Mesh je Bild neu) und Staub (Partikel)
        tt::Construction construction;
        construction.setFreeze(g_buildFreeze);
        const tt::MeshHandle scaffoldMesh = renderer.createMesh({});
        {
            tt::SceneObject scaffold;
            scaffold.mesh = scaffoldMesh;
            scaffold.color = glm::vec3(1.0f);
            scene.push_back(scaffold);
        }
        const tt::InstanceHandle dustInstances = renderer.createInstances({});
        bool constructionShown = false;
        std::vector<glm::vec4> buildSites;
        // Bodenhöhe um die Kamera für Schneewehen (neu, wenn die Kamera weit wandert oder sich etwas ändert)
        std::vector<float> groundMap(static_cast<size_t>(tt::kGroundSide) * tt::kGroundSide, 0.0f);
        glm::vec4 groundInfo(0.0f);
        glm::ivec2 groundCenter(1 << 30);
        uint32_t groundLotVersion = ~0u;
        uint32_t groundTerrainVersion = ~0u;
        const auto updateGround = [&](glm::vec2 target) {
            constexpr float kCellSize = 2.0f;
            constexpr float kSnap = 32.0f; // erst nach 32 m Kamerafahrt neu
            const glm::ivec2 center(static_cast<int>(std::floor(target.x / kSnap)),
                                    static_cast<int>(std::floor(target.y / kSnap)));
            if (center == groundCenter && lots.version() == groundLotVersion && terrain.version() == groundTerrainVersion) {
                return;
            }
            groundCenter = center;
            groundLotVersion = lots.version();
            groundTerrainVersion = terrain.version();
            const int n = static_cast<int>(tt::kGroundSide);
            const glm::vec2 origin = (glm::vec2(center) + 0.5f) * kSnap - glm::vec2(static_cast<float>(n) * kCellSize * 0.5f);
            for (int z = 0; z < n; ++z) {
                for (int x = 0; x < n; ++x) {
                    const glm::vec2 p = origin + (glm::vec2(static_cast<float>(x), static_cast<float>(z)) + 0.5f) * kCellSize;
                    groundMap[static_cast<size_t>(z * n + x)] = terrain.heightAt(p);
                }
            }
            // Grundstücke: Bodenplatte (Terrassen-Stufe) statt Gelände
            for (const auto& [id, lot] : lots.lots()) {
                if (lot.outline.size() < 3) {
                    continue;
                }
                glm::vec2 lo(1e9f);
                glm::vec2 hi(-1e9f);
                for (glm::vec2 q : lot.outline) {
                    lo = glm::min(lo, q);
                    hi = glm::max(hi, q);
                }
                const glm::ivec2 a = glm::max(glm::ivec2(glm::floor((lo - origin) / kCellSize)), glm::ivec2(0));
                const glm::ivec2 b = glm::min(glm::ivec2(glm::floor((hi - origin) / kCellSize)), glm::ivec2(n - 1));
                for (int z = a.y; z <= b.y; ++z) {
                    for (int x = a.x; x <= b.x; ++x) {
                        const glm::vec2 p = origin + (glm::vec2(static_cast<float>(x), static_cast<float>(z)) + 0.5f) * kCellSize;
                        if (tt::pointInPolygon(lot.outline, p)) {
                            groundMap[static_cast<size_t>(z * n + x)] = tt::LotCollection::plateHeight(lot, p);
                        }
                    }
                }
            }
            groundInfo = glm::vec4(origin.x, origin.y, kCellSize, static_cast<float>(n));
        };

        // Stil-Test-Häuser
        tt::MeshData styleBody;
        std::vector<tt::PiecePlacement> stylePieces;
        if (styleTest) {
            buildStyleTest(kit, styleBody, stylePieces);
        }
        const tt::MeshHandle styleMesh = renderer.createMesh(styleBody);
        scene.push_back({});
        scene.back().mesh = styleMesh;

        // Kit-Bauteile: ein Mesh und eine Instanzliste pro Bauteil (ein Zeichenaufruf je Bauteil)
        std::vector<tt::MeshHandle> pieceMeshes;
        std::vector<tt::InstanceHandle> pieceInstances;
        auto syncKitMeshes = [&] {
            const auto& kitPieces = kit.pieces();
            for (size_t i = 0; i < kitPieces.size(); ++i) {
                if (i < pieceMeshes.size()) {
                    renderer.updateMesh(pieceMeshes[i], kit.buildMesh(kitPieces[i]));
                } else {
                    pieceMeshes.push_back(renderer.createMesh(kit.buildMesh(kitPieces[i])));
                    pieceInstances.push_back(renderer.createInstances({}));
                    tt::SceneObject obj;
                    obj.mesh = pieceMeshes.back();
                    obj.instances = pieceInstances.back();
                    scene.push_back(obj);
                }
            }
        };
        // Innenraum hinter dem Glas eines Bauteils (für den Fenster-Shader):
        // x = wie weit der Raumboden unter dem Bauteil-Ursprung liegt, y = halbe Glasbreite
        // Versorgung (Strom, Wasser, Müll): wer Strom hat, bestimmt die Lichter (siehe uploadPieces)
        tt::Utilities utilities;
        // Stadtwerte: Einwohner, Geld, Zufriedenheit (Karten, Wachsen, dunkle leere Häuser, Leute an Türen)
        tt::CityStats cityStats;
        tt::Weather weather;          // Winterwetter (klar, Schnee, Nebel, Sturm)
        float weatherOutside = 1.0f;  // wie viele Leute bei diesem Wetter draußen sind
        // Stadtteile: Umriss, Name, Regeln (wirken auf die Stadtwerte; Verkehr fragt rulesAt)
        tt::Districts districts;
        cityStats.setDistricts(&districts);
        cityStats.setMoney(tt::kStartBudget + g_startMoney);
        cityStats.setSandbox(g_sandbox);
        cityStats.setMoveRate(g_moveRate);
        uint32_t vacancyFor = 0;
        utilities.setGarbageRate(g_garbageRate);
        tt::Transit transit; // Nahverkehr: Haltestellen, Linien, Linienbusse
        tt::Railway railway; // Eisenbahn: Gleise, Bahnhöfe, Züge, Bahnübergänge
        tt::Trade trade;     // Anschlüsse an Nachbarstädte: Waren, Pendler, Touristen
        cityStats.setTrade(&trade);
        railway.setTerrain(&terrain);
        const tt::MeshHandle railMesh = renderer.createMesh({});
        {
            tt::SceneObject obj;
            obj.mesh = railMesh;
            obj.color = glm::vec3(1.0f);
            scene.push_back(obj);
        }
        uint32_t railMeshFor = 0;
        const tt::MeshHandle jamMesh = renderer.createMesh({}); // Stau-Karte: Spuren eingefärbt
        {
            tt::SceneObject obj;
            obj.mesh = jamMesh;
            obj.color = glm::vec3(1.0f);
            scene.push_back(obj);
        }
        float jamMeshTimer = 0.0f;
        bool jamMeshShown = false;
        const tt::MeshHandle transitMesh = renderer.createMesh({});
        {
            tt::SceneObject obj;
            obj.mesh = transitMesh;
            obj.color = glm::vec3(1.0f);
            scene.push_back(obj);
        }
        uint32_t transitMeshFor = 0;
        const tt::MeshHandle utilityMesh = renderer.createMesh({});
        {
            tt::SceneObject obj;
            obj.mesh = utilityMesh;
            obj.color = glm::vec3(1.0f);
            scene.push_back(obj);
        }
        uint32_t utilityMeshFor = 0;
        uint32_t utilityStatusFor = 0;
        auto roomParams = [&](size_t pieceIndex) {
            const auto& kitPieces = kit.pieces();
            if (pieceIndex >= kitPieces.size()) {
                return glm::vec2(0.0f);
            }
            const std::string& name = kitPieces[pieceIndex].name;
            if (name == "window_tall" || name == "window_arch") return glm::vec2(0.95f, 0.5f);
            if (name == "window_small") return glm::vec2(0.7f, 0.4f);
            if (name == "shopfront") return glm::vec2(0.0f, 1.2f);
            if (name == "door_main") return glm::vec2(0.0f, 0.55f);
            return glm::vec2(0.0f);
        };
        // Lampen: Lichtquellen (Lichtkegel im Shader) und Leuchtsterne (additive Billboards)
        std::vector<tt::PointLight> lampLights;  // volle Helligkeit; pro Frame mit Tageszeit skaliert
        std::vector<tt::PointLight> frameLights;
        std::vector<tt::InstanceData> glowData;
        tt::MeshData glowQuad;
        {
            const glm::vec3 n(0, 0, 1);
            const glm::vec3 c(1.0f);
            glowQuad.vertices = {{{-1, -1, 0}, n, c, 0.0f}, {{1, -1, 0}, n, c, 0.0f},
                                 {{1, 1, 0}, n, c, 0.0f},   {{-1, 1, 0}, n, c, 0.0f}};
            glowQuad.indices = {0, 1, 2, 0, 2, 3};
        }
        const tt::MeshHandle glowMesh = renderer.createMesh(glowQuad);
        const tt::InstanceHandle glowInstances = renderer.createInstances({});

        // Winter: fallender Schnee (feste Zufallswerte je Flocke, Bewegung rechnet der Shader)
        tt::InstanceHandle snowInstances = tt::kDefaultInstances;
        {
            std::vector<tt::InstanceData> flakes(kSnowflakes);
            uint32_t r = 2463534242u;
            auto next = [&r] {
                r ^= r << 13;
                r ^= r >> 17;
                r ^= r << 5;
                return static_cast<float>(r & 0xFFFFFF) / 16777215.0f;
            };
            for (tt::InstanceData& f : flakes) {
                f.color = glm::vec4(next(), next(), next(), next());
            }
            snowInstances = renderer.createInstances(flakes);
        }
        // Rauch aus den Schornsteinen (wird mit den Bauteilen neu aufgebaut)
        const tt::InstanceHandle smokeInstances = renderer.createInstances({});
        std::vector<tt::InstanceData> smokeData;

        // Bauteil-Instanzen wie zuletzt gezeichnet (Kollision im Ego-Modus)
        std::vector<std::vector<tt::InstanceData>> walkPieces;
        uint32_t walkPiecesVersion = 0;
        auto uploadPieces = [&] {
            std::vector<std::vector<tt::InstanceData>> perPiece(pieceMeshes.size());
            lampLights.clear();
            glowData.clear();
            smokeData.clear();
            const int chimneyIndex = kit.pieceIndex("chimney");
            auto addSmoke = [&](const glm::mat4& chimney) {
                const glm::vec3 top = glm::vec3(chimney * glm::vec4(0.0f, kChimneySmokeHeight, 0.0f, 1.0f));
                const float h = std::fmod(std::abs(top.x * 12.9898f + top.z * 78.233f), 1.0f);
                if (h > 0.78f) {
                    return; // nicht in jedem Haus wird gerade geheizt
                }
                for (int k = 0; k < kSmokePuffs; ++k) {
                    const float phase = (static_cast<float>(k) + h * 0.7f) / static_cast<float>(kSmokePuffs);
                    const float rnd = std::fmod(h * 37.0f + static_cast<float>(k) * 0.618f, 1.0f);
                    smokeData.push_back({glm::translate(glm::mat4(1.0f), top),
                                         glm::vec4(phase, rnd, 0.7f + 0.3f * h, 0.0f)});
                }
            };
            auto addLamp = [&](glm::vec2 pos, float baseY) {
                const glm::vec3 p(pos.x, baseY + kLampLightHeight, pos.y);
                lampLights.push_back({p, 12.0f, kLampColor, 22.0f});
                const float seed = std::fmod(std::abs(pos.x * 0.731f + pos.y * 1.37f), 1.0f);
                glowData.push_back({glm::scale(glm::translate(glm::mat4(1.0f), p), glm::vec3(2.6f)),
                                    glm::vec4(kLampColor, seed)});
            };
            // Straßenlaternen (automatisch entlang der Straßen)
            const int lampIndex = kit.pieceIndex("street_lamp");
            std::vector<tt::RoadNetwork::Lamp> allLamps = roads.lamps();
            allLamps.insert(allLamps.end(), bridgeLamps.begin(), bridgeLamps.end()); // Brückenlaternen
            for (const tt::RoadNetwork::Lamp& lamp : allLamps) {
                const float baseY = std::max(lots.surfaceAt(lamp.position).value_or(0.0f), lamp.height);
                // Laternen leuchten nur an Straßen mit Strom (Palette + 1000 = Lampenglas aus)
                const bool lit = utilities.edgeSupplied(lamp.edge, tt::RoadNetwork::kUtilityPower);
                if (lampIndex >= 0 && static_cast<size_t>(lampIndex) < perPiece.size()) {
                    glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(lamp.position.x, baseY, lamp.position.y));
                    m = glm::rotate(m, std::atan2(lamp.facing.x, lamp.facing.y), glm::vec3(0, 1, 0));
                    perPiece[static_cast<size_t>(lampIndex)].push_back({m, glm::vec4(lit ? 0.0f : 1000.0f, 0.0f, 0.0f, 0.0f)});
                }
                if (lit) {
                    addLamp(lamp.position, baseY);
                }
            }
            // Häuser ohne Strom: Bauteile darin (Fenster, Lampen) bekommen Palette + 1000 -> bleiben dunkel
            struct DarkBox {
                glm::vec2 c, ax, ay, half;
                float y0, y1;
                float code; // Licht-Code (scene.vert): 1 ohne Strom, 2..12 bewohnt in Zehnteln, +20 ausgewählt
            };
            std::vector<DarkBox> darkBoxes;
            std::map<int64_t, std::vector<uint32_t>> darkGrid; // Zelle 24 m -> Häuser
            constexpr float kDarkCell = 24.0f;
            auto cellOf = [&](float x, float z) {
                return (static_cast<int64_t>(std::floor(x / kDarkCell)) << 32) ^
                       static_cast<int64_t>(static_cast<uint32_t>(static_cast<int32_t>(std::floor(z / kDarkCell))));
            };
            const std::optional<tt::BuildTools::HouseRef> selectedHouse = tools.selected();
            for (const tt::LotCollection::HouseHit& h : lots.houseHits()) { // alle Flügel/Blöcke einzeln
                // ohne Strom: dunkel; Wohnhaus: Licht nur in so vielen Zimmern, wie Leute wohnen
                if (h.ruin || !utilities.house(h.lot, h.house)) {
                    continue;
                }
                float code = 0.0f;
                if (!utilities.powered(h.lot, h.house)) {
                    code = 1.0f;
                } else if (const int level = cityStats.lightLevel(h.lot, h.house); level >= 0) {
                    const bool sel = selectedHouse && selectedHouse->lot == h.lot && selectedHouse->house == h.house;
                    code = 2.0f + static_cast<float>(level) + (sel ? 20.0f : 0.0f);
                }
                if (code == 0.0f) {
                    continue;
                }
                const auto idx = static_cast<uint32_t>(darkBoxes.size());
                darkBoxes.push_back({h.center, h.axisX, h.axisY, h.halfSize + glm::vec2(0.6f), h.baseY - 1.0f, h.topY + 1.5f, code});
                const float r = glm::length(h.halfSize) + 0.6f;
                for (float x = std::floor((h.center.x - r) / kDarkCell); x <= std::floor((h.center.x + r) / kDarkCell); x += 1.0f) {
                    for (float z = std::floor((h.center.y - r) / kDarkCell); z <= std::floor((h.center.y + r) / kDarkCell);
                         z += 1.0f) {
                        darkGrid[cellOf(x * kDarkCell + 1.0f, z * kDarkCell + 1.0f)].push_back(idx);
                    }
                }
            }
            auto isDark = [&](const glm::mat4& t) -> float {
                if (darkBoxes.empty()) {
                    return 0.0f;
                }
                const glm::vec3 p(t[3]);
                const auto it = darkGrid.find(cellOf(p.x, p.z));
                if (it == darkGrid.end()) {
                    return 0.0f;
                }
                for (uint32_t i : it->second) {
                    const DarkBox& b = darkBoxes[i];
                    const glm::vec2 d = glm::vec2(p.x, p.z) - b.c;
                    if (std::abs(glm::dot(d, b.ax)) <= b.half.x && std::abs(glm::dot(d, b.ay)) <= b.half.y && p.y >= b.y0 &&
                        p.y <= b.y1) {
                        return b.code;
                    }
                }
                return 0.0f;
            };
            auto add = [&](const std::vector<tt::PiecePlacement>& list) {
                for (const tt::PiecePlacement& p : list) {
                    if (p.piece >= 0 && static_cast<size_t>(p.piece) < perPiece.size()) {
                        const glm::vec2 room = roomParams(static_cast<size_t>(p.piece));
                        // Gemeinsamer Raum: in die leere 4. Matrix-Zeile und als negativer Wind (scene.vert)
                        glm::mat4 m = p.transform;
                        float code = 0.0f;
                        if (p.room.w > 0.5f && room.y > 0.0f) {
                            m[0][3] = p.room.x;
                            m[1][3] = p.room.y;
                            m[2][3] = p.room.z;
                            code = -p.room.w;
                        }
                        float lightCode = isDark(p.transform);
                        if (lightCode == 0.0f && p.piece == lampIndex) { // Laterne auf einem Grundstück ohne Strom
                            const uint32_t lot = lots.lotAt(glm::vec2(p.transform[3].x, p.transform[3].z));
                            lightCode = lot != 0 && !utilities.lotPowered(lot) ? 1.0f : 0.0f;
                        }
                        const float dark = lightCode * 1000.0f;
                        perPiece[static_cast<size_t>(p.piece)].push_back(
                            {m, glm::vec4(static_cast<float>(p.palette) + dark, room.x, room.y, code)});
                        if (p.piece == chimneyIndex) {
                            addSmoke(p.transform);
                        }
                    }
                }
            };
            add(lots.pieces());
            add(stylePieces);
            // Lichter der Garten-Anbauten (Flutlicht, Lichterketten, Lampen)
            for (const tt::AddonLight& l : lots.addonLights()) {
                if (const uint32_t lot = lots.lotAt(glm::vec2(l.position.x, l.position.z));
                    lot != 0 && !utilities.lotPowered(lot)) {
                    continue; // Grundstück ohne Strom: Lampen aus
                }
                if (l.intensity > 0.0f) {
                    lampLights.push_back({l.position, l.radius, l.color, l.intensity});
                }
                const float seed = std::fmod(std::abs(l.position.x * 0.731f + l.position.z * 1.37f), 1.0f);
                glowData.push_back({glm::scale(glm::translate(glm::mat4(1.0f), l.position), glm::vec3(l.glowSize)),
                                    glm::vec4(l.color, seed)});
            }
            // Von Hand gesetzte Bäume
            for (const tt::NatureItem& item : nature.items()) {
                const int index = kit.pieceIndex(item.piece);
                if (index < 0 || static_cast<size_t>(index) >= perPiece.size()) {
                    continue;
                }
                glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(item.position.x, item.height, item.position.y));
                m = glm::rotate(m, item.yaw, glm::vec3(0, 1, 0));
                m = glm::scale(m, glm::vec3(item.scale));
                perPiece[static_cast<size_t>(index)].push_back(
                    {m, glm::vec4(static_cast<float>(item.palette), 0.0f, 0.0f, 0.0f)});
                if (item.piece == "street_lamp") {
                    addLamp(item.position, item.height);
                }
            }
            for (size_t i = 0; i < perPiece.size(); ++i) {
                renderer.updateInstances(pieceInstances[i], perPiece[i]);
            }
            renderer.updateInstances(glowInstances, glowData);
            renderer.updateInstances(smokeInstances, smokeData);
            walkPieces = std::move(perPiece); // für die Kollision im Ego-Modus
            ++walkPiecesVersion;
        };
        syncKitMeshes();
        uploadPieces();

        // Straßenverkehr: je Fahrzeugmodell eine eigene Instanzliste (jedes Bild neu), Lichter als Leuchtsterne
        tt::Traffic traffic;
        traffic.rebuild(roads);
        traffic.updatePlaces(lots, roads);
        std::vector<tt::InstanceHandle> vehicleInstances;
        std::vector<std::vector<tt::InstanceData>> vehicleData(tt::vehicleModels().size());
        for (const tt::VehicleModel& vm : tt::vehicleModels()) {
            const char* name = vm.piece;
            vehicleInstances.push_back(renderer.createInstances({}));
            const int index = kit.pieceIndex(name);
            if (index >= 0 && static_cast<size_t>(index) < pieceMeshes.size()) {
                tt::SceneObject obj;
                obj.mesh = pieceMeshes[static_cast<size_t>(index)];
                obj.instances = vehicleInstances.back();
                scene.push_back(obj);
            } else {
                std::fprintf(stderr, "[TinyTown] Fahrzeugmodell fehlt im Kit: %s\n", name);
            }
        }
        // Autotüren (car_door_kit.py): je Modell und Seite Tür + dunkle Öffnung, nur bei offener Tür gezeichnet
        struct CarDoorParts {
            int piece[4] = {-1, -1, -1, -1};   // door_p, door_n, doorgap_p, doorgap_n
            tt::InstanceHandle inst[4]{};
            glm::vec3 hinge[2]{};              // Scharnier je Seite (Modellraum)
        };
        std::vector<CarDoorParts> carDoorParts(tt::vehicleModels().size());
        std::vector<std::vector<tt::InstanceData>> carDoorData(tt::vehicleModels().size() * 4);
        for (size_t m = 0; m < tt::vehicleModels().size(); ++m) {
            static const char* kSuffix[4] = {"_door_p", "_door_n", "_doorgap_p", "_doorgap_n"};
            for (int k = 0; k < 4; ++k) {
                const int index = kit.pieceIndex(std::string(tt::vehicleModels()[m].piece) + kSuffix[k]);
                if (index < 0 || static_cast<size_t>(index) >= pieceMeshes.size()) {
                    continue;
                }
                carDoorParts[m].piece[k] = index;
                carDoorParts[m].inst[k] = renderer.createInstances({});
                tt::SceneObject obj;
                obj.mesh = pieceMeshes[static_cast<size_t>(index)];
                obj.instances = carDoorParts[m].inst[k];
                scene.push_back(obj);
                if (k < 2) {
                    const tt::KitPiece& kp = kit.pieces()[static_cast<size_t>(index)];
                    carDoorParts[m].hinge[k] = glm::vec3(k == 0 ? kp.boundsMax.x : kp.boundsMin.x, 0.0f, kp.boundsMax.z);
                }
            }
        }
        // Schiebetüren von Bus, Straßenbahn und Personenwagen (transit_kit.py): je Seite Öffnung + zwei Flügel
        struct TransitDoorParts {
            tt::InstanceHandle inst[6]{}; // gap_p, a_p, b_p, gap_n, a_n, b_n
            bool has[6] = {false, false, false, false, false, false};
            float slide = 0.5f;           // Schiebeweg eines Flügels (m)
        };
        std::vector<TransitDoorParts> transitDoorParts(tt::vehicleModels().size());
        std::vector<std::vector<tt::InstanceData>> transitDoorData(tt::vehicleModels().size() * 6);
        for (size_t m = 0; m < tt::vehicleModels().size(); ++m) {
            static const char* kSuffix[6] = {"_sdoorgap_p", "_sdoor_pa", "_sdoor_pb", "_sdoorgap_n", "_sdoor_na", "_sdoor_nb"};
            const std::string base = tt::vehicleModels()[m].piece;
            transitDoorParts[m].slide = base == "tram_car" ? 0.62f : base == "train_coach" ? 0.40f : 0.42f;
            for (int k = 0; k < 6; ++k) {
                const int index = kit.pieceIndex(base + kSuffix[k]);
                if (index < 0 || static_cast<size_t>(index) >= pieceMeshes.size()) {
                    continue;
                }
                transitDoorParts[m].has[k] = true;
                transitDoorParts[m].inst[k] = renderer.createInstances({});
                tt::SceneObject obj;
                obj.mesh = pieceMeshes[static_cast<size_t>(index)];
                obj.instances = transitDoorParts[m].inst[k];
                scene.push_back(obj);
            }
        }
        // Leute: Figuren mit Skelett (assets/kit/tt_people.glb), je Modell eine Instanzliste, Knochen je Bild
        tt::SkinnedModelSet peopleModels;
        tt::People people;
        std::vector<tt::InstanceHandle> peopleInstances;
        std::vector<uint32_t> peopleSkinBase;
        std::vector<std::vector<tt::InstanceData>> peopleData;
        std::vector<glm::vec4> peopleBones;
        {
            std::string err;
            const std::string path = std::string(TT_ASSET_DIR) + "/kit/tt_people.glb";
            if (peopleModels.load(path, &peopleRole, err) && people.setModels(&peopleModels, err)) {
                for (const tt::SkinnedMesh& sm : peopleModels.meshes()) {
                    peopleSkinBase.push_back(renderer.addSkinVertices(sm.skin));
                    peopleInstances.push_back(renderer.createInstances({}));
                    tt::SceneObject obj;
                    obj.mesh = renderer.createMesh(sm.mesh);
                    obj.instances = peopleInstances.back();
                    obj.size = glm::vec3(1.0f);
                    scene.push_back(obj);
                }
                std::vector<int> pals;
                const auto& all = tt::builtinPalettes();
                for (size_t i = 0; i < all.size(); ++i) {
                    if (all[i].family == "Leute") {
                        pals.push_back(static_cast<int>(i));
                    }
                    if (all[i].family == "Schneemann") {
                        people.setSnowPalette(static_cast<int>(i));
                    }
                }
                people.setPalettes(pals);
                people.setSceneTest(g_peopleScene);
                people.rebuild(roads, lots, kit);
                people.setGround(&terrain, [&roads, &lots](glm::vec2 q, float margin) { return tt::nearBuilt(q, roads, lots, margin); });
                people.setDoorWeight([&cityStats, &weatherOutside](glm::vec2 q) { return cityStats.activityAt(q) * weatherOutside; });
                if (g_testPeople >= 0) {
                    people.setFixedCount(g_testPeople);
                }
            } else {
                std::fprintf(stderr, "[TinyTown] Leute nicht geladen: %s\n", err.c_str());
            }
        }
        const tt::InstanceHandle vehicleGlowInstances = renderer.createInstances({});
        std::vector<tt::InstanceData> vehicleGlow;
        // Blaulichter je Modell: Mitte der linken und rechten Blaulicht-Hauben (Rolle "Tuer" im Fahrzeug-Kit)
        std::vector<std::vector<glm::vec3>> beaconPoints(tt::vehicleModels().size());
        for (size_t m = 0; m < tt::vehicleModels().size(); ++m) {
            const tt::KitPiece* piece = kit.piece(tt::vehicleModels()[m].piece);
            if (!piece) {
                continue;
            }
            glm::vec3 sum[2] = {glm::vec3(0.0f), glm::vec3(0.0f)};
            int count[2] = {0, 0};
            for (const tt::KitPiece::Part& part : piece->parts) {
                if (part.role != "Tuer") {
                    continue;
                }
                for (const glm::vec3& p : part.positions) {
                    const int side = p.x < 0.0f ? 0 : 1;
                    sum[side] += p;
                    ++count[side];
                }
            }
            for (int side = 0; side < 2; ++side) {
                if (count[side] > 0) {
                    beaconPoints[m].push_back(sum[side] / static_cast<float>(count[side]) + glm::vec3(0.0f, 0.06f, 0.0f));
                }
            }
        }
        // Einsätze: Feuer, Notfälle, Polizei
        tt::Emergency emergency;
        emergency.setRateFactor(g_eventRate);
        ui.setEmergency(&emergency);
        // Versorgung: Anzeige, Wachsen nur mit Strom und Wasser
        ui.setUtilities(&utilities);
        ui.setTransit(&transit);
        ui.setRailway(&railway);
        ui.setUtilityView(g_utilView);
        // Wachsen: nur mit Strom und Wasser, und je glücklicher das Haus, desto eher ist es dran
        uint32_t growDice = 0x2545F491u;
        lots.setGrowFilter([&utilities, &cityStats, &growDice, &lots](uint32_t lot, uint32_t house) {
            if (!utilities.supplied(lot, house)) {
                return false;
            }
            // Bodenwert begrenzt die Höhe
            if (const auto hh = lots.houseAt(lot, house); hh && hh->floors >= cityStats.maxFloors(lot, house)) {
                return false;
            }
            growDice ^= growDice << 13;
            growDice ^= growDice >> 17;
            growDice ^= growDice << 5;
            return static_cast<float>(growDice >> 8) / 16777216.0f < cityStats.growChance(lot, house);
        });
        ui.setCityStats(&cityStats);
        ui.setTrade(&trade);
        ui.openPanels(g_panels, g_panels);
        // Baukosten (game/Budget.h): Wert der Stadt vor und nach den Eingaben des Spielers vergleichen
        tools.setBudget([&cityStats](double cost) { return cityStats.canAfford(cost); });
        tools.setTransit(&transit);
        tools.setRailway(&railway);
        const auto citySig = [&]() {
            return static_cast<uint64_t>(lots.version()) * 2654435761ull ^ static_cast<uint64_t>(roads.utilityVersion()) * 40503ull ^
                   static_cast<uint64_t>(nature.version()) * 97ull;
        };
        // Was je Teil wirklich bezahlt wurde (Abriss: halbes Bezahltes zurück). Start: alles Vorhandene gilt als bezahlt
        tt::BuildLedger ledger;
        tt::PartValues partValues;
        tt::cityValues(roads, lots, nature, partValues);
        ledger.reset(partValues, true);
        uint64_t builtSig = citySig();
        int ledgerReset = 0; // nach dem Laden: 1 = alter Stand (alles gilt als bezahlt), 2 = Bezahltes aus dem Stand
        ui.setStatMap(static_cast<tt::StatMap>(std::clamp(g_statMap, 0, tt::kStatMaps - 1)));
        utilities.update(0.0f, roads, lots, traffic);
        cityStats.update(0.0f, roads, lots, nature, utilities, emergency, traffic);
        if (g_garbageFill >= 0.0f) {
            utilities.fillAll(g_garbageFill);
        }
        if (g_utilReport) {
            std::fprintf(stderr, "[Versorgung] %s\n", utilities.report().c_str());
        }
        bool emergencyTestsDone = g_testEmergencies.empty();
        // Test: Kreuzungen einstellen wie im Kreuzungsfenster
        for (const TestJunction& j : g_testJunctions) {
            if (const uint32_t node = traffic.junctionAt(j.at, 3.0f)) {
                tt::JunctionSettings& s = traffic.editJunction(node);
                s.rule = static_cast<tt::JunctionRule>(std::clamp(j.rule, 0, 3));
                s.stopSigns = j.stop != 0;
                traffic.applyJunction(node);
            } else {
                std::fprintf(stderr, "[TinyTown] --junction: keine Kreuzung bei (%.1f, %.1f)\n", j.at.x, j.at.y);
            }
        }
        for (const TestForbid& f : g_testForbids) {
            const uint32_t node = traffic.junctionAt(f.node, 3.0f);
            if (!node) {
                std::fprintf(stderr, "[TinyTown] --jforbid: keine Kreuzung bei (%.1f, %.1f)\n", f.node.x, f.node.y);
                continue;
            }
            const auto list = traffic.arrows(node, -1);
            int approach = -1;
            float best = 1e30f;
            for (const tt::JunctionArrow& a : list) {
                const float d = glm::distance(a.path.front(), f.approach);
                if (d < best) {
                    best = d;
                    approach = a.approach;
                }
            }
            const tt::TurnKind turn = f.turn == 'L' ? tt::TurnKind::Left : f.turn == 'R' ? tt::TurnKind::Right : tt::TurnKind::Straight;
            for (const tt::JunctionArrow& a : list) {
                if (a.approach == approach && a.turn == turn && a.enabled) {
                    traffic.toggleMovement(node, a.movement);
                }
            }
        }
        if (g_openSaves) {
            ui.openSaves();
        }
        // Kreuzungs-Editor: Kreuzung oder Straße anklicken (Auswählen)
        tools.setTraffic(&traffic);
        tools.setDistricts(&districts);
        traffic.setDistricts(&districts);
        {
            std::vector<uint32_t> ids;
            for (const auto& [rules, pts] : g_testDistricts) {
                const uint32_t id = tools.debugDistrict(pts);
                districts.setRules(id, static_cast<uint8_t>(rules));
                ids.push_back(id);
                if (const tt::District* d = districts.get(id)) {
                    std::fprintf(stderr, "[TinyTown] Stadtteil %u: %s, Regeln %d, %.0f m2\n", id, d->name.c_str(), rules, districts.area(id));
                }
            }
            if (g_districtClaim > 0 && g_districtClaim <= static_cast<int>(ids.size())) {
                const uint32_t id = ids[static_cast<size_t>(g_districtClaim - 1)];
                std::fprintf(stderr, "[TinyTown] Zuordnen an %u: %d Überlappungen -> %s\n", id, static_cast<int>(districts.overlaps(id).size()),
                             districts.claimOverlaps(id) ? "zugeordnet" : "nichts");
                for (const auto& [did, d] : districts.all()) {
                    std::fprintf(stderr, "[TinyTown]   %s: %zu Flächen, %zu Löcher, %.0f m2\n", d.name.c_str(), d.parts.size(), d.holes.size(), districts.area(did));
                }
            }
            tools.selectDistrict(g_districtSel > 0 && g_districtSel <= static_cast<int>(ids.size()) ? ids[static_cast<size_t>(g_districtSel - 1)] : 0);
        }
        if (g_hasJSelect) {
            if (const uint32_t node = traffic.junctionAt(glm::vec2(g_jSelect.x, g_jSelect.y), 3.0f)) {
                tools.selectJunction(node);
                tools.setJunctionPhase(static_cast<int>(g_jSelect.z));
                if (g_hasJDebug) {
                    tools.debugJunction(g_jDebug.x, g_jDebug.y, g_jDebug.z);
                }
            }
        }
        if (g_hasRoadSel) {
            if (const uint32_t e = roads.edgeAt(g_roadSel)) {
                tools.selectRoad(e);
            }
        }
        // Ampeln und Schilder: je Art eine Instanzliste (neu, wenn sich das Spurnetz ändert)
        const char* const kPropPieces[] = {"tl_pole",     "tl_arm",        "tl_head",       "sign_yield",      "sign_stop",
                                           "sign_priority", "sign_no_left", "sign_no_right", "sign_no_straight"};
        static_assert(std::size(kPropPieces) == static_cast<size_t>(tt::PropKind::Count));
        std::vector<tt::InstanceHandle> propInstances;
        for (const char* name : kPropPieces) {
            propInstances.push_back(renderer.createInstances({}));
            const int index = kit.pieceIndex(name);
            if (index >= 0 && static_cast<size_t>(index) < pieceMeshes.size()) {
                tt::SceneObject obj;
                obj.mesh = pieceMeshes[static_cast<size_t>(index)];
                obj.instances = propInstances.back();
                scene.push_back(obj);
            } else {
                std::fprintf(stderr, "[TinyTown] Verkehrs-Bauteil fehlt im Kit: %s\n", name);
            }
        }
        int signPalette = 0;
        for (size_t i = 0; i < tt::builtinPalettes().size(); ++i) {
            if (tt::builtinPalettes()[i].name == "Verkehrszeichen") {
                signPalette = static_cast<int>(i);
            }
        }
        const tt::MeshHandle markingMesh = renderer.createMesh({});
        {
            tt::SceneObject marks;
            marks.mesh = markingMesh;
            marks.color = glm::vec3(1.0f);
            scene.push_back(marks);
        }
        uint32_t propsShown = ~0u;
        auto syncTrafficProps = [&] {
            if (traffic.propsVersion() == propsShown) {
                return;
            }
            propsShown = traffic.propsVersion();
            std::vector<std::vector<tt::InstanceData>> data(propInstances.size());
            for (const tt::TrafficProp& p : traffic.props()) {
                data[static_cast<size_t>(p.kind)].push_back({p.transform, glm::vec4(static_cast<float>(signPalette), 0, 0, 0)});
            }
            for (size_t k = 0; k < propInstances.size(); ++k) {
                renderer.updateInstances(propInstances[k], data[k]);
            }
            renderer.updateMesh(markingMesh, traffic.markings());
        };
        syncTrafficProps();
        if (g_testTraffic >= 0) {
            traffic.setFixedCount(g_testTraffic);
            traffic.prefill(450); // 45 s vorab fahren: Fahrzeuge sind schon unterwegs
            std::fprintf(stderr, "[TinyTown] Verkehr nach Vorlauf: %s\n", traffic.stats().c_str());
        }
        {
            tt::SceneObject vehicleGlowObj;
            vehicleGlowObj.mesh = glowMesh;
            vehicleGlowObj.instances = vehicleGlowInstances;
            vehicleGlowObj.glow = true;
            scene.push_back(vehicleGlowObj);
        }
        {
            tt::SceneObject glowObj;
            glowObj.mesh = glowMesh;
            glowObj.instances = glowInstances;
            glowObj.glow = true;
            scene.push_back(glowObj); // nach allen festen Objekten

            tt::SceneObject smokeObj;
            smokeObj.mesh = glowMesh;
            smokeObj.instances = smokeInstances;
            smokeObj.particles = true;
            smokeObj.surface = tt::SurfaceKind::Smoke;
            scene.push_back(smokeObj);

            tt::SceneObject dustObj;
            dustObj.mesh = glowMesh;
            dustObj.instances = dustInstances;
            dustObj.particles = true;
            dustObj.surface = tt::SurfaceKind::Dust;
            scene.push_back(dustObj);

            tt::SceneObject snowObj;
            snowObj.mesh = glowMesh;
            snowObj.instances = snowInstances;
            snowObj.particles = true;
            snowObj.surface = tt::SurfaceKind::Snowfall;
            scene.push_back(snowObj);
        }

        tt::FrameParams params;
        tt::TimeOfDay timeOfDay;
        timeOfDay.hour = g_startHour;
        timeOfDay.speed = g_fixedTime ? 0.0f : 1.0f;

        bool dream = true;
        bool autoGrow = true;     // Häuser stocken mit der Zeit von selbst auf
        float windDrift = 0.0f;   // Wetter: aufsummierter Windweg für die Schneeflocken
        if (g_weather >= -1) {
            weather.mode = g_weather;
            if (g_weather >= 0) {
                weather.setNow(static_cast<tt::WeatherKind>(g_weather));
            }
        }
        float growHours = 0.0f;   // Spielzeit seit dem letzten Wachsen
        uint32_t growRandom = 12345u;
        bool roomsReported = false; // Meldung, wenn der Zimmer-Shader im Hintergrund fertig ist
        lots.takeFresh(); // die Häuser der Startstadt stehen schon (keine Bauanimation)
        std::string title;

        Uint64 last = SDL_GetTicksNS();
        const Uint64 start = last;
        bool running = true;

        // ---- Ego-Modus: zu Fuß durch die Stadt ----
        tt::FirstPerson walker;
        walker.setInput(!noInput);
        tt::WalkWorld walkWorld;
        tt::WalkWorld walkNext; // wird über mehrere Bilder aufgebaut, dann getauscht
        uint32_t walkWorldFor = 0;
        uint32_t walkNextFor = 0;
        float walkNight = 0.0f;
        bool walkKey = false;
        auto walkStamp = [&] {
            return lots.version() * 2654435761u ^ roads.version() * 40503u ^ walkPiecesVersion * 977u ^
                   terrain.version() * 7u ^ static_cast<uint32_t>(utilityMeshData.indices.size());
        };
        auto rebuildWalkWorld = [&](glm::vec2 c) {
            const tt::MeshData* meshes[] = {&lots.mesh(), &roads.mesh(), &bridgeMeshData, &utilityMeshData};
            walkWorld.rebuild(c, 22.0f, terrain, lots, meshes, kit, walkPieces);
            walkWorldFor = walkStamp();
            if (g_fpsLog || g_fpView) {
                std::fprintf(stderr, "[Ego] Kollisionswelt um (%.0f, %.0f): %zu Böden, %zu Wände, %.1f ms\n", c.x, c.y,
                             walkWorld.floorCount(), walkWorld.wallCount(), walkWorld.buildMs());
                std::fprintf(stderr, "[Ego]   davon Meshes %.1f ms\n", walkWorld.meshMs());
            }
        };
        // Neubau im Hintergrund: höchstens budgetMs je Bild, fertig -> tauschen
        auto startWalkNext = [&](glm::vec2 c) {
            const tt::MeshData* meshes[] = {&lots.mesh(), &roads.mesh(), &bridgeMeshData, &utilityMeshData};
            walkNext.begin(c, 22.0f, terrain, lots, meshes, kit, walkPieces);
            walkNextFor = walkStamp();
        };
        auto stepWalkNext = [&](double budgetMs) {
            if (!walkNext.building()) {
                return;
            }
            if (walkStamp() != walkNextFor) { // Stadt hat sich geändert: Daten neu, von vorn
                startWalkNext(walkNext.center());
            }
            if (walkNext.step(budgetMs)) {
                std::swap(walkWorld, walkNext);
                walkWorldFor = walkNextFor;
                if (g_fpsLog || g_fpView) {
                    std::fprintf(stderr, "[Ego] Kollisionswelt verteilt um (%.0f, %.0f): %zu Böden, %zu Wände, %.1f ms gesamt\n",
                                 walkWorld.center().x, walkWorld.center().y, walkWorld.floorCount(),
                                 walkWorld.wallCount(), walkWorld.buildMs());
                }
            }
        };
        auto enterWalk = [&] {
            glm::vec3 t;
            float yaw = 0.0f;
            float pitch = 0.0f;
            float dist = 0.0f;
            cameraController.view(t, yaw, pitch, dist);
            walkNext.cancel();
            rebuildWalkWorld(glm::vec2(t.x, t.z));
            walker.enter(glm::vec2(t.x, t.z), yaw, walkWorld);
            if (!noInput) {
                SDL_SetWindowRelativeMouseMode(window, true);
            }
        };
        auto exitWalk = [&] {
            const glm::vec3 f = walker.feet();
            walker.exit();
            SDL_SetWindowRelativeMouseMode(window, false);
            cameraController.setView(f, walker.yaw(), glm::radians(33.0f), 30.0f);
        };

        // ---- Einstellungen, Ton, Hauptmenü ----
        tt::Settings settings = tt::loadSettings();
        const bool soundOn = g_audioTest || (!g_mute && (g_menu || g_sound));
        std::unique_ptr<tt::Audio> audio;
        if (soundOn) {
            audio = std::make_unique<tt::Audio>();
            if (audio->start()) {
                audio->loadPlaylist(std::string(TT_ASSET_DIR) + "/music");
                tt::setAudio(audio.get());
            } else {
                audio.reset();
            }
        }
        tt::Soundscape soundscape;
        tt::MainMenu menu;
        bool skipSong = false;
        int speedBeforeMenu = 1;
        float buildSoundWait = 0.0f;
        glm::vec3 lastFeet = walker.feet();
        // Einstellungen anwenden; window = auch Fenstergröße/Vollbild (nur beim normalen Spielen, Tests bleiben 1280x720)
        auto applySettings = [&](bool windowToo) {
            if (audio) {
                audio->setVolumes(settings.master, settings.music, settings.sfx, settings.ambience);
            }
            ui.setUiScale(settings.uiScale);
            if (tt::g_presentImmediate == settings.vsync && g_menu) {
                tt::g_presentImmediate = !settings.vsync;
                renderer.notifyResized(); // Swapchain neu mit anderem Bild-Takt
            }
            if (windowToo && g_menu) {
                if (settings.fullscreen) {
                    SDL_DisplayMode mode{};
                    if (SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(window), settings.width, settings.height,
                                                            0.0f, true, &mode)) {
                        SDL_SetWindowFullscreenMode(window, &mode);
                    }
                    SDL_SetWindowFullscreen(window, true);
                } else {
                    SDL_SetWindowFullscreen(window, false);
                    SDL_SetWindowSize(window, settings.width, settings.height);
                    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
                }
            }
        };
        applySettings(true);
        if (audio && g_audioTest) {
            audio->setVolumes(0.0f, 0.0f, 0.0f, 0.0f);
        }
        if (g_menu) {
            menu.open(g_menuPause ? tt::MainMenu::Mode::Pause : tt::MainMenu::Mode::Main);
            if (g_menuPage >= 0) {
                menu.showPage(g_menuPage);
            }
        }
        tt::MainMenu::Action menuAction;
        bool menuRebuildTestCity = false; // "Hauptmenü": Teststadt als Kulisse neu aufbauen
        // Esc ohne offene Auswahl/Werkzeug: Pause-Menü
        auto toolsIdle = [&]() {
            return tools.tool() == tt::Tool::None && !tools.selected() && tools.selectedDistrict() == 0 &&
                   tools.selectedJunction() == 0 && tools.selectedRoad() == 0 && !tools.drawingNow();
        };

        while (running) {
            ++g_watchBeat;
            SDL_Event event;
            // Was sich seit der letzten Abrechnung von selbst geändert hat (Wachsen, Brände, Laden): kostet nichts
            if (citySig() != builtSig || ledgerReset != 0) {
                tt::cityValues(roads, lots, nature, partValues);
                if (ledgerReset == 1) {
                    ledger.reset(partValues, true);
                } else if (ledgerReset == 2) {
                    std::map<uint64_t, double> paid = ledger.paid();
                    ledger.reset(partValues, false);
                    ledger.setPaid(std::move(paid));
                    ledger.absorb(partValues);
                } else {
                    ledger.absorb(partValues);
                }
                ledgerReset = 0;
                builtSig = citySig();
            }
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_EVENT_QUIT) {
                    running = false;
                }
                if (noInput) {
                    continue;
                }
                // Hauptmenü / Pause-Menü offen: Eingaben nur an die Oberfläche, Esc im Pause-Menü = weiter
                if (menu.active()) {
                    if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE && !event.key.repeat &&
                        menu.mode() == tt::MainMenu::Mode::Pause) {
                        menuAction.kind = tt::MainMenu::Action::Kind::Resume;
                    } else {
                        ui.processEvent(event);
                    }
                    if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                        renderer.notifyResized();
                    }
                    continue;
                }
                // Ego-Modus: Maus und Tasten gehören nur dem Spieler (kein Bauen)
                if (walker.active()) {
                    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                        if (event.key.key == SDLK_ESCAPE || event.key.key == SDLK_G) {
                            exitWalk();
                            continue;
                        }
                        if (event.key.key == SDLK_L) {
                            walker.toggleLamp(walkNight);
                            continue;
                        }
                    }
                    if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                        renderer.notifyResized();
                    }
                    walker.handleEvent(event);
                    continue;
                }
                // Klicks und Mausrad über dem Menü gehören dem Menü, nicht der Spielwelt
                if (ui.processEvent(event)) {
                    continue;
                }
                if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE && !event.key.repeat && toolsIdle()) {
                    speedBeforeMenu = static_cast<int>(ui.gameSpeed());
                    ui.setGameSpeed(0); // Pause-Menü hält das Spiel an
                    menu.open(tt::MainMenu::Mode::Pause);
                    continue;
                }
                cameraController.handleEvent(event);
                tools.handleEvent(event);
                switch (event.type) {
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_S && (event.key.mod & SDL_KMOD_CTRL) != 0 && !event.key.repeat) {
                        ui.quickSave(); // Strg+S
                    } else if (event.key.key == SDLK_SPACE && !event.key.repeat) {
                        ui.togglePause(); // Leertaste: Spiel anhalten / weiter
                    } else if (event.key.key == SDLK_T && !event.key.repeat) {
                        dream = !dream;
                    } else if (event.key.key == SDLK_G && !event.key.repeat) {
                        walkKey = true; // Ego-Modus an der Blickstelle
                    } else if (event.key.key == SDLK_F5 && !event.key.repeat) {
                        // Kit neu laden (nach Änderungen in Blender)
                        if (kit.load(kitPath, kitError)) {
                            syncKitMeshes();
                            lots.setKit(&kit);
                            styleBody = {};
                            stylePieces.clear();
                            if (styleTest) {
                                buildStyleTest(kit, styleBody, stylePieces);
                            }
                            renderer.updateMesh(styleMesh, styleBody);
                            uploadPieces();
                        }
                    }
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                    renderer.notifyResized();
                    break;
                default:
                    break;
                }
            }

            tt::g_watchStage = 2;
            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
                SDL_WaitEvent(nullptr);
                last = SDL_GetTicksNS();
                continue;
            }

            const Uint64 now = SDL_GetTicksNS();
            const float dt = static_cast<float>(now - last) * 1e-9f;
            // Spieltempo (Pause / 1x / 2x / 3x oben an den Stadtwerten): wirkt auf Wachsen, Geld, Verkehr, Uhr
            const float simSpeed = g_simSpeed * ui.gameSpeed();
            timeOfDay.speed = g_fixedTime ? 0.0f : ui.gameSpeed();
            cityStats.ageCharges(std::min(dt, 0.25f));
            cityStats.ageNotes(std::min(dt, 0.25f));
            last = now;
            if (g_fpsLog) { // Test: Bildrate (Mittel und schlechtestes Bild) alle 2 s
                static double fpsAcc = 0.0;
                static double fpsWorst = 0.0;
                static int fpsFrames = -30; // Anlauf nicht mitzählen
                if (++fpsFrames > 0) {
                    fpsAcc += dt;
                    fpsWorst = std::max(fpsWorst, static_cast<double>(dt));
                    if (fpsAcc >= 2.0) {
                        std::fprintf(stderr, "[FPS] %.1f Bilder/s (Mittel %.2f ms, schlechtestes %.2f ms), Entfernung %.0f m, Fern-Gelände %.1f ms\n",
                                     fpsFrames / fpsAcc, fpsAcc * 1000.0 / fpsFrames, fpsWorst * 1000.0,
                                     cameraController.distance(), farBuildMs);
                        fpsAcc = 0.0;
                        fpsWorst = 0.0;
                        fpsFrames = 0;
                    }
                }
            }

            if (!noInput && !walker.active() && !menu.active()) {
                cameraController.update(std::min(dt, 0.1f));
            }
            if (menu.mode() == tt::MainMenu::Mode::Main && !walker.active()) {
                // Startbildschirm: langsame Kamerafahrt in einer Schleife über die Teststadt
                static float fly = 0.0f;
                fly += std::min(dt, 0.1f);
                const float a = fly * 0.035f; // Teststadt: x -130..80, z -100..72
                const glm::vec3 target(-25.0f + 45.0f * std::cos(a), 0.0f, -14.0f + 35.0f * std::sin(a));
                cameraController.setView(target, 0.9f + fly * 0.05f, glm::radians(38.0f + 5.0f * std::sin(a * 1.3f)),
                                         135.0f + 20.0f * std::sin(a * 0.7f));
            }
            params.camera = cameraController.camera();
            if (g_noFar) {
                params.camera.nearZ = 0.5f;
                params.camera.farZ = 600.0f;
            }
            params.shadowRadius = std::clamp(cameraController.distance() * 1.1f, 20.0f, g_noFar ? 160.0f : 600.0f);
            params.viewRadius = g_noFar ? 280.0f : tt::CameraController::viewRadius(cameraController.distance());
            params.hazeFocus = 0.0f;
            // Ego-Modus einschalten: Knopf in der Leiste, Taste G oder Test (--fpview)
            {
                static int fpFrame = 0;
                const bool testEnter = g_fpView && ++fpFrame == 4;
                if (testEnter) {
                    cameraController.setView(glm::vec3(g_fpViewArgs[0], 0.0f, g_fpViewArgs[1]), glm::radians(g_fpViewArgs[2]),
                                             glm::radians(33.0f), 30.0f);
                }
                if (!walker.active() && (ui.takeWalkRequest() || walkKey || testEnter)) {
                    enterWalk();
                    if (testEnter) {
                        walker.setPitch(glm::radians(g_fpViewArgs[3]));
                        std::fprintf(stderr, "[Ego] Start bei (%.1f, %.2f, %.1f)\n", walker.feet().x, walker.feet().y,
                                     walker.feet().z);
                    }
                }
                walkKey = false;
            }
            if (walker.active()) {
                const glm::vec2 wp(walker.feet().x, walker.feet().z);
                // neu bei 10 m Weg; nach Änderungen in der Stadt (z. B. Wachsen) höchstens alle 3 s
                static float walkRebuildWait = 0.0f;
                walkRebuildWait -= dt;
                // Aufbau verteilt auf mehrere Bilder (je 1,5 ms), solange läuft man in der alten Welt
                const float walkOff = glm::distance(wp, walkWorld.center());
                if (!walkNext.building() &&
                    (walkOff > 7.0f || (walkStamp() != walkWorldFor && walkRebuildWait <= 0.0f))) {
                    walkRebuildWait = 3.0f;
                    startWalkNext(wp);
                }
                // nur im Notfall (schon fast am Rand der alten Welt) in einem Rutsch fertig bauen
                stepWalkNext(walkOff > 17.0f ? 1e9 : 1.5);
                // bewegliche Hindernisse: Leute (Kreise) und Fahrzeuge (Kästen) in der Nähe
                std::vector<tt::FirstPerson::Circle> circles;
                std::vector<tt::FirstPerson::Box> boxes;
                {
                    std::vector<glm::vec3> pc;
                    std::vector<float> py;
                    people.collectNear(wp, 6.0f, pc, py);
                    for (size_t k = 0; k < pc.size(); ++k) {
                        circles.push_back({glm::vec2(pc[k].x, pc[k].y), pc[k].z, py[k], py[k] + 1.75f});
                    }
                    for (const tt::VehicleView& v : traffic.views()) {
                        const glm::vec3 vp(v.transform[3]);
                        if (glm::distance(glm::vec2(vp.x, vp.z), wp) > 12.0f) {
                            continue;
                        }
                        glm::vec2 axis(v.forward.x, v.forward.z);
                        axis = glm::length(axis) > 1e-4f ? glm::normalize(axis) : glm::vec2(1.0f, 0.0f);
                        boxes.push_back({glm::vec2(vp.x, vp.z), axis, glm::vec2(v.length * 0.5f, v.width * 0.5f), vp.y,
                                         vp.y + 1.7f});
                    }
                }
                walker.update(dt, walkWorld, circles, boxes);
                params.camera = walker.camera();
                params.shadowRadius = 70.0f;
                params.viewRadius = tt::CameraController::viewRadius(150.0f);
                params.hazeFocus = 45.0f;
            }

            // Einstellungen: Schatten (aus / weich = weiter Bereich / normal / scharf = kleiner Bereich), Sichtweite
            {
                static const float kShadowRange[4] = {1.0f, 1.6f, 1.0f, 0.6f};
                params.shadows = settings.shadows != 0;
                params.shadowRadius *= kShadowRange[std::clamp(settings.shadows, 0, 3)];
                params.viewRadius *= settings.viewDistance;
            }
            tt::g_watchStage = 6;
            // Maus -> Boden, Werkzeuge aktualisieren
            float mx = 0.0f;
            float my = 0.0f;
            SDL_GetMouseState(&mx, &my);
            int ww = 0;
            int wh = 0;
            SDL_GetWindowSize(window, &ww, &wh);
            const glm::vec2 windowSize(static_cast<float>(ww), static_cast<float>(wh));
            const auto ray = tt::screenRay(params.camera, glm::vec2(mx, my), windowSize);
            // Punkt unter der Maus auf dem Gelände (Hügel berücksichtigt)
            std::optional<glm::vec2> ground;
            if (ray) {
                if (const auto hit = terrain.raycast(ray->origin, ray->dir)) {
                    ground = glm::vec2(hit->x, hit->z);
                }
            }
            if (ray && !noInput && !ui.wantsMouse() && !walker.active()) {
                tools.setRay(ray->origin, ray->dir);
            } else {
                tools.setRay(std::nullopt, glm::vec3(0, -1, 0));
            }
            const float snapRadius = std::max(1.5f, cameraController.distance() * 0.04f);
            if (g_lotPreview.empty()) // Test-Vorschau behält ihren Mauszeiger
                tools.setCursor(noInput || ui.wantsMouse() || walker.active() ? std::nullopt : ground, snapRadius);

            {
                static int lateFrame = 0; // Test: Grundstücke wie mit dem Werkzeug während des Spiels
                if (++lateFrame == 30) {
                    for (const auto& pts : g_testLotsLate) {
                        lots.add(pts, roads, g_testLotStyle);
                    }
                }
            }
            tt::g_watchStage = 7;
            // Geänderte Meshes hochladen
            if (roads.version() != roadVersion) {
                roadVersion = roads.version();
                renderer.updateMesh(roadMesh, roads.mesh());
                refreshBridges();
                uploadPieces(); // Straßenlaternen
                terrain.setCorridors(roads.corridors());
                traffic.rebuild(roads); // neues Spurnetz (Fahrzeuge auf unveränderten Straßen bleiben)
                traffic.updatePlaces(lots, roads);
                people.rebuild(roads, lots, kit);
            }
            if (lots.version() != lotVersion) {
                lotVersion = lots.version();
                syncCovers();
                renderer.updateMesh(lotMesh, lots.mesh());
                uploadPieces();
                traffic.updatePlaces(lots, roads);
                people.rebuild(roads, lots, kit);
            } else if (nature.version() != natureVersion) {
                uploadPieces();
            }
            if (nature.version() != natureVersion) {
                natureVersion = nature.version();
            }
            tt::g_watchStage = 8;
            // Gelände: unter neuen Straßen/Grundstücken einebnen (vorläufig), Mesh bei Änderung neu bauen
            if (terrainLevelFor != roadVersion * 7919u + lotVersion) {
                terrainLevelFor = roadVersion * 7919u + lotVersion;
                tt::levelUnderBuildings(terrain, roads, lots, 3.0f);
            }
            tt::g_watchStage = 9;
            // Straßen folgen dem Gelände (Rampen, Brücken): nach jeder Geländeänderung neu
            if (roadHeightsFor != terrain.version()) {
                roadHeightsFor = terrain.version();
                roads.updateHeights(&terrain);
                terrain.setCorridors(roads.corridors());
                renderer.updateMesh(roadMesh, roads.mesh());
                refreshBridges();
                uploadPieces();
                traffic.refreshHeights(roads); // Fahrzeuge folgen Rampen und Brücken
            }
            {
                const glm::vec3 t = walker.active() ? walker.feet() : cameraController.camera().target;
                const int missing = streamTerrain(glm::vec2(t.x, t.z), 4.0); // höchstens ~4 ms je Bild für neue Chunks, damit nichts ruckelt
                updateFar(glm::vec2(t.x, t.z), (walker.active() ? 150.0f : cameraController.distance()), missing, 2.0); // höchstens ~2 ms je Bild
            }
            tt::g_watchStage = 10;
            // Versorgung: Masten/Kanaldeckel/Müllberge neu, Lichter neu, wenn sich Strom ändert
            if (transit.version() + roadHeightsFor * 131u + lots.version() * 7u + roads.utilityVersion() * 977u != transitMeshFor) {
                transitMeshFor = transit.version() + roadHeightsFor * 131u + lots.version() * 7u + roads.utilityVersion() * 977u;
                renderer.updateMesh(transitMesh, transit.buildMesh(roads, lots));
            }
            if (railway.version() * 131u + railway.barrierVersion() * 7u + roadHeightsFor * 977u != railMeshFor) {
                railMeshFor = railway.version() * 131u + railway.barrierVersion() * 7u + roadHeightsFor * 977u;
                renderer.updateMesh(railMesh, railway.buildMesh(roads));
            }
            if (utilities.meshVersion() + roadHeightsFor * 131u != utilityMeshFor) {
                utilityMeshFor = utilities.meshVersion() + roadHeightsFor * 131u;
                utilityMeshData = utilities.buildMesh(roads, lots);
                renderer.updateMesh(utilityMesh, utilityMeshData);
            }
            // Lichter: Strom, Einwohner (höchstens alle 1,5 s) oder ausgewähltes Haus geändert
            static float lightWait = 0.0f;
            lightWait -= dt;
            const uint64_t selKey = tools.selected() ? (static_cast<uint64_t>(tools.selected()->lot) << 32 | tools.selected()->house) : 0;
            static uint64_t lightSelFor = 0;
            if (utilities.statusVersion() != utilityStatusFor || selKey != lightSelFor ||
                (cityStats.lightVersion() != vacancyFor && lightWait <= 0.0f)) {
                vacancyFor = cityStats.lightVersion();
                lightSelFor = selKey;
                lightWait = 1.5f;
                utilityStatusFor = utilities.statusVersion();
                uploadPieces();
            }
            renderer.updateMesh(previewMesh, tools.buildPreview());
            renderer.updateMesh(ghostMesh, tools.buildGhost());

            tt::g_watchStage = 11;
            // Menü aufbauen (kann Werkzeug und Stil ändern)
            ui.setViewForward(params.camera.target.x - params.camera.eye.x, params.camera.target.z - params.camera.eye.z);
            ui.beginFrame();
            if (menu.active()) { // Hauptmenü / Pause-Menü statt Baumenü
                bool settingsChanged = false;
                const tt::MainMenu::Action a =
                    menu.draw(window, settings, settingsChanged, audio ? audio->nowPlaying() : std::string(), skipSong);
                if (a.kind != tt::MainMenu::Action::Kind::None) {
                    menuAction = a;
                }
                if (settingsChanged) {
                    static tt::Settings appliedWindow = settings;
                    const bool windowChanged = appliedWindow.fullscreen != settings.fullscreen ||
                                               appliedWindow.width != settings.width || appliedWindow.height != settings.height;
                    appliedWindow = settings;
                    applySettings(windowChanged);
                    if (!noInput) { tt::saveSettings(settings); } // Testläufe schreiben nie in die Einstellungen
                }
                if (skipSong && audio) {
                    audio->skipSong();
                }
                skipSong = false;
            } else if (walker.active()) { // Ego-Modus: kein Baumenü, nur Fadenkreuz und Tastenhinweise
                ui.drawWalkHud(walker.lampOn(walkNight), walker.running(), windowSize.x, windowSize.y);
            } else {
                ui.buildMenu(tools, lots, dream, timeOfDay, autoGrow, weather.mode, static_cast<int>(weather.current()));
                ui.buildGardenMarkers(tools, lots, params.camera, windowSize.x, windowSize.y);
                ui.drawEmergencies(tools, lots, params.camera, windowSize.x, windowSize.y);
                ui.drawUtilities(tools, roads, params.camera, windowSize.x, windowSize.y);
                ui.setPlanCost(tools.planCost(), tools.planTooExpensive());
                ui.drawCityStats(params.camera, windowSize.x, windowSize.y);
                ui.drawDistricts(tools, districts, params.camera, windowSize.x, windowSize.y, cameraController.distance(),
                                 [&](glm::vec2 p) {
                                     const std::optional<float> s = lots.surfaceAt(p);
                                     return std::max(s ? *s : 0.0f, terrain.heightAt(p));
                                 });
            }

            if (g_costTest) { // Test: wie eine Eingabe des Spielers (wird gleich unten abgerechnet)
                static int costFrame = 0;
                ++costFrame;
                if (costFrame == 40) {
                    const bool ok = tools.buildCircle(tt::CircleKind::Roundabout, glm::vec2(-160.0f, 170.0f), 22.0f);
                    std::fprintf(stderr, "[Kosten-Test] Kreisverkehr gebaut: %d\n", ok ? 1 : 0);
                } else if (costFrame == 200) {
                    const uint32_t lot = lots.lotAt(glm::vec2(-160.0f, 170.0f));
                    std::fprintf(stderr, "[Kosten-Test] Platz abreissen: %u\n", lot);
                    if (lot != 0) {
                        lots.remove(lot);
                    }
                } else if (costFrame == 320 && g_costLot != 0) {
                    // Spieler reißt das Grundstück ab, dessen Haus vorher von selbst gewachsen ist
                    tt::PartValues pv;
                    tt::cityValues(roads, lots, nature, pv);
                    std::fprintf(stderr, "[Kosten-Test] Abriss Grundstueck %u: Haus-Wert %.0f, bezahlt %.0f\n", g_costLot,
                                 pv[tt::partKey(tt::PartKind::House, g_costLot, 0)],
                                 ledger.paid().count(tt::partKey(tt::PartKind::House, g_costLot, 0))
                                     ? ledger.paid().at(tt::partKey(tt::PartKind::House, g_costLot, 0))
                                     : 0.0);
                    lots.remove(g_costLot);
                }
            }
            // Baukosten: alles, was der Spieler in diesem Bild gebaut oder abgerissen hat
            {
                double cost = tools.takeExtraCost();
                if (citySig() != builtSig) {
                    tt::cityValues(roads, lots, nature, partValues);
                    double refund = 0.0;
                    const double c = ledger.settle(partValues, refund); // Abriss: nur die Hälfte vom Bezahlten zurück
                    if (std::abs(c) > 0.5) {
                        cost += c;
                        if (buildSoundWait <= 0.0f) { // Bau-/Abriss-Geräusch (höchstens alle 0,2 s, z. B. beim Pinseln)
                            buildSoundWait = 0.2f;
                            tt::playSfx(c < 0.0 ? tt::Sfx::Demolish
                                                : (tools.tool() == tt::Tool::Road ? tt::Sfx::Road : tt::Sfx::Build));
                        }
                    }
                    builtSig = citySig();
                }
                if (cost != 0.0) {
                    cityStats.spend(cost);
                    if (g_statsReport) {
                        std::fprintf(stderr, "[Kosten] %.0f (Kasse %.0f, bezahlt %.0f)\n", cost, cityStats.money(), ledger.paidTotal());
                    }
                }
            }

            if (g_costTest) { // Test: Haus wächst von selbst (nach der Abrechnung = wie die Simulation)
                static int growFrame = 0;
                if (++growFrame == 260 && !lots.houseHits().empty()) {
                    for (const tt::LotCollection::HouseHit& h : lots.houseHits()) {
                        if (h.house == 0 && lots.lot(h.lot)->civic == tt::CivicType::None && lots.changeFloors(h.lot, 0, 2)) {
                            g_costLot = h.lot;
                            std::fprintf(stderr, "[Kosten-Test] Haus %u/0 von selbst +2 Geschosse\n", h.lot);
                            break;
                        }
                    }
                }
            }

            tt::g_watchStage = 12;
            // Spielstände: Anfrage aus dem Fenster ausführen
            tt::Ui::SaveRequest saveReq = ui.takeSaveRequest();
            bool menuRequest = false; // Anfrage kommt aus dem Hauptmenü: danach Menü schließen
            if (menuAction.kind != tt::MainMenu::Action::Kind::None) {
                using MK = tt::MainMenu::Action::Kind;
                switch (menuAction.kind) {
                case MK::Continue:
                case MK::Load:
                    saveReq = {tt::Ui::SaveRequest::Kind::Load, menuAction.name};
                    menuRequest = true;
                    break;
                case MK::NewCity:
                    saveReq = {tt::Ui::SaveRequest::Kind::NewCity, {}, menuAction.sandbox};
                    menuRequest = true;
                    break;
                case MK::Resume:
                    menu.close();
                    ui.setGameSpeed(std::max(1, speedBeforeMenu));
                    break;
                case MK::OpenSaves:
                    menu.close();
                    ui.setGameSpeed(std::max(1, speedBeforeMenu));
                    ui.openSaves();
                    break;
                case MK::ToMainMenu: // leere Landschaft, dann Teststadt als Kulisse (unten)
                    saveReq = {tt::Ui::SaveRequest::Kind::NewCity, {}, true};
                    menuRebuildTestCity = true;
                    break;
                case MK::Quit:
                    running = false;
                    break;
                default: break;
                }
                menuAction = {};
            }
            ++g_saveTestFrame; // Test: --saveas / --loadsave nach ein paar Bildern wie aus dem Fenster
            if (g_saveTestFrame == 3 && !g_loadSave.empty()) {
                saveReq = {tt::Ui::SaveRequest::Kind::Load, g_loadSave};
            } else if (g_saveTestFrame == 60 && !g_saveAs.empty()) {
                saveReq = {tt::Ui::SaveRequest::Kind::Save, g_saveAs};
            }
            if (!g_transitSaveTest.empty() && g_saveTestFrame >= 150 && g_saveTestFrame <= 170) {
                // Test: Nahverkehr speichern (150), Stand merken + laden (155), nach dem Laden vergleichen (170)
                const auto signature = [&]() {
                    std::string s;
                    char b[160];
                    for (const auto& [id, st] : transit.stops()) {
                        std::snprintf(b, sizeof(b), "Halt %u %.2f %.2f %.2f %.2f\n", id, st.pos.x, st.pos.y, st.dir.x, st.dir.y);
                        s += b;
                    }
                    for (const auto& [id, l] : transit.lines()) {
                        std::snprintf(b, sizeof(b), "Linie %u Depot %u Farbe %d:", id, l.depot, l.color);
                        s += b;
                        for (uint32_t x : l.stops) s += " " + std::to_string(x);
                        s += "\n";
                    }
                    for (const auto& [id, t] : railway.tracks()) {
                        std::snprintf(b, sizeof(b), "Gleis %u %zu Punkte %.2f %.2f .. %.2f %.2f\n", id, t.path.size(), t.path.front().x,
                                      t.path.front().y, t.path.back().x, t.path.back().y);
                        s += b;
                    }
                    for (const auto& [id, l] : railway.lines()) {
                        std::snprintf(b, sizeof(b), "Zuglinie %u Farbe %d:", id, l.color);
                        s += b;
                        for (uint32_t x : l.stations) s += " " + std::to_string(x);
                        s += "\n";
                    }
                    for (const auto& [id, e] : roads.edges()) {
                        if (e.utilities & tt::RoadNetwork::kUtilityTram) {
                            std::snprintf(b, sizeof(b), "Tramgleis Strasse %u (%.1f %.1f)\n", id, e.path.front().x, e.path.front().y);
                            s += b;
                        }
                    }
                    for (const auto& [id, lot] : lots.lots()) {
                        if (tt::isTransitDepot(lot.civic) || tt::isTrainStation(lot.civic)) {
                            std::snprintf(b, sizeof(b), "Grundstueck %u Typ %d Stufe %d\n", id, static_cast<int>(lot.civic), lot.civicLevel);
                            s += b;
                        }
                    }
                    return s;
                };
                if (g_saveTestFrame == 150) {
                    saveReq = {tt::Ui::SaveRequest::Kind::Save, g_transitSaveTest};
                } else if (g_saveTestFrame == 155) {
                    g_transitSigBefore = signature();
                    std::fprintf(stderr, "[Speichertest] vorher:\n%s", g_transitSigBefore.c_str());
                    saveReq = {tt::Ui::SaveRequest::Kind::Load, g_transitSaveTest};
                } else if (g_saveTestFrame == 170) {
                    const std::string after = signature();
                    if (after == g_transitSigBefore) {
                        std::fprintf(stderr, "[Speichertest] OK: Nahverkehr nach dem Laden gleich (%zu Zeichen)\n", after.size());
                    } else {
                        std::fprintf(stderr, "[Speichertest] FEHLER: nach dem Laden anders:\n%s", after.c_str());
                    }
                }
            }
            if (g_dumpRoads && g_saveTestFrame == 120) {
                for (const auto& [nid, nd] : roads.nodes()) {
                    if (nd.edges.size() < 3) {
                        continue;
                    }
                    std::fprintf(stderr, "[Dump] Knoten %u bei (%.1f, %.1f): Knotenhoehe %.2f, Gelaende %.2f, Stufe %d\n", nid,
                                 nd.position.x, nd.position.y, roads.nodeHeight(nid), terrain.heightAt(nd.position),
                                 terrain.levelAt(nd.position));
                    for (uint32_t eid : nd.edges) {
                        const tt::RoadNetwork::Edge* e = roads.edge(eid);
                        const bool atStart = e->a == nid;
                        const float len = tt::polylineLength(e->path);
                        const float trim = roads.edgeTrim(eid, atStart);
                        const float s = atStart ? trim : len - trim;
                        std::fprintf(stderr, "[Dump]   Strasse %u typ %d spuren %d breite %.1f laenge %.1f trim %.1f: Hoehe am Ende %.2f, 5 m weiter %.2f\n",
                                     eid, static_cast<int>(e->type), e->lanes, e->width, len, trim, roads.heightOnEdge(eid, s),
                                     roads.heightOnEdge(eid, atStart ? s + 5.0f : s - 5.0f));
                    }
                }
            }
            tt::g_watchStage = 13;
            if (const tt::Ui::SaveRequest req = saveReq; req.kind != tt::Ui::SaveRequest::Kind::None) {
                tt::CityRefs city{roads, lots, nature, terrain, traffic};
                std::string error;
                const auto cityReplaced = [&]() {
                    tools.setTool(tt::Tool::None);
                    tools.clearSelection();
                    tools.clearTrafficSelection();
                    construction.clear();
                    emergency.clear();
                    utilities.clear(); // Müllwagen räumt der Verkehr selbst ab
                    cityStats.clear();
                    lots.takeFresh();
                    cityStats.setMoney(tt::kStartBudget); // neue Stadt bzw. alter Stand ohne Geld: Startbudget
                    districts.clear();
                    trade.clear();
                    tools.selectDistrict(0);
                };
                switch (req.kind) {
                case tt::Ui::SaveRequest::Kind::Save: {
                    tt::ViewState v;
                    cameraController.view(v.target, v.yaw, v.pitch, v.distance);
                    v.hour = timeOfDay.hour;
                    {
                        const tt::CityStats::Saved eco = cityStats.save();
                        v.hasEconomy = true;
                        v.money = eco.money;
                        v.earned = eco.earned;
                        v.occupancy = eco.residents;
                        v.sandbox = eco.sandbox;
                        v.hasBudget = eco.hasBudget;
                        v.taxes = eco.taxes;
                        v.loans = eco.loans;
                        v.ages = eco.ages;
                        v.graves = eco.graves;
                        v.hasDistricts = true;
                        v.districts = districts.save();
                        v.hasTransit = true;
                        v.transitStops = transit.stops();
                        v.transitLines = transit.lines();
                        v.hasRail = true;
                        v.railTracks = railway.tracks();
                        v.trainLines = railway.lines();
                        v.hasTrade = true;
                        v.connections = trade.connections();
                        v.hasPaid = true;
                        for (const auto& [k, p] : ledger.paid()) {
                            v.paid[k] = static_cast<float>(p);
                        }
                    }
                    if (tt::saveCity(tt::savePath(req.name), city, v, error)) {
                        ui.setCurrentSave(req.name);
                        ui.setSaveResult("Gespeichert: " + req.name, false);
                    } else {
                        ui.setSaveResult("Speichern fehlgeschlagen: " + error, true);
                    }
                    break;
                }
                case tt::Ui::SaveRequest::Kind::Load: {
                    tt::ViewState v;
                    if (tt::loadCity(tt::savePath(req.name), city, v, error)) {
                        cameraController.setView(v.target, v.yaw, v.pitch, v.distance);
                        if (g_hasView && !g_loadSave.empty() && g_saveTestFrame <= 3) { // Test: Ansicht aus --view
                            cameraController.setView(glm::vec3(g_view[0], 0.0f, g_view[1]), glm::radians(g_view[2]),
                                                     glm::radians(g_view[3]), g_view[4]);
                        }
                        timeOfDay.hour = v.hour;
                        cityReplaced();
                        transit.restore(v.hasTransit ? v.transitStops : std::map<uint32_t, tt::TransitStop>{},
                                        v.hasTransit ? v.transitLines : std::map<uint32_t, tt::TransitLine>{});
                        railway.restore(v.hasRail ? v.railTracks : std::map<uint32_t, tt::RailTrack>{},
                                        v.hasRail ? v.trainLines : std::map<uint32_t, tt::TrainLine>{});
                        if (v.hasDistricts) {
                            districts.restore(v.districts);
                        }
                        if (v.hasTrade) {
                            trade.set(v.connections);
                        }
                        if (v.hasEconomy) {
                            cityStats.restore({v.money, v.earned, v.occupancy, v.occupancyIsFraction, v.sandbox, v.hasBudget, v.taxes, v.loans,
                                              v.ages, v.graves});
                        }
                        if (v.hasPaid) {
                            std::map<uint64_t, double> paid;
                            for (const auto& [k, p] : v.paid) {
                                paid[k] = p;
                            }
                            ledger.setPaid(std::move(paid));
                            ledgerReset = 2;
                        } else {
                            ledgerReset = 1; // alter Stand: alles Vorhandene gilt als bezahlt
                        }
                        ui.setCurrentSave(req.name);
                        ui.setSaveResult("Geladen: " + req.name, false);
                        for (const auto& [node, js] : traffic.junctions()) {
                            std::fprintf(stderr, "[TinyTown] Geladen: Kreuzung %u Regel %s, %zu gesperrt, %zu eigene Phasen\n", node,
                                         tt::junctionRuleName(js.rule), js.forbidden.size(), js.phases.size());
                        }
                    } else {
                        ui.setSaveResult("Laden fehlgeschlagen: " + error, true);
                    }
                    break;
                }
                case tt::Ui::SaveRequest::Kind::Delete:
                    if (tt::deleteSave(tt::savePath(req.name))) {
                        if (ui.currentSave() == req.name) {
                            ui.setCurrentSave("");
                        }
                        ui.setSaveResult("Gelöscht: " + req.name, false);
                    } else {
                        ui.setSaveResult("Löschen fehlgeschlagen", true);
                    }
                    break;
                case tt::Ui::SaveRequest::Kind::NewCity:
                    tt::newCity(city, g_terrainSeed);
                    transit.clear();
                    railway.clear();
                    cityReplaced();
                    cityStats.setSandbox(req.sandbox);
                    ledgerReset = 1;
                    ui.setCurrentSave("");
                    ui.setSaveResult("Neue Stadt begonnen", false);
                    break;
                default: break;
                }
            }

            // Hauptmenü: nach Laden / Neuer Stadt ins Spiel; "Hauptmenü" baut die Teststadt als Kulisse neu auf
            if (menuRequest) {
                menu.close();
                ui.setGameSpeed(1);
            }
            if (menuRebuildTestCity) {
                menuRebuildTestCity = false;
                buildTestScene(roads, lots);
                plantTestForest(nature);
                lots.takeFresh(); // ohne Bauanimation
                ui.setCurrentSave("");
                ui.setGameSpeed(1);
                menu.open(tt::MainMenu::Mode::Main);
            }
            if (!ui.currentSave().empty() && ui.currentSave() != settings.lastSave) {
                settings.lastSave = ui.currentSave(); // für "Weiterspielen"
                if (!noInput) { tt::saveSettings(settings); }
            }
            if (audio) {
                buildSoundWait -= dt;
                if (g_audioTest) { // stumm: nur prüfen, dass Musik dekodiert wird
                    audio->setVolumes(0.0f, 0.0f, 0.0f, 0.0f);
                    static float at = 0.0f;
                    static int report = 0;
                    at += dt;
                    if (at > 2.0f * static_cast<float>(report + 1) && report < 5) {
                        ++report;
                        std::fprintf(stderr, "[Audio-Test] t=%.0f s, Musik: %s\n", at, audio->nowPlaying().c_str());
                        if (report == 3) {
                            audio->skipSong();
                        }
                    }
                }
                audio->update(dt);
            }

            // Zonen (Wohnen / Gewerbe / Industrie): alle paar Spielsekunden entsteht ein Haus, wo Nachfrage ist
            {
                static float zoneTimer = 0.0f;
                zoneTimer += std::min(dt, 0.1f) * simSpeed;
                if (zoneTimer >= 6.0f) {
                    zoneTimer = 0.0f;
                    growRandom = growRandom * 1664525u + 1013904223u;
                    if (lots.developZone(growRandom, cityStats.zoneDemand(), roads, nullptr) && g_statsReport) {
                        const auto d = cityStats.zoneDemand();
                        std::fprintf(stderr, "[Zonen] gebaut (Nachfrage W %.2f G %.2f I %.2f, Waren %.0f %%, Lieferungen %d)\n", d[0], d[1],
                                     d[2], cityStats.goodsSupply() * 100.0f, cityStats.deliveriesDone());
                    }
                }
            }
            if (glm::vec3 jumpTo; ui.takeJump(jumpTo)) { // Klick auf eine Bürger-Meldung
                glm::vec3 t; float yaw, pitch, dist;
                cameraController.view(t, yaw, pitch, dist);
                cameraController.setView(glm::vec3(jumpTo.x, t.y, jumpTo.z), yaw, pitch, std::min(dist, 120.0f));
            }
            // Anschluss an eine Nachbarstadt setzen oder (Klick auf einen bestehenden) entfernen
            if (glm::vec2 cp; tools.takeConnectClick(cp)) {
                if (trade.removeNear(cp, 8.0f)) {
                    ui.setSaveResult("Anschluss entfernt", false);
                } else if (const std::string why = trade.add(cp, 18.0f, roads, &railway); why.empty()) {
                    const tt::Connection& c = trade.connections().back();
                    ui.setSaveResult("Angeschlossen: " + c.town, false);
                    cityStats.pushNoteNear(c.pos, tt::NoteKind::Event, tt::NoteTopic::NewBuilding,
                                           (c.rail ? "Bahn nach " : "Stra\xc3\x9f" "e nach ") + c.town + "!");
                } else {
                    ui.setSaveResult(why, true);
                }
            }
            {
                static uint32_t tradeRoads = 0;
                if (roads.version() != tradeRoads) { // Straßenende abgerissen oder verlängert: Anschluss prüfen
                    tradeRoads = roads.version();
                    trade.validate(roads, &railway);
                }
            }
            // Bürger-Meldung: neuer Industrie-/Gewerbebau oder Ausbau auf die nächste Stufe
            if (const tt::LotCollection::ZoneChange zc = lots.takeZoneChange(); zc.lot != 0) {
                const std::string name = tt::civicInfo(zc.civic).name;
                cityStats.pushNoteNear(zc.center, tt::NoteKind::Event, zc.level > 1 ? tt::NoteTopic::Level : tt::NoteTopic::NewBuilding,
                                       zc.level > 1 ? name + " w\xc3\xa4" "chst: Stufe " + std::to_string(zc.level) + "!"
                                                    : "Neu er\xc3\xb6" "ffnet: " + name + "!");
            }
            if (g_longTest) { // Test: Langzeit-Wirtschaft im Zeitraffer, ein Log je Spielminute
                static int ltFrame = 0;
                static float ltClock = 0.0f, ltNext = 0.0f;
                if (++ltFrame == 240) { // nach dem Laden (--loadsave)
                    // Versorgung überall, Werke + Zonen auf die freien Grundstücke verteilen
                    std::vector<uint32_t> edgeIds;
                    for (const auto& [eid, e] : roads.edges()) {
                        edgeIds.push_back(eid);
                    }
                    for (const uint32_t eid : edgeIds) {
                        roads.setUtilities(eid, tt::RoadNetwork::kUtilityPower | tt::RoadNetwork::kUtilityWater);
                    }
                    std::vector<uint32_t> ids;
                    for (const auto& [id, lot] : lots.lots()) {
                        if (lot.civic == tt::CivicType::None && !lot.plaza) {
                            ids.push_back(id);
                        }
                    }
                    for (size_t k = 0; k < ids.size(); ++k) {
                        if (k == 0) {
                            lots.setCivicType(ids[k], tt::CivicType::PowerCoal, 1, roads);
                        } else if (k == 1) {
                            lots.setCivicType(ids[k], tt::CivicType::WaterWorks, 1, roads);
                        } else if (k == 2 && ids.size() > 12) {
                            lots.setCivicType(ids[k], tt::CivicType::WasteDepot, 2, roads);
                        } else {
                            const size_t j = (k - 2) % 5; // Wohnen, Industrie, Gewerbe, Wohnen, Wohnen
                            const tt::Zone z = j == 1 ? tt::Zone::Industrial : (j == 2 ? tt::Zone::Commercial : tt::Zone::Residential);
                            lots.setZone(ids[k], z, roads);
                        }
                    }
                    ui.setGameSpeed(3);
                    for (const auto& [nid, node] : roads.nodes()) { // Anschluss an eine Nachbarstadt (erstes Straßenende)
                        if (node.edges.size() == 1 && trade.add(node.position, 2.0f, roads, &railway).empty()) {
                            std::fprintf(stderr, "[Langzeit] Anschluss %s bei %.0f %.0f\n", trade.connections().back().town.c_str(), node.position.x, node.position.y);
                            break;
                        }
                    }
                    ltClock = 0.0f;
                    std::fprintf(stderr, "[Langzeit] Start: %zu Grundstuecke, Tempo %.0fx\n", ids.size(), g_simSpeed * 3.0f);
                }
                ltClock += std::min(dt, 0.1f) * simSpeed;
                if (g_longTestGrow && ltFrame > 240) { // Stufen-Test: Gewerbe/Industrie mit Nachfrage ausbauen
                    static float growClock = 0.0f;
                    growClock += std::min(dt, 0.1f) * simSpeed;
                    if (growClock >= 6.0f) {
                        growClock = 0.0f;
                        growRandom = growRandom * 1664525u + 1013904223u;
                        lots.developZone(growRandom, {0.0f, 0.8f, 0.8f}, roads, nullptr);
                    }
                }
                if (ltFrame > 240 && ltClock >= ltNext) {
                    ltNext += 60.0f;
                    int lv[2][4] = {};
                    for (const auto& [id, lot] : lots.lots()) {
                        if (tt::isIndustry(lot.civic) || tt::isCommerce(lot.civic)) {
                            ++lv[tt::isCommerce(lot.civic) ? 1 : 0][std::clamp(lot.civicLevel, 1, 3)];
                        }
                    }
                    const auto& b = cityStats.budget();
                    std::fprintf(stderr, "[Langzeit] min %.0f | Ind S1 %d S2 %d S3 %d | Gew S1 %d S2 %d S3 %d | Steuer W %.0f G %.0f I %.0f, Unterhalt %.0f | %s\n",
                                 ltClock / 60.0f, lv[0][1], lv[0][2], lv[0][3], lv[1][1], lv[1][2], lv[1][3], b.residential, b.commercial,
                                 b.industrial, b.expenses(), cityStats.report().c_str());
                }
            }
            if (g_zoneTest) { // Test: drei vorhandene Grundstücke werden Zonen (W, G, I)
                static int zoneFrame = 0;
                if (++zoneFrame == 30) {
                    int n = 0;
                    for (const auto& [id, lot] : lots.lots()) {
                        if (lot.civic == tt::CivicType::None && !lot.plaza && n < 3) {
                            const tt::Zone z = n == 0 ? tt::Zone::Industrial : (n == 1 ? tt::Zone::Commercial : tt::Zone::Residential);
                            lots.setZone(id, z, roads);
                            glm::vec2 mid(0.0f);
                            for (const glm::vec2 c : lot.corners) {
                                mid += c / static_cast<float>(lot.corners.size());
                            }
                            std::fprintf(stderr, "[Zonen] Grundstueck %u -> %s bei %.0f %.0f\n", id, tt::zoneName(z), mid.x, mid.y);
                            ++n;
                        }
                    }
                }
            }
            tt::g_watchStage = 14;
            // Wachsen von selbst: pro halber Spielstunde stockt ein zufälliges Haus auf
            if (autoGrow && !g_fixedTime) {
                growHours += timeOfDay.speed * std::min(dt, 0.1f) / 60.0f;
                if (growHours >= 0.5f) {
                    growHours = 0.0f;
                    lots.growRandom(growRandom = growRandom * 1664525u + 1013904223u);
                }
            }
            tt::g_watchStage = 15;
            ImDrawData* uiDrawData = ui.endFrame();

            const std::string newTitle = makeTitle(tools, dream);
            if (newTitle != title) {
                title = newTitle;
                SDL_SetWindowTitle(window, title.c_str());
            }

            params.dreamStyle = dream;
            params.time = static_cast<float>(now - start) * 1e-9f;
            if (!roomsReported && renderer.roomsReady()) {
                roomsReported = true;
                std::printf("[TinyTown] Zimmer-Shader fertig nach %.1f s\n", params.time);
                std::fflush(stdout);
            }

            tt::g_watchStage = 16;
            // Tageszeit: Sonne/Mond, Himmel, Laternen
            timeOfDay.advance(std::min(dt, 0.1f));
            const tt::DayLight day = tt::computeDayLight(timeOfDay.hour, dream);
            params.sunDirection = day.lightDir;
            params.sunColor = day.lightColor;
            params.ambient = day.ambient;
            params.night = day.lamps;
            params.skyColor = day.sky;
            // Wetter: wechselt in Spielstunden (wie die Uhr), überblendet weich
            weather.advance(timeOfDay.speed * std::min(dt, 0.1f) * simSpeed / 60.0f);
            const tt::WeatherState ws = weather.state();
            {
                // Wolken: Sonne schwach, Licht von überall (grau und weich), Himmel grau; Sturm dunkler
                const float lum = glm::dot(day.sky, glm::vec3(0.3f, 0.55f, 0.15f));
                const glm::vec3 grey = glm::vec3(lum) * glm::vec3(0.96f, 0.99f, 1.04f);
                params.sunColor = day.lightColor * (1.0f - 0.82f * ws.cloud);
                const float ambLum = glm::dot(day.ambient, glm::vec3(0.3f, 0.55f, 0.15f));
                params.ambient = glm::mix(day.ambient, glm::vec3(ambLum) * glm::vec3(0.97f, 1.0f, 1.05f) * 1.12f,
                                          ws.cloud * 0.7f) * (1.0f - 0.35f * ws.dark);
                params.skyColor = glm::mix(day.sky, grey * 1.05f, ws.cloud) * (1.0f - 0.4f * ws.dark);
                // Nebel: Himmel und Dunst hellgrau (nachts bleibt er dunkel)
                const float fogK = std::clamp(ws.fog / 0.016f, 0.0f, 1.0f);
                params.skyColor = glm::mix(params.skyColor, glm::vec3(lum * 1.2f + 0.02f) * glm::vec3(0.97f, 0.99f, 1.02f), fogK);
            }
            params.snowfall = ws.snowfall;
            params.haze = 0.55f + 0.6f * ws.snowfall; // bei starkem Schneefall verschwimmt die Ferne mehr
            params.wind = ws.wind;
            params.fogDensity = ws.fog;
            params.cloud = ws.cloud;
            windDrift = std::fmod(windDrift + ws.wind * 9.0f * std::min(dt, 0.1f), 20000.0f);
            params.windDrift = windDrift;
            // Folgen des Wetters
            traffic.setWeatherSpeed(ws.trafficSpeed);
            emergency.setWeatherRisk(ws.risk);
            // Solar: Wetter x Tageslicht (Speicher hält nachts ein Viertel)
            utilities.setWeather(ws.solar * (0.25f + 0.75f * (1.0f - day.night)), ws.windPower);
            cityStats.setWeatherMood(ws.mood);
            weatherOutside = ws.outside;
            tt::g_watchStage = 3;
            frameLights.clear();
            if (day.lamps > 0.01f) {
                for (tt::PointLight l : lampLights) {
                    l.intensity *= day.lamps;
                    frameLights.push_back(l);
                }
            }
            // Straßenverkehr: fahren, zeichnen, nachts Scheinwerfer/Rücklichter, Blinker
            // Kamera für den Verkehr: Fahrzeuge tauchen nur außer Sicht auf bzw. verschwinden nur ungesehen
            tt::g_watchStage = 4;
            if (!g_vehicleShow) {
                int vw = 0;
                int vh = 0;
                SDL_GetWindowSize(window, &vw, &vh);
                const float aspect = vh > 0 ? static_cast<float>(vw) / static_cast<float>(vh) : 16.0f / 9.0f;
                traffic.setViewer(tt::cameraProjection(params.camera, aspect) * tt::cameraView(params.camera),
                                  params.camera.eye);
            }
            // Ego-Modus: Autos halten vor dem Spieler
            traffic.setWalker(walker.active() ? std::optional<glm::vec2>(glm::vec2(walker.feet().x, walker.feet().z)) : std::nullopt);
            traffic.update(dt * simSpeed, timeOfDay.hour);
            if (!g_lateRoads.empty()) { // Test: Straße während der Fahrt umbauen
                static float lateT = 0.0f;
                lateT += dt * simSpeed;
                for (LateRoad& r : g_lateRoads) {
                    if (!r.done && lateT >= r.t) {
                        r.done = true;
                        const bool ok = r.remove ? roads.removeRoadAt(r.pts.front())
                                                 : (roads.addRoad(r.pts, static_cast<tt::RoadType>(std::clamp(r.type, 0, 2))), true);
                        std::fprintf(stderr, "[TinyTown] t=%.0f Straße %s: %s\n", lateT, r.remove ? "abgerissen" : "gebaut", ok ? "ok" : "nichts");
                    }
                }
            }
            if (g_overlapCheck) {
                static float olT = 0.0f;
                olT += dt;
                if (olT > 1.0f) {
                    olT = 0.0f;
                    tt::g_watchStage = 400;
                    reportOverlaps(traffic, traffic.views(), params.time);
                    static int stuckTick = 0;
                    if (++stuckTick % 5 == 0) {
                        std::fprintf(stderr, "[Stau] t=%.0f %s\n%s", params.time, traffic.stats().c_str(),
                                     traffic.debugStuck(5.0f).c_str());
                    }
                }
            }
            // Einsätze: Test-Ereignisse kurz nach dem Start auslösen, dann laufen lassen
            if (!emergencyTestsDone && params.time > 1.0f && !g_vehicleShow) {
                emergencyTestsDone = true;
                for (const TestEmergency& t : g_testEmergencies) {
                    const auto kind = static_cast<tt::EventKind>(std::clamp(t.kind, 0, static_cast<int>(tt::EventKind::Count) - 1));
                    const bool ok = emergency.trigger(kind, t.at, lots, traffic);
                    std::fprintf(stderr, "[TinyTown] Einsatz %s bei (%.0f, %.0f): %s\n", tt::eventName(kind), t.at.x, t.at.y,
                                 ok ? "ausgelöst" : "ging nicht");
                }
                for (const tt::EventMarker& m : emergency.markers()) {
                    std::fprintf(stderr, "[TinyTown]   %s: Symbol bei (%.1f, %.1f, %.1f)\n", tt::eventName(m.kind),
                                 m.position.x, m.position.y, m.position.z);
                }
            }
            tt::g_watchStage = 5;
            if (!g_vehicleShow) {
                tt::g_watchStage = 300; // Einsätze
                emergency.update(std::min(dt * simSpeed, 0.1f * simSpeed), params.time, lots, traffic);
                tt::g_watchStage = 301; // Versorgung (Netze, Müllwagen)
                utilities.update(std::min(dt * simSpeed, 0.1f * simSpeed), roads, lots, traffic);
                tt::g_watchStage = 303; // Nahverkehr
                for (glm::vec2 p : g_testTramTracks) { // Test: Gleise
                    if (const uint32_t eid = roads.edgeAt(p)) {
                        roads.setUtilities(eid, static_cast<uint8_t>(roads.edge(eid)->utilities | tt::RoadNetwork::kUtilityTram));
                    }
                }
                g_testTramTracks.clear();
                for (const auto& pts : g_testRails) {
                    if (railway.addTrack(pts, std::vector<bool>(pts.size(), true)) == 0) {
                        std::fprintf(stderr, "[Zug] Gleis nicht gebaut\n");
                    }
                }
                g_testRails.clear();
                for (const auto& pts : g_testTrainLines) {
                    std::vector<uint32_t> st;
                    for (glm::vec2 p : pts) {
                        if (const uint32_t s = tt::Railway::stationAt(lots, p)) {
                            st.push_back(s);
                        }
                    }
                    std::fprintf(stderr, "[Zug] Linie %u (%zu Bahnhöfe)\n", railway.addLine(st), st.size());
                }
                g_testTrainLines.clear();
                if (!g_testBusStops.empty() || !g_testBusLines.empty()) { // Test: Haltestellen + Linien einmal anlegen
                    for (glm::vec2 p : g_testBusStops) {
                        if (transit.addStop(roads, p) == 0) {
                            std::fprintf(stderr, "[Bus] keine Haltestelle bei (%.1f, %.1f) möglich\n", p.x, p.y);
                        }
                    }
                    for (const auto& pts : g_testBusLines) {
                        const uint32_t depot = tt::Transit::depotAt(lots, pts.front());
                        std::vector<uint32_t> ids;
                        for (size_t k = 1; k < pts.size(); ++k) {
                            if (const uint32_t s = transit.stopNear(pts[k], 25.0f)) {
                                ids.push_back(s);
                            }
                        }
                        const uint32_t line = transit.addLine(depot, ids);
                        std::fprintf(stderr, "[Bus] Linie %u: Busbahnhof %u, %zu Haltestellen\n", line, depot, ids.size());
                    }
                    g_testBusStops.clear();
                    g_testBusLines.clear();
                }
                transit.update(std::min(dt * simSpeed, 0.1f * simSpeed), traffic, lots);
                cityStats.addMoney(transit.takeIncome());
                railway.update(std::min(dt * simSpeed, 0.1f * simSpeed), lots, roads, traffic);
                cityStats.addMoney(railway.takeIncome());
                {   // Nahverkehr wirkt auf die Stadt: Wert Nahverkehr, weniger Autos, Stau-Karte (alle 2 s)
                    static float transitFx = 0.0f;
                    transitFx -= dt * simSpeed;
                    if (transitFx <= 0.0f) {
                        transitFx = 2.0f;
                        std::vector<std::pair<glm::vec2, float>> src;
                        for (const auto& [lid, line] : transit.lines()) {
                            for (uint32_t sid : line.stops) {
                                if (const tt::TransitStop* st = transit.stop(sid)) {
                                    src.emplace_back(st->pos, 300.0f);
                                }
                            }
                        }
                        for (const auto& [lid, line] : railway.lines()) {
                            for (uint32_t sid : line.stations) {
                                if (const auto p = railway.stationStop(lots, sid)) {
                                    src.emplace_back(*p, 450.0f);
                                }
                            }
                        }
                        cityStats.setTransitSources(std::move(src));
                        cityStats.setJamPoints(traffic.jamSamples());
                        traffic.setTransitShare(cityStats.transitShare());
                    }
                }
                if (g_statsReport && !transit.lines().empty()) {
                    static float nextBusReport = 0.0f;
                    if (params.time >= nextBusReport) {
                        nextBusReport = params.time + 10.0f;
                        for (const auto& [lid, l] : transit.lines()) {
                            float waiting = 0.0f;
                            for (uint32_t s : l.stops) {
                                if (const tt::TransitStop* st = transit.stop(s)) {
                                    waiting += st->waiting;
                                }
                            }
                            std::fprintf(stderr, "[Bus] t=%.0f Linie %u: %zu Busse, %.0f Fahrgäste, %.1f wartend, %.0f €/min\n", params.time, lid, l.buses.size(), l.riders, waiting, transit.incomePerMinute());
                        }
                    }
                }
                tt::g_watchStage = 302; // Stadtwerte
                cityStats.setViewer(params.camera.eye);
                cityStats.update(std::min(dt * simSpeed, 0.1f * simSpeed), roads, lots, nature, utilities, emergency, traffic);
                if (g_statsReport) {
                    static float nextStatsReport = 0.0f;
                    if (params.time >= nextStatsReport) {
                        nextStatsReport = params.time + 10.0f;
                        std::fprintf(stderr, "[Stadt] t=%.0f s %s\n", params.time, cityStats.report().c_str());
                    }
                }
                if (g_utilReport) {
                    static float nextUtilReport = 10.0f;
                    if (params.time > nextUtilReport) {
                        nextUtilReport += 10.0f;
                        std::fprintf(stderr, "[Versorgung] t=%.0f s %s\n", params.time, utilities.report().c_str());
                    }
                }
                tt::g_watchStage = 1; // Zeichnen usw.
                for (const tt::PointLight& l : emergency.lights(params.time)) {
                    frameLights.push_back(l);
                }
                tt::g_watchStage = 27;
                if (!g_testEmergencies.empty()) {
                    static float nextEmergencyReport = 5.0f;
                    if (params.time > nextEmergencyReport) {
                        nextEmergencyReport += 5.0f;
                        for (const tt::EventMarker& m : emergency.markers()) {
                            std::string status = m.status;
                            std::replace(status.begin(), status.end(), '\n', ';');
                            std::fprintf(stderr, "[TinyTown] t=%.0f s %s Feuer %.2f: %s\n", params.time, tt::eventName(m.kind),
                                         m.fire, status.c_str());
                        }
                    }
                }
            }
            {
                for (auto& list : vehicleData) {
                    list.clear();
                }
                vehicleGlow.clear();
                const float night = day.lamps;
                const bool blinkOn = std::fmod(params.time, 0.8f) < 0.42f;
                const glm::vec3 up(0.0f, 1.0f, 0.0f);
                auto glow = [&](glm::vec3 p, float size, glm::vec3 color, float seed) {
                    vehicleGlow.push_back({glm::scale(glm::translate(glm::mat4(1.0f), p), glm::vec3(size)),
                                           glm::vec4(color, seed)});
                };
                tt::g_watchStage = 21;
                std::vector<tt::VehicleView> allViews = traffic.views();
                railway.appendViews(allViews);
                if (audio) { // Stadtgeräusche je nach Kamera
                    tt::Soundscape::Input si;
                    si.eye = params.camera.eye;
                    si.target = params.camera.target;
                    si.distance = walker.active() ? 2.0f : cameraController.distance();
                    si.hour = timeOfDay.hour;
                    si.paused = ui.gameSpeed() == 0.0f;
                    si.walking = walker.active();
                    const glm::vec3 feet = walker.feet();
                    si.walkSpeed = dt > 0.0f ? glm::length(glm::vec2(feet.x - lastFeet.x, feet.z - lastFeet.z)) / dt : 0.0f;
                    lastFeet = feet;
                    static std::vector<glm::vec3> nearPeople;
                    static std::vector<float> nearFeet;
                    nearPeople.clear();
                    nearFeet.clear();
                    const glm::vec3 c = walker.active() ? feet : params.camera.target;
                    people.collectNear(glm::vec2(c.x, c.z), 30.0f, nearPeople, nearFeet);
                    si.peopleNear = static_cast<int>(nearPeople.size());
                    si.vehicles = &allViews;
                    si.crossings = &railway.crossings();
                    si.wind = ws.wind;
                    soundscape.update(*audio, si, dt);
                }
                tt::g_watchStage = 22;
                for (const tt::VehicleView& v : allViews) {
                    // weit rausgezoomt: Fahrzeuge in großer Entfernung sind kleiner als ein Bildpunkt
                    if (glm::distance(glm::vec3(v.transform[3]), params.camera.eye) > 1500.0f) {
                        continue;
                    }
                    const int model = std::clamp(v.model, 0, static_cast<int>(vehicleData.size()) - 1);
                    vehicleData[static_cast<size_t>(model)].push_back(
                        {v.transform, glm::vec4(static_cast<float>(v.palette), 0.0f, 0.0f, 0.0f)});
                    if (v.siren) {
                        // Blaulicht: linke und rechte Haube blinken abwechselnd (Doppelblitz), Schein auf die Umgebung
                        const float ph = std::fmod(params.time * 1.6f + static_cast<float>(v.id % 7) * 0.13f, 1.0f);
                        const auto& pts = beaconPoints[static_cast<size_t>(model)];
                        for (size_t b = 0; b < pts.size(); ++b) {
                            const float local = std::fmod(ph + static_cast<float>(b) * 0.5f, 1.0f);
                            const bool flash = local < 0.09f || (local > 0.16f && local < 0.25f);
                            if (!flash) {
                                continue;
                            }
                            const glm::vec3 wp = glm::vec3(v.transform * glm::vec4(pts[b], 1.0f));
                            glow(wp, 1.1f, glm::vec3(0.25f, 0.45f, 1.0f) * 1.6f, -0.53f);
                            tt::PointLight bl;
                            bl.position = wp + glm::vec3(0.0f, 0.3f, 0.0f);
                            bl.radius = 11.0f;
                            bl.color = glm::vec3(0.2f, 0.4f, 1.0f);
                            bl.intensity = 10.0f + 22.0f * night;
                            frameLights.push_back(bl);
                        }
                    }
                    if (v.parked) {
                        continue; // abgestellt: Licht aus
                    }
                    const glm::vec3 pos(v.transform[3]);
                    const glm::vec3 f = v.forward;
                    const glm::vec3 r = v.right;
                    const float halfL = v.length * 0.5f;
                    const float lightY = tt::vehicleModels()[static_cast<size_t>(model)].lightHeight;
                    const float lightX = v.width * 0.5f - 0.28f;
                    const float seed = std::fmod(std::abs(pos.x * 0.37f + pos.z * 0.71f), 1.0f);
                    if (night > 0.01f) {
                        // Scheinwerfer: Lichtkegel nach vorn auf die Straße
                        tt::PointLight head;
                        head.position = pos + f * (halfL + 0.2f) + up * (lightY + 0.35f);
                        head.radius = 18.0f;
                        head.color = glm::vec3(1.0f, 0.92f, 0.78f);
                        head.intensity = 42.0f * night;
                        head.direction = glm::normalize(f - up * 0.16f);
                        head.cone = std::cos(glm::radians(30.0f));
                        frameLights.push_back(head);
                        // Rücklichter: schwacher roter Schein auf die Fahrbahn
                        tt::PointLight tail;
                        tail.position = pos - f * (halfL + 0.5f) + up * (lightY + 0.1f);
                        tail.radius = 4.0f;
                        tail.color = glm::vec3(1.0f, 0.06f, 0.04f);
                        tail.intensity = (v.braking ? 6.0f : 2.5f) * night;
                        frameLights.push_back(tail);
                        for (float side : {-1.0f, 1.0f}) {
                            glow(pos + f * (halfL + 0.02f) + r * (side * lightX) + up * lightY, 0.6f,
                                 glm::vec3(1.0f, 0.94f, 0.82f), seed);
                            glow(pos - f * (halfL + 0.02f) + r * (side * lightX) + up * (lightY + 0.08f),
                                 v.braking ? 0.62f : 0.36f, glm::vec3(1.0f, 0.08f, 0.05f) * (v.braking ? 1.3f : 0.8f),
                                 seed);
                        }
                    } else if (v.braking) {
                        for (float side : {-1.0f, 1.0f}) {
                            glow(pos - f * (halfL + 0.02f) + r * (side * lightX) + up * (lightY + 0.08f), 0.45f,
                                 glm::vec3(1.0f, 0.08f, 0.05f), -(0.01f + seed));
                        }
                    }
                    if (v.indicator != 0 && blinkOn) {
                        const glm::vec3 side = r * (static_cast<float>(v.indicator) * (v.width * 0.5f - 0.05f));
                        const glm::vec3 amber(1.0f, 0.5f, 0.06f);
                        glow(pos + f * (halfL - 0.05f) + side + up * lightY, 0.5f, amber, -(0.01f + seed));
                        glow(pos - f * (halfL - 0.05f) + side + up * (lightY + 0.08f), 0.5f, amber, -(0.01f + seed));
                    }
                }
                if (g_vehicleShow) {
                    // Ausstellung: alle Modelle im Raster (5 Spalten), Front schräg zur Kamera, Farbe nach Katalog
                    for (size_t k = 0; k < vehicleData.size(); ++k) {
                        const float col = static_cast<float>(k % 5);
                        const float row = static_cast<float>(k / 5);
                        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3((col - 2.0f) * 7.0f, 0.04f, (row - 1.5f) * 11.0f));
                        m = glm::rotate(m, 0.6f, glm::vec3(0, 1, 0));
                        const float pick = std::fmod(static_cast<float>(k) * 0.618f + 0.13f, 1.0f);
                        const int pal = tt::pickVehiclePalette(tt::vehicleModels()[k], pick);
                        vehicleData[k].push_back({m, glm::vec4(static_cast<float>(pal), 0, 0, 0)});
                    }
                }
                tt::g_watchStage = 23;
                for (size_t k = 0; k < vehicleInstances.size(); ++k) {
                    renderer.updateInstances(vehicleInstances[k], vehicleData[k]);
                }
                // Schiebetüren an Haltestellen und Bahnhöfen: Flügel treten heraus und schieben auseinander
                {
                    for (auto& list : transitDoorData) {
                        list.clear();
                    }
                    std::vector<tt::VehicleView> doorViews = allViews;
                    if (g_vehicleShow && g_doorShow >= 0.0f) { // Ausstellung: Türen beider Seiten offen
                        doorViews.clear();
                        for (size_t k = 0; k < vehicleData.size(); ++k) {
                            for (const tt::InstanceData& d : vehicleData[k]) {
                                for (float sd : {1.0f, -1.0f}) {
                                    tt::VehicleView q;
                                    q.model = static_cast<int>(k);
                                    q.transform = d.model;
                                    q.palette = static_cast<int>(d.color.x);
                                    q.doorsOpen = g_doorShow;
                                    q.doorSide = sd;
                                    doorViews.push_back(q);
                                }
                            }
                        }
                    }
                    for (const tt::VehicleView& v : doorViews) {
                        if (v.doorsOpen <= 0.0f || v.model < 0 || static_cast<size_t>(v.model) >= transitDoorParts.size()) {
                            continue;
                        }
                        const size_t model = static_cast<size_t>(v.model);
                        const TransitDoorParts& td = transitDoorParts[model];
                        const int side = v.doorSide > 0.0f ? 0 : 3;
                        if (!td.has[side]) {
                            continue;
                        }
                        const float out = std::min(1.0f, v.doorsOpen * 3.0f) * 0.06f * v.doorSide;      // erst heraus
                        const float slide = std::clamp(v.doorsOpen * 1.4f - 0.4f, 0.0f, 1.0f) * td.slide; // dann zur Seite
                        const glm::vec4 pal(static_cast<float>(v.palette), 0, 0, 0);
                        transitDoorData[model * 6 + static_cast<size_t>(side)].push_back({v.transform, pal});
                        // Flügel a liegt vorn (Modell +Z), schiebt nach vorn; b nach hinten
                        for (int k = 1; k <= 2; ++k) {
                            if (!td.has[side + k]) {
                                continue;
                            }
                            const glm::vec3 off(out, 0.0f, k == 1 ? slide : -slide);
                            transitDoorData[model * 6 + static_cast<size_t>(side + k)].push_back(
                                {v.transform * glm::translate(glm::mat4(1.0f), off), pal});
                        }
                    }
                    for (size_t m = 0; m < transitDoorParts.size(); ++m) {
                        for (int k = 0; k < 6; ++k) {
                            if (transitDoorParts[m].has[k]) {
                                renderer.updateInstances(transitDoorParts[m].inst[k], transitDoorData[m * 6 + static_cast<size_t>(k)]);
                            }
                        }
                    }
                }
                // Offene Autotüren (Leute steigen ein/aus; Stand vom letzten Bild)
                {
                    for (auto& list : carDoorData) {
                        list.clear();
                    }
                    auto addDoor = [&](size_t model, const glm::mat4& car, float sideSign, float open, float pal) {
                        const CarDoorParts& cd = carDoorParts[model];
                        const int k = sideSign > 0.0f ? 0 : 1;
                        if (cd.piece[k] < 0) {
                            return;
                        }
                        const glm::vec3 h = cd.hinge[k];
                        // Hinterkante schwenkt nach außen (Seite +x: negative Drehung um y)
                        const float ang = glm::radians(66.0f) * open * (k == 0 ? -1.0f : 1.0f);
                        glm::mat4 m = car * glm::translate(glm::mat4(1.0f), h) *
                                      glm::rotate(glm::mat4(1.0f), ang, glm::vec3(0, 1, 0)) *
                                      glm::translate(glm::mat4(1.0f), -h);
                        carDoorData[model * 4 + static_cast<size_t>(k)].push_back({m, glm::vec4(pal, 0, 0, 0)});
                        if (cd.piece[k + 2] >= 0) {
                            carDoorData[model * 4 + static_cast<size_t>(k + 2)].push_back({car, glm::vec4(pal, 0, 0, 0)});
                        }
                    };
                    if (g_vehicleShow && g_doorShow >= 0.0f) {
                        for (size_t k = 0; k < vehicleData.size(); ++k) {
                            for (const tt::InstanceData& d : vehicleData[k]) {
                                addDoor(k, d.model, 1.0f, g_doorShow, d.color.x);
                                addDoor(k, d.model, -1.0f, g_doorShow * 0.5f, d.color.x);
                            }
                        }
                    } else if (!g_vehicleShow && people.hasModels()) {
                        for (const tt::People::DoorState& ds : people.doorStates()) {
                            for (const tt::VehicleView& v : allViews) {
                                if (v.id != ds.car) {
                                    continue;
                                }
                                const size_t model = static_cast<size_t>(std::clamp(v.model, 0, static_cast<int>(carDoorParts.size()) - 1));
                                const float sideSign = glm::dot(ds.side, glm::vec3(v.transform[0])) >= 0.0f ? 1.0f : -1.0f;
                                addDoor(model, v.transform, sideSign, ds.open, static_cast<float>(v.palette));
                                break;
                            }
                        }
                    }
                    for (size_t m = 0; m < carDoorParts.size(); ++m) {
                        for (int k = 0; k < 4; ++k) {
                            if (carDoorParts[m].piece[k] >= 0) {
                                renderer.updateInstances(carDoorParts[m].inst[k], carDoorData[m * 4 + static_cast<size_t>(k)]);
                            }
                        }
                    }
                }
                // Leute: gehen, schauen, plaudern ... (Gaffer bei Einsätzen)
                if (!people.hasModels() || g_peopleShow) { // ohne Leute: Autos fahren ohne Fahrer-Figur los
                    for (const tt::Traffic::DoorEvent& e : traffic.takeDoorEvents()) {
                        if (!e.arrive) {
                            traffic.driverBoarded(e.car);
                        }
                    }
                }
                if (people.hasModels()) {
                    static bool peopleStarted = false;
                    if (!peopleStarted) {
                        peopleStarted = true;
                        if (g_peopleShow) {
                            people.showcase(g_peopleShowAt);
                        } else if (g_testPeople >= 0) {
                            people.prefill(300, timeOfDay.hour);
                        }
                    }
                    int pw = 0;
                    int ph = 0;
                    SDL_GetWindowSize(window, &pw, &ph);
                    const float pAspect = ph > 0 ? static_cast<float>(pw) / static_cast<float>(ph) : 16.0f / 9.0f;
                    people.setViewer(tt::cameraProjection(params.camera, pAspect) * tt::cameraView(params.camera),
                                     params.camera.eye, params.camera.target);
                    std::vector<glm::vec3> spots;
                    for (const tt::EventMarker& m : emergency.markers()) {
                        spots.push_back(m.position);
                    }
                    if (!g_peopleShow) {
                        // Ein-/Aussteigen: Verkehr meldet Autotüren, Leute melden eingestiegene Fahrer
                        {
                            std::vector<tt::People::CarDoor> doors;
                            for (const tt::Traffic::DoorEvent& e : traffic.takeDoorEvents()) {
                                doors.push_back({e.car, e.arrive, e.door, e.forward});
                            }
                            people.carDoors(doors);
                        }
                        // Einsätze: Leute dazu (Gestürzte, Dieb, Bewohner, Unfallbeteiligte)
                        {
                            std::vector<tt::People::EmergencyInfo> infos;
                            for (const tt::EventMarker& m : emergency.markers()) {
                                tt::People::EmergencyInfo e;
                                e.id = m.id;
                                e.kind = static_cast<int>(m.kind);
                                e.ground = m.ground;
                                e.outward = m.outward;
                                e.focus = m.position - glm::vec3(0.0f, 2.5f, 0.0f);
                                e.medicHere = m.medicHere;
                                e.policeHere = m.policeHere;
                                infos.push_back(e);
                            }
                            people.emergencies(infos, dt * simSpeed);
                        }
                        people.setPlayer(walker.active() ? std::optional<glm::vec2>(glm::vec2(walker.feet().x, walker.feet().z)) : std::nullopt,
                                         walker.velocity());
                        people.update(dt * simSpeed, timeOfDay.hour, allViews, spots);
                        for (uint32_t car : people.takeBoarded()) {
                            traffic.driverBoarded(car);
                        }
                        if (g_watchAct >= 0) { // Test: Kamera folgt
                            static uint32_t watchId = 0;
                            glm::vec3 wp;
                            if (people.watchPos(static_cast<tt::Activity>(g_watchAct), watchId, wp)) {
                                static uint32_t lastId = 0;
                                if (watchId != lastId) {
                                    lastId = watchId;
                                    std::fprintf(stderr, "[Leute] Kamera folgt Person %u bei %.1f, %.1f (t=%.0f s)\n", watchId, wp.x, wp.z, params.time);
                                }
                                cameraController.setView(wp, glm::radians(g_view[2]), glm::radians(g_view[3]), g_view[4]);
                            }
                        }
                        traffic.setZebraBusy(people.zebraBusy());
                    } else {
                        people.update(dt, timeOfDay.hour, {}, {});
                    }
                    for (auto& list : peopleData) {
                        list.clear();
                    }
                    peopleBones.clear();
                    people.buildDraw(peopleData, peopleBones, peopleSkinBase, 220.0f);
                    for (size_t k = 0; k < peopleInstances.size() && k < peopleData.size(); ++k) {
                        renderer.updateInstances(peopleInstances[k], peopleData[k]);
                    }
                    static float peopleReport = 5.0f;
                    if ((g_testPeople >= 0 || g_peopleShow || g_peopleLog) && params.time > peopleReport) {
                        peopleReport += 5.0f;
                        std::fprintf(stderr, "[Leute] t=%.0f %s\n", params.time, people.stats().c_str());
                    }
                }
                // Ampeln: leuchtende Lampe als Leuchtstern (auch tagsüber), nachts mit farbigem Schein
                tt::g_watchStage = 24;
                syncTrafficProps();
                tt::g_watchStage = 25;
                for (const tt::SignalLamp& lamp : traffic.signalLamps()) {
                    glow(lamp.position, 0.42f, lamp.color * 1.4f, -0.37f);
                    if (night > 0.01f) {
                        tt::PointLight l;
                        l.position = lamp.position + glm::vec3(0.0f, -0.2f, 0.0f);
                        l.radius = 5.0f;
                        l.color = lamp.color;
                        l.intensity = 3.0f * night;
                        frameLights.push_back(l);
                    }
                }
                tt::g_watchStage = 26;
                renderer.updateInstances(vehicleGlowInstances, vehicleGlow);
                if (g_testTraffic >= 0) {
                    static float nextReport = 5.0f;
                    if (params.time > nextReport) {
                        nextReport += 5.0f;
                        std::fprintf(stderr, "[TinyTown] Verkehr t=%.0f s: %s\n", params.time, traffic.stats().c_str());
                    }
                }
            }
            // Taschenlampe im Ego-Modus (vorne einsortiert, damit sie im Lichtraster immer Platz hat)
            walkNight = day.lamps;
            if (walker.active() && walker.lampOn(day.lamps)) {
                const glm::vec3 f = walker.forward();
                const glm::vec3 r = glm::normalize(glm::cross(f, glm::vec3(0.0f, 1.0f, 0.0f)));
                tt::PointLight lamp;
                lamp.position = walker.eye() + r * 0.22f - glm::vec3(0.0f, 0.35f, 0.0f) + f * 0.25f;
                lamp.radius = 30.0f;
                lamp.color = glm::vec3(1.0f, 0.95f, 0.86f);
                lamp.intensity = 38.0f;
                lamp.direction = f;
                lamp.cone = std::cos(glm::radians(23.0f));
                frameLights.insert(frameLights.begin(), lamp);
            }
            params.lights = frameLights;

            tt::g_watchStage = 17;
            // Bauanimation: frisch gebaute Häuser bekommen eine Baustelle
            for (const auto& fresh : lots.takeFresh()) {
                for (const auto& hit : lots.houseHits()) {
                    if (hit.lot == fresh.lot &&
                        (fresh.house == tt::LotCollection::kAllHouses || hit.house == fresh.house)) {
                        construction.start(hit, params.time);
                    }
                }
            }
            tt::g_watchStage = 18;
            construction.update(params.time);
            {
                // Baustaub und Einsatz-Effekte (Flammen, Rauch, Löschwasser) teilen sich die Partikel
                std::vector<tt::InstanceData> fx = emergency.particles(params.time);
                if (construction.active() || constructionShown) {
                    renderer.updateMesh(scaffoldMesh, construction.scaffold(params.time));
                    const std::vector<tt::InstanceData> dust = construction.dust(params.time);
                    fx.insert(fx.end(), dust.begin(), dust.end());
                    constructionShown = construction.active();
                }
                static bool fxShown = false;
                if (!fx.empty() || fxShown) {
                    renderer.updateInstances(dustInstances, fx);
                    fxShown = !fx.empty();
                }
            }
            tt::g_watchStage = 19;
            buildSites = construction.shaderSites(params.time);
            params.buildSites = buildSites;
            params.bones = peopleBones;
            updateGround(glm::vec2(params.camera.target.x, params.camera.target.z));
            params.ground = groundMap;
            params.groundInfo = groundInfo;
            // Übersichtskarte (Zufriedenheit usw.): neu bei anderer Karte, neuen Werten (alle ~2 s) oder 24 m Kamerafahrt
            {
                static std::vector<float> overlayMap;
                static glm::vec4 overlayInfo(0.0f);
                static int overlayFor = -1;
                static uint32_t overlayVersion = 0;
                static glm::ivec2 overlayCenter(-1000000);
            {   // Stau-Karte: jede Spur als scharfes Farbband auf der Fahrbahn (grün fließt .. rot steht), jede Sekunde neu
                const bool want = ui.statMap() == tt::StatMap::Jam;
                jamMeshTimer -= dt;
                if (want && jamMeshTimer <= 0.0f) {
                    jamMeshTimer = 1.0f;
                    tt::MeshData m;
                    for (const tt::Traffic::JamLane& l : traffic.jamLanes()) {
                        const float j = std::clamp(l.jam * 1.6f, 0.0f, 1.0f);
                        const glm::vec3 col = j < 0.5f ? glm::mix(glm::vec3(0.15f, 0.75f, 0.25f), glm::vec3(0.98f, 0.82f, 0.15f), j * 2.0f)
                                                       : glm::mix(glm::vec3(0.98f, 0.82f, 0.15f), glm::vec3(0.90f, 0.15f, 0.10f), j * 2.0f - 1.0f);
                        for (size_t k = 0; k + 1 < l.pts.size(); ++k) {
                            const glm::vec3 a = l.pts[k];
                            const glm::vec3 b = l.pts[k + 1];
                            glm::vec2 d(b.x - a.x, b.z - a.z);
                            const float len = glm::length(d);
                            if (len < 1e-3f) {
                                continue;
                            }
                            d /= len;
                            const glm::vec3 r(-d.y * 1.3f, 0.0f, d.x * 1.3f);
                            const uint32_t base = static_cast<uint32_t>(m.vertices.size());
                            for (const glm::vec3& q : {a - r, a + r, b + r, b - r}) {
                                m.vertices.push_back({q + glm::vec3(0.0f, 0.08f, 0.0f), glm::vec3(0, 1, 0), col,
                                                      tt::materialValue(tt::Material::CarPaint)}); // ohne Schnee
                            }
                            for (uint32_t ix : {0u, 1u, 2u, 0u, 2u, 3u, 0u, 2u, 1u, 0u, 3u, 2u}) {
                                m.indices.push_back(base + ix);
                            }
                        }
                    }
                    renderer.updateMesh(jamMesh, m);
                    jamMeshShown = true;
                } else if (!want && jamMeshShown) {
                    renderer.updateMesh(jamMesh, {});
                    jamMeshShown = false;
                }
            }
                const tt::StatMap map = ui.statMap();
                if (map == tt::StatMap::None || map == tt::StatMap::Jam) { // Stau: eigene Bänder statt Raster
                    overlayFor = -1;
                    params.overlay = {};
                    params.overlayInfo = glm::vec4(0.0f);
                } else {
                    // Zellgröße wächst mit der Entfernung (weit rausgezoomt deckt die Karte die ganze Stadt ab)
                    float kOverlayCell = 6.0f;
                    while (kOverlayCell * static_cast<float>(tt::kOverlaySide) < cameraController.distance() * 2.2f && kOverlayCell < 200.0f) {
                        kOverlayCell *= 2.0f;
                    }
                    const float overlaySnap = kOverlayCell * 4.0f;
                    static float overlayCellFor = 0.0f;
                    static float pendingCell = 6.0f;
                    const glm::vec2 t(params.camera.target.x, params.camera.target.z);
                    const glm::ivec2 c(static_cast<int>(std::floor(t.x / overlaySnap)), static_cast<int>(std::floor(t.y / overlaySnap)));
                    // Neu rechnen in Stücken (je Bild 16 Zeilen, ~4 ms), fertig wird ausgetauscht: kein Ruckeln
                    static std::vector<float> pendingMap;
                    static int pendingRow = -1;
                    static glm::ivec2 pendingCenter(0);
                    static glm::vec2 pendingOrigin(0.0f);
                    const bool mapChanged = overlayFor != static_cast<int>(map);
                    if (mapChanged || overlayVersion != cityStats.version() || c != overlayCenter || overlayCellFor != kOverlayCell) {
                        overlayCellFor = kOverlayCell;
                        pendingCell = kOverlayCell;
                        if (mapChanged) {
                            overlayMap.clear(); // alte Karte nicht mehr zeigen
                        }
                        overlayFor = static_cast<int>(map);
                        overlayVersion = cityStats.version();
                        overlayCenter = c;
                        pendingRow = 0;
                        pendingCenter = c;
                    }
                    if (pendingRow >= 0) {
                        const auto mapT0 = std::chrono::steady_clock::now();
                        const int side = static_cast<int>(tt::kOverlaySide);
                        const int rows = overlayMap.empty() ? side : 16; // erste Karte gleich ganz
                        cityStats.buildMap(map, (glm::vec2(pendingCenter) + 0.5f) * pendingCell * 4.0f, side, pendingCell, pendingMap,
                                           pendingOrigin, pendingRow, pendingRow + rows);
                        pendingRow += rows;
                        if (g_statsReport) {
                            std::fprintf(stderr, "[Stadt] Karte %s Zeilen bis %d: %.1f ms\n", tt::statMapName(map), pendingRow,
                                         std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mapT0).count());
                        }
                        if (pendingRow >= side) {
                            pendingRow = -1;
                            overlayMap.swap(pendingMap);
                            overlayInfo = glm::vec4(pendingOrigin.x, pendingOrigin.y, pendingCell, static_cast<float>(side));
                        }
                    }
                    params.overlay = overlayMap;
                    params.overlayInfo = overlayMap.empty() ? glm::vec4(0.0f) : overlayInfo;
                }
            }

            tt::g_watchStage = 20;
            renderer.drawFrame(params, scene, uiDrawData);
        }
    } // Renderer und Vulkan-Kontext vor dem Fenster zerstören

    SDL_DestroyWindow(window);
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    bool testScene = false;
    bool noInput = false; // für automatische Screenshots: Maus/Tastatur ignorieren
    bool styleTest = false; // Stil-Test: Häuser aus dem Blender-Kit
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--skeltest") == 0) {
            // Test: gerades Skelett eines Vielecks (x y x y ...) ausgeben und beenden
            tt::Polyline poly;
            for (int k = i + 1; k + 1 < argc; k += 2) {
                poly.emplace_back(std::strtof(argv[k], nullptr), std::strtof(argv[k + 1], nullptr));
            }
            std::vector<std::vector<glm::vec3>> faces;
            const bool ok = tt::straightSkeleton(poly, faces);
            std::fprintf(stderr, "Skelett %s, %zu Flächen\n", ok ? "ok" : "fehlgeschlagen", faces.size());
            for (size_t f = 0; f < faces.size(); ++f) {
                std::fprintf(stderr, "Fläche %zu:", f);
                for (const glm::vec3& p : faces[f]) {
                    std::fprintf(stderr, " (%.2f %.2f h%.2f)", p.x, p.z, p.y);
                }
                std::fprintf(stderr, "\n");
            }
            return 0;
        }
        if (std::strcmp(argv[i], "--testscene") == 0) {
            testScene = true;
        } else if (std::strcmp(argv[i], "--menu") == 0) { // Hauptmenü wie beim normalen Start (Test)
            g_menu = true;
        } else if (std::strcmp(argv[i], "--menupage") == 0 && i + 1 < argc) { // Test: Seite (1 Neu, 2 Laden, 3-5 Einstellungen)
            g_menu = true;
            g_menuPage = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--menupause") == 0) { // Test: Pause-Menü statt Startbildschirm
            g_menu = true;
            g_menuPause = true;
        } else if (std::strcmp(argv[i], "--mute") == 0) { // ohne Ton (Tests)
            g_mute = true;
        } else if (std::strcmp(argv[i], "--sound") == 0) { // Ton auch bei Test-Starts
            g_sound = true;
        } else if (std::strcmp(argv[i], "--audiotest") == 0) { // stumm: Musik-Dekoder prüfen
            g_audioTest = true;
        } else if (std::strcmp(argv[i], "--noinput") == 0) {
            noInput = true;
        } else if (std::strcmp(argv[i], "--styletest") == 0) {
            styleTest = true;
        } else if (std::strcmp(argv[i], "--selectdemo") == 0) {
            g_selectDemo = true;
        } else if (std::strcmp(argv[i], "--selectblock") == 0) {
            g_selectDemo = true;
            g_selectBlock = true;
        } else if (std::strcmp(argv[i], "--selfloors") == 0 && i + 1 < argc) {
            g_selFloors = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--selupgrade") == 0 && i + 1 < argc) {
            g_selUpgrade = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--selruin") == 0) {
            g_selRuin = true;
        } else if (std::strcmp(argv[i], "--housepage") == 0 && i + 1 < argc) {
            g_housePage = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--walktest") == 0) {
            g_walkTest = true;
        } else if (std::strcmp(argv[i], "--roadtest") == 0) {
            g_roadTest = true;
        } else if (std::strcmp(argv[i], "--cities") == 0) {
            g_cityTest = true;
        } else if (std::strcmp(argv[i], "--gardenkind") == 0 && i + 2 < argc) {
            g_gardenKind = std::atoi(argv[++i]);
            g_gardenLevel = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--terrainraise") == 0 && i + 4 < argc) {
            g_terrainRaise.emplace_back(std::atof(argv[i + 1]), std::atof(argv[i + 2]), std::atof(argv[i + 3]), std::atof(argv[i + 4]));
            i += 4;
        } else if (std::strcmp(argv[i], "--terrainseed") == 0 && i + 1 < argc) {
            g_terrainSeed = static_cast<uint32_t>(std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--lotcurve") == 0) {
            g_lotPreviewCurve = true;
        } else if (std::strcmp(argv[i], "--lotsweep") == 0 && i + 2 < argc) {
            g_lotSweep.x = static_cast<float>(std::atof(argv[++i]));
            g_lotSweep.y = static_cast<float>(std::atof(argv[++i]));
        } else if (std::strcmp(argv[i], "--lotpreview") == 0) {
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                g_lotPreview.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--fill") == 0 && i + 3 < argc) {
            g_testFills.emplace_back(std::atof(argv[i + 1]), std::atof(argv[i + 2]), std::atof(argv[i + 3]));
            i += 3;
        } else if (std::strcmp(argv[i], "--road") == 0 && i + 1 < argc) {
            g_testRoads.push_back({std::atoi(argv[++i]), {}});
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                g_testRoads.back().second.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if ((std::strcmp(argv[i], "--roadat") == 0 || std::strcmp(argv[i], "--removeat") == 0) && i + 1 < argc) {
            const bool rem = std::strcmp(argv[i], "--removeat") == 0;
            LateRoad r{static_cast<float>(std::atof(argv[++i])), 1, {}, rem, false};
            if (!rem && i + 1 < argc) {
                r.type = std::atoi(argv[++i]);
            }
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                r.pts.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
            if (!r.pts.empty()) {
                g_lateRoads.push_back(r);
            }
        } else if (std::strcmp(argv[i], "--latelot") == 0) {
            g_testLotsLate.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                g_testLotsLate.back().emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--line") == 0 && i + 3 < argc) {
            TestLine l;
            l.bits = std::atoi(argv[++i]);
            l.at.x = std::strtof(argv[++i], nullptr);
            l.at.y = std::strtof(argv[++i], nullptr);
            g_testLines.push_back(l);
        } else if (std::strcmp(argv[i], "--rail") == 0 || std::strcmp(argv[i], "--trainline") == 0) {
            auto& list = std::strcmp(argv[i], "--rail") == 0 ? g_testRails : g_testTrainLines;
            list.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                const float x = std::strtof(argv[++i], nullptr);
                const float z = std::strtof(argv[++i], nullptr);
                list.back().emplace_back(x, z);
            }
        } else if (std::strcmp(argv[i], "--tramtrack") == 0 && i + 2 < argc) {
            const float x = std::strtof(argv[++i], nullptr);
            const float z = std::strtof(argv[++i], nullptr);
            g_testTramTracks.emplace_back(x, z);
        } else if (std::strcmp(argv[i], "--busstop") == 0 && i + 2 < argc) {
            const float x = std::strtof(argv[++i], nullptr);
            const float z = std::strtof(argv[++i], nullptr);
            g_testBusStops.emplace_back(x, z);
        } else if (std::strcmp(argv[i], "--busline") == 0) {
            g_testBusLines.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                g_testBusLines.back().emplace_back(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--lineall") == 0 && i + 1 < argc) {
            g_lineAll = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--utilreport") == 0) {
            g_utilReport = true;
        } else if (std::strcmp(argv[i], "--statmap") == 0 && i + 1 < argc) {
            g_statMap = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--statsreport") == 0) {
            g_statsReport = true;
        } else if (std::strcmp(argv[i], "--costtest") == 0) {
            g_costTest = true;
        } else if (std::strcmp(argv[i], "--longtest") == 0) {
            g_longTest = true;
            g_simSpeed = 8.0f;
            if (i + 1 < argc && std::strcmp(argv[i + 1], "grow") == 0) {
                g_longTestGrow = true;
                ++i;
            }
        } else if (std::strcmp(argv[i], "--zonetest") == 0) {
            g_zoneTest = true;
        } else if (std::strcmp(argv[i], "--panels") == 0) {
            g_panels = true; // Test: Haushalt und Statistik offen
        } else if (std::strcmp(argv[i], "--sandbox") == 0) {
            g_sandbox = true;
        } else if (std::strcmp(argv[i], "--moverate") == 0 && i + 1 < argc) {
            g_moveRate = static_cast<float>(std::strtod(argv[++i], nullptr));
        } else if (std::strcmp(argv[i], "--money") == 0 && i + 1 < argc) {
            g_startMoney = std::strtod(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--utilview") == 0) {
            g_utilView = true;
        } else if (std::strcmp(argv[i], "--garbagerate") == 0 && i + 1 < argc) {
            g_garbageRate = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--garbagefill") == 0 && i + 1 < argc) {
            g_garbageFill = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--civic") == 0 && i + 4 < argc) {
            TestCivic c;
            c.type = std::atoi(argv[++i]);
            c.level = std::atoi(argv[++i]);
            c.style = std::atoi(argv[++i]);
            c.addons = std::atoi(argv[++i]);
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                c.pts.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
            g_testCivics.push_back(c);
        } else if (std::strcmp(argv[i], "--district") == 0 && i + 1 < argc) {
            std::pair<int, std::vector<glm::vec2>> d;
            d.first = std::atoi(argv[++i]);
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                d.second.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
            g_testDistricts.push_back(d);
        } else if (std::strcmp(argv[i], "--districtclaim") == 0 && i + 1 < argc) {
            g_districtClaim = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--districtsel") == 0 && i + 1 < argc) {
            g_districtSel = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--roaddrag") == 0 && i + 4 < argc) {
            glm::vec4 d;
            for (int k = 0; k < 4; ++k) {
                d[k] = static_cast<float>(std::atof(argv[++i]));
            }
            g_testRoadDrags.push_back(d);
        } else if (std::strcmp(argv[i], "--circle") == 0 && i + 4 < argc) {
            g_testCircles.emplace_back(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr),
                                       std::strtof(argv[i + 3], nullptr), std::strtof(argv[i + 4], nullptr));
            i += 4;
        } else if (std::strcmp(argv[i], "--peoplelog") == 0) {
            g_peopleLog = true;
        } else if (std::strcmp(argv[i], "--people") == 0 && i + 1 < argc) {
            g_testPeople = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--peoplescene") == 0 && i + 1 < argc) {
            g_peopleScene = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--peopleshow") == 0 && i + 2 < argc) {
            g_peopleShow = true;
            g_peopleShowAt = glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr));
            i += 2;
        } else if (std::strcmp(argv[i], "--vehicleshow") == 0) {
            g_vehicleShow = true;
        } else if (std::strcmp(argv[i], "--watchact") == 0 && i + 1 < argc) {
            g_watchAct = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--doorshow") == 0 && i + 1 < argc) {
            g_vehicleShow = true;
            g_doorShow = std::strtof(argv[i + 1], nullptr);
            ++i;
        } else if (std::strcmp(argv[i], "--lanes") == 0 && i + 3 < argc) {
            g_testLanes.emplace_back(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr));
            i += 3;
        } else if (std::strcmp(argv[i], "--oneway") == 0 && i + 3 < argc) {
            g_testOneWays.emplace_back(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr));
            i += 3;
        } else if (std::strcmp(argv[i], "--junction") == 0 && i + 4 < argc) {
            g_testJunctions.push_back({glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr)), std::atoi(argv[i + 3]), std::atoi(argv[i + 4])});
            i += 4;
        } else if (std::strcmp(argv[i], "--jforbid") == 0 && i + 5 < argc) {
            g_testForbids.push_back({glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr)), glm::vec2(std::strtof(argv[i + 3], nullptr), std::strtof(argv[i + 4], nullptr)), argv[i + 5][0]});
            i += 5;
        } else if (std::strcmp(argv[i], "--jselect") == 0 && i + 3 < argc) {
            g_jSelect = glm::vec3(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr));
            g_hasJSelect = true;
            i += 3;
        } else if (std::strcmp(argv[i], "--transitsavetest") == 0 && i + 1 < argc) {
            g_transitSaveTest = argv[++i];
        } else if (std::strcmp(argv[i], "--saveas") == 0 && i + 1 < argc) {
            g_saveAs = argv[++i];
        } else if (std::strcmp(argv[i], "--dumproads") == 0) {
            g_dumpRoads = true;
        } else if (std::strcmp(argv[i], "--saves") == 0) {
            g_openSaves = true;
        } else if (std::strcmp(argv[i], "--loadsave") == 0 && i + 1 < argc) {
            g_loadSave = argv[++i];
        } else if (std::strcmp(argv[i], "--jdebug") == 0 && i + 3 < argc) {
            g_jDebug = glm::ivec3(std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::atoi(argv[i + 3]));
            g_hasJDebug = true;
            i += 3;
        } else if (std::strcmp(argv[i], "--roadsel") == 0 && i + 2 < argc) {
            g_roadSel = glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr));
            g_hasRoadSel = true;
            i += 2;
        } else if (std::strcmp(argv[i], "--emergency") == 0 && i + 3 < argc) {
            g_testEmergencies.push_back({std::atoi(argv[i + 1]), glm::vec2(std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr))});
            i += 3;
        } else if (std::strcmp(argv[i], "--novsync") == 0) {
            tt::g_presentImmediate = true; // Bildrate messen ohne Bildschirm-Takt
        } else if (std::strcmp(argv[i], "--fpview") == 0 && i + 4 < argc) {
            for (int k = 0; k < 4; ++k) {
                g_fpViewArgs[k] = std::strtof(argv[i + 1 + k], nullptr);
            }
            g_fpView = true;
            i += 4;
        } else if (std::strcmp(argv[i], "--weather") == 0 && i + 1 < argc) {
            g_weather = std::clamp(std::atoi(argv[++i]), -1, 3);
        } else if (std::strcmp(argv[i], "--nofar") == 0) {
            g_noFar = true;
        } else if (std::strcmp(argv[i], "--fpslog") == 0) {
            g_fpsLog = true;
        } else if (std::strcmp(argv[i], "--overlapcheck") == 0) {
            g_overlapCheck = true;
            startWatchdog();
        } else if (std::strcmp(argv[i], "--simspeed") == 0 && i + 1 < argc) {
            g_simSpeed = std::clamp(std::strtof(argv[++i], nullptr), 0.1f, 8.0f);
        } else if (std::strcmp(argv[i], "--eventrate") == 0 && i + 1 < argc) {
            g_eventRate = std::strtof(argv[++i], nullptr);
        } else if (std::strcmp(argv[i], "--traffic") == 0 && i + 1 < argc) {
            g_testTraffic = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--lotstyle") == 0 && i + 1 < argc) {
            g_testLotStyle = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--curvelot") == 0) {
            g_testCurveLots.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                g_testCurveLots.back().emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--lot") == 0) {
            g_testLots.emplace_back();
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                g_testLots.back().emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--river") == 0 && i + 1 < argc) {
            g_testRivers.push_back({static_cast<float>(std::atof(argv[++i])), {}});
            while (i + 2 < argc && std::strncmp(argv[i + 1], "--", 2) != 0 && std::strncmp(argv[i + 2], "--", 2) != 0) {
                g_testRivers.back().second.emplace_back(static_cast<float>(std::atof(argv[i + 1])), static_cast<float>(std::atof(argv[i + 2])));
                i += 2;
            }
        } else if (std::strcmp(argv[i], "--shape") == 0 && i + 5 < argc) {
            TestShape s;
            s.cut = std::atoi(argv[i + 1]) != 0;
            s.a = glm::vec2(std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr));
            s.b = glm::vec2(std::strtof(argv[i + 4], nullptr), std::strtof(argv[i + 5], nullptr));
            g_testShapes.push_back(s);
            i += 5;
        } else if ((std::strcmp(argv[i], "--block") == 0 || std::strcmp(argv[i], "--blockedit") == 0) && i + 10 < argc) {
            TestShape s;
            s.kind = std::strcmp(argv[i], "--block") == 0 ? 1 : 2;
            for (int k = 0; k < 4; ++k) {
                s.q[static_cast<size_t>(k)] = glm::vec2(std::strtof(argv[i + 1 + 2 * k], nullptr),
                                                        std::strtof(argv[i + 2 + 2 * k], nullptr));
            }
            s.floors = std::atoi(argv[i + 9]);
            if (s.kind == 1) {
                s.cut = std::atoi(argv[i + 10]) != 0;
            } else {
                s.sel = std::atoi(argv[i + 10]);
                s.hover = i + 11 < argc ? std::atoi(argv[i + 11]) : -1;
                ++i;
            }
            g_testShapes.push_back(s);
            i += 10;
        } else if (std::strcmp(argv[i], "--blockspawn") == 0) {
            g_blockSpawn = true;
        } else if (std::strcmp(argv[i], "--facadetest") == 0) {
            g_facadeTest = true;
        } else if (std::strcmp(argv[i], "--deco") == 0 && i + 6 < argc) {
            g_decoTests.push_back(TestDeco{std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::strtof(argv[i + 3], nullptr),
                                           std::strtof(argv[i + 4], nullptr), std::strtof(argv[i + 5], nullptr),
                                           std::atoi(argv[i + 6]) != 0});
            i += 6;
        } else if (std::strcmp(argv[i], "--roof") == 0 && i + 5 < argc) {
            tt::RoofSettings r;
            r.kind = std::atoi(argv[i + 1]);
            r.pitchDeg = std::strtof(argv[i + 2], nullptr);
            r.overhang = std::strtof(argv[i + 3], nullptr);
            r.ridge = std::atoi(argv[i + 4]);
            r.material = static_cast<tt::RoofMaterial>(std::clamp(std::atoi(argv[i + 5]), 0, 6));
            g_roofTest = r;
            i += 5;
        } else if (std::strcmp(argv[i], "--roofitem") == 0 && i + 4 < argc) {
            g_roofItems.push_back(TestRoofItem{std::atoi(argv[i + 1]),
                                               glm::vec2(std::strtof(argv[i + 2], nullptr), std::strtof(argv[i + 3], nullptr)),
                                               std::atoi(argv[i + 4]) != 0});
            i += 4;
        } else if (std::strcmp(argv[i], "--uitab") == 0 && i + 1 < argc) {
            g_uiTab = std::atoi(argv[i + 1]);
            i += 1;
        } else if (std::strcmp(argv[i], "--buildfreeze") == 0 && i + 1 < argc) {
            g_buildFreeze = std::strtof(argv[i + 1], nullptr);
            i += 1;
        } else if (std::strcmp(argv[i], "--roofsel") == 0 && i + 1 < argc) {
            g_roofSel = std::atoi(argv[i + 1]);
            i += 1;
        } else if (std::strcmp(argv[i], "--windowsel") == 0 && i + 2 < argc) {
            g_windowSel = glm::ivec2(std::atoi(argv[i + 1]), std::atoi(argv[i + 2]));
            i += 2;
        } else if (std::strcmp(argv[i], "--windowadd") == 0 && i + 4 < argc) {
            g_windowAdd = TestWindowAdd{std::atoi(argv[i + 1]), std::atoi(argv[i + 2]), std::strtof(argv[i + 3], nullptr),
                                        std::strtof(argv[i + 4], nullptr)};
            i += 4;
        } else if (std::strcmp(argv[i], "--wing") == 0 && i + 3 < argc) {
            TestWing w;
            w.p = glm::vec2(std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr));
            w.delta = std::atoi(argv[i + 3]);
            g_testWings.push_back(w);
            i += 3;
        } else if (std::strcmp(argv[i], "--gardenpanel") == 0 && i + 1 < argc) {
            g_gardenPanel = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--civicbump") == 0) {
            g_civicBump = true;
        } else if (std::strcmp(argv[i], "--gardentest") == 0) {
            g_gardenTest = true;
        } else if (std::strcmp(argv[i], "--upgradetest") == 0) {
            g_upgradeTest = true;
        } else if (std::strcmp(argv[i], "--view") == 0 && i + 5 < argc) {
            // --view x z drehungGrad neigungGrad entfernung (für Screenshots)
            for (int k = 0; k < 5; ++k) {
                g_view[k] = std::strtof(argv[i + 1 + k], nullptr);
            }
            g_hasView = true;
            i += 5;
        } else if (std::strcmp(argv[i], "--time") == 0 && i + 1 < argc) {
            g_startHour = std::strtof(argv[++i], nullptr);
            g_fixedTime = true;
        }
    }

    if (argc == 1) {
        g_menu = true; // normaler Start: Hauptmenü mit Kamerafahrt über die Teststadt
    }
    if (g_menu) {
        testScene = true;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    int result = 1;
    try {
        result = run(testScene, noInput, styleTest);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "[TinyTown] Fehler: %s\n", e.what());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "TinyTown", e.what(), nullptr);
    }

    SDL_Quit();
    return result;
}
