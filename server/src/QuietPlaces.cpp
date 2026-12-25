#include <ColumnGenerator.hpp>
#include <Dimension.hpp>
#include <QuietMaze.hpp>
#include <cstdlib>

// The three quiet places. Each begins as solid material, and the rooms are cut out of it. Nothing here
// needs noise: what makes these places feel wrong is that they are too regular, and then once in a while
// they are not.

namespace {

    using Passage = QuietMaze::Passage;
    constexpr int SIZE = WorldConfig::CHUNK_SIZE;
    constexpr int FLOOR = Dimension::QUIET_FLOOR;

    // The column being made. Positions are blocks of the world; what lies outside the column is ignored.
    class Canvas {
        public:
            Canvas(glm::ivec2 column, Block material) : corner(column * SIZE), result(std::make_shared<ChunkColumn>()) {
                result->position = column;
                for (SectionPtr& section : result->blocks.sections) section = Section::uniform(material);
                result->climate.temperature.fill(128);
                result->climate.humidity.fill(128);
                result->climate.biome.fill(Biome::NOWHERE);
            }
            glm::ivec2 corner;
            void set(int x, int y, int z, Block block) {
                x -= corner.x;
                z -= corner.y;
                if (x < 0 || z < 0 || x >= SIZE || z >= SIZE) return;
                std::unique_ptr<Section::Blocks>& section = sections[y / SIZE];
                if (!section) {
                    section = std::make_unique<Section::Blocks>();
                    result->blocks.sections[y / SIZE]->copyTo(*section);
                }
                (*section)[Section::index(x, y % SIZE, z)] = block;
            }
            void fill(glm::ivec3 low, glm::ivec3 high, Block block) { // high belongs to it
                for (int y = low.y; y <= high.y; y++) for (int z = low.z; z <= high.z; z++) for (int x = low.x; x <= high.x; x++) set(x, y, z, block);
            }
            void fillSection(int height, Block block) { result->blocks.sections[height] = Section::uniform(block); }
            std::shared_ptr<ChunkColumn> finish() {
                for (int height = 0; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) {
                    if (sections[height]) result->blocks.sections[height] = Section::fromBlocks(*sections[height]);
                }
                return std::move(result);
            }
        private:
            std::shared_ptr<ChunkColumn> result;
            std::array<std::unique_ptr<Section::Blocks>, WorldConfig::CHUNK_COLUMN_HEIGHT> sections; // those that are not uniform
    };

    // One room out of every area of `rooms` x `rooms` gets a door, so the next one is never further away
    // than the diagonal of two areas. `lane` keeps the doors of different kinds out of the same room.
    bool hasDoor(const QuietMaze& maze, glm::ivec2 room, int rooms, uint32_t kind, int lane) {
        const glm::ivec2 area(ChunkMath::floorDiv(room.x, rooms), ChunkMath::floorDiv(room.y, rooms));
        const uint32_t random = maze.hash(area, kind);
        const glm::ivec2 chosen = area * rooms + glm::ivec2(static_cast<int>(random % (rooms / 2)) * 2 + lane, static_cast<int>((random >> 8) % rooms));
        return room == chosen;
    }

    // A door frame that stands alone in the middle of a room. Behind it is the rest of the room, or not.
    void placeDoor(Canvas& canvas, int x, int z, Block inside, bool hasSign) {
        canvas.fill({x - 1, FLOOR + 1, z}, {x + 1, FLOOR + 3, z}, Block::DOOR_FRAME);
        canvas.fill({x, FLOOR + 1, z}, {x, FLOOR + 2, z}, inside);
        if (hasSign) canvas.set(x, FLOOR + 3, z, Block::EXIT_SIGN);
    }

    // -----------------------------------------------------------------------------------------
    // Level one: the offices
    // -----------------------------------------------------------------------------------------

    class Offices : public ColumnGenerator {
        public:

            explicit Offices(int seed) : maze(static_cast<uint32_t>(seed) * 3u + 101u, 0.45f, 0.5f) {}

            std::shared_ptr<ChunkColumn> generate(glm::ivec2 column) const override {
                Canvas canvas(column, Block::OFFICE_WALL);
                const glm::ivec2 first = column * (SIZE / ROOM);
                const glm::ivec2 region = QuietMaze::regionOf(first); // a column never lies in two of them
                const QuietMaze::Region plan = maze.plan(region);
                for (int z = 0; z < SIZE / ROOM; z++) for (int x = 0; x < SIZE / ROOM; x++) addRoom(canvas, first + glm::ivec2(x, z), region, plan);
                return canvas.finish();
            }

        private:

            static constexpr int ROOM = 8; // blocks, the wall in the west and north included
            enum class Kind { ROOMS, HALL, CORRIDORS };
            QuietMaze maze;

            static bool isExit(const QuietMaze& maze, glm::ivec2 room) { return hasDoor(maze, room, 24, 20, 0); }
            static bool isWayOn(const QuietMaze& maze, glm::ivec2 room) { return hasDoor(maze, room, 32, 21, 1); }

            Kind kindOf(glm::ivec2 region) const {
                const float value = maze.fraction(region, 30);
                const Kind kind = value < 0.08f ? Kind::HALL : value < 0.22f ? Kind::CORRIDORS : Kind::ROOMS;
                if (kind == Kind::ROOMS) return kind;
                // Doors stand in the middle of a room, and a corridor has no room for them.
                for (int z = 0; z < QuietMaze::REGION; z++) for (int x = 0; x < QuietMaze::REGION; x++) {
                    const glm::ivec2 room = region * QuietMaze::REGION + glm::ivec2(x, z);
                    if (isExit(maze, room) || isWayOn(maze, room)) return Kind::ROOMS;
                }
                return kind;
            }

            void addRoom(Canvas& canvas, glm::ivec2 room, glm::ivec2 region, const QuietMaze::Region& plan) const {

                const Kind kind = kindOf(region);
                const int index = QuietMaze::indexOf(room);
                const glm::ivec2 inRegion(room.x & (QuietMaze::REGION - 1), room.y & (QuietMaze::REGION - 1));
                const int x0 = room.x * ROOM, z0 = room.y * ROOM;
                const uint32_t random = maze.hash(room, 40);
                // Some parts of the building are a little too low.
                const int ceiling = kind == Kind::HALL ? FLOOR + 14 : maze.fraction(region, 31) < 0.25f ? FLOOR + 4 : FLOOR + 5;
                const bool isInnerWest = inRegion.x > 0, isInnerNorth = inRegion.y > 0;
                Passage west = plan.west[index], north = plan.north[index];
                if (kind == Kind::HALL && isInnerWest) west = Passage::OPEN;
                if (kind == Kind::HALL && isInnerNorth) north = Passage::OPEN;

                const auto isFree = [&](int x, int z) { // place in the room, 0 to 7
                    if (kind == Kind::CORRIDORS && x > 0 && z > 0) return isInCorridor(x, z, inRegion, plan);
                    if (x == 0 && z == 0) {
                        // Where four walls would meet. In a hall every second one stays as a pillar.
                        if (kind == Kind::HALL && isInnerWest && isInnerNorth) return room.x % 2 != 0 || room.y % 2 != 0;
                        return false;
                    }
                    if (kind == Kind::CORRIDORS && ((x == 0 && isInnerWest) || (z == 0 && isInnerNorth))) return isInCorridor(x, z, inRegion, plan);
                    const Passage passage = x == 0 ? west : z == 0 ? north : Passage::OPEN;
                    const int along = x == 0 ? z : x, door = 2 + static_cast<int>((x == 0 ? random : random >> 4) % 4);
                    return passage == Passage::OPEN || (passage == Passage::DOOR && (along == door || along == door + 1));
                };

                for (int z = 0; z < ROOM; z++) for (int x = 0; x < ROOM; x++) {
                    if (!isFree(x, z)) {
                        canvas.set(x0 + x, FLOOR + 1, z0 + z, Block::OFFICE_WALL_BASE);
                        continue;
                    }
                    const bool isDoorway = (x == 0 && west == Passage::DOOR) || (z == 0 && north == Passage::DOOR);
                    // At the border of a hall there is a wall above the passages.
                    const bool isBorder = (x == 0 && !isInnerWest) || (z == 0 && !isInnerNorth);
                    const int top = isDoorway ? FLOOR + 4 : isBorder ? std::min(ceiling, FLOOR + 4) : ceiling;
                    const glm::ivec2 place(x0 + x, z0 + z);
                    const bool isStained = maze.fraction({ChunkMath::floorDiv(place.x, 3), ChunkMath::floorDiv(place.y, 3)}, 41) < 0.06f && maze.fraction(place, 42) < 0.8f;
                    canvas.set(place.x, FLOOR, place.y, isStained ? Block::STAINED_CARPET : Block::CARPET);
                    canvas.fill({place.x, FLOOR + 1, place.y}, {place.x, top - 1, place.y}, Block::AIR);
                    canvas.set(place.x, top, place.y, isDoorway ? Block::OFFICE_WALL : Block::CEILING_TILE);
                }

                // Lights: two pairs of panels in each room. Some are dead, in some parts most of them.
                const float dead = maze.fraction(region, 32) < 0.15f ? 0.7f : 0.12f;
                const bool isDead = maze.fraction(room, 43) < dead;
                for (int z : {2, 6}) for (int x : {4, 5}) canvas.set(x0 + x, ceiling, z0 + z, isDead ? Block::DEAD_PANEL : Block::LIGHT_PANEL);

                if (isExit(maze, room)) return placeDoor(canvas, x0 + 4, z0 + 4, Block::DAYLIGHT_DOOR, true);
                if (isWayOn(maze, room)) return placeDoor(canvas, x0 + 4, z0 + 4, Block::COLD_DOOR, false);
                if (kind != Kind::ROOMS) return;

                // Now and then something is off.
                switch (maze.hash(room, 44) % 160) {
                    case 0: // a door frame that leads nowhere
                        return placeDoor(canvas, x0 + 4, z0 + 4, Block::AIR, false);
                    case 1: // stairs into the ceiling
                        for (int i = 0; i < ceiling - FLOOR - 1; i++) canvas.fill({x0 + 2 + i, FLOOR + 1, z0 + 3}, {x0 + 2 + i, FLOOR + 1 + i, z0 + 4}, Block::OFFICE_WALL);
                        return;
                    case 2: // a wall that does not reach the floor
                        return canvas.fill({x0 + 2, FLOOR + 3, z0 + 4}, {x0 + 6, ceiling - 1, z0 + 4}, Block::OFFICE_WALL);
                    case 3: // all lights in one corner
                        for (int z = 1; z < 4; z++) for (int x = 1; x < 4; x++) canvas.set(x0 + x, ceiling, z0 + z, Block::LIGHT_PANEL);
                        return;
                    case 4: // carpet on the ceiling
                        for (int z = 1; z < ROOM; z++) for (int x = 1; x < ROOM; x++) if (z != 2 && z != 6) canvas.set(x0 + x, ceiling, z0 + z, Block::CARPET);
                        return;
                    default: return;
                }

            }

            // Long parallel corridors that become narrow in the middle, with one across at each end.
            static bool isInCorridor(int x, int z, glm::ivec2 inRegion, const QuietMaze::Region& plan) {
                constexpr int LAST = QuietMaze::REGION - 1;
                const bool isNarrow = inRegion.x == 3 || inRegion.x == 4;
                if (z >= 3 && z <= 5 && (!isNarrow || z == 4)) return true;
                if (x < 2 || x > 5) return false;
                if (inRegion.x == 0 || inRegion.x == LAST) return true;
                // From the passages to the regions in the north and the south to the nearest corridor
                if (inRegion.y == 0 && z <= 5 && plan.north[inRegion.x] != Passage::CLOSED) return true;
                return inRegion.y == LAST && z >= 3;
            }

    };

    // -----------------------------------------------------------------------------------------
    // Level two: the pools
    // -----------------------------------------------------------------------------------------

    class Pools : public ColumnGenerator {
        public:

            explicit Pools(int seed) : maze(static_cast<uint32_t>(seed) * 5u + 211u, 0.4f, 0.45f) {}

            std::shared_ptr<ChunkColumn> generate(glm::ivec2 column) const override {
                Canvas canvas(column, Block::POOL_TILE);
                const QuietMaze::Region plan = maze.plan(QuietMaze::regionOf(column)); // one room is one column
                const int index = QuietMaze::indexOf(column);
                const Passage west = plan.west[index], north = plan.north[index];
                const int x0 = canvas.corner.x, z0 = canvas.corner.y;
                const int ceiling = ceilingOf(column);

                // The room, and the passages through the walls in the west and in the north
                canvas.fill({x0 + 1, FLOOR + 1, z0 + 1}, {x0 + 15, ceiling - 1, z0 + 15}, Block::AIR);
                const int westTop = std::min(ceiling, ceilingOf(column - glm::ivec2(1, 0))), northTop = std::min(ceiling, ceilingOf(column - glm::ivec2(0, 1)));
                for (int i = 1; i < SIZE; i++) {
                    if (const int top = passageTop(west, i, westTop); top > 0) canvas.fill({x0, FLOOR + 1, z0 + i}, {x0, FLOOR + top, z0 + i}, Block::AIR);
                    if (const int top = passageTop(north, i, northTop); top > 0) canvas.fill({x0 + i, FLOOR + 1, z0}, {x0 + i, FLOOR + top, z0}, Block::AIR);
                }
                // A blue line along the walls
                for (int i = 0; i < SIZE; i++) {
                    if (passageTop(west, i, westTop) == 0) canvas.set(x0, FLOOR + 3, z0 + i, Block::POOL_TRIM);
                    if (passageTop(north, i, northTop) == 0) canvas.set(x0 + i, FLOOR + 3, z0, Block::POOL_TRIM);
                }

                const bool isExit = hasDoor(maze, column, 12, 20, 0), isWayOn = hasDoor(maze, column, 14, 21, 1);
                const float kind = maze.fraction(column, 40);
                if (isExit || isWayOn) {
                    placeDoor(canvas, x0 + 8, z0 + 8, isExit ? Block::DAYLIGHT_DOOR : Block::COLD_DOOR, isExit);
                } else if (kind < 0.55f) {
                    // A pool with one to three blocks of water
                    addPool(canvas, {x0 + 4, z0 + 4}, {x0 + 12, z0 + 12}, 1 + static_cast<int>(maze.hash(column, 41) % 3));
                } else if (kind < 0.72f) {
                    addPool(canvas, {x0 + 1, z0 + 1}, {x0 + 15, z0 + 15}, 1); // the whole floor is under water
                } else if (kind < 0.86f) {
                    // Stairs that lead under the surface, into the dark
                    addPool(canvas, {x0 + 3, z0 + 4}, {x0 + 13, z0 + 12}, 9);
                    for (int i = 0; i < 9; i++) canvas.fill({x0 + 3 + i, FLOOR - 8, z0 + 4}, {x0 + 3 + i, FLOOR - 1 - i, z0 + 6}, Block::POOL_TILE);
                } else {
                    for (int z : {4, 11}) for (int x : {4, 11}) canvas.fill({x0 + x, FLOOR + 1, z0 + z}, {x0 + x + 1, ceiling - 1, z0 + z + 1}, Block::POOL_TILE);
                }

                if (maze.fraction(column, 42) < 0.75f || isExit) {
                    for (int z : {4, 11}) for (int x : {4, 11}) canvas.fill({x0 + x, ceiling, z0 + z}, {x0 + x + 1, ceiling, z0 + z}, Block::POOL_LIGHT);
                }
                return canvas.finish();
            }

        private:

            QuietMaze maze;

            // Neighbouring rooms often share a height, because it is chosen for pairs of rooms.
            int ceilingOf(glm::ivec2 room) const {
                constexpr int HEIGHTS[4] = {6, 7, 10, 14};
                return FLOOR + HEIGHTS[maze.hash({ChunkMath::floorDiv(room.x, 2), ChunkMath::floorDiv(room.y, 2)}, 30) % 4];
            }

            // How high the opening is at one place of a wall, 0 for the wall itself. Doors are arches.
            static int passageTop(Passage passage, int along, int ceiling) {
                if (along == 0 || passage == Passage::CLOSED) return 0;
                const int fromMiddle = std::min(std::abs(along - 8), std::abs(along - 7));
                if (passage == Passage::OPEN) return along >= 2 && along <= 14 ? ceiling - FLOOR - 1 : 0;
                return fromMiddle > 2 ? 0 : fromMiddle == 2 ? 3 : fromMiddle == 1 ? 4 : 5;
            }

            void addPool(Canvas& canvas, glm::ivec2 low, glm::ivec2 high, int depth) const {
                canvas.fill({low.x, FLOOR - depth + 1, low.y}, {high.x, FLOOR, high.y}, Block::WATER);
                for (int x = low.x - 1; x <= high.x + 1; x++) for (int z = low.y - 1; z <= high.y + 1; z++) {
                    const bool isRim = x < low.x || z < low.y || x > high.x || z > high.y;
                    if (isRim) canvas.set(x, FLOOR, z, Block::POOL_TRIM);
                }
                // The light comes from below.
                const glm::ivec2 middle = (low + high) / 2;
                if (depth <= 3) for (int x : {low.x + 2, high.x - 2}) for (int z : {low.y + 2, high.y - 2}) canvas.set(x, FLOOR - depth, z, Block::POOL_LIGHT);
                else canvas.set(high.x, FLOOR - depth, middle.y, Block::POOL_LIGHT);
            }

    };

    // -----------------------------------------------------------------------------------------
    // Level three: the street
    // -----------------------------------------------------------------------------------------

    class Street : public ColumnGenerator {
        public:

            explicit Street(int seed) : maze(static_cast<uint32_t>(seed) * 7u + 307u, 0.0f, 0.0f) {}

            std::shared_ptr<ChunkColumn> generate(glm::ivec2 column) const override {
                Canvas canvas(column, Block::DIRT);
                for (int height = FLOOR / SIZE; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) canvas.fillSection(height, Block::AIR);
                const int x0 = canvas.corner.x;
                for (int z = canvas.corner.y; z < canvas.corner.y + SIZE; z++) {
                    // Whoever walks away from the street comes to the same street.
                    const int number = ChunkMath::floorDiv(z + PERIOD / 2, PERIOD);
                    const int fromMiddle = z - number * PERIOD, side = fromMiddle < 0 ? 0 : 1;
                    const int distance = side ? fromMiddle : -fromMiddle - 1; // 0 is next to the middle, on both sides
                    addLine(canvas, x0, z, distance, {column.x, number * 2 + side});
                }
                return canvas.finish();
            }

        private:

            static constexpr int PERIOD = 96;
            static constexpr int FRONT = 13, BACK = 23, EAVES = FLOOR + 5; // the house, measured from the middle of the road
            QuietMaze maze; // only for its random numbers

            // One line of blocks along the street. There is one house in each column.
            void addLine(Canvas& canvas, int x0, int z, int distance, glm::ivec2 house) const {

                const Block ground = distance <= 3 ? Block::ASPHALT : distance <= 5 ? Block::PAVEMENT : Block::GRASS;
                canvas.fill({x0, FLOOR, z}, {x0 + SIZE - 1, FLOOR, z}, ground);
                if (distance == 0) for (int x = 2; x < 6; x++) canvas.set(x0 + x, FLOOR, z, Block::PAVEMENT); // the line in the middle
                if (distance > 5 && distance < FRONT) canvas.fill({x0 + 7, FLOOR, z}, {x0 + 8, FLOOR, z}, Block::PAVEMENT);

                // A lamp post at every second house. A few are dark.
                if (distance == 5 && (house.x & 1) == 0) {
                    canvas.fill({x0, FLOOR + 1, z}, {x0, FLOOR + 5, z}, Block::DOOR_FRAME);
                    canvas.set(x0, FLOOR + 6, z, maze.fraction(house, 1) < 0.15f ? Block::DEAD_PANEL : Block::LAMP);
                }
                // Hedges between the gardens, and behind them with a gap
                if (distance > FRONT && distance <= 33) canvas.fill({x0, FLOOR + 1, z}, {x0, FLOOR + 2, z}, Block::DARK_OAK_LEAVES);
                if (distance == 33) {
                    canvas.fill({x0, FLOOR + 1, z}, {x0 + SIZE - 1, FLOOR + 2, z}, Block::DARK_OAK_LEAVES);
                    canvas.fill({x0 + 12, FLOOR + 1, z}, {x0 + 13, FLOOR + 2, z}, Block::AIR);
                }

                if (distance >= FRONT - 1 && distance <= BACK + 1) {
                    // The roof rises towards the middle and reaches over the walls by one block.
                    const int slope = std::min(distance - (FRONT - 1), BACK + 1 - distance);
                    canvas.fill({x0 + 1, EAVES + slope, z}, {x0 + 14, EAVES + slope, z}, Block::ROOF_TILES);
                    if (distance >= FRONT && distance <= BACK) {
                        for (int x : {2, 13}) canvas.fill({x0 + x, FLOOR + 1, z}, {x0 + x, EAVES + slope - 1, z}, Block::SIDING);
                        canvas.fill({x0 + 3, EAVES, z}, {x0 + 12, EAVES, z}, Block::OAK_PLANKS); // ceiling
                    }
                }
                if (distance < FRONT || distance > BACK) return;
                canvas.fill({x0 + 2, FLOOR, z}, {x0 + 13, FLOOR, z}, Block::OAK_PLANKS);

                const bool isFront = distance == FRONT, isBack = distance == BACK, isMiddle = distance == 18;
                if (isFront || isBack) {
                    canvas.fill({x0 + 3, FLOOR + 1, z}, {x0 + 12, EAVES, z}, Block::SIDING);
                    for (int x : {4, 10}) canvas.fill({x0 + x, FLOOR + 2, z}, {x0 + x + 1, FLOOR + 3, z}, Block::LIT_WINDOW);
                    if (isFront) canvas.fill({x0 + 7, FLOOR + 1, z}, {x0 + 8, FLOOR + 3, z}, Block::AIR); // the door is open
                }
                if (isMiddle) {
                    canvas.fill({x0 + 3, FLOOR + 1, z}, {x0 + 12, EAVES - 1, z}, Block::SIDING);
                    canvas.fill({x0 + 10, FLOOR + 1, z}, {x0 + 11, FLOOR + 3, z}, Block::AIR);
                }
                if (distance == 15 || distance == 21) canvas.fill({x0 + 7, EAVES, z}, {x0 + 8, EAVES, z}, Block::LIGHT_PANEL);

                // In some houses a door stands in the back room.
                if (distance == 21) {
                    const int block = ChunkMath::floorDiv(house.x, 10), number = house.x - block * 10;
                    const uint32_t random = maze.hash({block, house.y}, 2);
                    const int exit = static_cast<int>(random % 10), wayOn = (exit + 1 + static_cast<int>((random >> 8) % 9)) % 10;
                    if (number == exit) placeDoor(canvas, x0 + 6, z, Block::DAYLIGHT_DOOR, true);
                    if (number == wayOn && (block & 1)) placeDoor(canvas, x0 + 6, z, Block::COLD_DOOR, false);
                }

            }

    };

}

std::unique_ptr<ColumnGenerator> createQuietPlace(DimensionId dimension, int seed) {
    if (dimension == Dimension::OFFICES) return std::make_unique<Offices>(seed);
    if (dimension == Dimension::POOLS) return std::make_unique<Pools>(seed);
    return std::make_unique<Street>(seed);
}
