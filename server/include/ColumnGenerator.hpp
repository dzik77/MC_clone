#pragma once
#include <Chunk.hpp>
#include <EntityState.hpp>
#include <glm/glm.hpp>
#include <memory>

// Makes the blocks of a dimension, one column at a time, from the seed and the position only. Any
// number of threads can use one generator at the same time.
class ColumnGenerator {
    public:
        virtual ~ColumnGenerator() = default;
        virtual std::shared_ptr<ChunkColumn> generate(glm::ivec2 column) const = 0;
};

// The generator of a quiet place, see QuietPlaces.cpp
std::unique_ptr<ColumnGenerator> createQuietPlace(DimensionId dimension, int seed);
