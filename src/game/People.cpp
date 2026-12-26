#include "game/People.h"
#include "city/Terrain.h"

#include "assets/Kit.h"
#include "city/HouseStyle.h"
#include "city/Lots.h"
#include "city/RoadNetwork.h"
#include "game/Traffic.h"
#include "geometry/Polygon.h"
#include "geometry/Polyline.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <queue>
#include <utility>
#include <unordered_map>

namespace tt {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kSidewalkOffset = 1.0f; // Gehweg-Mitte: so weit von der Bordsteinkante
constexpr float kNodeStep = 2.5f;       // Abstand der Gehweg-Punkte
constexpr float kActiveRadius = 150.0f; // Leute nur in diesem Umkreis ums Kameraziel

std::string normalizeName(const std::string& s) {
    std::string out;
    std::string low;
    for (char c : s) {
        low += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    // Vorsilben bekannter Programme weglassen
    for (const char* prefix : {"mixamorig:", "mixamorig_", "def-", "def_", "armature_", "bip01_", "bip01 "}) {
        const std::string p(prefix);
        if (low.rfind(p, 0) == 0) {
            low = low.substr(p.size());
        }
    }
    for (char c : low) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            out += c;
        }
    }
    return out;
}

glm::quat axisAngle(glm::vec3 axis, float deg) { return glm::angleAxis(glm::radians(deg), glm::normalize(axis)); }

// Kürzeste Drehung von a nach b (beide normiert)
glm::quat rotationBetween(glm::vec3 a, glm::vec3 b) {
    a = glm::normalize(a);
    b = glm::normalize(b);
    const float d = glm::dot(a, b);
    if (d > 0.99999f) {
        return glm::quat(1, 0, 0, 0);
    }
    if (d < -0.99999f) {
        glm::vec3 axis = glm::cross(glm::vec3(1, 0, 0), a);
        if (glm::length(axis) < 1e-3f) {
            axis = glm::cross(glm::vec3(0, 1, 0), a);
        }
        return glm::angleAxis(kPi, glm::normalize(axis));
    }
    const glm::vec3 c = glm::cross(a, b);
    return glm::normalize(glm::quat(1.0f + d, c.x, c.y, c.z));
}

// Viele Flächen, eine Frage: liegt p in einer davon? Gleiche Rechnung wie pointInPolygon, aber nur mit den Kanten, die auf
// der Höhe von p liegen (Zeilen à 4 m)
class AreaIndex {
public:
    void add(const Polyline& area) {
        const uint32_t id = m_count++;
        for (size_t i = 0, j = area.size() - 1; i < area.size(); j = i++) {
            const int r0 = rowOf(std::min(area[i].y, area[j].y));
            const int r1 = rowOf(std::max(area[i].y, area[j].y));
            for (int r = r0; r <= r1; ++r) {
                m_rows[r].push_back({area[i], area[j], id});
            }
        }
    }
    bool contains(glm::vec2 p) const {
        const auto it = m_rows.find(rowOf(p.y));
        if (it == m_rows.end()) {
            return false;
        }
        bool inside = false;
        uint32_t area = UINT32_MAX;
        for (const Side& e : it->second) { // Kanten einer Fläche stehen hintereinander
            if (e.area != area) {
                if (inside) {
                    return true;
                }
                area = e.area;
            }
            if ((e.a.y > p.y) != (e.b.y > p.y) && p.x < (e.b.x - e.a.x) * (p.y - e.a.y) / (e.b.y - e.a.y) + e.a.x) {
                inside = !inside;
            }
        }
        return inside;
    }

private:
    struct Side {
        glm::vec2 a, b;
        uint32_t area;
    };
    static int rowOf(float y) { return static_cast<int>(std::floor(y / 4.0f)); }
    std::unordered_map<int, std::vector<Side>> m_rows;
    uint32_t m_count = 0;
};

// Hindernisse für Fußgänger: Häuser (gedrehte Rechtecke) und Blockrand-Umrisse, im Raster à 16 m
class HouseIndex {
public:
    explicit HouseIndex(const LotCollection& lots) {
        for (const auto& [id, lot] : lots.lots()) {
            for (const LotLayout::House& h : lot.layout.houses) {
                const Box b{h.center, h.axisX, h.axisY, h.halfSize + glm::vec2(0.25f)};
                const glm::vec2 r = glm::abs(b.ax) * b.h.x + glm::abs(b.ay) * b.h.y + 0.01f;
                const auto i = static_cast<uint32_t>(m_boxes.size());
                m_boxes.push_back(b);
                for (int z = cell(b.c.y - r.y); z <= cell(b.c.y + r.y); ++z) {
                    for (int x = cell(b.c.x - r.x); x <= cell(b.c.x + r.x); ++x) {
                        m_grid[key(x, z)].push_back(i);
                    }
                }
            }
            for (const LotLayout::Block& b : lot.layout.blocks) {
                if (!b.outline.empty()) {
                    m_blocks.add(b.outline);
                }
            }
        }
    }
    bool contains(glm::vec2 p) const {
        if (const auto it = m_grid.find(key(cell(p.x), cell(p.y))); it != m_grid.end()) {
            for (const uint32_t i : it->second) {
                const Box& b = m_boxes[i];
                const glm::vec2 d = p - b.c;
                if (std::abs(glm::dot(d, b.ax)) < b.h.x && std::abs(glm::dot(d, b.ay)) < b.h.y) {
                    return true;
                }
            }
        }
        return m_blocks.contains(p);
    }

private:
    struct Box {
        glm::vec2 c, ax, ay, h;
    };
    static int cell(float v) { return static_cast<int>(std::floor(v / 16.0f)); }
    static int64_t key(int x, int z) { return (static_cast<int64_t>(x) << 32) ^ static_cast<uint32_t>(z); }
    std::vector<Box> m_boxes;
    std::unordered_map<int64_t, std::vector<uint32_t>> m_grid;
    AreaIndex m_blocks;
};

float smooth01(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

float wrapAngle(float a) {
    while (a > kPi) {
        a -= 2.0f * kPi;
    }
    while (a < -kPi) {
        a += 2.0f * kPi;
    }
    return a;
}

glm::vec2 dirOf(float heading) { return glm::vec2(std::sin(heading), std::cos(heading)); }
float headingOf(glm::vec2 d) { return std::atan2(d.x, d.y); }

uint32_t hash32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
float hashf(uint32_t x) { return static_cast<float>(hash32(x) & 0xFFFFFFu) / 16777215.0f; }

} // namespace

const char* activityName(Activity a) {
    switch (a) {
    case Activity::Walk: return "geht";
    case Activity::Window: return "Schaufenster";
    case Activity::Chat: return "plaudert";
    case Activity::Watch: return "schaut zu";
    case Activity::WaitCross: return "wartet am Bordstein";
    case Activity::Shovel: return "schippt Schnee";
    case Activity::Snowball: return "Schneeball";
    case Activity::Idle: return "steht";
    case Activity::Fallen: return "liegt";
    case Activity::Kneel: return "hockt";
    case Activity::Hug: return "umarmt";
    case Activity::Sing: return "singt";
    case Activity::Car: return "steigt ein/aus";
    case Activity::Sled: return "rodelt";
    case Activity::Ride: return "Fahrgast";
    case Activity::Count: break;
    }
    return "?";
}

// ===========================================================================
// Skelett: Gelenke über Namen finden
// ===========================================================================
bool HumanRig::bind(const Skeleton& s, std::string& error) {
    skel = &s;
    struct Cand {
        Bone bone;
        std::vector<const char*> names;
    };
    const std::vector<Cand> cands = {
        {Bone::Hips, {"hips", "pelvis", "hip"}},
        {Bone::Spine, {"spine", "spine01", "spine1", "abdomen"}},
        {Bone::Chest, {"chest", "spine02", "spine2", "upperchest", "spine03", "spine3"}},
        {Bone::Neck, {"neck", "neck01", "neck1"}},
        {Bone::Head, {"head"}},
        {Bone::ShoulderL, {"shoulderl", "leftshoulder", "claviclel", "lshoulder", "shoulderleft"}},
        {Bone::UpperArmL, {"upperarml", "leftarm", "arml", "larm", "upperarmleft", "leftupperarm"}},
        {Bone::LowerArmL, {"lowerarml", "leftforearm", "forearml", "lowerarmleft", "leftlowerarm", "elbowl"}},
        {Bone::HandL, {"handl", "lefthand", "wristl", "handleft"}},
        {Bone::ShoulderR, {"shoulderr", "rightshoulder", "clavicler", "rshoulder", "shoulderright"}},
        {Bone::UpperArmR, {"upperarmr", "rightarm", "armr", "rarm", "upperarmright", "rightupperarm"}},
        {Bone::LowerArmR, {"lowerarmr", "rightforearm", "forearmr", "lowerarmright", "rightlowerarm", "elbowr"}},
        {Bone::HandR, {"handr", "righthand", "wristr", "handright"}},
        {Bone::UpperLegL, {"upperlegl", "leftupleg", "thighl", "uplegl", "upperlegleft", "leftthigh"}},
        {Bone::LowerLegL, {"lowerlegl", "leftleg", "calfl", "shinl", "legl", "lowerlegleft", "kneel"}},
        {Bone::FootL, {"footl", "leftfoot", "anklel", "footleft"}},
        {Bone::UpperLegR, {"upperlegr", "rightupleg", "thighr", "uplegr", "upperlegright", "rightthigh"}},
        {Bone::LowerLegR, {"lowerlegr", "rightleg", "calfr", "shinr", "legr", "lowerlegright", "kneer"}},
        {Bone::FootR, {"footr", "rightfoot", "ankler", "footright"}},
    };
    std::vector<std::string> norm;
    for (const Skeleton::Joint& j : s.joints) {
        norm.push_back(normalizeName(j.name));
    }
    std::string missing;
    for (const Cand& c : cands) {
        int found = -1;
        for (const char* n : c.names) {
            for (size_t i = 0; i < norm.size() && found < 0; ++i) {
                if (norm[i] == n) {
                    found = static_cast<int>(i);
                }
            }
            if (found >= 0) {
                break;
            }
        }
        joint[static_cast<int>(c.bone)] = found;
        if (found < 0) {
            missing += std::string(" ") + c.names[0];
        }
    }
    // Brust/Schultern dürfen fehlen (einfachere Skelette)
    if (joint[static_cast<int>(Bone::Chest)] < 0) {
        joint[static_cast<int>(Bone::Chest)] = joint[static_cast<int>(Bone::Spine)];
    }
    for (Bone b : {Bone::Hips, Bone::Spine, Bone::Head, Bone::UpperArmL, Bone::LowerArmL, Bone::UpperArmR,
                   Bone::LowerArmR, Bone::UpperLegL, Bone::LowerLegL, Bone::FootL, Bone::UpperLegR, Bone::LowerLegR,
                   Bone::FootR}) {
        if (joint[static_cast<int>(b)] < 0) {
            error = "Skelett " + s.name + ": Gelenke fehlen:" + missing;
            return false;
        }
    }
    auto P = [&](Bone b) {
        const int j = joint[static_cast<int>(b)];
        return j >= 0 ? glm::vec3(s.joints[static_cast<size_t>(j)].restGlobal[3]) : glm::vec3(0.0f);
    };
    up = glm::vec3(0, 1, 0);
    glm::vec3 r = P(Bone::UpperArmR) - P(Bone::UpperArmL);
    r.y = 0.0f;
    right = glm::normalize(r);
    forward = glm::normalize(glm::cross(up, right));
    // Zehen zeigen nach vorn: sonst sind links/rechts im Skelett aus Sicht des Betrachters benannt
    {
        const int foot = joint[static_cast<int>(Bone::FootL)];
        glm::vec3 toe(0.0f);
        bool hasToe = false;
        for (size_t i = 0; i < s.joints.size(); ++i) {
            if (s.joints[i].parent == foot) {
                toe = glm::vec3(s.joints[i].restGlobal[3]) - P(Bone::FootL);
                hasToe = true;
                break;
            }
        }
        if (hasToe) {
            toe.y = 0.0f;
            if (glm::length(toe) > 1e-4f && glm::dot(glm::normalize(toe), forward) < 0.0f) {
                std::fprintf(stderr, "[Leute] Skelett %s: Zehen zeigen nach hinten -> Achsen gedreht\n", s.name.c_str());
                forward = -forward;
                right = -right;
            }
        }
    }
    {
        const glm::vec3 sh = P(Bone::UpperArmR);
        shoulderR = glm::vec3(glm::dot(sh, right), sh.y, glm::dot(sh, forward));
    }
    auto dir = [&](Bone a, Bone b) {
        const glm::vec3 d = P(b) - P(a);
        return glm::length(d) > 1e-5f ? glm::normalize(d) : glm::vec3(0, -1, 0);
    };
    for (int i = 0; i < static_cast<int>(Bone::Count); ++i) {
        restDir[i] = glm::vec3(0, 1, 0);
    }
    restDir[static_cast<int>(Bone::UpperArmL)] = dir(Bone::UpperArmL, Bone::LowerArmL);
    restDir[static_cast<int>(Bone::LowerArmL)] = dir(Bone::LowerArmL, Bone::HandL);
    restDir[static_cast<int>(Bone::UpperArmR)] = dir(Bone::UpperArmR, Bone::LowerArmR);
    restDir[static_cast<int>(Bone::LowerArmR)] = dir(Bone::LowerArmR, Bone::HandR);
    restDir[static_cast<int>(Bone::UpperLegL)] = dir(Bone::UpperLegL, Bone::LowerLegL);
    restDir[static_cast<int>(Bone::LowerLegL)] = dir(Bone::LowerLegL, Bone::FootL);
    restDir[static_cast<int>(Bone::UpperLegR)] = dir(Bone::UpperLegR, Bone::LowerLegR);
    restDir[static_cast<int>(Bone::LowerLegR)] = dir(Bone::LowerLegR, Bone::FootR);
    hipHeight = P(Bone::Hips).y;
    legLength = glm::length(P(Bone::UpperLegL) - P(Bone::LowerLegL)) + glm::length(P(Bone::LowerLegL) - P(Bone::FootL));
    height = P(Bone::Head).y + 0.12f;
    thighLen = glm::length(P(Bone::UpperLegL) - P(Bone::LowerLegL));
    shinLen = glm::length(P(Bone::LowerLegL) - P(Bone::FootL));
    ankleHeight = P(Bone::FootL).y;
    armUpper = glm::length(P(Bone::LowerArmR) - P(Bone::UpperArmR));
    armLower = glm::length(P(Bone::HandR) - P(Bone::LowerArmR));
    std::fprintf(stderr, "[Leute] Skelett %s: %zu Gelenke, Becken %.2f m, Bein %.2f m, vorn (%.2f %.2f %.2f)\n",
                 s.name.c_str(), s.joints.size(), hipHeight, legLength, forward.x, forward.y, forward.z);
    return true;
}

// ===========================================================================
// Modelle
// ===========================================================================
bool People::setModels(const SkinnedModelSet* models, std::string& error) {
    m_models = nullptr;
    m_rigs.clear();
    m_outfits.clear();
    if (models == nullptr) {
        return false;
    }
    m_dog = PropRig{};
    m_sled = PropRig{};
    m_snowmanMesh = PropMesh{};
    m_ballMesh = PropMesh{};
    // Hund und Schlitten haben eigene Skelette (keine Menschen): dort darf die Zuordnung scheitern
    for (const Skeleton& s : models->skeletons()) {
        HumanRig rig;
        std::string err;
        if (!rig.bind(s, err)) {
            rig.skel = nullptr;
        }
        m_rigs.push_back(rig);
    }
    // Namen der Modelle (tools/blender/people_kit.py): "<Körper>_outfit_<n>" = ganze Figur,
    // "<Körper>_hat_<n>" = Mütze/Frisur obendrauf, "<Körper>_bag" = Einkaufstüte, "<Körper>_shovel" = Schaufel
    const auto& meshes = models->meshes();
    for (size_t i = 0; i < meshes.size(); ++i) {
        const std::string& n = meshes[i].name;
        if (n == "snowman_body" || n == "snowball_body") {
            PropMesh& pm = n == "snowman_body" ? m_snowmanMesh : m_ballMesh;
            pm.mesh = static_cast<int>(i);
            pm.skel = meshes[i].skeleton;
            continue;
        }
        if (n == "dog_body" || n == "sled_body") {
            PropRig& r = n == "dog_body" ? m_dog : m_sled;
            r.mesh = static_cast<int>(i);
            r.skel = meshes[i].skeleton;
            const Skeleton& sk = models->skeletons()[static_cast<size_t>(r.skel)];
            static const char* const dogNames[13] = {"root",  "spine",   "neck",  "head",   "tail",  "thigh_l", "shin_l",
                                                     "thigh_r", "shin_r", "arm_l", "hand_l", "arm_r", "hand_r"};
            for (int k = 0; k < 16; ++k) {
                r.j[k] = (n == "dog_body" && k < 13) ? sk.find(dogNames[k]) : -1;
            }
            const bool dog = n == "dog_body";
            r.seg1 = sk.find(dog ? "leash" : "rope");
            r.seg2 = sk.find(dog ? "leash2" : "rope2");
            const int e = sk.find(dog ? "leash_end" : "rope_end");
            if (r.seg1 < 0 || r.seg2 < 0 || e < 0) {
                r.mesh = -1;
                continue;
            }
            auto P = [&](int j) { return glm::vec3(sk.joints[static_cast<size_t>(j)].restGlobal[3]); };
            r.start = P(r.seg1);
            r.rest1 = P(r.seg2) - P(r.seg1);
            r.rest2 = P(e) - P(r.seg2);
            r.length = glm::length(r.rest1) + glm::length(r.rest2);
            std::fprintf(stderr, "[Leute] %s: Leine %.2f m ab (%.2f %.2f %.2f)\n", n.c_str(), r.length, r.start.x,
                         r.start.y, r.start.z);
            continue;
        }
        const char tag = n.empty() ? 'M' : n[0];
        auto ex = std::find_if(m_extras.begin(), m_extras.end(), [&](const auto& e) { return e.first == tag; });
        if (ex == m_extras.end()) {
            m_extras.push_back({tag, Extras{}});
            ex = m_extras.end() - 1;
        }
        const int idx = static_cast<int>(i);
        if (n.find("_outfit") != std::string::npos) {
            Outfit o;
            o.skeleton = meshes[i].skeleton;
            o.meshes.push_back(idx);
            o.female = tag == 'F';
            o.tag = tag;
            m_outfits.push_back(o);
        } else if (n.find("_hat") != std::string::npos) {
            ex->second.hats.push_back(idx);
        } else if (n.find("_hair") != std::string::npos) {
            ex->second.hairs.push_back(idx);
            if (n.find("long") != std::string::npos) {
                ex->second.longHair = idx;
            }
        } else if (n.find("_bag") != std::string::npos) {
            ex->second.bag = idx;
        } else if (n.find("_shovel") != std::string::npos) {
            ex->second.shovel = idx;
        }
    }
    if (m_outfits.empty()) { // ohne Namensschema: jedes Modell ist eine Figur
        for (size_t i = 0; i < meshes.size(); ++i) {
            if (static_cast<int>(i) == m_dog.mesh || static_cast<int>(i) == m_sled.mesh ||
                static_cast<int>(i) == m_snowmanMesh.mesh || static_cast<int>(i) == m_ballMesh.mesh) {
                continue;
            }
            Outfit o;
            o.skeleton = meshes[i].skeleton;
            o.meshes.push_back(static_cast<int>(i));
            m_outfits.push_back(o);
        }
    }
    for (const Outfit& o : m_outfits) {
        if (m_rigs[static_cast<size_t>(o.skeleton)].skel == nullptr) {
            HumanRig rig;
            rig.bind(models->skeletons()[static_cast<size_t>(o.skeleton)], error);
            return false;
        }
    }
    m_models = models;
    std::fprintf(stderr, "[Leute] %zu Figuren-Varianten aus %zu Modellen, Hund %s, Schlitten %s\n", m_outfits.size(),
                 meshes.size(), m_dog.mesh >= 0 ? "ja" : "nein", m_sled.mesh >= 0 ? "ja" : "nein");
    return true;
}

People::Extras People::extrasFor(char tag) const {
    for (const auto& e : m_extras) {
        if (e.first == tag) {
            return e.second;
        }
    }
    return {};
}

float People::rnd(float a, float b) { return std::uniform_real_distribution<float>(a, b)(m_rng); }
int People::irand(int n) { return n <= 1 ? 0 : std::uniform_int_distribution<int>(0, n - 1)(m_rng); }

// ===========================================================================
// Gehweg-Netz
// ===========================================================================
uint32_t People::edgeAt(glm::vec2 p) const {
    uint32_t best = 0;
    float bestDist = 1e30f;
    for (const EdgeBox& b : m_edgeBoxes) {
        if (p.x < b.lo.x || p.y < b.lo.y || p.x > b.hi.x || p.y > b.hi.y) {
            continue;
        }
        const RoadNetwork::Edge* e = m_roads->edge(b.id);
        if (!e) {
            continue;
        }
        const ClosestPoint cp = closestPointOnPolyline(e->path, p);
        if (cp.distance <= RoadNetwork::outerWidth(*e) * 0.5f && cp.distance < bestDist) {
            bestDist = cp.distance;
            best = b.id;
        }
    }
    return best;
}

void People::refreshHeights() {
    if (!m_netBuilt) {
        return;
    }
    for (WalkNode& n : m_nodes) {
        n.y = groundY(n.p);
    }
    for (Place& pl : m_places) {
        pl.y = groundY(pl.p);
    }
}

void People::followGround(Person& p, float dt) const {
    if (glm::distance(p.groundFor, p.pos) > 0.12f) {
        p.groundFor = p.pos;
        p.groundAhead = groundY(p.pos);
    }
    float want = p.groundAhead;
    // Ziel liegt höher als der Boden dort (Bahnsteig): auf den letzten Schritten hinauf
    if (p.pathIndex + 1 == p.path.size()) {
        const float d = glm::distance(p.path.back(), p.pos);
        if (d < 1.2f) {
            want += (p.pathY.back() - groundY(p.path.back())) * (1.0f - std::clamp((d - 0.4f) / 0.8f, 0.0f, 1.0f));
        }
    }
    // Bordstein und Stufen: schneller Schritt, hinauf sofort genug, dass die Füße nicht im Boden stecken
    const float step = dt * (want > p.y ? 6.0f : 4.0f);
    p.y = std::max(p.y + std::clamp(want - p.y, -step, step), want - 0.5f);
}

float People::groundY(glm::vec2 p) const {
    if (m_lots) {
        if (auto s = m_lots->surfaceAt(p)) {
            return *s;
        }
    }
    if (m_roads) {
        if (const uint32_t e = edgeAt(p)) {
            if (const RoadNetwork::Edge* edge = m_roads->edge(e)) {
                const ClosestPoint cp = closestPointOnPolyline(edge->path, p);
                float y = m_roads->heightOnEdge(e, cp.arcLength) + RoadNetwork::kRoadHeight;
                if (!isCarRoad(edge->type)) {
                    y -= 0.014f; // Fußweg liegt etwas tiefer
                } else if (edge->sidewalk > 0.0f && cp.distance > edge->width * 0.5f) {
                    y += kCurbHeight; // auf dem erhöhten Gehweg
                }
                return y;
            }
        }
    }
    // Neben Straße und Grundstück (Kreuzungsecken, Ränder): das Gelände selbst
    if (m_terrain) {
        return m_terrain->heightAt(p) + RoadNetwork::kRoadHeight;
    }
    return LotCollection::kLotHeight;
}

uint32_t People::nearestNode(glm::vec2 p, float maxDist) const {
    if (m_gridW == 0) {
        return UINT32_MAX;
    }
    const int cx = static_cast<int>(std::floor((p.x - m_gridMin.x) / kGridCell));
    const int cz = static_cast<int>(std::floor((p.y - m_gridMin.y) / kGridCell));
    const int r = static_cast<int>(std::ceil(maxDist / kGridCell));
    uint32_t best = UINT32_MAX;
    float bestD = maxDist * maxDist;
    for (int z = cz - r; z <= cz + r; ++z) {
        for (int x = cx - r; x <= cx + r; ++x) {
            if (x < 0 || z < 0 || x >= m_gridW || z >= m_gridH) {
                continue;
            }
            for (uint32_t n : m_grid[static_cast<size_t>(z * m_gridW + x)]) {
                if (m_nodes[n].crossing) {
                    continue;
                }
                const glm::vec2 d = m_nodes[n].p - p;
                const float dd = glm::dot(d, d);
                if (dd < bestD) {
                    bestD = dd;
                    best = n;
                }
            }
        }
    }
    return best;
}

void People::rebuild(const RoadNetwork& roads, const LotCollection& lots, const Kit& kit) {
    m_roads = &roads;
    m_lots = &lots;
    const HouseIndex houses(lots);
    const auto blocked = [&](glm::vec2 p) { return houses.contains(p); };
    if (m_netBuilt && m_netRoads == roads.version() && m_netLots == lots.footprintVersion()) {
        rebuildPlaces(kit, blocked); // nur Häuser gewachsen: Wege bleiben
        return;
    }
    m_netBuilt = true;
    m_netRoads = roads.version();
    m_netLots = lots.footprintVersion();
    m_edgeBoxes.clear();
    for (const auto& [id, e] : roads.edges()) {
        if (e.path.empty()) {
            continue;
        }
        EdgeBox b{id, glm::vec2(1e30f), glm::vec2(-1e30f)};
        for (const glm::vec2 p : e.path) {
            b.lo = glm::min(b.lo, p);
            b.hi = glm::max(b.hi, p);
        }
        const float reach = RoadNetwork::outerWidth(e) * 0.5f + 0.01f;
        b.lo -= reach;
        b.hi += reach;
        m_edgeBoxes.push_back(b);
    }
    // Ereignisse hängen an Wegen und Plätzen: neu anfangen
    m_scenes.clear();
    m_crews.clear();
    m_snowmen.clear();
    m_snowballs.clear();
    for (Person& p : m_people) {
        p.scene = 0;
        p.marker = 0;
        p.run = false;
        p.comp.loose = false;
        if (p.activity == Activity::Fallen || p.activity == Activity::Kneel || p.activity == Activity::Hug ||
            p.activity == Activity::Sing) {
            p.activity = Activity::Idle;
            p.timer = 1.0f;
        }
    }
    m_nodes.clear();
    m_places.clear();
    m_doors.clear();
    m_shops.clear();

    // Fahrbahn (Autos) bzw. ganze Straßenfläche mit Gehwegen
    AreaIndex carAreas;
    for (const Polyline& a : roads.carAreas()) {
        if (!a.empty()) {
            carAreas.add(a);
        }
    }
    AreaIndex roadAreas;
    for (const Polyline& a : roads.areas()) {
        if (!a.empty()) {
            roadAreas.add(a);
        }
    }
    auto onRoad = [&](glm::vec2 p) { return carAreas.contains(p); };
    auto inFootprint = [&](glm::vec2 p) { return roadAreas.contains(p); };

    // 1. Gehwege entlang der Bordsteinkanten
    struct Strand {
        std::vector<uint32_t> nodes;
    };
    std::vector<Strand> strands;
    // Linie in gleichmäßigen Abständen in Gehweg-Punkte zerlegen; roadSide: +1/-1 = Fahrbahn links/rechts, 0 = keine
    auto addLine = [&](const Polyline& walk, float roadSide) {
        if (walk.size() < 2) {
            return;
        }
        const float wlen = polylineLength(walk);
        const int steps = std::max(1, static_cast<int>(std::round(wlen / kNodeStep)));
        Strand strand;
        uint32_t prev = UINT32_MAX;
        std::vector<float> cum(walk.size(), 0.0f);
        for (size_t i = 1; i < walk.size(); ++i) {
            cum[i] = cum[i - 1] + glm::length(walk[i] - walk[i - 1]);
        }
        size_t seg = 0;
        for (int k = 0; k <= steps; ++k) {
            const float s = wlen * static_cast<float>(k) / static_cast<float>(steps);
            while (seg + 2 < walk.size() && cum[seg + 1] < s) {
                ++seg;
            }
            const float sl = std::max(cum[seg + 1] - cum[seg], 1e-4f);
            const float f = std::clamp((s - cum[seg]) / sl, 0.0f, 1.0f);
            const glm::vec2 p = glm::mix(walk[seg], walk[seg + 1], f);
            const glm::vec2 t = glm::normalize(walk[seg + 1] - walk[seg] + glm::vec2(1e-6f, 0.0f));
            const glm::vec2 roadDir = roadSide * glm::vec2(-t.y, t.x); // zeigt zur Fahrbahn
            if (onRoad(p) || blocked(p)) {
                prev = UINT32_MAX; // Lücke (Haus steht im Weg, Fahrbahn)
                if (!strand.nodes.empty()) {
                    strands.push_back(strand);
                    strand.nodes.clear();
                }
                continue;
            }
            WalkNode node;
            node.p = p;
            node.road = roadDir;
            const auto id = static_cast<uint32_t>(m_nodes.size());
            m_nodes.push_back(node);
            if (prev != UINT32_MAX) {
                m_nodes[prev].next.push_back(id);
                m_nodes[id].next.push_back(prev);
            }
            prev = id;
            strand.nodes.push_back(id);
        }
        if (!strand.nodes.empty()) {
            strands.push_back(strand);
        }
    };
    for (const RoadNetwork::Boundary& b : roads.boundaries()) {
        const Polyline& line = b.line;
        if (line.size() < 2 || !isCarRoad(b.type)) {
            continue; // Fußwege: unten über ihre Mittellinie
        }
        // Welche Seite ist Straße? Mehrheit über einige Proben
        int votes = 0;
        for (size_t i = 0; i + 1 < line.size(); i += std::max<size_t>(1, line.size() / 6)) {
            const glm::vec2 t = line[i + 1] - line[i];
            if (glm::length(t) < 1e-4f) {
                continue;
            }
            const glm::vec2 n = glm::normalize(glm::vec2(-t.y, t.x));
            const glm::vec2 mid = 0.5f * (line[i] + line[i + 1]);
            votes += inFootprint(mid + n * 0.8f) ? 1 : (inFootprint(mid - n * 0.8f) ? -1 : 0);
        }
        const float side = votes > 0 ? -1.0f : 1.0f; // +1: Straße liegt rechts (-n), Gehweg/Rand links
        // Mit Gehweg: Mitte des Gehwegs; sonst auf dem Grundstücksrand neben dem Bordstein
        const float off = b.sidewalk > 0.0f ? -side * b.sidewalk * 0.5f : side * kSidewalkOffset;
        addLine(offsetPolyline(line, off), -side);
    }
    for (const auto& [id, e] : roads.edges()) {
        if (!isCarRoad(e.type)) {
            addLine(e.path, 0.0f); // Fußweg: Mittellinie (über der Fahrbahn unterbrochen -> Zebrastreifen)
        }
    }

    // Raster für Nachbarsuche
    glm::vec2 mn(1e30f), mx(-1e30f);
    for (const WalkNode& n : m_nodes) {
        mn = glm::min(mn, n.p);
        mx = glm::max(mx, n.p);
    }
    m_grid.clear();
    m_gridW = m_gridH = 0;
    if (!m_nodes.empty()) {
        m_gridMin = mn - glm::vec2(kGridCell);
        m_gridW = static_cast<int>((mx.x - m_gridMin.x) / kGridCell) + 2;
        m_gridH = static_cast<int>((mx.y - m_gridMin.y) / kGridCell) + 2;
        m_grid.assign(static_cast<size_t>(m_gridW * m_gridH), {});
        for (uint32_t i = 0; i < m_nodes.size(); ++i) {
            const int x = static_cast<int>((m_nodes[i].p.x - m_gridMin.x) / kGridCell);
            const int z = static_cast<int>((m_nodes[i].p.y - m_gridMin.y) / kGridCell);
            m_grid[static_cast<size_t>(z * m_gridW + x)].push_back(i);
        }
    }

    // 2. Enden der Gehweg-Stücke um Ecken verbinden (gleiche Straßenseite, kurzer Sprung ohne Fahrbahn)
    auto link = [&](uint32_t a, uint32_t b) {
        if (a == b || std::find(m_nodes[a].next.begin(), m_nodes[a].next.end(), b) != m_nodes[a].next.end()) {
            return;
        }
        m_nodes[a].next.push_back(b);
        m_nodes[b].next.push_back(a);
    };
    auto crossesRoad = [&](glm::vec2 a, glm::vec2 b) {
        for (int k = 1; k < 8; ++k) {
            if (onRoad(glm::mix(a, b, static_cast<float>(k) / 8.0f))) {
                return true;
            }
        }
        return false;
    };
    // Gehweg-Punkte im Umkreis (aufsteigend); Raster enthält noch keine Überwege
    auto nodesNear = [&](glm::vec2 p, float radius) {
        std::vector<uint32_t> out;
        const auto cell = [&](float v, float lo, int n) {
            return std::clamp(static_cast<int>(std::floor((v - lo) / kGridCell)), 0, n - 1);
        };
        if (m_gridW > 0 && m_gridH > 0) {
            for (int z = cell(p.y - radius, m_gridMin.y, m_gridH); z <= cell(p.y + radius, m_gridMin.y, m_gridH); ++z) {
                for (int x = cell(p.x - radius, m_gridMin.x, m_gridW); x <= cell(p.x + radius, m_gridMin.x, m_gridW); ++x) {
                    const std::vector<uint32_t>& list = m_grid[static_cast<size_t>(z * m_gridW + x)];
                    out.insert(out.end(), list.begin(), list.end());
                }
            }
            std::sort(out.begin(), out.end());
        }
        return out;
    };
    for (const Strand& s : strands) {
        for (uint32_t end : {s.nodes.front(), s.nodes.back()}) {
            const glm::vec2 p = m_nodes[end].p;
            for (const uint32_t other : nodesNear(p, 4.0f)) {
                if (other == end) {
                    continue;
                }
                const float d = glm::length(m_nodes[other].p - p);
                if (d < 4.0f && !crossesRoad(p, m_nodes[other].p)) {
                    link(end, other);
                }
            }
        }
    }

    // 3. Zebrastreifen: Bordstein -> über die Fahrbahn -> Bordstein gegenüber (nur dort über die Straße)
    int crossings = 0;
    m_zebraCount = static_cast<int>(roads.zebras().size());
    for (int zi = 0; zi < m_zebraCount; ++zi) {
        const RoadNetwork::Zebra& z = roads.zebras()[static_cast<size_t>(zi)];
        const float curb = z.half + (z.sidewalk > 0.0f ? z.sidewalk * 0.5f : 1.0f);
        uint32_t ends[2] = {UINT32_MAX, UINT32_MAX};
        for (int sd = 0; sd < 2; ++sd) {
            const glm::vec2 want = z.pos + z.across * (sd == 0 ? -curb : curb);
            float bestD = 3.5f;
            for (const uint32_t n : nodesNear(want, 3.5f)) {
                const float d = glm::length(m_nodes[n].p - want);
                if (d < bestD && !crossesRoad(m_nodes[n].p, want)) {
                    bestD = d;
                    ends[sd] = n;
                }
            }
        }
        if (ends[0] == UINT32_MAX || ends[1] == UINT32_MAX) {
            continue;
        }
        uint32_t prev = ends[0];
        for (float f : {-(z.half - 0.35f), z.half - 0.35f}) {
            WalkNode cn;
            cn.p = z.pos + z.across * f;
            cn.crossing = true;
            cn.zebra = zi;
            const auto id = static_cast<uint32_t>(m_nodes.size());
            m_nodes.push_back(cn);
            link(prev, id);
            prev = id;
        }
        link(prev, ends[1]);
        ++crossings;
    }
    m_zebraBusy.assign(static_cast<size_t>(m_zebraCount), 0);
    m_zebraHeld.assign(static_cast<size_t>(m_zebraCount), 0.0f);
    m_zebraFree.assign(static_cast<size_t>(m_zebraCount), 0.0f);

    // Zusammenhängende Teile des Netzes (Ziele nur im eigenen Teil wählen)
    m_comp.assign(m_nodes.size(), -1);
    {
        int comp = 0;
        for (uint32_t i = 0; i < m_nodes.size(); ++i) {
            if (m_comp[i] >= 0) {
                continue;
            }
            std::vector<uint32_t> stack{i};
            m_comp[i] = comp;
            while (!stack.empty()) {
                const uint32_t n = stack.back();
                stack.pop_back();
                for (uint32_t m : m_nodes[n].next) {
                    if (m_comp[m] < 0) {
                        m_comp[m] = comp;
                        stack.push_back(m);
                    }
                }
            }
            ++comp;
        }
        m_compCount = comp;
    }

    for (WalkNode& n : m_nodes) {
        n.y = groundY(n.p);
    }

    rebuildPlaces(kit, blocked);

    // Leute, deren Weg ins Leere führt, gehen neu los
    for (Person& p : m_people) {
        p.path.clear();
        p.pathY.clear();
        p.pathCross.clear();
        p.pathZebra.clear();
        p.pathIndex = 0;
        if (p.activity == Activity::Walk || p.activity == Activity::WaitCross) {
            p.activity = Activity::Idle;
            p.timer = rnd(0.5f, 2.0f);
        }
        p.goalPlace = -1;
    }
    std::fprintf(stderr, "[Leute] Gehweg: %zu Punkte (%d Überwege, %d Teile), %zu Türen, %zu Schaufenster\n",
                 m_nodes.size(), crossings, m_compCount, m_doors.size(), m_shops.size());
}

// Türen und Schaufenster aus den Bauteilen der Häuser. Wer schon zu einer Tür unterwegs ist, behält sie
void People::rebuildPlaces(const Kit& kit, const std::function<bool(glm::vec2)>& blocked) {
    const std::vector<Place> before = std::exchange(m_places, {});
    m_doors.clear();
    m_shops.clear();
    const auto& kp = kit.pieces();
    for (const PiecePlacement& pp : m_lots->pieces()) {
        if (pp.piece < 0 || pp.piece >= static_cast<int>(kp.size())) {
            continue;
        }
        const std::string& name = kp[static_cast<size_t>(pp.piece)].name;
        const bool door = name.rfind("door", 0) == 0;
        const bool shop = name.rfind("shopfront", 0) == 0;
        if (!door && !shop) {
            continue;
        }
        const glm::vec3 pos(pp.transform[3]);
        glm::vec3 out(pp.transform[2]);
        out.y = 0.0f;
        if (glm::length(out) < 1e-4f) {
            continue;
        }
        out = glm::normalize(out);
        Place place;
        place.kind = door ? PlaceKind::Door : PlaceKind::Shop;
        const glm::vec2 o(out.x, out.z);
        place.p = glm::vec2(pos.x, pos.z) + o * (door ? 0.55f : 0.9f);
        place.facing = -o;
        place.look = pos + glm::vec3(0.0f, 1.3f, 0.0f);
        place.y = groundY(place.p);
        place.node = nearestNode(place.p, 6.0f);
        if (place.node == UINT32_MAX || blocked(place.p)) {
            continue;
        }
        const auto idx = static_cast<uint32_t>(m_places.size());
        m_places.push_back(place);
        (door ? m_doors : m_shops).push_back(idx);
    }
    // Alte Nummern auf die neuen Plätze umschreiben (-1 = diese Tür gibt es nicht mehr)
    const auto renumber = [&](int old) {
        if (old < 0 || old >= static_cast<int>(before.size())) {
            return -1;
        }
        const Place& was = before[static_cast<size_t>(old)];
        for (const uint32_t i : was.kind == PlaceKind::Door ? m_doors : m_shops) {
            if (glm::distance(m_places[i].p, was.p) < 0.5f) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    for (Scene& s : m_scenes) {
        s.place = renumber(s.place);
    }
    for (Person& p : m_people) {
        if (p.goalPlace < 0) {
            continue;
        }
        p.goalPlace = renumber(p.goalPlace);
        if (p.goalPlace < 0 && p.activity == Activity::Walk && p.scene == 0) { // Ziel verschwunden: neu losgehen
            p.path.clear();
            p.pathY.clear();
            p.pathCross.clear();
            p.pathZebra.clear();
            p.pathIndex = 0;
            p.goalEnter = false;
            p.activity = Activity::Idle;
            p.timer = rnd(0.5f, 2.0f);
        }
    }
}

std::vector<uint32_t> People::findPath(uint32_t from, uint32_t to) const {
    if (from >= m_nodes.size() || to >= m_nodes.size()) {
        return {};
    }
    std::unordered_map<uint32_t, float> g;
    std::unordered_map<uint32_t, uint32_t> came;
    using QE = std::pair<float, uint32_t>;
    std::priority_queue<QE, std::vector<QE>, std::greater<>> open;
    g[from] = 0.0f;
    open.push({glm::length(m_nodes[to].p - m_nodes[from].p), from});
    int expanded = 0;
    while (!open.empty()) {
        const auto [f, n] = open.top();
        open.pop();
        if (n == to) {
            std::vector<uint32_t> path{to};
            uint32_t c = to;
            while (c != from) {
                c = came[c];
                path.push_back(c);
            }
            std::reverse(path.begin(), path.end());
            return path;
        }
        if (++expanded > 6000) {
            break;
        }
        const float gn = g[n];
        for (uint32_t m : m_nodes[n].next) {
            // Überwege kosten etwas mehr (man nimmt sie nicht ohne Grund)
            const float cost = glm::length(m_nodes[m].p - m_nodes[n].p) * (m_nodes[m].crossing ? 1.6f : 1.0f);
            const float ng = gn + cost;
            auto it = g.find(m);
            if (it == g.end() || ng < it->second) {
                g[m] = ng;
                came[m] = n;
                open.push({ng + glm::length(m_nodes[to].p - m_nodes[m].p), m});
            }
        }
    }
    return {};
}

// ===========================================================================
// Simulation
// ===========================================================================
void People::setViewer(const glm::mat4& viewProj, glm::vec3 eye, glm::vec3 target) {
    m_viewProj = viewProj;
    m_eye = eye;
    m_target = target;
    m_hasViewer = true;
}

bool People::visible(glm::vec3 p, float r) const {
    if (!m_hasViewer) {
        return false;
    }
    if (glm::length(p - m_eye) > 260.0f) {
        return false;
    }
    const glm::vec4 c = m_viewProj * glm::vec4(p, 1.0f);
    if (c.w <= 0.0f) {
        return false;
    }
    const float m = r / std::max(c.w, 0.1f) * 3.0f + 0.05f;
    return std::abs(c.x / c.w) < 1.0f + m && std::abs(c.y / c.w) < 1.0f + m;
}

int People::targetCount() const {
    if (m_fixedCount >= 0) {
        return m_fixedCount;
    }
    // Türen und Läden in der Nähe des Kameraziels
    int doors = 0, shops = 0;
    for (const Place& pl : m_places) {
        if (glm::length(pl.p - glm::vec2(m_target.x, m_target.z)) < kActiveRadius) {
            (pl.kind == PlaceKind::Door ? doors : shops) += 1;
        }
    }
    // Tagesablauf: nachts fast leer, Stoßzeiten morgens und abends, tagsüber Einkauf
    const float h = m_hour;
    float day = 0.06f;
    if (h >= 6.0f && h < 22.5f) {
        day = 0.35f;
        day += 0.55f * std::exp(-std::pow((h - 8.0f) / 1.2f, 2.0f));
        day += 0.45f * smooth01((h - 9.5f) / 1.5f) * (1.0f - smooth01((h - 19.0f) / 1.5f));
        day += 0.35f * std::exp(-std::pow((h - 17.5f) / 1.5f, 2.0f));
        day *= 1.0f - 0.7f * smooth01((h - 20.5f) / 2.0f);
    } else if (h >= 5.0f && h < 6.0f) {
        day = 0.06f + 0.3f * (h - 5.0f);
    }
    const float n = (static_cast<float>(doors) * 0.45f + static_cast<float>(shops) * 1.0f) * day;
    return std::clamp(static_cast<int>(n), 0, 400);
}

bool People::carNear(glm::vec2 a, glm::vec2 b, const std::vector<VehicleView>& cars, glm::vec3* nearest,
                     bool movingOnly) const {
    bool any = false;
    float best = 1e30f;
    for (const VehicleView& v : cars) {
        if (v.parked) {
            continue;
        }
        if (movingOnly) {
            // Zebrastreifen: wer steht oder schon bremst, lässt einen gehen; sonst warten, bis er vorbei ist
            if (v.speed < 0.8f) {
                continue;
            }
            const glm::vec2 cp(v.transform[3].x, v.transform[3].z);
            const glm::vec2 ab = b - a;
            const float t = std::clamp(glm::dot(cp - a, ab) / std::max(glm::dot(ab, ab), 1e-4f), 0.0f, 1.0f);
            const glm::vec2 q = a + ab * t;
            const float d = glm::length(cp - q);
            const bool approaching = glm::dot(q - cp, glm::vec2(v.forward.x, v.forward.z)) > 0.0f;
            const float stopDist = v.speed * v.speed / (2.0f * 4.5f) + 4.0f; // braucht er länger zum Halten?
            if (d < 4.0f || (approaching && d < stopDist + 2.0f && !v.braking)) {
                any = true;
            }
            continue;
        }
        const glm::vec2 cp(v.transform[3].x, v.transform[3].z);
        const glm::vec2 ab = b - a;
        const float t = std::clamp(glm::dot(cp - a, ab) / std::max(glm::dot(ab, ab), 1e-4f), 0.0f, 1.0f);
        const glm::vec2 q = a + ab * t;
        const float d = glm::length(cp - q);
        const glm::vec2 fwd(v.forward.x, v.forward.z);
        const bool approaching = glm::dot(q - cp, fwd) > 0.0f;
        if (d < 7.0f || (approaching && d < 32.0f)) {
            any = true;
            if (d < best) {
                best = d;
                if (nearest) {
                    *nearest = glm::vec3(v.transform[3]);
                }
            }
        }
    }
    return any;
}

void People::startWalk(Person& p, glm::vec2 to, float toY, int place, bool enter) {
    p.path.clear();
    p.pathY.clear();
    p.pathCross.clear();
    p.pathZebra.clear();
    p.pathIndex = 0;
    p.goalPlace = place;
    p.goalEnter = enter;
    p.activity = Activity::Walk;
    const uint32_t a = nearestNode(p.pos, 8.0f);
    const uint32_t b = nearestNode(to, 8.0f);
    if (a == UINT32_MAX || b == UINT32_MAX || m_comp[a] != m_comp[b]) {
        p.activity = Activity::Idle; // kein Weg dorthin: nicht quer durch Häuser/Straßen laufen
        p.timer = rnd(1.0f, 3.0f);
        p.goalPlace = -1;
        return;
    }
    {
        const std::vector<uint32_t> nodes = findPath(a, b);
        if (nodes.empty()) {
            p.activity = Activity::Idle;
            p.timer = rnd(1.0f, 3.0f);
            p.goalPlace = -1;
            return;
        }
        // Erst zum nächsten Gehweg-Punkt, dann dem Netz entlang
        for (uint32_t n : nodes) {
            p.path.push_back(m_nodes[n].p);
            p.pathY.push_back(m_nodes[n].y);
            p.pathCross.push_back(m_nodes[n].crossing ? 1 : 0);
            p.pathZebra.push_back(m_nodes[n].zebra);
        }
    }
    p.path.push_back(to);
    p.pathY.push_back(toY);
    p.pathCross.push_back(0);
    p.pathZebra.push_back(-1);
}

void People::keepOnPath(Person& p) const {
    if (p.activity != Activity::Walk || p.pathIndex == 0 || p.pathIndex >= p.path.size()) {
        return;
    }
    const glm::vec2 a = p.path[p.pathIndex - 1], b = p.path[p.pathIndex];
    const glm::vec2 ab = b - a;
    const float u = std::clamp(glm::dot(p.pos - a, ab) / std::max(1e-4f, glm::dot(ab, ab)), 0.0f, 1.0f);
    const glm::vec2 c = a + ab * u;
    const glm::vec2 off = p.pos - c;
    const float d = glm::length(off);
    constexpr float kMaxOff = 0.6f; // Gehweg: Laufweg liegt etwa in der Mitte
    if (d > kMaxOff) {
        p.pos = c + off * (kMaxOff / d);
    }
}

void People::newErrand(Person& p) {
    if (p.scene != 0 || p.marker != 0) { // gehört zu einem Ereignis: das entscheidet, wie es weitergeht
        p.activity = Activity::Idle;
        p.timer = 1e6f;
        return;
    }
    if (p.boardCar != 0) { // kein Weg zum Auto: der Wagen fährt ohne sichtbaren Fahrer los
        p.gone = true;
        return;
    }
    p.hasLook = false;
    p.group = -1;
    p.stopKey = 0;
    p.rideStage = 0;
    p.waitCrossAt = -1;
    const float r = rnd(0.0f, 1.0f);
    const uint32_t here = nearestNode(p.pos, 8.0f);
    const int comp = here != UINT32_MAX ? m_comp[here] : -2;
    auto nearPlace = [&](const std::vector<uint32_t>& list, float radius) -> int {
        for (int tries = 0; tries < 16 && !list.empty(); ++tries) {
            const uint32_t i = list[static_cast<size_t>(irand(static_cast<int>(list.size())))];
            if (glm::length(m_places[i].p - p.pos) < radius && m_comp[m_places[i].node] == comp) {
                return static_cast<int>(i);
            }
        }
        // große Stadt: Zufallstreffer in der Nähe sind selten, dann gezielt unter den nahen Zielen wählen
        int pick = -1;
        int seen = 0;
        for (const uint32_t i : list) {
            if (glm::length(m_places[i].p - p.pos) < radius && m_places[i].node != UINT32_MAX && m_comp[m_places[i].node] == comp && irand(++seen) == 0) {
                pick = static_cast<int>(i);
            }
        }
        return pick;
    };
    const bool night = m_hour < 6.0f || m_hour > 21.0f;
    if (!p.leaving && r < (night ? 0.1f : 0.45f)) {
        const int s = nearPlace(m_shops, 90.0f);
        if (s >= 0) {
            startWalk(p, m_places[static_cast<size_t>(s)].p, m_places[static_cast<size_t>(s)].y, s, false);
            return;
        }
    }
    if (r < 0.8f || p.leaving) {
        const int d = nearPlace(m_doors, p.leaving ? 140.0f : 110.0f);
        if (d >= 0) {
            startWalk(p, m_places[static_cast<size_t>(d)].p, m_places[static_cast<size_t>(d)].y, d, true);
            return;
        }
    }
    // Bummeln: zu einem Gehweg-Punkt in der Nähe
    for (int tries = 0; tries < 10 && !m_nodes.empty(); ++tries) {
        const uint32_t n = static_cast<uint32_t>(irand(static_cast<int>(m_nodes.size())));
        if (!m_nodes[n].crossing && m_comp[n] == comp && glm::length(m_nodes[n].p - p.pos) < 70.0f) {
            startWalk(p, m_nodes[n].p, m_nodes[n].y, -1, false);
            return;
        }
    }
    uint32_t pick = UINT32_MAX;
    int seen = 0;
    for (uint32_t n = 0; n < m_nodes.size(); ++n) {
        if (!m_nodes[n].crossing && m_comp[n] == comp && glm::length(m_nodes[n].p - p.pos) < 70.0f && irand(++seen) == 0) {
            pick = n;
        }
    }
    if (pick != UINT32_MAX) {
        startWalk(p, m_nodes[pick].p, m_nodes[pick].y, -1, false);
        return;
    }
    p.activity = Activity::Idle;
    p.timer = rnd(2.0f, 5.0f);
}

std::vector<int> People::dress(int body, uint32_t seed, bool child) const {
    std::vector<int> meshes = m_outfits[static_cast<size_t>(body)].meshes;
    const Extras ex = extrasFor(m_outfits[static_cast<size_t>(body)].tag);
    const float h = hashf(seed + 5u);
    if (!ex.hats.empty() && (h < 0.5f || child)) {
        meshes.push_back(ex.hats[seed % ex.hats.size()]);
        if (ex.longHair >= 0 && hashf(seed + 6u) < 0.5f) {
            meshes.push_back(ex.longHair); // lange Haare schauen unter der Mütze heraus
        }
    } else if (!ex.hairs.empty()) {
        meshes.push_back(ex.hairs[(seed / 7u) % ex.hairs.size()]);
    }
    return meshes;
}

People::Person People::makePerson(glm::vec2 pos, float y, float heading, float childChance) {
    Person p;
    p.id = m_nextId++;
    p.seed = hash32(p.id * 7919u + 17u);
    p.body = irand(static_cast<int>(m_outfits.size()));
    p.child = hashf(p.seed + 1u) < childChance;
    p.meshes = dress(p.body, p.seed, p.child);
    {
        const Extras ex = extrasFor(m_outfits[static_cast<size_t>(p.body)].tag);
        p.bagMesh = ex.bag;
        p.shovelMesh = ex.shovel;
    }
    p.scale = p.child ? rnd(0.58f, 0.72f) : rnd(0.93f, 1.06f);
    p.palette = m_palettes.empty() ? 0 : m_palettes[static_cast<size_t>(irand(static_cast<int>(m_palettes.size())))];
    p.pos = pos;
    p.y = y;
    p.heading = heading;
    p.speed = p.child ? rnd(1.1f, 1.6f) : rnd(1.05f, 1.55f);
    p.posture = p.child ? 0.0f : (hashf(p.seed + 2u) < 0.15f ? rnd(0.5f, 1.0f) : rnd(0.0f, 0.2f));
    if (p.posture > 0.45f) {
        p.speed *= 0.7f;
    }
    p.stride = rnd(0.9f, 1.1f);
    p.phase = rnd(0.0f, 1.0f);
    p.carry = !p.child && hashf(p.seed + 3u) < 0.25f;
    return p;
}

void People::carDoors(const std::vector<CarDoor>& doors) {
    const glm::vec2 center(m_target.x, m_target.z);
    for (const CarDoor& e : doors) {
        const glm::vec2 door(e.door.x, e.door.z);
        bool handled = false;
        if (!m_outfits.empty() && !m_showcase && glm::length(door - center) < kActiveRadius) {
            const uint32_t n = nearestNode(door, 6.0f);
            if (n != UINT32_MAX) {
                if (e.arrive) {
                    // Aussteigen: Tür auf, geduckt heraus, Tür zu, dann geht es weiter
                    Person p = makePerson(door, m_nodes[n].y, 0.0f, 0.1f);
                    setCarDoor(p, e, true);
                    m_people.push_back(p);
                    ++m_exitCount;
                    handled = true;
                } else {
                    // Einsteigen: der Fahrer kommt aus einer Haustür in der Nähe
                    int best = -1;
                    float bd = 55.0f;
                    for (uint32_t di : m_doors) {
                        const Place& d = m_places[di];
                        const float dd = glm::length(d.p - door);
                        if (dd < bd && d.node != UINT32_MAX && m_comp[d.node] == m_comp[n]) {
                            best = static_cast<int>(di);
                            bd = dd;
                        }
                    }
                    if (best >= 0) {
                        const Place& d = m_places[static_cast<size_t>(best)];
                        Person p = makePerson(d.p, d.y, headingOf(-d.facing), 0.0f);
                        p.boardCar = e.car;
                        setCarDoor(p, e, false);
                        p.activity = Activity::Walk;
                        m_people.push_back(p);
                        Person& np = m_people.back();
                        startWalk(np, door, m_nodes[n].y, -1, false);
                        if (np.activity == Activity::Walk) {
                            handled = true;
                        } else {
                            m_people.pop_back();
                        }
                    }
                }
            }
        }
        if (!handled && !e.arrive) {
            m_boarded.push_back(e.car); // niemand zu sehen: fährt einfach los
        }
    }
}

void People::updatePlayerFigure(float dt, const PlayerFigure& f) {
    using Mode = PlayerFigure::Mode;
    if (m_outfits.empty() || f.mode == Mode::Off) {
        m_figureMode = Mode::Off;
        return;
    }
    dt = std::min(dt, 0.05f);
    if (!m_figure) {
        m_figure = makePerson(f.pos, f.y, f.heading, 0.0f);
        m_figure->scale = 1.0f;
        m_figure->carry = false;
        m_figure->posture = 0.0f;
        m_figure->stride = 1.0f;
    }
    Person& p = *m_figure;
    p.y = f.y;
    if (f.mode != m_figureMode) {
        p.gone = false;
        p.hidden = false;
        p.companion = 0;
        p.hasLook = false;
        p.duck = 0.0f;
        p.carT = 0.0f;
        p.carCar = f.car;
        p.carSpot = f.spot;
        p.carSide = f.side;
        p.carFwd = f.forward;
        p.carExit = f.mode == Mode::GetOut;
        p.boarding = f.mode != Mode::Walk;
        p.activity = f.mode == Mode::Walk ? Activity::Walk : Activity::Car;
        if (f.mode == Mode::GetOut) {
            p.hidden = true;
            p.duck = 1.0f;
            p.pos = f.spot - f.side * 0.85f;
            p.heading = headingOf(f.side);
            p.curSpeed = p.blendWalk = 0.0f;
        }
        if (m_figureMode == Mode::Off && f.mode == Mode::Walk) {
            p.curSpeed = p.blendWalk = 0.0f;
        }
        m_figureMode = f.mode;
    }
    if (f.mode == Mode::Walk) {
        p.pos = f.pos;
        p.heading = f.heading;
        p.curSpeed = f.speed;
        p.gesture += dt;
        p.blendWalk += (std::clamp(p.curSpeed / 0.6f, 0.0f, 1.0f) - p.blendWalk) * std::min(1.0f, dt * 6.0f);
        const float stepLen = p.scale * p.stride * (0.42f + 0.24f * std::min(p.curSpeed, 1.6f));
        p.phase = std::fmod(p.phase + p.curSpeed * dt / (2.0f * stepLen), 1.0f);
    } else if (!p.gone) {
        const int boards = m_boardCount; // zählt nicht als Fahrer aus der Stadt
        stepPerson(p, dt, {}, {});
        m_boardCount = boards;
    }
}

// Vor dem Auto des Spielers (und dicht daneben) tritt man zur Seite
void People::dodgePlayerCar(float dt) {
    if (!m_playerCar) {
        return;
    }
    const PlayerCarBox& b = *m_playerCar;
    const glm::vec2 r(-b.f.y, b.f.x);
    const float look = std::clamp(b.speed * 0.8f, -6.0f, 14.0f);
    for (Person& p : m_people) {
        if (p.hidden || p.lying > 0.05f || p.boarding || std::abs(p.y - b.y) > 1.6f) {
            continue;
        }
        const glm::vec2 d = p.pos - b.c;
        const float z = glm::dot(d, b.f);
        const float x = glm::dot(d, r);
        const float wide = b.hw + 0.55f;
        if (std::abs(x) > wide || z > b.hl + 0.4f + std::max(look, 0.0f) || z < -b.hl - 0.4f + std::min(look, 0.0f)) {
            continue;
        }
        const float s = std::abs(x) > 0.05f ? (x > 0.0f ? 1.0f : -1.0f) : ((p.id & 1u) ? 1.0f : -1.0f);
        const float hurry = std::abs(b.speed) > 1.0f ? 3.6f : 1.4f;
        p.pos += r * (s * std::min(hurry * dt, wide - std::abs(x)));
    }
}

void People::setCarDoor(Person& p, const CarDoor& e, bool exiting) const {
    glm::vec2 f(e.forward.x, e.forward.z);
    f = glm::length(f) > 1e-4f ? glm::normalize(f) : glm::vec2(0.0f, 1.0f);
    // Tür-Punkt vom Verkehr: Bordsteinseite, etwas vor der Wagenmitte -> Mitte der Türöffnung liegt etwas dahinter
    // Seite: rechts in Fahrtrichtung (wie Traffic::parkedDoor)
    const glm::vec2 side(-f.y, f.x);
    const glm::vec2 door(e.door.x, e.door.z);
    p.carFwd = f;
    p.carSide = side;
    p.carSpot = door - f * 0.25f;
    p.carExit = exiting;
    p.carT = 0.0f;

    p.companion = 0;
    p.carCar = e.car;
    if (exiting) {
        p.activity = Activity::Car;
        p.boarding = true;
        p.hidden = true;
        p.duck = 1.0f;
        p.pos = p.carSpot - side * 0.85f;
        p.heading = headingOf(side);
    }
}

float People::carDoorOpen(const Person& p) {
    if (p.activity != Activity::Car) {
        return 0.0f;
    }
    if (p.carExit) {
        return smooth01(p.carT / 0.55f) * (1.0f - smooth01((p.carT - 2.0f) / 0.6f));
    }
    return smooth01(p.carT / 0.6f) * (1.0f - smooth01((p.carT - 1.75f) / 0.6f));
}

bool People::watchPos(Activity a, uint32_t& id, glm::vec3& pos) const {
    const Person* found = nullptr;
    for (const Person& p : m_people) {
        if (!p.gone && id != 0 && p.id == id) {
            found = &p;
        }
    }
    if (!found) {
        for (const Person& p : m_people) {
            if (!p.gone && p.activity == a) {
                found = &p;
                id = p.id;
                break;
            }
        }
    }
    if (!found) {
        id = 0;
        return false;
    }
    pos = glm::vec3(found->pos.x, found->y, found->pos.y);
    return true;
}

std::vector<People::DoorState> People::doorStates() const {
    std::vector<DoorState> out;
    for (const Person& p : m_people) {
        const float o = carDoorOpen(p);
        const uint32_t car = p.carCar;
        if (o > 0.01f && car != 0) {
            out.push_back({car, o, glm::vec3(p.carSide.x, 0.0f, p.carSide.y)});
        }
    }
    if (m_figure && m_figureMode != PlayerFigure::Mode::Off && !m_figure->gone) {
        const float o = carDoorOpen(*m_figure);
        if (o > 0.01f) {
            out.push_back({m_figure->carCar, o, glm::vec3(m_figure->carSide.x, 0.0f, m_figure->carSide.y)});
        }
    }
    return out;
}

glm::vec3 People::companionHand(const Person& p) const {
    if (p.companion == 1) {
        return glm::vec3(0.12f, -0.45f, 0.28f); // Leine vor dem Körper
    }
    return glm::vec3(0.14f, -0.48f, -0.16f);    // Schnur hinter sich herziehen
}

glm::vec3 People::handWorld(const Person& p) const {
    const HumanRig& rig = m_rigs[static_cast<size_t>(m_outfits[static_cast<size_t>(p.body)].skeleton)];
    const glm::vec3 l = rig.shoulderR + companionHand(p);
    const glm::vec2 fw = dirOf(p.heading);
    const glm::vec2 rw(-fw.y, fw.x);
    const glm::vec2 h = p.pos + (rw * l.x + fw * l.z) * p.scale;
    return glm::vec3(h.x, p.y + l.y * p.scale, h.y);
}

glm::vec2 People::pointAhead(const Person& p, float dist) const {
    glm::vec2 cur = p.pos;
    float left = dist;
    for (size_t i = p.pathIndex; i < p.path.size(); ++i) {
        const glm::vec2 seg = p.path[i] - cur;
        const float l = glm::length(seg);
        if (l >= left && l > 1e-4f) {
            return cur + seg * (left / l);
        }
        left -= l;
        cur = p.path[i];
    }
    return cur;
}

void People::updateCompanion(Person& p, float dt) {
    Person::Companion& c = p.comp;
    const glm::vec3 hand = handWorld(p);
    const glm::vec2 h2(hand.x, hand.z);
    const glm::vec2 old = c.pos;
    if (p.activity == Activity::Sled && p.riding) {
        return; // fährt: das Rodeln setzt den Schlitten selbst
    }
    c.y = p.y;
    if (p.companion == 1 && m_dog.mesh >= 0) {
        // Hund läuft an der Leine auf dem Weg voraus, bleibt stehen und schnüffelt, wenn sein Mensch steht
        const float L = m_dog.length * c.scale;
        const float dy = hand.y - (c.y + m_dog.start.y * c.scale);
        const float reach = std::sqrt(std::max(0.04f, L * L * 0.8f - dy * dy));
        const bool walking = p.activity == Activity::Walk && p.curSpeed > 0.15f;
        glm::vec2 target = c.pos;
        const glm::vec2 fw = dirOf(p.heading);
        const glm::vec2 rw(-fw.y, fw.x);
        if (c.loose) {
            // losgerissen: rennt voraus und schnüffelt dann herum
            const glm::vec2 d = c.runTo - c.pos;
            const float l = glm::length(d);
            if (l > 0.3f) {
                c.pos += d / l * std::min(l, 4.2f * c.scale * dt);
            }
            const glm::vec2 mv = c.pos - old;
            const float sp = glm::length(mv) / std::max(dt, 1e-4f);
            c.curSpeed += (sp - c.curSpeed) * std::min(1.0f, dt * 5.0f);
            if (glm::length(mv) > 0.002f) {
                const float dh = wrapAngle(headingOf(mv) - c.heading);
                c.heading = wrapAngle(c.heading + std::clamp(dh, -6.0f * dt, 6.0f * dt));
            }
            c.phase = std::fmod(c.phase + c.curSpeed * dt / (1.2f * c.scale), 1.0f);
            c.sniff += ((l < 0.5f ? 1.0f : 0.0f) - c.sniff) * std::min(1.0f, dt * 2.0f);
            return;
        }
        if (walking) {
            target = pointAhead(p, reach + 0.2f) + rw * 0.2f - dirOf(c.heading) * (m_dog.start.z * c.scale);
        } else {
            const glm::vec2 collar = c.pos + dirOf(c.heading) * (m_dog.start.z * c.scale);
            const glm::vec2 d = collar - h2;
            const float l = glm::length(d);
            if (l > reach && l > 1e-3f) {
                target = c.pos - d / l * (l - reach);
            }
        }
        c.pos += (target - c.pos) * std::min(1.0f, dt * (walking ? 3.0f : 2.0f));
        const glm::vec2 mv = c.pos - old;
        const float sp = glm::length(mv) / std::max(dt, 1e-4f);
        c.curSpeed += (sp - c.curSpeed) * std::min(1.0f, dt * 5.0f);
        if (glm::length(mv) > 0.002f) {
            const float dh = wrapAngle(headingOf(mv) - c.heading);
            c.heading = wrapAngle(c.heading + std::clamp(dh, -5.0f * dt, 5.0f * dt));
        }
        c.phase = std::fmod(c.phase + c.curSpeed * dt / (0.9f * c.scale), 1.0f);
        const float wantSniff = walking ? 0.0f : (std::sin(p.gesture * 0.45f + static_cast<float>(p.seed % 11u)) > -0.3f ? 1.0f : 0.0f);
        c.sniff += (wantSniff - c.sniff) * std::min(1.0f, dt * 2.0f);
    } else if (p.companion == 2 && m_sled.mesh >= 0) {
        // Schlitten folgt an der Schnur wie ein Anhänger
        const float L = m_sled.length * c.scale;
        const float dy = hand.y - (c.y + m_sled.start.y * c.scale);
        const float lh = std::sqrt(std::max(0.04f, L * L * 0.96f - dy * dy));
        glm::vec2 front = c.pos + dirOf(c.heading) * (m_sled.start.z * c.scale);
        const glm::vec2 d = front - h2;
        const float l = glm::length(d);
        if (l > lh && l > 1e-3f) {
            front = h2 + d / l * lh;
            const glm::vec2 nf = -d / l;
            c.heading = headingOf(nf);
            c.pos = front - nf * (m_sled.start.z * c.scale);
        }
        c.curSpeed = glm::length(c.pos - old) / std::max(dt, 1e-4f);
        if (p.activity == Activity::Sled && m_terrain) { // am Hang: Schlitten liegt auf dem Gelände
            const glm::vec2 f = dirOf(c.heading) * (0.45f * c.scale);
            const float hf = groundAt(c.pos + f, p.y);
            const float hb = groundAt(c.pos - f, p.y);
            c.y = 0.5f * (hf + hb);
            c.pitch = std::clamp(std::atan2(hb - hf, glm::length(f) * 2.0f), -0.6f, 0.6f);
        } else {
            c.pitch = 0.0f;
        }
    }
}

bool People::spawn(bool unseenOnly) {
    if (m_outfits.empty() || m_doors.empty()) {
        return false;
    }
    const glm::vec2 center(m_target.x, m_target.z);
    for (int tries = 0; tries < 20; ++tries) {
        const uint32_t di = m_doors[static_cast<size_t>(irand(static_cast<int>(m_doors.size())))];
        const Place& d = m_places[di];
        if (glm::length(d.p - center) > kActiveRadius) {
            continue;
        }
        // leere oder unglückliche Häuser: seltener kommt jemand heraus
        if (m_doorWeight && rnd(0.0f, 1.0f) > m_doorWeight(d.p)) {
            continue;
        }
        const glm::vec3 wp(d.p.x, d.y + 1.0f, d.p.y);
        if (unseenOnly && visible(wp, 1.0f)) {
            continue;
        }
        bool doorBusy = false;
        for (const Person& o : m_people) {
            if (glm::length(o.pos - d.p) < 1.6f) {
                doorBusy = true;
                break;
            }
        }
        if (doorBusy) {
            continue;
        }
        Person p = makePerson(d.p, d.y, headingOf(-d.facing), 0.14f);
        // Begleiter: abends/morgens mit Hund, tagsüber Kinder mit Schlitten (oder ein Kind sitzt drauf)
        {
            const bool evening = m_hour > 16.5f || m_hour < 8.5f;
            const bool sledTime = m_hour > 8.0f && m_hour < 17.5f;
            const float cr = hashf(p.seed + 31u);
            if (!p.child && m_dog.mesh >= 0 && cr < (evening ? 0.28f : 0.1f)) {
                p.companion = 1;
            } else if (sledTime && m_sled.mesh >= 0 && ((p.child && cr < 0.35f) || (!p.child && cr > 0.95f))) {
                p.companion = 2;
                p.comp.rider = !p.child;
            }
            if (p.companion != 0) {
                p.carry = false;
                p.comp.pos = p.pos;
                p.comp.y = p.y;
                p.comp.heading = p.heading;
                p.comp.scale = p.companion == 1 ? rnd(0.8f, 1.2f) : (p.child ? 0.85f : 1.0f);
                p.comp.palette = m_palettes.empty() ? 0 : m_palettes[static_cast<size_t>(irand(static_cast<int>(m_palettes.size())))];
                if (p.comp.rider) {
                    p.comp.riderBody = irand(static_cast<int>(m_outfits.size()));
                    p.comp.riderSeed = hash32(p.seed + 977u);
                    p.comp.riderMeshes = dress(p.comp.riderBody, p.comp.riderSeed, true);
                    p.comp.riderPalette = m_palettes.empty() ? 0 : m_palettes[static_cast<size_t>(irand(static_cast<int>(m_palettes.size())))];
                    p.comp.riderScale = rnd(0.52f, 0.6f);
                }
            }
        }
        m_people.push_back(p);
        Person& np = m_people.back();
        // Manche schippen erst einmal vor ihrer Tür, Kinder spielen draußen
        const float r = rnd(0.0f, 1.0f);
        const bool day = m_hour > 7.0f && m_hour < 17.0f;
        // Platz vor der Tür frei? Sonst schippt einer, während ein anderer mitten drin steht
        auto spotFree = [&](glm::vec2 at) {
            for (size_t k = 0; k + 1 < m_people.size(); ++k) {
                if (glm::length(m_people[k].pos - at) < 2.2f) {
                    return false;
                }
            }
            return true;
        };
        if (np.companion != 0) {
            newErrand(np);
        } else if (!np.child && day && r < 0.12f && spotFree(d.p - d.facing * 0.9f)) {
            np.activity = Activity::Shovel;
            np.timer = rnd(20.0f, 45.0f);
            np.pos = d.p - d.facing * 0.9f;
            np.heading = headingOf(glm::vec2(d.facing.y, -d.facing.x));
        } else if (np.child && day && r < 0.6f && spotFree(d.p - d.facing * 1.0f)) {
            np.activity = Activity::Snowball;
            np.timer = rnd(15.0f, 35.0f);
            np.pos = d.p - d.facing * 1.0f;
        } else {
            newErrand(np);
        }
        return true;
    }
    return false;
}

void People::prefill(int steps, float hour) {
    m_hour = hour;
    const int target = targetCount();
    for (int i = 0; i < target * 2 && static_cast<int>(m_people.size()) < target; ++i) {
        spawn(false);
    }
    // Vorlauf: alle verteilen sich
    static const std::vector<VehicleView> noCars;
    static const std::vector<glm::vec3> noSpots;
    for (int s = 0; s < steps; ++s) {
        for (Person& p : m_people) {
            stepPerson(p, 0.1f, noCars, noSpots);
            if (p.companion != 0 && !p.gone) {
                updateCompanion(p, 0.1f);
            }
        }
        std::erase_if(m_people, [](const Person& p) { return p.gone; });
    }
}

namespace {
constexpr float kCell = 5.0f;
constexpr int kCellMask = 1023;
int cellOf(int x, int y) { return static_cast<int>((static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u) & kCellMask); }
constexpr float kStayTime = 150.0f; // danach geht eine Person nur noch nach Hause
constexpr int kExtraPeople = 120;   // so viele dürfen über dem Ziel unterwegs sein (Aussteiger u. a.)
} // namespace

void People::buildCells() {
    m_cellHead.assign(kCellMask + 1, -1);
    m_cellNext.assign(m_people.size(), -1);
    for (size_t i = 0; i < m_people.size(); ++i) {
        const glm::vec2 q = m_people[i].pos;
        const int c = cellOf(static_cast<int>(std::floor(q.x / kCell)), static_cast<int>(std::floor(q.y / kCell)));
        m_cellNext[i] = m_cellHead[static_cast<size_t>(c)];
        m_cellHead[static_cast<size_t>(c)] = static_cast<int>(i);
    }
}

template <class F> void People::eachNear(glm::vec2 q, F&& f) const {
    const int cx = static_cast<int>(std::floor(q.x / kCell)), cy = static_cast<int>(std::floor(q.y / kCell));
    int done[9];
    int n = 0;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const int c = cellOf(cx + dx, cy + dy);
            if (std::find(done, done + n, c) != done + n) {
                continue; // zwei Felder im selben Fach: nicht doppelt
            }
            done[n++] = c;
            for (int i = m_cellHead[static_cast<size_t>(c)]; i >= 0; i = m_cellNext[static_cast<size_t>(i)]) {
                f(static_cast<size_t>(i));
            }
        }
    }
}

// Obergrenze: sind trotz allem zu viele unterwegs, verschwinden die ältesten, am weitesten von der Kamera entfernten
void People::limitCrowd(int target) {
    std::vector<std::pair<float, size_t>> order;
    int free = 0;
    for (size_t i = 0; i < m_people.size(); ++i) {
        const Person& p = m_people[i];
        if (p.stopKey != 0 || p.scene != 0 || p.marker != 0 || p.boardCar != 0 || p.boarding || p.gone) {
            continue;
        }
        ++free;
        const float eye = glm::length(glm::vec3(p.pos.x, p.y, p.pos.y) - m_eye);
        if (p.unseen > 0.5f || eye > 60.0f) {
            order.emplace_back(p.age + eye, i);
        }
    }
    const int over = free - (target + kExtraPeople);
    if (over <= 0) {
        return;
    }
    std::sort(order.begin(), order.end(), std::greater<>());
    for (size_t k = 0; k < order.size() && static_cast<int>(k) < over; ++k) {
        m_people[order[k].second].gone = true;
    }
}

void People::update(float dt, float hour, const std::vector<VehicleView>& cars, const std::vector<glm::vec3>& spots) {
    m_hour = hour;
    dt = std::min(dt, 0.1f);
    if (m_outfits.empty()) {
        return;
    }
    if (m_showcase) { // Ausstellung: nur Bewegungen laufen weiter, Tätigkeiten bleiben
        for (Person& p : m_people) {
            p.gesture += dt;
            p.phase = std::fmod(p.phase + p.curSpeed * dt / (2.0f * 0.72f * p.scale * p.stride), 1.0f);
            p.comp.phase = std::fmod(p.comp.phase + p.comp.curSpeed * dt / (0.9f * p.comp.scale), 1.0f);
        }
        return;
    }
    // Zebrastreifen belegt: jemand wartet davor, geht darüber oder ist gleich dort
    // Wer schon darauf ist, hält die Autos immer an; Wartende nur, solange der Streifen nicht schon lange
    // belegt ist (sonst kämen die Autos bei viel Andrang nie weiter): dann erst die Autos durchlassen.
    m_zebraHeld.resize(m_zebraBusy.size(), 0.0f);
    m_zebraFree.resize(m_zebraBusy.size(), 0.0f);
    std::fill(m_zebraBusy.begin(), m_zebraBusy.end(), uint8_t(0));
    for (const Person& p : m_people) {
        if (p.activity != Activity::Walk && p.activity != Activity::WaitCross) {
            continue;
        }
        for (size_t k = p.pathIndex > 0 ? p.pathIndex - 1 : 0; k < std::min(p.pathZebra.size(), p.pathIndex + 2); ++k) {
            const int z = p.pathZebra[k];
            if (z < 0 || z >= static_cast<int>(m_zebraBusy.size())) {
                continue;
            }
            const bool onIt = p.activity == Activity::Walk && k <= p.pathIndex && p.pathIndex < p.pathCross.size() &&
                              (p.pathCross[p.pathIndex] || (p.pathIndex > 0 && p.pathCross[p.pathIndex - 1]));
            const bool waiting = p.activity == Activity::WaitCross || glm::length(p.path[k] - p.pos) < 3.0f;
            if (onIt || (waiting && m_zebraHeld[static_cast<size_t>(z)] < kZebraMaxHold)) {
                m_zebraBusy[static_cast<size_t>(z)] = 1;
            }
        }
    }
    for (size_t z = 0; z < m_zebraBusy.size(); ++z) {
        if (m_zebraBusy[z]) {
            m_zebraHeld[z] += dt;
            m_zebraFree[z] = 0.0f;
        } else {
            m_zebraFree[z] += dt;
            if (m_zebraFree[z] > 5.0f) {
                m_zebraHeld[z] = 0.0f; // Autos sind durch: wieder Vorrang für Fußgänger
            }
        }
    }
    // Menge anpassen: neue kommen aus Türen (ungesehen), zu viele gehen nach Hause
    const int target = targetCount();
    static float spawnTimer = 0.0f;
    spawnTimer -= dt;
    int walkers = 0; // Fahrgäste kommen zusätzlich
    for (const Person& p : m_people) {
        walkers += p.stopKey == 0 ? 1 : 0;
    }
    if (walkers < target && spawnTimer <= 0.0f) {
        spawn(m_hasViewer);
        spawnTimer = 0.15f;
    }
    updateScenes(dt);
    updateRides(dt, cars);
    const glm::vec2 center(m_target.x, m_target.z);
    int surplus = walkers - target;
    limitCrowd(target);
    buildCells();
    for (Person& p : m_people) {
        p.age += dt;
        if (p.gone) {
            continue;
        }
        p.leaving = p.leaving || p.age > kStayTime;
        const glm::vec3 wp(p.pos.x, p.y + 1.0f, p.pos.y);
        const bool seen = visible(wp, 1.0f);
        p.unseen = seen ? 0.0f : p.unseen + dt;
        // weit weg und ungesehen: verschwinden
        if (glm::length(p.pos - center) > kActiveRadius * 1.3f && p.unseen > 2.0f) {
            p.gone = true;
            continue;
        }
        if (surplus > 0 && p.activity == Activity::Walk && !p.goalEnter && p.boardCar == 0 && p.stopKey == 0 && p.scene == 0 &&
            p.marker == 0 && p.unseen > 3.0f) {
            p.gone = true;
            --surplus;
            continue;
        }
        stepPerson(p, dt, cars, spots);
        if (p.companion != 0 && !p.gone) {
            updateCompanion(p, dt);
        }
    }
    for (const Person& p : m_people) {
        if (p.gone && p.boardCar != 0) {
            m_boarded.push_back(p.boardCar);
        }
    }
    std::erase_if(m_people, [](const Person& p) { return p.gone; });

    // Niemand steckt im anderen: zu nahe Paare auseinanderschieben (Gehende geben nach, Stehende kaum)
    {
        auto pinned = [](const Person& q) {
            return q.lying > 0.05f || q.activity == Activity::Hug || q.boarding || q.activity == Activity::Fallen ||
                   q.activity == Activity::Sled;
        };
        buildCells();
        for (size_t i = 0; i < m_people.size(); ++i) {
            Person& a = m_people[i];
            eachNear(a.pos, [&](size_t j) {
                if (j <= i) {
                    return;
                }
                Person& b = m_people[j];
                // Liegt einer: Abstand zum Körper (Strecke Füße -> Kopf), nicht nur zu den Füßen
                auto bodyPoint = [](const Person& lyingP, glm::vec2 q) {
                    if (lyingP.lying <= 0.2f) {
                        return lyingP.pos;
                    }
                    const glm::vec2 s0 = lyingP.pos, s1 = lyingP.pos - dirOf(lyingP.heading) * (1.65f * lyingP.scale * lyingP.lying);
                    const glm::vec2 ab = s1 - s0;
                    const float u = std::clamp(glm::dot(q - s0, ab) / std::max(1e-4f, glm::dot(ab, ab)), 0.0f, 1.0f);
                    return s0 + ab * u;
                };
                const glm::vec2 pa = bodyPoint(a, b.pos), pb = bodyPoint(b, a.pos);
                glm::vec2 d = pb - pa;
                const float dl = glm::length(d);
                const float minD = (a.lying > 0.2f || b.lying > 0.2f) ? 0.5f : ((a.child || b.child) ? 0.45f : 0.55f);
                if (dl >= minD || (a.activity == Activity::Hug && b.activity == Activity::Hug)) {
                    return;
                }
                d = dl > 1e-4f ? d / dl : glm::vec2(1.0f, 0.0f);
                const float wa = pinned(a) ? 0.0f : (a.activity == Activity::Walk ? 1.0f : 0.25f);
                const float wb = pinned(b) ? 0.0f : (b.activity == Activity::Walk ? 1.0f : 0.25f);
                // zwei Gehende, die sich festgefahren haben: kurz eng aneinander vorbei statt ewig schieben
                if (a.activity == Activity::Walk && b.activity == Activity::Walk && a.stuckT > 1.5f && b.stuckT > 1.5f &&
                    dl > minD * 0.6f) {
                    return;
                }
                if (wa + wb <= 0.0f) {
                    return;
                }
                const float move = std::min(minD - dl, 2.0f * dt) / (wa + wb);
                a.pos -= d * move * wa;
                b.pos += d * move * wb;
                keepOnPath(a);
                keepOnPath(b);
            });
        }
    }

    dodgePlayerCar(dt);

    // Plaudern: zwei, die sich begegnen, bleiben manchmal stehen
    if (m_people.size() > 1) {
        static float chatTimer = 0.0f;
        chatTimer -= dt;
        if (chatTimer <= 0.0f) {
            chatTimer = 1.0f;
            // Nicht auf oder direkt an einem Zebrastreifen stehen bleiben
            auto nearCrossing = [](const Person& q) {
                const size_t i = q.pathIndex;
                return (i < q.pathCross.size() && q.pathCross[i]) || (i > 0 && i - 1 < q.pathCross.size() && q.pathCross[i - 1]) ||
                       (i + 1 < q.pathCross.size() && q.pathCross[i + 1]);
            };
            size_t chatting = 0;
            for (const Person& q : m_people) {
                chatting += q.activity == Activity::Chat ? 1u : 0u;
            }
            const size_t maxChat = m_people.size() / 8; // höchstens etwa jeder Achte plaudert
            for (size_t i = 0; i < m_people.size() && chatting + 2 <= maxChat; ++i) {
                Person& a = m_people[i];
                if (a.activity != Activity::Walk || a.child || a.age < 5.0f || nearCrossing(a) || a.stopKey || a.scene || a.marker || a.run) {
                    continue;
                }
                for (size_t j = i + 1; j < m_people.size(); ++j) {
                    Person& b = m_people[j];
                    if (b.activity != Activity::Walk || b.child || b.age < 5.0f || nearCrossing(b) || b.stopKey || b.scene || b.marker || b.run) {
                        continue;
                    }
                    const float d = glm::length(a.pos - b.pos);
                    if (d > 1.2f && d < 2.6f && rnd(0.0f, 1.0f) < 0.015f) {
                        const int g = m_nextGroup++;
                        const glm::vec2 mid = 0.5f * (a.pos + b.pos);
                        const float t = rnd(8.0f, 25.0f);
                        for (Person* q : {&a, &b}) {
                            q->activity = Activity::Chat;
                            q->group = g;
                            q->timer = t;
                            q->heading = headingOf(mid - q->pos);
                            q->path.clear();
                        }
                        a.lookAt = glm::vec3(b.pos.x, b.y + 1.55f * b.scale, b.pos.y);
                        b.lookAt = glm::vec3(a.pos.x, a.y + 1.55f * a.scale, a.pos.y);
                        a.hasLook = b.hasLook = true;
                        chatting += 2;
                        break;
                    }
                }
            }
        }
    }
}

void People::stepPerson(Person& p, float dt, const std::vector<VehicleView>& cars, const std::vector<glm::vec3>& spots) {
    p.gesture += dt;
    float wantSpeed = 0.0f;
    float wantHeading = p.heading;

    // Gaffer: bei einem Einsatz in der Nähe stehen bleiben und hinschauen
    if (!spots.empty() && (p.activity == Activity::Walk || p.activity == Activity::Idle) && !p.goalEnter && p.boardCar == 0 && p.stopKey == 0 &&
        p.scene == 0 && p.marker == 0) {
        for (const glm::vec3& s : spots) {
            const float d = glm::length(glm::vec2(s.x, s.z) - p.pos);
            if (d < 30.0f && d > 9.0f && hashf(p.seed + static_cast<uint32_t>(s.x * 3.0f)) < 0.5f) {
                p.activity = Activity::Watch;
                p.timer = rnd(15.0f, 40.0f);
                p.lookAt = s + glm::vec3(0.0f, 2.0f, 0.0f);
                p.hasLook = true;
                p.path.clear();
                break;
            }
        }
    }

    switch (p.activity) {
    case Activity::Walk: {
        if (p.pathIndex >= p.path.size()) {
            // angekommen
            if (p.vanishAtEnd) { // Dieb: um die Ecke verschwunden
                p.gone = true;
                return;
            }
            if (p.boardCar != 0) { // an der Autotür: Tür auf, geduckt hinein, Tür zu
                p.activity = Activity::Car;
                p.carExit = false;
                p.carT = 0.0f;
                p.boarding = true;
                p.hasLook = false;
                p.path.clear();
                break;
            }
            if (p.stopKey != 0) { // an der Haltestelle
                p.activity = Activity::Ride;
                p.rideStage = 1;
                p.path.clear();
                break;
            }
            if (p.goalPlace >= 0) {
                const Place& pl = m_places[static_cast<size_t>(p.goalPlace)];
                if (p.goalEnter) {
                    p.gone = true; // ins Haus
                    return;
                }
                if (pl.kind == PlaceKind::Shop) {
                    p.activity = Activity::Window;
                    p.timer = rnd(4.0f, 14.0f);
                    p.heading = headingOf(pl.facing);
                    p.lookAt = pl.look;
                    p.hasLook = true;
                    break;
                }
            }
            p.activity = Activity::Idle;
            p.timer = rnd(1.5f, 6.0f);
            break;
        }
        const glm::vec2 target = p.path[p.pathIndex];
        glm::vec2 to = target - p.pos;
        const float dist = glm::length(to);
        // Überweg: vor dem Betreten der Fahrbahn nach Autos schauen
        if (p.pathIndex > 0 && p.waitCrossAt != static_cast<int>(p.pathIndex) && p.pathIndex < p.pathCross.size()) {
            const bool nextIsCrossing = p.pathCross[p.pathIndex] && !p.pathCross[p.pathIndex - 1];
            if (nextIsCrossing && dist < 1.8f) {
                p.activity = Activity::WaitCross;
                p.waitCrossAt = static_cast<int>(p.pathIndex);
                p.timer = rnd(1.2f, 2.5f);
                break;
            }
        }
        // Ziel-Tür: wer davorsteht, ist angekommen (sonst schiebt der Mindestabstand ihn ewig weg)
        const bool lastPoint = p.pathIndex + 1 >= p.path.size();
        if (dist < 0.35f || (lastPoint && p.goalEnter && dist < 1.0f)) {
            ++p.pathIndex;
            break;
        }
        to /= dist;
        wantHeading = headingOf(to);
        wantSpeed = p.run ? (p.child ? 2.8f : 3.2f) : p.speed;
        if (p.lying > 0.05f) {
            wantSpeed = 0.0f; // steht erst wieder auf
        }
        // Rechts gehen: leicht nach rechts versetzt, so weichen sich Entgegenkommende aus
        glm::vec2 side(to.y, -to.x);
        // Ausweichen: früh zur Seite gehen statt ineinander zu laufen. Wer steht, ist ein Hindernis
        // mit mehr Abstand; Entgegenkommende gehen beide nach rechts; hinter Langsameren her bremsen.
        glm::vec2 avoid(0.0f);
        eachNear(p.pos, [&](size_t oi) {
            const Person& o = m_people[oi];
            if (&o == &p || o.gone) {
                return;
            }
            glm::vec2 op = o.pos;
            if (o.lying > 0.2f) { // liegt: nächster Punkt auf dem Körper (Füße -> Kopf nach hinten)
                const glm::vec2 a = o.pos, b = o.pos - dirOf(o.heading) * (1.65f * o.scale * o.lying);
                const glm::vec2 ab = b - a;
                const float u = std::clamp(glm::dot(p.pos - a, ab) / std::max(1e-4f, glm::dot(ab, ab)), 0.0f, 1.0f);
                op = a + ab * u;
            }
            const glm::vec2 d = op - p.pos;
            const float dl = glm::length(d);
            const bool standing = o.activity != Activity::Walk || o.curSpeed < 0.3f;
            const float range = standing ? 2.4f : 2.8f;
            if (dl > range || dl < 1e-3f) {
                return;
            }
            const float ahead = glm::dot(d, to);
            const float lat = glm::dot(d, side); // > 0: der andere ist rechts von mir
            if (ahead < -0.1f) {
                return; // hinter mir
            }
            const float clear = standing ? (o.activity == Activity::Shovel ? 1.4f : 0.95f) : 0.8f;
            if (std::abs(lat) > clear + 0.3f) {
                return; // läuft eh vorbei
            }
            const float w = (range - dl) / range;
            const glm::vec2 oDir(std::sin(o.heading), std::cos(o.heading));
            const bool oncoming = !standing && glm::dot(oDir, to) < -0.3f;
            float push; // Richtung entlang side: + nach rechts, - nach links
            if (oncoming) {
                push = 1.0f; // beide rechts halten
            } else {
                push = lat > 0.0f ? -1.0f : 1.0f; // auf die freie Seite
            }
            avoid += side * push * w * 1.6f * (clear + 0.3f - std::abs(lat));
            // Direkt vor mir: langsamer, nicht hineinlaufen (wer schon festsitzt, drängelt sich vorbei)
            if (std::abs(lat) < 0.6f && ahead > 0.0f && p.stuckT < 1.5f) {
                if (!standing && !oncoming && o.curSpeed < p.curSpeed) {
                    wantSpeed = std::min(wantSpeed, std::max(o.curSpeed, (dl - 0.7f) * 1.2f));
                } else if (dl < 1.0f) {
                    wantSpeed *= std::clamp((dl - 0.45f) / 0.55f, 0.15f, 1.0f);
                }
            }
        });
        // Spieler zu Fuß (Ego-Modus): wie ein Hindernis, dem man früh ausweicht; kommt er entgegen, rechts halten
        if (m_player) {
            const glm::vec2 d = *m_player - p.pos;
            const float dl = glm::length(d);
            const bool standing = glm::length(m_playerVel) < 0.3f;
            const float range = 3.0f;
            const float ahead = glm::dot(d, to);
            const float lat = glm::dot(d, side);
            const float clear = 0.9f;
            if (dl < range && dl > 1e-3f && ahead > -0.1f && std::abs(lat) < clear + 0.3f) {
                const float w = (range - dl) / range;
                const bool oncoming = !standing && glm::dot(glm::normalize(m_playerVel), to) < -0.3f;
                const float push = oncoming ? 1.0f : (lat > 0.0f ? -1.0f : 1.0f);
                avoid += side * push * w * 2.0f * (clear + 0.3f - std::abs(lat));
                if (std::abs(lat) < 0.55f && dl < 1.1f && p.stuckT < 2.5f) {
                    wantSpeed *= std::clamp((dl - 0.5f) / 0.6f, 0.1f, 1.0f);
                }
            }
        }
        if (glm::length(avoid) > 1.2f) {
            avoid = glm::normalize(avoid) * 1.2f;
        }
        glm::vec2 moveDir = glm::normalize(to + avoid);
        p.curSpeed += (wantSpeed - p.curSpeed) * std::min(1.0f, dt * 3.0f);
        p.pos += moveDir * p.curSpeed * dt;
        keepOnPath(p);
        // kein Durchkommen (z. B. liegt jemand quer auf dem Gehweg): nach einer Weile umkehren
        p.stuckT = p.curSpeed < 0.15f ? p.stuckT + dt : 0.0f;
        if (p.stuckT > 6.0f && p.scene == 0 && p.marker == 0 && p.boardCar == 0) {
            p.stuckT = 0.0f;
            newErrand(p);
            break;
        }
        // Höhe entlang des Wegs
        followGround(p, dt);
        // Ab und zu nach einem Auto schauen, das vorbeifährt
        glm::vec3 car;
        if (!p.hasLook && hashf(p.seed + static_cast<uint32_t>(p.age * 0.5f)) < 0.3f &&
            carNear(p.pos, p.pos + to * 2.0f, cars, &car) && glm::length(glm::vec2(car.x, car.z) - p.pos) < 14.0f) {
            p.lookAt = car + glm::vec3(0.0f, 1.0f, 0.0f);
            p.lookBlend = 0.0f;
        }
        break;
    }
    case Activity::WaitCross: {
        // links/rechts schauen, warten bis frei
        p.curSpeed *= std::max(0.0f, 1.0f - dt * 5.0f);
        p.timer -= dt;
        const glm::vec2 a = p.pos;
        const glm::vec2 b = p.pathIndex + 1 < p.path.size() ? p.path[p.pathIndex + 1] : p.path[p.pathIndex];
        const glm::vec2 across = glm::normalize(b - a + glm::vec2(1e-5f, 0.0f));
        const glm::vec2 along(across.y, -across.x);
        const float swing = std::sin(p.gesture * 1.8f);
        const glm::vec2 lookP = a + along * (swing > 0 ? 12.0f : -12.0f) + across * 3.0f;
        p.lookAt = glm::vec3(lookP.x, p.y + 1.0f, lookP.y);
        p.hasLook = true;
        wantHeading = headingOf(across);
        bool held = false; // Streifen lange belegt: erst die Autos durchlassen
        if (p.pathIndex < p.pathZebra.size()) {
            const int z = p.pathZebra[p.pathIndex];
            held = z >= 0 && z < static_cast<int>(m_zebraHeld.size()) && m_zebraHeld[static_cast<size_t>(z)] >= kZebraMaxHold;
        }
        if (p.timer <= 0.0f && !held && !carNear(a, b, cars, nullptr, true)) {
            p.activity = Activity::Walk;
            p.hasLook = false;
        } else if (p.timer < -25.0f) { // zu viel Verkehr: anderswo hin
            newErrand(p);
        }
        break;
    }
    case Activity::Car: {
        // Zeiten passend zu carDoorOpen: Tür geht auf, dann geduckt heraus bzw. hinein, Tür geht zu
        p.carT += dt;
        const glm::vec2 inside = p.carSpot - p.carSide * 0.85f;
        const glm::vec2 outside = p.carSpot + p.carSide * 0.05f;
        float u = p.carExit ? std::clamp((p.carT - 0.55f) / 1.15f, 0.0f, 1.0f)
                            : 1.0f - std::clamp((p.carT - 0.6f) / 1.0f, 0.0f, 1.0f);
        if (!p.carExit && p.carT < 0.6f) { // erst noch an die Öffnung treten
            const glm::vec2 to = outside - p.pos;
            const float d = glm::length(to);
            if (d > 0.02f) {
                p.pos += to * std::min(1.0f, dt * 3.0f);
            }
            u = 1.0f;
        } else {
            const glm::vec2 np = inside + (outside - inside) * smooth01(u);
            p.curSpeed = std::min(1.2f, glm::length(np - p.pos) / std::max(dt, 1e-4f));
            p.pos = np;
        }
        p.hidden = u < 0.1f;
        p.duck = 1.0f - smooth01((u - 0.45f) / 0.5f);
        const float face = headingOf(p.carExit ? p.carSide : -p.carSide);
        p.heading = wrapAngle(p.heading + std::clamp(wrapAngle(face - p.heading), -6.0f * dt, 6.0f * dt));
        {
            const glm::vec2 fw = dirOf(p.heading);
            const glm::vec2 rw(-fw.y, fw.x);
            p.carHandRight = glm::dot(p.carFwd, rw) > 0.0f; // Tür (vorn am Wagen) auf dieser Seite
        }
        if (p.carExit && p.carT > 2.7f) {
            p.activity = Activity::Idle;
            p.boarding = false;
            p.hidden = false;
            p.duck = 0.0f;
            p.timer = rnd(0.3f, 1.2f);
        } else if (!p.carExit && p.carT > 2.45f) {
            p.gone = true; // eingestiegen, Tür zu (das Auto fährt los, siehe takeBoarded)
            ++m_boardCount;
            return;
        }
        break;
    }
    case Activity::Ride:
        stepRide(p, dt);
        if (p.gone) {
            return;
        }
        break;
    case Activity::Sled:
        break; // das Ereignis Rodeln bewegt die Kinder
    case Activity::Window:
    case Activity::Chat:
    case Activity::Watch:
    case Activity::Fallen:
    case Activity::Kneel:
    case Activity::Hug:
    case Activity::Sing:
    case Activity::Idle: {
        p.timer -= dt;
        p.curSpeed *= std::max(0.0f, 1.0f - dt * 5.0f);
        if (p.activity == Activity::Window && p.goalPlace >= 0) {
            // Blick wandert über das Schaufenster
            const Place& pl = m_places[static_cast<size_t>(p.goalPlace)];
            const glm::vec2 t(pl.facing.y, -pl.facing.x);
            const float s = std::sin(p.gesture * 0.4f + static_cast<float>(p.seed % 7u)) * 0.9f;
            p.lookAt = pl.look + glm::vec3(t.x * s, -0.2f + 0.2f * std::sin(p.gesture * 0.7f), t.y * s);
        }
        if (p.activity == Activity::Watch) {
            glm::vec3 car;
            if (carNear(p.pos - glm::vec2(20.0f, 0.0f), p.pos + glm::vec2(20.0f, 0.0f), cars, &car) ||
                carNear(p.pos - glm::vec2(0.0f, 20.0f), p.pos + glm::vec2(0.0f, 20.0f), cars, &car)) {
                if (spots.empty() && p.scene == 0 && p.marker == 0) {
                    p.lookAt = car + glm::vec3(0.0f, 0.8f, 0.0f);
                }
            }
            const glm::vec2 l(p.lookAt.x - p.pos.x, p.lookAt.z - p.pos.y);
            if (glm::length(l) > 0.5f) {
                const float lh = headingOf(l);
                if (std::abs(wrapAngle(lh - p.heading)) > 1.2f) {
                    wantHeading = lh; // Körper dreht mit, wenn der Kopf nicht reicht
                }
            }
        }
        if (p.activity == Activity::Idle && !p.hasLook && hashf(p.seed + static_cast<uint32_t>(p.age)) < 0.4f) {
            // Idle: umschauen
            const float a = p.heading + std::sin(p.gesture * 0.3f) * 1.2f;
            p.lookAt = glm::vec3(p.pos.x + std::sin(a) * 8.0f, p.y + 1.6f, p.pos.y + std::cos(a) * 8.0f);
        }
        if (p.timer <= 0.0f) {
            if (p.boarding) {
                p.gone = true; // eingestiegen (das Auto fährt los, siehe takeBoarded)
                ++m_boardCount;
                return;
            }
            if (p.activity == Activity::Window && p.goalPlace >= 0 && rnd(0.0f, 1.0f) < 0.35f) {
                p.gone = true; // in den Laden
                return;
            }
            // Ab und zu am Bordstein stehen bleiben und dem Verkehr zuschauen
            if (p.activity != Activity::Watch && p.boardCar == 0 && p.scene == 0 && p.marker == 0 && rnd(0.0f, 1.0f) < 0.12f) {
                const uint32_t n = nearestNode(p.pos, 4.0f);
                if (n != UINT32_MAX && glm::length(m_nodes[n].road) > 0.5f) {
                    p.activity = Activity::Watch;
                    p.timer = rnd(5.0f, 12.0f);
                    p.heading = headingOf(m_nodes[n].road);
                    p.lookAt = glm::vec3(p.pos.x + m_nodes[n].road.x * 6.0f, p.y + 0.8f, p.pos.y + m_nodes[n].road.y * 6.0f);
                    p.hasLook = true;
                    break;
                }
            }
            newErrand(p);
        }
        break;
    }
    case Activity::Shovel:
    case Activity::Snowball: {
        p.timer -= dt;
        p.curSpeed = 0.0f;
        if (p.activity == Activity::Snowball) {
            // Schneeballschlacht: Wurf melden, wenn die Hand nach vorn schnellt
            if (p.scene != 0) {
                const float c1 = std::fmod(p.gesture / 4.0f, 1.0f);
                const float c0 = std::fmod((p.gesture - dt) / 4.0f, 1.0f);
                if (c0 < 0.86f && c1 >= 0.86f) {
                    m_throws.push_back(p.id);
                }
            }
            // Kinder drehen sich ab und zu zum Werfen um
            if (p.scene == 0 && std::fmod(p.gesture, 6.0f) < dt) {
                wantHeading = p.heading + rnd(-1.5f, 1.5f);
            }
        }
        if (p.timer <= 0.0f) {
            newErrand(p);
        }
        break;
    }
    }

    // Körper dreht sich weich zur Wunschrichtung
    if (p.activity == Activity::Walk || p.activity == Activity::WaitCross || p.activity == Activity::Watch ||
        p.activity == Activity::Snowball) {
        const float dh = wrapAngle(wantHeading - p.heading);
        const float maxTurn = 4.0f * dt;
        p.heading = wrapAngle(p.heading + std::clamp(dh, -maxTurn, maxTurn));
    }
    // Gehen <-> Stehen weich überblenden, Schrittzyklus passend zum Tempo
    const float moving = std::clamp(p.curSpeed / 0.6f, 0.0f, 1.0f);
    p.blendWalk += (moving - p.blendWalk) * std::min(1.0f, dt * 6.0f);
    // Hinfallen geht schnell, Aufstehen dauert
    if (p.activity == Activity::Fallen) {
        // erst rutscht der Fuß weg und die Arme rudern (0,35 s), dann kippt der Körper immer schneller nach hinten
        p.fallT += dt;
        if (p.fallT > 0.35f) {
            p.lying = std::min(1.0f, p.lying + dt * (0.7f + 4.5f * p.lying));
        }
    } else if (p.lying > 0.0f) {
        p.lying = std::max(0.0f, p.lying - dt * 0.7f);
    }
    if (p.activity != Activity::Fallen) {
        p.fallT = 0.0f;
    }
    // Länge eines Schritts (halber Zyklus): wächst mit dem Tempo, passt zum Beinschwung in posePerson (kein Gleiten)
    const float stepLen = p.scale * p.stride * (0.42f + 0.24f * std::min(p.curSpeed, 1.6f)) * (p.run ? 1.35f : 1.0f);
    p.phase = std::fmod(p.phase + p.curSpeed * dt / (2.0f * stepLen), 1.0f);
    // Blick weich nachführen
    p.lookBlend += ((p.hasLook || p.activity == Activity::Walk ? 1.0f : 0.0f) - p.lookBlend) * std::min(1.0f, dt * 3.0f);
}

void People::showcase(glm::vec2 at) {
    m_people.clear();
    if (m_outfits.empty()) {
        return;
    }
    const Activity acts[] = {Activity::Idle,  Activity::Walk,     Activity::Window, Activity::Chat,
                             Activity::Watch, Activity::WaitCross, Activity::Shovel, Activity::Snowball};
    int k = 0;
    for (size_t o = 0; o < m_outfits.size(); ++o) {
        for (int a = 0; a < 8; ++a, ++k) {
            Person p;
            p.id = m_nextId++;
            p.seed = hash32(p.id);
            p.body = static_cast<int>(o);
            p.meshes = m_outfits[o].meshes;
            {
                const Extras ex = extrasFor(m_outfits[o].tag);
                const std::vector<int>& heads = a % 2 == 0 ? ex.hats : ex.hairs;
                if (!heads.empty()) {
                    p.meshes.push_back(heads[static_cast<size_t>(a / 2) % heads.size()]);
                }
                p.bagMesh = ex.bag;
                p.shovelMesh = ex.shovel;
            }
            p.palette = m_palettes.empty() ? 0 : m_palettes[static_cast<size_t>(k) % m_palettes.size()];
            p.pos = at + glm::vec2(static_cast<float>(a) * 1.6f, static_cast<float>(o) * 2.2f);
            p.y = groundY(p.pos);
            p.heading = kPi; // zur Kamera (die von -z schaut)
            p.activity = acts[a];
            p.child = acts[a] == Activity::Snowball;
            p.scale = p.child ? 0.65f : 1.0f;
            p.timer = 1e9f;
            p.speed = 1.3f;
            p.curSpeed = acts[a] == Activity::Walk ? 1.3f : 0.0f;
            p.blendWalk = acts[a] == Activity::Walk ? 1.0f : 0.0f;
            p.hasLook = acts[a] != Activity::Walk;
            p.lookAt = glm::vec3(p.pos.x + 3.0f, p.y + 1.5f, p.pos.y - 4.0f);
            p.lookBlend = p.hasLook ? 1.0f : 0.0f;
            p.phase = 0.15f * static_cast<float>(a);
            p.carry = a == 1 && o % 2 == 0;
            p.gesture = static_cast<float>(a) * 0.7f;
            m_people.push_back(p);
        }
    }
    // letzte Reihe: Hund (steht / geht), Schlitten mit Kind, Kind zieht Schlitten
    if (m_dog.mesh >= 0 || m_sled.mesh >= 0) {
        const float row = static_cast<float>(m_outfits.size()) * 2.2f + 1.5f;
        for (int a = 0; a < 4; ++a) {
            const int comp = a < 2 ? 1 : 2;
            if ((comp == 1 && m_dog.mesh < 0) || (comp == 2 && m_sled.mesh < 0)) {
                continue;
            }
            Person p = makePerson(at + glm::vec2(static_cast<float>(a) * 3.2f, row), 0.0f, kPi, a == 3 ? 1.0f : 0.0f);
            p.y = groundY(p.pos);
            p.activity = a == 1 ? Activity::Walk : Activity::Idle;
            p.timer = 1e9f;
            p.curSpeed = a == 1 ? 1.3f : 0.0f;
            p.blendWalk = a == 1 ? 1.0f : 0.0f;
            p.carry = false;
            p.companion = comp;
            Person::Companion& c = p.comp;
            c.scale = comp == 1 ? 1.0f : (p.child ? 0.85f : 1.0f);
            c.palette = m_palettes.empty() ? 0 : m_palettes[static_cast<size_t>(a + 3) % m_palettes.size()];
            c.heading = p.heading;
            c.y = p.y;
            const glm::vec2 fw = dirOf(p.heading);
            if (comp == 1) {
                c.pos = p.pos + fw * 1.2f + glm::vec2(-fw.y, fw.x) * 0.3f;
                c.curSpeed = a == 1 ? 1.3f : 0.0f;
                c.sniff = a == 0 ? 1.0f : 0.0f;
            } else {
                c.pos = p.pos - fw * 1.9f;
                c.rider = a == 2;
                if (c.rider) {
                    c.riderBody = 0;
                    c.riderSeed = hash32(p.seed + 977u);
                    c.riderMeshes = dress(c.riderBody, c.riderSeed, true);
                    c.riderPalette = m_palettes.empty() ? 0 : m_palettes[static_cast<size_t>(a) % m_palettes.size()];
                    c.riderScale = 0.56f;
                }
            }
            m_people.push_back(p);
            if (comp == 2) {
                updateCompanion(m_people.back(), 0.1f); // Schnur straff ziehen
            }
        }
    }
    m_fixedCount = static_cast<int>(m_people.size());
    m_showcase = true;
}

// ===========================================================================
// Bewegungen (Knochen)
// ===========================================================================
void People::posePerson(const Person& p, std::vector<glm::vec4>& bones) const {
    const Outfit& outfit = m_outfits[static_cast<size_t>(p.body)];
    const HumanRig& rig = m_rigs[static_cast<size_t>(outfit.skeleton)];
    const Skeleton& sk = *rig.skel;
    Pose pose;
    pose.rot.assign(sk.joints.size(), glm::quat(1, 0, 0, 0));
    const glm::vec3 R = rig.right, U = rig.up, F = rig.forward;
    auto J = [&](Bone b) { return rig[b]; };
    auto set = [&](Bone b, glm::quat q) {
        if (J(b) >= 0) {
            pose.rot[static_cast<size_t>(J(b))] = q * pose.rot[static_cast<size_t>(J(b))];
        }
    };
    // Aufsummierte Drehung bis einschließlich Gelenk j (siehe composePose: acc = acc(Eltern) * rot)
    auto acc = [&](int j) {
        glm::quat a(1, 0, 0, 0);
        std::vector<int> chain;
        for (int k = j; k >= 0; k = sk.joints[static_cast<size_t>(k)].parent) {
            chain.push_back(k);
        }
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            a = a * pose.rot[static_cast<size_t>(*it)];
        }
        return a;
    };
    // Glied b so drehen, dass es in Richtung d (Modellraum) zeigt
    auto aim = [&](Bone b, glm::vec3 d) {
        const int j = J(b);
        if (j < 0) {
            return;
        }
        const int parent = sk.joints[static_cast<size_t>(j)].parent;
        const glm::quat P = parent >= 0 ? acc(parent) : glm::quat(1, 0, 0, 0);
        const glm::vec3 local = glm::inverse(P) * glm::normalize(d);
        pose.rot[static_cast<size_t>(j)] = rotationBetween(rig.restDir[static_cast<int>(b)], local);
    };
    auto pitch = [&](float deg) { return axisAngle(R, deg); }; // + = Glied nach vorn / Kopf hoch / Oberkörper zurück
    auto yaw = [&](float deg) { return axisAngle(U, deg); };   // + = nach links
    auto roll = [&](float deg) { return axisAngle(F, deg); };

    const float t = p.gesture;
    const float w = smooth01(p.blendWalk);
    // Beinschwung so groß, dass der Fuß genau eine Schrittlänge zurücklegt (wie in stepPerson)
    const float stepLen = p.scale * p.stride * (0.42f + 0.24f * std::min(p.curSpeed, 1.6f)) * (p.run ? 1.35f : 1.0f);
    const float swingDeg =
        glm::degrees(std::asin(std::clamp(stepLen / (2.0f * rig.legLength * p.scale), 0.0f, 0.7f))) * w;
    const float amp = std::clamp(swingDeg / 24.0f, 0.0f, 1.6f); // 1 = normales Gehen
    const float ph = p.phase * 2.0f * kPi;
    const float s = std::sin(ph), c = std::cos(ph);
    const float breathe = std::sin(t * 1.7f + static_cast<float>(p.seed % 13u));

    // --- Beine und Becken ---------------------------------------------------
    float thighL = swingDeg * s + 3.0f * amp, thighR = -swingDeg * s + 3.0f * amp;
    float kneeL = 4.0f + 52.0f * std::pow(std::max(0.0f, c), 1.3f) * amp;
    float kneeR = 4.0f + 52.0f * std::pow(std::max(0.0f, -c), 1.3f) * amp;
    // Standbein bei Bodenkontakt leicht gebeugt
    kneeL += 8.0f * std::max(0.0f, s) * amp;
    kneeR += 8.0f * std::max(0.0f, -s) * amp;
    float hipDrop = -0.022f * amp * std::cos(2.0f * ph) - 0.012f * amp;
    glm::vec3 hipShift = R * (0.018f * amp * s);
    // Stehen: Gewicht verlagern
    const float shift = std::sin(t * 0.35f + static_cast<float>(p.seed % 31u)) * (1.0f - w);
    hipShift += R * (0.025f * shift);
    float spineLean = -3.0f - 4.0f * amp - 18.0f * p.posture; // nach vorn
    float chestYaw = -7.0f * s * amp;
    float pelvisYaw = 6.0f * s * amp;
    float crouch = 0.0f; // 0..1 Hocke (Kinder heben Schnee auf)
    float armSwingL = -18.0f * s * amp - 4.0f * amp, armSwingR = 18.0f * s * amp - 4.0f * amp;
    float elbowL = 14.0f + 16.0f * amp, elbowR = 14.0f + 16.0f * amp;
    glm::vec3 handTargetL(0.0f), handTargetR(0.0f);
    bool reachL = false, reachR = false;
    glm::vec3 shovelShaft(0.0f), shovelUpper(0.0f); // Schippen: Stiel = rechter Unterarm, direkt gesteuert
    float headPitch = 0.0f, headYaw = 0.0f;

    // Blick: Ziel in Körper-Achsen umrechnen
    if (p.lookBlend > 0.01f && (p.hasLook || p.lookAt != glm::vec3(0.0f))) {
        const glm::vec3 eye(p.pos.x, p.y + 1.6f * p.scale, p.pos.y);
        glm::vec3 d = p.lookAt - eye;
        const glm::vec2 fw = dirOf(p.heading);
        const glm::vec2 rw(-fw.y, fw.x); // rechts in der Welt (heading 0 = +z -> rechts = -x)
        const float fwd = d.x * fw.x + d.z * fw.y;
        const float rgt = d.x * rw.x + d.z * rw.y;
        const float horiz = std::sqrt(fwd * fwd + rgt * rgt);
        if (horiz > 0.2f) {
            headYaw = glm::degrees(std::atan2(-rgt, fwd)); // + = links
            headPitch = glm::degrees(std::atan2(d.y, horiz));
            headYaw = std::clamp(headYaw, -75.0f, 75.0f) * p.lookBlend;
            headPitch = std::clamp(headPitch, -40.0f, 30.0f) * p.lookBlend;
        }
    }

    // Haltung im Stehen (je Person fest): 0 locker, 1 Hände in den Taschen, 2 Hände auf dem Rücken, 3 Hände vor dem Bauch
    const int standStyle = p.child ? (hashf(p.seed + 77u) < 0.6f ? 0 : 1) : static_cast<int>(hashf(p.seed + 77u) * 4.0f) % 4;
    auto standHands = [&](int style) {
        switch (style) {
        case 1:
            reachL = reachR = true;
            handTargetL = -U * 0.47f + F * 0.10f - R * 0.10f; // seitlich an der Hüfte, außen am Mantel
            handTargetR = -U * 0.47f + F * 0.10f + R * 0.10f;
            break;
        case 2:
            reachL = reachR = true;
            handTargetL = -U * 0.46f - F * 0.17f + R * 0.13f;
            handTargetR = -U * 0.44f - F * 0.19f - R * 0.13f;
            break;
        case 3: { // Hände vor dem Bauch zusammen, ab und zu warm reiben (verschränkt ginge durch den Mantel)
            reachL = reachR = true;
            const float rub = smooth01((std::sin(t * 0.45f + static_cast<float>(p.seed % 11u)) - 0.55f) / 0.2f);
            const float slide = 0.03f * std::sin(t * 9.0f) * rub;
            const float lift = 0.10f * rub;
            handTargetL = -U * (0.40f - lift) + F * (0.36f + slide) + R * 0.10f;
            handTargetR = -U * (0.38f - lift) + F * (0.37f - slide) - R * 0.10f;
            break;
        }
        default:
            elbowL = elbowR = 12.0f;
            break;
        }
    };
    // ohne Blickziel ab und zu umschauen
    const float glance = std::sin(t * 0.23f + static_cast<float>(p.seed % 17u)) * std::sin(t * 0.11f + 1.3f);

    switch (p.activity) {
    case Activity::Window:
        spineLean -= 4.0f;
        standHands(standStyle == 3 ? 1 : standStyle); // vorm Schaufenster: Hände in den Taschen
        break;
    case Activity::Chat: {
        // Abwechselnd reden (Hände gestikulieren, Kopf bewegt sich) und zuhören (nicken, Hände ruhig)
        const float turn = std::fmod(t * 0.16f + static_cast<float>(p.seed % 7u) * 0.41f, 1.0f);
        const float talk = smooth01((turn - 0.02f) / 0.08f) * (1.0f - smooth01((turn - 0.5f) / 0.08f));
        if (talk > 0.5f) {
            const float g = std::sin(t * 2.3f + static_cast<float>(p.seed % 5u));
            const float g2 = std::sin(t * 1.7f + 1.0f);
            const float g3 = std::sin(t * 3.7f);
            reachR = true;
            handTargetR = -U * (0.30f - 0.08f * g2) + F * (0.30f + 0.06f * g) - R * (0.02f - 0.07f * g3);
            if ((p.seed & 1u) != 0u) {
                reachL = true;
                handTargetL = -U * (0.34f + 0.05f * g) + F * (0.27f + 0.05f * g2) + R * (0.04f + 0.05f * g3);
            } else {
                elbowL = 18.0f;
            }
            headPitch += 3.0f * std::sin(t * 3.1f);
            headYaw += 6.0f * std::sin(t * 0.9f);
            chestYaw = 4.0f * g2;
        } else {
            standHands(standStyle == 0 ? 1 : standStyle);
            headPitch += 5.0f * std::max(0.0f, std::sin(t * 1.4f)) - 2.0f; // nickt
            spineLean += 2.0f;
        }
        break;
    }
    case Activity::Watch:
        if (p.shock) { // Hände am Kopf
            reachL = reachR = true;
            handTargetL = U * 0.22f + F * 0.16f + R * 0.16f;
            handTargetR = U * 0.22f + F * 0.16f - R * 0.16f;
            headPitch += 3.0f * std::sin(t * 2.0f);
        } else if (p.point || (!p.wave && hashf(p.seed + 9u) < 0.35f)) { // zeigt hin
            reachR = true;
            const glm::vec3 eye(p.pos.x, p.y + 1.4f * p.scale, p.pos.y);
            glm::vec3 d = glm::normalize(p.lookAt - eye);
            const glm::vec2 fw = dirOf(p.heading);
            const glm::vec2 rw(-fw.y, fw.x);
            handTargetR = F * (d.x * fw.x + d.z * fw.y) + R * (d.x * rw.x + d.z * rw.y) + U * d.y;
            handTargetR = handTargetR * 0.7f + U * 0.1f;
        } else {
            standHands(standStyle == 0 ? 3 : standStyle); // zuschauen: oft Hände vor dem Bauch
        }
        break;
    case Activity::WaitCross:
        standHands(standStyle == 3 ? 0 : (standStyle == 2 ? 0 : standStyle));
        break;
    case Activity::Ride:
        if (p.rideStage != 1 || p.curSpeed > 0.2f) {
            break;
        }
        [[fallthrough]];
    case Activity::Idle:
        if (hashf(p.seed + 21u) < 0.3f) { // aufs Handy schauen: beide Hände, Daumen tippen
            reachL = reachR = true;
            handTargetR = -U * 0.30f + F * 0.30f - R * 0.10f + U * 0.01f * std::sin(t * 9.0f);
            handTargetL = -U * 0.32f + F * 0.29f + R * 0.10f;
            headPitch = -30.0f;
            headYaw *= 0.2f;
        } else {
            standHands(standStyle);
            if (!p.hasLook) {
                headYaw += 35.0f * glance;
            }
        }
        break;
    case Activity::Shovel: {
        // Schippen: in die Knie, Blatt nach vorn schieben, mit den Beinen anheben, Oberkörper drehen,
        // Schnee zur Seite werfen, zurück. Rechte Hand oben am Stiel, linke greift weiter unten (siehe Arme).
        const float cyc = std::fmod(t / 3.0f + hashf(p.seed + 5u), 1.0f);
        const float push = smooth01(cyc / 0.12f) * (1.0f - smooth01((cyc - 0.38f) / 0.12f));
        const float lift = smooth01((cyc - 0.38f) / 0.14f) * (1.0f - smooth01((cyc - 0.78f) / 0.12f));
        const float toss = smooth01((cyc - 0.55f) / 0.10f) * (1.0f - smooth01((cyc - 0.72f) / 0.18f));
        const float slide = smooth01(cyc / 0.38f) * push; // Blatt gleitet nach vorn
        spineLean = -14.0f - 20.0f * push + 8.0f * lift;
        chestYaw = 32.0f * toss;
        pelvisYaw = 10.0f * toss;
        // Stiel: beim Schieben steil nach vorn unten (Blatt am Boden), beim Anheben flacher, beim Werfen zur Seite
        glm::vec3 shaft = glm::normalize(F * (0.55f + 0.25f * slide) - U * 0.83f - R * 0.12f);
        shaft = glm::normalize(glm::mix(shaft, glm::normalize(F * 0.85f - U * 0.30f - R * 0.15f), lift));
        shovelShaft = glm::normalize(axisAngle(U, -55.0f * toss) * shaft + U * 0.35f * toss);
        shovelUpper = glm::normalize(-U * 0.85f + F * (0.25f + 0.15f * push) + R * 0.22f + R * 0.25f * toss);
        // Ausfallschritt: linkes Bein vor, Knie beugen beim Schieben
        thighL = 18.0f + 6.0f * push;
        kneeL = 22.0f + 22.0f * push;
        thighR = -8.0f + 10.0f * push;
        kneeR = 10.0f + 26.0f * push;
        hipDrop -= 0.05f * push;
        headPitch = -22.0f + 10.0f * lift;
        headYaw = 15.0f * toss;
        break;
    }
    case Activity::Snowball: {
        // Hocken, Schnee formen, aufstehen, werfen
        const float cyc = std::fmod(t / 4.0f, 1.0f);
        crouch = smooth01(cyc / 0.15f) * (1.0f - smooth01((cyc - 0.45f) / 0.15f));
        const float wind = smooth01((cyc - 0.62f) / 0.12f) * (1.0f - smooth01((cyc - 0.8f) / 0.05f));
        const float thr = smooth01((cyc - 0.8f) / 0.06f) * (1.0f - smooth01((cyc - 0.92f) / 0.08f));
        reachL = reachR = true;
        handTargetL = F * 0.4f - U * 0.55f - R * 0.08f;
        handTargetR = F * 0.4f - U * 0.55f + R * 0.08f;
        if (wind > 0.01f || thr > 0.01f) {
            handTargetR = glm::mix(handTargetR, -F * 0.35f + U * 0.35f + R * 0.25f, wind);
            handTargetR = glm::mix(handTargetR, F * 0.6f + U * 0.25f + R * 0.1f, thr);
            handTargetL = glm::mix(handTargetL, F * 0.45f + U * 0.1f - R * 0.2f, std::max(wind, thr));
            chestYaw = -28.0f * wind + 30.0f * thr;
            pelvisYaw = -8.0f * wind + 10.0f * thr;
            spineLean += 6.0f * wind - 12.0f * thr;
            thighL += 18.0f * std::max(wind, thr); // linkes Bein vor
            kneeL += 10.0f * thr;
            thighR -= 10.0f * thr;
        }
        headPitch = -30.0f * crouch;
        headYaw = 0.0f;
        break;
    }
    case Activity::Walk:
        if (p.carry) { // Tüte in der rechten Hand: Arm hängt ruhiger
            armSwingR *= 0.35f;
            elbowR = 6.0f;
        }
        if (p.run) { // Rennen: weit vorgebeugt, Arme angewinkelt
            spineLean -= 10.0f;
            elbowL = elbowR = 85.0f;
            armSwingL *= 1.7f;
            armSwingR *= 1.7f;
            kneeL *= 1.3f;
            kneeR *= 1.3f;
        }
        break;
    case Activity::Fallen: { // auf dem Rücken, Arme zur Seite, ein Knie angezogen
        // davor: Fuß rutscht nach vorn weg, Arme rudern hoch, Oberkörper kippt zurück, Kopf hoch
        const float lieK = p.lying >= 0.999f ? 1.0f : smooth01((p.lying - 0.55f) / 0.45f);
        const float flail = 1.0f - lieK;
        const float wob = std::sin(p.fallT * 22.0f);
        reachL = reachR = true;
        handTargetL = glm::mix(-R * 0.55f + U * 0.05f - F * 0.1f, U * (0.30f + 0.08f * wob) - R * 0.42f + F * 0.18f, flail);
        handTargetR = glm::mix(R * 0.5f + U * 0.1f - F * 0.05f, U * (0.36f - 0.08f * wob) + R * 0.40f + F * 0.12f, flail);
        const float slip = smooth01(p.fallT / 0.3f);
        thighL = glm::mix(40.0f, 10.0f + 45.0f * slip, flail); // linker Fuß schießt nach vorn
        kneeL = glm::mix(75.0f, 8.0f, flail);
        thighR = glm::mix(6.0f, -5.0f + 20.0f * slip, flail);
        kneeR = glm::mix(10.0f, 30.0f * slip, flail);
        spineLean = 18.0f * slip * flail;
        headPitch = glm::mix(-20.0f + 6.0f * std::sin(t * 0.9f), 15.0f, flail);
        headYaw = 15.0f * std::sin(t * 0.5f) * lieK;
        break;
    }
    case Activity::Kneel: {
        crouch = 0.85f;
        reachL = reachR = true;
        if (p.kneelMode == 1) { // jemandem aufhelfen: Hand reichen
            handTargetR = F * 0.55f - U * 0.55f + R * 0.02f;
            handTargetL = F * 0.3f - U * 0.62f - R * 0.08f;
            headPitch = -25.0f;
        } else if (p.kneelMode == 2) { // Schnee formen und klopfen
            const float a = std::sin(t * 5.0f);
            handTargetL = F * 0.5f - U * (0.5f + 0.1f * a) - R * 0.02f;
            handTargetR = F * 0.5f - U * (0.5f - 0.1f * a) + R * 0.02f;
            headPitch = -30.0f;
        } else { // aufsammeln
            handTargetR = F * 0.45f - U * 0.75f + R * 0.12f;
            handTargetL = F * 0.4f - U * 0.68f - R * 0.1f + R * 0.06f * std::sin(t * 3.0f);
            headPitch = -40.0f;
        }
        headYaw = 0.0f;
        break;
    }
    case Activity::Hug:
        reachL = reachR = true;
        // linker Arm über die Schulter, rechter unter dem Arm durch, Hände auf dem Rücken des anderen
        handTargetL = F * 0.40f + R * 0.30f - U * 0.02f + U * 0.02f * std::sin(t * 2.0f);
        handTargetR = F * 0.42f - R * 0.30f - U * 0.22f;
        headYaw = 28.0f;
        headPitch = -8.0f;
        spineLean = -8.0f;
        chestYaw = 4.0f * std::sin(t * 1.5f); // leichtes Wiegen
        break;
    case Activity::Sing: { // Liedblatt in beiden Händen, wiegen im Takt
        reachL = reachR = true;
        handTargetL = F * 0.3f - U * 0.33f + R * 0.13f;
        handTargetR = F * 0.3f - U * 0.33f - R * 0.13f;
        headPitch = -12.0f + 7.0f * std::sin(t * 1.6f);
        headYaw = 0.0f;
        chestYaw = 5.0f * std::sin(t * 0.8f);
        hipShift += R * (0.025f * std::sin(t * 0.8f));
        break;
    }
    case Activity::Sled:
        break;
    case Activity::Car: {
        // geduckt durch die Türöffnung, eine Hand an der Tür
        const float d = p.duck;
        crouch = 0.32f * d;
        spineLean = -6.0f - 40.0f * d;
        headPitch = -12.0f * d;
        headYaw = 0.0f;
        const float hs = p.carHandRight ? 1.0f : -1.0f;
        glm::vec3& h = p.carHandRight ? handTargetR : handTargetL;
        (p.carHandRight ? reachR : reachL) = true;
        h = F * 0.32f + R * (hs * 0.30f) - U * (0.12f + 0.12f * d);
        break;
    }
    case Activity::Count:
        break;
    }
    if (p.wave) { // winken (Rettungswagen heranwinken)
        reachR = true;
        handTargetR = U * 0.5f + R * (0.22f + 0.12f * std::sin(t * 9.0f)) + F * 0.1f;
    }
    // Aufstehen nach einem Sturz: aus der Hocke hoch
    if (p.activity != Activity::Fallen && p.lying > 0.01f) {
        crouch = std::max(crouch, std::min(1.0f, p.lying * 1.5f) * 0.8f);
        // mit einer Hand am Boden abstützen, die andere nach vorn
        reachL = true;
        handTargetL = -U * 0.45f - R * 0.25f + F * 0.05f;
        reachR = true;
        handTargetR = F * 0.35f - U * 0.25f + R * 0.05f;
        headPitch = -15.0f;
    }

    // Leine / Schlittenschnur in der rechten Hand
    if (p.companion != 0 && !p.riding) {
        const glm::vec3 h = companionHand(p);
        reachR = true;
        handTargetR = R * h.x + U * h.y + F * h.z;
        if (p.companion == 2) {
            armSwingL *= 1.2f;
        }
    }
    // Sitzen (Kind auf dem Schlitten): Beine nach vorn, Hände halten sich an den Seiten fest
    bool sitting = false;
    if (p.riding) {
        sitting = true;
        thighL = thighR = 84.0f;
        kneeL = kneeR = 14.0f;
        crouch = 0.0f;
        hipShift = glm::vec3(0.0f);
        spineLean = 3.0f;
        chestYaw = pelvisYaw = 0.0f;
        reachL = reachR = true;
        handTargetL = -U * 0.40f - R * 0.17f + F * 0.10f;
        handTargetR = -U * 0.40f + R * 0.17f + F * 0.10f;
        if (p.activity == Activity::Sled) { // selbst rodeln: Schnur vorn mit beiden Händen
            handTargetL = F * 0.34f - U * 0.22f - R * 0.08f;
            handTargetR = F * 0.34f - U * 0.22f + R * 0.08f;
            spineLean = -2.0f;
        }
    }

    // Hocke: Knie und Hüfte beugen (Becken sinkt unten von selbst mit, siehe Beinhöhe)
    if (crouch > 0.0f) {
        thighL += 85.0f * crouch;
        thighR += 85.0f * crouch;
        kneeL += 120.0f * crouch;
        kneeR += 120.0f * crouch;
        spineLean -= 25.0f * crouch;
    }

    // Becken: so hoch, dass der tiefere Fuß genau auf dem Boden steht (aus den Beinwinkeln gerechnet),
    // sonst schweben Figuren beim Hinknien bzw. sinken ein. Dazu das kleine Wippen beim Gehen.
    auto legDrop = [&](float thigh, float knee) {
        return rig.thighLen * std::cos(glm::radians(thigh)) + rig.shinLen * std::cos(glm::radians(thigh - knee));
    };
    const float legRest = rig.thighLen + rig.shinLen;
    const float legNow = std::max(legDrop(thighL, kneeL), legDrop(thighR, kneeR));
    const float walkBob = -0.012f * amp * std::cos(2.0f * ph); // Gewicht über dem Standbein
    // Liegend zählt die Beinhöhe nicht (sonst rutscht der Körper zu den Füßen), erst beim Aufrichten wieder
    const float upright = 1.0f - smooth01(p.lying);
    pose.rootOffset = U * ((legNow - legRest) * upright + walkBob * rig.hipHeight) + hipShift;
    (void)hipDrop;
    if (sitting) {
        pose.rootOffset = -U * (rig.hipHeight - 0.12f);
    }
    set(Bone::Hips, yaw(pelvisYaw) * roll(2.5f * s * amp + 2.0f * shift));
    // Wirbelsäule: Vorlage aufteilen, Atmen, Gegenrotation
    set(Bone::Spine, pitch(spineLean * 0.5f) * yaw(chestYaw * 0.5f - pelvisYaw * 0.5f));
    if (J(Bone::Chest) != J(Bone::Spine)) {
        set(Bone::Chest, pitch(spineLean * 0.5f + 1.2f * breathe) * yaw(chestYaw * 0.5f));
    }
    // Kopf: Blick (Hals übernimmt 40 %), Vorlage ausgleichen
    const float levelHead = -spineLean * 0.7f;
    if (J(Bone::Neck) >= 0) {
        set(Bone::Neck, yaw(headYaw * 0.4f) * pitch(headPitch * 0.4f + levelHead * 0.5f));
        set(Bone::Head, yaw(headYaw * 0.6f) * pitch(headPitch * 0.6f + levelHead * 0.5f));
    } else {
        set(Bone::Head, yaw(headYaw) * pitch(headPitch + levelHead));
    }

    // Beine: Oberschenkel nach vorn (+), Knie beugen (Unterschenkel nach hinten), Fuß flach halten
    set(Bone::UpperLegL, pitch(thighL));
    set(Bone::UpperLegR, pitch(thighR));
    set(Bone::LowerLegL, pitch(-kneeL));
    set(Bone::LowerLegR, pitch(-kneeR));
    const float toeL = 12.0f * std::max(0.0f, s) * amp - 14.0f * std::max(0.0f, -s) * std::max(0.0f, -c) * amp;
    const float toeR = 12.0f * std::max(0.0f, -s) * amp - 14.0f * std::max(0.0f, s) * std::max(0.0f, c) * amp;
    set(Bone::FootL, pitch(-(thighL - kneeL) + toeL));
    set(Bone::FootR, pitch(-(thighR - kneeR) + toeR));

    // Arme: hängen (Ruhelage ist oft T-Pose) und schwingen, oder greifen mit Zwei-Gelenk-IK genau zur Hand-Position
    // (Ziel relativ zur Schulter, in Körper-Achsen). Rückgabe: Richtung des Unterarms, Hand-Position.
    const float scaleArm = 1.0f; // Ziele sind in Modell-Einheiten
    auto hangArm = [&](Bone upper, Bone lower, float side, float swing, float elbow, bool reach, glm::vec3 target,
                       glm::vec3* handOut) -> glm::vec3 {
        // etwas vom Körper weg, damit die Arme nicht im dicken Mantel stecken
        const glm::vec3 down = glm::normalize(-U + R * side * 0.24f - F * 0.02f);
        if (reach) {
            const float a = rig.armUpper * scaleArm, b = rig.armLower * scaleArm;
            float len = glm::length(target);
            const glm::vec3 dir = len > 1e-3f ? target / len : -U;
            len = std::clamp(len, std::abs(a - b) + 0.02f, a + b - 0.002f);
            const float cosA = std::clamp((a * a + len * len - b * b) / (2.0f * a * len), -1.0f, 1.0f);
            const float sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA));
            // Ellbogen zeigt nach außen, unten und etwas nach hinten
            glm::vec3 pole = -U * 0.55f + R * side * 0.65f - F * 0.30f;
            pole -= dir * glm::dot(pole, dir);
            pole = glm::length(pole) > 1e-4f ? glm::normalize(pole) : R * side;
            const glm::vec3 upperDir = dir * cosA + pole * sinA;
            const glm::vec3 elbowPos = upperDir * a;
            const glm::vec3 handPos = dir * len;
            const glm::vec3 lowerDir = glm::normalize(handPos - elbowPos);
            aim(upper, upperDir);
            aim(lower, lowerDir);
            if (handOut) {
                *handOut = handPos;
            }
            return lowerDir;
        }
        const glm::vec3 upperDir = axisAngle(R, swing) * down;
        aim(upper, upperDir);
        const glm::vec3 lowerDir = axisAngle(R, swing + elbow) * down;
        aim(lower, lowerDir);
        if (handOut) {
            *handOut = upperDir * rig.armUpper + lowerDir * rig.armLower;
        }
        return lowerDir;
    };
    glm::vec3 handR(0.0f);
    glm::vec3 lowerR(0.0f);
    if (glm::length(shovelShaft) > 0.5f) {
        aim(Bone::UpperArmR, shovelUpper);
        aim(Bone::LowerArmR, shovelShaft);
        handR = shovelUpper * rig.armUpper + shovelShaft * rig.armLower;
        lowerR = shovelShaft;
        // linke Hand greift den Stiel weiter vorn (so weit der Arm reicht)
        const glm::vec3 span = axisAngle(U, chestYaw) * (R * (2.0f * rig.shoulderR.x));
        handTargetL = span + handR + lowerR * 0.30f;
        reachL = true;
    } else {
        lowerR = hangArm(Bone::UpperArmR, Bone::LowerArmR, 1.0f, armSwingR, elbowR, reachR, handTargetR, &handR);
    }
    hangArm(Bone::UpperArmL, Bone::LowerArmL, -1.0f, armSwingL, elbowL, reachL, handTargetL, nullptr);

    composePose(sk, pose, bones);
}

void People::collectNear(glm::vec2 center, float radius, std::vector<glm::vec3>& out, std::vector<float>& feetY) const {
    for (const Person& p : m_people) {
        if (p.gone || p.hidden) {
            continue;
        }
        if (glm::distance(p.pos, center) > radius) {
            continue;
        }
        out.emplace_back(p.pos.x, p.pos.y, 0.28f * p.scale);
        feetY.push_back(p.y);
    }
}

void People::buildDraw(std::vector<std::vector<InstanceData>>& perMesh, std::vector<glm::vec4>& bones,
                       const std::vector<uint32_t>& skinBase, float maxDistance) const {
    if (!m_models) {
        return;
    }
    perMesh.resize(m_models->meshes().size());
    auto boneRoom = [&](int skel) {
        const size_t nj = m_models->skeletons()[static_cast<size_t>(skel)].joints.size();
        return (bones.size() / 3 + nj) <= static_cast<size_t>(32768);
    };
    auto addInstance = [&](int mesh, const glm::mat4& m, size_t boneBase, int palette) {
        InstanceData d;
        d.model = m;
        d.model[0].w = static_cast<float>(skinBase[static_cast<size_t>(mesh)]);
        d.model[1].w = static_cast<float>(boneBase);
        d.model[3].w = 2.0f;
        d.color = glm::vec4(static_cast<float>(palette), 0.0f, 0.0f, 0.0f);
        perMesh[static_cast<size_t>(mesh)].push_back(d);
    };
    auto drawFigure = [&](const Person& p) {
        if (!boneRoom(m_outfits[static_cast<size_t>(p.body)].skeleton)) {
            return false;
        }
        const size_t boneBase = bones.size() / 3;
        posePerson(p, bones);
        // Modell schaut nach rig.forward; Person nach heading (0 = +z)
        const HumanRig& rig = m_rigs[static_cast<size_t>(m_outfits[static_cast<size_t>(p.body)].skeleton)];
        const float modelYaw = std::atan2(rig.forward.x, rig.forward.z);
        const float lie = smooth01(p.lying);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(p.pos.x, p.y + 0.12f * lie * p.scale, p.pos.y));
        m = glm::rotate(m, p.heading - modelYaw, glm::vec3(0, 1, 0));
        if (lie > 0.001f) { // auf den Rücken fallen (Drehung um die Füße)
            m = glm::rotate(m, glm::radians(88.0f) * lie, glm::normalize(glm::cross(rig.forward, rig.up)));
        }
        if (std::abs(p.pitch) > 0.001f) { // auf dem Schlitten am Hang: vorn tiefer
            m = glm::rotate(m, -p.pitch, glm::normalize(glm::cross(rig.forward, rig.up)));
        }
        m = glm::scale(m, glm::vec3(p.scale));
        std::vector<int> parts = p.meshes;
        if (p.carry && p.bagMesh >= 0 && p.activity != Activity::Shovel && p.companion == 0) {
            parts.push_back(p.bagMesh);
        }
        if (p.activity == Activity::Shovel && p.shovelMesh >= 0) {
            parts.push_back(p.shovelMesh);
        }
        for (int mesh : parts) {
            addInstance(mesh, m, boneBase, p.palette);
        }
        return true;
    };
    for (const Person& p : m_people) {
        if (p.hidden) {
            continue; // sitzt im Auto
        }
        const glm::vec3 base(p.pos.x, p.y, p.pos.y);
        if (glm::length(base - m_eye) > maxDistance) {
            continue;
        }
        const bool seenSelf = !m_hasViewer || visible(base + glm::vec3(0.0f, 0.9f, 0.0f), 1.2f);
        const bool seenComp = p.companion != 0 &&
                              (!m_hasViewer || visible(glm::vec3(p.comp.pos.x, p.comp.y + 0.4f, p.comp.pos.y), 1.6f));
        if (!seenSelf && !seenComp) {
            continue;
        }
        if (!drawFigure(p)) {
            break;
        }
        // Hund / Schlitten (mit Leine bzw. Schnur zur Hand)
        const PropRig* pr = p.companion == 1 ? &m_dog : (p.companion == 2 ? &m_sled : nullptr);
        if (pr != nullptr && pr->mesh >= 0 && boneRoom(pr->skel)) {
            const Person::Companion& c = p.comp;
            glm::mat4 cm = glm::translate(glm::mat4(1.0f), glm::vec3(c.pos.x, c.y, c.pos.y));
            cm = glm::rotate(cm, c.heading, glm::vec3(0, 1, 0));
            if (std::abs(c.pitch) > 0.001f) {
                cm = glm::rotate(cm, c.pitch, glm::vec3(1, 0, 0)); // vorn tiefer
            }
            cm = glm::scale(cm, glm::vec3(c.scale));
            const size_t cb = bones.size() / 3;
            poseProp(*pr, p, cm, bones);
            addInstance(pr->mesh, cm, cb, p.companion == 1 ? p.palette : c.palette);
            if (p.companion == 2 && c.rider) {
                Person r;
                r.seed = c.riderSeed;
                r.body = c.riderBody;
                r.meshes = c.riderMeshes;
                r.palette = c.riderPalette;
                r.scale = c.riderScale;
                r.child = true;
                r.pos = c.pos - dirOf(c.heading) * (0.1f * c.scale);
                r.y = c.y + 0.205f * c.scale;
                r.heading = c.heading;
                r.activity = Activity::Idle;
                r.riding = true;
                r.gesture = p.gesture + 3.0f;
                r.blendWalk = 0.0f;
                r.curSpeed = 0.0f;
                r.lookBlend = 0.0f;
                drawFigure(r);
            }
        }
    }
    // Spieler am eigenen Auto; nicht, solange die Kamera noch in seinem Kopf ist
    if (m_figure && m_figureMode != PlayerFigure::Mode::Off && !m_figure->hidden && !m_figure->gone &&
        glm::length(glm::vec3(m_figure->pos.x, m_figure->y + 1.6f, m_figure->pos.y) - m_eye) > 0.95f) {
        drawFigure(*m_figure);
    }
    // Schneemänner und Schneebälle (starr: ein Knochen, eine Pose für alle)
    auto rigidPose = [&](const PropMesh& pm) -> long {
        if (pm.mesh < 0 || !boneRoom(pm.skel)) {
            return -1;
        }
        const Skeleton& sk = m_models->skeletons()[static_cast<size_t>(pm.skel)];
        const size_t base = bones.size() / 3;
        Pose pose;
        pose.rot.assign(sk.joints.size(), glm::quat(1, 0, 0, 0));
        composePose(sk, pose, bones);
        return static_cast<long>(base);
    };
    if (!m_snowmen.empty()) {
        const long base = rigidPose(m_snowmanMesh);
        for (const Snowman& sm : m_snowmen) {
            const glm::vec3 at(sm.pos.x, sm.y, sm.pos.y);
            if (base < 0 || glm::length(at - m_eye) > maxDistance || (m_hasViewer && !visible(at + glm::vec3(0, 0.7f, 0), 1.2f))) {
                continue;
            }
            glm::mat4 m = glm::translate(glm::mat4(1.0f), at);
            m = glm::rotate(m, sm.heading, glm::vec3(0, 1, 0));
            m = glm::scale(m, glm::vec3(sm.scale * std::max(0.05f, sm.grow)));
            addInstance(m_snowmanMesh.mesh, m, static_cast<size_t>(base), m_snowPalette);
        }
    }
    if (!m_snowballs.empty()) {
        const long base = rigidPose(m_ballMesh);
        for (const Snowball& b : m_snowballs) {
            if (base >= 0) {
                addInstance(m_ballMesh.mesh, glm::translate(glm::mat4(1.0f), b.p), static_cast<size_t>(base), m_snowPalette);
            }
        }
    }
}

void People::poseProp(const PropRig& rig, const Person& p, const glm::mat4& model, std::vector<glm::vec4>& bones) const {
    const Skeleton& sk = m_models->skeletons()[static_cast<size_t>(rig.skel)];
    Pose pose;
    pose.rot.assign(sk.joints.size(), glm::quat(1, 0, 0, 0));
    const glm::vec3 X(1.0f, 0.0f, 0.0f);
    const glm::vec3 Y(0.0f, 1.0f, 0.0f);
    const Person::Companion& c = p.comp;
    auto setJ = [&](int k, glm::quat q) {
        const int j = rig.j[k];
        if (j >= 0) {
            pose.rot[static_cast<size_t>(j)] = q;
        }
    };
    if (&rig == &m_dog) {
        // Trab: diagonale Beinpaare (vorn links + hinten rechts), Pfoten heben im Vorschwung
        const float amp = std::clamp(c.curSpeed / 1.1f, 0.0f, 1.3f);
        const float ph = c.phase * 2.0f * kPi;
        const float t = p.gesture + static_cast<float>(p.seed % 17u);
        struct Leg {
            int up, low;
            float off;
        };
        const Leg legs[4] = {{9, 10, 0.0f}, {7, 8, 0.0f}, {11, 12, kPi}, {5, 6, kPi}};
        for (const Leg& l : legs) {
            const float sv = std::sin(ph + l.off);
            const float cv = std::cos(ph + l.off);
            setJ(l.up, axisAngle(X, -30.0f * sv * amp));
            setJ(l.low, axisAngle(X, 50.0f * std::max(0.0f, cv) * amp));
        }
        pose.rootOffset = glm::vec3(0.0f, -0.014f * amp * std::cos(2.0f * ph), 0.0f);
        setJ(1, axisAngle(X, 2.0f * std::sin(2.0f * ph) * amp));
        // Kopf: schnüffeln am Boden, sonst umschauen
        const float look = std::sin(t * 0.37f) * 30.0f * (1.0f - c.sniff) * (1.0f - std::min(1.0f, amp));
        setJ(2, axisAngle(X, 38.0f * c.sniff + 3.0f * std::sin(2.0f * ph) * amp) * axisAngle(Y, look * 0.5f));
        setJ(3, axisAngle(X, 18.0f * c.sniff + 4.0f * std::sin(t * 5.0f) * c.sniff) * axisAngle(Y, look * 0.5f));
        // Schwanz wedelt
        setJ(4, axisAngle(Y, (18.0f + 14.0f * (1.0f - std::min(1.0f, amp))) * std::sin(t * 9.0f)) * axisAngle(X, -12.0f));
    }
    // Leine / Schnur: zwei Hälften vom Halsband (Schlittenbug) zur Hand, hängt in der Mitte durch
    glm::vec3 hand = handWorld(p);
    if (p.companion == 1 && c.loose) { // losgerissen: Leine schleift hinterher
        const glm::vec2 back = c.pos + dirOf(c.heading) * ((m_dog.start.z - 1.25f) * c.scale);
        hand = glm::vec3(back.x, c.y + 0.02f, back.y);
    }
    const glm::vec3 a = rig.start + pose.rootOffset;
    const glm::vec3 b = glm::vec3(glm::inverse(model) * glm::vec4(hand, 1.0f));
    const float L = rig.length;
    glm::vec3 d = b - a;
    const float D = glm::length(d);
    const glm::vec3 dir = D > 1e-4f ? d / D : glm::vec3(0.0f, 1.0f, 0.0f);
    glm::vec3 mid = a + dir * (L * 0.5f);
    glm::vec3 end = a + dir * L;
    if (D < L) {
        glm::vec3 down = glm::vec3(0.0f, -1.0f, 0.0f) - dir * glm::dot(glm::vec3(0.0f, -1.0f, 0.0f), dir);
        down = glm::length(down) > 1e-3f ? glm::normalize(down) : glm::vec3(1.0f, 0.0f, 0.0f);
        mid = (a + b) * 0.5f + down * std::sqrt(std::max(0.0f, L * L * 0.25f - D * D * 0.25f));
        mid.y = std::max(mid.y, 0.015f);
        end = b;
    }
    const glm::quat q1 = rotationBetween(rig.rest1, mid - a);
    const glm::quat g2 = rotationBetween(rig.rest2, end - mid);
    pose.rot[static_cast<size_t>(rig.seg1)] = q1;
    pose.rot[static_cast<size_t>(rig.seg2)] = glm::inverse(q1) * g2;
    composePose(sk, pose, bones);
}

std::string People::stats() const {
    int counts[static_cast<int>(Activity::Count)] = {};
    for (const Person& p : m_people) {
        ++counts[static_cast<int>(p.activity)];
    }
    int onZebra = 0;
    for (const Person& p : m_people) {
        if (p.activity == Activity::Walk && p.pathIndex < p.pathCross.size() && p.pathCross[p.pathIndex]) {
            ++onZebra;
        }
    }
    int sunk = 0; // stecken deutlich im Boden
    for (const Person& p : m_people) {
        if (!p.hidden && p.lying < 0.05f && p.rideStage < 2 && p.y < groundY(p.pos) - 0.3f) {
            ++sunk;
        }
    }
    int busy = 0;
    for (uint8_t b : m_zebraBusy) {
        busy += b;
    }
    std::string scenes = sunk > 0 ? "IM BODEN " + std::to_string(sunk) : "";
    for (int k = 0; k < static_cast<int>(SceneKind::Count); ++k) {
        if (m_sceneCount[k] > 0) {
            scenes += std::string(scenes.empty() ? "" : ", ") + sceneName(static_cast<SceneKind>(k)) + " " + std::to_string(m_sceneCount[k]);
        }
    }
    int dogs = 0, sleds = 0, riders = 0, drivers = 0;
    for (const Person& p : m_people) {
        dogs += p.companion == 1 ? 1 : 0;
        sleds += p.companion == 2 ? 1 : 0;
        riders += p.companion == 2 && p.comp.rider ? 1 : 0;
        drivers += p.boardCar != 0 ? 1 : 0;
    }
    char buf[400];
    std::snprintf(buf, sizeof(buf), "%zu Leute (Ziel %d): %d gehen, %d Schaufenster, %d plaudern, %d schauen, %d warten, %d schippen, %d Schneeball, %d stehen; %d auf Zebrastreifen, %d/%d belegt; %d Hunde, %d Schlitten (%d mit Kind), %d gehen zum Auto (bisher %d aus-, %d eingestiegen)",
                  m_people.size(), targetCount(), counts[0], counts[1], counts[2], counts[3], counts[4], counts[5], counts[6], counts[7],
                  onZebra, busy, m_zebraCount, dogs, sleds, riders, drivers, m_exitCount, m_boardCount);
    std::string out = buf;
    int waiting = 0;
    for (const Person& p : m_people) {
        waiting += p.stopKey != 0 && p.rideStage <= 1 ? 1 : 0;
    }
    char extra[240];
    std::snprintf(extra, sizeof(extra), "; %zu Ereignisse laufen, %zu Einsatz-Gruppen, %zu Schneemaenner; Fahrgaeste: %d warten, %d ein-, %d ausgestiegen",
                  m_scenes.size(), m_crews.size(), m_snowmen.size(), waiting, m_rideIn, m_rideOut);
    out += extra;
    if (!scenes.empty()) {
        out += " (bisher: " + scenes + ")";
    }
    // Gedränge: Paare näher als 0,5 m (ohne Umarmung)
    int tooClose = 0;
    for (size_t i = 0; i < m_people.size(); ++i) {
        for (size_t j = i + 1; j < m_people.size(); ++j) {
            const float minD = (m_people[i].child || m_people[j].child) ? 0.42f : 0.52f;
            if (glm::length(m_people[i].pos - m_people[j].pos) < minD &&
                !(m_people[i].activity == Activity::Hug && m_people[j].activity == Activity::Hug)) {
                ++tooClose;
            }
        }
    }
    float oldest = 0.0f;
    int leaving = 0;
    for (const Person& p : m_people) {
        if (p.stopKey == 0) {
            oldest = std::max(oldest, p.age);
            leaving += p.leaving ? 1 : 0;
        }
    }
    out += "; aelteste Person " + std::to_string(static_cast<int>(oldest)) + " s, " + std::to_string(leaving) + " auf dem Heimweg";
    out += "; zu nah: " + std::to_string(tooClose);
    return out;
}

} // namespace tt
