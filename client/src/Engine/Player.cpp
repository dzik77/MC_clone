#include <Water.hpp>
#include <Engine/Player.hpp>
#include <Engine/FixedTimestep.hpp>

void Player::setPosition(glm::vec3 position) {
    this->position = previousPosition = position;
    setBoundingBoxForPlayer(*this);
    updateCamera(1.0f);
}

void Player::restoreMotion(glm::vec3 velocity, bool onGround) {
    this->velocity = velocity;
    this->onGround = onGround;
}

void Player::setRotation(float yaw, float pitch) {
    Yaw = yaw;
    Pitch = glm::clamp(pitch, -89.0f, 89.0f);
    Front = glm::vec3(cos(glm::radians(Yaw)), 0.0f, sin(glm::radians(Yaw)));
    Right = glm::cross(Front, glm::vec3(0.0f, 1.0f, 0.0f));
    camera.updateAngles(Yaw, Pitch);
}

void Player::MouseInput(float xoffset, float yoffset) {
    setRotation(Yaw + xoffset * MOUSE_SENSITIVITY, Pitch + yoffset * MOUSE_SENSITIVITY);
}

void Player::move(uint8_t input) {

    glm::vec3 movement(0.0f);
    if (input & PlayerInput::FORWARD) movement += Front;
    if (input & PlayerInput::BACK) movement -= Front;
    if (input & PlayerInput::LEFT) movement -= Right;
    if (input & PlayerInput::RIGHT) movement += Right;
    if (glm::length(movement) > 0.0f) movement = glm::normalize(movement) * MOVEMENT_SPEED;

    // Swimming: water carries, so there is no falling, only slow sinking and rising.
    const Block around = worldAccessor->getBlockAt(glm::floor(position + glm::vec3(0.0f, 0.4f, 0.0f)));
    const bool isSwimming = isInLiquid(*worldAccessor, position + glm::vec3(0.0f, 0.4f, 0.0f));
    // A stream carries everybody with it who stands in it.
    const glm::vec2 stream = flowDirection(*worldAccessor, glm::floor(position + glm::vec3(0.0f, 0.1f, 0.0f))) * 1.5f;
    if (isSwimming) {
        movement *= around == Block::LAVA ? 0.35f : 0.65f;
        const float wanted = input & PlayerInput::JUMP ? 3.4f : input & PlayerInput::DOWN ? -3.8f : -1.1f;
        velocity.y += (wanted - velocity.y) * 0.12f;
    } else if ((input & PlayerInput::JUMP) && onGround) {
        velocity.y = JUMP_SPEED;
    }
    movement += glm::vec3(stream.x, 0.0f, stream.y);
    velocity = glm::vec3(movement.x, velocity.y, movement.z);

    previousPosition = position;
    if (!isSwimming) applyGravity(*this, FixedTimestep::TICK_SECONDS);
    updateEntity(*this, FixedTimestep::TICK_SECONDS, *worldAccessor);
    // Something in the way stops the speed in that direction. Then one can climb out onto the shore.
    const bool isBlocked = velocity.x != movement.x || velocity.z != movement.z;
    // The push is enough for an edge one block above the water, for example out of a hole in the ice. It
    // only works with the head above the water, or walls would be the fastest way up from the ground.
    const bool isAtSurface = !isInLiquid(*worldAccessor, position + glm::vec3(0.0f, 1.4f, 0.0f));
    if (isSwimming && isAtSurface && isBlocked && (input & PlayerInput::JUMP)) velocity.y = 9.5f;
    onGround = checkOnGround(*this, *worldAccessor);

}

namespace {
    // Distance along the ray to the box, or a negative number if it misses.
    float distanceToBox(glm::vec3 origin, glm::vec3 direction, glm::vec3 low, glm::vec3 high) {
        float enter = 0.0f, leave = 1e9f;
        for (int axis = 0; axis < 3; axis++) {
            if (std::abs(direction[axis]) < 1e-6f) {
                if (origin[axis] < low[axis] || origin[axis] > high[axis]) return -1.0f;
                continue;
            }
            const float a = (low[axis] - origin[axis]) / direction[axis], b = (high[axis] - origin[axis]) / direction[axis];
            enter = std::max(enter, std::min(a, b));
            leave = std::min(leave, std::max(a, b));
        }
        return enter <= leave ? enter : -1.0f;
    }
}

void Player::useHands(uint8_t input, PlayerState& state, const std::vector<EntityPose>& entities) {

    swing = std::max(0.0f, swing - 1.0f / 15.0f);
    if (!(input & PlayerInput::BREAK)) isDigging = false;
    const bool isNewClick = !std::exchange(isPlaceHeld, (input & PlayerInput::PLACE) != 0);
    if (!(input & (PlayerInput::BREAK | PlayerInput::PLACE))) {
        ticksUntilAction = 0; // a new click always counts at once
        return;
    }
    if (ticksUntilAction-- > 0) return;
    ticksUntilAction = 0;

    const glm::vec3 eyes = getEyePosition(), front = camera.getFront();
    const RaycastResult aim = raycast(eyes, front, PLAYER_REACH, *worldAccessor, RayStop::TARGETABLE);

    if (input & PlayerInput::BREAK) {
        // An animal in front of the block is hit first.
        float nearest = aim.hit ? std::max(0.0f, distanceToBox(eyes, front, aim.hitVoxel, aim.hitVoxel + glm::vec3(1.0f))) : PLAYER_REACH;
        EntityId target = 0;
        for (const EntityPose& entity : entities) {
            if (!isLiving(entity.type)) continue;
            const glm::vec2 size = sizeOf(entity.type);
            const glm::vec3 half(size.x / 2, 0.0f, size.x / 2);
            const float distance = distanceToBox(eyes, front, entity.position - half, entity.position + half + glm::vec3(0.0f, size.y, 0.0f));
            if (distance < 0.0f || distance > nearest) continue;
            nearest = distance;
            target = entity.id;
        }
        if (target != 0) {
            isDigging = false;
            swing = 1.0f;
            ticksUntilAction = 17; // the server allows an attack every 15 ticks
            actions.push_back({HandAction::Kind::ATTACK, {}, Block::AIR, target});
            return;
        }
        if (!aim.hit) {
            isDigging = false;
            return;
        }
        const glm::ivec3 position(aim.hitVoxel);
        if (state.mode == GameMode::CREATIVE) {
            breakBlock(position, state);
            ticksUntilAction = TICKS_BETWEEN_ACTIONS - 1;
            return;
        }
        // Survival: dig for as long as the block and the tool say.
        if (!isDigging || position != digPosition || state.heldItem() != digTool) {
            isDigging = true;
            digPosition = position;
            digTool = state.heldItem();
            digTicks = 0;
            digSeconds = secondsToBreak(worldAccessor->getBlockAt(position), digTool);
            actions.push_back({HandAction::Kind::START_DIGGING, position});
        }
        if (swing <= 0.0f) swing = 1.0f;
        digTicks++;
        if (digSeconds < 0.0f || digTicks < digSeconds * 60.0f) return;
        breakBlock(position, state);
        isDigging = false;
        ticksUntilAction = 5;
        return;
    }

    if (const Block aimed = aim.hit ? worldAccessor->getBlockAt(glm::ivec3(aim.hitVoxel)) : Block::AIR; (aimed == Block::BED || isDoor(aimed))) {
        if (isNewClick) actions.push_back({HandAction::Kind::USE_BLOCK, glm::ivec3(aim.hitVoxel)});
        return;
    }
    // A bucket works once for each click, or holding the button would fill and empty it in turn.
    const bool isBucket = state.heldItem() == Item::BUCKET || state.heldItem() == Item::WATER_BUCKET;
    if (isBucket && !isNewClick) return;
    ticksUntilAction = TICKS_BETWEEN_ACTIONS - 1;
    if (infoOf(state.heldItem()).food > 0) {
        if (state.health >= 20 || state.mode == GameMode::CREATIVE) return;
        ticksUntilAction = 30;
        swing = 1.0f;
        actions.push_back({HandAction::Kind::USE_ITEM});
    } else if (state.heldItem() == Item::BUCKET) {
        const RaycastResult water = raycast(eyes, front, PLAYER_REACH, *worldAccessor, RayStop::STILL_WATER);
        if (!water.hit || worldAccessor->getBlockAt(glm::ivec3(water.hitVoxel)) != Block::WATER) return;
        swing = 1.0f;
        actions.push_back({HandAction::Kind::USE_BUCKET, glm::ivec3(water.hitVoxel)}); // the server does the rest
    } else if (state.heldItem() == Item::WATER_BUCKET) {
        if (!aim.hit) return;
        swing = 1.0f;
        actions.push_back({HandAction::Kind::USE_BUCKET, glm::ivec3(isReplaceable(worldAccessor->getBlockAt(glm::ivec3(aim.hitVoxel))) ? aim.hitVoxel : aim.placementVoxel)});
    } else if (aim.hit && isBlockItem(state.heldItem())) {
        placeBlock(aim, state);
    }

}

void Player::breakBlock(glm::ivec3 position, PlayerState&) {
    swing = 1.0f;
    actions.push_back({HandAction::Kind::BREAK, position});
    worldAccessor->updateBlock(position, Block::AIR); // shown at once, the server puts it back if it disagrees
}

void Player::placeBlock(const RaycastResult& aim, PlayerState& state) {
    Block block = blockOf(state.heldItem());
    if (block == Block::DOOR && std::abs(camera.getFront().x) > std::abs(camera.getFront().z)) block = doorOf(DoorForm::ALONG_Z); // turned to the player
    // Grass gives way to the new block, everything else gets it on the side the player looks at.
    const glm::vec3 place = isReplaceable(worldAccessor->getBlockAt(glm::ivec3(aim.hitVoxel))) ? aim.hitVoxel : aim.placementVoxel;
    const glm::ivec3 position(place);
    if (isSolid(block) && AABB{place, place + glm::vec3(1.0f)}.intersects(boundingBox)) return;
    if (!isReplaceable(worldAccessor->getBlockAt(position))) return;
    if (isDoor(block) && (!isReplaceable(worldAccessor->getBlockAt(position + glm::ivec3(0, 1, 0))) || !isOpaque(worldAccessor->getBlockAt(position - glm::ivec3(0, 1, 0))))) return;
    if (needsGround(block) && !carries(worldAccessor->getBlockAt(position - glm::ivec3(0, 1, 0)), block)) return;
    swing = 1.0f;
    actions.push_back({HandAction::Kind::PLACE, position, block});
    worldAccessor->updateBlock(position, block);
    if (state.mode == GameMode::CREATIVE) return;
    ItemStack& held = state.inventory.slots[state.selectedSlot];
    if (--held.count == 0) held = {};
}
