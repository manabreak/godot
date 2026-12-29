/**************************************************************************/
/*  voxel_octree.cpp                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "voxel_octree.h"

#include "core/object/callable_mp.h"
#include "core/object/class_db.h"
#include "core/templates/hash_map.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/primitive_meshes.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/mesh.h"
#include "scene/resources/surface_tool.h"

namespace {

using namespace voxel_octree;

struct FaceDef {
	Vector3 normal;
	Vector3 corners[4];
};

// Corner order matches the project's voxel layout: (u, v) is (0,0), (1,0), (1,1), (0,1).
const FaceDef FACE_DEFS[FACE_COUNT] = {
	// +X
	{ Vector3(1, 0, 0), { Vector3(1, 0, 1), Vector3(1, 0, 0), Vector3(1, 1, 0), Vector3(1, 1, 1) } },
	// -X
	{ Vector3(-1, 0, 0), { Vector3(0, 0, 0), Vector3(0, 0, 1), Vector3(0, 1, 1), Vector3(0, 1, 0) } },
	// +Y
	{ Vector3(0, 1, 0), { Vector3(0, 1, 1), Vector3(1, 1, 1), Vector3(1, 1, 0), Vector3(0, 1, 0) } },
	// -Y
	{ Vector3(0, -1, 0), { Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(1, 0, 1), Vector3(0, 0, 1) } },
	// +Z
	{ Vector3(0, 0, 1), { Vector3(0, 0, 1), Vector3(1, 0, 1), Vector3(1, 1, 1), Vector3(0, 1, 1) } },
	// -Z
	{ Vector3(0, 0, -1), { Vector3(1, 0, 0), Vector3(0, 0, 0), Vector3(0, 1, 0), Vector3(1, 1, 0) } },
};

Color size_color(int p_size) {
	switch (p_size) {
		case 1:
			return Color(0.86, 0.36, 0.32);
		case 2:
			return Color(0.90, 0.54, 0.32);
		case 4:
			return Color(0.88, 0.76, 0.36);
		case 8:
			return Color(0.54, 0.78, 0.40);
		case 16:
			return Color(0.36, 0.68, 0.82);
		case 32:
			return Color(0.48, 0.52, 0.88);
		case 64:
			return Color(0.72, 0.46, 0.86);
		default:
			return Color(0.70, 0.72, 0.75);
	}
}

real_t face_shade(const Vector3 &p_normal) {
	if (p_normal.y > 0.5) {
		return 1.0;
	}
	if (p_normal.y < -0.5) {
		return 0.45;
	}
	if (Math::abs(p_normal.x) > 0.5) {
		return 0.80;
	}
	return 0.66;
}

struct ResolvedTile {
	Ref<Texture2D> atlas;
	Vector2 uv_min = Vector2(0, 0);
	Vector2 uv_max = Vector2(1, 1);
};

/// Resolves a Texture2D (possibly an AtlasTexture, including nested atlases) into the underlying
/// atlas texture and the normalized UV rectangle of the tile inside it.
ResolvedTile resolve_tile(const Ref<Texture2D> &p_texture) {
	ResolvedTile resolved;
	resolved.atlas = p_texture;
	if (p_texture.is_null()) {
		return resolved;
	}

	Ref<Texture2D> current = p_texture;
	Vector2 norm_min(0, 0);
	Vector2 norm_max(1, 1);
	int depth = 0;
	while (depth < 8) {
		Ref<AtlasTexture> atlas_texture = current;
		if (atlas_texture.is_null()) {
			break;
		}
		const Ref<Texture2D> base = atlas_texture->get_atlas();
		if (base.is_null()) {
			break;
		}
		Rect2 region = atlas_texture->get_region();
		const real_t base_width = real_t(base->get_width());
		const real_t base_height = real_t(base->get_height());
		if (base_width <= 0.0 || base_height <= 0.0) {
			break;
		}
		if (region.size.x == 0.0) {
			region.size.x = base_width;
		}
		if (region.size.y == 0.0) {
			region.size.y = base_height;
		}
		const Vector2 region_min(region.position.x / base_width, region.position.y / base_height);
		const Vector2 region_size(region.size.x / base_width, region.size.y / base_height);
		const Vector2 old_min = norm_min;
		const Vector2 old_max = norm_max;
		norm_min = region_min + old_min * region_size;
		norm_max = region_min + old_max * region_size;
		current = base;
		++depth;
	}

	resolved.atlas = current;
	resolved.uv_min = norm_min;
	resolved.uv_max = norm_max;
	return resolved;
}

struct SurfaceBatch {
	Ref<Texture2D> atlas;
	PackedVector3Array vertices;
	PackedVector3Array normals;
	PackedVector2Array uvs;
	PackedColorArray colors;
	PackedInt32Array indices;
};

Array encode_voxels(const Vector<CellEntry> &p_entries) {
	Array cells;
	cells.resize(p_entries.size());
	for (int i = 0; i < p_entries.size(); ++i) {
		const CellEntry &entry = p_entries[i];
		Dictionary dict;
		dict["coord"] = entry.cell.coord;
		dict["size"] = entry.cell.size;
		Array faces;
		faces.resize(FACE_COUNT);
		for (int face = 0; face < FACE_COUNT; ++face) {
			if (entry.faces[face].is_valid()) {
				faces[face] = entry.faces[face];
			} else {
				faces[face] = Variant();
			}
		}
		dict["faces"] = faces;
		cells[i] = dict;
	}
	return cells;
}

} // namespace

bool VoxelOctree::is_valid_voxel_size(int p_size) {
	return OctreeData::is_valid_size(p_size);
}

VoxelOctree::VoxelOctree() = default;

VoxelOctree::~VoxelOctree() = default;

void VoxelOctree::_bind_methods() {
	ClassDB::bind_static_method("VoxelOctree", D_METHOD("is_valid_voxel_size", "size"), &VoxelOctree::is_valid_voxel_size);
	ClassDB::bind_method(D_METHOD("set_voxel_size", "size"), &VoxelOctree::set_voxel_size);
	ClassDB::bind_method(D_METHOD("get_voxel_size"), &VoxelOctree::get_voxel_size);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "voxel_size", PROPERTY_HINT_ENUM, "1:1,2:2,4:4,8:8,16:16,32:32,64:64"), "set_voxel_size", "get_voxel_size");

	ClassDB::bind_method(D_METHOD("set_top_face_mode", "mode"), &VoxelOctree::set_top_face_mode);
	ClassDB::bind_method(D_METHOD("get_top_face_mode"), &VoxelOctree::get_top_face_mode);
	ADD_PROPERTY(PropertyInfo(Variant::INT, "top_face_mode", PROPERTY_HINT_ENUM, "Standard,Pixel Art (Auto),Pixel Art (Along X),Pixel Art (Along Z)"), "set_top_face_mode", "get_top_face_mode");

	ClassDB::bind_method(D_METHOD("can_set_voxel", "coord", "size"), &VoxelOctree::can_set_voxel);
	ClassDB::bind_method(D_METHOD("set_voxel", "coord", "size", "texture"), &VoxelOctree::set_voxel, DEFVAL(Ref<Texture2D>()));
	ClassDB::bind_method(D_METHOD("erase_voxel", "coord", "size"), &VoxelOctree::erase_voxel);
	ClassDB::bind_method(D_METHOD("has_voxel", "coord", "size"), &VoxelOctree::has_voxel);

	ClassDB::bind_method(D_METHOD("set_face_texture", "coord", "size", "face", "texture"), &VoxelOctree::set_face_texture);
	ClassDB::bind_method(D_METHOD("get_face_texture", "coord", "size", "face"), &VoxelOctree::get_face_texture);
	ClassDB::bind_method(D_METHOD("clear_face_texture", "coord", "size", "face"), &VoxelOctree::clear_face_texture);

	ClassDB::bind_method(D_METHOD("get_voxel_count"), &VoxelOctree::get_voxel_count);
	ClassDB::bind_method(D_METHOD("is_empty"), &VoxelOctree::is_empty);
	ClassDB::bind_method(D_METHOD("get_voxels"), &VoxelOctree::get_voxels);
	ClassDB::bind_method(D_METHOD("clear"), &VoxelOctree::clear);
	ClassDB::bind_method(D_METHOD("raycast_local", "origin", "direction"), &VoxelOctree::raycast_local);

	ClassDB::bind_method(D_METHOD("get_generated_mesh"), &VoxelOctree::get_generated_mesh);
	ClassDB::bind_method(D_METHOD("rebuild_mesh"), &VoxelOctree::rebuild_mesh);

	BIND_ENUM_CONSTANT(FACE_POS_X);
	BIND_ENUM_CONSTANT(FACE_NEG_X);
	BIND_ENUM_CONSTANT(FACE_POS_Y);
	BIND_ENUM_CONSTANT(FACE_NEG_Y);
	BIND_ENUM_CONSTANT(FACE_POS_Z);
	BIND_ENUM_CONSTANT(FACE_NEG_Z);
	BIND_ENUM_CONSTANT(FACE_COUNT);

	BIND_ENUM_CONSTANT(TOP_FACE_STANDARD);
	BIND_ENUM_CONSTANT(TOP_FACE_PIXEL_ART_AUTO);
	BIND_ENUM_CONSTANT(TOP_FACE_PIXEL_ART_ALONG_X);
	BIND_ENUM_CONSTANT(TOP_FACE_PIXEL_ART_ALONG_Z);

	ADD_SIGNAL(MethodInfo("changed"));
}

void VoxelOctree::_notification(int p_what) {
	switch (p_what) {
		case NOTIFICATION_POSTINITIALIZE: {
			if (mesh_instance == nullptr) {
				mesh_instance = memnew(MeshInstance3D);
				mesh_instance->set_name("VoxelMesh");
				add_child(mesh_instance, false, INTERNAL_MODE_BACK);
			}
			mesh_dirty = true;
		} break;
		case NOTIFICATION_ENTER_TREE: {
			_update_process_mode();
			if (mesh_dirty) {
				_queue_rebuild();
			}
		} break;
		case NOTIFICATION_EXIT_TREE: {
			rebuild_queued = false;
			set_process(false);
		} break;
		case NOTIFICATION_PROCESS: {
			_update_auto_top_face();
		} break;
		default:
			break;
	}
}

bool VoxelOctree::_set(const StringName &p_name, const Variant &p_value) {
	if (p_name == "voxel_data") {
		data.clear();
		if (p_value.get_type() == Variant::ARRAY) {
			const Array cells = p_value;
			for (int i = 0; i < cells.size(); ++i) {
				if (cells[i].get_type() != Variant::DICTIONARY) {
					continue;
				}
				const Dictionary dict = cells[i];
				const Vector3i coord = dict.get("coord", Vector3i());
				const int size = dict.get("size", voxel_size);
				const Cell cell{ coord, size };
				if (!data.set_voxel(cell)) {
					continue;
				}
				if (dict.has("faces")) {
					const Variant faces_variant = dict["faces"];
					if (faces_variant.get_type() == Variant::ARRAY) {
						const Array faces = faces_variant;
						for (int face = 0; face < FACE_COUNT && face < faces.size(); ++face) {
							if (faces[face].get_type() == Variant::OBJECT) {
								const Ref<Texture2D> texture = faces[face];
								if (texture.is_valid()) {
									data.set_face_texture(cell, static_cast<voxel_octree::Face>(face), texture);
								}
							}
						}
					}
				}
			}
		}
		_mark_changed();
		return true;
	}
	return false;
}

bool VoxelOctree::_get(const StringName &p_name, Variant &r_ret) const {
	if (p_name == "voxel_data") {
		r_ret = encode_voxels(data.cells());
		return true;
	}
	return false;
}

void VoxelOctree::_get_property_list(List<PropertyInfo> *p_list) const {
	p_list->push_back(PropertyInfo(Variant::ARRAY, "voxel_data", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_STORAGE));
}

void VoxelOctree::_queue_rebuild() {
	mesh_dirty = true;
	if (!is_inside_tree()) {
		return;
	}
	if (!rebuild_queued) {
		rebuild_queued = true;
		callable_mp(this, &VoxelOctree::_rebuild_mesh).call_deferred();
	}
}

void VoxelOctree::_mark_changed() {
	_queue_rebuild();
	emit_signal(SNAME("changed"));
}

Ref<ArrayMesh> VoxelOctree::_build_mesh_variant(int p_variant) {
	Ref<ArrayMesh> mesh;
	mesh.instantiate();
	const Vector<CellEntry> entries = data.cells();
	if (entries.is_empty()) {
		return mesh;
	}

	Vector<SurfaceBatch> batches;
	HashMap<uint64_t, int> batch_indices;

	const auto get_batch = [&](const Ref<Texture2D> &p_atlas) -> SurfaceBatch & {
		const uint64_t key = p_atlas.is_valid() ? uint64_t(reinterpret_cast<uintptr_t>(p_atlas.ptr())) : 0;
		const int *existing = batch_indices.getptr(key);
		if (existing != nullptr) {
			return batches.ptrw()[*existing];
		}
		const int index = batches.size();
		batches.push_back(SurfaceBatch{});
		batches.ptrw()[index].atlas = p_atlas;
		batch_indices.insert(key, index);
		return batches.ptrw()[index];
	};

	for (const CellEntry &entry : entries) {
		const Vector3 min_corner = entry.cell.min_corner_world();
		const Vector3 side = entry.cell.max_corner_world() - min_corner;
		for (int face_index = 0; face_index < FACE_COUNT; ++face_index) {
			const FaceDef &face = FACE_DEFS[face_index];
			const Ref<Texture2D> face_texture = entry.faces[face_index];
			const bool has_texture = face_texture.is_valid();
			ResolvedTile resolved;
			if (has_texture) {
				resolved = resolve_tile(face_texture);
			}
			SurfaceBatch &batch = get_batch(has_texture ? resolved.atlas : Ref<Texture2D>());
			const real_t shade = face_shade(face.normal);
			Color vertex_color;
			if (has_texture) {
				vertex_color = Color(shade, shade, shade, 1.0);
			} else {
				const Color base_color = size_color(entry.cell.size);
				vertex_color = Color(base_color.r * shade, base_color.g * shade, base_color.b * shade, 1.0);
			}

			const auto tile_uv = [&](const Vector2 &p_uv) -> Vector2 {
				if (!has_texture) {
					return p_uv;
				}
				return resolved.uv_min + (resolved.uv_max - resolved.uv_min) * p_uv;
			};

			const auto append_quad = [&](const Vector3 &p0, const Vector3 &p1, const Vector3 &p2, const Vector3 &p3, const Vector2 &uv0, const Vector2 &uv1, const Vector2 &uv2, const Vector2 &uv3) {
				const int base_vertex = batch.vertices.size();
				batch.vertices.push_back(p0);
				batch.vertices.push_back(p1);
				batch.vertices.push_back(p2);
				batch.vertices.push_back(p3);
				for (int i = 0; i < 4; ++i) {
					batch.normals.push_back(face.normal);
					batch.colors.push_back(vertex_color);
				}
				batch.uvs.push_back(uv0);
				batch.uvs.push_back(uv1);
				batch.uvs.push_back(uv2);
				batch.uvs.push_back(uv3);
				// Godot uses clockwise front faces; reverse the corner order for that winding.
				batch.indices.push_back(base_vertex + 0);
				batch.indices.push_back(base_vertex + 2);
				batch.indices.push_back(base_vertex + 1);
				batch.indices.push_back(base_vertex + 0);
				batch.indices.push_back(base_vertex + 3);
				batch.indices.push_back(base_vertex + 2);
			};

			if (face_index == FACE_POS_Y && p_variant != MESH_STANDARD) {
				const Vector3 corner_00 = min_corner + face.corners[0] * side;
				const Vector3 corner_10 = min_corner + face.corners[1] * side;
				const Vector3 corner_11 = min_corner + face.corners[2] * side;
				const Vector3 corner_01 = min_corner + face.corners[3] * side;
				const auto position_at = [&](real_t u, real_t v) -> Vector3 {
					return (corner_00.lerp(corner_10, u)).lerp(corner_01.lerp(corner_11, u), v);
				};
				if (p_variant == MESH_ALONG_Z) {
					// Geometry V 0..0.5 -> texture V 1..0.75, geometry V 0.5..1 -> texture V 0.25..0.
					for (int half = 0; half < 2; ++half) {
						const real_t geom_min = half == 0 ? 0.0 : 0.5;
						const real_t geom_max = half == 0 ? 0.5 : 1.0;
						const real_t tex_min = half == 0 ? 1.0 : 0.25;
						const real_t tex_max = half == 0 ? 0.75 : 0.0;
						append_quad(position_at(0.0, geom_min), position_at(1.0, geom_min), position_at(1.0, geom_max), position_at(0.0, geom_max),
								tile_uv(Vector2(0.0, tex_min)), tile_uv(Vector2(1.0, tex_min)), tile_uv(Vector2(1.0, tex_max)), tile_uv(Vector2(0.0, tex_max)));
					}
				} else {
					// Geometry U 0..0.5 -> texture U 0..0.25, geometry U 0.5..1 -> texture U 0.75..1.
					for (int half = 0; half < 2; ++half) {
						const real_t geom_min = half == 0 ? 0.0 : 0.5;
						const real_t geom_max = half == 0 ? 0.5 : 1.0;
						const real_t tex_min = half == 0 ? 0.0 : 0.75;
						const real_t tex_max = half == 0 ? 0.25 : 1.0;
						append_quad(position_at(geom_min, 0.0), position_at(geom_max, 0.0), position_at(geom_max, 1.0), position_at(geom_min, 1.0),
								tile_uv(Vector2(tex_min, 1.0)), tile_uv(Vector2(tex_max, 1.0)), tile_uv(Vector2(tex_max, 0.0)), tile_uv(Vector2(tex_min, 0.0)));
					}
				}
			} else {
				Vector3 positions[4];
				Vector2 uvs[4];
				for (int corner = 0; corner < 4; ++corner) {
					positions[corner] = min_corner + face.corners[corner] * side;
					const real_t u = (corner == 1 || corner == 2) ? 1.0 : 0.0;
					// Godot texture V coordinates start at the top-left, while corners 2/3 are the
					// geometric top of the face. Use V=0 there so textures are upright.
					const real_t v = (corner >= 2) ? 0.0 : 1.0;
					uvs[corner] = tile_uv(Vector2(u, v));
				}
				append_quad(positions[0], positions[1], positions[2], positions[3], uvs[0], uvs[1], uvs[2], uvs[3]);
			}
		}
	}

	for (const SurfaceBatch &batch : batches) {
		Array arrays;
		arrays.resize(Mesh::ARRAY_MAX);
		arrays[Mesh::ARRAY_VERTEX] = batch.vertices;
		arrays[Mesh::ARRAY_NORMAL] = batch.normals;
		arrays[Mesh::ARRAY_TEX_UV] = batch.uvs;
		arrays[Mesh::ARRAY_COLOR] = batch.colors;
		arrays[Mesh::ARRAY_INDEX] = batch.indices;
		mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
		const int surface = mesh->get_surface_count() - 1;

		Ref<StandardMaterial3D> material;
		material.instantiate();
		material->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
		material->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
		material->set_roughness(1.0);
		material->set_specular(0.0);
		if (batch.atlas.is_valid()) {
			material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, batch.atlas);
		}
		mesh->surface_set_material(surface, material);
	}

	return mesh;
}

int VoxelOctree::_auto_top_face_variant() const {
	if (!is_inside_tree()) {
		return MESH_ALONG_Z;
	}
	Viewport *viewport = get_viewport();
	if (viewport == nullptr) {
		return MESH_ALONG_Z;
	}
	Camera3D *camera = viewport->get_camera_3d();
	if (camera == nullptr) {
		return MESH_ALONG_Z;
	}
	const Basis basis = get_global_transform().basis;
	if (Math::abs(basis.determinant()) < 1.0e-9) {
		return MESH_ALONG_Z;
	}
	const Vector3 world_forward = -camera->get_global_transform().basis.get_column(Vector3::AXIS_Z);
	const Vector3 local_forward = basis.inverse().xform(world_forward);
	return Math::abs(local_forward.z) >= Math::abs(local_forward.x) ? MESH_ALONG_Z : MESH_ALONG_X;
}

void VoxelOctree::_update_auto_top_face() {
	if (top_face_mode != TOP_FACE_PIXEL_ART_AUTO) {
		return;
	}
	const int desired = _auto_top_face_variant();
	if (desired == active_mesh_variant || mesh_variants[desired].is_null()) {
		return;
	}
	active_mesh_variant = desired;
	if (mesh_instance != nullptr) {
		mesh_instance->set_mesh(mesh_variants[desired]);
	}
}

void VoxelOctree::_update_process_mode() {
	set_process(top_face_mode == TOP_FACE_PIXEL_ART_AUTO && is_inside_tree());
}

void VoxelOctree::_rebuild_mesh() {
	rebuild_queued = false;
	if (!mesh_dirty) {
		return;
	}
	mesh_dirty = false;
	if (mesh_instance == nullptr) {
		return;
	}

	for (int i = 0; i < MESH_VARIANT_COUNT; ++i) {
		mesh_variants[i] = Ref<ArrayMesh>();
	}
	switch (top_face_mode) {
		case TOP_FACE_STANDARD:
			mesh_variants[MESH_STANDARD] = _build_mesh_variant(MESH_STANDARD);
			active_mesh_variant = MESH_STANDARD;
			break;
		case TOP_FACE_PIXEL_ART_ALONG_X:
			mesh_variants[MESH_ALONG_X] = _build_mesh_variant(MESH_ALONG_X);
			active_mesh_variant = MESH_ALONG_X;
			break;
		case TOP_FACE_PIXEL_ART_ALONG_Z:
			mesh_variants[MESH_ALONG_Z] = _build_mesh_variant(MESH_ALONG_Z);
			active_mesh_variant = MESH_ALONG_Z;
			break;
		case TOP_FACE_PIXEL_ART_AUTO:
			mesh_variants[MESH_ALONG_Z] = _build_mesh_variant(MESH_ALONG_Z);
			mesh_variants[MESH_ALONG_X] = _build_mesh_variant(MESH_ALONG_X);
			active_mesh_variant = _auto_top_face_variant();
			if (mesh_variants[active_mesh_variant].is_null()) {
				active_mesh_variant = MESH_ALONG_Z;
			}
			break;
	}
	mesh_instance->set_mesh(mesh_variants[active_mesh_variant]);
}

void VoxelOctree::set_top_face_mode(TopFaceMode p_mode) {
	if (int(p_mode) < int(TOP_FACE_STANDARD) || int(p_mode) > int(TOP_FACE_PIXEL_ART_ALONG_Z)) {
		ERR_FAIL_MSG("Invalid top face mode.");
	}
	if (top_face_mode == p_mode) {
		return;
	}
	top_face_mode = p_mode;
	_update_process_mode();
	_mark_changed();
}

VoxelOctree::TopFaceMode VoxelOctree::get_top_face_mode() const {
	return top_face_mode;
}

void VoxelOctree::set_voxel_size(int p_size) {
	if (!OctreeData::is_valid_size(p_size)) {
		ERR_FAIL_MSG(vformat("Invalid voxel size %d. Valid sizes are 1, 2, 4, 8, 16, 32 and 64.", p_size));
	}
	if (voxel_size == p_size) {
		return;
	}
	voxel_size = p_size;
	emit_signal(SNAME("changed"));
}

int VoxelOctree::get_voxel_size() const {
	return voxel_size;
}

bool VoxelOctree::can_set_voxel(const Vector3i &p_coord, int p_size) const {
	return data.can_set_voxel(Cell{ p_coord, p_size });
}

bool VoxelOctree::set_voxel(const Vector3i &p_coord, int p_size, const Ref<Texture2D> &p_texture) {
	const Cell cell{ p_coord, p_size };
	if (!data.set_voxel(cell)) {
		return false;
	}
	if (p_texture.is_valid()) {
		for (int face = 0; face < FACE_COUNT; ++face) {
			data.set_face_texture(cell, static_cast<voxel_octree::Face>(face), p_texture);
		}
	}
	_mark_changed();
	return true;
}

bool VoxelOctree::erase_voxel(const Vector3i &p_coord, int p_size) {
	if (!data.erase_voxel(Cell{ p_coord, p_size })) {
		return false;
	}
	_mark_changed();
	return true;
}

bool VoxelOctree::has_voxel(const Vector3i &p_coord, int p_size) const {
	return data.has_voxel(Cell{ p_coord, p_size });
}

bool VoxelOctree::set_face_texture(const Vector3i &p_coord, int p_size, int p_face, const Ref<Texture2D> &p_texture) {
	if (p_face < 0 || p_face >= FACE_COUNT) {
		return false;
	}
	const Cell cell{ p_coord, p_size };
	const bool changed = data.set_face_texture(cell, static_cast<voxel_octree::Face>(p_face), p_texture);
	if (changed) {
		_mark_changed();
	}
	return changed;
}

Ref<Texture2D> VoxelOctree::get_face_texture(const Vector3i &p_coord, int p_size, int p_face) const {
	if (p_face < 0 || p_face >= FACE_COUNT) {
		return Ref<Texture2D>();
	}
	return data.face_texture(Cell{ p_coord, p_size }, static_cast<voxel_octree::Face>(p_face));
}

bool VoxelOctree::clear_face_texture(const Vector3i &p_coord, int p_size, int p_face) {
	if (p_face < 0 || p_face >= FACE_COUNT) {
		return false;
	}
	const bool changed = data.clear_face_texture(Cell{ p_coord, p_size }, static_cast<voxel_octree::Face>(p_face));
	if (changed) {
		_mark_changed();
	}
	return changed;
}

std::array<Ref<Texture2D>, voxel_octree::FACE_COUNT> VoxelOctree::get_face_textures(const Vector3i &p_coord, int p_size) const {
	return data.face_textures(Cell{ p_coord, p_size });
}

int VoxelOctree::get_voxel_count() const {
	return int(data.voxel_count());
}

bool VoxelOctree::is_empty() const {
	return data.empty();
}

Array VoxelOctree::get_voxels() const {
	return encode_voxels(data.cells());
}

void VoxelOctree::clear() {
	if (data.empty()) {
		return;
	}
	data.clear();
	_mark_changed();
}

std::optional<voxel_octree::RayHit> VoxelOctree::raycast_local_hit(const Vector3 &p_origin, const Vector3 &p_direction) const {
	return data.raycast(p_origin, p_direction);
}

Dictionary VoxelOctree::raycast_local(const Vector3 &p_origin, const Vector3 &p_direction) const {
	const std::optional<RayHit> hit = data.raycast(p_origin, p_direction);
	if (!hit) {
		return Dictionary();
	}
	Dictionary result;
	result["coord"] = hit->cell.coord;
	result["size"] = hit->cell.size;
	result["position"] = hit->position;
	result["normal"] = hit->normal;
	result["distance"] = hit->distance;
	return result;
}

Ref<ArrayMesh> VoxelOctree::get_generated_mesh() {
	if (mesh_dirty && mesh_instance != nullptr) {
		_rebuild_mesh();
	}
	if (mesh_instance == nullptr) {
		return Ref<ArrayMesh>();
	}
	return mesh_instance->get_mesh();
}

void VoxelOctree::rebuild_mesh() {
	mesh_dirty = true;
	_rebuild_mesh();
}
