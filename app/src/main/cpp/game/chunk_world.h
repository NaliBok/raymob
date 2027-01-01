#ifndef NBAPP_CHUNK_WORLD_H
#define NBAPP_CHUNK_WORLD_H

#include <stdbool.h>
#include <stdint.h>

#define WORLD_CHUNK_TILES 48
#define WORLD_ACTIVE_CHUNKS 9

#define WORLD_TILE_GRASS 0
#define WORLD_TILE_PATH  1
#define WORLD_TILE_STONE 2
#define WORLD_TILE_WALL  3
#define WORLD_TILE_MUD   4
#define WORLD_TILE_WATER 5
#define WORLD_TILE_RUIN  6
#define WORLD_TILE_SNOW  7

#define WORLD_BIOME_WOODLAND 0
#define WORLD_BIOME_MARSH    1
#define WORLD_BIOME_HIGHLANDS 2
#define WORLD_BIOME_FROST    3
#define WORLD_BIOME_RUINS    4
#define WORLD_BIOME_MIXED    5

typedef struct WorldChunk {
    int chunkX;
    int chunkY;
    uint8_t tiles[WORLD_CHUNK_TILES][WORLD_CHUNK_TILES];
    uint8_t biome;
    bool valid;
} WorldChunk;

typedef struct WorldState {
    uint32_t seed;
    int centerChunkX;
    int centerChunkY;
    WorldChunk chunks[WORLD_ACTIVE_CHUNKS];
} WorldState;

void WorldInit(WorldState *world, uint32_t seed, int centerChunkX, int centerChunkY);
bool WorldUpdate(WorldState *world, int centerChunkX, int centerChunkY);
uint8_t WorldGetTile(const WorldState *world, int tileX, int tileY);
bool WorldHasChunk(const WorldState *world, int chunkX, int chunkY);
uint8_t WorldGetBiome(const WorldState *world, int chunkX, int chunkY);
uint32_t WorldChunkSeed(const WorldState *world, int chunkX, int chunkY);

#endif
