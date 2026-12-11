#include "assets/SkinnedModel.h"

#include <cgltf.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace tt {

namespace {

std::string lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

glm::mat4 localMatrix(glm::vec3 t, glm::quat r, glm::vec3 s) {
    return glm::translate(glm::mat4(1.0f), t) * glm::mat4_cast(r) * glm::scale(glm::mat4(1.0f), s);
}

glm::quat rotationOf(const glm::mat4& m) {
    glm::mat3 r(m);
    for (int c = 0; c < 3; ++c) {
        const float l = glm::length(r[c]);
        if (l > 1e-6f) {
            r[c] /= l;
        }
    }
    return glm::normalize(glm::quat_cast(r));
}

} // namespace

int Skeleton::find(const std::string& n) const {
    const std::string key = lower(n);
    for (size_t i = 0; i < joints.size(); ++i) {
        if (lower(joints[i].name) == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int SkinnedModelSet::meshIndex(const std::string& name) const {
    for (size_t i = 0; i < m_meshes.size(); ++i) {
        if (m_meshes[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool SkinnedModelSet::load(const std::string& path, RoleFn roleOf, std::string& error) {
    cgltf_options options{};
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&options, path.c_str(), &data) != cgltf_result_success) {
        error = "Modell nicht lesbar: " + path;
        return false;
    }
    if (cgltf_load_buffers(&options, data, path.c_str()) != cgltf_result_success) {
        cgltf_free(data);
        error = "Modell-Daten nicht ladbar: " + path;
        return false;
    }

    std::vector<Skeleton> skeletons;
    std::vector<std::vector<int>> fileToSorted; // je Haut: Gelenk in der Datei -> sortierter Index
    for (cgltf_size s = 0; s < data->skins_count; ++s) {
        const cgltf_skin& skin = data->skins[s];
        const size_t n = skin.joints_count;
        std::map<const cgltf_node*, int> fileIndex;
        for (size_t j = 0; j < n; ++j) {
            fileIndex[skin.joints[j]] = static_cast<int>(j);
        }
        // Eltern vor Kindern: nach Tiefe im Baum sortieren
        std::vector<int> depth(n, 0);
        for (size_t j = 0; j < n; ++j) {
            for (const cgltf_node* p = skin.joints[j]->parent; p != nullptr; p = p->parent) {
                if (fileIndex.count(p)) {
                    ++depth[j];
                }
            }
        }
        std::vector<int> order(n);
        for (size_t j = 0; j < n; ++j) {
            order[j] = static_cast<int>(j);
        }
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return depth[a] < depth[b]; });
        std::vector<int> sortedOf(n);
        for (size_t k = 0; k < n; ++k) {
            sortedOf[static_cast<size_t>(order[k])] = static_cast<int>(k);
        }

        Skeleton skel;
        skel.name = skin.name ? skin.name : ("skin" + std::to_string(s));
        skel.joints.resize(n);
        for (size_t k = 0; k < n; ++k) {
            const int fj = order[k];
            const cgltf_node* node = skin.joints[fj];
            Skeleton::Joint& j = skel.joints[k];
            j.name = node->name ? node->name : ("joint" + std::to_string(fj));
            if (node->has_translation) {
                j.t = glm::make_vec3(node->translation);
            }
            if (node->has_rotation) {
                j.r = glm::quat(node->rotation[3], node->rotation[0], node->rotation[1], node->rotation[2]);
            }
            if (node->has_scale) {
                j.s = glm::make_vec3(node->scale);
            }
            j.parent = -1;
            if (node->parent && fileIndex.count(node->parent)) {
                j.parent = sortedOf[static_cast<size_t>(fileIndex[node->parent])];
            } else if (node->parent) {
                float world[16];
                cgltf_node_transform_world(node->parent, world);
                skel.root = glm::make_mat4(world);
            }
            if (skin.inverse_bind_matrices) {
                float m[16];
                cgltf_accessor_read_float(skin.inverse_bind_matrices, static_cast<cgltf_size>(fj), m, 16);
                j.inverseBind = glm::make_mat4(m);
            }
        }
        for (size_t k = 0; k < n; ++k) {
            Skeleton::Joint& j = skel.joints[k];
            const glm::mat4 parent = j.parent >= 0 ? skel.joints[static_cast<size_t>(j.parent)].restGlobal : skel.root;
            j.restGlobal = parent * localMatrix(j.t, j.r, j.s);
        }
        skeletons.push_back(std::move(skel));
        fileToSorted.push_back(std::move(sortedOf));
    }

    std::vector<SkinnedMesh> meshes;
    for (cgltf_size ni = 0; ni < data->nodes_count; ++ni) {
        const cgltf_node& node = data->nodes[ni];
        if (node.mesh == nullptr || node.skin == nullptr) {
            continue;
        }
        const int skinIndex = static_cast<int>(node.skin - data->skins);
        const std::vector<int>& remap = fileToSorted[static_cast<size_t>(skinIndex)];
        SkinnedMesh sm;
        sm.name = node.name ? node.name : (node.mesh->name ? node.mesh->name : "mesh");
        sm.skeleton = skinIndex;
        sm.boundsMin = glm::vec3(1e30f);
        sm.boundsMax = glm::vec3(-1e30f);
        for (cgltf_size p = 0; p < node.mesh->primitives_count; ++p) {
            const cgltf_primitive& prim = node.mesh->primitives[p];
            const std::string material = (prim.material && prim.material->name) ? prim.material->name : "";
            const int role = roleOf(material);
            const cgltf_accessor *pos = nullptr, *nrm = nullptr, *jnt = nullptr, *wgt = nullptr;
            for (cgltf_size a = 0; a < prim.attributes_count; ++a) {
                const cgltf_attribute& at = prim.attributes[a];
                if (at.type == cgltf_attribute_type_position) {
                    pos = at.data;
                } else if (at.type == cgltf_attribute_type_normal) {
                    nrm = at.data;
                } else if (at.type == cgltf_attribute_type_joints && at.index == 0) {
                    jnt = at.data;
                } else if (at.type == cgltf_attribute_type_weights && at.index == 0) {
                    wgt = at.data;
                }
            }
            if (pos == nullptr || jnt == nullptr || wgt == nullptr) {
                continue;
            }
            const auto base = static_cast<uint32_t>(sm.mesh.vertices.size());
            for (cgltf_size v = 0; v < pos->count; ++v) {
                Vertex vert{};
                cgltf_accessor_read_float(pos, v, &vert.position.x, 3);
                vert.normal = glm::vec3(0, 1, 0);
                if (nrm) {
                    cgltf_accessor_read_float(nrm, v, &vert.normal.x, 3);
                }
                vert.color = glm::vec3(static_cast<float>(role), -1.0f, 0.0f);
                sm.mesh.vertices.push_back(vert);
                sm.boundsMin = glm::min(sm.boundsMin, vert.position);
                sm.boundsMax = glm::max(sm.boundsMax, vert.position);

                cgltf_uint ji[4] = {0, 0, 0, 0};
                float w[4] = {0, 0, 0, 0};
                cgltf_accessor_read_uint(jnt, v, ji, 4);
                cgltf_accessor_read_float(wgt, v, w, 4);
                const float sum = std::max(w[0] + w[1] + w[2] + w[3], 1e-6f);
                uint32_t packedJ = 0, packedW = 0;
                for (int k = 0; k < 4; ++k) {
                    const int sorted = ji[k] < remap.size() ? remap[ji[k]] : 0;
                    packedJ |= static_cast<uint32_t>(std::min(sorted, 255)) << (8 * k);
                    const auto q = static_cast<uint32_t>(std::lround(std::clamp(w[k] / sum, 0.0f, 1.0f) * 255.0f));
                    packedW |= q << (8 * k);
                }
                sm.skin.emplace_back(packedJ, packedW);
            }
            if (prim.indices) {
                for (cgltf_size i = 0; i < prim.indices->count; ++i) {
                    sm.mesh.indices.push_back(base + static_cast<uint32_t>(cgltf_accessor_read_index(prim.indices, i)));
                }
            } else {
                for (cgltf_size i = 0; i < pos->count; ++i) {
                    sm.mesh.indices.push_back(base + static_cast<uint32_t>(i));
                }
            }
        }
        if (!sm.mesh.empty()) {
            meshes.push_back(std::move(sm));
        }
    }
    cgltf_free(data);

    if (meshes.empty()) {
        error = "Keine Modelle mit Haut in " + path;
        return false;
    }
    for (const Skeleton& s : skeletons) {
        if (s.joints.size() > 255) {
            error = "Skelett mit mehr als 255 Gelenken: " + s.name;
            return false;
        }
    }
    m_skeletons = std::move(skeletons);
    m_meshes = std::move(meshes);
    return true;
}

void composePose(const Skeleton& skel, const Pose& pose, std::vector<glm::vec4>& out, std::vector<glm::mat4>* globals) {
    const size_t n = skel.joints.size();
    std::vector<glm::mat4> local(n);
    std::vector<glm::mat4> g(n);
    for (size_t k = 0; k < n; ++k) {
        const Skeleton::Joint& j = skel.joints[k];
        glm::quat r = j.r;
        if (k < pose.rot.size()) {
            // Drehung in Charakter-Achsen ins Gelenk-Koordinatensystem der Ruhelage übertragen
            const glm::quat rg = rotationOf(j.restGlobal);
            r = j.r * (glm::inverse(rg) * pose.rot[k] * rg);
        }
        const glm::mat4 l = localMatrix(j.t, r, j.s);
        if (j.parent >= 0) {
            g[k] = g[static_cast<size_t>(j.parent)] * l;
        } else {
            g[k] = glm::translate(glm::mat4(1.0f), pose.rootOffset) * skel.root * l;
        }
    }
    for (size_t k = 0; k < n; ++k) {
        const glm::mat4 m = g[k] * skel.joints[k].inverseBind;
        // Zeilen einer 3x4-Matrix (glm: m[Spalte][Zeile])
        for (int row = 0; row < 3; ++row) {
            out.emplace_back(m[0][row], m[1][row], m[2][row], m[3][row]);
        }
    }
    if (globals) {
        *globals = std::move(g);
    }
}

} // namespace tt
