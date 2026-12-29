/**************************************************************************/
/*  test_voxel_octree.h                                                   */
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

#include "../voxel_octree.h"

#include "core/io/image.h"
#include "scene/resources/atlas_texture.h"
#include "scene/resources/image_texture.h"
#include "tests/test_macros.h"

namespace TestVoxelOctree {

TEST_CASE("[VoxelOctree] Stores voxels and enforces parent/child exclusivity") {
	VoxelOctree *octree = memnew(VoxelOctree);
	CHECK(octree->is_empty());
	CHECK(octree->get_voxel_count() == 0);

	const Vector3i parent_coord(5, 4, 3);
	CHECK(octree->set_voxel(parent_coord, 16));
	CHECK(octree->has_voxel(parent_coord, 16));
	CHECK_FALSE(octree->is_empty());
	CHECK(octree->get_voxel_count() == 1);
	CHECK_FALSE(octree->set_voxel(parent_coord, 16));

	// Children of a populated cell cannot hold voxels.
	CHECK_FALSE(octree->set_voxel(Vector3i(10, 8, 6), 8));
	CHECK_FALSE(octree->set_voxel(Vector3i(20, 16, 12), 4));

	// A populated cell cannot be placed under an existing smaller voxel either.
	VoxelOctree *small_first = memnew(VoxelOctree);
	CHECK(small_first->set_voxel(Vector3i(10, 8, 6), 8));
	CHECK_FALSE(small_first->set_voxel(parent_coord, 16));
	CHECK_FALSE(small_first->set_voxel(Vector3i(2, 2, 1), 32));
	CHECK(small_first->get_voxel_count() == 1);

	// Erasing a voxel prunes the branch and allows inserting its parent afterwards.
	CHECK(small_first->erase_voxel(Vector3i(10, 8, 6), 8));
	CHECK_FALSE(small_first->erase_voxel(Vector3i(10, 8, 6), 8));
	CHECK(small_first->set_voxel(parent_coord, 16));
	CHECK(small_first->get_voxel_count() == 1);

	memdelete(small_first);
	memdelete(octree);
}

TEST_CASE("[VoxelOctree] Validates sizes, bounds and negative coordinates") {
	VoxelOctree *octree = memnew(VoxelOctree);
	CHECK_FALSE(octree->set_voxel(Vector3i(0, 0, 0), 3));
	CHECK_FALSE(octree->set_voxel(Vector3i(0, 0, 0), 128));
	CHECK_FALSE(octree->set_voxel(Vector3i(10000, 0, 0), 16));

	CHECK(octree->set_voxel(Vector3i(-1, 0, 0), 16));
	CHECK(octree->has_voxel(Vector3i(-1, 0, 0), 16));
	CHECK(octree->set_voxel(Vector3i(-2, 1, -1), 16));
	CHECK(octree->get_voxel_count() == 2);

	const std::optional<voxel_octree::RayHit> hit = octree->raycast_local_hit(Vector3(-0.5, 10.0, 0.5), Vector3(0, -1, 0));
	REQUIRE(hit.has_value());
	CHECK(hit->cell.coord == Vector3i(-1, 0, 0));
	CHECK(hit->cell.size == 16);
	CHECK(hit->normal == Vector3i(0, 1, 0));

	octree->clear();
	CHECK(octree->is_empty());
	memdelete(octree);
}

TEST_CASE("[VoxelOctree] Raycast hits the nearest voxel face") {
	VoxelOctree *octree = memnew(VoxelOctree);
	CHECK(octree->set_voxel(Vector3i(0, 0, 0), 16));
	CHECK(octree->set_voxel(Vector3i(0, 0, 1), 16));

	const std::optional<voxel_octree::RayHit> front_hit = octree->raycast_local_hit(Vector3(0.5, 0.5, -5.0), Vector3(0, 0, 1));
	REQUIRE(front_hit.has_value());
	CHECK(front_hit->cell.coord == Vector3i(0, 0, 0));
	CHECK(front_hit->normal == Vector3i(0, 0, -1));
	CHECK(front_hit->distance == doctest::Approx(5.0));

	const std::optional<voxel_octree::RayHit> side_hit = octree->raycast_local_hit(Vector3(5.0, 0.5, 0.5), Vector3(-1, 0, 0));
	REQUIRE(side_hit.has_value());
	CHECK(side_hit->cell.coord == Vector3i(0, 0, 0));
	CHECK(side_hit->normal == Vector3i(1, 0, 0));

	const std::optional<voxel_octree::RayHit> miss = octree->raycast_local_hit(Vector3(5.0, 5.0, 5.0), Vector3(0, 1, 0));
	CHECK_FALSE(miss.has_value());
	memdelete(octree);
}

TEST_CASE("[VoxelOctree] Face textures and storage property round-trip") {
	Ref<Image> image = Image::create_empty(4, 4, false, Image::FORMAT_RGBA8);
	Ref<ImageTexture> texture = ImageTexture::create_from_image(image);
	Ref<AtlasTexture> atlas_tile;
	atlas_tile.instantiate();
	atlas_tile->set_atlas(texture);
	atlas_tile->set_region(Rect2(0, 0, 2, 2));

	VoxelOctree *octree = memnew(VoxelOctree);
	CHECK(octree->set_voxel(Vector3i(0, 0, 0), 16, texture));
	CHECK(octree->get_face_texture(Vector3i(0, 0, 0), 16, VoxelOctree::FACE_POS_Y) == texture);
	CHECK(octree->set_face_texture(Vector3i(0, 0, 0), 16, VoxelOctree::FACE_POS_Y, atlas_tile));
	CHECK(octree->get_face_texture(Vector3i(0, 0, 0), 16, VoxelOctree::FACE_POS_Y) == atlas_tile);
	CHECK(octree->clear_face_texture(Vector3i(0, 0, 0), 16, VoxelOctree::FACE_POS_Y));
	CHECK(octree->get_face_texture(Vector3i(0, 0, 0), 16, VoxelOctree::FACE_POS_Y).is_null());

	octree->set_voxel_size(8);
	CHECK(octree->get_voxel_size() == 8);

	const Variant data = octree->get("voxel_data");
	VoxelOctree *loaded = memnew(VoxelOctree);
	loaded->set("voxel_data", data);
	CHECK(loaded->get_voxel_count() == 1);
	CHECK(loaded->has_voxel(Vector3i(0, 0, 0), 16));
	CHECK(loaded->get_face_texture(Vector3i(0, 0, 0), 16, VoxelOctree::FACE_NEG_X) == texture);
	CHECK(loaded->get_face_texture(Vector3i(0, 0, 0), 16, VoxelOctree::FACE_POS_Y).is_null());

	memdelete(loaded);
	memdelete(octree);
}

TEST_CASE("[VoxelOctree] Generates a mesh and preview helpers") {
	VoxelOctree *octree = memnew(VoxelOctree);
	CHECK(octree->set_voxel(Vector3i(0, 0, 0), 16));
	Ref<ArrayMesh> mesh = octree->get_generated_mesh();
	REQUIRE(mesh.is_valid());
	CHECK(mesh->get_surface_count() == 1);
	CHECK(mesh->surface_get_array_index_len(0) == 36);

	octree->set_top_face_mode(VoxelOctree::TOP_FACE_PIXEL_ART_ALONG_Z);
	CHECK(octree->get_top_face_mode() == VoxelOctree::TOP_FACE_PIXEL_ART_ALONG_Z);
	mesh = octree->get_generated_mesh();
	REQUIRE(mesh.is_valid());
	// The top face is split into two strips, adding 6 more indices for a single voxel.
	CHECK(mesh->surface_get_array_index_len(0) == 42);
	octree->set_top_face_mode(VoxelOctree::TOP_FACE_PIXEL_ART_ALONG_X);
	mesh = octree->get_generated_mesh();
	CHECK(mesh->surface_get_array_index_len(0) == 42);
	octree->set_top_face_mode(VoxelOctree::TOP_FACE_PIXEL_ART_AUTO);
	mesh = octree->get_generated_mesh();
	CHECK(mesh->surface_get_array_index_len(0) == 42);

	const Vector<voxel_octree::Cell> line = voxel_octree::voxel_line_cells(
			voxel_octree::Cell{ Vector3i(0, 0, 0), 16 },
			voxel_octree::Cell{ Vector3i(2, 0, 0), 16 });
	CHECK(line.size() == 3);

	const std::optional<voxel_octree::Cell> ground = voxel_octree::ground_voxel_cell(Vector3(1.2, 0.0, -0.2), 16);
	REQUIRE(ground.has_value());
	CHECK(ground->coord == Vector3i(1, 0, -1));
	memdelete(octree);
}

} // namespace TestVoxelOctree
