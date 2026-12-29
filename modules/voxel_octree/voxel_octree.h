/**************************************************************************/
/*  voxel_octree.h                                                        */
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

#pragma once

#include "scene/3d/node_3d.h"
#include "voxel_octree_data.h"

class ArrayMesh;
class MeshInstance3D;
class Viewport;

/// Node that stores a sparse octree of cubic voxels and renders it.
///
/// Each voxel can have a separate Texture2D per face. A plain Texture2D maps the whole face; an
/// AtlasTexture maps a region of an atlas texture, making it possible to use Godot's texture and
/// atlas resources directly for voxel face tiles.
class VoxelOctree : public Node3D {
	GDCLASS(VoxelOctree, Node3D);

public:
	enum Face {
		FACE_POS_X = 0,
		FACE_NEG_X = 1,
		FACE_POS_Y = 2,
		FACE_NEG_Y = 3,
		FACE_POS_Z = 4,
		FACE_NEG_Z = 5,
		FACE_COUNT = 6,
	};

	/// Controls optional pixel-art top face mapping. The pixel-art variants drop the middle half
	/// of the top face texture and stretch its outer quarters to compensate for the vertical
	/// foreshortening of a tilted orthographic camera, matching the original project's renderer.
	enum TopFaceMode {
		TOP_FACE_STANDARD = 0,
		TOP_FACE_PIXEL_ART_AUTO = 1,
		TOP_FACE_PIXEL_ART_ALONG_X = 2,
		TOP_FACE_PIXEL_ART_ALONG_Z = 3,
	};

private:
	enum InternalMeshVariant {
		MESH_STANDARD = 0,
		MESH_ALONG_Z = 1,
		MESH_ALONG_X = 2,
		MESH_VARIANT_COUNT = 3,
	};

	voxel_octree::OctreeData data;
	int voxel_size = 16;
	TopFaceMode top_face_mode = TOP_FACE_STANDARD;
	MeshInstance3D *mesh_instance = nullptr;
	Ref<ArrayMesh> mesh_variants[MESH_VARIANT_COUNT];
	int active_mesh_variant = MESH_STANDARD;
	bool mesh_dirty = true;
	bool rebuild_queued = false;

	void _queue_rebuild();
	void _rebuild_mesh();
	void _mark_changed();
	Ref<ArrayMesh> _build_mesh_variant(int p_variant);
	int _auto_top_face_variant() const;
	void _update_auto_top_face();
	void _update_process_mode();

public:
	void set_top_face_mode(TopFaceMode p_mode);
	TopFaceMode get_top_face_mode() const;

protected:
	static void _bind_methods();
	void _notification(int p_what);
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	void _get_property_list(List<PropertyInfo> *p_list) const;

public:
	static bool is_valid_voxel_size(int p_size);

	VoxelOctree();
	~VoxelOctree();

	void set_voxel_size(int p_size);
	int get_voxel_size() const;

	/// Returns true when set_voxel(coord, size) would succeed.
	bool can_set_voxel(const Vector3i &p_coord, int p_size) const;
	/// Places a voxel. When texture is valid it is assigned to all six faces.
	bool set_voxel(const Vector3i &p_coord, int p_size, const Ref<Texture2D> &p_texture = Ref<Texture2D>());
	bool erase_voxel(const Vector3i &p_coord, int p_size);
	bool has_voxel(const Vector3i &p_coord, int p_size) const;

	bool set_face_texture(const Vector3i &p_coord, int p_size, int p_face, const Ref<Texture2D> &p_texture);
	Ref<Texture2D> get_face_texture(const Vector3i &p_coord, int p_size, int p_face) const;
	bool clear_face_texture(const Vector3i &p_coord, int p_size, int p_face);
	std::array<Ref<Texture2D>, voxel_octree::FACE_COUNT> get_face_textures(const Vector3i &p_coord, int p_size) const;

	int get_voxel_count() const;
	bool is_empty() const;
	Array get_voxels() const;
	void clear();

	/// Casts a ray in node-local space.
	std::optional<voxel_octree::RayHit> raycast_local_hit(const Vector3 &p_origin, const Vector3 &p_direction) const;
	/// Script-facing raycast returning a Dictionary, or an empty Dictionary on a miss.
	Dictionary raycast_local(const Vector3 &p_origin, const Vector3 &p_direction) const;

	/// Returns the generated mesh, rebuilding it synchronously if needed.
	Ref<ArrayMesh> get_generated_mesh();

	/// Forces an immediate mesh rebuild.
	void rebuild_mesh();
};

VARIANT_ENUM_CAST(VoxelOctree::Face);
VARIANT_ENUM_CAST(VoxelOctree::TopFaceMode);
