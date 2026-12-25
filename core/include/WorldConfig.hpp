#pragma once

// Size of the world. Client and server are built from these numbers and must match.
namespace WorldConfig {

    constexpr int CHUNK_SIZE = 16;          // blocks along each edge of a section
    constexpr int CHUNK_COLUMN_HEIGHT = 16; // sections on top of each other in one column
    constexpr int MAX_HEIGHT = CHUNK_COLUMN_HEIGHT * CHUNK_SIZE;

}