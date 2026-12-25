#include <Water.hpp>
#include <Game/Game.hpp>
#include <Engine/Clock.hpp>
#include <Engine/Projection.hpp>
#include <Engine/Tints.hpp>
#include <Entities/NameTags.hpp>

// Everything Game draws of the world, and from where.

void Game::framebuffer_size_callback(GLFWwindow* window, int width, int height) {
    glViewport(0, 0, width, height);
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (!game || height <= 0) return;
    game->updateProjection();
}

void Game::updateProjection() {
    int width = options.width, height = options.height;
    if (!options.isTest()) glfwGetFramebufferSize(window, &width, &height);
    if (height <= 0) return; // minimized
    projection = reversedPerspective(glm::radians(settings.fieldOfView), (float)width / (float)height, 0.1f);
    screenSize = {width, height};
}

// Sky light and lamps from 0 to 1
glm::vec2 Game::getLightAt(glm::vec3 position) {
    const uint8_t light = world.getLightAt(position);
    return glm::vec2(light >> 4, light & 15) / 15.0f;
}

// Light, sky, fog and water of this frame, for all shaders
void Game::updateScene(const glm::mat4& view, float seconds) {

    if (!isTimeFrozen) shownSeconds += seconds;
    const glm::vec3 camera(glm::inverse(view)[3]);
    const bool isQuiet = Dimension::isQuiet(playerState.dimension);
    const float rain = isQuiet ? 0.0f : std::max(playerState.shownRain, 0.0f);
    scene.viewProjection = projection * view;
    scene.directionOfPixel = glm::inverse(projection * glm::mat4(glm::mat3(view)));
    scene.cameraPosition = glm::vec4(camera, static_cast<float>(std::fmod(shownSeconds, 3600.0)));
    scene.setSky(playerState.worldTime, rain);
    scene.lampLight = glm::vec4(1.0f, 0.84f, 0.62f, 0.15f * settings.brightness);

    // The land ends in the fog. Rain makes the air thick, but not in a cave.
    const glm::vec2 light = getLightAt(camera);
    skyAround += (light.x - skyAround) * (isTimeFrozen ? 1.0f : std::min(1.0f, seconds * 1.5f));
    constexpr float VIEW = FarTerrain::RADIUS;
    const World::LocalClimate climate = world.getClimateAt(camera);
    const float swampAir = climate.biome == Biome::SWAMP ? 0.0025f : 0.0f;
    scene.fog = glm::vec4(VIEW * 0.72f, VIEW * 0.96f, (0.00022f + 0.0045f * rain + swampAir) * skyAround, 0.0f);

    scene.lamps = glm::vec4(0.0f);
    if (isQuiet) {
        scene.setQuietPlace(playerState.dimension);
        // Around the Lamplighter all lights go out. When it is gone, they slowly come back.
        const std::vector<EntityPose>& poses = entities.getPoses();
        const auto lamplighter = std::find_if(poses.begin(), poses.end(), [](const EntityPose& pose) { return pose.type == EntityType::LAMPLIGHTER; });
        if (lamplighter != poses.end()) darkPlace = {lamplighter->position.x, lamplighter->position.z};
        darkRadius = std::clamp(darkRadius + (lamplighter != poses.end() ? seconds : -seconds) * 8.0f, 0.0f, 30.0f);
        const bool doesFlicker = settings.creepiness > 0 && playerState.dimension == Dimension::OFFICES;
        scene.lamps = glm::vec4(darkPlace, darkRadius, doesFlicker ? 1.0f : 0.0f);
    } else {
        darkRadius = 0.0f;
    }

    const Block block = static_cast<const IWorldAccessor&>(world).getBlockAt(glm::floor(camera));
    scene.inside = glm::vec4(0.0f);
    if (block == Block::LAVA) scene.inside = glm::vec4(0.75f, 0.24f, 0.03f, 1.8f);
    if (isWater(block) && isInLiquid(world, camera)) {
        const glm::vec3 color = BiomeColor::water(climate.temperature, climate.humidity, climate.biome) * glm::vec3(0.62f, 0.76f, 0.85f);
        scene.inside = glm::vec4(color * scene.lightColor(std::max(light.x, 0.5f), light.y), climate.biome == Biome::SWAMP ? 0.11f : 0.055f);
    }
    sceneRenderer.begin(scene);

}

// Where drops fall around the camera. Looking up 4096 places takes a moment, so not in every frame.
void Game::updateRainMap(glm::vec3 camera) {
    constexpr int SIZE = SceneRenderer::RAIN_AREA;
    const glm::ivec2 corner = glm::ivec2(glm::floor(glm::vec2(camera.x, camera.z))) - SIZE / 2;
    if (corner == rainMap.corner && secondsSinceStart() < nextRainMap) return;
    nextRainMap = secondsSinceStart() + 0.25;
    rainMap.corner = corner;
    for (int z = 0; z < SIZE; z++) for (int x = 0; x < SIZE; x++) {
        const int height = world.getSkyHeight(corner.x + x, corner.y + z);
        const World::LocalClimate climate = world.getClimateAt(glm::vec3(corner.x + x, 0.0f, corner.y + z));
        // The same as in the generator: snow falls where it lies.
        const float snowLine = 252.0f + (climate.temperature * 2.0f - 1.0f) * 75.0f;
        const bool isCold = climate.temperature < 0.31f || height > snowLine;
        const bool isDry = climate.biome == Biome::DESERT || climate.biome == Biome::SAVANNA;
        rainMap.roofs[z * SIZE + x] = static_cast<float>(height);
        rainMap.drops[z * SIZE + x] = isDry ? SceneRenderer::DRY : isCold ? SceneRenderer::SNOW : SceneRenderer::RAIN;
    }
    sceneRenderer.setRainMap(rainMap);
}

void Game::drawWorld(float seconds) {

    screenBuffer.begin(screenSize.x, screenSize.y);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); // the sky covers what stays empty
    entities.update(secondsSinceStart(), seconds); // first, so that slow work in this frame does not shift them
    const glm::mat4 view = getActiveView();
    const glm::vec3 camera(glm::inverse(view)[3]);
    updateScene(view, seconds);
    shaderWorld.use();
    world.update(player.getPosition());
    for (const FarTerrain::Id& id : world.takeFarRequests()) networking.sendFarTileRequest(id);
    world.beginFrame(player.getPosition(), projection, view);
    world.renderOpaque();
    world.renderFar();

    std::vector<EntityPose> poses;
    if (showsEntities) {
        poses = entities.getPoses();
        if (!freeCameraMode && viewMode != ViewMode::FirstPerson) poses.push_back(getOwnPose(seconds));
    }
    for (EntityPose& pose : poses) {
        pose.light = getLightAt(pose.position + glm::vec3(0.0f, std::min(0.9f, sizeOf(pose.type).y * 0.5f + 0.18f), 0.0f));
        if (pose.type == EntityType::FISH) pose.light.x = std::max(pose.light.x, 0.45f); // scales shine, or nobody would see them deep down
    }
    entityRenderer.draw(poses);
    itemRenderer.begin(projection * view, false);
    for (const EntityPose& pose : poses) {
        if (pose.heldItem == Item::NONE) continue;
        const bool isFlat = ItemRenderer::isFlat(pose.heldItem);
        if (pose.type == EntityType::PLAYER) {
            itemRenderer.draw(pose.heldItem, EntityRenderer::getHandTransform(pose, isFlat), pose.light);
        } else if (pose.type == EntityType::ITEM) {
            // Turns slowly and floats a little above the ground
            const float time = static_cast<float>(std::fmod(secondsSinceStart(), 1000.0)) + pose.id * 0.7f;
            glm::mat4 model = glm::translate(glm::mat4(1.0f), pose.position + glm::vec3(0.0f, 0.1f + 0.05f * std::sin(time * 2.5f), 0.0f));
            model = glm::rotate(model, time * 1.2f, glm::vec3(0, 1, 0));
            model = glm::scale(model, glm::vec3(isFlat ? 0.45f : 0.27f));
            itemRenderer.draw(pose.heldItem, glm::translate(model, glm::vec3(-0.5f, 0.0f, -0.5f)), pose.light);
        }
    }
    if (showsEntities) particles.draw(testRunner && testRunner->isLockstep() ? 1.0f : timestep.getProgress());
    sceneRenderer.drawSky();

    shaderWorld.use();
    world.renderTransparent();
    if (!Dimension::isQuiet(playerState.dimension) && playerState.shownRain > 0.0f && scene.inside.w == 0.0f) {
        updateRainMap(camera);
        sceneRenderer.drawRain(playerState.shownRain);
    }
    world.endFrame();

    if (!freeCameraMode && showsHud) drawOutline();
    if (!freeCameraMode && showsHud && viewMode == ViewMode::FirstPerson) drawHeldItem();
    if (Dimension::isQuiet(playerState.dimension)) screenBuffer.presentFaded(scene.cameraPosition.w);
    else screenBuffer.present();
    if (showsEntities) drawNameTags(entities.getPoses(), projection * view, camera, world);
#ifdef DEBUG
    world.renderDebugWindow(player.getPosition());
#endif

}

void Game::drawOutline() {
    const RaycastResult aim = raycast(player.camera.getPosition(), player.camera.getFront(), PLAYER_REACH, world, RayStop::TARGETABLE);
    if (!aim.hit) return;
    const bool isDug = glm::ivec3(aim.hitVoxel) == player.getDigPosition();
    itemRenderer.drawOutline(aim.hitVoxel, isDug ? player.getDigProgress() : 0.0f, projection * getActiveView());
}

// The item in front of your own eyes. It has its own view and depth, so it never sticks into a wall.
void Game::drawHeldItem() {
    const Item item = playerState.heldItem();
    if (item == Item::NONE) return;
    const bool isFlat = ItemRenderer::isFlat(item);
    glClear(GL_DEPTH_BUFFER_BIT);
    itemRenderer.begin(reversedPerspective(glm::radians(70.0f), projection[1][1] / projection[0][0], 0.05f), true);

    const float swing = std::sin(player.getSwing() * 3.1415927f); // out and back again
    glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(0.62f - 0.2f * swing, -0.6f - 0.05f * swing, -1.0f - 0.15f * swing));
    model = glm::rotate(model, -0.9f * swing, glm::vec3(1, 0, 0));
    if (isFlat) {
        model = glm::rotate(model, glm::radians(105.0f), glm::vec3(0, 1, 0));
        model = glm::translate(glm::scale(model, glm::vec3(0.75f)), glm::vec3(-0.3f, -0.15f, -0.5f));
    } else {
        model = glm::rotate(model, glm::radians(45.0f), glm::vec3(0, 1, 0));
        model = glm::translate(glm::scale(model, glm::vec3(0.4f)), glm::vec3(-0.5f));
    }
    itemRenderer.draw(item, model, getLightAt(player.getEyePosition()));
}

glm::mat4 Game::getActiveView() {
    if (freeCameraMode){
        return freeCamera.getView();
    }
    if (viewMode == ViewMode::FirstPerson){
        return player.camera.getView();
    }

    glm::vec3 eyePos = player.camera.getPosition();
    glm::vec3 front = player.camera.getFront();
    glm::vec3 up(0.0f, 1.0f, 0.0f);
    // ThirdPersonBack: camera trails behind the player looking the same way.
    // ThirdPersonFront: camera floats in front ("selfie"), looking back at the player.
    glm::vec3 castDir = (viewMode == ViewMode::ThirdPersonBack) ? -front : front;

    float allowedDistance = THIRD_PERSON_DISTANCE;
    RaycastResult raycastResult = raycast(eyePos, castDir, THIRD_PERSON_DISTANCE, world);
    if (raycastResult.hit){
        glm::vec3 voxelCenter = raycastResult.placementVoxel + glm::vec3(0.5f);
        float hitDistance = glm::length(voxelCenter - eyePos);
        allowedDistance = glm::clamp(hitDistance - THIRD_PERSON_COLLISION_MARGIN,
                                      THIRD_PERSON_MIN_DISTANCE, THIRD_PERSON_DISTANCE);
    }

    glm::vec3 camPos = eyePos + castDir * allowedDistance;

    if (viewMode == ViewMode::ThirdPersonBack){
        return glm::lookAt(camPos, camPos + front, up);
    }
    return glm::lookAt(camPos, eyePos, up);
}

// Your own body, for the views from outside
EntityPose Game::getOwnPose(float seconds) {
    EntityPose pose;
    pose.position = player.getDrawnPosition();
    pose.headYaw = player.getYaw();
    pose.headPitch = player.getPitch();
    pose.heldItem = playerState.heldItem();
    ownAnimation.update(pose, player.getVelocity(), seconds);
    return pose;
}
