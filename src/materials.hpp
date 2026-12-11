#pragma once
#include "environment.hpp"
#include "vector.hpp"
#include <vector>

namespace fz {
enum class Material { Brick, Siding, Concrete, Glass, LitGlass, Shutter, Door, Tar, Steel, Asphalt, Gravel, Moor, Plate, Bark, Needles, Stone, Lamp, Flame, Smoke, Checkers, Masonry, Slate, Plaster, Water, Shingle, Verge, Leaves, Canvas, Twill, Plaid, Stripes, Vinyl, BrushedAlloy, Walnut, CityFacade, Paving, Count };
std::vector<unsigned char> materialAtlas(float wetness,float snowCover);
iron::Vec3 horizonColor(const Environment&);
}
