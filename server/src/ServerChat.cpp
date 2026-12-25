#include <Server.hpp>
#include <ByteStream.hpp>
#include <DayTime.hpp>
#include <algorithm>
#include <iostream>

// Chat: every line goes through the server, which decides what the others get to see. Lines that begin
// with / are commands. Lines without a sender come from the server itself.

namespace {

    // Without control characters, and not longer than allowed. A letter outside of English takes several bytes, and
    // must not be cut in the middle.
    std::string clean(std::string text) {
        std::erase_if(text, [](char c) { return static_cast<unsigned char>(c) < 32 || c == 127; });
        // The other control characters take two bytes. Some terminals obey them, and the server prints every line.
        for (size_t i = 0; i + 1 < text.size();) {
            const unsigned char first = static_cast<unsigned char>(text[i]), second = static_cast<unsigned char>(text[i + 1]);
            if (first == 0xC2 && second >= 0x80 && second < 0xA0) text.erase(i, 2);
            else i++;
        }
        if (text.size() > MAX_CHAT_LENGTH) {
            size_t end = MAX_CHAT_LENGTH;
            while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) end--;
            text.resize(end);
        }
        const size_t first = text.find_first_not_of(' '), last = text.find_last_not_of(' ');
        return first == std::string::npos ? "" : text.substr(first, last - first + 1);
    }

}

void Server::sendChat(ENetPeer* peer, const std::string& sender, const std::string& text) {
    ByteWriter out;
    out.write(PacketType::ChatLine);
    out.writeString(sender);
    out.writeString(text);
    sendBytes(peer, 0, out.bytes.data(), out.bytes.size(), ENET_PACKET_FLAG_RELIABLE);
}

void Server::announce(const std::string& sender, const std::string& text) {
    if (!sender.empty()) std::cout << "<" << sender << "> " << text << std::endl;
    for (auto& [id, player] : players) sendChat(player.peer, sender, text);
}

void Server::handleChat(PlayerId id, Player& player, const uint8_t* data, size_t length) {
    ByteReader in(data, length);
    in.read<PacketType>();
    const std::string text = clean(in.readString());
    if (!in.isComplete() || text.empty()) return;
    // Up to five lines at once, then one every second
    const uint32_t now = currentTick + 5 * TARGET_TPS; // so that nothing gets negative in the first seconds
    player.chatUsedUntil = std::max(player.chatUsedUntil, now - 5 * TARGET_TPS) + TARGET_TPS;
    if (player.chatUsedUntil > now + TARGET_TPS / 2) {
        player.chatUsedUntil -= TARGET_TPS;
        return sendChat(player.peer, "", "Not so fast, please.");
    }
    if (text[0] == '/') runPlayerCommand(id, player, text);
    else announce(player.name, text);
}

void Server::runPlayerCommand(PlayerId id, Player& player, const std::string& command) {
    const auto answer = [&](const std::string& text) { sendChat(player.peer, "", text); };
    const std::string name = command.substr(0, command.find(' '));
    const std::string argument = name.size() < command.size() ? clean(command.substr(name.size())) : "";

    if (name == "/players") {
        std::string list;
        for (const auto& [other, somebody] : players) list += (list.empty() ? "" : ", ") + somebody.name;
        return answer(clean(std::to_string(players.size()) + " here: " + list));
    }
    if (name == "/help") {
        answer("/players - who is here");
        if (options.canChangeMode) answer("/time sunrise, noon, sunset or midnight    /spawn - back to the start");
        return;
    }
    // The same permission as for changing between survival and creative
    if (!options.canChangeMode && (name == "/time" || name == "/spawn")) return answer("This server does not allow that.");
    if (name == "/time") {
        constexpr std::pair<const char*, float> TIMES[] = {{"sunrise", 0.0f}, {"noon", 0.25f}, {"sunset", 0.5f}, {"midnight", 0.75f}};
        for (const auto& [word, part] : TIMES) {
            if (argument != word) continue;
            // Always forward, so that nothing that remembers a time lies in the future.
            const uint32_t wanted = static_cast<uint32_t>(part * DayTime::DAY_LENGTH), now = static_cast<uint32_t>(getTime()) % DayTime::DAY_LENGTH;
            if (options.fixedTime >= 0) options.fixedTime = wanted; // the sun stands still, but somewhere else
            save.worldTime += (wanted + DayTime::DAY_LENGTH - now) % DayTime::DAY_LENGTH;
            for (auto& [other, somebody] : players) sendWorldTime(somebody);
            return announce("", player.name + " set the time to " + argument);
        }
        return answer("Use /time sunrise, noon, sunset or midnight");
    }
    if (name == "/spawn") {
        if (!player.isAlive()) return;
        return teleport(id, player, Dimension::NORMAL, worlds[Dimension::NORMAL]->getSpawn(), player.yaw, player.pitch);
    }
    answer("There is no command " + name + ". Try /help");
}
