#include "game/SaveGame.h"

#include "city/Lots.h"
#include "city/Nature.h"
#include "city/RoadNetwork.h"
#include "city/Terrain.h"
#include "game/Traffic.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <set>
#include <type_traits>

namespace tt {

namespace {

constexpr uint32_t kMagic = 0x56535454u; // "TTSV"
constexpr uint32_t kVersion = 19;   // 2: Ruinen (Lot::ruins), 3: Gehwege an Straßen, 4: Einbahnstraßen, 5: Kreisverkehr,
                                    // 6: Leitungen (Strom/Wasser) an Straßen,
                                    // 7: Blöcke des Blockrands in upgrades/facades/ruins (Schlüssel kBlockFlag | Nr.;
                                    //    Format gleich, ältere Programme sollen solche Stände aber nicht laden),
                                    // 8: Stadtwerte (Geld, Belegung der Häuser), 9: Einwohner je Haus statt Belegung,
                                    // 10: Sandkasten (unbegrenztes Geld), 11: was je Teil bezahlt wurde (Abriss),
                                    // 19: Wetter, 12: Haushalt (Steuersätze, Kredite),
                                    // 13: Stadtteile (Umriss, Name, Regeln); Parks und Plätze als öffentliche Bauten,
                                    // 14: Zonen (Wohnen/Gewerbe/Industrie) und unbebaute Plätze je Grundstück,
                                    //     Alter je Haus (Kinder, Senioren), belegte Gräber
                                    // 15: Nahverkehr (Haltestellen, Buslinien)
                                    // 16: Eisenbahn (Gleise, Zuglinien)
                                    // 17: Anschlüsse an Nachbarstädte (Handel)
                                    // 18: Tempo und genaue Spurzahl (Einbahn) je Straße
constexpr uint32_t kOldestVersion = 1; // ältere Stände lassen sich noch laden
const char* const kExtension = ".ttsave";

// ---------------------------------------------------------------------------
// Archiv: dieselbe Funktion schreibt und liest (io), damit Speichern und Laden nie auseinanderlaufen
// ---------------------------------------------------------------------------
class Archive {
public:
    explicit Archive(std::vector<uint8_t>& out) : m_out(&out) {}
    Archive(const uint8_t* data, size_t size) : m_in(data), m_size(size) {}
    bool reading() const { return m_out == nullptr; }
    bool ok() const { return m_ok; }
    uint32_t version = kVersion; // Version der gelesenen Datei (ab dem Kopf gültig)
    size_t remaining() const { return m_size - m_pos; }
    void fail() { m_ok = false; }
    void raw(void* p, size_t n) {
        if (m_out) {
            const auto* b = static_cast<const uint8_t*>(p);
            m_out->insert(m_out->end(), b, b + n);
            return;
        }
        if (!m_ok || n > m_size - m_pos) {
            m_ok = false;
            std::memset(p, 0, n);
            return;
        }
        std::memcpy(p, m_in + m_pos, n);
        m_pos += n;
    }

private:
    std::vector<uint8_t>* m_out = nullptr;
    const uint8_t* m_in = nullptr;
    size_t m_size = 0;
    size_t m_pos = 0;
    bool m_ok = true;
};

template <class T>
    requires std::is_arithmetic_v<T>
void io(Archive& a, T& v) {
    a.raw(&v, sizeof(T));
}
template <class T>
    requires std::is_enum_v<T>
void io(Archive& a, T& v) {
    auto u = static_cast<std::underlying_type_t<T>>(v);
    io(a, u);
    v = static_cast<T>(u);
}
void io(Archive& a, glm::vec2& v) { io(a, v.x); io(a, v.y); }
void io(Archive& a, glm::vec3& v) { io(a, v.x); io(a, v.y); io(a, v.z); }
void io(Archive& a, glm::ivec2& v) { io(a, v.x); io(a, v.y); }
void io(Archive& a, glm::ivec4& v) { io(a, v.x); io(a, v.y); io(a, v.z); io(a, v.w); }

// Anzahl vor Listen; beim Lesen gegen kaputte Dateien abgesichert (jedes Element hat mindestens 1 Byte)
bool ioCount(Archive& a, uint32_t& n) {
    io(a, n);
    if (a.reading() && n > a.remaining()) {
        a.fail();
        return false;
    }
    return a.ok();
}
void io(Archive& a, std::string& s) {
    uint32_t n = static_cast<uint32_t>(s.size());
    if (!ioCount(a, n)) {
        return;
    }
    s.resize(n);
    if (n > 0) {
        a.raw(s.data(), n);
    }
}
void io(Archive& a, std::vector<bool>& v) {
    uint32_t n = static_cast<uint32_t>(v.size());
    if (!ioCount(a, n)) {
        return;
    }
    v.resize(n);
    for (uint32_t i = 0; i < n; ++i) {
        uint8_t b = v[i] ? 1 : 0;
        io(a, b);
        v[i] = b != 0;
    }
}
template <class T>
void io(Archive& a, std::vector<T>& v) {
    uint32_t n = static_cast<uint32_t>(v.size());
    if (!ioCount(a, n)) {
        return;
    }
    v.resize(n);
    for (T& x : v) {
        io(a, x);
        if (!a.ok()) {
            return;
        }
    }
}
template <class T>
void io(Archive& a, std::set<T>& s) {
    std::vector<T> v(s.begin(), s.end());
    io(a, v);
    if (a.reading()) {
        s = std::set<T>(v.begin(), v.end());
    }
}
template <class K, class V>
void io(Archive& a, std::map<K, V>& m) {
    uint32_t n = static_cast<uint32_t>(m.size());
    if (!ioCount(a, n)) {
        return;
    }
    if (!a.reading()) {
        for (auto& [k, v] : m) {
            K key = k;
            io(a, key);
            io(a, v);
        }
        return;
    }
    m.clear();
    for (uint32_t i = 0; i < n && a.ok(); ++i) {
        K key{};
        V value{};
        io(a, key);
        io(a, value);
        m.emplace(key, std::move(value));
    }
}

// --- Straßen -----------------------------------------------------------------
void io(Archive& a, RoadNetwork::Node& n) {
    io(a, n.position);
    io(a, n.edges);
}
void io(Archive& a, RoadNetwork::Edge& e) {
    io(a, e.a);
    io(a, e.b);
    io(a, e.path);
    io(a, e.type);
    io(a, e.width);
    io(a, e.lanes);
    if (a.version >= 3) {
        io(a, e.sidewalk);
    }
    if (a.version >= 4) {
        io(a, e.oneWay);
    }
    if (a.version >= 5) {
        io(a, e.ring);
    }
    if (a.version >= 6) {
        io(a, e.utilities);
    }
    if (a.version >= 18) {
        io(a, e.exactLanes);
        io(a, e.speed);
    }
}

// --- Häuser ------------------------------------------------------------------
void io(Archive& a, HouseUpgrade& u) {
    io(a, u.type);
    io(a, u.floors);
}
void io(Archive& a, GardenAddon& g) {
    io(a, g.kind);
    io(a, g.level);
}
void io(Archive& a, HouseShape::FreeBlock& b) {
    io(a, b.poly);
    io(a, b.level);
}
void io(Archive& a, HouseShape& s) {
    io(a, s.center);
    io(a, s.axisX);
    io(a, s.axisY);
    io(a, s.halfSize);
    io(a, s.cell);
    io(a, s.wings);
    io(a, s.levels);
    io(a, s.blocks);
    io(a, s.cuts);
}
void io(Archive& a, FacadeWindow& w) {
    io(a, w.pos);
    io(a, w.normal);
    io(a, w.y);
    io(a, w.kind);
    io(a, w.scale);
    io(a, w.shutters);
    io(a, w.flowerbox);
    io(a, w.balcony);
}
void io(Archive& a, FacadeDeco& d) {
    io(a, d.pos);
    io(a, d.normal);
    io(a, d.y);
    io(a, d.kind);
    io(a, d.roll);
    io(a, d.scale);
}
void io(Archive& a, FacadeErase& e) {
    io(a, e.pos);
    io(a, e.normal);
    io(a, e.y);
    io(a, e.radius);
}
void io(Archive& a, RoofSettings& r) {
    io(a, r.kind);
    io(a, r.pitchDeg);
    io(a, r.overhang);
    io(a, r.ridge);
    io(a, r.material);
}
void io(Archive& a, RoofItem& r) {
    io(a, r.pos);
    io(a, r.kind);
}
void io(Archive& a, FacadeEdits& f) {
    io(a, f.windows);
    io(a, f.removed);
    io(a, f.deco);
    io(a, f.erased);
    io(a, f.roof);
    io(a, f.wingRoofs);
    io(a, f.roofItems);
    io(a, f.roofRemoved);
}
void io(Archive& a, Lot& l) {
    io(a, l.corners);
    io(a, l.curved);
    io(a, l.color);
    io(a, l.upgrades);
    io(a, l.absorbed);
    io(a, l.cityStyle);
    io(a, l.addons);
    io(a, l.civic);
    io(a, l.civicLevel);
    io(a, l.shapes);
    io(a, l.facades);
    io(a, l.plaza);
    if (a.version >= 2) {
        io(a, l.ruins);
    }
    if (a.version >= 14) {
        io(a, l.zone);
        io(a, l.unbuilt);
    }
}

// --- Natur, Gelände, Verkehr -------------------------------------------------
void io(Archive& a, TransitStop& s) {
    io(a, s.id);
    io(a, s.pos);
    io(a, s.dir);
}
void io(Archive& a, TransitLine& l) {
    io(a, l.id);
    io(a, l.depot);
    io(a, l.stops);
    io(a, l.color);
}
void io(Archive& a, RailTrack& t) {
    io(a, t.id);
    io(a, t.path);
}
void io(Archive& a, Connection& c) {
    io(a, c.id);
    io(a, c.pos);
    io(a, c.dir);
    io(a, c.rail);
    io(a, c.town);
}
void io(Archive& a, TrainLine& l) {
    io(a, l.id);
    io(a, l.stations);
    io(a, l.color);
}
void io(Archive& a, District& d) {
    io(a, d.name);
    io(a, d.parts);
    io(a, d.holes);
    io(a, d.rules);
    io(a, d.color);
}
void io(Archive& a, NatureItem& n) {
    io(a, n.piece);
    io(a, n.position);
    io(a, n.height);
    io(a, n.yaw);
    io(a, n.scale);
    io(a, n.palette);
}
void io(Archive& a, Terrain::SavedRiver& r) {
    io(a, r.path);
    io(a, r.halfWidth);
}
void io(Archive& a, Terrain::SavedCell& c) {
    io(a, c.cell);
    io(a, c.level);
}
void io(Archive& a, Terrain::SavedState& s) {
    io(a, s.seed);
    io(a, s.rivers);
    io(a, s.fills);
    io(a, s.cells);
}
void io(Archive& a, Movement& m) {
    io(a, m.fromEdge);
    io(a, m.fromLane);
    io(a, m.toEdge);
    io(a, m.toLane);
}
void io(Archive& a, SignalPhase& p) {
    io(a, p.duration);
    io(a, p.green);
}
void io(Archive& a, JunctionSettings& j) {
    io(a, j.rule);
    io(a, j.priority);
    io(a, j.stopSigns);
    io(a, j.forbidden);
    io(a, j.added);
    io(a, j.phases);
}

// Kopf: auch für die Liste der Spielstände (ohne den Rest zu lesen)
struct Header {
    uint32_t magic = kMagic;
    uint32_t version = kVersion;
    int64_t time = 0;
    uint32_t lots = 0;
    uint32_t roads = 0;
};
void io(Archive& a, Header& h) {
    io(a, h.magic);
    io(a, h.version);
    io(a, h.time);
    io(a, h.lots);
    io(a, h.roads);
}

// Alles, was in der Datei steht
struct CityData {
    Header header;
    ViewState view;
    Terrain::SavedState terrain;
    std::map<uint32_t, RoadNetwork::Node> nodes;
    std::map<uint32_t, RoadNetwork::Edge> edges;
    std::map<uint32_t, Lot> lots;
    std::vector<NatureItem> nature;
    std::map<uint32_t, JunctionSettings> junctions;
};
void io(Archive& a, CityData& c) {
    io(a, c.header);
    if (!a.ok() || c.header.magic != kMagic || c.header.version < kOldestVersion || c.header.version > kVersion) {
        a.fail();
        return;
    }
    a.version = c.header.version;
    io(a, c.view.target);
    io(a, c.view.yaw);
    io(a, c.view.pitch);
    io(a, c.view.distance);
    io(a, c.view.hour);
    io(a, c.terrain);
    io(a, c.nodes);
    io(a, c.edges);
    io(a, c.lots);
    io(a, c.nature);
    io(a, c.junctions);
    if (a.version >= 8) {
        io(a, c.view.money);
        io(a, c.view.earned);
        io(a, c.view.occupancy);
        c.view.hasEconomy = a.ok();
        c.view.occupancyIsFraction = a.version < 9;
    }
    if (a.version >= 10) {
        io(a, c.view.sandbox);
    }
    if (a.version >= 11) {
        io(a, c.view.paid);
        c.view.hasPaid = a.ok();
    }
    if (a.version >= 12) {
        for (float& t : c.view.taxes) {
            io(a, t);
        }
        io(a, c.view.loans);
        c.view.hasBudget = a.ok();
    }
    if (a.version >= 13) {
        io(a, c.view.districts);
        c.view.hasDistricts = a.ok();
    }
    if (a.version >= 14) {
        io(a, c.view.ages);
        io(a, c.view.graves);
    }
    if (a.version >= 15) {
        io(a, c.view.transitStops);
        io(a, c.view.transitLines);
        c.view.hasTransit = a.ok();
    }
    if (a.version >= 16) {
        io(a, c.view.railTracks);
        io(a, c.view.trainLines);
        c.view.hasRail = a.ok();
    }
    if (a.version >= 17) {
        io(a, c.view.connections);
        c.view.hasTrade = a.ok();
    }
    if (a.version >= 19) {
        io(a, c.view.weatherMode);
        io(a, c.view.weatherKind);
        io(a, c.view.weatherLeft);
        c.view.hasWeather = a.ok();
    }
    uint32_t end = 0x444E45u; // "END": Datei vollständig
    io(a, end);
    if (end != 0x444E45u) {
        a.fail();
    }
}

std::filesystem::path fromUtf8(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
std::string toUtf8(const std::filesystem::path& p) {
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

bool readFile(const std::filesystem::path& path, std::vector<uint8_t>& data, size_t limit = SIZE_MAX) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return false;
    }
    f.seekg(0, std::ios::end);
    const auto size = static_cast<size_t>(std::max<std::streamoff>(0, f.tellg()));
    f.seekg(0, std::ios::beg);
    data.resize(std::min(size, limit));
    f.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(f) || f.eof();
}

} // namespace

std::filesystem::path saveDirectory() {
    std::filesystem::path dir;
    if (char* pref = SDL_GetPrefPath("TinyTown", "TinyTown")) {
        dir = fromUtf8(pref);
        SDL_free(pref);
    } else {
        dir = std::filesystem::current_path();
    }
    dir /= "Spielstaende";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::string sanitizeSaveName(const std::string& name) {
    std::string out;
    for (char ch : name) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 32 || std::strchr("\\/:*?\"<>|", ch) != nullptr) {
            continue;
        }
        out.push_back(ch);
    }
    // Leerzeichen und Punkte am Rand sind unter Windows heikel
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    size_t start = 0;
    while (start < out.size() && out[start] == ' ') {
        ++start;
    }
    out = out.substr(start);
    if (out.size() > 60) {
        out.resize(60);
    }
    return out.empty() ? "Stadt" : out;
}

std::filesystem::path savePath(const std::string& name) {
    return saveDirectory() / fromUtf8(sanitizeSaveName(name) + kExtension);
}

namespace {
constexpr std::string_view kAutoSuffix = " (Auto)";
}
bool isAutoSave(const std::string& name) { return name.size() > kAutoSuffix.size() && name.ends_with(kAutoSuffix); }
std::string withoutAuto(const std::string& name) {
    return isAutoSave(name) ? name.substr(0, name.size() - kAutoSuffix.size()) : name;
}
std::string autoSaveName(const std::string& name) {
    std::string base = name.empty() ? "Unbenannte Stadt" : withoutAuto(name);
    // Namen werden auf 60 Zeichen gekürzt: Platz für den Zusatz lassen
    while (base.size() > 48) {
        base.pop_back();
        while (!base.empty() && (static_cast<unsigned char>(base.back()) & 0xC0) == 0x80) {
            base.pop_back();
        }
        if (!base.empty() && static_cast<unsigned char>(base.back()) >= 0xC0) {
            base.pop_back();
        }
    }
    return base + std::string(kAutoSuffix);
}

std::vector<SaveInfo> listSaves() {
    std::vector<SaveInfo> out;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(saveDirectory(), ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != kExtension) {
            continue;
        }
        SaveInfo info;
        info.path = entry.path();
        info.name = toUtf8(entry.path().stem());
        std::vector<uint8_t> data;
        if (readFile(entry.path(), data, 64)) {
            Archive a(data.data(), data.size());
            Header h;
            io(a, h);
            info.valid = a.ok() && h.magic == kMagic && h.version >= kOldestVersion && h.version <= kVersion;
            info.time = h.time;
            info.lots = h.lots;
            info.roads = h.roads;
        }
        out.push_back(std::move(info));
    }
    std::sort(out.begin(), out.end(), [](const SaveInfo& x, const SaveInfo& y) { return x.time > y.time; });
    return out;
}

std::string formatSaveTime(int64_t time) {
    if (time <= 0) {
        return "?";
    }
    const std::time_t t = static_cast<std::time_t>(time);
    std::tm tm{};
    localtime_s(&tm, &t);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d.%02d.%04d %02d:%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900, tm.tm_hour,
                  tm.tm_min);
    return buf;
}

bool saveCity(const std::filesystem::path& path, const CityRefs& city, const ViewState& view, std::string& error) {
    CityData c;
    c.header.time = static_cast<int64_t>(std::time(nullptr));
    c.header.lots = static_cast<uint32_t>(city.lots.lots().size());
    c.header.roads = static_cast<uint32_t>(city.roads.edges().size());
    c.view = view;
    c.terrain = city.terrain.saveState();
    c.nodes = city.roads.nodes();
    c.edges = city.roads.edges();
    c.lots = city.lots.lots();
    c.nature = city.nature.items();
    c.junctions = city.traffic.junctions();
    // Einstellungen von Kreuzungen, die es nicht mehr gibt, nicht mitschleppen
    for (auto it = c.junctions.begin(); it != c.junctions.end();) {
        it = c.nodes.count(it->first) == 0 ? c.junctions.erase(it) : std::next(it);
    }

    std::vector<uint8_t> data;
    Archive a(data);
    io(a, c);

    // Erst in eine Zwischendatei, dann umbenennen: ein Absturz beim Schreiben zerstört nichts
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            error = "Datei kann nicht angelegt werden";
            return false;
        }
        f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!f) {
            error = "Schreiben fehlgeschlagen (Platte voll?)";
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        error = "Umbenennen fehlgeschlagen: " + ec.message();
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

bool loadCity(const std::filesystem::path& path, CityRefs& city, ViewState& view, std::string& error) {
    std::vector<uint8_t> data;
    if (!readFile(path, data)) {
        error = "Datei nicht lesbar";
        return false;
    }
    CityData c;
    Archive a(data.data(), data.size());
    io(a, c);
    if (!a.ok()) {
        error = c.header.magic != kMagic       ? "Keine TinyTown-Datei"
                : (c.header.version < kOldestVersion || c.header.version > kVersion) ? "Spielstand aus einer anderen Version"
                                               : "Datei ist beschädigt";
        return false;
    }
    // Reihenfolge: Gelände (Terrassen der Grundstücke hängen davon ab), Straßen, Grundstücke
    city.terrain.loadState(c.terrain);
    city.traffic.resetCity(std::move(c.junctions));
    city.roads.restoreAll(std::move(c.nodes), std::move(c.edges));
    city.lots.restoreAll(std::move(c.lots), city.roads);
    city.nature.setItems(std::move(c.nature));
    view = c.view;
    return true;
}

void newCity(CityRefs& city, uint32_t seed) {
    Terrain::SavedState empty;
    empty.seed = seed;
    city.terrain.loadState(empty);
    city.traffic.resetCity({});
    city.roads.restoreAll({}, {});
    city.lots.restoreAll({}, city.roads);
    city.nature.setItems({});
}

bool deleteSave(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::remove(path, ec);
}

} // namespace tt
