#ifndef NBAPP_COMBAT_H
#define NBAPP_COMBAT_H

#include "raylib.h"
#include "character.h"
#include <stdint.h>
#include <stdbool.h>

#define GAME_MAX_ENEMIES 24
#define GAME_MAX_PROJECTILES 160
#define GAME_MAX_LOOT 48

typedef enum EnemyType {
    ENEMY_GOBLIN = 0,
    ENEMY_SKELETON,
    ENEMY_BRUTE,
    ENEMY_BOSS,
    ENEMY_WOLF,
    ENEMY_CAVE_BOSS,
    ENEMY_KEEP_WARDEN
} EnemyType;

typedef struct GameEnemy {
    Vector2 position;
    Vector2 velocity;
    float hp;
    float maxHp;
    float attackCooldown;
    float hitFlash;
    float radius;
    EnemyType type;
    float attackRange;
    float moveSpeed;
    float attackDamage;
    bool alive;
} GameEnemy;

typedef enum LootType {
    LOOT_GOLD = 0,
    LOOT_HERB
} LootType;

typedef struct GameLoot {
    Vector2 position;
    int amount;
    LootType type;
    bool active;
} GameLoot;

typedef struct GameProjectile {
    Vector2 position;
    Vector2 velocity;
    float life;
    float damage;
    float splashRadius;
    bool hostile;
    bool active;
} GameProjectile;

typedef struct CombatState {
    GameEnemy enemies[GAME_MAX_ENEMIES];
    GameProjectile projectiles[GAME_MAX_PROJECTILES];
    GameLoot loot[GAME_MAX_LOOT];
    int enemyCount;
    int activeProjectiles;
    float playerHp;
    float playerMaxHp;
    float attackCooldown;
    float dodgeCooldown;
    float dodgeTime;
    float invulnerability;
    float hurtFlash;
    float abilityCooldown;
    float abilityTimer;
    float attackEffectTimer;
    float attackEffectRadius;
    Vector2 attackEffectPosition;
    Vector2 attackEffectFacing;
    CharacterWeaponType attackEffectWeapon;
    Vector2 facing;
    bool attackHeld;
    bool dodgeWasHeld;
    bool abilityWasHeld;
    int kills;
    int gold;
} CombatState;

void CombatInit(CombatState *combat, Vector2 spawn);
void CombatInitDungeon(CombatState *combat, Vector2 spawn);
void CombatInitCave(CombatState *combat, Vector2 spawn);
void CombatInitFortress(CombatState *combat, Vector2 spawn);
void CombatSpawnChunkEncounter(CombatState *combat, Vector2 playerPosition,
                               Vector2 spawn, int biome, uint32_t seed);
void CombatUpdate(CombatState *combat, Vector2 playerPosition,
                  Vector2 movement, float deltaTime, float attackDamage,
                  CharacterWeaponType weaponType, float defense,
                  float agility);
void CombatDrawWorld(const CombatState *combat);
void CombatDrawEnemy(const CombatState *combat, int enemyIndex);
void CombatDrawUI(const CombatState *combat);
bool CombatIsDodging(const CombatState *combat);

#endif
