#include <UI/Minimap.hpp>
#include <WorldGeneration/World.hpp>
#include <algorithm>
#include <cmath>

void Minimap::initialize(GLuint textureArray) {
    glCreateTextures(GL_TEXTURE_2D, 1, &texture);
    glTextureStorage2D(texture, 1, GL_RGBA8, WIDTH, WIDTH);
    glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    // The smallest version of each texture is a single pixel: its average, made by the graphics card.
    constexpr int COUNT = static_cast<int>(Texture::COUNT) - 1, LAST_LEVEL = 4;
    std::vector<uint8_t> pixels(COUNT * 4);
    glGetTextureImage(textureArray, LAST_LEVEL, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());
    colors.assign(COUNT + 1, glm::vec3(0.0f));
    for (int i = 0; i < COUNT; i++) colors[i + 1] = glm::vec3(pixels[i * 4], pixels[i * 4 + 1], pixels[i * 4 + 2]) / 255.0f;
}

void Minimap::clean() {
    glDeleteTextures(1, &texture);
    texture = 0;
}

uint32_t Minimap::colorAt(const World& world, int x, int z) const {
    const int height = world.getSkyHeight(x, z);
    if (height <= 0) return 0;
    const IWorldAccessor& blocks = world;
    const Block block = blocks.getBlockAt({x, height - 1, z});
    const World::LocalClimate climate = world.getClimateAt(glm::vec3(x, 0.0f, z));
    const Texture top = infoOf(block).top;
    glm::vec3 color = colors[static_cast<int>(top)];
    if (top <= LAST_GRASS_TINTED) color *= BiomeColor::grass(climate.temperature, climate.humidity, climate.biome);
    else if (top <= LAST_FOLIAGE_TINTED) color *= BiomeColor::foliage(climate.temperature, climate.humidity, climate.biome) * 0.85f;
    if (isWater(block)) {
        // Darker where it is deep
        int depth = 1;
        while (depth < 16 && isWater(blocks.getBlockAt({x, height - 1 - depth, z}))) depth++;
        color = BiomeColor::water(climate.temperature, climate.humidity, climate.biome) * (1.05f - 0.035f * static_cast<float>(depth));
    } else {
        // Light from the north-west: slopes towards it are brighter, the others darker.
        const int north = world.getSkyHeight(x, z - 1), west = world.getSkyHeight(x - 1, z);
        const int slope = (north > 0 ? height - north : 0) + (west > 0 ? height - west : 0);
        color *= 1.0f + 0.09f * static_cast<float>(std::clamp(slope, -4, 4));
    }
    const glm::uvec3 bytes(glm::clamp(color, 0.0f, 1.0f) * 255.0f + 0.5f);
    return bytes.r | bytes.g << 8 | bytes.b << 16 | 0xFF000000u;
}

uint32_t Minimap::readPixel(int x, int z) const {
    uint32_t pixel = 0;
    glGetTextureSubImage(texture, 0, x & (WIDTH - 1), z & (WIDTH - 1), 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(pixel), &pixel);
    return pixel;
}

void Minimap::paint(const World& world, glm::ivec2 column) {
    std::array<uint32_t, 16 * 16> pixels;
    for (int z = 0; z < 16; z++) for (int x = 0; x < 16; x++) pixels[z * 16 + x] = colorAt(world, column.x * 16 + x, column.y * 16 + z);
    glTextureSubImage2D(texture, 0, (column.x & (COLUMNS - 1)) * 16, (column.y & (COLUMNS - 1)) * 16, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
}

void Minimap::update(const World& world, glm::vec3 player, DimensionId dimension) {
    if (std::exchange(shownDimension, dimension) != dimension) clear();
    if (Dimension::isQuiet(dimension)) return;
    const glm::ivec2 center = ChunkMath::columnOf(glm::ivec3(glm::floor(player)));
    // From near to far, in squares around the player
    int count = 0;
    for (int ring = 0; ring <= COLUMNS / 2 && count < PAINTED_PER_TICK; ring++) {
        for (int z = -ring; z <= ring && count < PAINTED_PER_TICK; z++) {
            for (int x = -ring; x <= ring && count < PAINTED_PER_TICK; x += std::abs(z) == ring ? 1 : std::max(1, 2 * ring)) {
                if (x == COLUMNS / 2 || z == COLUMNS / 2) continue; // would be the same square as on the other side
                const glm::ivec2 column = center + glm::ivec2(x, z);
                Square& square = squares[slotOf(column)];
                std::shared_ptr<const SkyHeights> heights = world.getSkyHeights(column);
                if (!heights || (square.column == column && square.heights == heights && !square.isEdgeOld)) continue;
                paint(world, column);
                count++;
                if (square.column != column || square.heights != heights) {
                    // The slopes at the edge of the next columns depend on this one.
                    for (const glm::ivec2 next : {column + glm::ivec2(1, 0), column + glm::ivec2(0, 1)}) if (squares[slotOf(next)].column == next) squares[slotOf(next)].isEdgeOld = true;
                }
                square = {column, std::move(heights), false};
            }
        }
    }
}

void Minimap::draw(ImDrawList* drawList, Size size, float scale, glm::vec3 player, float yaw, const std::vector<EntityPose>& entities) const {
    if (size == OFF || Dimension::isQuiet(shownDimension)) return; // there is no map of those places

    // Everything in whole pixels of the screen, so that each block is a clean square
    const float pixel = std::max(1.0f, std::round((size == LARGE ? 2.0f : 1.5f) * scale));
    const int blocks = size == LARGE ? 208 : 96;
    const float width = pixel * static_cast<float>(blocks), margin = 12.0f * scale;
    const ImVec2 corner(std::floor(ImGui::GetIO().DisplaySize.x - width - margin), std::floor(margin)), end(corner.x + width, corner.y + width);
    const glm::vec2 first = glm::vec2(player.x, player.z) - static_cast<float>(blocks) / 2.0f; // the block in the corner
    const auto onScreen = [&](glm::vec2 place) { return ImVec2(corner.x + (place.x - first.x) * pixel, corner.y + (place.y - first.y) * pixel); };

    drawList->AddRectFilled(ImVec2(corner.x - 3 * scale, corner.y - 3 * scale), ImVec2(end.x + 3 * scale, end.y + 3 * scale), IM_COL32(12, 16, 18, 210), 3 * scale);
    drawList->PushClipRect(corner, end, true);
    // Square by square, only what is really there: a square can still show land from the other side of the picture.
    const glm::ivec2 from = glm::floor(first / 16.0f), to = glm::floor((first + static_cast<float>(blocks)) / 16.0f);
    for (int z = from.y; z <= to.y; z++) {
        for (int x = from.x; x <= to.x; x++) {
            const glm::ivec2 column(x, z);
            if (squares[slotOf(column)].column != column) continue;
            const ImVec2 start((x & (COLUMNS - 1)) / static_cast<float>(COLUMNS), (z & (COLUMNS - 1)) / static_cast<float>(COLUMNS));
            drawList->AddImage(static_cast<ImTextureID>(texture), onScreen(glm::vec2(column) * 16.0f), onScreen(glm::vec2(column + 1) * 16.0f), start,
                               ImVec2(start.x + 1.0f / COLUMNS, start.y + 1.0f / COLUMNS));
        }
    }
    for (const EntityPose& entity : entities) {
        if (entity.type != EntityType::PLAYER) continue;
        const ImVec2 place = onScreen({entity.position.x, entity.position.z});
        drawList->AddCircleFilled(place, 4.5f * scale, IM_COL32(0, 0, 0, 200));
        drawList->AddCircleFilled(place, 3.2f * scale, IM_COL32(255, 235, 120, 255));
        if (size != LARGE) continue;
        const float text = 13.0f * scale, half = ImGui::GetFont()->CalcTextSizeA(text, FLT_MAX, 0.0f, entity.name.c_str()).x / 2;
        drawList->AddText(ImGui::GetFont(), text, ImVec2(place.x - half + 1, place.y + 6 * scale + 1), IM_COL32(0, 0, 0, 220), entity.name.c_str());
        drawList->AddText(ImGui::GetFont(), text, ImVec2(place.x - half, place.y + 6 * scale), IM_COL32_WHITE, entity.name.c_str());
    }
    // Yourself: an arrow in the middle
    const ImVec2 middle = onScreen({player.x, player.z});
    const float angle = glm::radians(yaw);
    const auto tip = [&](float turn, float length) { return ImVec2(middle.x + std::cos(angle + turn) * length * scale, middle.y + std::sin(angle + turn) * length * scale); };
    for (const auto& [color, grow] : {std::pair(IM_COL32(0, 0, 0, 220), 2.2f), std::pair(IM_COL32_WHITE, 0.0f)}) {
        drawList->AddTriangleFilled(tip(0.0f, 8.0f + grow * 1.5f), tip(2.5f, 6.5f + grow), middle, color);
        drawList->AddTriangleFilled(tip(0.0f, 8.0f + grow * 1.5f), middle, tip(-2.5f, 6.5f + grow), color);
    }
    drawList->PopClipRect();

    char line[64];
    snprintf(line, sizeof(line), "%d, %d", static_cast<int>(std::floor(player.x)), static_cast<int>(std::floor(player.z)));
    const float text = 14.0f * scale;
    const auto write = [&](ImVec2 place, const char* words) {
        drawList->AddText(ImGui::GetFont(), text, ImVec2(place.x + 1, place.y + 1), IM_COL32(0, 0, 0, 220), words);
        drawList->AddText(ImGui::GetFont(), text, place, IM_COL32_WHITE, words);
    };
    write(ImVec2(corner.x + (width - ImGui::GetFont()->CalcTextSizeA(text, FLT_MAX, 0.0f, "N").x) / 2, corner.y + 2 * scale), "N");
    write(ImVec2(corner.x + (width - ImGui::GetFont()->CalcTextSizeA(text, FLT_MAX, 0.0f, line).x) / 2, end.y + 5 * scale), line);
}
