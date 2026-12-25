#pragma once

// Size of the world. Client and server are built from these numbers and must match.
namespace WorldConfig {

    constexpr int CHUNK_SIZE = 16;          // blocks along each edge of a section
    constexpr int CHUNK_COLUMN_HEIGHT = 32; // sections on top of each other in one column, at most 32
    // How far a player sees, in columns. The server sends two more in every direction, because the
    // faces and shadows at the edge of a column depend on all eight columns around it.
    constexpr int VIEW_RADIUS = 32;
    constexpr int STREAM_RADIUS = VIEW_RADIUS + 2;

    constexpr int MAX_HEIGHT = CHUNK_COLUMN_HEIGHT * CHUNK_SIZE;
    constexpr int SEA_LEVEL = 128; // height of the topmost block of water

}
