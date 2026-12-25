#include <WorldGeneration/FarTerrainRenderer.hpp>
#include <Engine/Frustum.hpp>
#include <Engine/Tints.hpp>
#include <algorithm>

namespace {
    // Binding points, the same numbers as in vertexFar.glsl. 0 and 1 belong to WorldRenderer.
    constexpr GLuint TILE_BINDING = 2, FACE_BINDING = 3;
}

void FarTerrainRenderer::initialize(GLuint textureArray, GLuint tintMap, GLuint indexBuffer) {
    this->textureArray = textureArray;
    this->tintMap = tintMap;
    shader.initialize("Shaders/vertexFar.glsl", "Shaders/fragmentWorld.glsl");
    shader.use();
    shader.setInt("textureArray", 0);
    shader.setInt("tintMap", 1);
    shader.setInt("columnMap", 4);
    shader.setBool("isFar", true);
    shader.setInt("waterLayer", static_cast<int>(Texture::water));
    setTintLayers(shader);
    glCreateVertexArrays(1, &vertexArray);
    glVertexArrayElementBuffer(vertexArray, indexBuffer);
    glCreateBuffers(1, &commandBuffer);
    glCreateBuffers(1, &tileBuffer);
    glNamedBufferStorage(tileBuffer, (MOST_TILES + 256) * sizeof(glm::ivec4), nullptr, GL_DYNAMIC_STORAGE_BIT);
    for (int i = static_cast<int>(MOST_TILES) + 255; i >= 0; i--) freeSlots.push_back(i);
    glCreateTextures(GL_TEXTURE_2D, 1, &columnMap);
    glTextureStorage2D(columnMap, 1, GL_R8, MAP_SIZE, MAP_SIZE);
    glTextureParameteri(columnMap, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(columnMap, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

void FarTerrainRenderer::clean() {
    clear();
    glDeleteTextures(1, &columnMap);
    glDeleteBuffers(1, &faceBuffer);
    glDeleteBuffers(1, &tileBuffer);
    glDeleteBuffers(1, &commandBuffer);
    glDeleteVertexArrays(1, &vertexArray);
}

void FarTerrainRenderer::clear() {
    for (auto& [id, tile] : tiles) freeSlots.push_back(tile->slot);
    tiles.clear();
    requests.clear();
    chosen.clear();
    wanted.clear();
    hasChanged = true;
    hasSelected = false;
}

void FarTerrainRenderer::setColumnMap(glm::ivec2 corner, const std::vector<uint8_t>& map) {
    mapCorner = corner;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(columnMap, 0, 0, 0, MAP_SIZE, MAP_SIZE, GL_RED, GL_UNSIGNED_BYTE, map.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

// ---------------------------------------------------------------------------------------------
// Which tiles
// ---------------------------------------------------------------------------------------------

std::vector<FarTerrain::Id> FarTerrainRenderer::update(glm::vec3 playerPosition) {

    if (!isEnabled) return {};
    const glm::vec2 player(playerPosition.x, playerPosition.z);
    const glm::ivec2 place = ChunkMath::columnOf(playerPosition);
    if (place != lastPlace || hasChanged) {
        lastPlace = place;
        hasChanged = false;
        hasSelected = true;
        selection++;
        chosen.clear();
        wanted.clear();
        constexpr int TOP = FarTerrain::LEVELS - 1;
        const float size = static_cast<float>(FarTerrain::sizeOf(TOP));
        const glm::ivec2 first(glm::floor((player - FarTerrain::RADIUS) / size)), last(glm::floor((player + FarTerrain::RADIUS) / size));
        for (int z = first.y; z <= last.y; z++) for (int x = first.x; x <= last.x; x++) {
            const FarTerrain::Id id{TOP, {x, z}};
            if (id.distanceTo(player) < FarTerrain::RADIUS) select(id, player);
        }
        missing = wanted.size();
        // Large ones first, because each fills a large hole. Then the near ones.
        std::stable_sort(wanted.begin(), wanted.end(), [&](const FarTerrain::Id& a, const FarTerrain::Id& b) {
            return a.level != b.level ? a.level > b.level : a.distanceTo(player) < b.distanceTo(player);
        });
        if (tiles.size() > MOST_TILES) removeOldTiles();
        removeFarTiles(player);
        // What nobody wants any more does not have to be waited for.
        const ankerl::unordered_dense::set<FarTerrain::Id, FarTerrain::IdHash> stillWanted(wanted.begin(), wanted.end());
        for (auto it = requests.begin(); it != requests.end();) it = stillWanted.contains(it->first) ? it + 1 : requests.erase(it);
    }

    const Clock::time_point now = Clock::now();
    std::vector<FarTerrain::Id> toAsk;
    // The server ignores what is too far away by the time it reads it. Those are asked for again. On a slow
    // connection an answer can take long, but as long as others arrive, it is still on its way.
    if (now - lastArrival > PATIENCE) {
        for (auto it = requests.begin(); it != requests.end();) it = now - it->second > PATIENCE ? requests.erase(it) : it + 1;
    }
    for (const FarTerrain::Id& id : wanted) {
        if (requests.size() >= MOST_REQUESTS) break;
        if (!requests.try_emplace(id, now).second) continue; // on its way
        toAsk.push_back(id);
    }
    return toAsk;

}

bool FarTerrainRenderer::select(FarTerrain::Id id, glm::vec2 place) {
    const auto it = tiles.find(id);
    Tile* own = it == tiles.end() ? nullptr : it->second.get();
    if (own) own->lastNeeded = selection;

    if (id.level > 0 && id.distanceTo(place) < FarTerrain::SPLIT_DISTANCE[id.level]) {
        const size_t before = chosen.size();
        bool isCovered = true;
        for (int child = 0; child < 4; child++) {
            const bool isChildCovered = select({id.level - 1, id.position * 2 + glm::ivec2(child & 1, child >> 1)}, place);
            isCovered = isCovered && isChildCovered;
        }
        if (isCovered) return true;
        if (!own) {
            // Also ask for the large one: it is there sooner than four small ones.
            if (id.level == FarTerrain::LEVELS - 1) wanted.push_back(id);
            return false; // whatever there is of the children is still better than nothing
        }
        chosen.resize(before); // the large one covers all of it
        chosen.push_back({id, own});
        return true;
    }

    if (own) chosen.push_back({id, own});
    else wanted.push_back(id);
    return own != nullptr;
}

void FarTerrainRenderer::removeOldTiles() {
    std::vector<uint64_t> ages;
    for (const auto& [id, tile] : tiles) ages.push_back(tile->lastNeeded);
    std::nth_element(ages.begin(), ages.begin() + ages.size() / 3, ages.end());
    const uint64_t oldest = std::min(ages[ages.size() / 3], selection - 1); // never one that is drawn now
    for (auto it = tiles.begin(); it != tiles.end();) {
        if (it->second->lastNeeded > oldest) {
            ++it;
            continue;
        }
        freeSlots.push_back(it->second->slot);
        it = tiles.erase(it);
    }
}

// The colours of the land (tint map) repeat every 4096 blocks. A tile that is kept from further away would
// come back with the colours of another place.
void FarTerrainRenderer::removeFarTiles(glm::vec2 player) {
    constexpr float FURTHEST = 2000.0f;
    static_assert(FURTHEST + FarTerrain::RADIUS < 4096.0f);
    for (auto it = tiles.begin(); it != tiles.end();) {
        if (it->first.distanceTo(player) < FURTHEST) {
            ++it;
            continue;
        }
        freeSlots.push_back(it->second->slot);
        it = tiles.erase(it);
    }
}

// ---------------------------------------------------------------------------------------------
// Meshes
// ---------------------------------------------------------------------------------------------

void FarTerrainRenderer::addTile(const FarTerrain::Tile& tile) {
    requests.erase(tile.id);
    lastArrival = Clock::now();
    if (tiles.contains(tile.id)) repeats++;
    if (tiles.contains(tile.id) || freeSlots.empty()) return;
    auto added = std::make_unique<Tile>();
    added->slot = freeSlots.back();
    freeSlots.pop_back();
    added->lastNeeded = selection;
    added->faces.allocator = &allocator;
    added->lowest = WorldConfig::MAX_HEIGHT;
    for (const FarTerrain::Cell& cell : tile.cells) {
        added->lowest = std::min(added->lowest, static_cast<int>(cell.height));
        added->highest = std::max(added->highest, static_cast<int>(cell.height) + 1);
    }
    added->lowest -= 3 * FarTerrain::stepOf(tile.id.level); // the walls at the edge reach deeper
    std::vector<glm::uvec2> faces;
    createMesh(tile, faces, added->faces);
    upload(*added, faces);
    const glm::ivec4 info(tile.id.origin(), FarTerrain::stepOf(tile.id.level), 0);
    glNamedBufferSubData(tileBuffer, added->slot * sizeof(info), sizeof(info), &info);
    tiles[tile.id] = std::move(added);
    hasChanged = true;
}

// Faces: x (5 bits), z (5), direction (3), texture (8), length - 1 (3), then the heights of the upper and
// the lower edge (10 bits each). Sorted by direction like the faces of a section.
//
// Equal faces next to each other become a single long one, which saves about half of them. It never
// leaves its column, because the shader decides for each column whether to draw it.
void FarTerrainRenderer::createMesh(const FarTerrain::Tile& tile, std::vector<glm::uvec2>& faces, FaceRange& range) const {
    constexpr glm::ivec2 STEPS[4] = {{0, 1}, {0, -1}, {-1, 0}, {1, 0}}; // as in Direction
    const int step = FarTerrain::stepOf(tile.id.level);
    const int cellsPerColumn = WorldConfig::CHUNK_SIZE / step;
    // Empty when there is nothing to see
    const auto faceAt = [&](int x, int z, int direction) -> glm::uvec2 {
        const FarTerrain::Cell& cell = tile.at(x, z);
        const auto pack = [&](Texture texture, int upper, int lower) {
            return glm::uvec2(static_cast<uint32_t>(direction << 10 | static_cast<int>(texture) << 13), static_cast<uint32_t>(upper | std::max(lower, 0) << 10));
        };
        if (direction == static_cast<int>(Direction::UP)) return pack(infoOf(cell.block).top, cell.height + 1, 0);
        const glm::ivec2 other = glm::ivec2(x, z) + STEPS[direction];
        const FarTerrain::Cell& neighbour = tile.at(other.x, other.y);
        // The next tile may be finer or coarser and end at other heights. A wall that goes a little
        // deeper closes every gap between the two.
        const bool isEdge = other.x < 0 || other.y < 0 || other.x >= FarTerrain::CELLS || other.y >= FarTerrain::CELLS;
        if (!isEdge && neighbour.height >= cell.height) return glm::uvec2(0);
        const int lower = isEdge ? std::min(neighbour.height, cell.height) + 1 - 2 * step : neighbour.height + 1;
        return pack(infoOf(cell.block).side, cell.height + 1, lower);
    };
    for (int direction = 0; direction < DIRECTIONS; direction++) {
        range.directionStarts[direction] = static_cast<uint16_t>(faces.size());
        const bool isAlongZ = direction == static_cast<int>(Direction::LEFT) || direction == static_cast<int>(Direction::RIGHT);
        for (int row = 0; row < FarTerrain::CELLS; row++) {
            for (int first = 0; first < FarTerrain::CELLS;) {
                const auto at = [&](int along) { return isAlongZ ? faceAt(row, along, direction) : faceAt(along, row, direction); };
                const glm::uvec2 face = at(first);
                int length = 1;
                while ((first + length) % cellsPerColumn != 0 && at(first + length) == face) length++;
                if (face != glm::uvec2(0)) {
                    const int x = isAlongZ ? row : first, z = isAlongZ ? first : row;
                    faces.push_back({face.x | static_cast<uint32_t>(x | z << 5 | (length - 1) << 21), face.y});
                }
                first += length;
            }
        }
    }
    range.directionStarts[DIRECTIONS] = static_cast<uint16_t>(faces.size());
}

void FarTerrainRenderer::upload(Tile& tile, const std::vector<glm::uvec2>& faces) {
    std::optional<size_t> offset;
    while (!(offset = allocator.allocate(faces.size()))) {
        // Twice as large, like the buffer of WorldRenderer
        const size_t oldCapacity = allocator.getCapacity(), newCapacity = oldCapacity == 0 ? 1 << 20 : oldCapacity * 2;
        GLuint larger;
        glCreateBuffers(1, &larger);
        glNamedBufferStorage(larger, newCapacity * sizeof(glm::uvec2), nullptr, GL_DYNAMIC_STORAGE_BIT);
        if (oldCapacity > 0) glCopyNamedBufferSubData(faceBuffer, larger, 0, 0, oldCapacity * sizeof(glm::uvec2));
        glDeleteBuffers(1, &faceBuffer);
        faceBuffer = larger;
        allocator.grow(newCapacity);
    }
    tile.faces.offset = static_cast<uint32_t>(*offset);
    tile.faces.capacity = tile.faces.count = static_cast<uint32_t>(faces.size());
    glNamedBufferSubData(faceBuffer, *offset * sizeof(glm::uvec2), faces.size() * sizeof(glm::uvec2), faces.data());
}

// ---------------------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------------------

void FarTerrainRenderer::draw(const glm::mat4& viewProjection, glm::vec3 camera, bool isCullingEnabled) {

    facesDrawn = 0;
    if (!isEnabled || chosen.empty()) return;
    const Frustum frustum(viewProjection);
    commands.clear();
    for (const auto& [id, tile] : chosen) {
        const glm::vec2 corner(id.origin());
        const float size = static_cast<float>(FarTerrain::sizeOf(id.level));
        const glm::vec3 low(corner.x, tile->lowest, corner.y), high(corner.x + size, tile->highest, corner.y + size);
        if (isCullingEnabled && !frustum.mayContain(low, high)) continue;
        // Order as in Direction. Nobody looks at the land from below.
        const bool isVisible[DIRECTIONS] = {camera.z > low.z, camera.z < high.z, camera.x < high.x, camera.x > low.x, true};
        for (int direction = 0; direction < DIRECTIONS; direction++) {
            if (isCullingEnabled && !isVisible[direction]) continue;
            const uint32_t start = tile->faces.directionStarts[direction];
            while (direction < DIRECTIONS - 1 && (!isCullingEnabled || isVisible[direction + 1])) direction++;
            const uint32_t count = tile->faces.directionStarts[direction + 1] - start;
            if (count == 0) continue;
            DrawElementsIndirectCommand command;
            command.count = count * 6;
            command.instanceCount = 1;
            command.firstIndex = 0;
            command.baseVertex = (tile->faces.offset + start) * 4;
            command.baseInstance = tile->slot;
            commands.push_back(command);
            facesDrawn += count;
        }
    }
    if (commands.empty()) return;

    shader.use();
    shader.setIVec2("mapCorner", mapCorner);
    glBindTextureUnit(0, textureArray);
    glBindTextureUnit(1, tintMap);
    glBindTextureUnit(4, columnMap);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, TILE_BINDING, tileBuffer);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, FACE_BINDING, faceBuffer);
    glBindVertexArray(vertexArray);
    // New storage in every frame: the driver keeps the old one until the GPU has read it.
    glNamedBufferData(commandBuffer, commands.size() * sizeof(DrawElementsIndirectCommand), commands.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, commandBuffer);
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, nullptr, static_cast<GLsizei>(commands.size()), 0);

}
