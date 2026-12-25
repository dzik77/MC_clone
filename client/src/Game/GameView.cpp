#include <Game/Game.hpp>
#include <Engine/Clock.hpp>
#include <Engine/Tints.hpp>
#include <Entities/NameTags.hpp>

// Everything Game draws of the world, and from where.

void Game::framebuffer_size_callback(GLFWwindow* window, int width, int height) {
    glViewport(0, 0, width, height);
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (!game || height <= 0) return;
    game->updateProjection();
    game->menus.applyStyle();
}

void Game::updateProjection() {
    int width = options.width, height = options.height;
    if (!options.isTest()) glfwGetFramebufferSize(window, &width, &height);
    if (height <= 0) return; // minimized
    projection = glm::perspective(glm::radians(settings.fieldOfView), (float)width / (float)height, 0.1f, 1000.f);
}

float Game::getBrightness() const { return 0.3f + 0.7f * DayTime::daylight(playerState.worldTime); }

void Game::drawWorld(float seconds) {

    const float brightness = getBrightness();
    const glm::vec3 sky = glm::vec3(0.50f, 0.71f, 0.93f) * (brightness * 1.36f - 0.36f);
    glClearColor(sky.r, sky.g, sky.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const glm::mat4 view = getActiveView();
    shaderWorld.use();
    shaderWorld.setMat4("projection", projection);
    shaderWorld.setMat4("view", view);
    shaderWorld.setFloat("brightness", brightness);
    world.update(player.getPosition());
    world.beginFrame(player.getPosition(), projection, view);
    world.renderOpaque();

    entities.update(secondsSinceStart(), seconds);
    std::vector<EntityPose> poses;
    if (showsEntities) {
        poses = entities.getPoses();
        if (!freeCameraMode && viewMode != ViewMode::FirstPerson) poses.push_back(getOwnPose(seconds));
    }
    entityRenderer.draw(poses, projection, view, brightness);
    itemRenderer.begin(projection * view, brightness);
    for (const EntityPose& pose : poses) {
        if (pose.heldItem == Item::NONE) continue;
        const bool isFlat = ItemRenderer::isFlat(pose.heldItem);
        if (pose.type == EntityType::PLAYER) {
            itemRenderer.draw(pose.heldItem, EntityRenderer::getHandTransform(pose, isFlat));
        } else if (pose.type == EntityType::ITEM) {
            // Turns slowly and floats a little above the ground
            const float time = static_cast<float>(std::fmod(secondsSinceStart(), 1000.0)) + pose.id * 0.7f;
            glm::mat4 model = glm::translate(glm::mat4(1.0f), pose.position + glm::vec3(0.0f, 0.1f + 0.05f * std::sin(time * 2.5f), 0.0f));
            model = glm::rotate(model, time * 1.2f, glm::vec3(0, 1, 0));
            model = glm::scale(model, glm::vec3(isFlat ? 0.45f : 0.27f));
            itemRenderer.draw(pose.heldItem, glm::translate(model, glm::vec3(-0.5f, 0.0f, -0.5f)));
        }
    }

    shaderWorld.use();
    world.renderTransparent();
    world.endFrame();

    if (!freeCameraMode && showsHud) drawOutline();
    if (!freeCameraMode && showsHud && viewMode == ViewMode::FirstPerson) drawHeldItem(brightness);
    if (showsEntities) drawNameTags(entities.getPoses(), projection * view, glm::vec3(glm::inverse(view)[3]), world);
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
void Game::drawHeldItem(float brightness) {
    const Item item = playerState.heldItem();
    if (item == Item::NONE) return;
    const bool isFlat = ItemRenderer::isFlat(item);
    glClear(GL_DEPTH_BUFFER_BIT);
    itemRenderer.begin(glm::perspective(glm::radians(70.0f), projection[1][1] / projection[0][0], 0.05f, 10.0f), brightness);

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
    itemRenderer.draw(item, model);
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
