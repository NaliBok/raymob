#ifndef NBAPP_CHARACTER_H
#define NBAPP_CHARACTER_H

#include <stdbool.h>

#define CHARACTER_INVENTORY_SIZE 16
#define CHARACTER_EQUIPMENT_SLOTS 4

typedef enum CharacterWeaponType {
    CHARACTER_WEAPON_SWORD = 0,
    CHARACTER_WEAPON_BOW,
    CHARACTER_WEAPON_STAFF,
    CHARACTER_WEAPON_AXE
} CharacterWeaponType;

typedef enum CharacterEquipmentSlot {
    EQUIPMENT_WEAPON = 0,
    EQUIPMENT_ARMOR,
    EQUIPMENT_RING,
    EQUIPMENT_CHARM
} CharacterEquipmentSlot;

typedef struct CharacterItem {
    const char *name;
    CharacterEquipmentSlot slot;
    int strength;
    int agility;
    int intellect;
    int defense;
    int quantity;
    CharacterWeaponType weaponType;
    int healAmount;
    bool equippable;
} CharacterItem;

typedef struct Character {
    int baseStrength;
    int baseAgility;
    int baseIntellect;
    CharacterItem inventory[CHARACTER_INVENTORY_SIZE];
    int equipped[CHARACTER_EQUIPMENT_SLOTS];
    bool inventoryOpen;
    int selectedSlot;
    int pendingHealing;
} Character;

void CharacterInit(Character *character);
void CharacterUpdate(Character *character);
void CharacterDrawUI(const Character *character);
int CharacterStrength(const Character *character);
int CharacterAgility(const Character *character);
int CharacterIntellect(const Character *character);
float CharacterMoveSpeed(const Character *character);
float CharacterAttackDamage(const Character *character);
CharacterWeaponType CharacterAttackMode(const Character *character);
const char *CharacterWeaponName(CharacterWeaponType weaponType);
float CharacterDefense(const Character *character);

#endif
