#pragma once
#include <glm/glm.hpp>
#include <IWorldAccesor.hpp>
#include <Block.hpp>

struct AABB{
    glm::vec3 min, max;
    bool intersects(const AABB& other) const {
        return (min.x <= other.max.x && max.x >= other.min.x) &&
               (min.y <= other.max.y && max.y >= other.min.y) &&
               (min.z <= other.max.z && max.z >= other.min.z);
    }
};

struct Entity {
    glm::vec3 position;
    glm::vec3 velocity;
    bool onGround = false;
    AABB boundingBox;
};

// From the feet to the eyes, and how far a player can reach from there, in blocks
constexpr float PLAYER_EYE_HEIGHT = 1.62f;
constexpr float PLAYER_REACH = 5.0f;

inline void setBoundingBoxForPlayer(Entity& entity) {
    entity.boundingBox.min = entity.position - glm::vec3(0.3f, 0.0f, 0.3f);
    entity.boundingBox.max = entity.position + glm::vec3(0.3f, 1.8f, 0.3f);
}

// Moves the entity by velocity * deltaTime and stops it at solid blocks. One axis after the other
// (y, x, z), so it slides along walls instead of sticking to them. Returns the distance moved.
glm::vec3 updateEntity(Entity& entity, float deltaTime, const IWorldAccessor& worldAccessor);
bool checkOnGround(const Entity& entity, const IWorldAccessor& worldAccessor);

struct RaycastResult {
    bool hit = false;
    glm::vec3 hitVoxel{0.0f};
    glm::vec3 placementVoxel{0.0f};
};
// What stops a ray: SOLID for walls (camera, line of sight), TARGETABLE also for plants (hands).
enum class RayStop { SOLID, TARGETABLE, STILL_WATER }; // the last one also stops at everything that can be aimed at
// Walks from block to block along the ray, without skipping any, until something stops it.
// hitVoxel is that block, placementVoxel the free one in front of it.
RaycastResult raycast(glm::vec3 origin, glm::vec3 direction, float maxDistance, const IWorldAccessor& worldAccessor, RayStop stop = RayStop::SOLID);

constexpr float gravity = -32.0f; // m/s^2
void applyGravity(Entity& entity, float deltaTime);
