#include "game.h"
#include "raymob.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define TILE_GRASS 0
#define TILE_PATH  1
#define TILE_STONE 2
#define TILE_WALL  3
#define TILE_MUD   4
#define TILE_WATER 5
#define TILE_RUIN  6
#define TILE_SNOW  7

#define PLAYER_RADIUS 11.0f
#define PLAYER_SPEED 190.0f

static float clampFloat(float value, float minValue, float maxValue);
static void generateDungeon(Game *game);
static void generateProps(Game *game);
static int chunkForPosition(float worldPosition);
static void loadOutdoorWorld(Game *game);
static bool updateOutdoorWorld(Game *game);
static void addWorldLandmarks(Game *game);
static void addProp(Game *game, GamePropType type, Vector2 position);
static void updateFog(Game *game);
static void drawFogOverlay(const Game *game);
static void ensureLightingTarget(Game *game);
static void drawDungeonLighting(const Game *game);
static void updateNetworkPanel(Game *game);
static void drawNetworkPanel(const Game *game);
static void drawRemotePlayer(const NetRemotePlayer *player);

typedef struct RenderItem {
    float sortY;
    int index;
    int kind;
} RenderItem;

static const Color COLOR_BACKGROUND = {12, 15, 13, 255};
static const Color COLOR_GRASS_A = {42, 59, 43, 255};
static const Color COLOR_GRASS_B = {45, 63, 45, 255};
static const Color COLOR_GRASS_C = {39, 55, 41, 255};
static const Color COLOR_PATH_A = {77, 68, 53, 255};
static const Color COLOR_PATH_B = {83, 73, 56, 255};
static const Color COLOR_STONE = {67, 68, 63, 255};
static const Color COLOR_DUNGEON_WALL = {32, 34, 32, 255};
static const Color COLOR_MUD = {61, 58, 43, 255};
static const Color COLOR_WATER = {29, 49, 53, 255};
static const Color COLOR_RUIN_FLOOR = {72, 72, 66, 255};
static const Color COLOR_SNOW = {112, 121, 119, 255};
static const Color COLOR_TREE_TRUNK = {70, 48, 32, 255};
static const Color COLOR_TREE_DARK = {22, 38, 27, 255};
static const Color COLOR_TREE_MID = {31, 52, 35, 255};
static const Color COLOR_TREE_LIGHT = {43, 66, 43, 255};
static const Color COLOR_ROCK = {91, 94, 88, 255};
static const Color COLOR_ROCK_DARK = {54, 58, 55, 255};
static const Color COLOR_PLAYER = {174, 178, 165, 255};
static const Color COLOR_PLAYER_DARK = {53, 58, 55, 255};
static const Color COLOR_PLAYER_ACCENT = {126, 53, 43, 255};
static const Color COLOR_UI = {218, 218, 205, 255};
static const Color (Color){27, 31, 28, 245} = {20, 23, 21, 220};
static const Color (Color){103, 111, 101, 255} = {117, 126, 113, 190};

static float clampFloat(float value, float minValue, float maxValue);

typedef struct GameSaveData {
    uint32_t magic;
    float playerX;
    float playerY;
    int baseStrength;
    int baseAgility;
    int baseIntellect;
    int equipped[CHARACTER_EQUIPMENT_SLOTS];
    int itemQuantity[CHARACTER_INVENTORY_SIZE];
    uint8_t itemPresent[CHARACTER_INVENTORY_SIZE];
    int inDungeon;
    int dungeonFlags; /* gate: bit 0, mirror 0: bit 1, mirror 1: bit 2, type: bits 3-4 */
    uint32_t worldSeed;
    uint8_t fogExplored[GAME_MAP_HEIGHT][GAME_MAP_WIDTH];
    CombatState combat;
} GameSaveData;

#define GAME_SAVE_MAGIC 0x4E424738u
#define SAVE_DUNGEON_GATE_OPEN (1 << 0)
#define SAVE_DUNGEON_MIRROR_0_SHIFT 1
#define SAVE_DUNGEON_MIRROR_1_SHIFT 2
#define SAVE_DUNGEON_MIRROR_0 (1 << SAVE_DUNGEON_MIRROR_0_SHIFT)
#define SAVE_DUNGEON_MIRROR_1 (1 << SAVE_DUNGEON_MIRROR_1_SHIFT)
#define SAVE_DUNGEON_TYPE_SHIFT 3
#define SAVE_DUNGEON_TYPE_MASK (3 << SAVE_DUNGEON_TYPE_SHIFT)

static void saveGame(const Game *game)
{
    GameSaveData data;
    int i;

    if (game == NULL) return;

    memset(&data, 0, sizeof(data));
    data.magic = GAME_SAVE_MAGIC;
    data.playerX = game->playerPosition.x;
    data.playerY = game->playerPosition.y;
    data.baseStrength = game->character.baseStrength;
    data.baseAgility = game->character.baseAgility;
    data.baseIntellect = game->character.baseIntellect;
    memcpy(data.equipped, game->character.equipped, sizeof(data.equipped));
    for (i = 0; i < CHARACTER_INVENTORY_SIZE; ++i) {
        data.itemQuantity[i] = game->character.inventory[i].quantity;
        data.itemPresent[i] = game->character.inventory[i].name != NULL ? 1u : 0u;
    }
    data.inDungeon = game->inDungeon ? 1 : 0;
    data.dungeonFlags =
        (game->dungeonGateOpen ? SAVE_DUNGEON_GATE_OPEN : 0) |
        ((int)(game->dungeonPuzzle.mirrorState[0] & 1u) <<
            SAVE_DUNGEON_MIRROR_0_SHIFT) |
        ((int)(game->dungeonPuzzle.mirrorState[1] & 1u) <<
            SAVE_DUNGEON_MIRROR_1_SHIFT) |
        (((int)game->dungeonType << SAVE_DUNGEON_TYPE_SHIFT) &
            SAVE_DUNGEON_TYPE_MASK);
    data.worldSeed = game->worldSeed;
    memcpy(data.fogExplored, game->fogExplored, sizeof(data.fogExplored));
    data.combat = game->combat;

    (void)WriteToAppStorage("save.dat", &data, (unsigned int)sizeof(data));
}

static void loadGame(Game *game)
{
    int size = 0;
    GameSaveData *data;
    int i;

    if (game == NULL || !IsFileExistsInAppStorage("save.dat")) return;

    data = (GameSaveData *)ReadFromAppStorage("save.dat", &size);
    if (data == NULL) return;

    if (size == (int)sizeof(GameSaveData) && data->magic == GAME_SAVE_MAGIC) {
        game->character.baseStrength = (int)clampFloat(
            (float)data->baseStrength, 1.0f, 100.0f);
        game->character.baseAgility = (int)clampFloat(
            (float)data->baseAgility, 1.0f, 100.0f);
        game->character.baseIntellect = (int)clampFloat(
            (float)data->baseIntellect, 1.0f, 100.0f);
        game->worldSeed = data->worldSeed != 0u ?
                          data->worldSeed : 0x91E10DA5u;
        game->inDungeon = data->inDungeon != 0;
        game->dungeonGateOpen = (data->dungeonFlags & SAVE_DUNGEON_GATE_OPEN) != 0;
        {
            const int savedType =
                (data->dungeonFlags & SAVE_DUNGEON_TYPE_MASK) >>
                SAVE_DUNGEON_TYPE_SHIFT;
            game->dungeonType = savedType == DUNGEON_TYPE_CAVE ?
                DUNGEON_TYPE_CAVE : savedType == DUNGEON_TYPE_FORTRESS ?
                DUNGEON_TYPE_FORTRESS : DUNGEON_TYPE_CRYPT;
        }
        game->playerPosition = (Vector2){data->playerX, data->playerY};

        if (game->inDungeon) {
            WorldInit(&game->world, game->worldSeed, 0, 0);
            generateDungeon(game);
            game->dungeonGateOpen = (data->dungeonFlags & 1) != 0;
        } else {
            loadOutdoorWorld(game);
        }
        DungeonPuzzleSetState(&game->dungeonPuzzle,
            (uint8_t)((data->dungeonFlags & SAVE_DUNGEON_MIRROR_0) != 0),
            (uint8_t)((data->dungeonFlags & SAVE_DUNGEON_MIRROR_1) != 0));
        if (game->dungeonPuzzle.solved) game->dungeonGateOpen = true;

        memcpy(game->fogExplored, data->fogExplored, sizeof(game->fogExplored));
        memset(game->fogVisible, 0, sizeof(game->fogVisible));

        game->combat = data->combat;
        if (game->combat.enemyCount < 0 ||
            game->combat.enemyCount > GAME_MAX_ENEMIES ||
            game->combat.playerMaxHp <= 0.0f) {
            if (game->inDungeon) {
                CombatInitDungeon(&game->combat,
                    (Vector2){25.0f * GAME_TILE_SIZE, 11.0f * GAME_TILE_SIZE});
            } else {
                CombatInit(&game->combat,
                    (Vector2){game->playerPosition.x - 230.0f,
                              game->playerPosition.y - 160.0f});
            }
        } else {
            int activeCount = 0;
            game->combat.playerMaxHp = clampFloat(
                game->combat.playerMaxHp, 1.0f, 1000.0f);
            game->combat.playerHp = clampFloat(
                game->combat.playerHp, 0.0f, game->combat.playerMaxHp);
            for (i = 0; i < GAME_MAX_PROJECTILES; ++i) {
                if (game->combat.projectiles[i].active) ++activeCount;
            }
            game->combat.activeProjectiles = activeCount;
        }

        for (i = 0; i < CHARACTER_INVENTORY_SIZE; ++i) {
            game->character.inventory[i].quantity =
                data->itemQuantity[i] < 0 ? 0 : data->itemQuantity[i];
            if (data->itemPresent[i] == 0u) {
                game->character.inventory[i].name = NULL;
            }
        }

        for (i = 0; i < CHARACTER_EQUIPMENT_SLOTS; ++i) {
            const int index = data->equipped[i];
            if (index >= 0 && index < CHARACTER_INVENTORY_SIZE &&
                game->character.inventory[index].equippable &&
                (int)game->character.inventory[index].slot == i) {
                game->character.equipped[i] = index;
            }
        }
    }

    free(data);
}

static uint32_t randomState = 0x6D2B79F5u;

static uint32_t randomNext(void)
{
    uint32_t x = randomState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    randomState = x;
    return x;
}

static int randomRange(int minValue, int maxValue)
{
    return minValue + (int)(randomNext() % (uint32_t)(maxValue - minValue + 1));
}

static float randomFloat(float minValue, float maxValue)
{
    const float t = (float)(randomNext() & 0x00FFFFFFu) / 16777215.0f;
    return minValue + (maxValue - minValue) * t;
}

static float clampFloat(float value, float minValue, float maxValue)
{
    if (value < minValue) return minValue;
    if (value > maxValue) return maxValue;
    return value;
}

static float distanceSquared(Vector2 a, Vector2 b)
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return dx * dx + dy * dy;
}

static int pathCenterY(int tileX)
{
    const float wave = sinf((float)tileX * 0.17f) * 2.2f;
    return 24 + (int)wave;
}


static bool propPositionAllowed(const Game *game, Vector2 position)
{
    const float tileSize = (float)GAME_TILE_SIZE;
    const int tileX = (int)floorf(position.x / tileSize);
    const int tileY = (int)floorf(position.y / tileSize);
    const uint8_t tile = WorldGetTile(&game->world, tileX, tileY);
    const float centerX = 24.5f * tileSize;
    const float centerY = 24.5f * tileSize;
    const float dx = position.x - centerX;
    const float dy = position.y - centerY;
    int i;

    if (tile == TILE_WATER || tile == TILE_WALL || tile == TILE_PATH) return false;

    {
        const float playerDx = position.x - game->playerPosition.x;
        const float playerDy = position.y - game->playerPosition.y;
        if (playerDx * playerDx + playerDy * playerDy < 105.0f * 105.0f) {
            return false;
        }
    }

    if (tileX >= 0 && tileX < GAME_MAP_WIDTH &&
        tileY >= 0 && tileY < GAME_MAP_HEIGHT) {
        if (dx * dx + dy * dy < 235.0f * 235.0f) return false;

        {
            const float fireX = centerX - 230.0f;
            const float fireY = centerY - 160.0f;
            const float fireDx = position.x - fireX;
            const float fireDy = position.y - fireY;
            if (fireDx * fireDx + fireDy * fireDy < 92.0f * 92.0f) return false;
        }

        {
            const float caveX = 32.5f * tileSize;
            const float caveY = 24.5f * tileSize;
            const float caveDx = position.x - caveX;
            const float caveDy = position.y - caveY;
            if (caveDx * caveDx + caveDy * caveDy < 100.0f * 100.0f) return false;
        }
    }

    for (i = 0; i < game->propCount; ++i) {
        const float dxProp = position.x - game->props[i].position.x;
        const float dyProp = position.y - game->props[i].position.y;
        if (dxProp * dxProp + dyProp * dyProp < 39.0f * 39.0f) return false;
    }

    return true;
}

static void addProp(Game *game, GamePropType type, Vector2 position)
{
    GameProp *prop;

    if (game->propCount >= GAME_MAX_PROPS) return;
    if (type != GAME_PROP_CAMPFIRE && type != GAME_PROP_CAVE_ENTRANCE &&
        type != GAME_PROP_REED && type != GAME_PROP_RUIN_PILLAR &&
        type != GAME_PROP_GATE && type != GAME_PROP_LEVER &&
        type != GAME_PROP_PRESSURE_PLATE && type != GAME_PROP_SPIKE_TRAP &&
        type != GAME_PROP_TORCH && type != GAME_PROP_GLOW_CRYSTAL &&
        !propPositionAllowed(game, position)) return;

    prop = &game->props[game->propCount++];
    prop->position = position;
    prop->type = type;
    prop->cooldown = 0.0f;
    prop->radius = type == GAME_PROP_TREE ? 13.0f :
                   type == GAME_PROP_ROCK ? 15.0f :
                   type == GAME_PROP_CAMPFIRE ? 10.0f :
                   type == GAME_PROP_CAVE_ENTRANCE ? 18.0f :
                   type == GAME_PROP_RUIN_PILLAR ? 15.0f :
                   type == GAME_PROP_GATE ? 18.0f :
                   type == GAME_PROP_LEVER ? 5.0f :
                   type == GAME_PROP_PRESSURE_PLATE ? 0.0f :
                   type == GAME_PROP_SPIKE_TRAP ? 0.0f :
                   type == GAME_PROP_TORCH ? 0.0f :
                   type == GAME_PROP_GLOW_CRYSTAL ? 0.0f :
                   type == GAME_PROP_REED ? 5.0f : 8.0f;
}

static void addWorldLandmarks(Game *game)
{
    if (!WorldHasChunk(&game->world, 0, 0)) return;

    addProp(game, GAME_PROP_CAMPFIRE, (Vector2){
        24.0f * GAME_TILE_SIZE + 24.0f - 230.0f,
        24.0f * GAME_TILE_SIZE + 24.0f - 160.0f
    });
    addProp(game, GAME_PROP_CAVE_ENTRANCE, game->caveEntrance);
    addProp(game, GAME_PROP_REED,
            (Vector2){8.0f * GAME_TILE_SIZE, 37.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_REED,
            (Vector2){11.0f * GAME_TILE_SIZE, 34.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_REED,
            (Vector2){14.0f * GAME_TILE_SIZE, 40.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_RUIN_PILLAR,
            (Vector2){36.0f * GAME_TILE_SIZE, 9.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_RUIN_PILLAR,
            (Vector2){42.0f * GAME_TILE_SIZE, 9.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_RUIN_PILLAR,
            (Vector2){36.0f * GAME_TILE_SIZE, 15.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_RUIN_PILLAR,
            (Vector2){42.0f * GAME_TILE_SIZE, 15.0f * GAME_TILE_SIZE});
}

static void generateProps(Game *game)
{
    int chunkIndex;
    for (chunkIndex = 0; chunkIndex < WORLD_ACTIVE_CHUNKS; ++chunkIndex) {
        const WorldChunk *chunk = &game->world.chunks[chunkIndex];
        int attempt;

        if (!chunk->valid) continue;
        randomState = WorldChunkSeed(&game->world, chunk->chunkX, chunk->chunkY);

        for (attempt = 0; attempt < 18 && game->propCount < 78; ++attempt) {
            const int localX = randomRange(2, WORLD_CHUNK_TILES - 3);
            const int localY = randomRange(2, WORLD_CHUNK_TILES - 3);
            const int tileX = chunk->chunkX * WORLD_CHUNK_TILES + localX;
            const int tileY = chunk->chunkY * WORLD_CHUNK_TILES + localY;
            const uint8_t tile = WorldGetTile(&game->world, tileX, tileY);
            const int roll = randomRange(0, 99);
            const Vector2 position = {
                (float)tileX * GAME_TILE_SIZE + randomFloat(12.0f, 36.0f),
                (float)tileY * GAME_TILE_SIZE + randomFloat(12.0f, 36.0f)
            };

            if (!propPositionAllowed(game, position)) continue;

            if (tile == TILE_GRASS) {
                if (roll < 62) addProp(game, GAME_PROP_TREE, position);
                else if (roll < 91) addProp(game, GAME_PROP_ROCK, position);
                else addProp(game, GAME_PROP_STUMP, position);
            } else if (tile == TILE_MUD) {
                if (roll < 72) addProp(game, GAME_PROP_REED, position);
            } else if (tile == TILE_SNOW || tile == TILE_STONE) {
                if (roll < 76) addProp(game, GAME_PROP_ROCK, position);
            } else if (tile == TILE_RUIN) {
                if (roll < 28) addProp(game, GAME_PROP_RUIN_PILLAR, position);
            }
        }
    }
}

static int chunkForPosition(float worldPosition)
{
    const int tile = (int)floorf(worldPosition / (float)GAME_TILE_SIZE);
    int chunk = tile / WORLD_CHUNK_TILES;

    if (tile < 0 && tile % WORLD_CHUNK_TILES != 0) --chunk;
    return chunk;
}

static void loadOutdoorWorld(Game *game)
{
    const int chunkX = chunkForPosition(game->playerPosition.x);
    const int chunkY = chunkForPosition(game->playerPosition.y);

    WorldInit(&game->world, game->worldSeed, chunkX, chunkY);
    game->propCount = 0;
    addWorldLandmarks(game);
    generateProps(game);
}

static bool updateOutdoorWorld(Game *game)
{
    const int chunkX = chunkForPosition(game->playerPosition.x);
    const int chunkY = chunkForPosition(game->playerPosition.y);

    if (WorldUpdate(&game->world, chunkX, chunkY)) {
        game->propCount = 0;
        addWorldLandmarks(game);
        generateProps(game);
        return true;
    }
    return false;
}

static void carveRoom(Game *game, int left, int top, int right, int bottom)
{
    int x;
    int y;

    for (y = top; y <= bottom; ++y) {
        for (x = left; x <= right; ++x) {
            if (x > 0 && y > 0 &&
                x < GAME_MAP_WIDTH - 1 && y < GAME_MAP_HEIGHT - 1) {
                game->tiles[y][x] = TILE_STONE;
            }
        }
    }
}

static void generateCryptDungeon(Game *game)
{
    int x;
    int y;

    for (y = 0; y < GAME_MAP_HEIGHT; ++y) {
        for (x = 0; x < GAME_MAP_WIDTH; ++x) {
            game->tiles[y][x] = TILE_WALL;
        }
    }

    /* Four rooms connected by deliberate corridors. */
    carveRoom(game, 4, 6, 14, 17);
    carveRoom(game, 20, 6, 32, 16);
    carveRoom(game, 19, 24, 32, 37);
    carveRoom(game, 35, 27, 44, 40);

    for (x = 14; x <= 20; ++x) game->tiles[11][x] = TILE_STONE;
    for (y = 16; y <= 24; ++y) game->tiles[y][26] = TILE_STONE;
    for (x = 32; x <= 35; ++x) game->tiles[32][x] = TILE_STONE;

    /* Narrow side passages connect the upper and lower chambers. */
    for (y = 12; y <= 15; ++y) game->tiles[y][26] = TILE_STONE;
    for (x = 28; x <= 31; ++x) game->tiles[32][x] = TILE_STONE;

    game->propCount = 0;
    game->dungeonGate = (Vector2){
        26.5f * GAME_TILE_SIZE, 20.5f * GAME_TILE_SIZE
    };
    game->dungeonLever = (Vector2){
        29.0f * GAME_TILE_SIZE, 12.0f * GAME_TILE_SIZE
    };
    game->dungeonPlate = (Vector2){
        26.5f * GAME_TILE_SIZE, 17.5f * GAME_TILE_SIZE
    };
    addProp(game, GAME_PROP_GATE, game->dungeonGate);
    addProp(game, GAME_PROP_LEVER, game->dungeonLever);
    addProp(game, GAME_PROP_PRESSURE_PLATE, game->dungeonPlate);
    addProp(game, GAME_PROP_SPIKE_TRAP,
            (Vector2){22.0f * GAME_TILE_SIZE, 29.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_SPIKE_TRAP,
            (Vector2){30.0f * GAME_TILE_SIZE, 34.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){6.5f * GAME_TILE_SIZE, 8.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){12.5f * GAME_TILE_SIZE, 15.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){21.5f * GAME_TILE_SIZE, 8.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){30.5f * GAME_TILE_SIZE, 8.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){21.5f * GAME_TILE_SIZE, 35.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){30.5f * GAME_TILE_SIZE, 35.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){36.5f * GAME_TILE_SIZE, 28.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){43.5f * GAME_TILE_SIZE, 39.5f * GAME_TILE_SIZE});

    /* Optional side chambers vary the dungeon layout while staying connected. */
    randomState = game->worldSeed ^ 0xD06E0A31u;
    if (randomRange(0, 1) != 0) {
        const int roomBottom = randomRange(32, 36);
        carveRoom(game, 4, 26, 12, roomBottom);
        for (y = 17; y <= 26; ++y) game->tiles[y][8] = TILE_STONE;
    }
    if (randomRange(0, 1) != 0) {
        const int roomRight = randomRange(42, 44);
        carveRoom(game, 36, 7, roomRight, 14);
        for (x = 32; x <= 36; ++x) game->tiles[10][x] = TILE_STONE;
    }
}

static void carveCaveEllipse(Game *game, float centerX, float centerY,
                             float radiusX, float radiusY, uint8_t tile)
{
    int x;
    int y;
    const int left = (int)floorf(centerX - radiusX - 1.0f);
    const int right = (int)ceilf(centerX + radiusX + 1.0f);
    const int top = (int)floorf(centerY - radiusY - 1.0f);
    const int bottom = (int)ceilf(centerY + radiusY + 1.0f);

    for (y = top; y <= bottom; ++y) {
        for (x = left; x <= right; ++x) {
            uint32_t hash;
            float nx;
            float ny;
            float edgeNoise;

            if (x < 2 || y < 2 ||
                x >= GAME_MAP_WIDTH - 2 || y >= GAME_MAP_HEIGHT - 2) {
                continue;
            }

            nx = ((float)x + 0.5f - centerX) / radiusX;
            ny = ((float)y + 0.5f - centerY) / radiusY;
            hash = game->worldSeed ^ (uint32_t)(x * 73856093u) ^
                   (uint32_t)(y * 19349663u);
            edgeNoise = ((float)(hash & 255u) / 255.0f - 0.5f) * 0.12f;

            if (nx * nx + ny * ny <= 1.0f + edgeNoise) {
                game->tiles[y][x] = tile;
            }
        }
    }
}

static void carveCaveTunnel(Game *game, float startX, float startY,
                            float endX, float endY)
{
    const float dx = endX - startX;
    const float dy = endY - startY;
    const float length = fmaxf(fabsf(dx), fabsf(dy));
    const int steps = (int)(length * 3.0f) + 1;
    int i;

    for (i = 0; i <= steps; ++i) {
        const float t = (float)i / (float)steps;
        const float curve = sinf(t * 3.14159265f * 2.0f) * 0.42f;
        const float centerX = startX + dx * t - dy * curve;
        const float centerY = startY + dy * t + dx * curve;
        const float radius = 1.75f + sinf((float)i * 0.63f) * 0.32f;

        carveCaveEllipse(game, centerX, centerY,
                         radius, radius * 0.88f, TILE_STONE);
    }
}

static void generateCaveDungeon(Game *game)
{
    uint8_t scratch[GAME_MAP_HEIGHT][GAME_MAP_WIDTH];
    int x;
    int y;
    int iteration;

    randomState = game->worldSeed ^ 0xC4A6E5B1u;
    if (randomState == 0u) randomState = 0xC4A6E5B1u;

    for (y = 0; y < GAME_MAP_HEIGHT; ++y) {
        for (x = 0; x < GAME_MAP_WIDTH; ++x) {
            if (x < 2 || y < 2 ||
                x >= GAME_MAP_WIDTH - 2 || y >= GAME_MAP_HEIGHT - 2) {
                game->tiles[y][x] = TILE_WALL;
            } else {
                game->tiles[y][x] = randomRange(0, 99) < 56 ?
                                    TILE_WALL : TILE_STONE;
            }
        }
    }

    /* Cellular smoothing creates connected, irregular rock boundaries. */
    for (iteration = 0; iteration < 4; ++iteration) {
        for (y = 0; y < GAME_MAP_HEIGHT; ++y) {
            for (x = 0; x < GAME_MAP_WIDTH; ++x) {
                int wallCount = 0;
                int offsetX;
                int offsetY;

                if (x < 2 || y < 2 ||
                    x >= GAME_MAP_WIDTH - 2 ||
                    y >= GAME_MAP_HEIGHT - 2) {
                    scratch[y][x] = TILE_WALL;
                    continue;
                }

                for (offsetY = -1; offsetY <= 1; ++offsetY) {
                    for (offsetX = -1; offsetX <= 1; ++offsetX) {
                        if (offsetX == 0 && offsetY == 0) continue;
                        if (game->tiles[y + offsetY][x + offsetX] == TILE_WALL) {
                            ++wallCount;
                        }
                    }
                }

                scratch[y][x] = wallCount >= 5 ? TILE_WALL : TILE_STONE;
            }
        }
        memcpy(game->tiles, scratch, sizeof(game->tiles));
    }

    /* Carve stable chambers and then join them with winding natural passages. */
    carveCaveEllipse(game, 8.5f, 11.5f, 5.3f, 4.7f, TILE_STONE);
    carveCaveEllipse(game, 24.0f, 11.5f, 9.0f, 6.4f, TILE_STONE);
    carveCaveEllipse(game, 38.5f, 10.0f, 5.0f, 4.2f, TILE_STONE);
    carveCaveEllipse(game, 9.5f, 31.0f, 6.0f, 6.0f, TILE_STONE);
    carveCaveEllipse(game, 29.0f, 26.0f, 8.3f, 7.3f, TILE_STONE);
    carveCaveEllipse(game, 40.0f, 34.0f, 6.2f, 6.2f, TILE_STONE);

    carveCaveTunnel(game, 12.0f, 11.5f, 16.5f, 11.5f);
    carveCaveTunnel(game, 31.0f, 12.0f, 35.0f, 10.5f);
    carveCaveTunnel(game, 26.0f, 17.0f, 28.5f, 21.0f);
    carveCaveTunnel(game, 34.5f, 29.0f, 38.0f, 32.0f);
    carveCaveTunnel(game, 8.5f, 16.0f, 9.0f, 25.0f);
    carveCaveTunnel(game, 15.0f, 30.0f, 21.0f, 29.0f);

    /* A shallow underground pool leaves a walkable path around its banks. */
    carveCaveEllipse(game, 29.0f, 26.5f, 4.5f, 3.5f, TILE_MUD);
    carveCaveEllipse(game, 29.0f, 26.5f, 2.4f, 1.8f, TILE_WATER);

    game->propCount = 0;
    game->dungeonGate = (Vector2){0.0f, 0.0f};
    game->dungeonLever = (Vector2){0.0f, 0.0f};
    game->dungeonPlate = (Vector2){0.0f, 0.0f};
    game->dungeonGateOpen = false;
    addProp(game, GAME_PROP_GLOW_CRYSTAL,
            (Vector2){12.0f * GAME_TILE_SIZE, 30.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_GLOW_CRYSTAL,
            (Vector2){21.0f * GAME_TILE_SIZE, 28.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_GLOW_CRYSTAL,
            (Vector2){37.0f * GAME_TILE_SIZE, 10.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_GLOW_CRYSTAL,
            (Vector2){43.0f * GAME_TILE_SIZE, 34.0f * GAME_TILE_SIZE});
}

static void generateFortressDungeon(Game *game)
{
    int x;
    int y;

    for (y = 0; y < GAME_MAP_HEIGHT; ++y) {
        for (x = 0; x < GAME_MAP_WIDTH; ++x) {
            game->tiles[y][x] = TILE_WALL;
        }
    }

    /* Main entrance, great hall, courtyard, tower and two barracks wings. */
    carveRoom(game, 4, 6, 14, 17);
    carveRoom(game, 18, 6, 34, 18);
    carveRoom(game, 15, 21, 35, 39);
    carveRoom(game, 37, 7, 44, 18);
    carveRoom(game, 37, 23, 44, 39);
    carveRoom(game, 4, 24, 13, 38);

    /* Open passages between the fortress buildings. */
    for (x = 14; x <= 18; ++x) game->tiles[11][x] = TILE_STONE;
    for (y = 18; y <= 21; ++y) game->tiles[y][26] = TILE_STONE;
    for (x = 34; x <= 37; ++x) game->tiles[12][x] = TILE_STONE;
    for (x = 13; x <= 15; ++x) game->tiles[30][x] = TILE_STONE;
    for (x = 35; x <= 37; ++x) game->tiles[30][x] = TILE_STONE;

    /* The central keep is a small enclosed building inside the yard. */
    for (y = 25; y <= 34; ++y) {
        for (x = 21; x <= 29; ++x) game->tiles[y][x] = TILE_WALL;
    }
    carveRoom(game, 23, 27, 27, 32);
    for (y = 33; y <= 36; ++y) game->tiles[y][25] = TILE_STONE;

    /* Two side passages add short loops around the main courtyard. */
    for (y = 25; y <= 29; ++y) game->tiles[y][16] = TILE_STONE;
    for (y = 31; y <= 35; ++y) game->tiles[y][34] = TILE_STONE;

    game->propCount = 0;
    game->dungeonGate = (Vector2){0.0f, 0.0f};
    game->dungeonLever = (Vector2){0.0f, 0.0f};
    game->dungeonPlate = (Vector2){0.0f, 0.0f};
    game->dungeonGateOpen = true;

    addProp(game, GAME_PROP_TORCH,
            (Vector2){6.5f * GAME_TILE_SIZE, 8.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){12.5f * GAME_TILE_SIZE, 15.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){20.5f * GAME_TILE_SIZE, 8.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){32.5f * GAME_TILE_SIZE, 8.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){18.5f * GAME_TILE_SIZE, 22.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){32.5f * GAME_TILE_SIZE, 22.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){5.5f * GAME_TILE_SIZE, 27.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){11.5f * GAME_TILE_SIZE, 35.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){38.5f * GAME_TILE_SIZE, 8.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){43.5f * GAME_TILE_SIZE, 16.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){38.5f * GAME_TILE_SIZE, 30.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_TORCH,
            (Vector2){43.5f * GAME_TILE_SIZE, 37.5f * GAME_TILE_SIZE});

    addProp(game, GAME_PROP_RUIN_PILLAR,
            (Vector2){17.5f * GAME_TILE_SIZE, 25.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_RUIN_PILLAR,
            (Vector2){33.5f * GAME_TILE_SIZE, 25.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_RUIN_PILLAR,
            (Vector2){17.5f * GAME_TILE_SIZE, 36.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_RUIN_PILLAR,
            (Vector2){33.5f * GAME_TILE_SIZE, 36.5f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_SPIKE_TRAP,
            (Vector2){31.0f * GAME_TILE_SIZE, 16.0f * GAME_TILE_SIZE});
    addProp(game, GAME_PROP_SPIKE_TRAP,
            (Vector2){30.0f * GAME_TILE_SIZE, 29.0f * GAME_TILE_SIZE});
}

static void generateDungeon(Game *game)
{
    if (game == NULL) return;

    if (game->dungeonType == DUNGEON_TYPE_CAVE) {
        generateCaveDungeon(game);
    } else if (game->dungeonType == DUNGEON_TYPE_FORTRESS) {
        generateFortressDungeon(game);
    } else {
        generateCryptDungeon(game);
    }
}

static bool collidesAtRadius(const Game *game, Vector2 position, float radius)
{
    const int minTileX = (int)floorf((position.x - radius) / (float)GAME_TILE_SIZE);
    const int maxTileX = (int)floorf((position.x + radius) / (float)GAME_TILE_SIZE);
    const int minTileY = (int)floorf((position.y - radius) / (float)GAME_TILE_SIZE);
    const int maxTileY = (int)floorf((position.y + radius) / (float)GAME_TILE_SIZE);
    int tileX;
    int tileY;
    int i;

    for (tileY = minTileY; tileY <= maxTileY; ++tileY) {
        for (tileX = minTileX; tileX <= maxTileX; ++tileX) {
            uint8_t tile;

            if (game->inDungeon) {
                if (tileX < 0 || tileY < 0 ||
                    tileX >= GAME_MAP_WIDTH || tileY >= GAME_MAP_HEIGHT) {
                    return true;
                }
                tile = game->tiles[tileY][tileX];
                if (tile == TILE_WALL || tile == TILE_WATER) return true;
            } else {
                tile = WorldGetTile(&game->world, tileX, tileY);
                if (tile == TILE_WATER || tile == TILE_WALL) return true;
            }
        }
    }

    if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT &&
        DungeonPuzzleMirrorAt(&game->dungeonPuzzle, position,
            (float)GAME_TILE_SIZE, radius + 10.0f) >= 0) {
        return true;
    }

    for (i = 0; i < game->propCount; ++i) {
        const GameProp *prop = &game->props[i];
        const float combinedRadius = radius + prop->radius;
        if (prop->type == GAME_PROP_GATE && game->dungeonGateOpen) continue;
        if (prop->type == GAME_PROP_PRESSURE_PLATE ||
            prop->type == GAME_PROP_SPIKE_TRAP ||
            prop->type == GAME_PROP_TORCH ||
            prop->type == GAME_PROP_GLOW_CRYSTAL) continue;
        if (distanceSquared(position, prop->position) <
            combinedRadius * combinedRadius) {
            return true;
        }
    }

    return false;
}

static bool collidesAt(const Game *game, Vector2 position)
{
    return collidesAtRadius(game, position, PLAYER_RADIUS);
}

static void buildDungeonDistanceField(
    const Game *game, int distances[GAME_MAP_HEIGHT][GAME_MAP_WIDTH])
{
    static const int offsetX[4] = {1, -1, 0, 0};
    static const int offsetY[4] = {0, 0, 1, -1};
    int queue[GAME_MAP_WIDTH * GAME_MAP_HEIGHT];
    int head = 0;
    int tail = 0;
    int x;
    int y;
    const int startX = (int)floorf(game->playerPosition.x /
                                   (float)GAME_TILE_SIZE);
    const int startY = (int)floorf(game->playerPosition.y /
                                   (float)GAME_TILE_SIZE);
    const int gateX = (int)floorf(game->dungeonGate.x /
                                  (float)GAME_TILE_SIZE);
    const int gateY = (int)floorf(game->dungeonGate.y /
                                  (float)GAME_TILE_SIZE);

    for (y = 0; y < GAME_MAP_HEIGHT; ++y) {
        for (x = 0; x < GAME_MAP_WIDTH; ++x) distances[y][x] = -1;
    }

    if (startX < 0 || startY < 0 ||
        startX >= GAME_MAP_WIDTH || startY >= GAME_MAP_HEIGHT) {
        return;
    }

    distances[startY][startX] = 0;
    queue[tail++] = startY * GAME_MAP_WIDTH + startX;

    while (head < tail) {
        const int current = queue[head++];
        const int currentX = current % GAME_MAP_WIDTH;
        const int currentY = current / GAME_MAP_WIDTH;
        int direction;

        for (direction = 0; direction < 4; ++direction) {
            const int nextX = currentX + offsetX[direction];
            const int nextY = currentY + offsetY[direction];
            int nextIndex;

            if (nextX < 0 || nextY < 0 ||
                nextX >= GAME_MAP_WIDTH || nextY >= GAME_MAP_HEIGHT) {
                continue;
            }
            if (distances[nextY][nextX] >= 0 ||
                game->tiles[nextY][nextX] == TILE_WALL ||
                game->tiles[nextY][nextX] == TILE_WATER) {
                continue;
            }
            if (!game->dungeonGateOpen &&
                nextX == gateX && nextY == gateY) {
                continue;
            }
            if (game->dungeonType == DUNGEON_TYPE_CRYPT &&
                DungeonPuzzleMirrorAt(&game->dungeonPuzzle,
                    (Vector2){
                        ((float)nextX + 0.5f) * GAME_TILE_SIZE,
                        ((float)nextY + 0.5f) * GAME_TILE_SIZE
                    }, (float)GAME_TILE_SIZE, 0.0f) >= 0) {
                continue;
            }

            distances[nextY][nextX] = distances[currentY][currentX] + 1;
            nextIndex = nextY * GAME_MAP_WIDTH + nextX;
            if (tail < GAME_MAP_WIDTH * GAME_MAP_HEIGHT) {
                queue[tail++] = nextIndex;
            }
        }
    }
}

static void moveEnemyAlongDungeonPath(
    const Game *game, GameEnemy *enemy, int distances[GAME_MAP_HEIGHT][GAME_MAP_WIDTH],
    float deltaTime)
{
    static const int offsetX[4] = {1, -1, 0, 0};
    static const int offsetY[4] = {0, 0, 1, -1};
    const int tileX = (int)floorf(enemy->position.x / (float)GAME_TILE_SIZE);
    const int tileY = (int)floorf(enemy->position.y / (float)GAME_TILE_SIZE);
    int bestX = -1;
    int bestY = -1;
    int bestDistance;
    int direction;

    if (tileX < 0 || tileY < 0 ||
        tileX >= GAME_MAP_WIDTH || tileY >= GAME_MAP_HEIGHT) {
        enemy->velocity = (Vector2){0.0f, 0.0f};
        return;
    }

    bestDistance = distances[tileY][tileX];
    if (bestDistance <= 0) {
        enemy->velocity = (Vector2){0.0f, 0.0f};
        return;
    }

    for (direction = 0; direction < 4; ++direction) {
        const int nextX = tileX + offsetX[direction];
        const int nextY = tileY + offsetY[direction];
        if (nextX < 0 || nextY < 0 ||
            nextX >= GAME_MAP_WIDTH || nextY >= GAME_MAP_HEIGHT) {
            continue;
        }
        if (distances[nextY][nextX] >= 0 &&
            distances[nextY][nextX] < bestDistance) {
            bestDistance = distances[nextY][nextX];
            bestX = nextX;
            bestY = nextY;
        }
    }

    if (bestX >= 0) {
        const Vector2 target = {
            ((float)bestX + 0.5f) * GAME_TILE_SIZE,
            ((float)bestY + 0.5f) * GAME_TILE_SIZE
        };
        Vector2 directionVector = {
            target.x - enemy->position.x,
            target.y - enemy->position.y
        };
        const float length = sqrtf(directionVector.x * directionVector.x +
                                   directionVector.y * directionVector.y);

        if (length > 0.001f) {
            const float speed = enemy->moveSpeed;
            const float scale = fminf(1.0f, speed * deltaTime / length);
            const Vector2 candidate = {
                enemy->position.x + directionVector.x * scale,
                enemy->position.y + directionVector.y * scale
            };
            directionVector.x /= length;
            directionVector.y /= length;

            if (!collidesAtRadius(game, candidate, enemy->radius)) {
                enemy->position = candidate;
                enemy->velocity = (Vector2){directionVector.x * speed,
                                            directionVector.y * speed};
                return;
            }
        }
    }

    enemy->velocity = (Vector2){0.0f, 0.0f};
}

static Vector2 readMovement(Game *game)
{
    Vector2 movement = {0.0f, 0.0f};
    const int screenWidth = GetScreenWidth();
    const int screenHeight = GetScreenHeight();
    int touchCount;
    int i;

    if (game->networkPanelOpen) return movement;

    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) movement.x -= 1.0f;
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) movement.x += 1.0f;
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) movement.y -= 1.0f;
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) movement.y += 1.0f;

    game->joystickRadius = clampFloat((float)screenWidth * 0.075f, 48.0f, 78.0f);
    game->joystickOrigin.x = clampFloat((float)screenWidth * 0.14f, 82.0f, 150.0f);
    game->joystickOrigin.y = (float)screenHeight - clampFloat((float)screenHeight * 0.17f, 82.0f, 145.0f);
    game->joystickActive = false;
    game->joystickVector = (Vector2){0.0f, 0.0f};

    touchCount = GetTouchPointCount();
    for (i = 0; i < touchCount; ++i) {
        const Vector2 touch = GetTouchPosition(i);
        if (touch.x < (float)screenWidth * 0.52f &&
            touch.y > (float)screenHeight * 0.38f) {
            Vector2 delta = {
                touch.x - game->joystickOrigin.x,
                touch.y - game->joystickOrigin.y
            };
            const float length = sqrtf(delta.x * delta.x + delta.y * delta.y);
            if (length > 5.0f) {
                const float scale = length > game->joystickRadius ?
                    game->joystickRadius / length : 1.0f;
                game->joystickVector.x = delta.x * scale / game->joystickRadius;
                game->joystickVector.y = delta.y * scale / game->joystickRadius;
                game->joystickActive = true;
                movement = game->joystickVector;
                break;
            }
        }
    }

    /* Mouse drag makes the same control usable in desktop builds. */
    if (!game->joystickActive && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        const Vector2 mouse = GetMousePosition();
        if (mouse.x < (float)screenWidth * 0.52f &&
            mouse.y > (float)screenHeight * 0.38f) {
            Vector2 delta = {
                mouse.x - game->joystickOrigin.x,
                mouse.y - game->joystickOrigin.y
            };
            const float length = sqrtf(delta.x * delta.x + delta.y * delta.y);
            if (length > 5.0f) {
                const float scale = length > game->joystickRadius ?
                    game->joystickRadius / length : 1.0f;
                game->joystickVector.x = delta.x * scale / game->joystickRadius;
                game->joystickVector.y = delta.y * scale / game->joystickRadius;
                game->joystickActive = true;
                movement = game->joystickVector;
            }
        }
    }

    {
        const float length = sqrtf(movement.x * movement.x + movement.y * movement.y);
        if (length > 1.0f) {
            movement.x /= length;
            movement.y /= length;
        }
    }

    return movement;
}

static bool interactPressed(const Game *game)
{
    Vector2 screenPoint;
    Vector2 worldPoint;
    int i;

    if (IsKeyPressed(KEY_E)) return true;
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        screenPoint = GetMousePosition();
        worldPoint = GetScreenToWorld2D(screenPoint, game->camera);
        if (!game->inDungeon) {
            return distanceSquared(worldPoint, game->caveEntrance) < 100.0f * 100.0f;
        }
        return (game->dungeonType == DUNGEON_TYPE_CRYPT &&
                (distanceSquared(worldPoint, game->dungeonLever) < 85.0f * 85.0f ||
                 DungeonPuzzleMirrorAt(&game->dungeonPuzzle, worldPoint,
                     (float)GAME_TILE_SIZE, 78.0f) >= 0)) ||
               distanceSquared(worldPoint,
                   (Vector2){8.0f * GAME_TILE_SIZE + 24.0f,
                             11.0f * GAME_TILE_SIZE + 24.0f}) < 100.0f * 100.0f;
    }

    if (IsGestureDetected(GESTURE_TAP)) {
        for (i = 0; i < GetTouchPointCount(); ++i) {
            screenPoint = GetTouchPosition(i);
            worldPoint = GetScreenToWorld2D(screenPoint, game->camera);
            if (!game->inDungeon &&
                distanceSquared(worldPoint, game->caveEntrance) <
                100.0f * 100.0f) return true;
            if (game->inDungeon &&
                ((game->dungeonType == DUNGEON_TYPE_CRYPT &&
                  (distanceSquared(worldPoint, game->dungeonLever) <
                   85.0f * 85.0f ||
                   DungeonPuzzleMirrorAt(&game->dungeonPuzzle, worldPoint,
                       (float)GAME_TILE_SIZE, 78.0f) >= 0)) ||
                 distanceSquared(worldPoint,
                    (Vector2){8.0f * GAME_TILE_SIZE + 24.0f,
                              11.0f * GAME_TILE_SIZE + 24.0f}) <
                 100.0f * 100.0f)) return true;
        }
    }

    return false;
}

static void updateCamera(Game *game)
{
    const int width = GetScreenWidth();
    const int height = GetScreenHeight();
    float zoomX = (float)width / 960.0f;
    float zoomY = (float)height / 540.0f;
    float zoom = zoomX < zoomY ? zoomX : zoomY;

    zoom = clampFloat(zoom * game->userZoom, 0.55f, 2.0f);

    game->camera.target = game->playerPosition;
    game->camera.offset = (Vector2){(float)width * 0.5f, (float)height * 0.5f};
    game->camera.rotation = 0.0f;
    game->camera.zoom = zoom;
}

static bool dungeonTileBlocksSight(const Game *game, int x, int y)
{
    if (x < 0 || y < 0 ||
        x >= GAME_MAP_WIDTH || y >= GAME_MAP_HEIGHT) {
        return true;
    }
    return game->tiles[y][x] == TILE_WALL;
}

static bool dungeonHasLineOfSight(const Game *game,
                                  int startX, int startY,
                                  int targetX, int targetY)
{
    const int deltaX = abs(targetX - startX);
    const int deltaY = abs(targetY - startY);
    const int stepX = startX < targetX ? 1 : -1;
    const int stepY = startY < targetY ? 1 : -1;
    int traversedX = 0;
    int traversedY = 0;
    int x = startX;
    int y = startY;

    while (traversedX < deltaX || traversedY < deltaY) {
        const int decision = (1 + 2 * traversedX) * deltaY -
                             (1 + 2 * traversedY) * deltaX;

        if (decision == 0) {
            const bool blockedSideX =
                dungeonTileBlocksSight(game, x + stepX, y);
            const bool blockedSideY =
                dungeonTileBlocksSight(game, x, y + stepY);

            /* A diagonal ray cannot pass through a sealed wall corner. */
            if (blockedSideX && blockedSideY) return false;

            x += stepX;
            y += stepY;
            ++traversedX;
            ++traversedY;
        } else if (decision < 0) {
            x += stepX;
            ++traversedX;
        } else {
            y += stepY;
            ++traversedY;
        }

        /* The target wall itself remains visible. */
        if (x == targetX && y == targetY) return true;
        if (dungeonTileBlocksSight(game, x, y)) return false;
    }

    return true;
}

static void updateFog(Game *game)
{
    int x;
    int y;
    const int playerTileX = (int)(game->playerPosition.x / (float)GAME_TILE_SIZE);
    const int playerTileY = (int)(game->playerPosition.y / (float)GAME_TILE_SIZE);
    const int radius = 8;

    if (!game->inDungeon) return;

    for (y = 0; y < GAME_MAP_HEIGHT; ++y) {
        for (x = 0; x < GAME_MAP_WIDTH; ++x) {
            const int dx = x - playerTileX;
            const int dy = y - playerTileY;
            const bool inRadius = dx * dx + dy * dy <= radius * radius;
            const bool visible = inRadius &&
                dungeonHasLineOfSight(game, playerTileX, playerTileY, x, y);
            game->fogVisible[y][x] = visible ? 1u : 0u;
            if (visible) game->fogExplored[y][x] = 1u;
        }
    }
}

static void drawFogOverlay(const Game *game)
{
    const float zoom = game->camera.zoom;
    const float halfWidth = (float)GetScreenWidth() / (2.0f * zoom);
    const float halfHeight = (float)GetScreenHeight() / (2.0f * zoom);
    int minX = (int)((game->playerPosition.x - halfWidth) / GAME_TILE_SIZE) - 1;
    int maxX = (int)((game->playerPosition.x + halfWidth) / GAME_TILE_SIZE) + 1;
    int minY = (int)((game->playerPosition.y - halfHeight) / GAME_TILE_SIZE) - 1;
    int maxY = (int)((game->playerPosition.y + halfHeight) / GAME_TILE_SIZE) + 1;
    int x;
    int y;

    if (!game->inDungeon) return;
    if (minX < 0) minX = 0;
    if (minY < 0) minY = 0;
    if (maxX >= GAME_MAP_WIDTH) maxX = GAME_MAP_WIDTH - 1;
    if (maxY >= GAME_MAP_HEIGHT) maxY = GAME_MAP_HEIGHT - 1;

    for (y = minY; y <= maxY; ++y) {
        for (x = minX; x <= maxX; ++x) {
            if (game->fogVisible[y][x] != 0u) continue;

            DrawRectangle(x * GAME_TILE_SIZE, y * GAME_TILE_SIZE,
                          GAME_TILE_SIZE, GAME_TILE_SIZE,
                          game->fogExplored[y][x] != 0u ?
                              (Color){0, 0, 0, 205} :
                              (Color){0, 0, 0, 255});
        }
    }
}

static void ensureLightingTarget(Game *game)
{
    int width;
    int height;

    if (game == NULL || !game->inDungeon) return;

    width = GetScreenWidth();
    height = GetScreenHeight();
    if (width < 2) width = 2;
    if (height < 2) height = 2;

    width = (width + 1) / 2;
    height = (height + 1) / 2;

    if (game->lightingAttempted && game->lightingWidth == width &&
        game->lightingHeight == height &&
        (!game->lightingReady || IsRenderTextureValid(game->lightingTarget))) {
        return;
    }

    if (game->lightingReady && IsRenderTextureValid(game->lightingTarget)) {
        UnloadRenderTexture(game->lightingTarget);
    }

    game->lightingTarget = LoadRenderTexture(width, height);
    game->lightingReady = IsRenderTextureValid(game->lightingTarget);
    game->lightingAttempted = true;
    game->lightingWidth = width;
    game->lightingHeight = height;

    if (game->lightingReady) {
        SetTextureFilter(game->lightingTarget.texture, TEXTURE_FILTER_BILINEAR);
    }
}

static void drawDungeonLighting(const Game *game)
{
    Camera2D lightCamera;
    Rectangle source;
    Rectangle destination;
    int i;

    if (game == NULL || !game->inDungeon) return;

    if (!game->lightingReady || !IsRenderTextureValid(game->lightingTarget)) {
        BeginMode2D(game->camera);
        BeginBlendMode(BLEND_ADDITIVE);
        DrawCircleGradient((int)game->playerPosition.x,
                           (int)game->playerPosition.y, 250.0f,
                           (Color){105, 112, 93, 120},
                           (Color){0, 0, 0, 0});
        EndBlendMode();
        EndMode2D();
        return;
    }

    BeginTextureMode(game->lightingTarget);
    ClearBackground((Color){48, 52, 46, 255});

    lightCamera = game->camera;
    lightCamera.offset.x *= 0.5f;
    lightCamera.offset.y *= 0.5f;
    lightCamera.zoom *= 0.5f;

    BeginMode2D(lightCamera);
    BeginBlendMode(BLEND_ADDITIVE);

    DrawCircleGradient((int)game->playerPosition.x,
                       (int)game->playerPosition.y,
                       270.0f,
                       (Color){194, 190, 160, 255},
                       (Color){0, 0, 0, 0});

    for (i = 0; i < game->propCount; ++i) {
        const GameProp *prop = &game->props[i];

        if (prop->type == GAME_PROP_CAMPFIRE) {
            DrawCircleGradient((int)prop->position.x,
                               (int)prop->position.y,
                               185.0f,
                               (Color){160, 116, 72, 210},
                               (Color){0, 0, 0, 0});
        } else if (prop->type == GAME_PROP_TORCH) {
            const float flicker = 0.96f +
                0.04f * sinf(game->worldTime * 17.0f +
                             prop->position.x * 0.013f);
            DrawCircleGradient((int)prop->position.x,
                               (int)prop->position.y - 22,
                               145.0f * flicker,
                               (Color){177, 115, 64, 190},
                               (Color){0, 0, 0, 0});
        } else if (prop->type == GAME_PROP_GLOW_CRYSTAL) {
            DrawCircleGradient((int)prop->position.x,
                               (int)prop->position.y - 8,
                               155.0f,
                               (Color){94, 151, 155, 175},
                               (Color){0, 0, 0, 0});
        }
    }

    for (i = 0; i < GAME_MAX_PROJECTILES; ++i) {
        const GameProjectile *projectile = &game->combat.projectiles[i];
        if (!projectile->active) continue;

        DrawCircleGradient((int)projectile->position.x,
                           (int)projectile->position.y,
                           projectile->hostile ? 78.0f : 96.0f,
                           projectile->hostile ?
                               (Color){148, 48, 38, 190} :
                               (Color){90, 142, 164, 190},
                           (Color){0, 0, 0, 0});
    }

    if (game->dungeonType == DUNGEON_TYPE_CRYPT &&
        game->dungeonPuzzle.solved) {
        const Vector2 receiver = {
            29.5f * GAME_TILE_SIZE, 14.5f * GAME_TILE_SIZE
        };
        DrawCircleGradient((int)receiver.x, (int)receiver.y, 135.0f,
                           (Color){145, 172, 112, 205},
                           (Color){0, 0, 0, 0});
    }

    EndBlendMode();
    EndMode2D();
    EndTextureMode();

    source = (Rectangle){
        0.0f, 0.0f,
        (float)game->lightingWidth,
        -(float)game->lightingHeight
    };
    destination = (Rectangle){
        0.0f, 0.0f,
        (float)GetScreenWidth(),
        (float)GetScreenHeight()
    };

    BeginBlendMode(BLEND_MULTIPLIED);
    DrawTexturePro(game->lightingTarget.texture, source, destination,
                   (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
    EndBlendMode();
}

static void drawGroundTile(const Game *game, int x, int y, uint8_t tile)
{
    const int px = x * GAME_TILE_SIZE;
    const int py = y * GAME_TILE_SIZE;
    const unsigned int variation = (unsigned int)(x * 92837111u + y * 689287499u);
    Color color;

    if (tile == TILE_PATH) {
        color = (variation & 1u) ? COLOR_PATH_A : COLOR_PATH_B;
    } else if (tile == TILE_STONE) {
        color = COLOR_STONE;
    } else if (tile == TILE_MUD) {
        color = COLOR_MUD;
    } else if (tile == TILE_WATER) {
        color = COLOR_WATER;
    } else if (tile == TILE_RUIN) {
        color = COLOR_RUIN_FLOOR;
    } else if (tile == TILE_SNOW) {
        color = COLOR_SNOW;
    } else if (tile == TILE_WALL) {
        color = COLOR_DUNGEON_WALL;
    } else {
        const unsigned int v = variation % 3u;
        color = v == 0u ? COLOR_GRASS_A :
                v == 1u ? COLOR_GRASS_B : COLOR_GRASS_C;
    }

    DrawRectangle(px, py, GAME_TILE_SIZE + 1, GAME_TILE_SIZE + 1, color);

    if (tile == TILE_GRASS && variation % 7u == 0u) {
        DrawLine(px + 12, py + 30, px + 16, py + 24, (Color){55, 76, 51, 255});
        DrawLine(px + 16, py + 24, px + 19, py + 31, (Color){55, 76, 51, 255});
    }

    if (tile == TILE_PATH && variation % 4u == 0u) {
        DrawCircle(px + 13 + (int)(variation % 20u), py + 18, 2.0f,
                   (Color){58, 52, 42, 255});
    }

    if (tile == TILE_SNOW && variation % 5u == 0u) {
        DrawCircle(px + 12 + (int)(variation % 23u),
                   py + 14 + (int)((variation >> 4) % 23u),
                   2.0f, (Color){151, 158, 155, 255});
    }

    if (game != NULL && game->inDungeon &&
        game->dungeonType == DUNGEON_TYPE_CAVE && tile == TILE_WALL) {
        const int offsetX = 5 + (int)(variation % 15u);
        const int offsetY = 5 + (int)((variation >> 5) % 17u);
        DrawTriangle(
            (Vector2){(float)(px + offsetX), (float)(py + offsetY)},
            (Vector2){(float)(px + offsetX + 13), (float)(py + offsetY - 5)},
            (Vector2){(float)(px + offsetX + 20), (float)(py + offsetY + 9)},
            (Color){42, 45, 41, 255});
        DrawTriangle(
            (Vector2){(float)(px + offsetX + 18), (float)(py + offsetY + 12)},
            (Vector2){(float)(px + offsetX + 34), (float)(py + offsetY + 3)},
            (Vector2){(float)(px + offsetX + 41), (float)(py + offsetY + 19)},
            (Color){26, 29, 27, 255});
        DrawLine(px + offsetX, py + offsetY + 15,
                 px + offsetX + 7, py + offsetY + 20,
                 (Color){57, 60, 53, 190});
    }

    if (game != NULL && game->inDungeon &&
        game->dungeonType == DUNGEON_TYPE_FORTRESS && tile == TILE_WALL) {
        const int jointX = (variation & 1u) != 0u ? 14 : 31;
        const Color mortar = (Color){55, 57, 55, 210};
        DrawLine(px + 2, py + 16, px + GAME_TILE_SIZE - 2, py + 16, mortar);
        DrawLine(px + 2, py + 33, px + GAME_TILE_SIZE - 2, py + 33, mortar);
        DrawLine(px + jointX, py + 3, px + jointX, py + 15, mortar);
        DrawLine(px + (jointX == 14 ? 31 : 14), py + 17,
                 px + (jointX == 14 ? 31 : 14), py + 32, mortar);
        if (variation % 7u == 0u) {
            DrawLine(px + 7, py + 7, px + 13, py + 9,
                     (Color){42, 44, 43, 210});
        }
    }

    if (tile == TILE_WATER) {
        const int offset = (int)(variation % 9u);
        DrawLine(px + 7 + offset, py + 14,
                 px + 23 + offset, py + 14,
                 (Color){48, 73, 75, 190});
        DrawLine(px + 18, py + 29 + offset / 2,
                 px + 37, py + 29 + offset / 2,
                 (Color){48, 73, 75, 170});
    }

    if (tile == TILE_STONE && variation % 17u == 0u) {
        DrawLine(px + 11, py + 13, px + 17, py + 17,
                 (Color){55, 57, 53, 170});
        DrawLine(px + 17, py + 17, px + 22, py + 15,
                 (Color){55, 57, 53, 170});
    }
}

static void drawTree(const GameProp *prop)
{
    const float x = prop->position.x;
    const float y = prop->position.y;

    DrawEllipse((int)x, (int)(y + 10.0f), 18.0f, 8.0f, (Color){0, 0, 0, 65});
    DrawRectangle((int)(x - 5.0f), (int)(y - 12.0f), 10, 30, COLOR_TREE_TRUNK);
    DrawRectangle((int)(x - 2.0f), (int)(y - 8.0f), 3, 24, (Color){91, 61, 38, 255});

    DrawCircle((int)x, (int)(y - 28.0f), 24.0f, COLOR_TREE_DARK);
    DrawCircle((int)(x - 10.0f), (int)(y - 32.0f), 16.0f, COLOR_TREE_MID);
    DrawCircle((int)(x + 10.0f), (int)(y - 34.0f), 15.0f, COLOR_TREE_MID);
    DrawCircle((int)(x - 2.0f), (int)(y - 42.0f), 13.0f, COLOR_TREE_LIGHT);
}

static void drawRock(const GameProp *prop)
{
    const float x = prop->position.x;
    const float y = prop->position.y;

    DrawEllipse((int)x, (int)(y + 7.0f), 18.0f, 7.0f, (Color){0, 0, 0, 65});
    DrawCircle((int)x, (int)y, 15.0f, COLOR_ROCK_DARK);
    DrawCircle((int)(x - 3.0f), (int)(y - 3.0f), 11.0f, COLOR_ROCK);
    DrawCircle((int)(x + 5.0f), (int)(y + 2.0f), 6.0f, (Color){106, 108, 99, 255});
}

static void drawCampfire(const GameProp *prop, float time)
{
    const float x = prop->position.x;
    const float y = prop->position.y;
    const float flicker = 1.0f + sinf(time * 13.0f) * 0.12f;

    BeginBlendMode(BLEND_ADDITIVE);
    DrawCircleGradient((int)x, (int)y, 135.0f,
                       (Color){160, 92, 42, 75}, (Color){0, 0, 0, 0});
    EndBlendMode();
    DrawEllipse((int)x, (int)(y + 8.0f), 18.0f, 7.0f, (Color){0, 0, 0, 90});
    DrawLine((int)(x - 13.0f), (int)(y + 5.0f),
             (int)(x + 13.0f), (int)(y - 4.0f), (Color){88, 52, 31, 255});
    DrawLine((int)(x - 12.0f), (int)(y - 5.0f),
             (int)(x + 12.0f), (int)(y + 5.0f), (Color){105, 65, 38, 255});
    DrawCircle((int)x, (int)(y - 5.0f), 8.0f * flicker, (Color){172, 75, 35, 220});
    DrawCircle((int)x, (int)(y - 7.0f), 5.0f * flicker, (Color){226, 151, 61, 255});
    DrawCircle((int)x, (int)(y - 8.0f), 2.5f, (Color){247, 215, 132, 255});
}

static void drawTorch(const GameProp *prop, float time)
{
    const float x = prop->position.x;
    const float y = prop->position.y;
    const float flicker = 1.0f + sinf(time * 17.0f + x * 0.013f) * 0.14f;

    DrawRectangle((int)(x - 6.0f), (int)(y - 18.0f), 12, 19,
                  (Color){47, 49, 44, 255});
    DrawRectangle((int)(x - 3.0f), (int)(y - 15.0f), 6, 14,
                  (Color){105, 74, 47, 255});
    DrawLine((int)x, (int)(y - 13.0f),
             (int)x, (int)(y - 24.0f), (Color){125, 86, 51, 255});
    DrawCircle((int)x, (int)(y - 25.0f), 6.0f * flicker,
               (Color){176, 79, 39, 240});
    DrawCircle((int)x, (int)(y - 27.0f), 3.5f * flicker,
               (Color){227, 155, 69, 255});
    DrawCircle((int)x, (int)(y - 28.0f), 1.7f,
               (Color){246, 222, 151, 255});
}

static void drawGlowCrystal(const GameProp *prop)
{
    const float x = prop->position.x;
    const float y = prop->position.y;
    const Color shadow = (Color){31, 44, 44, 255};
    const Color crystal = (Color){100, 143, 143, 255};
    const Color highlight = (Color){175, 201, 188, 255};

    DrawEllipse((int)x, (int)(y + 6.0f), 20.0f, 7.0f,
                (Color){0, 0, 0, 85});
    DrawTriangle(
        (Vector2){x - 12.0f, y + 5.0f},
        (Vector2){x - 4.0f, y - 25.0f},
        (Vector2){x + 2.0f, y + 5.0f}, shadow);
    DrawTriangle(
        (Vector2){x - 9.0f, y + 3.0f},
        (Vector2){x - 4.0f, y - 21.0f},
        (Vector2){x, y + 3.0f}, crystal);
    DrawTriangle(
        (Vector2){x - 1.0f, y + 5.0f},
        (Vector2){x + 7.0f, y - 32.0f},
        (Vector2){x + 13.0f, y + 5.0f}, shadow);
    DrawTriangle(
        (Vector2){x + 2.0f, y + 3.0f},
        (Vector2){x + 7.0f, y - 28.0f},
        (Vector2){x + 10.0f, y + 3.0f}, crystal);
    DrawLine((int)(x - 4.0f), (int)(y - 15.0f),
             (int)(x - 2.0f), (int)(y - 4.0f), highlight);
    DrawLine((int)(x + 7.0f), (int)(y - 22.0f),
             (int)(x + 8.0f), (int)(y - 7.0f), highlight);
}

static void drawCaveEntrance(const GameProp *prop)
{
    const float x = prop->position.x;
    const float y = prop->position.y;

    DrawEllipse((int)x, (int)(y + 13.0f), 31.0f, 10.0f, (Color){0, 0, 0, 110});
    DrawRectangle((int)(x - 24.0f), (int)(y - 28.0f), 48, 42,
                  (Color){59, 62, 57, 255});
    DrawCircle((int)x, (int)(y - 9.0f), 23.0f, (Color){76, 78, 70, 255});
    DrawRectangle((int)(x - 16.0f), (int)(y - 10.0f), 32, 28,
                  (Color){10, 12, 11, 255});
    DrawRectangle((int)(x - 19.0f), (int)(y + 15.0f), 38, 5,
                  (Color){55, 58, 52, 255});
}

static void drawReed(const GameProp *prop)
{
    const float x = prop->position.x;
    const float y = prop->position.y;

    DrawEllipse((int)x, (int)(y + 5.0f), 9.0f, 4.0f, (Color){0, 0, 0, 60});
    DrawLine((int)x, (int)y, (int)(x - 3.0f), (int)(y - 25.0f),
             (Color){91, 105, 65, 255});
    DrawLine((int)(x + 2.0f), (int)y, (int)(x + 6.0f), (int)(y - 21.0f),
             (Color){112, 119, 72, 255});
    DrawLine((int)(x - 2.0f), (int)y, (int)(x - 10.0f), (int)(y - 18.0f),
             (Color){82, 98, 61, 255});
}

static void drawRuinPillar(const GameProp *prop)
{
    const float x = prop->position.x;
    const float y = prop->position.y;

    DrawEllipse((int)x, (int)(y + 9.0f), 19.0f, 7.0f, (Color){0, 0, 0, 75});
    DrawRectangle((int)(x - 11.0f), (int)(y - 22.0f), 22, 30,
                  (Color){78, 79, 72, 255});
    DrawRectangle((int)(x - 14.0f), (int)(y - 26.0f), 28, 7,
                  (Color){105, 104, 93, 255});
    DrawRectangle((int)(x - 13.0f), (int)(y + 5.0f), 26, 6,
                  (Color){57, 59, 54, 255});
}

static void drawGate(const GameProp *prop, bool open)
{
    const int x = (int)prop->position.x;
    const int y = (int)prop->position.y;

    DrawRectangle(x - 21, y - 25, 7, 52, (Color){71, 72, 65, 255});
    DrawRectangle(x + 14, y - 25, 7, 52, (Color){71, 72, 65, 255});
    if (!open) {
        DrawRectangle(x - 14, y - 22, 28, 4, (Color){115, 103, 78, 255});
        DrawRectangle(x - 14, y - 7, 28, 4, (Color){115, 103, 78, 255});
        DrawRectangle(x - 14, y + 8, 28, 4, (Color){115, 103, 78, 255});
        DrawRectangle(x - 14, y + 23, 28, 4, (Color){115, 103, 78, 255});
    }
}

static void drawLever(const GameProp *prop)
{
    const int x = (int)prop->position.x;
    const int y = (int)prop->position.y;

    DrawRectangle(x - 9, y + 2, 18, 7, (Color){75, 74, 62, 255});
    DrawLine(x, y + 2, x + 7, y - 15, (Color){142, 113, 74, 255});
    DrawCircle(x + 7, y - 15, 4.0f, (Color){177, 143, 88, 255});
}

static void drawPressurePlate(const GameProp *prop)
{
    const int x = (int)prop->position.x;
    const int y = (int)prop->position.y;

    DrawRectangle(x - 16, y - 5, 32, 10, (Color){48, 50, 46, 255});
    DrawRectangleLines(x - 16, y - 5, 32, 10, (Color){125, 124, 109, 255});
    DrawLine(x - 8, y, x + 8, y, (Color){163, 143, 102, 255});
}

static void drawSpikeTrap(const GameProp *prop)
{
    const int x = (int)prop->position.x;
    const int y = (int)prop->position.y;
    const bool raised = prop->cooldown <= 0.0f;
    const int height = raised ? 13 : 4;
    int i;

    DrawRectangle(x - 19, y + 3, 38, 7, (Color){48, 47, 42, 255});
    for (i = -2; i <= 2; ++i) {
        const int px = x + i * 7;
        DrawTriangle(
            (Vector2){(float)(px - 4), (float)(y + 4)},
            (Vector2){(float)px, (float)(y - height)},
            (Vector2){(float)(px + 4), (float)(y + 4)},
            raised ? (Color){137, 139, 128, 255} :
                     (Color){78, 80, 72, 255});
    }
}

static void drawStump(const GameProp *prop)
{
    const float x = prop->position.x;
    const float y = prop->position.y;

    DrawEllipse((int)x, (int)(y + 7.0f), 13.0f, 6.0f, (Color){0, 0, 0, 65});
    DrawRectangle((int)(x - 7.0f), (int)(y - 5.0f), 14, 12, COLOR_TREE_TRUNK);
    DrawEllipse((int)x, (int)(y - 5.0f), 8.0f, 4.0f, (Color){132, 99, 63, 255});
}

static void drawPlayer(const Game *game)
{
    const float x = game->playerPosition.x;
    const float y = game->playerPosition.y;

    DrawEllipse((int)x, (int)(y + 8.0f), 13.0f, 6.0f, (Color){0, 0, 0, 85});
    if (CombatIsDodging(&game->combat)) {
        DrawEllipse((int)(x - game->combat.facing.x * 17.0f),
                    (int)(y - game->combat.facing.y * 17.0f),
                    12.0f, 7.0f, (Color){165, 171, 153, 85});
    }
    DrawCircle((int)x, (int)(y - 2.0f), 11.0f, COLOR_PLAYER_DARK);
    DrawCircle((int)x, (int)(y - 4.0f), 8.0f, COLOR_PLAYER);
    DrawRectangle((int)(x - 7.0f), (int)(y + 1.0f), 14, 9, COLOR_PLAYER_DARK);
    DrawRectangle((int)(x - 5.0f), (int)(y + 2.0f), 10, 6, COLOR_PLAYER);
    DrawRectangle((int)(x - 2.0f), (int)(y + 3.0f), 4, 4, COLOR_PLAYER_ACCENT);
}

static void sortRenderItems(RenderItem *items, int count)
{
    int i;

    for (i = 1; i < count; ++i) {
        const RenderItem value = items[i];
        int j = i - 1;

        while (j >= 0 && items[j].sortY > value.sortY) {
            items[j + 1] = items[j];
            --j;
        }
        items[j + 1] = value;
    }
}

static void drawWorld(const Game *game)
{
    const float zoom = game->camera.zoom;
    const float halfWidth = (float)GetScreenWidth() / (2.0f * zoom);
    const float halfHeight = (float)GetScreenHeight() / (2.0f * zoom);
    int minX = (int)floorf((game->playerPosition.x - halfWidth) / GAME_TILE_SIZE) - 1;
    int maxX = (int)floorf((game->playerPosition.x + halfWidth) / GAME_TILE_SIZE) + 1;
    int minY = (int)floorf((game->playerPosition.y - halfHeight) / GAME_TILE_SIZE) - 1;
    int maxY = (int)floorf((game->playerPosition.y + halfHeight) / GAME_TILE_SIZE) + 1;
    RenderItem items[GAME_MAX_PROPS + GAME_MAX_ENEMIES +
                     NET_SESSION_MAX_PLAYERS + 1];
    const NetRemotePlayer *remotePlayers = NULL;
    int remotePlayerCount = 0;
    int itemCount = 0;
    int x;
    int y;
    int i;

    if (game->inDungeon) {
        if (minX < 0) minX = 0;
        if (minY < 0) minY = 0;
        if (maxX >= GAME_MAP_WIDTH) maxX = GAME_MAP_WIDTH - 1;
        if (maxY >= GAME_MAP_HEIGHT) maxY = GAME_MAP_HEIGHT - 1;
    }

    for (y = minY; y <= maxY; ++y) {
        for (x = minX; x <= maxX; ++x) {
            const uint8_t tile = game->inDungeon ?
                ((x >= 0 && y >= 0 && x < GAME_MAP_WIDTH && y < GAME_MAP_HEIGHT) ?
                    game->tiles[y][x] : TILE_WALL) :
                WorldGetTile(&game->world, x, y);
            drawGroundTile(game, x, y, tile);
        }
    }

    if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT) {
        DungeonPuzzleDraw(&game->dungeonPuzzle, (float)GAME_TILE_SIZE);
    }

    for (i = 0; i < game->propCount; ++i) {
        const GameProp *prop = &game->props[i];
        if (prop->position.x < game->playerPosition.x - halfWidth - 64.0f ||
            prop->position.x > game->playerPosition.x + halfWidth + 64.0f ||
            prop->position.y < game->playerPosition.y - halfHeight - 64.0f ||
            prop->position.y > game->playerPosition.y + halfHeight + 64.0f) {
            continue;
        }

        items[itemCount].sortY = prop->position.y + prop->radius;
        items[itemCount].index = i;
        items[itemCount].kind = 0;
        ++itemCount;
    }

    for (i = 0; i < game->combat.enemyCount; ++i) {
        const GameEnemy *enemy = &game->combat.enemies[i];
        if (!enemy->alive ||
            enemy->position.x < game->playerPosition.x - halfWidth - 64.0f ||
            enemy->position.x > game->playerPosition.x + halfWidth + 64.0f ||
            enemy->position.y < game->playerPosition.y - halfHeight - 64.0f ||
            enemy->position.y > game->playerPosition.y + halfHeight + 64.0f) {
            continue;
        }

        items[itemCount].sortY = enemy->position.y + enemy->radius;
        items[itemCount].index = i;
        items[itemCount].kind = 2;
        ++itemCount;
    }

    if (NetSessionIsReady(&game->network)) {
        remotePlayers = NetSessionPlayers(&game->network, &remotePlayerCount);
        for (i = 0; i < remotePlayerCount; ++i) {
            const NetRemotePlayer *remote = &remotePlayers[i];
            if (remote->id == game->network.playerId ||
                remote->x < game->playerPosition.x - halfWidth - 64.0f ||
                remote->x > game->playerPosition.x + halfWidth + 64.0f ||
                remote->y < game->playerPosition.y - halfHeight - 64.0f ||
                remote->y > game->playerPosition.y + halfHeight + 64.0f) {
                continue;
            }
            items[itemCount].sortY = remote->y + 8.0f;
            items[itemCount].index = i;
            items[itemCount].kind = 3;
            ++itemCount;
        }
    }

    items[itemCount].sortY = game->playerPosition.y + 8.0f;
    items[itemCount].index = -1;
    items[itemCount].kind = 1;
    ++itemCount;

    sortRenderItems(items, itemCount);

    for (i = 0; i < itemCount; ++i) {
        if (items[i].kind == 1) {
            drawPlayer(game);
        } else if (items[i].kind == 2) {
            CombatDrawEnemy(&game->combat, items[i].index);
        } else if (items[i].kind == 3 && remotePlayers != NULL) {
            drawRemotePlayer(&remotePlayers[items[i].index]);
        } else {
            const GameProp *prop = &game->props[items[i].index];
            if (prop->type == GAME_PROP_TREE) drawTree(prop);
            else if (prop->type == GAME_PROP_ROCK) drawRock(prop);
            else if (prop->type == GAME_PROP_CAMPFIRE) drawCampfire(prop, game->worldTime);
            else if (prop->type == GAME_PROP_CAVE_ENTRANCE) drawCaveEntrance(prop);
            else if (prop->type == GAME_PROP_REED) drawReed(prop);
            else if (prop->type == GAME_PROP_RUIN_PILLAR) drawRuinPillar(prop);
            else if (prop->type == GAME_PROP_GATE) drawGate(prop, game->dungeonGateOpen);
            else if (prop->type == GAME_PROP_LEVER) drawLever(prop);
            else if (prop->type == GAME_PROP_PRESSURE_PLATE) drawPressurePlate(prop);
            else if (prop->type == GAME_PROP_SPIKE_TRAP) drawSpikeTrap(prop);
            else if (prop->type == GAME_PROP_TORCH) drawTorch(prop, game->worldTime);
            else if (prop->type == GAME_PROP_GLOW_CRYSTAL) drawGlowCrystal(prop);
            else drawStump(prop);
        }
    }
}

static bool networkPointPressed(Rectangle area)
{
    int i;

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
        CheckCollisionPointRec(GetMousePosition(), area)) {
        return true;
    }

    if (IsGestureDetected(GESTURE_TAP)) {
        for (i = 0; i < GetTouchPointCount(); ++i) {
            if (CheckCollisionPointRec(GetTouchPosition(i), area)) {
                return true;
            }
        }
    }
    return false;
}

static void updateNetworkPanel(Game *game)
{
    const int width = GetScreenWidth();
    const int height = GetScreenHeight();
    const Rectangle toggle = {
        (float)(width - 112), 12.0f, 100.0f, 34.0f
    };
    const int panelWidth = width < 380 ? width - 24 : 356;
    const int panelX = (width - panelWidth) / 2;
    const int panelY = height < 540 ? 54 : 70;
    const Rectangle nameField = {
        (float)(panelX + 12), (float)(panelY + 34),
        (float)(panelWidth - 24), 24.0f
    };
    const Rectangle hostField = {
        (float)(panelX + 12), (float)(panelY + 64),
        (float)(panelWidth - 124), 32.0f
    };
    const Rectangle connectButton = {
        (float)(panelX + panelWidth - 104), (float)(panelY + 64),
        92.0f, 32.0f
    };
    const Rectangle scanButton = {
        (float)(panelX + 12), (float)(panelY + 104), 96.0f, 32.0f
    };
    const Rectangle disconnectButton = {
        (float)(panelX + panelWidth - 116), (float)(panelY + 66),
        104.0f, 32.0f
    };
    const int rowTop = panelY + 146;
    const int rowHeight = 34;
    int i;

    if (IsKeyPressed(KEY_F2) || networkPointPressed(toggle)) {
        game->networkPanelOpen = !game->networkPanelOpen;
    }

    if (!game->networkPanelOpen) return;

    if (IsKeyPressed(KEY_ESCAPE)) {
        game->networkPanelOpen = false;
        game->networkHostActive = false;
        return;
    }

    if (!NetSessionIsConnected(&game->network)) {
        int character;
        size_t nameLength = strlen(game->networkPlayerName);
        size_t hostLength = strlen(game->networkHost);

        if (networkPointPressed(nameField)) game->networkHostActive = false;
        if (networkPointPressed(hostField)) game->networkHostActive = true;

        if (IsKeyPressed(KEY_BACKSPACE)) {
            if (game->networkHostActive && hostLength > 0) {
                game->networkHost[hostLength - 1] = '\0';
            } else if (!game->networkHostActive && nameLength > 0) {
                game->networkPlayerName[nameLength - 1] = '\0';
            }
        }

        while ((character = GetCharPressed()) > 0) {
            if (game->networkHostActive) {
                if (hostLength >= sizeof(game->networkHost) - 1) continue;
                if ((character >= 'a' && character <= 'z') ||
                    (character >= 'A' && character <= 'Z') ||
                    (character >= '0' && character <= '9') ||
                    character == '.' || character == '-' || character == ':') {
                    game->networkHost[hostLength++] = (char)character;
                    game->networkHost[hostLength] = '\0';
                }
            } else {
                if (nameLength >= NET_SESSION_NAME_LENGTH) continue;
                if ((character >= 'a' && character <= 'z') ||
                    (character >= 'A' && character <= 'Z') ||
                    (character >= '0' && character <= '9') ||
                    character == '_') {
                    game->networkPlayerName[nameLength++] = (char)character;
                    game->networkPlayerName[nameLength] = '\0';
                }
            }
        }

        if (networkPointPressed(connectButton)) {
            char error[128];
            if (game->inDungeon) {
                (void)snprintf(game->networkStatus, sizeof(game->networkStatus),
                    "EXIT THE DUNGEON BEFORE CONNECTING");
            } else if (game->networkHost[0] == '\0') {
                (void)snprintf(game->networkStatus, sizeof(game->networkStatus),
                    "ENTER A HOST OR IP ADDRESS");
                game->networkHostActive = true;
            } else if (NetSessionConnect(&game->network, game->networkHost,
                    27570, game->networkPlayerName, error, sizeof(error))) {
                game->networkReadyApplied = false;
                game->networkAppliedTick = 0;
                game->networkHostActive = false;
                (void)snprintf(game->networkStatus, sizeof(game->networkStatus),
                    "CONNECTING TO %s", game->networkHost);
            } else {
                (void)snprintf(game->networkStatus, sizeof(game->networkStatus),
                    "%s", error);
            }
        }

        if (networkPointPressed(scanButton)) {
            game->discoveredServerCount = NetDiscoverServers(
                game->discoveredServers, NET_SESSION_MAX_PLAYERS,
                27571, 650);
            (void)snprintf(game->networkStatus, sizeof(game->networkStatus),
                game->discoveredServerCount > 0 ?
                "FOUND %d LOCAL SERVER(S)" : "NO LOCAL SERVERS FOUND",
                game->discoveredServerCount);
        }

        for (i = 0; i < game->discoveredServerCount; ++i) {
            const Rectangle row = {
                (float)(panelX + 12),
                (float)(rowTop + i * rowHeight),
                (float)(panelWidth - 24),
                (float)(rowHeight - 3)
            };
            if (networkPointPressed(row)) {
                char error[128];
                const NetDiscoveredServer *server =
                    &game->discoveredServers[i];

                if (game->inDungeon) {
                    (void)snprintf(game->networkStatus,
                        sizeof(game->networkStatus),
                        "EXIT THE DUNGEON BEFORE CONNECTING");
                    break;
                }

                if (NetSessionConnect(&game->network, server->address,
                        server->port, game->networkPlayerName,
                        error, sizeof(error))) {
                    game->networkReadyApplied = false;
                    game->networkAppliedTick = 0;
                    game->networkHostActive = false;
                    (void)snprintf(game->networkStatus,
                        sizeof(game->networkStatus), "CONNECTING TO %s",
                        server->name);
                } else {
                    (void)snprintf(game->networkStatus,
                        sizeof(game->networkStatus), "%s", error);
                }
                break;
            }
        }
    } else if (networkPointPressed(disconnectButton)) {
        NetSessionDisconnect(&game->network);
        game->networkReadyApplied = false;
        game->networkAppliedTick = 0;
        (void)snprintf(game->networkStatus, sizeof(game->networkStatus),
                       "DISCONNECTED");
    }
}

static void drawNetworkPanel(const Game *game)
{
    const int width = GetScreenWidth();
    const int height = GetScreenHeight();
    const bool connected = NetSessionIsReady(&game->network);
    const bool connecting = NetSessionIsConnected(&game->network) && !connected;
    const int playerCount = connected ? game->network.playerCount : 0;
    const int panelWidth = width < 380 ? width - 24 : 356;
    const int panelX = (width - panelWidth) / 2;
    const int panelY = height < 540 ? 54 : 70;
    const int panelHeight = game->networkPanelOpen ?
        ((connected || connecting) ? 142 :
         174 + game->discoveredServerCount * 34) : 0;
    const int rowTop = panelY + 146;
    const int rowHeight = 34;
    int i;

    DrawRectangle(width - 112, 12, 100, 34,
                  connected ? (Color){45, 70, 56, 235} : (Color){27, 31, 28, 245});
    DrawRectangleLines(width - 112, 12, 100, 34, (Color){103, 111, 101, 255});
    DrawText(connected ? TextFormat("ONLINE %d/8", playerCount) :
             connecting ? "CONNECTING" : "LAN  F2",
             width - (connecting ? 108 : 105), 22, 10, COLOR_UI);

    if (!game->networkPanelOpen) return;

    DrawRectangle(panelX, panelY, panelWidth, panelHeight, (Color){27, 31, 28, 245});
    DrawRectangleLines(panelX, panelY, panelWidth, panelHeight, (Color){103, 111, 101, 255});
    DrawText("NETWORK SESSION", panelX + 12, panelY + 12, 15, COLOR_UI);

    if (connected || connecting) {
        if (connected) {
            DrawText(TextFormat("PLAYER ID %d  WORLD %u",
                     game->network.playerId,
                     (unsigned int)game->network.worldSeed),
                     panelX + 12, panelY + 40, 11, COLOR_UI);
        } else {
            DrawText("WAITING FOR SERVER WELCOME", panelX + 12,
                     panelY + 40, 10, COLOR_UI);
        }
        DrawRectangle((int)(panelX + panelWidth - 116),
                      panelY + 66, 104, 32, (Color){58, 39, 35, 245});
        DrawRectangleLines((int)(panelX + panelWidth - 116),
                           panelY + 66, 104, 32, (Color){103, 111, 101, 255});
        DrawText("DISCONNECT", panelX + panelWidth - 108,
                 panelY + 77, 10, COLOR_UI);
    } else {
        const Color hostBorder = game->networkHostActive ?
            COLOR_UI : (Color){103, 111, 101, 255};
        const Color nameBorder = game->networkHostActive ?
            (Color){103, 111, 101, 255} : COLOR_UI;

        DrawText(TextFormat("NAME: %s", game->networkPlayerName),
                 panelX + 12, panelY + 40, 11, COLOR_UI);
        DrawRectangleLines(panelX + 10, panelY + 35,
                           panelWidth - 20, 23, nameBorder);
        DrawRectangle(panelX + 12, panelY + 64,
                      panelWidth - 124, 32, (Color){34, 39, 35, 255});
        DrawRectangleLines(panelX + 12, panelY + 64,
                           panelWidth - 124, 32, hostBorder);
        DrawText(game->networkHost[0] != '\0' ? game->networkHost :
                 "SERVER IP / HOSTNAME",
                 panelX + 19, panelY + 75, 10,
                 game->networkHost[0] != '\0' ? COLOR_UI :
                 (Color){126, 133, 123, 255});

        DrawRectangle(panelX + panelWidth - 104, panelY + 64,
                      92, 32, (Color){44, 58, 49, 245});
        DrawRectangleLines(panelX + panelWidth - 104, panelY + 64,
                           92, 32, (Color){103, 111, 101, 255});
        DrawText("CONNECT", panelX + panelWidth - 96,
                 panelY + 75, 10, COLOR_UI);

        DrawRectangle(panelX + 12, panelY + 104, 96, 32,
                      (Color){42, 48, 42, 245});
        DrawRectangleLines(panelX + 12, panelY + 104, 96, 32,
                           (Color){103, 111, 101, 255});
        DrawText("SCAN LAN", panelX + 26, panelY + 115, 10, COLOR_UI);

        for (i = 0; i < game->discoveredServerCount; ++i) {
            const NetDiscoveredServer *server = &game->discoveredServers[i];
            const int y = rowTop + i * rowHeight;
            DrawRectangle(panelX + 12, y, panelWidth - 24,
                          rowHeight - 3, (Color){30, 35, 31, 240});
            DrawRectangleLines(panelX + 12, y, panelWidth - 24,
                               rowHeight - 3, (Color){103, 111, 101, 255});
            DrawText(TextFormat("%s  %s:%d  %d/%d",
                     server->name, server->address, server->port,
                     server->players, server->capacity),
                     panelX + 18, y + 9, 10, COLOR_UI);
        }
    }

    if (game->networkStatus[0] != '\0') {
        DrawText(game->networkStatus, panelX + 12,
                 panelY + panelHeight - 18, 9,
                 (Color){171, 177, 164, 255});
    } else if (!connected && !connecting &&
               game->discoveredServerCount == 0) {
        DrawText("SCAN LAN OR ENTER A SERVER ADDRESS",
                 panelX + 12, panelY + panelHeight - 18, 9,
                 (Color){171, 177, 164, 255});
    }
}

static void drawRemotePlayer(const NetRemotePlayer *player)
{
    Color body;
    Color outline;

    if (player == NULL) return;

    body = player->sleeping ?
        (Color){91, 98, 91, 150} : (Color){137, 164, 160, 255};
    outline = player->sleeping ?
        (Color){51, 58, 55, 150} : (Color){42, 54, 53, 255};

    DrawEllipse((int)player->x, (int)(player->y + 6.0f),
                12.0f, 5.0f, (Color){0, 0, 0, 90});
    DrawRectangle((int)(player->x - 7.0f), (int)(player->y - 12.0f),
                  14, 17, body);
    DrawRectangleLines((int)(player->x - 7.0f), (int)(player->y - 12.0f),
                       14, 17, outline);
    DrawCircle((int)player->x, (int)(player->y - 19.0f), 7.0f, body);
    DrawCircleLines((int)player->x, (int)(player->y - 19.0f),
                    7.0f, outline);
    DrawLine((int)(player->x - 4.0f), (int)(player->y - 20.0f),
             (int)(player->x + 4.0f), (int)(player->y - 20.0f),
             outline);
    DrawText(player->name,
             (int)(player->x - (float)MeasureText(player->name, 10) * 0.5f),
             (int)(player->y - 36.0f), 10,
             player->sleeping ? (Color){144, 148, 139, 170} : COLOR_UI);
}

static void drawJoystick(const Game *game)
{
    Vector2 knob = game->joystickOrigin;

    if (game->joystickActive) {
        knob.x += game->joystickVector.x * game->joystickRadius;
        knob.y += game->joystickVector.y * game->joystickRadius;
    }

    DrawCircleV(game->joystickOrigin, game->joystickRadius,
                (Color){16, 20, 17, 125});
    DrawCircleLines((int)game->joystickOrigin.x, (int)game->joystickOrigin.y,
                    game->joystickRadius, (Color){103, 111, 101, 255});
    DrawCircleV(knob, game->joystickRadius * 0.38f,
                game->joystickActive ? (Color){192, 194, 179, 185} :
                                       (Color){139, 146, 132, 115});
    DrawCircleLines((int)knob.x, (int)knob.y,
                    game->joystickRadius * 0.38f, COLOR_UI);
}

static void drawHud(const Game *game)
{
    const int width = GetScreenWidth();
    const float scale = clampFloat((float)width / 900.0f, 0.8f, 1.35f);
    const int margin = (int)(14.0f * scale);
    const int panelWidth = (int)(126.0f * scale);
    const int panelHeight = (int)(38.0f * scale);

    (void)game;
    const int tileX = (int)floorf(game->playerPosition.x / (float)GAME_TILE_SIZE);
    const int tileY = (int)floorf(game->playerPosition.y / (float)GAME_TILE_SIZE);
    const uint8_t tile = game->inDungeon ? TILE_STONE :
                         WorldGetTile(&game->world, tileX, tileY);
    const char *location = game->inDungeon ?
        (game->dungeonType == DUNGEON_TYPE_CAVE ? "DEEP CAVES" :
         game->dungeonType == DUNGEON_TYPE_FORTRESS ? "OLD FORTRESS" :
         "OLD CRYPT") :
        tile == TILE_MUD || tile == TILE_WATER ? "LOW MARSH" :
        tile == TILE_SNOW ? "FROSTLAND" :
        tile == TILE_RUIN || tile == TILE_WALL ? "OLD RUINS" :
        tile == TILE_STONE ? "HIGHLANDS" : "WOODLAND";
    DrawRectangle(margin, margin, panelWidth, panelHeight, (Color){27, 31, 28, 245});
    DrawRectangleLines(margin, margin, panelWidth, panelHeight, (Color){103, 111, 101, 255});
    DrawText(location, margin + 10, margin + 7,
             (int)(14.0f * scale), COLOR_UI);
}

void GameInit(Game *game)
{
    if (game == NULL) return;

    memset(game, 0, sizeof(*game));
    DungeonPuzzleInit(&game->dungeonPuzzle);
    NetSessionInit(&game->network);
    (void)snprintf(game->networkPlayerName,
        sizeof(game->networkPlayerName), "Player%05d", GetRandomValue(0, 99999));
    (void)snprintf(game->networkStatus, sizeof(game->networkStatus), "OFFLINE");
    game->userZoom = 1.0f;
    game->worldSeed = (uint32_t)(GetTime() * 1000000.0) ^ 0x91E10DA5u;
    if (game->worldSeed == 0u) game->worldSeed = 0x91E10DA5u;
    game->dungeonType = (DungeonType)(game->worldSeed % 3u);

    game->playerPosition = (Vector2){
        24.0f * GAME_TILE_SIZE + GAME_TILE_SIZE * 0.5f,
        24.0f * GAME_TILE_SIZE + GAME_TILE_SIZE * 0.5f
    };
    game->caveEntrance = (Vector2){
        32.0f * GAME_TILE_SIZE + GAME_TILE_SIZE * 0.5f,
        24.0f * GAME_TILE_SIZE + GAME_TILE_SIZE * 0.5f
    };

    loadOutdoorWorld(game);

    CharacterInit(&game->character);
    CombatInit(&game->combat, (Vector2){
        game->playerPosition.x - 230.0f,
        game->playerPosition.y - 160.0f
    });
    loadGame(game);
    updateCamera(game);
    ensureLightingTarget(game);
}

void GameUpdate(Game *game, float deltaTime)
{
    Vector2 movement;
    Vector2 nextPosition;
    Vector2 enemyPrevious[GAME_MAX_ENEMIES];
    float step;
    int previousEnemyCount = 0;
    int i;

    if (game == NULL) return;

    deltaTime = clampFloat(deltaTime, 0.0f, 0.05f);
    ensureLightingTarget(game);
    NetSessionUpdate(&game->network, deltaTime);
    updateNetworkPanel(game);
    if (game->combat.playerHp <= 0.0f || game->networkPanelOpen ||
        game->character.inventoryOpen) {
        NetSessionSetInput(&game->network, 0, 0);
    }
    game->worldTime += deltaTime;
    game->saveTimer += deltaTime;

    if (NetSessionIsReady(&game->network)) {
        if (!game->networkReadyApplied) {
            game->worldSeed = game->network.worldSeed;
            game->playerPosition = (Vector2){
                game->network.playerX, game->network.playerY
            };
            game->inDungeon = false;
            loadOutdoorWorld(game);
            {
                const float hp = game->combat.playerHp;
                const int kills = game->combat.kills;
                const int gold = game->combat.gold;
                CombatInit(&game->combat, (Vector2){
                    game->playerPosition.x - 230.0f,
                    game->playerPosition.y - 160.0f
                });
                game->combat.playerHp = hp;
                game->combat.kills = kills;
                game->combat.gold = gold;
            }
            game->networkReadyApplied = true;
            game->networkAppliedTick = 0;
            (void)snprintf(game->networkStatus, sizeof(game->networkStatus),
                           "CONNECTED TO SHARED WORLD");
        }
    } else if (game->networkReadyApplied) {
        game->networkReadyApplied = false;
        (void)snprintf(game->networkStatus, sizeof(game->networkStatus), "%s",
            NetSessionLastError(&game->network)[0] != '\0' ?
            NetSessionLastError(&game->network) : "CONNECTION LOST");
    } else if (!NetSessionIsConnected(&game->network) &&
               strncmp(game->networkStatus, "CONNECTING", 10) == 0) {
        (void)snprintf(game->networkStatus, sizeof(game->networkStatus), "%s",
            NetSessionLastError(&game->network)[0] != '\0' ?
            NetSessionLastError(&game->network) : "JOIN REQUEST FAILED");
    }

    game->userZoom = clampFloat(game->userZoom + GetMouseWheelMove() * 0.08f,
                                0.65f, 1.65f);
    if (IsGestureDetected(GESTURE_PINCH_OUT)) {
        game->userZoom = clampFloat(game->userZoom + 0.025f, 0.65f, 1.65f);
    }
    if (IsGestureDetected(GESTURE_PINCH_IN)) {
        game->userZoom = clampFloat(game->userZoom - 0.025f, 0.65f, 1.65f);
    }
    if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD)) {
        game->userZoom = clampFloat(game->userZoom + 0.1f, 0.65f, 1.65f);
    }
    if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT)) {
        game->userZoom = clampFloat(game->userZoom - 0.1f, 0.65f, 1.65f);
    }

    if (game->combat.playerHp <= 0.0f) {
        const int screenWidth = GetScreenWidth();
        const int screenHeight = GetScreenHeight();
        const int buttonX = screenWidth / 2 - 105;
        const int buttonY = screenHeight / 2 + 35;
        bool restartRequested = IsKeyPressed(KEY_R);
        int touchIndex;

        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            const Vector2 mouse = GetMousePosition();
            if (mouse.x >= (float)buttonX && mouse.x <= (float)(buttonX + 210) &&
                mouse.y >= (float)buttonY && mouse.y <= (float)(buttonY + 52)) {
                restartRequested = true;
            }
        }

        if (IsGestureDetected(GESTURE_TAP)) {
            for (touchIndex = 0; touchIndex < GetTouchPointCount(); ++touchIndex) {
                const Vector2 touch = GetTouchPosition(touchIndex);
                if (touch.x >= (float)buttonX &&
                    touch.x <= (float)(buttonX + 210) &&
                    touch.y >= (float)buttonY &&
                    touch.y <= (float)(buttonY + 52)) {
                    restartRequested = true;
                    break;
                }
            }
        }

        if (restartRequested) {
            const int savedKills = game->combat.kills;
            const int savedGold = game->combat.gold;

            game->playerPosition = (Vector2){
                24.0f * GAME_TILE_SIZE + GAME_TILE_SIZE * 0.5f,
                24.0f * GAME_TILE_SIZE + GAME_TILE_SIZE * 0.5f
            };
            game->inDungeon = false;
            game->dungeonGateOpen = false;
            DungeonPuzzleInit(&game->dungeonPuzzle);
            loadOutdoorWorld(game);
            CombatInit(&game->combat, (Vector2){
                game->playerPosition.x - 230.0f,
                game->playerPosition.y - 160.0f
            });
            game->combat.kills = savedKills;
            game->combat.gold = savedGold;
            game->saveTimer = 0.0f;
            saveGame(game);
        }

        updateCamera(game);
        return;
    }

    CharacterUpdate(&game->character);
    if (game->character.pendingHealing > 0) {
        game->combat.playerHp = clampFloat(
            game->combat.playerHp + (float)game->character.pendingHealing,
            0.0f, game->combat.playerMaxHp);
        game->character.pendingHealing = 0;
    }

    if (!game->character.inventoryOpen && !game->networkPanelOpen &&
        interactPressed(game)) {
        const Vector2 dungeonExit = {
            8.0f * GAME_TILE_SIZE + 24.0f,
            11.0f * GAME_TILE_SIZE + 24.0f
        };

        if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT &&
            DungeonPuzzleRotateAt(
                &game->dungeonPuzzle, game->playerPosition,
                (float)GAME_TILE_SIZE, 86.0f)) {
            if (game->dungeonPuzzle.solved) game->dungeonGateOpen = true;
            saveGame(game);
            game->saveTimer = 0.0f;
        } else if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT &&
            distanceSquared(game->playerPosition, game->dungeonLever) <
            82.0f * 82.0f) {
            if (game->dungeonPuzzle.solved) {
                game->dungeonGateOpen = true;
                saveGame(game);
                game->saveTimer = 0.0f;
            }
        } else if (!game->inDungeon && !NetSessionIsReady(&game->network) &&
            distanceSquared(game->playerPosition, game->caveEntrance) <
            92.0f * 92.0f) {
            game->inDungeon = true;
            memset(game->fogExplored, 0, sizeof(game->fogExplored));
            memset(game->fogVisible, 0, sizeof(game->fogVisible));
            generateDungeon(game);
            game->playerPosition = dungeonExit;
            {
                const float hp = game->combat.playerHp;
                const int kills = game->combat.kills;
                const int gold = game->combat.gold;
                if (game->dungeonType == DUNGEON_TYPE_CAVE) {
                    CombatInitCave(&game->combat, (Vector2){
                        25.0f * GAME_TILE_SIZE, 11.0f * GAME_TILE_SIZE
                    });
                } else if (game->dungeonType == DUNGEON_TYPE_FORTRESS) {
                    CombatInitFortress(&game->combat, (Vector2){
                        25.0f * GAME_TILE_SIZE, 11.0f * GAME_TILE_SIZE
                    });
                } else {
                    CombatInitDungeon(&game->combat, (Vector2){
                        25.0f * GAME_TILE_SIZE, 11.0f * GAME_TILE_SIZE
                    });
                }
                game->combat.playerHp = hp;
                game->combat.kills = kills;
                game->combat.gold = gold;
            }
        } else if (!game->inDungeon && NetSessionIsReady(&game->network) &&
                   distanceSquared(game->playerPosition, game->caveEntrance) <
                   92.0f * 92.0f) {
            (void)snprintf(game->networkStatus, sizeof(game->networkStatus),
                           "DISCONNECT BEFORE ENTERING DUNGEONS");
        } else if (game->inDungeon &&
                   distanceSquared(game->playerPosition, dungeonExit) <
                   88.0f * 88.0f) {
            game->inDungeon = false;
            game->playerPosition = (Vector2){
                game->caveEntrance.x - 90.0f, game->caveEntrance.y
            };
            loadOutdoorWorld(game);
            {
                const float hp = game->combat.playerHp;
                const int kills = game->combat.kills;
                const int gold = game->combat.gold;
                CombatInit(&game->combat, (Vector2){
                    24.0f * GAME_TILE_SIZE + 24.0f - 230.0f,
                    24.0f * GAME_TILE_SIZE + 24.0f - 160.0f
                });
                game->combat.playerHp = hp;
                game->combat.kills = kills;
                game->combat.gold = gold;
            }
        }
    }

    movement = game->character.inventoryOpen ?
               (Vector2){0.0f, 0.0f} : readMovement(game);
    game->playerVelocity.x = movement.x * CharacterMoveSpeed(&game->character);
    game->playerVelocity.y = movement.y * CharacterMoveSpeed(&game->character);
    if (NetSessionIsReady(&game->network)) {
        int netX = movement.x > 0.35f ? 1 : movement.x < -0.35f ? -1 : 0;
        int netY = movement.y > 0.35f ? 1 : movement.y < -0.35f ? -1 : 0;
        const float inputLookAhead =
            CharacterMoveSpeed(&game->character) * 0.065f + 2.0f;

        {
            float networkSpeed = CharacterMoveSpeed(&game->character);
            if (CombatIsDodging(&game->combat)) networkSpeed *= 2.65f;
            NetSessionSetMoveSpeed(&game->network, networkSpeed);
        }

        /* The client checks the local terrain before asking the server to move. */
        if (netX != 0 && collidesAtRadius(game, (Vector2){
                game->playerPosition.x + (float)netX * inputLookAhead,
                game->playerPosition.y
            }, PLAYER_RADIUS)) {
            netX = 0;
        }
        if (netY != 0 && collidesAtRadius(game, (Vector2){
                game->playerPosition.x,
                game->playerPosition.y + (float)netY * inputLookAhead
            }, PLAYER_RADIUS)) {
            netY = 0;
        }
        NetSessionSetInput(&game->network, netX, netY);
    }

    if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT &&
        game->dungeonPuzzle.solved && !game->dungeonGateOpen &&
        distanceSquared(game->playerPosition, game->dungeonPlate) < 25.0f * 25.0f) {
        game->dungeonGateOpen = true;
        saveGame(game);
        game->saveTimer = 0.0f;
    }

    for (i = 0; i < game->propCount; ++i) {
        GameProp *prop = &game->props[i];
        if (prop->type != GAME_PROP_SPIKE_TRAP) continue;
        prop->cooldown = fmaxf(0.0f, prop->cooldown - deltaTime);
        if (game->inDungeon && prop->cooldown <= 0.0f &&
            distanceSquared(game->playerPosition, prop->position) < 23.0f * 23.0f) {
            game->combat.playerHp = fmaxf(0.0f, game->combat.playerHp - 12.0f);
            game->combat.hurtFlash = 0.18f;
            prop->cooldown = 1.15f;
        }
    }

    step = CharacterMoveSpeed(&game->character) * deltaTime *
           (CombatIsDodging(&game->combat) ? 2.65f : 1.0f);

    nextPosition = game->playerPosition;
    nextPosition.x += movement.x * step;
    if (!collidesAt(game, nextPosition)) {
        game->playerPosition.x = nextPosition.x;
    }

    nextPosition = game->playerPosition;
    nextPosition.y += movement.y * step;
    if (!collidesAt(game, nextPosition)) {
        game->playerPosition.y = nextPosition.y;
    }

    if (!game->inDungeon && updateOutdoorWorld(game)) {
        static const Vector2 spawnOffsets[5] = {
            {24.0f, 24.0f}, {12.0f, 24.0f}, {36.0f, 24.0f},
            {24.0f, 12.0f}, {24.0f, 36.0f}
        };
        static const Vector2 enemyOffsets[5] = {
            {-44.0f, -22.0f}, {-12.0f, -48.0f}, {34.0f, -28.0f},
            {-30.0f, 27.0f}, {29.0f, 43.0f}
        };
        const int chunkX = chunkForPosition(game->playerPosition.x);
        const int chunkY = chunkForPosition(game->playerPosition.y);
        Vector2 spawn = {0.0f, 0.0f};
        bool spawnValid = false;
        int candidate;

        for (candidate = 0; candidate < 5 && !spawnValid; ++candidate) {
            Vector2 test = {
                ((float)chunkX * WORLD_CHUNK_TILES + spawnOffsets[candidate].x) *
                    GAME_TILE_SIZE + GAME_TILE_SIZE * 0.5f,
                ((float)chunkY * WORLD_CHUNK_TILES + spawnOffsets[candidate].y) *
                    GAME_TILE_SIZE + GAME_TILE_SIZE * 0.5f
            };
            int enemyIndex;
            bool clearArea = true;

            for (enemyIndex = 0; enemyIndex < 5; ++enemyIndex) {
                const Vector2 enemyPosition = {
                    test.x + enemyOffsets[enemyIndex].x,
                    test.y + enemyOffsets[enemyIndex].y
                };
                if (collidesAtRadius(game, enemyPosition, 12.0f)) {
                    clearArea = false;
                    break;
                }
            }

            if (clearArea) {
                spawn = test;
                spawnValid = true;
            }
        }

        if (spawnValid) {
            CombatSpawnChunkEncounter(&game->combat, game->playerPosition, spawn,
                (int)WorldGetBiome(&game->world, chunkX, chunkY),
                WorldChunkSeed(&game->world, chunkX, chunkY));
        }
    }

    if (!game->character.inventoryOpen) {
        previousEnemyCount = game->combat.enemyCount;
        if (previousEnemyCount > GAME_MAX_ENEMIES) {
            previousEnemyCount = GAME_MAX_ENEMIES;
        }
        for (i = 0; i < previousEnemyCount; ++i) {
            enemyPrevious[i] = game->combat.enemies[i].position;
        }

        CombatUpdate(&game->combat, game->playerPosition, movement, deltaTime,
                     CharacterAttackDamage(&game->character),
                     CharacterAttackMode(&game->character),
                     CharacterDefense(&game->character),
                     (float)CharacterAgility(&game->character));

        if (game->inDungeon) {
            int dungeonDistances[GAME_MAP_HEIGHT][GAME_MAP_WIDTH];
            buildDungeonDistanceField(game, dungeonDistances);

            for (i = 0; i < previousEnemyCount; ++i) {
                GameEnemy *enemy = &game->combat.enemies[i];
                if (!enemy->alive) continue;

                if (collidesAtRadius(game, enemy->position, enemy->radius)) {
                    enemy->position = enemyPrevious[i];
                    moveEnemyAlongDungeonPath(game, enemy, dungeonDistances,
                                              deltaTime);
                }
            }
        } else {
            for (i = 0; i < previousEnemyCount; ++i) {
                GameEnemy *enemy = &game->combat.enemies[i];
                if (enemy->alive &&
                    collidesAtRadius(game, enemy->position, enemy->radius)) {
                    enemy->position = enemyPrevious[i];
                    enemy->velocity = (Vector2){0.0f, 0.0f};
                }
            }
        }

        for (i = 0; i < GAME_MAX_PROJECTILES; ++i) {
            GameProjectile *projectile = &game->combat.projectiles[i];

            if (!projectile->active) continue;

            if (game->inDungeon &&
                game->dungeonType == DUNGEON_TYPE_CRYPT &&
                !projectile->hostile && !game->dungeonPuzzle.solved &&
                DungeonPuzzleRotateAt(&game->dungeonPuzzle,
                    projectile->position, (float)GAME_TILE_SIZE, 20.0f)) {
                projectile->active = false;
                if (game->combat.activeProjectiles > 0) {
                    --game->combat.activeProjectiles;
                }
                if (game->dungeonPuzzle.solved) {
                    game->dungeonGateOpen = true;
                }
                saveGame(game);
                game->saveTimer = 0.0f;
                continue;
            }

            if (collidesAtRadius(game, projectile->position, 3.0f)) {
                projectile->active = false;
                if (game->combat.activeProjectiles > 0) {
                    --game->combat.activeProjectiles;
                }
            }
        }
    }

    if (NetSessionIsReady(&game->network) && !game->inDungeon &&
        game->network.worldTick > game->networkAppliedTick) {
        int remoteCount = 0;
        int remoteIndex;
        const NetRemotePlayer *remotePlayers =
            NetSessionPlayers(&game->network, &remoteCount);
        for (remoteIndex = 0; remoteIndex < remoteCount; ++remoteIndex) {
            if (remotePlayers[remoteIndex].id == game->network.playerId) {
                game->playerPosition = (Vector2){
                    remotePlayers[remoteIndex].x,
                    remotePlayers[remoteIndex].y
                };
                game->networkAppliedTick = game->network.worldTick;
                break;
            }
        }
    }

    if (game->saveTimer >= 10.0f) {
        saveGame(game);
        game->saveTimer = 0.0f;
    }

    updateFog(game);
    updateCamera(game);
}

void GameDraw(const Game *game)
{
    if (game == NULL) return;

    BeginDrawing();
    ClearBackground(COLOR_BACKGROUND);

    BeginMode2D(game->camera);
    drawWorld(game);
    CombatDrawWorld(&game->combat);
    EndMode2D();

    drawDungeonLighting(game);

    BeginMode2D(game->camera);
    drawFogOverlay(game);
    EndMode2D();

    drawHud(game);
    if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT &&
        DungeonPuzzleMirrorAt(&game->dungeonPuzzle, game->playerPosition,
            (float)GAME_TILE_SIZE, 108.0f) >= 0) {
        DrawText("TAP / E: ROTATE MIRROR", 14, 58, 12, COLOR_UI);
    } else if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT &&
        distanceSquared(game->playerPosition, game->dungeonLever) < 120.0f * 120.0f) {
        DrawText("TAP / E: ACTIVATE LEVER", 14, 58, 12, COLOR_UI);
    } else if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT &&
        distanceSquared(game->playerPosition, game->dungeonPlate) < 100.0f * 100.0f) {
        DrawText("STEP ON PLATE", 14, 58, 12, COLOR_UI);
    } else if (game->inDungeon) {
        DrawText(game->dungeonType == DUNGEON_TYPE_CAVE ?
                 "TAP / E: EXIT CAVE" :
                 game->dungeonType == DUNGEON_TYPE_FORTRESS ?
                 "TAP / E: EXIT FORTRESS" : "TAP / E: EXIT DUNGEON",
                 14, 58, 12, COLOR_UI);
    } else {
        DrawText("TAP / E: ENTER DUNGEON", 14, 58, 12, COLOR_UI);
    }
    if (game->inDungeon && game->dungeonType == DUNGEON_TYPE_CRYPT) {
        DrawText(game->dungeonPuzzle.solved ? "CRYSTAL LOCK: OPEN" :
                 "CRYSTAL LOCK: ALIGN MIRRORS", 14, 78, 11, COLOR_UI);
    }
    DrawText(TextFormat("WEAPON %s", CharacterWeaponName(
                 CharacterAttackMode(&game->character))),
             14, 110, 11, COLOR_UI);
    drawJoystick(game);
    CombatDrawUI(&game->combat);
    CharacterDrawUI(&game->character);
    drawNetworkPanel(game);

    EndDrawing();
}

void GameShutdown(Game *game)
{
    if (game == NULL) return;

    saveGame(game);
    NetSessionDisconnect(&game->network);
    if (game->lightingReady && IsRenderTextureValid(game->lightingTarget)) {
        UnloadRenderTexture(game->lightingTarget);
    }
    game->lightingReady = false;
    game->lightingAttempted = false;
    game->lightingWidth = 0;
    game->lightingHeight = 0;
}
