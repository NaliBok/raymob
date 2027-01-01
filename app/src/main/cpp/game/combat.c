#include "combat.h"

#include <math.h>
#include <string.h>

#define PI_F 3.14159265358979323846f
#define PLAYER_ATTACK_RANGE 76.0f
#define PLAYER_ATTACK_RATE 0.34f
#define ENEMY_SPEED 62.0f
#define ENEMY_PROJECTILE_SPEED 245.0f

static float clampf(float value, float low, float high)
{
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static float incomingDamage(float damage, float defense)
{
    return fmaxf(1.0f, damage - defense * 0.7f);
}

static float lengthSquared(Vector2 v)
{
    return v.x * v.x + v.y * v.y;
}

static float distanceSquared(Vector2 a, Vector2 b)
{
    const Vector2 d = {a.x - b.x, a.y - b.y};
    return lengthSquared(d);
}

static Vector2 normalize(Vector2 v)
{
    const float len = sqrtf(lengthSquared(v));
    if (len <= 0.0001f) return (Vector2){0.0f, 0.0f};
    return (Vector2){v.x / len, v.y / len};
}

static bool pointInButton(Vector2 p, Vector2 center, float radius)
{
    return distanceSquared(p, center) <= radius * radius;
}

static bool touchInButton(Vector2 center, float radius)
{
    int i;
    for (i = 0; i < GetTouchPointCount(); ++i) {
        if (pointInButton(GetTouchPosition(i), center, radius)) return true;
    }
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
        pointInButton(GetMousePosition(), center, radius)) return true;
    return false;
}

static int findFreeProjectile(CombatState *combat)
{
    int i;
    for (i = 0; i < GAME_MAX_PROJECTILES; ++i) {
        if (!combat->projectiles[i].active) return i;
    }
    return -1;
}

static void spawnProjectile(CombatState *combat, Vector2 origin,
                            Vector2 direction, float speed,
                            float damage, float life, bool hostile, float splashRadius)
{
    const int slot = findFreeProjectile(combat);
    GameProjectile *projectile;

    if (slot < 0) return;

    projectile = &combat->projectiles[slot];
    projectile->position = origin;
    projectile->velocity = (Vector2){direction.x * speed, direction.y * speed};
    projectile->life = life;
    projectile->damage = damage;
    projectile->splashRadius = splashRadius;
    projectile->hostile = hostile;
    projectile->active = true;
    ++combat->activeProjectiles;
}

static int nearestEnemy(const CombatState *combat, Vector2 position,
                        float maxDistance)
{
    int best = -1;
    float bestDistance = maxDistance * maxDistance;
    int i;

    for (i = 0; i < combat->enemyCount; ++i) {
        const GameEnemy *enemy = &combat->enemies[i];
        const float d = distanceSquared(position, enemy->position);
        if (enemy->alive && d < bestDistance) {
            bestDistance = d;
            best = i;
        }
    }

    return best;
}

static void spawnLoot(CombatState *combat, Vector2 position,
                       LootType type, int amount)
{
    int i;

    for (i = 0; i < GAME_MAX_LOOT; ++i) {
        GameLoot *loot = &combat->loot[i];
        if (loot->active) continue;

        loot->position = position;
        loot->type = type;
        loot->amount = amount;
        loot->active = true;
        return;
    }
}

static bool isBossEnemy(EnemyType type)
{
    return type == ENEMY_BOSS || type == ENEMY_CAVE_BOSS ||
           type == ENEMY_KEEP_WARDEN;
}

static void damageEnemy(CombatState *combat, GameEnemy *enemy, float damage)
{
    if (!enemy->alive) return;
    enemy->hp -= damage;
    enemy->hitFlash = 0.12f;

    if (enemy->hp <= 0.0f) {
        enemy->hp = 0.0f;
        enemy->alive = false;
        ++combat->kills;
        spawnLoot(combat, enemy->position, LOOT_GOLD,
                  isBossEnemy(enemy->type) ? 8 : 1 + (combat->kills % 3));
        if (isBossEnemy(enemy->type)) {
            spawnLoot(combat, enemy->position, LOOT_HERB, 2);
        } else if (combat->kills % 4 == 0) {
            spawnLoot(combat, enemy->position, LOOT_HERB, 1);
        }
    }
}

static void spawnEnemyGroup(CombatState *combat, Vector2 center,
                             bool dungeonEncounter, bool caveEncounter,
                             bool fortressEncounter)
{
    static const Vector2 offsets[7] = {
        {-42.0f, -24.0f}, {-12.0f, -42.0f}, {24.0f, -27.0f},
        {-38.0f, 18.0f}, {5.0f, 24.0f}, {42.0f, 12.0f},
        {2.0f, 51.0f}
    };
    int i;

    combat->enemyCount = 7;
    for (i = 0; i < combat->enemyCount; ++i) {
        GameEnemy *enemy = &combat->enemies[i];
        enemy->position = (Vector2){
            center.x + offsets[i].x,
            center.y + offsets[i].y
        };
        enemy->velocity = (Vector2){0.0f, 0.0f};
        if (!dungeonEncounter) {
            enemy->type = ENEMY_GOBLIN;
        } else if (caveEncounter) {
            enemy->type = i < 3 ? ENEMY_WOLF :
                          i < 5 ? ENEMY_GOBLIN :
                          i == 5 ? ENEMY_BRUTE : ENEMY_CAVE_BOSS;
        } else if (fortressEncounter) {
            enemy->type = i < 3 ? ENEMY_SKELETON :
                          i < 5 ? ENEMY_BRUTE :
                          i == 5 ? ENEMY_GOBLIN : ENEMY_KEEP_WARDEN;
        } else {
            enemy->type = i < 4 ? ENEMY_SKELETON :
                          i < 6 ? ENEMY_BRUTE : ENEMY_BOSS;
        }
        if (isBossEnemy(enemy->type)) {
            enemy->position = (Vector2){
                40.0f * 48.0f,
                (enemy->type == ENEMY_KEEP_WARDEN ? 12.0f : 33.0f) * 48.0f
            };
        }
        enemy->hp = enemy->type == ENEMY_KEEP_WARDEN ? 470.0f :
                    enemy->type == ENEMY_CAVE_BOSS ? 410.0f :
                    enemy->type == ENEMY_BOSS ? 320.0f :
                    enemy->type == ENEMY_BRUTE ? 88.0f :
                    enemy->type == ENEMY_WOLF ? 58.0f :
                    enemy->type == ENEMY_SKELETON ? 34.0f :
                    enemy->type == ENEMY_GOBLIN ? 42.0f : 34.0f;
        enemy->maxHp = enemy->hp;
        enemy->attackCooldown = isBossEnemy(enemy->type) ? 2.0f :
                                0.6f + (float)i * 0.17f;
        enemy->hitFlash = 0.0f;
        enemy->radius = enemy->type == ENEMY_KEEP_WARDEN ? 23.0f :
                        enemy->type == ENEMY_CAVE_BOSS ? 24.0f :
                        enemy->type == ENEMY_BOSS ? 22.0f :
                        enemy->type == ENEMY_BRUTE ? 16.0f :
                        enemy->type == ENEMY_WOLF ? 11.0f : 12.0f;
        enemy->attackRange = enemy->type == ENEMY_KEEP_WARDEN ? 52.0f :
                             enemy->type == ENEMY_SKELETON ? 230.0f :
                             enemy->type == ENEMY_CAVE_BOSS ? 145.0f :
                             enemy->type == ENEMY_BOSS ? 125.0f :
                             enemy->type == ENEMY_WOLF ? 36.0f : 31.0f;
        enemy->moveSpeed = enemy->type == ENEMY_KEEP_WARDEN ? 42.0f :
                           enemy->type == ENEMY_CAVE_BOSS ? 48.0f :
                           enemy->type == ENEMY_BOSS ? 54.0f :
                           enemy->type == ENEMY_BRUTE ? 43.0f :
                           enemy->type == ENEMY_SKELETON ? 48.0f :
                           enemy->type == ENEMY_WOLF ? 82.0f : ENEMY_SPEED;
        enemy->attackDamage = enemy->type == ENEMY_KEEP_WARDEN ? 24.0f :
                              enemy->type == ENEMY_CAVE_BOSS ? 20.0f :
                              enemy->type == ENEMY_BOSS ? 18.0f :
                              enemy->type == ENEMY_BRUTE ? 16.0f :
                              enemy->type == ENEMY_SKELETON ? 7.0f :
                              enemy->type == ENEMY_WOLF ? 12.0f : 9.0f;
        enemy->alive = true;
    }
}

static void performAttack(CombatState *combat, Vector2 playerPosition,
                          float damage, CharacterWeaponType weaponType)
{
    const float range = weaponType == CHARACTER_WEAPON_AXE ? 91.0f : 72.0f;
    const int target = nearestEnemy(combat, playerPosition,
        weaponType == CHARACTER_WEAPON_AXE ? 110.0f : 390.0f);
    Vector2 direction = combat->facing;

    if (target >= 0) {
        const Vector2 delta = {
            combat->enemies[target].position.x - playerPosition.x,
            combat->enemies[target].position.y - playerPosition.y
        };
        direction = normalize(delta);
    }

    if (lengthSquared(direction) < 0.1f) direction = (Vector2){1.0f, 0.0f};

    if (weaponType == CHARACTER_WEAPON_SWORD ||
        weaponType == CHARACTER_WEAPON_AXE) {
        const float damageScale = weaponType == CHARACTER_WEAPON_AXE ? 1.45f : 1.0f;
        const float minimumDot = weaponType == CHARACTER_WEAPON_AXE ? 0.12f : 0.30f;
        int i;

        for (i = 0; i < combat->enemyCount; ++i) {
            GameEnemy *enemy = &combat->enemies[i];
            const Vector2 delta = {
                enemy->position.x - playerPosition.x,
                enemy->position.y - playerPosition.y
            };
            const float distance = sqrtf(lengthSquared(delta));
            const Vector2 toward = normalize(delta);
            const float dot = toward.x * direction.x + toward.y * direction.y;

            if (enemy->alive && distance <= range + enemy->radius &&
                dot >= minimumDot) {
                damageEnemy(combat, enemy, damage * damageScale);
            }
        }

        combat->attackEffectTimer = 0.16f;
        combat->attackEffectPosition = playerPosition;
        combat->attackEffectFacing = direction;
        combat->attackEffectRadius = range;
        combat->attackEffectWeapon = weaponType;
    } else {
        const float speed = weaponType == CHARACTER_WEAPON_BOW ? 560.0f : 360.0f;
        const float scale = weaponType == CHARACTER_WEAPON_STAFF ? 1.18f : 1.0f;
        spawnProjectile(combat,
            (Vector2){playerPosition.x + direction.x * 17.0f,
                      playerPosition.y - 5.0f + direction.y * 17.0f},
            direction, speed, damage * scale, 1.35f, false,
            weaponType == CHARACTER_WEAPON_STAFF ? 52.0f : 0.0f);
    }
}

static void performAbility(CombatState *combat, Vector2 playerPosition, float damage)
{
    int i;
    const int count = 12;

    for (i = 0; i < count; ++i) {
        const float angle = (2.0f * PI_F * (float)i) / (float)count;
        const Vector2 direction = {cosf(angle), sinf(angle)};
        spawnProjectile(combat, playerPosition, direction,
                        330.0f, damage * 1.35f, 1.0f, false, 0.0f);
    }

    combat->abilityTimer = 0.18f;
}

void CombatInit(CombatState *combat, Vector2 spawn)
{
    if (combat == NULL) return;

    memset(combat, 0, sizeof(*combat));
    combat->playerHp = 100.0f;
    combat->playerMaxHp = 100.0f;
    combat->facing = (Vector2){1.0f, 0.0f};
    spawnEnemyGroup(combat, spawn, false, false, false);
}

static int combatChunkForPosition(float worldPosition)
{
    const int tile = (int)floorf(worldPosition / 48.0f);
    int chunk = tile / 48;
    if (tile < 0 && tile % 48 != 0) --chunk;
    return chunk;
}

void CombatSpawnChunkEncounter(CombatState *combat, Vector2 playerPosition,
                               Vector2 spawn, int biome, uint32_t seed)
{
    static const Vector2 offsets[5] = {
        {-44.0f, -22.0f}, {-12.0f, -48.0f}, {34.0f, -28.0f},
        {-30.0f, 27.0f}, {29.0f, 43.0f}
    };
    int living = 0;
    int i;
    const int count = 3 + (int)(seed % 3u);
    const int playerChunkX = combatChunkForPosition(playerPosition.x);
    const int playerChunkY = combatChunkForPosition(playerPosition.y);

    if (combat == NULL) return;
    for (i = 0; i < combat->enemyCount; ++i) {
        GameEnemy *enemy = &combat->enemies[i];
        int dx = combatChunkForPosition(enemy->position.x) - playerChunkX;
        int dy = combatChunkForPosition(enemy->position.y) - playerChunkY;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (enemy->alive && (dx > 1 || dy > 1)) enemy->alive = false;
        if (enemy->alive) ++living;
    }
    for (i = 0; i < GAME_MAX_LOOT; ++i) {
        GameLoot *loot = &combat->loot[i];
        int dx = combatChunkForPosition(loot->position.x) - playerChunkX;
        int dy = combatChunkForPosition(loot->position.y) - playerChunkY;
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (loot->active && (dx > 1 || dy > 1)) loot->active = false;
    }
    if (living > 0) return;

    combat->enemyCount = count;
    for (i = 0; i < count; ++i) {
        GameEnemy *enemy = &combat->enemies[i];
        if (biome == 1) enemy->type = i == count - 1 ? ENEMY_BRUTE : ENEMY_SKELETON;
        else if (biome == 2) enemy->type = ENEMY_BRUTE;
        else if (biome == 3) enemy->type = ENEMY_WOLF;
        else if (biome == 4) enemy->type = i < 2 ? ENEMY_SKELETON : ENEMY_BRUTE;
        else enemy->type = ENEMY_GOBLIN;

        enemy->position = (Vector2){
            spawn.x + offsets[i].x,
            spawn.y + offsets[i].y
        };
        enemy->velocity = (Vector2){0.0f, 0.0f};
        enemy->hp = enemy->type == ENEMY_SKELETON ? 34.0f :
                    enemy->type == ENEMY_BRUTE ? 88.0f :
                    enemy->type == ENEMY_WOLF ? 36.0f : 42.0f;
        enemy->maxHp = enemy->hp;
        enemy->attackCooldown = 0.4f + (float)i * 0.19f;
        enemy->hitFlash = 0.0f;
        enemy->radius = enemy->type == ENEMY_BRUTE ? 16.0f : 12.0f;
        enemy->attackRange = enemy->type == ENEMY_SKELETON ? 230.0f : 31.0f;
        enemy->moveSpeed = enemy->type == ENEMY_BRUTE ? 43.0f :
                           enemy->type == ENEMY_SKELETON ? 48.0f :
                           enemy->type == ENEMY_WOLF ? 88.0f : ENEMY_SPEED;
        enemy->attackDamage = enemy->type == ENEMY_BRUTE ? 16.0f :
                              enemy->type == ENEMY_SKELETON ? 7.0f :
                              enemy->type == ENEMY_WOLF ? 10.0f : 9.0f;
        enemy->alive = true;
    }
}

void CombatInitDungeon(CombatState *combat, Vector2 spawn)
{
    if (combat == NULL) return;

    memset(combat, 0, sizeof(*combat));
    combat->playerHp = 100.0f;
    combat->playerMaxHp = 100.0f;
    combat->facing = (Vector2){1.0f, 0.0f};
    spawnEnemyGroup(combat, spawn, true, false, false);
}

void CombatInitCave(CombatState *combat, Vector2 spawn)
{
    if (combat == NULL) return;

    memset(combat, 0, sizeof(*combat));
    combat->playerHp = 100.0f;
    combat->playerMaxHp = 100.0f;
    combat->facing = (Vector2){1.0f, 0.0f};
    spawnEnemyGroup(combat, spawn, true, true, false);
}

void CombatInitFortress(CombatState *combat, Vector2 spawn)
{
    if (combat == NULL) return;

    memset(combat, 0, sizeof(*combat));
    combat->playerHp = 100.0f;
    combat->playerMaxHp = 100.0f;
    combat->facing = (Vector2){1.0f, 0.0f};
    spawnEnemyGroup(combat, spawn, true, false, true);
}

bool CombatIsDodging(const CombatState *combat)
{
    return combat != NULL && combat->dodgeTime > 0.0f;
}

void CombatUpdate(CombatState *combat, Vector2 playerPosition,
                  Vector2 movement, float deltaTime, float attackDamage,
                  CharacterWeaponType weaponType, float defense,
                  float agility)
{
    const int screenWidth = GetScreenWidth();
    const int screenHeight = GetScreenHeight();
    const float buttonRadius = clampf((float)screenWidth * 0.045f, 27.0f, 42.0f);
    const Vector2 attackButton = {(float)screenWidth - buttonRadius * 1.55f,
                                  (float)screenHeight - buttonRadius * 2.0f};
    const Vector2 dodgeButton = {(float)screenWidth - buttonRadius * 3.25f,
                                 (float)screenHeight - buttonRadius * 1.15f};
    const Vector2 abilityButton = {(float)screenWidth - buttonRadius * 1.55f,
                                   (float)screenHeight - buttonRadius * 4.0f};
    bool attackHeld;
    bool dodgeHeld;
    bool abilityHeld;
    int i;

    if (combat == NULL) return;

    deltaTime = clampf(deltaTime, 0.0f, 0.05f);
    combat->attackCooldown = fmaxf(0.0f, combat->attackCooldown - deltaTime);
    combat->dodgeCooldown = fmaxf(0.0f, combat->dodgeCooldown - deltaTime);
    combat->dodgeTime = fmaxf(0.0f, combat->dodgeTime - deltaTime);
    combat->invulnerability = fmaxf(0.0f, combat->invulnerability - deltaTime);
    combat->hurtFlash = fmaxf(0.0f, combat->hurtFlash - deltaTime);
    combat->abilityCooldown = fmaxf(0.0f, combat->abilityCooldown - deltaTime);
    combat->abilityTimer = fmaxf(0.0f, combat->abilityTimer - deltaTime);
    combat->attackEffectTimer = fmaxf(0.0f, combat->attackEffectTimer - deltaTime);

    if (lengthSquared(movement) > 0.1f) combat->facing = normalize(movement);

    attackHeld = touchInButton(attackButton, buttonRadius) ||
                 IsKeyDown(KEY_J) || IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
    dodgeHeld = touchInButton(dodgeButton, buttonRadius * 0.9f) ||
                IsKeyPressed(KEY_SPACE);
    abilityHeld = touchInButton(abilityButton, buttonRadius * 0.9f) ||
                  IsKeyPressed(KEY_K);

    if (dodgeHeld && !combat->dodgeWasHeld && combat->dodgeCooldown <= 0.0f) {
        Vector2 direction = lengthSquared(movement) > 0.1f ?
                            normalize(movement) : combat->facing;
        combat->facing = direction;
        combat->dodgeTime = clampf(0.16f + agility * 0.012f,
                                   0.16f, 0.34f);
        combat->dodgeCooldown = clampf(1.25f - agility * 0.035f,
                                       0.65f, 1.25f);
        combat->invulnerability = combat->dodgeTime + 0.10f;
    }
    combat->dodgeWasHeld = dodgeHeld;

    if (abilityHeld && !combat->abilityWasHeld &&
        combat->abilityCooldown <= 0.0f) {
        performAbility(combat, playerPosition, attackDamage);
        combat->abilityCooldown = 5.0f;
    }
    combat->abilityWasHeld = abilityHeld;

    if (attackHeld && combat->attackCooldown <= 0.0f) {
        performAttack(combat, playerPosition, attackDamage, weaponType);
        combat->attackCooldown = weaponType == CHARACTER_WEAPON_AXE ? 0.58f :
                                 weaponType == CHARACTER_WEAPON_BOW ? 0.42f :
                                 weaponType == CHARACTER_WEAPON_STAFF ? 0.48f :
                                 PLAYER_ATTACK_RATE;
    }
    combat->attackHeld = attackHeld;

    for (i = 0; i < GAME_MAX_PROJECTILES; ++i) {
        GameProjectile *projectile = &combat->projectiles[i];
        int j;

        if (!projectile->active) continue;

        projectile->position.x += projectile->velocity.x * deltaTime;
        projectile->position.y += projectile->velocity.y * deltaTime;
        projectile->life -= deltaTime;

        if (projectile->life <= 0.0f) {
            projectile->active = false;
            --combat->activeProjectiles;
            continue;
        }

        if (projectile->hostile) {
            if (combat->invulnerability <= 0.0f &&
                distanceSquared(projectile->position, playerPosition) < 17.0f * 17.0f) {
                combat->playerHp = fmaxf(0.0f,
                    combat->playerHp - incomingDamage(projectile->damage, defense));
                combat->hurtFlash = 0.18f;
                projectile->active = false;
                --combat->activeProjectiles;
                continue;
            }
        } else {
            for (j = 0; j < combat->enemyCount; ++j) {
                GameEnemy *enemy = &combat->enemies[j];
                const float hitRadius = enemy->radius + 7.0f;
                if (enemy->alive &&
                    distanceSquared(projectile->position, enemy->position) <
                    hitRadius * hitRadius) {
                    if (projectile->splashRadius > 0.0f) {
                        int splashIndex;
                        for (splashIndex = 0; splashIndex < combat->enemyCount;
                             ++splashIndex) {
                            GameEnemy *splashTarget = &combat->enemies[splashIndex];
                            const float splashDistance = projectile->splashRadius +
                                                         splashTarget->radius;
                            if (splashTarget->alive &&
                                distanceSquared(projectile->position,
                                                splashTarget->position) <
                                splashDistance * splashDistance) {
                                damageEnemy(combat, splashTarget,
                                            projectile->damage);
                            }
                        }
                    } else {
                        damageEnemy(combat, enemy, projectile->damage);
                    }
                    projectile->active = false;
                    --combat->activeProjectiles;
                    break;
                }
            }
        }
    }

    for (i = 0; i < GAME_MAX_LOOT; ++i) {
        GameLoot *loot = &combat->loot[i];
        if (!loot->active) continue;

        if (distanceSquared(playerPosition, loot->position) <= 27.0f * 27.0f) {
            if (loot->type == LOOT_GOLD) {
                combat->gold += loot->amount;
            } else {
                combat->playerHp = fminf(combat->playerMaxHp,
                                         combat->playerHp + 20.0f);
            }
            loot->active = false;
        }
    }

    for (i = 0; i < combat->enemyCount; ++i) {
        GameEnemy *enemy = &combat->enemies[i];
        Vector2 delta;
        float distance;

        if (!enemy->alive) continue;
        enemy->hitFlash = fmaxf(0.0f, enemy->hitFlash - deltaTime);
        enemy->attackCooldown = fmaxf(0.0f, enemy->attackCooldown - deltaTime);

        delta = (Vector2){playerPosition.x - enemy->position.x,
                          playerPosition.y - enemy->position.y};
        distance = sqrtf(lengthSquared(delta));

        if (enemy->type == ENEMY_KEEP_WARDEN) {
            if (distance > enemy->attackRange) {
                const Vector2 direction = normalize(delta);
                enemy->velocity = (Vector2){direction.x * enemy->moveSpeed,
                                            direction.y * enemy->moveSpeed};
                enemy->position.x += enemy->velocity.x * deltaTime;
                enemy->position.y += enemy->velocity.y * deltaTime;
            } else {
                enemy->velocity = (Vector2){0.0f, 0.0f};
                if (enemy->attackCooldown <= 0.0f) {
                    if (combat->invulnerability <= 0.0f &&
                        combat->dodgeTime <= 0.0f) {
                        combat->playerHp = fmaxf(0.0f,
                            combat->playerHp -
                            incomingDamage(enemy->attackDamage, defense));
                        combat->hurtFlash = 0.18f;
                    }
                    enemy->attackCooldown = 1.7f;
                }
            }
        } else if (isBossEnemy(enemy->type)) {
            if (distance > enemy->attackRange) {
                const Vector2 direction = normalize(delta);
                enemy->velocity = (Vector2){direction.x * enemy->moveSpeed,
                                            direction.y * enemy->moveSpeed};
                enemy->position.x += enemy->velocity.x * deltaTime;
                enemy->position.y += enemy->velocity.y * deltaTime;
            } else {
                enemy->velocity = (Vector2){0.0f, 0.0f};
                if (enemy->attackCooldown <= 0.0f) {
                    const float baseAngle = atan2f(delta.y, delta.x);
                    int shot;
                    const int spread = enemy->type == ENEMY_CAVE_BOSS ? 1 : 2;
                    const float angleStep = enemy->type == ENEMY_CAVE_BOSS ?
                                            0.31f : 0.22f;
                    const float projectileSpeed = enemy->type == ENEMY_CAVE_BOSS ?
                                                  185.0f : 215.0f;
                    for (shot = -spread; shot <= spread; ++shot) {
                        const float angle = baseAngle + (float)shot * angleStep;
                        const Vector2 direction = {cosf(angle), sinf(angle)};
                        spawnProjectile(combat, enemy->position, direction,
                                        projectileSpeed, enemy->attackDamage,
                                        1.8f, true, 0.0f);
                    }
                    enemy->attackCooldown = enemy->type == ENEMY_CAVE_BOSS ?
                                            2.55f : 2.35f;
                }
            }
        } else if (enemy->type == ENEMY_SKELETON) {
            if (distance > enemy->attackRange + 35.0f) {
                const Vector2 direction = normalize(delta);
                enemy->velocity = (Vector2){direction.x * enemy->moveSpeed,
                                            direction.y * enemy->moveSpeed};
            } else if (distance < 135.0f) {
                const Vector2 direction = normalize(delta);
                enemy->velocity = (Vector2){-direction.x * enemy->moveSpeed,
                                            -direction.y * enemy->moveSpeed};
            } else {
                enemy->velocity = (Vector2){0.0f, 0.0f};
            }

            enemy->position.x += enemy->velocity.x * deltaTime;
            enemy->position.y += enemy->velocity.y * deltaTime;

            if (distance <= enemy->attackRange + 35.0f &&
                distance >= 120.0f && enemy->attackCooldown <= 0.0f) {
                const Vector2 direction = normalize(delta);
                spawnProjectile(combat, enemy->position, direction,
                                ENEMY_PROJECTILE_SPEED,
                                enemy->attackDamage, 1.7f, true, 0.0f);
                enemy->attackCooldown = 1.65f;
            }
        } else if (distance > enemy->attackRange) {
            const Vector2 direction = normalize(delta);
            enemy->velocity = (Vector2){direction.x * enemy->moveSpeed,
                                        direction.y * enemy->moveSpeed};
            enemy->position.x += enemy->velocity.x * deltaTime;
            enemy->position.y += enemy->velocity.y * deltaTime;
        } else {
            enemy->velocity = (Vector2){0.0f, 0.0f};
            if (enemy->attackCooldown <= 0.0f &&
                combat->invulnerability <= 0.0f &&
                combat->dodgeTime <= 0.0f) {
                combat->playerHp = fmaxf(0.0f,
                    combat->playerHp - incomingDamage(enemy->attackDamage, defense));
                combat->hurtFlash = 0.18f;
                enemy->attackCooldown = enemy->type == ENEMY_BRUTE ? 1.25f : 0.85f;
            }
        }
    }

    (void)abilityButton;
}

void CombatDrawEnemy(const CombatState *combat, int enemyIndex)
{
    const GameEnemy *enemy;
    Color body;

    if (combat == NULL || enemyIndex < 0 ||
        enemyIndex >= combat->enemyCount) return;

    enemy = &combat->enemies[enemyIndex];
    if (!enemy->alive) return;

    body = enemy->hitFlash > 0.0f ?
        (Color){222, 190, 151, 255} :
        enemy->type == ENEMY_SKELETON ? (Color){170, 170, 155, 255} :
        enemy->type == ENEMY_CAVE_BOSS ? (Color){106, 112, 101, 255} :
        enemy->type == ENEMY_KEEP_WARDEN ? (Color){111, 119, 124, 255} :
        enemy->type == ENEMY_BOSS ? (Color){128, 57, 48, 255} :
        enemy->type == ENEMY_WOLF ? (Color){88, 91, 83, 255} :
        enemy->type == ENEMY_BRUTE ? (Color){111, 69, 57, 255} :
                                     (Color){103, 119, 77, 255};

    DrawEllipse((int)enemy->position.x, (int)(enemy->position.y + 8.0f),
                13.0f, 6.0f, (Color){0, 0, 0, 90});
    DrawCircle((int)enemy->position.x, (int)(enemy->position.y - 3.0f),
               enemy->radius, (Color){45, 50, 37, 255});
    DrawCircle((int)enemy->position.x, (int)(enemy->position.y - 5.0f),
               enemy->radius - 3.0f, body);
    if (enemy->type == ENEMY_BOSS) {
        DrawTriangle(
            (Vector2){enemy->position.x - 17.0f, enemy->position.y - 18.0f},
            (Vector2){enemy->position.x - 12.0f, enemy->position.y - 34.0f},
            (Vector2){enemy->position.x - 4.0f, enemy->position.y - 18.0f},
            (Color){75, 43, 36, 255});
        DrawTriangle(
            (Vector2){enemy->position.x + 17.0f, enemy->position.y - 18.0f},
            (Vector2){enemy->position.x + 12.0f, enemy->position.y - 34.0f},
            (Vector2){enemy->position.x + 4.0f, enemy->position.y - 18.0f},
            (Color){75, 43, 36, 255});
    }
    DrawRectangle((int)(enemy->position.x - 7.0f),
                  (int)(enemy->position.y + 1.0f), 14, 8,
                  (Color){62, 72, 48, 255});
    DrawCircle((int)(enemy->position.x - 3.0f),
               (int)(enemy->position.y - 6.0f), 1.5f,
               (Color){205, 190, 142, 255});
    DrawCircle((int)(enemy->position.x + 3.0f),
               (int)(enemy->position.y - 6.0f), 1.5f,
               (Color){205, 190, 142, 255});

    if (enemy->type == ENEMY_KEEP_WARDEN) {
        DrawRectangle((int)(enemy->position.x - 7.0f),
                      (int)(enemy->position.y - 20.0f), 14, 8,
                      (Color){73, 82, 88, 255});
        DrawRectangle((int)(enemy->position.x + 12.0f),
                      (int)(enemy->position.y - 3.0f), 8, 17,
                      (Color){76, 84, 89, 255});
        DrawLine((int)(enemy->position.x + 12.0f),
                 (int)(enemy->position.y - 3.0f),
                 (int)(enemy->position.x + 20.0f),
                 (int)(enemy->position.y + 13.0f),
                 (Color){151, 155, 151, 255});
    }

    if (enemy->type == ENEMY_CAVE_BOSS) {
        DrawTriangle(
            (Vector2){enemy->position.x - 18.0f, enemy->position.y - 14.0f},
            (Vector2){enemy->position.x - 15.0f, enemy->position.y - 31.0f},
            (Vector2){enemy->position.x - 5.0f, enemy->position.y - 17.0f},
            (Color){65, 72, 65, 255});
        DrawTriangle(
            (Vector2){enemy->position.x + 18.0f, enemy->position.y - 14.0f},
            (Vector2){enemy->position.x + 15.0f, enemy->position.y - 31.0f},
            (Vector2){enemy->position.x + 5.0f, enemy->position.y - 17.0f},
            (Color){65, 72, 65, 255});
    }

    if (isBossEnemy(enemy->type)) {
        DrawText(enemy->type == ENEMY_CAVE_BOSS ? "CAVE GUARDIAN" :
                 enemy->type == ENEMY_KEEP_WARDEN ? "KEEP WARDEN" :
                 "CRYPT WARDEN",
                 (int)enemy->position.x - 42,
                 (int)(enemy->position.y - enemy->radius - 23.0f),
                 10, (Color){210, 185, 157, 255});
    }

    if (enemy->hp < enemy->maxHp) {
        const int barWidth = isBossEnemy(enemy->type) ? 52 : 30;
        DrawRectangle((int)(enemy->position.x - (float)barWidth * 0.5f),
                      (int)(enemy->position.y - enemy->radius - 9.0f), barWidth, 4,
                      (Color){40, 35, 31, 230});
        DrawRectangle((int)(enemy->position.x - (float)barWidth * 0.5f),
                      (int)(enemy->position.y - enemy->radius - 9.0f),
                      (int)((float)barWidth * enemy->hp / enemy->maxHp), 4,
                      (Color){151, 69, 53, 255});
    }
}

void CombatDrawWorld(const CombatState *combat)
{
    int i;

    if (combat == NULL) return;

    if (combat->attackEffectTimer > 0.0f) {
        const Vector2 direction = combat->attackEffectFacing;
        const float sideX = -direction.y;
        const float sideY = direction.x;
        const Vector2 start = {
            combat->attackEffectPosition.x + direction.x * 16.0f,
            combat->attackEffectPosition.y + direction.y * 16.0f
        };
        const Vector2 endA = {
            combat->attackEffectPosition.x + direction.x * combat->attackEffectRadius +
                sideX * combat->attackEffectRadius * 0.58f,
            combat->attackEffectPosition.y + direction.y * combat->attackEffectRadius +
                sideY * combat->attackEffectRadius * 0.58f
        };
        const Vector2 endB = {
            combat->attackEffectPosition.x + direction.x * combat->attackEffectRadius -
                sideX * combat->attackEffectRadius * 0.58f,
            combat->attackEffectPosition.y + direction.y * combat->attackEffectRadius -
                sideY * combat->attackEffectRadius * 0.58f
        };
        const Color slashColor = combat->attackEffectWeapon == CHARACTER_WEAPON_AXE ?
            (Color){210, 178, 126, 190} : (Color){210, 220, 207, 185};
        DrawLineEx(start, endA, 4.0f, slashColor);
        DrawLineEx(start, endB, 4.0f, slashColor);
    }


    for (i = 0; i < GAME_MAX_LOOT; ++i) {
        const GameLoot *loot = &combat->loot[i];
        if (!loot->active) continue;
        if (loot->type == LOOT_GOLD) {
            DrawCircleV(loot->position, 6.0f, (Color){133, 103, 50, 255});
            DrawCircleV(loot->position, 3.0f, (Color){211, 176, 88, 255});
        } else {
            DrawRectangle((int)loot->position.x - 3,
                          (int)loot->position.y - 7, 6, 14,
                          (Color){105, 139, 77, 255});
            DrawRectangle((int)loot->position.x - 7,
                          (int)loot->position.y - 3, 14, 6,
                          (Color){105, 139, 77, 255});
        }
    }

    BeginBlendMode(BLEND_ADDITIVE);
    for (i = 0; i < GAME_MAX_PROJECTILES; ++i) {
        const GameProjectile *projectile = &combat->projectiles[i];
        Color glowColor;
        float glowRadius;

        if (!projectile->active) continue;
        glowColor = projectile->hostile ? (Color){150, 65, 43, 55} :
                    projectile->splashRadius > 0.0f ? (Color){104, 71, 151, 70} :
                                                       (Color){155, 119, 62, 42};
        glowRadius = projectile->splashRadius > 0.0f ? 58.0f :
                     projectile->hostile ? 34.0f : 24.0f;
        DrawCircleGradient((int)projectile->position.x,
                           (int)projectile->position.y, glowRadius,
                           glowColor, (Color){0, 0, 0, 0});
    }
    EndBlendMode();

    for (i = 0; i < GAME_MAX_PROJECTILES; ++i) {
        const GameProjectile *projectile = &combat->projectiles[i];
        if (!projectile->active) continue;
        DrawCircleV(projectile->position,
                    projectile->splashRadius > 0.0f ? 7.0f :
                    projectile->hostile ? 4.0f : 5.0f,
                    projectile->hostile ? (Color){157, 91, 67, 255} :
                    projectile->splashRadius > 0.0f ? (Color){117, 91, 153, 255} :
                                                     (Color){190, 160, 92, 255});
        DrawCircleV(projectile->position, 2.0f,
                    projectile->hostile ? (Color){224, 159, 119, 255} :
                    projectile->splashRadius > 0.0f ? (Color){196, 163, 225, 255} :
                                                     (Color){245, 220, 160, 255});
    }


}

void CombatDrawUI(const CombatState *combat)
{
    const int width = GetScreenWidth();
    const int height = GetScreenHeight();
    const float radius = clampf((float)width * 0.045f, 27.0f, 42.0f);
    const Vector2 attack = {(float)width - radius * 1.55f, (float)height - radius * 2.0f};
    const Vector2 dodge = {(float)width - radius * 3.25f, (float)height - radius * 1.15f};
    const Vector2 ability = {(float)width - radius * 1.55f, (float)height - radius * 4.0f};
    if (combat == NULL) return;
    DrawCircleV(attack, radius, (Color){25, 28, 24, 175});
    DrawCircleLines((int)attack.x, (int)attack.y, radius,
                    (Color){185, 164, 125, 210});
    DrawText("ATK", (int)attack.x - 15, (int)attack.y - 7, 14,
             (Color){228, 219, 194, 255});

    DrawCircleV(dodge, radius * 0.84f, (Color){25, 28, 24, 175});
    DrawCircleLines((int)dodge.x, (int)dodge.y, radius * 0.84f,
                    (Color){142, 163, 174, 210});
    DrawText("DODGE", (int)dodge.x - 22, (int)dodge.y - 6, 11,
             (Color){211, 221, 225, 255});

    DrawCircleV(ability, radius * 0.84f, (Color){25, 28, 24, 175});
    DrawCircleLines((int)ability.x, (int)ability.y, radius * 0.84f,
                    (Color){151, 117, 177, 210});
    DrawText("SKILL", (int)ability.x - 17, (int)ability.y - 6, 11,
             (Color){221, 202, 231, 255});

    DrawRectangle(14, 61, 152, 8, (Color){35, 34, 31, 220});
    DrawRectangle(14, 61, (int)(152.0f * combat->playerHp /
                               combat->playerMaxHp), 8,
                  (Color){151, 65, 53, 255});
    DrawText(TextFormat("HP %.0f/%.0f", combat->playerHp,
                        combat->playerMaxHp), 14, 74, 12,
             (Color){220, 218, 204, 255});
    DrawText(TextFormat("KILLS %d", combat->kills), 14, 91, 12,
             (Color){193, 194, 177, 255});
    DrawText(TextFormat("GOLD %d", combat->gold), 14, 126, 12,
             (Color){207, 177, 105, 255});

    if (combat->hurtFlash > 0.0f) {
        DrawRectangle(0, 0, width, height,
                      (Color){130, 35, 27, (unsigned char)(combat->hurtFlash * 1100.0f)});
    }

    if (combat->playerHp <= 0.0f) {
        const char *label = "YOU DIED";
        const int fontSize = 34;
        DrawRectangle(0, 0, width, height, (Color){0, 0, 0, 170});
        const int buttonX = width / 2 - 105;
        const int buttonY = height / 2 + 35;
        DrawText(label, width / 2 - MeasureText(label, fontSize) / 2,
                 height / 2 - fontSize / 2, fontSize,
                 (Color){211, 205, 191, 255});
        DrawRectangle(buttonX, buttonY, 210, 52, (Color){28, 31, 27, 245});
        DrawRectangleLines(buttonX, buttonY, 210, 52,
                           (Color){164, 151, 124, 255});
        DrawText("TAP TO RETURN", buttonX + 44, buttonY + 18, 14,
                 (Color){221, 216, 199, 255});
    }
}
