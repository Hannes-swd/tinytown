#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#include "assets/Kit.h"

#include "city/HouseStyle.h"

#include <glm/gtc/type_ptr.hpp>

namespace tt {

bool Kit::load(const std::string& path, std::string& error) {
    cgltf_options options{};
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&options, path.c_str(), &data) != cgltf_result_success) {
        error = "Kit nicht lesbar: " + path;
        return false;
    }
    if (cgltf_load_buffers(&options, data, path.c_str()) != cgltf_result_success) {
        cgltf_free(data);
        error = "Kit-Daten nicht ladbar: " + path;
        return false;
    }

    std::vector<KitPiece> pieces;
    for (cgltf_size n = 0; n < data->nodes_count; ++n) {
        const cgltf_node& node = data->nodes[n];
        if (node.mesh == nullptr || node.name == nullptr) {
            continue;
        }
        float world[16];
        cgltf_node_transform_world(&node, world);
        const glm::mat4 m = glm::make_mat4(world);
        const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(m)));

        KitPiece piece;
        piece.name = node.name;
        piece.boundsMin = glm::vec3(1e30f);
        piece.boundsMax = glm::vec3(-1e30f);

        for (cgltf_size p = 0; p < node.mesh->primitives_count; ++p) {
            const cgltf_primitive& prim = node.mesh->primitives[p];
            KitPiece::Part part;
            part.role = (prim.material && prim.material->name) ? prim.material->name : "Wand";

            const cgltf_accessor* posAcc = nullptr;
            const cgltf_accessor* nrmAcc = nullptr;
            for (cgltf_size a = 0; a < prim.attributes_count; ++a) {
                if (prim.attributes[a].type == cgltf_attribute_type_position) {
                    posAcc = prim.attributes[a].data;
                } else if (prim.attributes[a].type == cgltf_attribute_type_normal) {
                    nrmAcc = prim.attributes[a].data;
                }
            }
            if (posAcc == nullptr) {
                continue;
            }
            for (cgltf_size v = 0; v < posAcc->count; ++v) {
                glm::vec3 pos(0.0f);
                cgltf_accessor_read_float(posAcc, v, &pos.x, 3);
                pos = glm::vec3(m * glm::vec4(pos, 1.0f));
                glm::vec3 nrm(0.0f, 1.0f, 0.0f);
                if (nrmAcc) {
                    cgltf_accessor_read_float(nrmAcc, v, &nrm.x, 3);
                    nrm = glm::normalize(normalMatrix * nrm);
                }
                part.positions.push_back(pos);
                part.normals.push_back(nrm);
                piece.boundsMin = glm::min(piece.boundsMin, pos);
                piece.boundsMax = glm::max(piece.boundsMax, pos);
            }
            if (prim.indices) {
                for (cgltf_size i = 0; i < prim.indices->count; ++i) {
                    part.indices.push_back(static_cast<uint32_t>(cgltf_accessor_read_index(prim.indices, i)));
                }
            } else {
                for (cgltf_size i = 0; i < posAcc->count; ++i) {
                    part.indices.push_back(static_cast<uint32_t>(i));
                }
            }
            piece.parts.push_back(std::move(part));
        }
        pieces.push_back(std::move(piece));
    }
    cgltf_free(data);

    if (pieces.empty()) {
        error = "Kit enthält keine Bauteile: " + path;
        return false;
    }
    m_pieces = std::move(pieces);
    m_index.clear();
    for (size_t i = 0; i < m_pieces.size(); ++i) {
        m_index[m_pieces[i].name] = static_cast<int>(i);
    }
    return true;
}

const KitPiece* Kit::piece(const std::string& name) const {
    const int i = pieceIndex(name);
    return i >= 0 ? &m_pieces[static_cast<size_t>(i)] : nullptr;
}

int Kit::pieceIndex(const std::string& name) const {
    auto it = m_index.find(name);
    return it != m_index.end() ? it->second : -1;
}

MeshData Kit::buildMesh(const KitPiece& piece) const {
    MeshData mesh;
    for (const KitPiece::Part& part : piece.parts) {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        const Role r = roleFromName(part.role);
        const float role = static_cast<float>(r);
        // 0.5 = Laub/Nadeln (weiches, durchscheinendes Licht); 1.0 wäre Wolle (nur Hecken)
        const float wool = isFoliageRole(r) ? 0.5f : 0.0f;
        for (size_t i = 0; i < part.positions.size(); ++i) {
            mesh.vertices.push_back({part.positions[i], part.normals[i], glm::vec3(role, -1.0f, wool)});
        }
        for (uint32_t idx : part.indices) {
            mesh.indices.push_back(base + idx);
        }
    }
    return mesh;
}

} // namespace tt
