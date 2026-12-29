/**************************************************************************/
/*  voxel_octree_data.cpp                                                 */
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

#include "voxel_octree_data.h"

#include "core/math/math_funcs.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace voxel_octree {

namespace {

int voxel_level(int p_size) {
	int level = 0;
	while ((uint32_t(1) << uint32_t(level)) < uint32_t(p_size)) {
		++level;
	}
	return level;
}

int half_size(int p_level) {
	return int(uint32_t(1) << uint32_t(p_level - 1));
}

Vector3i child_bits_from_index(int p_index) {
	const uint32_t bits = uint32_t(p_index);
	return Vector3i(int(bits & 1U), int((bits >> 1U) & 1U), int((bits >> 2U) & 1U));
}

Vector3i cell_min_base(const Cell &p_cell) {
	return Vector3i(p_cell.coord.x * p_cell.size, p_cell.coord.y * p_cell.size, p_cell.coord.z * p_cell.size);
}

int child_index(const Vector3i &p_bits) {
	const uint32_t x = uint32_t(p_bits.x);
	const uint32_t y = uint32_t(p_bits.y);
	const uint32_t z = uint32_t(p_bits.z);
	return int(x | (y << 1U) | (z << 2U));
}

Vector3i child_bits(const Vector3i &p_origin, int p_half, const Vector3i &p_target) {
	const Vector3i rel = p_target - p_origin;
	return Vector3i(rel.x >= p_half ? 1 : 0, rel.y >= p_half ? 1 : 0, rel.z >= p_half ? 1 : 0);
}

bool intersect_aabb(const Vector3 &p_origin, const Vector3 &p_direction, const Vector3 &p_min_corner, const Vector3 &p_max_corner, real_t p_max_t, real_t &r_out_t, Vector3i &r_out_normal) {
	real_t t_min = 0.0;
	real_t t_max = p_max_t;
	int hit_axis = -1;
	int hit_sign = 0;

	for (int axis = 0; axis < 3; ++axis) {
		if (Math::abs(p_direction[axis]) < 1.0e-8) {
			if (p_origin[axis] < p_min_corner[axis] || p_origin[axis] > p_max_corner[axis]) {
				return false;
			}
			continue;
		}
		const real_t inv = 1.0 / p_direction[axis];
		real_t t1 = (p_min_corner[axis] - p_origin[axis]) * inv;
		real_t t2 = (p_max_corner[axis] - p_origin[axis]) * inv;
		if (t1 > t2) {
			std::swap(t1, t2);
		}
		if (t1 > t_min) {
			t_min = t1;
			hit_axis = axis;
			hit_sign = p_direction[axis] > 0.0 ? -1 : 1;
		}
		t_max = t2 < t_max ? t2 : t_max;
		if (t_min > t_max) {
			return false;
		}
	}

	if (t_max < 0.0) {
		return false;
	}
	r_out_t = t_min;
	r_out_normal = Vector3i(0, 0, 0);
	if (hit_axis >= 0) {
		r_out_normal[hit_axis] = hit_sign;
	}
	return true;
}

bool is_valid_face(Face p_face) {
	return int(p_face) >= 0 && int(p_face) < FACE_COUNT;
}

} // namespace

bool OctreeData::is_valid_size(int p_size) {
	for (int valid_size : VALID_VOXEL_SIZES) {
		if (valid_size == p_size) {
			return true;
		}
	}
	return false;
}

Vector3 Cell::min_corner_world() const {
	const real_t scale = real_t(size) / BASE_VOXEL_UNITS_PER_WORLD_UNIT;
	return Vector3(real_t(coord.x), real_t(coord.y), real_t(coord.z)) * scale;
}

Vector3 Cell::max_corner_world() const {
	const real_t side = real_t(size) / BASE_VOXEL_UNITS_PER_WORLD_UNIT;
	return min_corner_world() + Vector3(side, side, side);
}

Vector3 Cell::center_world() const {
	return (min_corner_world() + max_corner_world()) * 0.5;
}

std::optional<Face> face_from_normal(const Vector3i &p_normal) {
	for (int index = 0; index < FACE_COUNT; ++index) {
		const Face face = static_cast<Face>(index);
		if (face_normal(face) == p_normal) {
			return face;
		}
	}
	return std::nullopt;
}

Vector3i face_normal(Face p_face) {
	switch (p_face) {
		case Face::POS_X:
			return Vector3i(1, 0, 0);
		case Face::NEG_X:
			return Vector3i(-1, 0, 0);
		case Face::POS_Y:
			return Vector3i(0, 1, 0);
		case Face::NEG_Y:
			return Vector3i(0, -1, 0);
		case Face::POS_Z:
			return Vector3i(0, 0, 1);
		case Face::NEG_Z:
		case Face::COUNT:
			return Vector3i(0, 0, -1);
	}
	return Vector3i(0, 0, -1);
}

int face_index(Face p_face) {
	return static_cast<int>(p_face);
}

OctreeData::OctreeData() :
		root(std::make_unique<Node>()) {}

OctreeData::~OctreeData() = default;

OctreeData::OctreeData(OctreeData &&p_other) noexcept :
		root(std::move(p_other.root)) {}

OctreeData &OctreeData::operator=(OctreeData &&p_other) noexcept {
	if (this != &p_other) {
		root = std::move(p_other.root);
	}
	return *this;
}

bool OctreeData::has_children(const Node &p_node) {
	for (const std::unique_ptr<Node> &child : p_node.children) {
		if (child != nullptr) {
			return true;
		}
	}
	return false;
}

bool OctreeData::in_bounds(const Cell &p_cell) {
	if (!is_valid_size(p_cell.size)) {
		return false;
	}
	const int64_t min_x = int64_t(p_cell.coord.x) * p_cell.size;
	const int64_t min_y = int64_t(p_cell.coord.y) * p_cell.size;
	const int64_t min_z = int64_t(p_cell.coord.z) * p_cell.size;
	const int64_t max_x = min_x + p_cell.size;
	const int64_t max_y = min_y + p_cell.size;
	const int64_t max_z = min_z + p_cell.size;
	return min_x >= ROOT_MIN && min_y >= ROOT_MIN && min_z >= ROOT_MIN &&
			max_x <= ROOT_MIN + ROOT_SIZE && max_y <= ROOT_MIN + ROOT_SIZE && max_z <= ROOT_MIN + ROOT_SIZE;
}

bool OctreeData::can_set_voxel(const Cell &p_cell) const {
	if (!in_bounds(p_cell)) {
		return false;
	}
	const int target_level = voxel_level(p_cell.size);
	const Vector3i target_min = cell_min_base(p_cell);

	const Node *const_node = root.get();
	int level = ROOT_LEVEL;
	Vector3i origin(ROOT_MIN, ROOT_MIN, ROOT_MIN);
	bool path_exists = true;
	while (level > target_level) {
		if (const_node->has_voxel) {
			return false;
		}
		const int half = half_size(level);
		const Vector3i bits = child_bits(origin, half, target_min);
		const int index = child_index(bits);
		const Node *child = const_node->children[size_t(index)].get();
		if (child == nullptr) {
			path_exists = false;
			break;
		}
		origin += bits * half;
		const_node = child;
		--level;
	}
	if (path_exists && (const_node->has_voxel || has_children(*const_node))) {
		return false;
	}
	return true;
}

bool OctreeData::set_voxel(const Cell &p_cell) {
	if (!can_set_voxel(p_cell)) {
		return false;
	}
	const int target_level = voxel_level(p_cell.size);
	const Vector3i target_min = cell_min_base(p_cell);

	Node *node = root.get();
	int level = ROOT_LEVEL;
	Vector3i origin(ROOT_MIN, ROOT_MIN, ROOT_MIN);
	while (level > target_level) {
		const int half = half_size(level);
		const Vector3i bits = child_bits(origin, half, target_min);
		const int index = child_index(bits);
		std::unique_ptr<Node> &child = node->children[size_t(index)];
		if (child == nullptr) {
			child = std::make_unique<Node>();
		}
		node = child.get();
		origin += bits * half;
		--level;
	}

	node->has_voxel = true;
	node->has_faces = false;
	for (Ref<Texture2D> &texture : node->faces) {
		texture = Ref<Texture2D>();
	}
	return true;
}

OctreeData::Node *OctreeData::find_voxel_node(const Cell &p_cell) {
	if (!in_bounds(p_cell)) {
		return nullptr;
	}
	const int target_level = voxel_level(p_cell.size);
	const Vector3i target_min = cell_min_base(p_cell);
	Node *node = root.get();
	int level = ROOT_LEVEL;
	Vector3i origin(ROOT_MIN, ROOT_MIN, ROOT_MIN);
	while (level > target_level) {
		if (node == nullptr || node->has_voxel) {
			return nullptr;
		}
		const int half = half_size(level);
		const Vector3i bits = child_bits(origin, half, target_min);
		node = node->children[size_t(child_index(bits))].get();
		origin += bits * half;
		--level;
	}
	if (node == nullptr || origin != target_min || !node->has_voxel) {
		return nullptr;
	}
	return node;
}

const OctreeData::Node *OctreeData::find_voxel_node(const Cell &p_cell) const {
	return const_cast<OctreeData *>(this)->find_voxel_node(p_cell);
}

Ref<Texture2D> OctreeData::face_texture(const Cell &p_cell, Face p_face) const {
	if (!is_valid_face(p_face)) {
		return Ref<Texture2D>();
	}
	const Node *node = find_voxel_node(p_cell);
	if (node == nullptr || !node->has_faces) {
		return Ref<Texture2D>();
	}
	return node->faces[size_t(face_index(p_face))];
}

bool OctreeData::set_face_texture(const Cell &p_cell, Face p_face, const Ref<Texture2D> &p_texture) {
	if (!is_valid_face(p_face)) {
		return false;
	}
	Node *node = find_voxel_node(p_cell);
	if (node == nullptr) {
		return false;
	}
	if (p_texture.is_null()) {
		return clear_face_texture(p_cell, p_face);
	}
	node->faces[size_t(face_index(p_face))] = p_texture;
	node->has_faces = true;
	return true;
}

bool OctreeData::clear_face_texture(const Cell &p_cell, Face p_face) {
	if (!is_valid_face(p_face)) {
		return false;
	}
	Node *node = find_voxel_node(p_cell);
	if (node == nullptr) {
		return false;
	}
	if (!node->has_faces) {
		return true;
	}
	node->faces[size_t(face_index(p_face))] = Ref<Texture2D>();
	bool any_face = false;
	for (const Ref<Texture2D> &texture : node->faces) {
		if (texture.is_valid()) {
			any_face = true;
			break;
		}
	}
	node->has_faces = any_face;
	return true;
}

std::array<Ref<Texture2D>, FACE_COUNT> OctreeData::face_textures(const Cell &p_cell) const {
	static const std::array<Ref<Texture2D>, FACE_COUNT> empty_faces;
	const Node *node = find_voxel_node(p_cell);
	if (node == nullptr || !node->has_faces) {
		return empty_faces;
	}
	return node->faces;
}

bool OctreeData::erase_voxel(const Cell &p_cell) {
	if (!in_bounds(p_cell)) {
		return false;
	}
	const int target_level = voxel_level(p_cell.size);
	const Vector3i target_min = cell_min_base(p_cell);
	bool removed = false;

	// Returns true when the node is empty and can be pruned from its parent.
	const auto erase_recursive = [&](auto &self, std::unique_ptr<Node> &p_node_ptr, int p_level, const Vector3i &p_origin) -> bool {
		Node *node = p_node_ptr.get();
		if (node == nullptr) {
			return false;
		}
		if (p_level == target_level) {
			if (p_origin != target_min || !node->has_voxel) {
				return false;
			}
			node->has_voxel = false;
			node->has_faces = false;
			for (Ref<Texture2D> &texture : node->faces) {
				texture = Ref<Texture2D>();
			}
			removed = true;
		} else {
			if (p_level <= 0 || node->has_voxel) {
				return false;
			}
			const int half = half_size(p_level);
			const Vector3i bits = child_bits(p_origin, half, target_min);
			std::unique_ptr<Node> &child = node->children[size_t(child_index(bits))];
			if (child == nullptr) {
				return false;
			}
			if (self(self, child, p_level - 1, p_origin + bits * half)) {
				child.reset();
			}
		}
		return !node->has_voxel && !has_children(*node);
	};

	erase_recursive(erase_recursive, root, ROOT_LEVEL, Vector3i(ROOT_MIN, ROOT_MIN, ROOT_MIN));
	return removed;
}

bool OctreeData::has_voxel(const Cell &p_cell) const {
	if (!in_bounds(p_cell)) {
		return false;
	}
	const int target_level = voxel_level(p_cell.size);
	const Vector3i target_min = cell_min_base(p_cell);

	const Node *node = root.get();
	int level = ROOT_LEVEL;
	Vector3i origin(ROOT_MIN, ROOT_MIN, ROOT_MIN);
	while (level > target_level) {
		if (node == nullptr || node->has_voxel) {
			return false;
		}
		const int half = half_size(level);
		const Vector3i bits = child_bits(origin, half, target_min);
		node = node->children[size_t(child_index(bits))].get();
		origin += bits * half;
		--level;
	}
	return node != nullptr && origin == target_min && node->has_voxel;
}

size_t OctreeData::voxel_count() const {
	const auto count_recursive = [](const auto &self, const Node &p_node) -> size_t {
		if (p_node.has_voxel) {
			return 1;
		}
		size_t total = 0;
		for (const std::unique_ptr<Node> &child : p_node.children) {
			if (child != nullptr) {
				total += self(self, *child);
			}
		}
		return total;
	};
	return count_recursive(count_recursive, *root);
}

bool OctreeData::empty() const {
	return !root->has_voxel && !has_children(*root);
}

Vector<CellEntry> OctreeData::cells() const {
	Vector<CellEntry> result;
	result.resize(voxel_count());

	size_t write_index = 0;
	const auto collect_recursive = [&](const auto &self, const Node &p_node, int p_level, const Vector3i &p_origin) -> void {
		if (p_node.has_voxel) {
			const int size = int(uint32_t(1) << uint32_t(p_level));
			CellEntry entry;
			entry.cell = Cell{ Vector3i(p_origin.x / size, p_origin.y / size, p_origin.z / size), size };
			entry.faces = p_node.faces;
			result.ptrw()[write_index++] = entry;
			return;
		}
		const int half = half_size(p_level);
		for (int index = 0; index < 8; ++index) {
			const Node *child = p_node.children[size_t(index)].get();
			if (child == nullptr) {
				continue;
			}
			const Vector3i bits = child_bits_from_index(index);
			self(self, *child, p_level - 1, p_origin + bits * half);
		}
	};
	collect_recursive(collect_recursive, *root, ROOT_LEVEL, Vector3i(ROOT_MIN, ROOT_MIN, ROOT_MIN));
	return result;
}

std::optional<RayHit> OctreeData::raycast(const Vector3 &p_origin_world, const Vector3 &p_direction_world) const {
	const real_t direction_length = p_direction_world.length();
	if (!(direction_length > 1.0e-8) || !Math::is_finite(direction_length)) {
		return std::nullopt;
	}
	const Vector3 direction = p_direction_world / direction_length;
	const Vector3 origin_base = p_origin_world * BASE_VOXEL_UNITS_PER_WORLD_UNIT;

	real_t best_t = std::numeric_limits<real_t>::max();
	std::optional<RayHit> best_hit;

	const auto traverse = [&](const auto &self, const Node &p_node, int p_level, const Vector3i &p_origin) -> void {
		const int size = int(uint32_t(1) << uint32_t(p_level));
		if (p_node.has_voxel) {
			real_t hit_t = 0.0;
			Vector3i normal(0, 0, 0);
			const Vector3 min_corner(real_t(p_origin.x), real_t(p_origin.y), real_t(p_origin.z));
			const Vector3 max_corner = min_corner + Vector3(real_t(size), real_t(size), real_t(size));
			if (intersect_aabb(origin_base, direction, min_corner, max_corner, best_t, hit_t, normal)) {
				best_t = hit_t;
				const Cell cell{ Vector3i(p_origin.x / size, p_origin.y / size, p_origin.z / size), size };
				const real_t world_distance = hit_t / BASE_VOXEL_UNITS_PER_WORLD_UNIT;
				best_hit = RayHit{ cell, p_origin_world + direction * world_distance, normal, world_distance };
			}
			return;
		}
		if (p_level <= 0) {
			return;
		}
		const int half = half_size(p_level);
		for (int index = 0; index < 8; ++index) {
			const Node *child = p_node.children[size_t(index)].get();
			if (child == nullptr) {
				continue;
			}
			const Vector3i bits = child_bits_from_index(index);
			const Vector3i child_origin = p_origin + bits * half;
			real_t node_t = 0.0;
			Vector3i node_normal(0, 0, 0);
			const Vector3 min_corner(real_t(child_origin.x), real_t(child_origin.y), real_t(child_origin.z));
			const Vector3 max_corner = min_corner + Vector3(real_t(half), real_t(half), real_t(half));
			if (!intersect_aabb(origin_base, direction, min_corner, max_corner, best_t, node_t, node_normal)) {
				continue;
			}
			self(self, *child, p_level - 1, child_origin);
		}
	};

	traverse(traverse, *root, ROOT_LEVEL, Vector3i(ROOT_MIN, ROOT_MIN, ROOT_MIN));
	return best_hit;
}

void OctreeData::clear() {
	root = std::make_unique<Node>();
}

std::optional<Cell> adjacent_voxel_cell(const RayHit &p_hit, int p_size) {
	if (!OctreeData::is_valid_size(p_size)) {
		return std::nullopt;
	}
	if (p_size == p_hit.cell.size) {
		return Cell{ Vector3i(p_hit.cell.coord.x + p_hit.normal.x, p_hit.cell.coord.y + p_hit.normal.y, p_hit.cell.coord.z + p_hit.normal.z), p_size };
	}
	const Vector3 point_base = p_hit.position * BASE_VOXEL_UNITS_PER_WORLD_UNIT + Vector3(real_t(p_hit.normal.x), real_t(p_hit.normal.y), real_t(p_hit.normal.z)) * 0.01;
	const real_t cell_size = real_t(p_size);
	return Cell{ Vector3i(
						 int(Math::floor(point_base.x / cell_size)),
						 int(Math::floor(point_base.y / cell_size)),
						 int(Math::floor(point_base.z / cell_size))),
			p_size };
}

std::optional<Cell> ground_voxel_cell(const Vector3 &p_world_point, int p_size) {
	if (!OctreeData::is_valid_size(p_size)) {
		return std::nullopt;
	}
	const Vector3 point_base = p_world_point * BASE_VOXEL_UNITS_PER_WORLD_UNIT;
	const real_t cell_size = real_t(p_size);
	return Cell{ Vector3i(
						 int(Math::floor(point_base.x / cell_size)),
						 0,
						 int(Math::floor(point_base.z / cell_size))),
			p_size };
}

Vector<Cell> voxel_line_cells(const Cell &p_start, const Cell &p_end) {
	if (p_start == p_end) {
		return { p_start };
	}
	if (p_start.size != p_end.size) {
		return { p_start, p_end };
	}
	const int dx = p_end.coord.x - p_start.coord.x;
	const int dy = p_end.coord.y - p_start.coord.y;
	const int dz = p_end.coord.z - p_start.coord.z;
	const int steps = std::max({ std::abs(dx), std::abs(dy), std::abs(dz) });
	if (steps <= 0) {
		return { p_start };
	}
	Vector<Cell> cells;
	cells.resize(steps + 1);
	int count = 0;
	for (int i = 0; i <= steps; ++i) {
		const double t = double(i) / double(steps);
		const Cell cell{
			Vector3i(
					int(std::llround(double(p_start.coord.x) + (dx * t))),
					int(std::llround(double(p_start.coord.y) + (dy * t))),
					int(std::llround(double(p_start.coord.z) + (dz * t)))),
			p_start.size
		};
		if (count == 0 || !(cells[count - 1] == cell)) {
			cells.ptrw()[count++] = cell;
		}
	}
	cells.resize(count);
	return cells;
}

} // namespace voxel_octree
