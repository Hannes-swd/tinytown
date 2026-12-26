#pragma once

#include "geometry/Mesh.h"
#include "geometry/Polyline.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tt {

// Endloses Gelände in Höhenstufen (Diorama): jede 2-m-Rasterzelle hat eine ganzzahlige Stufe
// (je 1,5 m). Die Stufen kommen aus Rauschen und werden erst erzeugt, wenn man hinschaut;
// Änderungen (Werkzeug, Einebnen unter Bauten) bleiben gespeichert.
// Die sichtbare Höhe ist weich: Das Stufenfeld wird geglättet, die Kanten verlaufen als
// geschwungene Linien mit kurzen Felsböschungen. Plateaus bleiben exakt eben.
// Flüsse (erzeugt und selbst gezeichnet) graben ein Bett mit Ufer; das Tal drumherum fällt
// in Terrassen zum Fluss ab.
class Terrain {
public:
    static constexpr float kStep = 1.5f;      // Höhe einer Stufe
    static constexpr float kCell = 2.0f;      // Kantenlänge einer Rasterzelle
    static constexpr int kChunkCells = 32;    // Zellen je Chunk-Seite (64 m)
    static constexpr float kChunkSize = kCell * kChunkCells;
    static constexpr int kMinLevel = -2;
    static constexpr int kMaxLevel = 8;
    static constexpr float kWaterLevel = -0.55f; // Wasserspiegel der Flüsse

    explicit Terrain(uint32_t seed = 7);

    // Höhe (geglättet, mit Flussbett) und Flächennormale an einer Bodenstelle
    float heightAt(glm::vec2 p) const;
    glm::vec3 normalAt(glm::vec2 p) const;
    // Stufe der Zelle, in der p liegt
    int levelAt(glm::vec2 p) const;
    // Abstand zum nächsten Flussufer in Metern (negativ = im Wasser)
    float riverEdgeAt(glm::vec2 p) const;

    // Sichtstrahl -> Punkt auf dem Gelände (nullopt: trifft nicht)
    std::optional<glm::vec3> raycast(glm::vec3 origin, glm::vec3 dir, float maxT = 1500.0f) const;

    // Werkzeug: alle Zellen im Kreis um eine Stufe heben (delta > 0) oder senken.
    // locked(p) = true: Zelle darf nicht verändert werden (Straße/Grundstück). Übernimmt sofort.
    int raise(glm::vec2 center, float radius, int delta, const std::function<bool(glm::vec2)>& locked);

    // Zellen im Rechteck lo..hi, für die inside(p) gilt, auf Stufe 0 setzen (vorläufig: Bauten
    // stehen noch auf Höhe 0). Ohne Übernehmen -> danach limitSlopes()/commit().
    // rule(p, level, cap): false = Zelle bleibt; sonst Stufe setzen und für limitSlopes die Höhe merken,
    // an der sich die Umgebung orientiert (cap, z. B. Stufe des Terrassenstreifens darüber)
    int flattenArea(glm::vec2 lo, glm::vec2 hi, const std::function<bool(glm::vec2, int&, int&)>& rule);
    // Hänge um die eingeebneten Zellen begrenzen: höchstens eine Stufe je metersPerLevel (senkt nur ab)
    void limitSlopes(float metersPerLevel);
    // Änderungen übernehmen: Glättung und Meshes der betroffenen Chunks erneuern
    void commit();
    // Vorgemerkte Einebnung verwerfen, wenn nichts geändert wurde
    void discardPending() {
        m_anchors.clear();
        m_before.clear();
    }
    // Liegt seit dem letzten commit irgendeine Zelle anders als vorher? (Hin und zurück geändert zählt nicht)
    bool hasPendingChange() const;

    // Selbst gezeichneter Fluss (Mittellinie, halbe Breite)
    void addRiver(const Polyline& path, float halfWidth);
    std::vector<Polyline> riverPaths() const; // selbst gezeichnete Flüsse (Mittellinien)
    // Spielstand: was vom erzeugten Gelände abweicht (gezeichnete Flüsse, Auffüllungen, geänderte Zellen)
    struct SavedRiver {
        Polyline path;
        float halfWidth = 4.0f;
    };
    struct SavedCell {
        glm::ivec2 cell{0};
        int level = 0;
    };
    struct SavedState {
        uint32_t seed = 7;
        std::vector<SavedRiver> rivers;
        std::vector<glm::vec3> fills; // x, z, Radius
        std::vector<SavedCell> cells;  // Stufe weicht vom Erzeugten ab
    };
    SavedState saveState() const;
    // Ersetzt das ganze Gelände (alle Chunks werden neu erzeugt und neu gezeichnet)
    void loadState(const SavedState& state);
    uint32_t seed() const { return m_seed; }
    // Fluss an dieser Stelle auffüllen (Kreis wird Land, Ufer rundum). false = kein Wasser dort
    bool fillRiver(glm::vec2 center, float radius);

    // Straßen: Höhenverlauf entlang der Mittellinie. Daneben folgt der Boden der Fahrbahn (Damm
    // oder Einschnitt mit kShoulder breiter Böschung), unter Brückenfeldern bleibt er, wie er ist.
    static constexpr float kShoulder = 3.5f;
    struct Corridor {
        Polyline path;
        std::vector<float> heights;  // je Punkt von path
        std::vector<uint8_t> bridge; // je Segment: 1 = Brückenfeld
        float halfWidth = 3.5f;
    };
    // Ersetzt alle Straßen-Korridore; erneuert die Meshes der betroffenen Chunks
    void setCorridors(std::vector<Corridor> corridors);

    // Grundstücke (Umriss + Terrassenstreifen): darin folgt der Boden keiner Straße und bleibt immer
    // unter der Platte, damit nichts durch das Grundstück ragt
    struct Cover {
        Polyline outline;
        glm::vec2 axis{1.0f, 0.0f};
        std::vector<float> cuts;
        std::vector<int> levels;
        float plateOffset = 0.16f; // Platte über der Stufe
    };
    void setCovers(std::vector<Cover> covers);

    struct ChunkKey {
        int x = 0;
        int z = 0;
        bool operator==(const ChunkKey&) const = default;
    };
    static ChunkKey chunkOf(glm::vec2 p);
    struct ChunkMesh {
        MeshData ground;
        MeshData water;
    };
    ChunkMesh buildChunk(ChunkKey key) const;
    // Mehrere Chunks auf einmal, auf mehrere Threads verteilt (z. B. nach dem Bauen einer Straße)
    std::vector<ChunkMesh> buildChunks(const std::vector<ChunkKey>& keys) const;
    // Ferne Landschaft beim weiten Rauszoomen: grobes Gitter aus n x n Zellen à cell Metern ab origin.
    // Zellen, die ganz von geladenen Detail-Chunks bedeckt sind (loaded), bleiben frei; ein Ring
    // darum wird abgesenkt mitgezeichnet, damit an der Grenze keine Ritzen entstehen.
    // Höhen: wo das Gelände schon fein berechnet ist, genau; sonst aus dem Rauschen (ohne Glättung).
    ChunkMesh buildFar(glm::vec2 origin, float cell, int n, const std::function<bool(ChunkKey)>& loaded) const;
    // Dasselbe in Häppchen über mehrere Bilder (kein Ruckeln): startFar, dann stepFar bis true, dann finishFar
    struct FarJob {
        glm::vec2 origin{0.0f};
        float cell = 16.0f;
        int n = 0;
        uint32_t version = 0; // Geländestand beim Start (geändert = neu anfangen)
        std::vector<uint8_t> covered, drawn;
        std::vector<float> rn, hs, es;
        int phase = 0;
        int row = 0;
        bool isCovered(int i, int j) const {
            return i >= 0 && j >= 0 && i < n && j < n && covered[static_cast<size_t>(j * n + i)] != 0;
        }
    };
    FarJob startFar(glm::vec2 origin, float cell, int n, const std::function<bool(ChunkKey)>& loaded) const;
    bool stepFar(FarJob& job, double budgetMs) const; // true = fertig
    ChunkMesh finishFar(const FarJob& job) const;
    // Grobe Höhe für die Ferne (erzeugt keine Chunks)
    float farHeightAt(glm::vec2 p) const;
    float farHeightAt(glm::vec2 p, float knownRiverEdge) const; // Flussabstand schon bekannt
    // Chunks, deren Mesh sich seit dem letzten Aufruf geändert hat; leert die Liste
    std::vector<ChunkKey> takeDirtyChunks();
    uint32_t version() const { return m_version; }

private:
    static constexpr int kCells2 = kChunkCells * kChunkCells;
    struct Chunk {
        std::array<int8_t, kCells2> levels{};
        std::array<float, kCells2> field{};     // geglättetes Stufenfeld an den Zellmitten
        std::array<float, kCells2> riverEdge{}; // Abstand zum Flussufer an den Zellmitten
        bool fieldValid = false;
    };
    static int64_t key64(int x, int z) { return (static_cast<int64_t>(x) << 32) ^ static_cast<uint32_t>(z); }
    static int floorDiv(int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }
    static glm::vec2 cellCenter(glm::ivec2 c) { return (glm::vec2(c) + 0.5f) * kCell; }
    static glm::ivec2 cellOf(glm::vec2 p) { return glm::ivec2(glm::floor(p / kCell)); }

    Chunk& chunk(int cx, int cz) const; // erzeugt bei Bedarf
    Chunk& chunkOfCell(glm::ivec2 c, int& index) const;
    int level(glm::ivec2 c) const;
    void setLevel(glm::ivec2 c, int level);
    float field(glm::ivec2 c) const;
    float riverEdge(glm::ivec2 c) const;
    void computeField(Chunk& ch, int cx, int cz) const;
    void computeRivers(Chunk& ch, int cx, int cz) const;
    float riverNoise(glm::vec2 q) const; // Nulllinien = erzeugte Flüsse
    float generatedRiverEdge(glm::vec2 p) const;
    int generatedLevel(glm::vec2 p, float riverEdge) const;
    float fieldAt(glm::vec2 p) const;
    glm::vec2 riverFlowAt(glm::vec2 p) const; // Fließrichtung (Einheitsvektor) am nächsten Fluss
    void markDirty(glm::ivec2 lo, glm::ivec2 hi);

    uint32_t m_seed;
    mutable std::unordered_map<int64_t, std::unique_ptr<Chunk>> m_chunks;
    struct River {
        Polyline path;
        float halfWidth = 4.0f;
        glm::vec2 lo{0.0f};
        glm::vec2 hi{0.0f};
    };
    std::vector<River> m_rivers;
    std::vector<glm::vec3> m_fills; // aufgefüllte Kreise (x, z, Radius)
    struct CorridorData {
        Corridor c;
        glm::vec2 lo{0.0f};
        glm::vec2 hi{0.0f};
    };
    std::vector<CorridorData> m_corridors;
    // Höhe der nächsten Straße bei p und wie stark der Boden ihr folgt (0..1)
    float corridorBlend(glm::vec2 p, float& height) const;
    struct CoverData {
        Cover c;
        glm::vec2 lo{0.0f}, hi{0.0f};
    };
    std::vector<CoverData> m_covers;
    // Je Chunk: welche Korridore und Grundstücke hineinragen (Nummern, aufsteigend), damit eine Höhenabfrage nicht
    // die ganze Stadt durchsucht
    std::unordered_map<int64_t, std::vector<uint32_t>> m_corridorsAt;
    std::unordered_map<int64_t, std::vector<uint32_t>> m_coversAt;
    template <typename Item>
    static void indexByChunk(const std::vector<Item>& items, std::unordered_map<int64_t, std::vector<uint32_t>>& at) {
        at.clear();
        for (uint32_t i = 0; i < items.size(); ++i) {
            const ChunkKey a = chunkOf(items[i].lo);
            const ChunkKey b = chunkOf(items[i].hi);
            for (int cz = a.z; cz <= b.z; ++cz) {
                for (int cx = a.x; cx <= b.x; ++cx) {
                    at[key64(cx, cz)].push_back(i);
                }
            }
        }
    }
    static const std::vector<uint32_t>& itemsAt(const std::unordered_map<int64_t, std::vector<uint32_t>>& at, glm::vec2 p) {
        static const std::vector<uint32_t> kNone;
        const ChunkKey k = chunkOf(p);
        const auto it = at.find(key64(k.x, k.z));
        return it != at.end() ? it->second : kNone;
    }
    // Höchste erlaubte Bodenhöhe in einem Grundstück (nullopt = kein Grundstück)
    std::optional<float> coverCap(glm::vec2 p) const;
    void markChunksDirty(glm::vec2 lo, glm::vec2 hi);
    std::unordered_map<int64_t, int> m_before;  // mit setLevel geänderte Zellen -> Stufe beim letzten commit
    std::unordered_map<int64_t, int> m_anchors; // von flattenArea gesetzte Zellen -> Bezugsstufe (bis commit)
    glm::ivec4 m_dirty{0, 0, -1, -1};          // geänderte Zellen seit dem letzten commit
    std::unordered_set<int64_t> m_meshDirty;   // Chunks mit veraltetem Mesh
    uint32_t m_version = 1;
};

class RoadNetwork;
class LotCollection;

// Liegt p auf oder näher als margin an einer Straße oder einem Grundstück?
bool nearBuilt(glm::vec2 p, const RoadNetwork& roads, const LotCollection& lots, float margin);
// Vorläufig (bis Grundstücke am Hang gehen): Gelände unter Grundstücken auf Stufe 0 bringen,
// Hänge drumherum abflachen. Liefert true, wenn sich etwas geändert hat (commit schon erledigt).
bool levelUnderBuildings(Terrain& terrain, const RoadNetwork& roads, const LotCollection& lots, float margin);

} // namespace tt
