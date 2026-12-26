#pragma once

#include "city/HouseBuilder.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace tt::app {

struct LaunchOptions {
    // false: Der Konsolentest ist abgeschlossen, SDL wird nicht benötigt.
    bool parse(int argc, char* argv[]);

    bool testScene = false;
    bool noInput = false; // für automatische Screenshots: Maus/Tastatur ignorieren
    bool styleTest = false; // Stil-Test: Häuser aus dem Blender-Kit

    // Feste Kameraansicht von der Kommandozeile (--view)
    float view[5] = {};
    bool hasView = false;
    bool selectDemo = false; // --selectdemo: Haus am Kameraziel auswählen (Screenshots)
    bool selectBlock = false; // --selectblock: wie --selectdemo, aber nur Blöcke des Blockrands
    int selFloors = 0;        // --selfloors d: ausgewähltes Haus/Block um d Geschosse auf-/abstocken
    int selUpgrade = -1;      // --selupgrade typ: ausgewähltes Haus/Block zu diesem Typ ausbauen (BuildingType)
    bool selRuin = false;     // --selruin: ausgewähltes Haus/Block abbrennen lassen
    int housePage = -1;       // --housepage n: Seite des Hausfensters (0 Form .. 4 Ausbau)
    bool roadTest = false;   // --roadtest: viele Kreuzungsarten zum Prüfen
    bool walkTest = false;   // --walktest: Gehwege, Fußwege, Zebrastreifen
    bool cityTest = false;   // --cities: vier Städte mit eigenem Stil, die zusammenwachsen
    float startHour = 19.0f; // --time h: Uhrzeit beim Start (dann angehalten, für Screenshots)
    bool fixedTime = false;
    bool upgradeTest = false; // --upgradetest: Häuser der Testszene in verschiedene Stufen ausbauen
    bool civicBump = false;  // --civicbump: öffentliche Test-Gebäude danach eine Stufe hoch (Anbauten zählen)
    bool gardenTest = false; // --gardentest: Gärten mit Anbauten in allen Stufen bebauen
    int gardenPanel = -1;     // --gardenpanel N: Auswahlfenster für Bauplatz N öffnen (Test)
    uint32_t terrainSeed = 7; // --terrainseed N: andere Hügel
    std::vector<glm::vec4> terrainRaise; // --terrainraise x z radius stufen (Test, mehrfach)
    std::vector<glm::vec2> lotPreview; // --lotpreview x z x z ...: Grundstück wird gerade gezeichnet (Screenshot)
    bool lotPreviewCurve = false;     // --lotcurve: Vorschau im Modus Kurve (alle Ecken rund)
    glm::vec2 lotSweep{0.0f};         // --lotsweep radius schritt: Mauszeiger rasterweise bewegen, Zeit messen (Test)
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
    std::vector<TestShape> testShapes;
    // --wing x y d: danach den Flügel an diesem Punkt (lokale Meter) auswählen und um d Geschosse ändern
    struct TestWing { glm::vec2 p{0.0f}; int delta = 0; };
    std::vector<TestWing> testWings;
    bool blockSpawn = false; // --blockspawn: am Ende "Neuer Block" am ausgewählten Haus (wie der Knopf)
    // Fenster am ausgewählten Haus:
    //   --facadetest                         vorne ein Fenster zum großen Bogenfenster mit Läden, eins entfernt,
    //                                        rechts ein neues Fenster mit Balkon und eine Tür
    //   --windowsel n griff                  Fenster Nummer n (siehe Ausgabe "Fenster n: ...") auswählen, Griff hervorheben
    //                                        (-1 keiner, 20 Seite, 21 hoch, 22 Größe)
    //   --windowadd art wand entlang höhe    Vorschau "neues Fenster" (art 0 hoch, 1 klein, 2 Bogen, 3 Tür) auf Wand Nummer wand
    bool facadeTest = false;
    std::optional<glm::ivec2> windowSel;
    struct TestWindowAdd {
        int kind = 0;
        int wall = 0;
        float along = 0.0f;
        float height = 0.0f;
    };
    std::optional<TestWindowAdd> windowAdd;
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
    std::vector<TestDeco> decoTests;
    // --roof form neigung überstand first deckung   Dach des ausgewählten Hauses (form -1 auto, 0 Sattel, 2 Walm,
    //                                               3 Mansarde, 4 Flach, 5 Treppengiebel; neigung 0 / überstand -1 = auto)
    std::optional<tt::RoofSettings> roofTest;
    // --roofitem art fx fz klick   Aufbau (0 Gaube, 1 Schornstein, 2 Dachfenster) an der Stelle fx/fz (Anteil der halben
    //                              Hausmaße entlang/quer, -1..1); klick 1 = setzen, sonst Vorschau (mehrmals möglich)
    struct TestRoofItem {
        int kind = 0;
        glm::vec2 f{0.0f};
        bool apply = false;
    };
    std::vector<TestRoofItem> roofItems;
    int roofSel = -2; // --roofsel n: Aufbau Nummer n im Bericht auswählen (-1 = nur Dach-Tab)
    float buildFreeze = -1.0f; // --buildfreeze s: Bauanimation bei s Sekunden anhalten (mit --latelot)
    int uiTab = -1; // --uitab n: Werkzeugreihe n der Leiste aufklappen (Screenshots)
    std::vector<std::pair<float, std::vector<glm::vec2>>> testRivers; // --river halbeBreite x z x z ...: Fluss zeichnen (Test)
    std::vector<glm::vec3> testFills; // --fill x z radius: Fluss auffüllen (Test, mehrfach)
    std::vector<std::pair<int, std::vector<glm::vec2>>> testRoads; // --road typ(0 Gasse,1 Straße,2 Haupt) x z x z ...: Straße (Test)
    std::vector<std::vector<glm::vec2>> testLots; // --lot x z x z x z ...: Grundstück (Test, Ecken)
    std::vector<std::vector<glm::vec2>> testLotsLate; // --latelot x z ...: Grundstück erst nach dem Start bauen (wie im Spiel)
    struct LateRoad { float t; int type; std::vector<glm::vec2> pts; bool remove; bool done; };
    std::vector<LateRoad> lateRoads; // --roadat t typ x z x z ... / --removeat t x z: Straße zur Zeit t bauen/abreißen (Test)
    int testLotStyle = -1; // --lotstyle N: Stadt-Stil der Test-Grundstücke (-1 = automatisch)
    std::vector<std::vector<glm::vec2>> testCurveLots; // --curvelot x z ...: Grundstück mit lauter runden Ecken (Test)
    std::vector<glm::vec4> testCircles; // --circle art x z radius: 0 Kreisverkehr, 1 Sternplatz, 2 runder Platz (Test)
    std::vector<glm::vec4> testRoadDrags; // --roaddrag fx fz tx tz: Straße anfassen und ziehen (Test)
    struct TestCivic { int type = 1, level = 1, style = -1, addons = 0; std::vector<glm::vec2> pts; };
    std::vector<TestCivic> testCivics; // --civic typ stufe stil anbauten x z ...: öffentliches Gebäude (Test)
    // --district regeln x z x z ...: Stadtteil (Test), regeln = Bitmaske (1 Tempo 30, 2 Durchfahrt, 4 Rauchen, 8 Nachtruhe)
    std::vector<std::pair<int, std::vector<glm::vec2>>> testDistricts;
    int districtClaim = 0; // --districtclaim n: Überlappungen dem n-ten Test-Stadtteil zuordnen
    int districtSel = 0;   // --districtsel n: n-ten Test-Stadtteil auswählen (Stadtteil-Fenster)
    int testTraffic = -1; // --traffic N: N Fahrzeuge (statt automatisch), sofort verteilt (Test)
    bool peopleLog = false; // --peoplelog: Leute-Zahlen alle 5 s ins Log (Test)
    int testPeople = -1; // --people N: N Leute (statt nach Stadt und Uhrzeit), sofort verteilt (Test)
    int peopleScene = -1; // --peoplescene k: dieses Leute-Ereignis immer wieder in der Bildmitte (Test, 0..8)
    bool peopleShow = false; // --peopleshow x z: alle Figuren mit allen Tätigkeiten in Reihen (Test)
    glm::vec2 peopleShowAt{0.0f};
    bool vehicleShow = false; // --vehicleshow: alle Fahrzeugmodelle nebeneinander am Ursprung (Test)
    int watchAct = -1;        // --watchact n: Kamera folgt einer Person mit Tätigkeit n (Test, Activity als Zahl)
    float showRoll = 0.0f;   // --showroll rad: Räder in der Ausstellung gedreht; über 100 = verwischt (Test)
    bool wheelCheck = false; // --wheelcheck: Rollweg der Räder mit dem gefahrenen Weg vergleichen (Test)
    float showSteer = 0.0f;  // --showsteer rad: Einschlag der Vorderräder in der Ausstellung (Test)
    float doorShow = -1.0f;   // --doorshow w: in der Ausstellung Türen offen (0..1, Test)
    // --emergency art x z: Einsatz sofort auslösen (Test; art 0 Hausbrand .. 6 Unfall), --eventrate f: Häufigkeit mal f
    struct TestEmergency {
        int kind = 0;
        glm::vec2 at{0.0f};
    };
    std::vector<TestEmergency> testEmergencies;
    float eventRate = 1.0f;
    // Versorgung (Test): --line bits x z (Leitung auf die Straße bei x z; bits 1 Strom, 2 Wasser), --lineall bits,
    // --utilreport (Stand alle 10 s), --garbagerate f, --garbagefill g (alle Tonnen auf g), --utilview (Ansicht an)
    struct TestLine {
        int bits = 1;
        glm::vec2 at{0.0f};
    };
    std::vector<TestLine> testLines;
    std::vector<glm::vec2> testBusStops;              // --busstop x z: Haltestelle (Test)
    std::vector<glm::vec2> testTramTracks;            // --tramtrack x z: Straßenbahngleise auf die Straße dort (Test)
    std::vector<std::vector<glm::vec2>> testRails;     // --rail x z x z ...: Bahngleis (Test)
    std::vector<std::vector<glm::vec2>> testTrainLines; // --trainline x z x z ...: Bahnhöfe (Punkte in den Grundstücken)
    std::vector<std::vector<glm::vec2>> testBusLines; // --busline depotX depotZ x z ...: Linie über die Haltestellen nahe der Punkte
    int lineAll = 0;
    bool utilReport = false;
    float garbageRate = 1.0f;
    float garbageFill = -1.0f;
    bool utilView = false;
    int statMap = 0;          // --statmap n: Übersichtskarte zeigen (1 Zufriedenheit .. 11 Lärm)
    bool statsReport = false; // --statsreport: Stadtwerte alle 10 s nach stderr
    double startMoney = 0.0;  // --money m: Test, so viel Geld gutschreiben
    float moveRate = 1.0f;     // --moverate f: Test, Zuzug/Wegzug f-mal so schnell
    bool sandbox = false;      // --sandbox: Test, unbegrenztes Geld
    bool zoneTest = false;     // --zonetest: drei Grundstücke werden Zonen (W/G/I), Häuser entstehen von selbst
    bool longTest = false;     // --longtest: Langzeit-Wirtschaft im Zeitraffer (Versorgung + Zonen automatisch, Log je Spielminute)
    bool longTestGrow = false; // --longtest grow: Gewerbe/Industrie bekommen zusätzlich Nachfrage (Stufen-Test)
    bool costTest = false;     // --costtest: Test, baut nach ein paar Bildern einen Platz und reißt ihn wieder ab
    uint32_t costLot = 0;
    bool panels = false;  // --panels: Haushalt + Statistik beim Start offen (Screenshots)
    int rideWatch = 0; // --ridewatch n: anhalten, sobald ein Fahrgast in der Tür ist (3 ein, 4 aus; +10 = Zug), viele Fahrgäste
    float simSpeed = 1.0f; // --simspeed f: Verkehr und Einsätze f-mal so schnell (nur für Tests)
    bool overlapCheck = false; // --overlapcheck: ineinander stehende Fahrzeuge melden (Test)
    int steerCheck = -1; // --steercheck s: Lenkung messen (0 = nur mitmessen, sonst s Sekunden im Schnelllauf, dann beenden) (Test)
    int steerWatch = 0;  // --steerwatch n: Kamera auf das nächste Manöver (1 vorwärts, 2 rückwärts einparken, 3 ausparken, 4 wenden, 5 abbiegen) (Test)
    bool steerVerbose = false; // --steerlog: jeden Lenk-Verstoß einzeln melden (Test)
    bool fpsLog = false; // --fpslog: Bildrate alle 2 s nach stderr (Test; mit --novsync ungebremst)
    bool noFar = false;  // --nofar: wie vor dem weiten Zoom (keine Fern-Landschaft, Dunst-Rand 280 m), zum Vergleichen
    float driveTest = -1.0f;    // --drivetest s: im Ego-Modus Auto rufen, einsteigen, fahren, nach s Sekunden anhalten (Bild)
    int driveModel = 0;         // --drivemodel n: n-mal weiterschalten
    bool fpView = false;        // --fpview x z drehungGrad neigungGrad: im Ego-Modus starten (Screenshots)
    float fpViewArgs[4] = {};
    int weather = -2;           // --weather k: Wetter fest (0 klar, 1 Schnee, 2 Nebel, 3 Sturm), -1 = automatisch
    struct RoadOpt { glm::vec2 at; int lanes, walk, oneWay, kmh; };
    std::vector<RoadOpt> roadOpts; // --roadopt x z spuren gehweg einbahn kmh: Straße wie im Straßenfenster einstellen (Test)
    std::vector<glm::vec3> testLanes; // --lanes x z n: Straße bei (x,z) bekommt n Fahrstreifen je Richtung (Test)
    std::vector<glm::vec3> testOneWays; // --oneway x z umdrehen: Straße bei (x,z) wird Einbahnstraße (1 = Richtung umdrehen) (Test)
    struct TestJunction { glm::vec2 at{0.0f}; int rule = 0; int stop = 0; };
    std::vector<TestJunction> testJunctions; // --junction x z regel stop: 0 rechts vor links, 1 Vorfahrtstraße, 2 Ampel, 3 Stop überall (Test)
    struct TestForbid { glm::vec2 node{0.0f}; glm::vec2 approach{0.0f}; char turn = 'L'; };
    std::vector<TestForbid> testForbids; // --jforbid kx kz zx zz L/R/S: an der Kreuzung (kx,kz) von der Zufahrt nahe (zx,zz) Abbiegen sperren (Test)
    glm::vec3 jSelect{0.0f}; bool hasJSelect = false; // --jselect x z phase: Kreuzung auswählen (Editor, Screenshots), phase -1 = Fahrwege
    glm::vec2 roadSel{0.0f}; bool hasRoadSel = false; // --roadsel x z: Straße auswählen (Screenshots)
    glm::ivec3 jDebug{-1}; bool hasJDebug = false; // --jdebug pfeil von nach: Pfeil hervorheben / Ziehen zeigen (Screenshots)
    bool starterTest = false;  // --startertest: neue Stadt mit Startbudget selbst aufbauen, jede Minute Stand loggen
    double starterLoan = 0.0;  // --starterloan m: dabei am Anfang Kredit aufnehmen
    bool demoCity = false;  // --democity: fertige Beispielstadt mit allem bauen
    float saveAfter = 0.0f; // --saveafter s: --saveas erst nach so vielen Sekunden (Test)
    std::string saveAs;   // --saveas Name: nach 60 Bildern so speichern (Test)
    bool autoSaveTest = false; // --autosavetest: alle 5 s automatisch speichern, nach 13 s beenden
    std::string loadSave; // --loadsave Name: beim Start diesen Spielstand laden (Test)
    bool menu = false;      // Hauptmenü beim Start (normaler Start ohne Argumente, oder --menu)
    int menuPage = -1;      // --menupage n: Seite des Menüs vorwählen (Test)
    bool menuPause = false; // --menupause: Pause-Menü zeigen (Test)
    bool mute = false;      // --mute: kein Ton
    bool sound = false;     // --sound: Ton auch bei Test-Starts
    bool audioTest = false; // --audiotest: Ton-Ausgabe mit Lautstärke 0 starten, Musik prüfen (stumm)
    bool openSaves = false; // --saves: Spielstände-Fenster offen (Screenshots)
    bool dumpRoads = false; // --dumproads: Kreuzungen mit Höhen ausgeben (Test)
    int saveTestFrame = 0;
    std::string transitSaveTest; // --transitsavetest Name: Nahverkehr speichern, laden und vergleichen (Test)
    std::string transitSigBefore;
    int gardenKind = -1;      // --gardenkind K STUFE: Anbau K überall bauen, wo er hinpasst (Test), Kamera auf den größten
    int gardenLevel = 3;
};

} // namespace tt::app
