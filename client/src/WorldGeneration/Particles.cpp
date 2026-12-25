#include <WorldGeneration/Particles.hpp>
#include <WorldGeneration/World.hpp>
#include <algorithm>

void Particles::initialize(GLuint textureArray) {
    this->textureArray = textureArray;
    shader.initialize("Shaders/vertexParticle.glsl", "Shaders/fragmentParticle.glsl");
    shader.use();
    shader.setInt("textureArray", 0);
    glCreateVertexArrays(1, &vertexArray);
    glCreateBuffers(1, &buffer);
    glNamedBufferData(buffer, MOST * sizeof(Drawn), nullptr, GL_STREAM_DRAW);
}

void Particles::clean() {
    glDeleteVertexArrays(1, &vertexArray);
    glDeleteBuffers(1, &buffer);
}

void Particles::add(Particle particle, World& world) {
    if (all.size() >= MOST) return;
    particle.lastPosition = particle.position;
    const uint8_t light = world.getLightAt(particle.position);
    particle.light = glm::max(particle.light * glm::vec2(0.0f, 1.0f), glm::vec2(light >> 4, light & 15) / 15.0f);
    all.push_back(particle);
}

// A quarter of the texture's width, taken from a random place in it
Particles::Particle Particles::pieceOf(glm::ivec3 position, Block block, World& world) {
    Particle piece;
    const Texture texture = block == Block::GRASS ? Texture::dirt : infoOf(block).side;
    piece.layer = static_cast<int>(texture) - 1;
    piece.piece = glm::floor(glm::vec2(randomFloat(), randomFloat()) * 13.0f) / 16.0f;
    piece.color = glm::vec3(0.9f);
    const World::LocalClimate climate = world.getClimateAt(position);
    if (texture <= LAST_GRASS_TINTED) piece.color *= BiomeColor::grass(climate.temperature, climate.humidity, climate.biome);
    else if (texture <= LAST_FOLIAGE_TINTED) piece.color *= BiomeColor::foliage(climate.temperature, climate.humidity, climate.biome);
    piece.size = 0.09f + randomFloat() * 0.06f;
    piece.gravity = 16.0f;
    piece.life = 30 + static_cast<int>(randomFloat() * 30.0f);
    return piece;
}

void Particles::addBrokenBlock(glm::ivec3 position, Block block, World& world) {
    if (block == Block::AIR || isLiquid(block) || isPortal(block)) return;
    for (int i = 0; i < 28; i++) {
        Particle piece = pieceOf(position, block, world);
        const glm::vec3 fromMiddle = randomVector() * 0.42f;
        piece.position = glm::vec3(position) + 0.5f + fromMiddle;
        piece.velocity = fromMiddle * 4.5f + glm::vec3(0.0f, 1.8f, 0.0f) + randomVector() * 0.6f;
        add(piece, world);
    }
}

void Particles::addDigging(glm::ivec3 position, Block block, glm::vec3 eyes, World& world) {
    // From the side that faces the player most
    const glm::vec3 way = eyes - (glm::vec3(position) + 0.5f), size = glm::abs(way);
    const int axis = size.x > size.y && size.x > size.z ? 0 : size.y > size.z ? 1 : 2;
    Particle piece = pieceOf(position, block, world);
    piece.position = glm::vec3(position) + 0.5f + randomVector() * 0.4f;
    piece.position[axis] = static_cast<float>(position[axis]) + (way[axis] > 0.0f ? 1.06f : -0.06f);
    piece.velocity = randomVector() * 0.7f + glm::vec3(0.0f, 1.0f, 0.0f);
    piece.velocity[axis] += way[axis] > 0.0f ? 1.0f : -1.0f;
    piece.size *= 0.75f;
    add(piece, world);
}

void Particles::addSplash(glm::vec3 position, float speed, World& world) {
    const World::LocalClimate climate = world.getClimateAt(position);
    const glm::vec3 color = glm::mix(BiomeColor::water(climate.temperature, climate.humidity, climate.biome), glm::vec3(1.0f), 0.45f);
    const int count = std::min(60, static_cast<int>(speed * 6.0f));
    for (int i = 0; i < count; i++) {
        Particle drop;
        const glm::vec3 side = randomVector();
        drop.position = position + glm::vec3(side.x * 0.4f, 0.05f, side.z * 0.4f);
        drop.velocity = glm::vec3(side.x * 2.2f, 1.5f + randomFloat() * std::min(speed, 14.0f) * 0.4f, side.z * 2.2f);
        drop.color = color;
        drop.size = 0.05f + randomFloat() * 0.04f;
        drop.gravity = 16.0f;
        drop.life = 40;
        drop.isSolid = false;
        add(drop, world);
    }
}

// Looks at a few hundred random places near the player in each step, half of them close by. So a torch is
// found about five times per second, or once when it is further away, without a list of all torches that
// somebody would have to keep up to date.
void Particles::lookAround(glm::vec3 player, DimensionId dimension, World& world) {
    const IWorldAccessor& blocks = world;
    for (int i = 0; i < 500; i++) {
        const glm::ivec3 place = glm::floor(player + randomVector() * (i % 2 == 0 ? 7.0f : 14.0f));
        const Block block = blocks.getBlockAt(place);
        const glm::vec3 corner(place);
        if (block == Block::TORCH) {
            Particle flame;
            flame.position = corner + glm::vec3(0.5f, 0.68f, 0.5f) + randomVector() * 0.04f;
            flame.velocity = glm::vec3(0.0f, 0.35f, 0.0f);
            flame.color = glm::vec3(1.0f, 0.72f, 0.25f);
            flame.light = {0.0f, 1.0f};
            flame.size = 0.07f;
            flame.gravity = 0.0f;
            flame.life = 35;
            flame.isSolid = false;
            add(flame, world);
            Particle smoke = flame;
            smoke.position.y += 0.12f;
            smoke.velocity = glm::vec3(0.0f, 0.55f, 0.0f) + randomVector() * 0.08f;
            smoke.color = glm::vec3(0.20f + randomFloat() * 0.12f);
            smoke.light = {0.0f, 0.0f};
            smoke.size = 0.08f;
            smoke.life = 70;
            add(smoke, world);
        } else if (block == Block::LAVA && i % 8 == 0 && blocks.getBlockAt(place + glm::ivec3(0, 1, 0)) == Block::AIR) {
            Particle spark;
            spark.position = corner + glm::vec3(randomFloat(), 1.0f, randomFloat());
            spark.velocity = glm::vec3(0.0f, 3.0f + randomFloat() * 2.5f, 0.0f) + randomVector() * 0.9f;
            spark.color = glm::vec3(1.0f, 0.45f + randomFloat() * 0.25f, 0.10f);
            spark.light = {0.0f, 1.0f};
            spark.size = 0.08f;
            spark.gravity = 9.0f;
            spark.life = 60;
            add(spark, world);
        } else if (block == Block::AIR && Dimension::isQuiet(dimension) && dimension != Dimension::STREET && i % 100 == 0) {
            // Old air: dust, or damp above the water
            Particle dust;
            dust.position = corner + glm::vec3(randomFloat(), randomFloat(), randomFloat());
            dust.velocity = randomVector() * 0.09f;
            dust.color = dimension == Dimension::POOLS ? glm::vec3(0.75f, 0.92f, 0.92f) : glm::vec3(0.80f, 0.74f, 0.52f);
            dust.size = 0.018f;
            dust.gravity = 0.0f;
            dust.drag = 1.0f;
            dust.life = 300;
            add(dust, world);
        }
    }
}

void Particles::tick(glm::vec3 player, DimensionId dimension, World& world) {
    constexpr float TICK = 1.0f / 60.0f;
    const IWorldAccessor& blocks = world;
    lookAround(player, dimension, world);
    for (Particle& particle : all) {
        particle.age++;
        particle.lastPosition = particle.position;
        particle.velocity.y -= particle.gravity * TICK;
        particle.velocity *= particle.drag;
        const glm::vec3 step = particle.velocity * TICK;
        if (!particle.isSolid) {
            particle.position += step;
            continue;
        }
        for (int axis = 0; axis < 3; axis++) {
            glm::vec3 next = particle.position;
            next[axis] += step[axis];
            if (!isSolid(blocks.getBlockAt(glm::floor(next)))) {
                particle.position = next;
                continue;
            }
            particle.velocity[axis] = 0.0f;
            if (axis == 1) particle.velocity *= 0.7f; // slides to a stop
        }
    }
    std::erase_if(all, [](const Particle& particle) { return particle.age >= particle.life; });
}

void Particles::draw(float partOfTick) {
    if (all.empty()) return;
    drawn.clear();
    for (const Particle& particle : all) {
        // They become smaller at the end instead of disappearing at once.
        const float left = std::min(1.0f, static_cast<float>(particle.life - particle.age) / (0.3f * static_cast<float>(particle.life)));
        drawn.push_back({glm::vec4(glm::mix(particle.lastPosition, particle.position, partOfTick), particle.size * left),
                         glm::vec4(particle.color, 1.0f), glm::vec4(particle.piece, static_cast<float>(particle.layer), 0.0f), glm::vec4(particle.light, 0.0f, 0.0f)});
    }
    glNamedBufferData(buffer, static_cast<GLsizeiptr>(MOST * sizeof(Drawn)), nullptr, GL_STREAM_DRAW); // the last one may still be in use
    glNamedBufferSubData(buffer, 0, static_cast<GLsizeiptr>(drawn.size() * sizeof(Drawn)), drawn.data());
    shader.use();
    glBindTextureUnit(0, textureArray);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, buffer);
    glBindVertexArray(vertexArray);
    glDisable(GL_CULL_FACE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(drawn.size()));
    glEnable(GL_CULL_FACE);
}
