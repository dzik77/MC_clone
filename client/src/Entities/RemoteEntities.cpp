#include <Entities/RemoteEntities.hpp>
#include <algorithm>
#include <cmath>

namespace {
    // The short way round: from 350 to 10 degrees is 20 forward, not 340 back.
    float angleBetween(float from, float to) { return std::remainder(to - from, 360.0f); }
}

void WalkAnimation::update(EntityPose& pose, glm::vec3 velocity, float seconds) {
    constexpr float WALKING_SPEED = 4.317f, MAX_TWIST = 45.0f;
    const float speed = glm::length(glm::vec2(velocity.x, velocity.z));
    if (!hasStarted) bodyYaw = pose.headYaw;
    hasStarted = true;

    const float smoothing = 1.0f - std::exp(-10.0f * seconds);
    amount += (std::min(speed / WALKING_SPEED, 1.0f) - amount) * smoothing;
    phase = std::fmod(phase + speed * seconds * 1.9f, 6.2831853f * 100.0f);

    // Walking turns the body to where the head looks; standing still it only follows a large turn.
    float twist = angleBetween(bodyYaw, pose.headYaw);
    if (speed > 0.3f) bodyYaw += twist * smoothing;
    twist = angleBetween(bodyYaw, pose.headYaw);
    if (std::abs(twist) > MAX_TWIST) bodyYaw += twist - std::copysign(MAX_TWIST, twist);

    pose.bodyYaw = bodyYaw;
    pose.walkPhase = phase;
    pose.walkAmount = amount;
}

void RemoteEntities::spawn(EntityId id, EntityType type, std::string name) {
    entities[id] = Entity{type, std::move(name), {}, {}};
}

void RemoteEntities::synchronizeClock(uint32_t serverTick, double now) {
    const double offset = now * TICKS_PER_SECOND - serverTick;
    // The packet that took the least time shows the true offset best. Slowly giving way in the other
    // direction corrects two clocks that do not run at exactly the same speed.
    if (!hasClock || offset < clockOffset || offset > clockOffset + TICKS_PER_SECOND) clockOffset = offset;
    else clockOffset += (offset - clockOffset) * 0.01;
    hasClock = true;
}

void RemoteEntities::addState(uint32_t serverTick, const EntityState& state) {
    auto it = entities.find(state.id);
    if (it == entities.end()) return;
    std::deque<Snapshot>& snapshots = it->second.snapshots;
    if (!snapshots.empty() && serverTick <= snapshots.back().tick) return; // arrived out of order
    snapshots.push_back({serverTick, state});
    if (snapshots.size() > 20) snapshots.pop_front();
}

void RemoteEntities::update(double now, float frameSeconds) {
    poses.clear();
    poseTime = now;
    // A better estimate of the clock is taken over slowly, at most 5% faster or slower than real time,
    // because a jump in time would be a jump of everybody on the screen.
    const double difference = clockOffset - drawnOffset, allowed = 0.05 * frameSeconds * TICKS_PER_SECOND;
    if (!hasDrawnOffset || std::abs(difference) > 0.5 * TICKS_PER_SECOND) drawnOffset = clockOffset;
    else drawnOffset += std::clamp(difference, -allowed, allowed);
    hasDrawnOffset = hasClock;
    const double time = now * TICKS_PER_SECOND - drawnOffset - DELAY_TICKS;
    for (auto& [id, entity] : entities) {
        std::deque<Snapshot>& snapshots = entity.snapshots;
        if (snapshots.empty()) continue;
        while (snapshots.size() >= 2 && snapshots[1].tick <= time) snapshots.pop_front();

        const Snapshot& from = snapshots[0];
        const Snapshot& to = snapshots.size() >= 2 ? snapshots[1] : from;
        const float ticksBetween = static_cast<float>(to.tick - from.tick);
        const glm::vec3 step = to.state.position - from.state.position;
        const bool isTeleport = glm::length(step) > TELEPORT_DISTANCE;
        const float progress = ticksBetween == 0.0f || isTeleport ? 0.0f : std::clamp(static_cast<float>(time - from.tick) / ticksBetween, 0.0f, 1.0f);

        EntityPose pose;
        pose.id = id;
        pose.type = entity.type;
        pose.name = entity.name;
        pose.heldItem = to.state.heldItem;
        pose.isHurt = to.state.flags & EntityFlags::HURT;
        pose.position = from.state.position + step * progress;
        pose.headYaw = from.state.yaw() + angleBetween(from.state.yaw(), to.state.yaw()) * progress;
        pose.headPitch = glm::mix(from.state.pitch(), to.state.pitch(), progress);
        const glm::vec3 velocity = ticksBetween == 0.0f || isTeleport ? glm::vec3(0.0f) : step / ticksBetween * static_cast<float>(TICKS_PER_SECOND);
        entity.animation.update(pose, velocity, frameSeconds);
        poses.push_back(std::move(pose));
    }
}
