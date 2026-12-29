#include "chunk_world.h"

#include <string.h>

static uint32_t mix32(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7FEB352Du;
    value ^= value >> 15;
    value *= 0x846CA68Bu;
    value ^= value >> 16;
    return value;
}

uint32_t WorldChunkSeed(const WorldState *world, int chunkX, int chunkY)
{
    uint32_t value;

    if (world == NULL) return 0x91E10DA5u;
    value = world->seed;
    value ^= (uint32_t)chunkX * 0x9E3779B9u;
    value ^= (uint32_t)chunkY * 0x85EBCA6Bu;
    return mix32(value);
}

static uint32_t tileHash(uint32_t seed, int x, int y)
{
    uint32_t value = seed;
    value ^= (uint32_t)x * 0x27D4EB2Du;
    value ^= (uint32_t)y * 0x165667B1u;
    return mix32(value);
}

static int pathRow(int x)
{
    static const int wave[12] = {0, 0, 1, 1, 2, 1, 0, -1, -2, -1, 0, 0};
    int index = x % 12;
    if (index < 0) index += 12;
    return 24 + wave[index];
}

static void generateCentralChunk(WorldChunk *chunk)
{
    int x;
    int y;

    for (y = 0; y < WORLD_CHUNK_TILES; ++y) {
        for (x = 0; x < WORLD_CHUNK_TILES; ++x) {
            chunk->tiles[y][x] = WORLD_TILE_GRASS;
        }
    }

    for (x = 1; x < WORLD_CHUNK_TILES - 1; ++x) {
        const int centerY = pathRow(x);
        for (y = centerY - 1; y <= centerY + 1; ++y) {
            if (y > 0 && y < WORLD_CHUNK_TILES - 1) {
                chunk->tiles[y][x] = WORLD_TILE_PATH;
            }
        }
    }

    for (y = 17; y <= 30; ++y) {
        for (x = 17; x <= 31; ++x) {
            const float dx = (float)x - 24.0f;
            const float dy = (float)y - 24.0f;
            if (dx * dx + dy * dy < 52.0f) {
                chunk->tiles[y][x] = WORLD_TILE_GRASS;
            }
        }
    }

    for (y = 30; y <= 44; ++y) {
        for (x = 4; x <= 17; ++x) {
            const float dx = ((float)x - 10.5f) / 7.0f;
            const float dy = ((float)y - 37.0f) / 7.5f;
            if (dx * dx + dy * dy < 1.0f) {
                chunk->tiles[y][x] = WORLD_TILE_MUD;
            }
        }
    }

    chunk->tiles[35][8] = WORLD_TILE_WATER;
    chunk->tiles[36][8] = WORLD_TILE_WATER;
    chunk->tiles[39][12] = WORLD_TILE_WATER;
    chunk->tiles[40][12] = WORLD_TILE_WATER;
    chunk->tiles[41][13] = WORLD_TILE_WATER;

    for (y = 6; y <= 17; ++y) {
        for (x = 34; x <= 44; ++x) {
            chunk->tiles[y][x] = WORLD_TILE_RUIN;
        }
    }

    for (x = 28; x <= 31; ++x) {
        chunk->tiles[19][x] = WORLD_TILE_STONE;
        chunk->tiles[20][x] = WORLD_TILE_STONE;
    }
}

static void generateBiomeChunk(WorldChunk *chunk, uint32_t seed)
{
    const unsigned int biome = tileHash(seed, chunk->chunkX, chunk->chunkY) % 5u;
    chunk->biome = (uint8_t)biome;
    int x;
    int y;

    for (y = 0; y < WORLD_CHUNK_TILES; ++y) {
        for (x = 0; x < WORLD_CHUNK_TILES; ++x) {
            const uint32_t hash = tileHash(seed, x, y);
            uint8_t tile = WORLD_TILE_GRASS;

            if (biome == 0u) {
                tile = WORLD_TILE_GRASS;
                if (y >= pathRow(x) - 1 && y <= pathRow(x) + 1 &&
                    (hash % 5u) != 0u) {
                    tile = WORLD_TILE_PATH;
                }
            } else if (biome == 1u) {
                tile = WORLD_TILE_MUD;
                if (hash % 13u == 0u) tile = WORLD_TILE_WATER;
                else if (hash % 7u == 0u) tile = WORLD_TILE_GRASS;
            } else if (biome == 2u) {
                tile = WORLD_TILE_GRASS;
                if ((x > 9 && x < 15) || (x > 31 && x < 37)) {
                    if (hash % 3u != 0u) tile = WORLD_TILE_STONE;
                }
            } else if (biome == 3u) {
                tile = WORLD_TILE_SNOW;
                if (hash % 29u == 0u) tile = WORLD_TILE_STONE;
            } else {
                tile = WORLD_TILE_RUIN;
                if (hash % 11u == 0u) tile = WORLD_TILE_WALL;
                else if (hash % 7u == 0u) tile = WORLD_TILE_STONE;
            }

            chunk->tiles[y][x] = tile;
        }
    }

    if (biome == 0u) {
        for (y = 0; y < WORLD_CHUNK_TILES; ++y) {
            chunk->tiles[y][0] = WORLD_TILE_GRASS;
            chunk->tiles[y][WORLD_CHUNK_TILES - 1] = WORLD_TILE_GRASS;
        }
    }
}

static void generateChunk(WorldState *world, WorldChunk *chunk,
                          int chunkX, int chunkY)
{
    chunk->chunkX = chunkX;
    chunk->chunkY = chunkY;
    chunk->valid = true;

    if (chunkX == 0 && chunkY == 0) {
        chunk->biome = WORLD_BIOME_MIXED;
        generateCentralChunk(chunk);
    } else {
        generateBiomeChunk(chunk, WorldChunkSeed(world, chunkX, chunkY));
    }
}

static void reloadActiveChunks(WorldState *world)
{
    int x;
    int y;
    int index = 0;

    for (y = world->centerChunkY - 1; y <= world->centerChunkY + 1; ++y) {
        for (x = world->centerChunkX - 1; x <= world->centerChunkX + 1; ++x) {
            generateChunk(world, &world->chunks[index], x, y);
            ++index;
        }
    }
}

void WorldInit(WorldState *world, uint32_t seed, int centerChunkX, int centerChunkY)
{
    if (world == NULL) return;

    memset(world, 0, sizeof(*world));
    world->seed = seed != 0u ? seed : 0x91E10DA5u;
    world->centerChunkX = centerChunkX;
    world->centerChunkY = centerChunkY;
    reloadActiveChunks(world);
}

bool WorldUpdate(WorldState *world, int centerChunkX, int centerChunkY)
{
    if (world == NULL) return false;
    if (world->centerChunkX == centerChunkX &&
        world->centerChunkY == centerChunkY) return false;

    world->centerChunkX = centerChunkX;
    world->centerChunkY = centerChunkY;
    reloadActiveChunks(world);
    return true;
}

bool WorldHasChunk(const WorldState *world, int chunkX, int chunkY)
{
    int i;

    if (world == NULL) return false;
    for (i = 0; i < WORLD_ACTIVE_CHUNKS; ++i) {
        const WorldChunk *chunk = &world->chunks[i];
        if (chunk->valid && chunk->chunkX == chunkX &&
            chunk->chunkY == chunkY) return true;
    }
    return false;
}

uint8_t WorldGetBiome(const WorldState *world, int chunkX, int chunkY)
{
    int i;

    if (world == NULL) return WORLD_BIOME_WOODLAND;
    for (i = 0; i < WORLD_ACTIVE_CHUNKS; ++i) {
        const WorldChunk *chunk = &world->chunks[i];
        if (chunk->valid && chunk->chunkX == chunkX &&
            chunk->chunkY == chunkY) return chunk->biome;
    }
    return WORLD_BIOME_WOODLAND;
}

static int floorChunk(int tile)
{
    int result = tile / WORLD_CHUNK_TILES;
    if (tile < 0 && tile % WORLD_CHUNK_TILES != 0) --result;
    return result;
}

uint8_t WorldGetTile(const WorldState *world, int tileX, int tileY)
{
    const int chunkX = floorChunk(tileX);
    const int chunkY = floorChunk(tileY);
    const int localX = tileX - chunkX * WORLD_CHUNK_TILES;
    const int localY = tileY - chunkY * WORLD_CHUNK_TILES;
    int i;

    if (world == NULL) return WORLD_TILE_WALL;

    for (i = 0; i < WORLD_ACTIVE_CHUNKS; ++i) {
        const WorldChunk *chunk = &world->chunks[i];
        if (chunk->valid && chunk->chunkX == chunkX &&
            chunk->chunkY == chunkY) {
            return chunk->tiles[localY][localX];
        }
    }

    return WORLD_TILE_WALL;
}
