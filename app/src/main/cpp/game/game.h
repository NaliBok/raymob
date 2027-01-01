#ifndef NBAPP_GAME_H
#define NBAPP_GAME_H

#include "raylib.h"
#include "combat.h"
#include "character.h"
#include "chunk_world.h"
#include "dungeon_puzzle.h"
#include "net_session.h"
#include <stdbool.h>
#include <stdint.h>

#define GAME_MAP_WIDTH 48
#define GAME_MAP_HEIGHT 48
#define GAME_TILE_SIZE 48
#define GAME_MAX_PROPS 96

typedef enum GamePropType {
    GAME_PROP_TREE = 0,
    GAME_PROP_ROCK,
    GAME_PROP_STUMP,
    GAME_PROP_CAMPFIRE,
    GAME_PROP_CAVE_ENTRANCE,
    GAME_PROP_REED,
    GAME_PROP_RUIN_PILLAR,
    GAME_PROP_GATE,
    GAME_PROP_LEVER,
    GAME_PROP_PRESSURE_PLATE,
    GAME_PROP_SPIKE_TRAP,
    GAME_PROP_TORCH,
    GAME_PROP_GLOW_CRYSTAL
} GamePropType;

typedef struct GameProp {
    Vector2 position;
    GamePropType type;
    float radius;
    float cooldown;
} GameProp;

typedef enum DungeonType {
    DUNGEON_TYPE_CRYPT = 0,
    DUNGEON_TYPE_CAVE = 1,
    DUNGEON_TYPE_FORTRESS = 2
} DungeonType;

typedef struct Game {
    uint8_t tiles[GAME_MAP_HEIGHT][GAME_MAP_WIDTH];
    WorldState world;
    uint8_t fogExplored[GAME_MAP_HEIGHT][GAME_MAP_WIDTH];
    uint8_t fogVisible[GAME_MAP_HEIGHT][GAME_MAP_WIDTH];
    GameProp props[GAME_MAX_PROPS];
    int propCount;

    Vector2 playerPosition;
    Vector2 playerVelocity;
    Camera2D camera;

    Vector2 joystickOrigin;
    Vector2 joystickVector;
    float joystickRadius;
    bool joystickActive;

    uint32_t worldSeed;
    float userZoom;
    float worldTime;
    float saveTimer;
    bool inDungeon;
    DungeonType dungeonType;
    Vector2 caveEntrance;
    Vector2 dungeonGate;
    Vector2 dungeonLever;
    Vector2 dungeonPlate;
    bool dungeonGateOpen;
    DungeonPuzzle dungeonPuzzle;
    RenderTexture2D lightingTarget;
    int lightingWidth;
    int lightingHeight;
    bool lightingReady;
    bool lightingAttempted;
    NetSession network;
    NetDiscoveredServer discoveredServers[NET_SESSION_MAX_PLAYERS];
    int discoveredServerCount;
    char networkPlayerName[NET_SESSION_NAME_LENGTH + 1];
    char networkHost[64];
    char networkStatus[128];
    bool networkPanelOpen;
    bool networkHostActive;
    bool networkReadyApplied;
    uint64_t networkAppliedTick;
    float networkScanCooldown;
    CombatState combat;
    Character character;
} Game;

void GameInit(Game *game);
void GameUpdate(Game *game, float deltaTime);
void GameDraw(const Game *game);
void GameShutdown(Game *game);

#endif
