#ifndef NBAPP_COMBAT_H
#define NBAPP_COMBAT_H

#include "raylib.h"
#include "character.h"
#include <stdbool.h>

#define GAME_MAX_ENEMIES 24
#define GAME_MAX_PROJECTILES 160

typedef enum EnemyType {
    ENEMY_GOBLIN = 0,
    ENEMY_SKELETON,
    ENEMY_BRUTE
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

typedef struct GameProjectile {
    Vector2 position;
    Vector2 velocity;
    float life;
    float damage;
    bool hostile;
    bool active;
} GameProjectile;

typedef struct CombatState {
    GameEnemy enemies[GAME_MAX_ENEMIES];
    GameProjectile projectiles[GAME_MAX_PROJECTILES];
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
} CombatState;

void CombatInit(CombatState *combat, Vector2 spawn);
void CombatInitDungeon(CombatState *combat, Vector2 spawn);
void CombatUpdate(CombatState *combat, Vector2 playerPosition,
                  Vector2 movement, float deltaTime, float attackDamage,
                  CharacterWeaponType weaponType);
void CombatDrawWorld(const CombatState *combat);
void CombatDrawUI(const CombatState *combat);
bool CombatIsDodging(const CombatState *combat);

#endif
