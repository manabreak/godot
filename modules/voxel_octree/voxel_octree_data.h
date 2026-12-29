/**************************************************************************/
/*  voxel_octree_data.h                                                   */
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

#include "core/math/vector2.h"
#include "core/math/vector3.h"
#include "core/math/vector3i.h"
#include "core/templates/vector.h"
#include "scene/resources/texture.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace voxel_octree {

/// Number of fine voxel units that make up one world unit.
/// A voxel of size 16 therefore has a world-space side length of 1.0.
static constexpr real_t BASE_VOXEL_UNITS_PER_WORLD_UNIT = 16.0;

static constexpr int MIN_VOXEL_SIZE = 1;
static constexpr int MAX_VOXEL_SIZE = 64;
static constexpr int VALID_VOXEL_SIZES[] = { 1, 2, 4, 8, 16, 32, 64 };
static constexpr int VALID_VOXEL_SIZE_COUNT = 7;

static constexpr int FACE_COUNT = 6;

enum class Face : int {
	POS_X = 0,
	NEG_X = 1,
	POS_Y = 2,
	NEG_Y = 3,
	POS_Z = 4,
	NEG_Z = 5,
	COUNT = 6,
};

/// Integer cell coordinates at the cell's own voxel size.
/// A cell (coord, size) covers base voxel units
/// [coord * size, (coord + 1) * size) on each axis.
struct Cell {
	Vector3i coord;
	int size = 16;

	bool operator==(const Cell &p_other) const {
		return coord == p_other.coord && size == p_other.size;
	}
	bool operator!=(const Cell &p_other) const {
		return !(*this == p_other);
	}

	/// Minimum corner in world space.
	Vector3 min_corner_world() const;
	/// Maximum corner in world space.
	Vector3 max_corner_world() const;
	Vector3 center_world() const;
};

struct CellEntry {
	Cell cell;
	std::array<Ref<Texture2D>, FACE_COUNT> faces;
};

struct RayHit {
	Cell cell;
	/// World-space hit point on the face of the voxel.
	Vector3 position;
	/// Outward face normal in {-1, 0, 1}^3.
	Vector3i normal;
	/// Distance from the ray origin to the hit point in world units.
	real_t distance = 0.0;
};

/// Returns the face with the given outward normal, or nullopt if normal is not axis-aligned unit.
std::optional<Face> face_from_normal(const Vector3i &p_normal);
/// Returns the outward normal for the given face.
Vector3i face_normal(Face p_face);
/// Returns the face as a stable integer index, or -1 if invalid.
int face_index(Face p_face);

/// Sparse octree storing uniform cubes.
///
/// Each cell may either hold a voxel or contain child cells, never both. Setting a voxel is
/// rejected if an ancestor already holds a voxel or if any descendant holds one. Removing a voxel
/// prunes empty branches.
class OctreeData {
public:
	static bool is_valid_size(int p_size);

	OctreeData();
	~OctreeData();

	OctreeData(const OctreeData &) = delete;
	OctreeData &operator=(const OctreeData &) = delete;
	OctreeData(OctreeData &&) noexcept;
	OctreeData &operator=(OctreeData &&) noexcept;

	/// Returns true when set_voxel(cell) would succeed.
	bool can_set_voxel(const Cell &p_cell) const;

	/// Places a voxel. Returns false when the cell is out of bounds, the size is invalid, the
	/// cell already has a voxel, or the octree invariant would be violated.
	bool set_voxel(const Cell &p_cell);
	/// Removes the voxel stored exactly at the given cell. Returns false if there is none.
	bool erase_voxel(const Cell &p_cell);

	bool has_voxel(const Cell &p_cell) const;

	/// Reads the texture assigned to one face of an existing voxel.
	Ref<Texture2D> face_texture(const Cell &p_cell, Face p_face) const;
	/// Assigns a texture to one face of an existing voxel. A null texture clears the face.
	bool set_face_texture(const Cell &p_cell, Face p_face, const Ref<Texture2D> &p_texture);
	/// Removes a texture from one face of an existing voxel. Returns false if the voxel is missing.
	bool clear_face_texture(const Cell &p_cell, Face p_face);
	/// Returns all face textures for an existing voxel, or null refs when it does not exist.
	std::array<Ref<Texture2D>, FACE_COUNT> face_textures(const Cell &p_cell) const;

	size_t voxel_count() const;
	bool empty() const;
	Vector<CellEntry> cells() const;

	/// Casts a ray through the world-space voxel geometry and returns the nearest hit.
	std::optional<RayHit> raycast(const Vector3 &p_origin_world, const Vector3 &p_direction_world) const;

	void clear();

private:
	struct Node {
		bool has_voxel = false;
		bool has_faces = false;
		std::array<Ref<Texture2D>, FACE_COUNT> faces;
		std::array<std::unique_ptr<Node>, 8> children;
	};

	static constexpr int ROOT_LEVEL = 11;
	static constexpr int ROOT_SIZE = 1 << ROOT_LEVEL;
	static constexpr int ROOT_MIN = -(ROOT_SIZE / 2);

	Node *find_voxel_node(const Cell &p_cell);
	const Node *find_voxel_node(const Cell &p_cell) const;
	static bool has_children(const Node &p_node);
	static bool in_bounds(const Cell &p_cell);

	std::unique_ptr<Node> root;
};

/// Returns the cell adjacent to the hit face at the requested voxel size.
/// For the same size this is exactly coord + normal; for other sizes the hit point is moved just
/// outside the face and snapped to the requested size grid.
std::optional<Cell> adjacent_voxel_cell(const RayHit &p_hit, int p_size);

/// Returns the cell at the requested size that rests on the ground plane (y = 0) at world_point.
std::optional<Cell> ground_voxel_cell(const Vector3 &p_world_point, int p_size);

/// Computes the cells along a line between two cells at the same voxel size.
Vector<Cell> voxel_line_cells(const Cell &p_start, const Cell &p_end);

} // namespace voxel_octree
