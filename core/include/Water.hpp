#pragma once
#include <Block.hpp>
#include <IWorldAccesor.hpp>
#include <glm/glm.hpp>

// Water is either still (Block::WATER, a source) or flows. Flowing water has a level from 7, next to a
// source, down to 1, where it ends. The server decides where it flows (WaterFlow.hpp), here is only what
// both sides want to know about it.

// Whether this point is really in water or lava, and not in the air above shallow water.
bool isInLiquid(const IWorldAccessor& world, glm::vec3 point);
// Where the water at this place flows to, seen from above. Length 1, or 0 where it stands still.
glm::vec2 flowDirection(const IWorldAccessor& world, glm::ivec3 position);
