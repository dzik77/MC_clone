#include <Server.hpp>
#include <DayTime.hpp>
#include <algorithm>

// Beds. Using one makes it the place where the player wakes up after dying. At night the player also lies down, and when
// everybody has done that, it becomes morning.

namespace {
    constexpr uint32_t SECONDS_TO_FALL_ASLEEP = 2;
    constexpr float MONSTER_DISTANCE = 10.0f;
}

void Server::useBed(Player& player, glm::ivec3 position) {
    // One click may be answered twice a second. Otherwise a changed game could fill the chat of the others.
    if (player.lastBedTick != 0 && currentTick - player.lastBedTick < TARGET_TPS / 2) return;
    player.lastBedTick = currentTick;
    const auto answer = [&](const std::string& text) { sendChat(player.peer, "", text); };
    if (player.dimension != Dimension::NORMAL) return answer("You cannot sleep here.");

    const std::optional<BedRecord> before = save.findBed(player.name);
    save.storeBed(player.name, {position, player.position});
    if (!before || before->position != position) answer("From now on you wake up here.");
    if (options.fixedTime >= 0) return; // the sun stands still here, and nobody can sleep it away
    if (!DayTime::isNight(getTime())) {
        if (before && before->position == position) answer("You can only sleep at night.");
        return;
    }
    if (creatures.isMonsterNear(player.dimension, player.position, MONSTER_DISTANCE)) return answer("Something is prowling around. You cannot sleep now.");
    if (player.liesAt) return;
    player.liesAt = player.position;
    player.liesSinceTick = currentTick;

    // Whoever is still up should know that the others are waiting.
    const auto isAwake = [](const auto& entry) { return entry.second.isAlive() && entry.second.dimension == Dimension::NORMAL && !entry.second.liesAt; };
    const auto awake = std::count_if(players.begin(), players.end(), isAwake);
    if (awake == 0 || currentTick < player.nextBedLineTick) return;
    player.nextBedLineTick = currentTick + 10 * TARGET_TPS;
    announce("", player.name + " is in bed. Still awake: " + std::to_string(awake));
}

void Server::updateSleep() {
    bool isAnybodyInBed = false, isAnybodyAwake = false;
    for (auto& [id, player] : players) {
        // The dead, and those in the places without a sky, do not keep the others from sleeping.
        const bool isElsewhere = !player.isAlive() || player.dimension != Dimension::NORMAL;
        if (player.liesAt && (isElsewhere || player.lastHurtTick > player.liesSinceTick || glm::distance(player.position, *player.liesAt) > 0.5f)) player.liesAt.reset();
        if (isElsewhere) continue;
        const bool isAsleep = player.liesAt && currentTick - player.liesSinceTick >= SECONDS_TO_FALL_ASLEEP * TARGET_TPS;
        isAnybodyInBed = isAnybodyInBed || isAsleep;
        isAnybodyAwake = isAnybodyAwake || !isAsleep;
    }
    if (!isAnybodyInBed || isAnybodyAwake) return;
    for (auto& [id, player] : players) player.liesAt.reset();
    if (!DayTime::isNight(getTime())) return; // the sun was faster
    moveTimeTo(0.0f);
    announce("", "Good morning!");
}

// Always forward, so that nothing that remembers a time lies in the future.
void Server::moveTimeTo(float partOfDay) {
    const uint32_t wanted = static_cast<uint32_t>(partOfDay * DayTime::DAY_LENGTH), now = static_cast<uint32_t>(getTime()) % DayTime::DAY_LENGTH;
    if (options.fixedTime >= 0) options.fixedTime = wanted; // the sun stands still, but somewhere else
    save.worldTime += (wanted + DayTime::DAY_LENGTH - now) % DayTime::DAY_LENGTH;
    for (auto& [id, player] : players) sendWorldTime(player);
}
