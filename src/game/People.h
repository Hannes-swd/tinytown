#pragma once

#include "assets/SkinnedModel.h"
#include "render/RenderTypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace tt {

class Kit;
class Terrain;
class LotCollection;
class RoadNetwork;
class Transit;
class Railway;
struct VehicleView;

// ---------------------------------------------------------------------------
// Leute in der Stadt: gehen auf den Gehwegen zwischen Haustüren und Läden, schauen in
// Schaufenster, plaudern in Grüppchen, schauen Autos nach, schippen Schnee, Kinder werfen
// Schneebälle. Modelle mit Skelett (SkinnedModelSet), Bewegungen werden hier berechnet.
// ---------------------------------------------------------------------------

// Bekannte Gelenke eines menschlichen Skeletts (über Namen gefunden, siehe HumanRig::bind)
enum class Bone : uint8_t {
    Hips, Spine, Chest, Neck, Head,
    ShoulderL, UpperArmL, LowerArmL, HandL,
    ShoulderR, UpperArmR, LowerArmR, HandR,
    UpperLegL, LowerLegL, FootL,
    UpperLegR, LowerLegR, FootR,
    Count
};

struct HumanRig {
    const Skeleton* skel = nullptr;
    int joint[static_cast<int>(Bone::Count)];
    // Charakter-Achsen im Modellraum (aus der Ruhelage bestimmt)
    glm::vec3 right{1, 0, 0}, up{0, 1, 0}, forward{0, 0, 1};
    // Ruhe-Richtungen der Glieder im Modellraum (vom Gelenk zum nächsten)
    glm::vec3 restDir[static_cast<int>(Bone::Count)];
    glm::vec3 shoulderR{0.19f, 1.42f, 0.0f}; // rechte Schulter in Körper-Achsen (rechts, hoch, vorn)
    float hipHeight = 1.0f;  // Becken über dem Boden in der Ruhelage
    float legLength = 0.9f;
    float thighLen = 0.45f, shinLen = 0.42f, ankleHeight = 0.08f; // Hüfte->Knie, Knie->Knöchel, Knöchel über dem Boden
    float armUpper = 0.28f, armLower = 0.26f; // Schulter->Ellbogen, Ellbogen->Handgelenk
    float height = 1.8f;
    bool bind(const Skeleton& s, std::string& error);
    int operator[](Bone b) const { return joint[static_cast<int>(b)]; }
};

enum class Activity : uint8_t {
    Walk,        // unterwegs zum nächsten Ziel
    Window,      // vor einem Schaufenster stehen und schauen
    Chat,        // im Grüppchen stehen und reden
    Watch,       // am Bordstein stehen und den Autos (oder einem Einsatz) zuschauen
    WaitCross,   // vor dem Überqueren der Straße nach Autos schauen
    Shovel,      // Schnee schippen vor dem Haus
    Snowball,    // Kinder: Schnee aufheben und werfen
    Idle,        // kurz stehen (Handy, umschauen)
    Fallen,      // liegt am Boden (ausgerutscht, Sturz)
    Kneel,       // hockt: Tüte aufsammeln, jemandem aufhelfen, Schneemann bauen
    Hug,         // Umarmung zur Begrüßung
    Sing,        // Weihnachtssänger (Liedblatt in beiden Händen)
    Car,         // steigt ins Auto ein / aus (Tür auf, geduckt hinein/heraus, Tür zu)
    Sled,        // Rodeln am Hang (Schlitten hochziehen, hinunterfahren; das Ereignis lenkt)
    Ride,        // Fahrgast: wartet an der Haltestelle, steigt in Bus/Bahn/Zug ein oder aus
    Count
};

// Kleine Ereignisse mit Leuten (ohne Anzeige, passieren einfach)
enum class SceneKind : uint8_t {
    Slip,      // rutscht auf Eis aus, andere helfen auf
    DropBag,   // Tüte fällt herunter und wird aufgesammelt
    Greet,     // Bekannte treffen sich, umarmen sich, plaudern
    DogLoose,  // Hund reißt sich los, Besitzer rennt hinterher
    SnowFight, // Schneeballschlacht zwischen zwei Kindergruppen
    Snowman,   // Kinder bauen einen Schneemann (bleibt stehen)
    SledRace,  // zwei Kinder rennen mit ihren Schlitten um die Wette
    Carol,     // Weihnachtssänger, Leute bleiben stehen und hören zu
    Crowd,     // Menschentraube vor einem Laden (Angebot)
    Sledding,  // Kinder rodeln mehrmals einen Hang hinunter (Gelände, abseits von Straßen)
    Count
};
const char* sceneName(SceneKind k);

const char* activityName(Activity a);

class People {
public:
    // Modelle setzen (einmal beim Start). Liefert false, wenn das Skelett nicht passt.
    bool setModels(const SkinnedModelSet* models, std::string& error);
    bool hasModels() const { return m_models != nullptr; }

    // Ein-/Aussteigen: der Verkehr meldet abgestellte (arrive) und abfahrbereite Autos (Tür am Bordstein).
    // Abfahrbereite warten, bis ihr Fahrer eingestiegen ist: takeBoarded() liefert diese Autos.
    struct CarDoor {
        uint32_t car = 0;
        bool arrive = true;
        glm::vec3 door{0.0f};
        glm::vec3 forward{0.0f, 0.0f, 1.0f};
    };
    void carDoors(const std::vector<CarDoor>& doors);
    // Haltestellen und Bahnsteige: dort warten Fahrgäste, dort gehen die Türen von Bus/Bahn/Zug auf
    struct Platform {
        uint32_t key = 0;
        bool rail = false;
        glm::vec2 c{0.0f};           // Mitte der Wartefläche
        glm::vec2 along{1.0f, 0.0f};
        glm::vec2 out{0.0f, 1.0f};   // vom Fahrzeug weg
        float y = 0.0f;              // Höhe der Wartefläche
        float waiting = 0.0f;        // so viele warten
        float halfLen = 4.0f;
        float edge = 1.0f;           // Bahnsteig: Kante zum Gleis (Abstand von c)
        float depth = 1.0f;          // Bahnsteig: hinterer Rand
        float back = 4.0f;           // Bahnsteig: Wand des Bahnhofs
        float rise = 0.0f;           // Bahnsteig: Höhe über dem Hof
    };
    // exits(Fahrzeug) = so viele steigen bei diesem Halt aus
    void setPlatforms(std::vector<Platform> list, std::function<float(uint32_t)> exits) {
        m_platforms = std::move(list);
        m_rideExits = std::move(exits);
    }
    // Test: Fahrgast in diesem Schritt (3 steigt ein, 4 steigt aus) mitten in der Tür
    bool rideProbe(int stage, bool rail, glm::vec3& pos) const;
    // Gelände (für Rodelhänge): built(p, rand) = Straße/Grundstück näher als rand Meter
    void setGround(const Terrain* terrain, std::function<bool(glm::vec2, float)> built) {
        m_terrain = terrain;
        m_built = std::move(built);
    }
    // Wie lebhaft es vor einer Tür ist (0..1, Stadtwerte: Belegung und Zufriedenheit): so oft kommt dort jemand heraus
    void setDoorWeight(std::function<float(glm::vec2)> weight) { m_doorWeight = std::move(weight); }
    // Offene Autotüren (zum Zeichnen): open 0 zu .. 1 ganz offen, side = Richtung vom Auto zur Tür (Welt)
    struct DoorState {
        uint32_t car = 0;
        float open = 0.0f;
        glm::vec3 side{0.0f};
    };
    std::vector<DoorState> doorStates() const;
    // Test: Position einer Person mit dieser Tätigkeit (bleibt bei derselben Person, solange es sie gibt)
    bool watchPos(Activity a, uint32_t& id, glm::vec3& pos) const;

    // Einsätze (Emergency): Leute dazu (Gestürzte liegt, Dieb rennt weg, Bewohner fliehen aus dem Brand ...)
    // kind = EventKind als Zahl (0 Hausbrand, 1 Kamin, 2 Notfall, 3 Glatteis, 4 Einbruch, 5 Ladendieb, 6 Unfall)
    struct EmergencyInfo {
        uint32_t id = 0;
        int kind = 0;
        glm::vec3 ground{0.0f};   // vor der Haustür bzw. Unfallstelle
        glm::vec2 outward{0.0f, 1.0f};
        glm::vec3 focus{0.0f};    // dorthin schauen
        bool medicHere = false;
        bool policeHere = false;
    };
    void emergencies(const std::vector<EmergencyInfo>& list, float dt);
    // Farbe für Schneemann und Schneebälle (Paletten-Familie "Schneemann")
    void setSnowPalette(int palette) { m_snowPalette = palette; }
    // Test: dieses Ereignis alle paar Sekunden in der Bildmitte starten (-1 = normal)
    void setSceneTest(int kind) {
        m_sceneTest = kind;
        if (kind >= 0) {
            m_sceneTimer = 4.0f;
        }
    }
    std::vector<uint32_t> takeBoarded() {
        std::vector<uint32_t> out;
        out.swap(m_boarded);
        return out;
    }
    // Farbvarianten für Kleidung (Indizes in builtinPalettes, Familie "Leute")
    void setPalettes(std::vector<int> palettes) { m_palettes = std::move(palettes); }

    // Gehwege, Türen und Schaufenster neu bestimmen (nach Änderungen an Straßen/Grundstücken)
    // Das Gehwegnetz entsteht nur neu, wenn sich Straßen, Umrisse oder Hausgrundrisse geändert haben. Wächst nur ein Haus,
    // werden bloß Türen und Schaufenster neu bestimmt; Leute und Ereignisse laufen weiter
    void rebuild(const RoadNetwork& roads, const LotCollection& lots, const Kit& kit);
    // Straßen haben neue Höhen (Gelände geändert): Gehweg-Punkte und Türen nachziehen
    void refreshHeights();

    // Kamera: Leute tauchen nur außer Sicht aus Türen auf, Menge richtet sich nach der Umgebung
    void setViewer(const glm::mat4& viewProj, glm::vec3 eye, glm::vec3 target);
    // hour = Tageszeit (nachts wenige), cars = aktuelle Fahrzeuge, spots = Einsatzorte (Gaffer)
    void update(float dt, float hour, const std::vector<VehicleView>& cars, const std::vector<glm::vec3>& spots);
    // Spieler zu Fuß (Ego-Modus): Leute weichen ihm aus (nullopt = keiner)
    void setPlayer(std::optional<glm::vec2> pos, glm::vec2 velocity) {
        m_player = pos;
        m_playerVel = velocity;
    }
    // Figur des Spielers beim Ein-/Aussteigen am eigenen Auto (PlayerCar steuert sie)
    struct PlayerFigure {
        enum class Mode : uint8_t { Off, Walk, GetIn, GetOut };
        Mode mode = Mode::Off;
        glm::vec2 pos{0.0f};
        float y = 0.0f;
        float heading = 0.0f;
        float speed = 0.0f;
        uint32_t car = 0;
        glm::vec2 spot{0.0f}, side{1.0f, 0.0f}, forward{0.0f, 1.0f};
    };
    void updatePlayerFigure(float dt, const PlayerFigure& f);
    // Auto des Spielers: Leute gehen zur Seite (nullopt = keins)
    struct PlayerCarBox {
        glm::vec2 c{0.0f}, f{0.0f, 1.0f};
        float hl = 2.2f, hw = 0.9f, y = 0.0f, speed = 0.0f;
    };
    void setPlayerCar(std::optional<PlayerCarBox> box) { m_playerCar = box; }
    // Leute im Umkreis als Kreise (x, z, Radius) für die Kollision des Spielers; feetY = Fußhöhe je Person
    void collectNear(glm::vec2 center, float radius, std::vector<glm::vec3>& out, std::vector<float>& feetY) const;

    // Test: feste Anzahl (statt nach Stadt und Uhrzeit), -1 = automatisch
    void setFixedCount(int n) { m_fixedCount = n; }
    // Test: alle Leute sofort verteilen
    void prefill(int steps, float hour);
    // Test: Ausstellung aller Tätigkeiten in einer Reihe bei (x, z)
    void showcase(glm::vec2 at);

    // Zeichnen: je Modell eine Instanzliste, dazu alle Knochen (an FrameParams::bones übergeben).
    // skinBase[i] = Anfang der Haut-Daten von Modell i (Renderer::addSkinVertices).
    void buildDraw(std::vector<std::vector<InstanceData>>& perMesh, std::vector<glm::vec4>& bones,
                   const std::vector<uint32_t>& skinBase, float maxDistance) const;

    std::string stats() const;
    size_t count() const { return m_people.size(); }
    // Zebrastreifen, an denen gerade jemand wartet oder darüber geht (für den Verkehr)
    const std::vector<uint8_t>& zebraBusy() const { return m_zebraBusy; }

private:
    // --- Gehweg-Netz ---------------------------------------------------------
    struct WalkNode {
        glm::vec2 p{0.0f};
        float y = 0.0f;
        glm::vec2 road{0.0f}; // Richtung zur Fahrbahn (Bordstein), 0 = keine
        std::vector<uint32_t> next;
        bool crossing = false; // Teil eines Zebrastreifens (auf der Fahrbahn)
        int zebra = -1;        // Index in RoadNetwork::zebras()
    };
    int m_zebraCount = 0;
    std::vector<uint8_t> m_zebraBusy;
    std::vector<float> m_zebraHeld; // wie lange schon ununterbrochen belegt (s)
    std::vector<float> m_zebraFree; // wie lange schon frei (s)
    static constexpr float kZebraMaxHold = 14.0f;
    std::vector<WalkNode> m_nodes;
    std::vector<int> m_comp; // zusammenhängender Teil je Knoten
    int m_compCount = 0;
    // Grobes Raster für "nächster Knoten"
    std::vector<std::vector<uint32_t>> m_grid;
    glm::vec2 m_gridMin{0.0f};
    int m_gridW = 0, m_gridH = 0;
    static constexpr float kGridCell = 8.0f;
    uint32_t nearestNode(glm::vec2 p, float maxDist) const; // UINT32_MAX = keiner
    std::vector<uint32_t> findPath(uint32_t from, uint32_t to) const;
    float groundY(glm::vec2 p) const;

    enum class PlaceKind : uint8_t { Door, Shop };
    struct Place {
        PlaceKind kind = PlaceKind::Door;
        glm::vec2 p{0.0f};       // Stelle vor der Tür/dem Fenster (auf dem Gehweg)
        glm::vec2 facing{0.0f};  // Blick zur Fassade
        glm::vec3 look{0.0f};    // Punkt, auf den man schaut (Fenstermitte)
        float y = 0.0f;
        uint32_t node = UINT32_MAX;
    };
    std::vector<Place> m_places;
    std::vector<uint32_t> m_doors, m_shops;
    void rebuildPlaces(const Kit& kit, const std::function<bool(glm::vec2)>& blocked);
    bool m_netBuilt = false;
    uint32_t m_netRoads = 0, m_netLots = 0; // Stand von Straßen und Grundrissen, für den das Netz gilt
    struct EdgeBox { // Straße mit Rahmen (halbe Breite schon dazu), für groundY
        uint32_t id = 0;
        glm::vec2 lo{0.0f}, hi{0.0f};
    };
    std::vector<EdgeBox> m_edgeBoxes;
    uint32_t edgeAt(glm::vec2 p) const; // wie RoadNetwork::edgeAt, prüft nur Straßen in der Nähe
    const RoadNetwork* m_roads = nullptr;
    const LotCollection* m_lots = nullptr;

    // --- Leute ---------------------------------------------------------------
    struct Person {
        uint32_t id = 0;
        int body = 0;                 // Index in m_outfits
        std::vector<int> meshes;      // Modelle, die zusammen die Figur ergeben (Kleidung, Mütze/Haare)
        int bagMesh = -1;             // Tüte (nur beim Gehen mit carry)
        int shovelMesh = -1;          // Schaufel (nur beim Schippen)
        int palette = 0;
        float scale = 1.0f;
        bool child = false;
        glm::vec2 pos{0.0f};
        float y = 0.0f;
        float heading = 0.0f;         // Blickrichtung des Körpers (Bogenmaß, 0 = +z)
        float speed = 1.3f;           // Gehtempo m/s
        float curSpeed = 0.0f;
        float phase = 0.0f;           // Schrittzyklus 0..1
        Activity activity = Activity::Walk;
        float timer = 0.0f;           // Restzeit der Tätigkeit
        float age = 0.0f;
        std::vector<glm::vec2> path;  // Wegpunkte
        std::vector<float> pathY;
        std::vector<uint8_t> pathCross; // Wegpunkt liegt auf einem Überweg (Fahrbahn)
        std::vector<int> pathZebra;     // Zebrastreifen des Wegpunkts (-1 = keiner)
        size_t pathIndex = 0;
        glm::vec2 groundFor{1e9f};    // hier wurde groundAhead zuletzt gemessen
        float groundAhead = 0.0f;     // Boden unter den Füßen (beim Gehen laufend neu)
        int goalPlace = -1;           // Ziel (Tür/Laden), -1 = nur bummeln
        bool goalEnter = false;       // am Ziel ins Haus gehen (verschwinden)
        int waitCrossAt = -1;         // Wegpunkt, vor dem nach Autos geschaut wird
        glm::vec3 lookAt{0.0f};
        bool hasLook = false;
        float lookBlend = 0.0f;
        glm::vec2 headYawPitch{0.0f}; // aktuelle Kopfdrehung (geglättet)
        float gesture = 0.0f;         // Phase für Gesten (Reden, Schippen ...)
        int group = -1;
        uint32_t seed = 0;
        bool carry = false;           // Einkaufstüte
        float stride = 1.0f;          // Schrittlänge-Faktor
        float posture = 0.0f;         // 0 = aufrecht, 1 = gebeugt (älter)
        float blendWalk = 1.0f;       // 1 = Gehen, 0 = Stehen (weicher Übergang)
        bool gone = false;
        float unseen = 0.0f;
        uint32_t scene = 0;           // gehört zu diesem Ereignis (0 = keins)
        uint32_t marker = 0;          // gehört zu diesem Einsatz (0 = keiner)
        bool run = false;             // rennt
        bool shock = false;           // Hände am Kopf (beim Zuschauen)
        bool wave = false;            // winkt
        bool point = false;           // zeigt hin (beim Zuschauen)
        bool vanishAtEnd = false;     // verschwindet am Ziel (Dieb)
        int kneelMode = 0;            // 0 aufheben, 1 aufhelfen, 2 Schnee formen
        float lying = 0.0f;           // 0 steht .. 1 liegt
        float fallT = 0.0f;
        float stuckT = 0.0f;          // wie lange schon kein Durchkommen (dann umkehren)           // Zeit seit Beginn des Sturzes (Ausrutschen, dann Fallen)
        glm::vec2 target{0.0f};       // Platz im Ereignis
        bool hasTarget = false;
        uint32_t boardCar = 0;        // geht zu diesem Auto und steigt ein
        bool boarding = false;        // steht an der Autotür
        bool riding = false;          // sitzt (Kind auf dem Schlitten)
        // Fahrgast (Activity::Ride, siehe PeopleRide.cpp)
        uint32_t stopKey = 0;         // Haltestelle (0 = kein Fahrgast)
        int rideStage = 0;            // 0 auf dem Weg, 1 wartet, 2 zur Tür, 3 hinein, 4 heraus, 5 geht weg
        int rideSlot = -1;
        bool leaving = false;         // war lange genug unterwegs: geht nur noch in ein Haus
        uint32_t rideQueue = 0; // Reihenfolge in der Schlange vor der Tür
        uint32_t rideVeh = 0;
        int rideDoor = 0;
        glm::vec2 rideOut{0.0f}, rideIn{0.0f}, rideFrom{0.0f};
        float rideInY = 0.0f, rideFromY = 0.0f, rideT = 0.0f, rideDelay = 0.0f;
        // Ein-/Aussteigen (Activity::Car)
        bool hidden = false;          // sitzt im Auto (nicht zeichnen)
        bool carExit = false;         // true = steigt aus
        uint32_t carCar = 0;          // dieses Auto (Tür zeichnen)
        float carT = 0.0f;            // Zeit seit Beginn
        float duck = 0.0f;            // 0 aufrecht .. 1 geduckt
        bool carHandRight = false;    // Tür auf der rechten Seite der Person
        glm::vec2 carSpot{0.0f};      // vor der Tür (Boden, außen)
        glm::vec2 carSide{1.0f, 0.0f};// vom Auto nach außen
        glm::vec2 carFwd{0.0f, 1.0f}; // Fahrtrichtung
        float pitch = 0.0f;           // Neigung beim Rodeln (+ = vorn tiefer)
        float sledV = 0.0f;           // Tempo beim Rodeln
        // Begleiter: 1 = Hund an der Leine, 2 = Schlitten an der Schnur (evtl. mit Kind darauf)
        int companion = 0;
        struct Companion {
            glm::vec2 pos{0.0f};
            float y = 0.0f;
            float heading = 0.0f;
            float phase = 0.0f;
            float curSpeed = 0.0f;
            float scale = 1.0f;
            float sniff = 0.0f;
            float pitch = 0.0f;   // Schlitten am Hang: + = vorn tiefer
            int palette = 0;
            bool rider = false;
            int riderBody = 0;
            std::vector<int> riderMeshes;
            int riderPalette = 0;
            uint32_t riderSeed = 0;
            float riderScale = 0.62f;
            bool loose = false;   // Hund hat sich losgerissen
            glm::vec2 runTo{0.0f};
        } comp;
    };
    std::vector<Person> m_people;
    std::optional<glm::vec2> m_player;
    glm::vec2 m_playerVel{0.0f};
    std::optional<PlayerCarBox> m_playerCar;
    std::optional<Person> m_figure; // immer dieselbe Person
    PlayerFigure::Mode m_figureMode = PlayerFigure::Mode::Off;
    void dodgePlayerCar(float dt);
    uint32_t m_nextId = 1;
    std::mt19937 m_rng{12345u};
    float rnd(float a, float b);
    int irand(int n);

    // Modelle: Figuren-Varianten (je eine Liste von Modellen) nach Körper
    struct Outfit {
        int skeleton = 0;
        std::vector<int> meshes;
        bool female = false;
        char tag = 'M';
    };
    // Zusatzteile je Körper (Anfangsbuchstabe des Modellnamens): Mützen, Frisuren, Tüte, Schaufel
    struct Extras {
        std::vector<int> hats, hairs;
        int longHair = -1;
        int bag = -1, shovel = -1;
    };
    Extras extrasFor(char tag) const;
    void setCarDoor(Person& p, const CarDoor& e, bool exiting) const;
    const Terrain* m_terrain = nullptr;
    std::function<bool(glm::vec2, float)> m_built;
    std::function<float(glm::vec2)> m_doorWeight;
    float groundAt(glm::vec2 p, float fallback) const;
    bool findHill(glm::vec2 center, float radius, bool test, glm::vec2& top, glm::vec2& bottom, glm::vec2& runOut,
                  uint32_t& node) const;
    static float carDoorOpen(const Person& p);
    std::vector<std::pair<char, Extras>> m_extras;
    std::vector<Outfit> m_outfits;
    const SkinnedModelSet* m_models = nullptr;
    std::vector<int> m_palettes;
    std::vector<HumanRig> m_rigs; // je Skelett

    glm::mat4 m_viewProj{1.0f};
    glm::vec3 m_eye{0.0f, 50.0f, 50.0f};
    glm::vec3 m_target{0.0f};
    bool m_hasViewer = false;
    bool visible(glm::vec3 p, float r) const;
    int m_fixedCount = -1;
    bool m_showcase = false;
    float m_hour = 12.0f;
    int m_nextGroup = 1;

    // Hund und Schlitten: eigene kleine Skelette (tools/blender/people_kit.py)
    struct PropRig {
        int mesh = -1;
        int skel = -1;
        int j[16];
        int seg1 = -1, seg2 = -1;     // Leine/Schnur in zwei Hälften
        glm::vec3 start{0.0f};        // Anfang der Leine (Modellraum)
        glm::vec3 rest1{0.0f}, rest2{0.0f};
        float length = 1.0f;
    };
    PropRig m_dog, m_sled;

    // --- Ereignisse -----------------------------------------------------------
    struct Scene {
        uint32_t id = 0;
        SceneKind kind = SceneKind::Slip;
        float t = 0.0f;
        float dur = 20.0f;
        int stage = 0;
        glm::vec2 at{0.0f};
        float y = 0.0f;
        glm::vec2 dir{1.0f, 0.0f};
        std::vector<uint32_t> members; // [0] = Hauptperson
        std::vector<int> team;
        std::vector<float> until; // Zuhörer: so lange bleiben sie
        int snowman = -1;
        int place = -1;
        bool over = false;
        // Rodeln: Hang von top nach at (unten, mit Auslauf bis runOut), Zugang über den Gehweg-Punkt access
        glm::vec2 top{0.0f};
        glm::vec2 runOut{0.0f};
        glm::vec2 access{0.0f};
        float accessY = 0.0f;
        std::vector<int> runs;
        std::vector<int> maxRuns;
    };
    std::vector<Scene> m_scenes;
    uint32_t m_nextScene = 1;
    float m_sceneTimer = 25.0f;
    int m_sceneTest = -1;
    int m_sceneCount[static_cast<int>(SceneKind::Count)] = {};
    struct Snowman {
        glm::vec2 pos{0.0f};
        float y = 0.0f;
        float heading = 0.0f;
        float grow = 0.0f;
        float scale = 1.0f;
    };
    std::vector<Snowman> m_snowmen;
    struct Snowball {
        glm::vec3 p{0.0f}, v{0.0f};
        float life = 0.0f;
    };
    std::vector<Snowball> m_snowballs;
    std::vector<uint32_t> m_throws; // Personen, die gerade einen Schneeball loslassen
    struct PropMesh {
        int mesh = -1;
        int skel = -1;
    };
    PropMesh m_snowmanMesh, m_ballMesh;
    int m_snowPalette = 0;
    struct MarkerCrew {
        uint32_t marker = 0;
        int kind = 0;
        std::vector<uint32_t> members;
        float medicFor = 0.0f;
        float policeFor = 0.0f;
    };
    std::vector<MarkerCrew> m_crews;
    std::vector<uint32_t> m_crewsDone; // Einsätze, die schon Leute bekommen haben

    Person* findPerson(uint32_t id);
    bool eligible(const Person& p) const;
    void release(Person& p);
    void updateScenes(float dt);
    bool startScene(SceneKind kind, bool test);
    bool sceneStep(Scene& s, float dt);   // false = vorbei
    int spawnFromDoor(glm::vec2 near, float radius, float childChance, bool visibleOk); // Index in m_people oder -1
    void goTo(Person& p, glm::vec2 to, float y);
    bool arrived(const Person& p) const;
    bool shortWalk(glm::vec2 a, glm::vec2 b) const; // Fußweg kaum länger als die Luftlinie (nicht ums Eck)
    glm::vec2 throwHand(const Person& p) const;
    std::vector<uint32_t> m_boarded;
    int m_exitCount = 0, m_boardCount = 0; // bisher ausgestiegen / eingestiegen (Statistik)
    glm::vec3 handWorld(const Person& p) const;
    glm::vec3 companionHand(const Person& p) const; // Handziel in Körper-Achsen (rechts, hoch, vorn)
    void updateCompanion(Person& p, float dt);
    glm::vec2 pointAhead(const Person& p, float dist) const;
    void poseProp(const PropRig& rig, const Person& p, const glm::mat4& model, std::vector<glm::vec4>& bones) const;
    std::vector<int> dress(int body, uint32_t seed, bool child) const;
    Person makePerson(glm::vec2 pos, float y, float heading, float childChance);

    // --- Fahrgäste (PeopleRide.cpp) ---
    struct PlatformState {
        bool filled = false;
        float timer = 0.0f;
    };
    struct Ride { // Fahrzeug mit offenen Türen
        float t = 0.0f;
        bool seen = true;
        bool closing = false;
        std::vector<float> free; // je Tür: ab dann ist sie frei
    };
    std::vector<Platform> m_platforms;
    std::function<float(uint32_t)> m_rideExits;
    std::map<uint32_t, PlatformState> m_platformState;
    uint32_t m_rideQueue = 0;
    // Nachbarsuche: Personen nach Bodenfeldern sortiert (statt jeder gegen jeden)
    std::vector<int> m_cellHead, m_cellNext;
    void buildCells();
    template <class F> void eachNear(glm::vec2 q, F&& f) const; // Felder rund um q (alles bis 4,5 m sicher dabei)
    void limitCrowd(int target);
    std::map<uint32_t, Ride> m_rides;
    int m_rideIn = 0, m_rideOut = 0;
    const Platform* platform(uint32_t key) const;
    float platformY(const Platform& pl, glm::vec2 q) const;
    glm::vec2 platformSlot(const Platform& pl, int slot) const;
    int freeSlot(const Platform& pl);
    bool addWaiting(const Platform& pl, bool direct);
    void updateRides(float dt, const std::vector<VehicleView>& cars);
    void stepRide(Person& p, float dt);

    int targetCount() const;
    bool spawn(bool unseenOnly);
    void newErrand(Person& p);
    void followGround(Person& p, float dt) const; // Höhe beim Gehen: wirklicher Boden statt Linie zwischen Wegpunkten
    void keepOnPath(Person& p) const; // nicht weiter als ein Stück neben dem Laufweg (sonst durch Wände)
    void startWalk(Person& p, glm::vec2 to, float toY, int place, bool enter);
    void stepPerson(Person& p, float dt, const std::vector<VehicleView>& cars, const std::vector<glm::vec3>& spots);
    bool carNear(glm::vec2 a, glm::vec2 b, const std::vector<VehicleView>& cars, glm::vec3* nearest,
                 bool movingOnly = false) const;

    // Pose einer Person berechnen (Knochen anhängen)
    void posePerson(const Person& p, std::vector<glm::vec4>& bones) const;
};

// Wartebereiche aller Haltestellen mit Linie und aller Bahnhöfe mit Zug (PeopleRide.cpp)
std::vector<People::Platform> passengerPlatforms(const RoadNetwork& roads, const LotCollection& lots, const Transit& transit,
                                                 const Railway& railway);

} // namespace tt
