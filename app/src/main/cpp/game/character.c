#include "character.h"

#include "raylib.h"

#include <string.h>

static const Color UI_TEXT = {218, 218, 205, 255};
static const Color UI_PANEL = {18, 21, 19, 245};
static const Color UI_LINE = {113, 123, 108, 230};
static const Color UI_SLOT = {35, 39, 34, 245};
static const Color UI_SELECTED = {126, 111, 78, 255};

static int totalStat(const Character *character, int stat)
{
    int value;
    int i;

    if (character == NULL) return 0;

    value = stat == 0 ? character->baseStrength :
            stat == 1 ? character->baseAgility :
                        character->baseIntellect;

    for (i = 0; i < CHARACTER_EQUIPMENT_SLOTS; ++i) {
        const int index = character->equipped[i];
        const CharacterItem *item;

        if (index < 0 || index >= CHARACTER_INVENTORY_SIZE) continue;
        item = &character->inventory[index];
        value += stat == 0 ? item->strength :
                 stat == 1 ? item->agility : item->intellect;
    }

    return value;
}

void CharacterInit(Character *character)
{
    int i;
    if (character == NULL) return;

    memset(character, 0, sizeof(*character));
    character->baseStrength = 5;
    character->baseAgility = 5;
    character->baseIntellect = 5;
    character->selectedSlot = -1;

    for (i = 0; i < CHARACTER_EQUIPMENT_SLOTS; ++i) {
        character->equipped[i] = -1;
    }

    character->inventory[0] = (CharacterItem){
        "Iron sword", EQUIPMENT_WEAPON, 2, 0, 0, 0, 1,
        CHARACTER_WEAPON_SWORD, 0, true
    };
    character->inventory[1] = (CharacterItem){
        "Short bow", EQUIPMENT_WEAPON, 0, 2, 0, 0, 1,
        CHARACTER_WEAPON_BOW, 0, true
    };
    character->inventory[2] = (CharacterItem){
        "Oak staff", EQUIPMENT_WEAPON, 0, 0, 2, 0, 1,
        CHARACTER_WEAPON_STAFF, 0, true
    };
    character->inventory[3] = (CharacterItem){
        "Battle axe", EQUIPMENT_WEAPON, 3, -1, 0, 0, 1,
        CHARACTER_WEAPON_AXE, 0, true
    };
    character->inventory[4] = (CharacterItem){
        "Leather armor", EQUIPMENT_ARMOR, 0, 2, 0, 3, 1,
        CHARACTER_WEAPON_SWORD, 0, true
    };
    character->inventory[5] = (CharacterItem){
        "Copper ring", EQUIPMENT_RING, 0, 0, 2, 0, 1,
        CHARACTER_WEAPON_SWORD, 0, true
    };
    character->inventory[6] = (CharacterItem){
        "Healing herb", EQUIPMENT_CHARM, 0, 0, 0, 0, 2,
        CHARACTER_WEAPON_SWORD, 25, false
    };
    character->equipped[EQUIPMENT_WEAPON] = 0;
    character->equipped[EQUIPMENT_ARMOR] = 4;
}

int CharacterStrength(const Character *character)
{
    return totalStat(character, 0);
}

int CharacterAgility(const Character *character)
{
    return totalStat(character, 1);
}

int CharacterIntellect(const Character *character)
{
    return totalStat(character, 2);
}

float CharacterMoveSpeed(const Character *character)
{
    const int agility = CharacterAgility(character);
    return 175.0f + (float)agility * 3.0f;
}

float CharacterAttackDamage(const Character *character)
{
    const int strength = CharacterStrength(character);
    const int intellect = CharacterIntellect(character);
    return 12.0f + (float)strength * 1.65f + (float)intellect * 0.55f;
}

CharacterWeaponType CharacterAttackMode(const Character *character)
{
    int index;

    if (character == NULL) return CHARACTER_WEAPON_SWORD;
    index = character->equipped[EQUIPMENT_WEAPON];
    if (index < 0 || index >= CHARACTER_INVENTORY_SIZE) {
        return CHARACTER_WEAPON_SWORD;
    }

    return character->inventory[index].weaponType;
}

float CharacterDefense(const Character *character)
{
    float defense = 0.0f;
    int i;

    if (character == NULL) return 0.0f;
    for (i = 0; i < CHARACTER_EQUIPMENT_SLOTS; ++i) {
        const int index = character->equipped[i];
        if (index >= 0 && index < CHARACTER_INVENTORY_SIZE) {
            defense += (float)character->inventory[index].defense;
        }
    }
    return defense;
}

const char *CharacterWeaponName(CharacterWeaponType weaponType)
{
    switch (weaponType) {
        case CHARACTER_WEAPON_BOW: return "BOW";
        case CHARACTER_WEAPON_STAFF: return "STAFF";
        case CHARACTER_WEAPON_AXE: return "AXE";
        case CHARACTER_WEAPON_SWORD:
        default: return "SWORD";
    }
}

static bool pointInside(float x, float y, float left, float top,
                        float width, float height)
{
    return x >= left && x <= left + width &&
           y >= top && y <= top + height;
}

void CharacterUpdate(Character *character)
{
    const int width = GetScreenWidth();
    const int height = GetScreenHeight();
    const int panelWidth = 340;
    const int panelHeight = 310;
    const int left = width / 2 - panelWidth / 2;
    const int top = height / 2 - panelHeight / 2;
    const int slotSize = 58;
    const int gap = 9;
    int i;
    bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

    if (character == NULL) return;

    {
        bool toggleInventory = IsKeyPressed(KEY_I) || IsKeyPressed(KEY_TAB);
        const Vector2 mouse = GetMousePosition();
        const float buttonX = (float)width - 48.0f;
        const float buttonY = 42.0f;

        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
            pointInside(mouse.x, mouse.y, buttonX - 30.0f, buttonY - 25.0f,
                        60.0f, 50.0f)) {
            toggleInventory = true;
        }

        if (IsGestureDetected(GESTURE_TAP)) {
            for (i = 0; i < GetTouchPointCount(); ++i) {
                const Vector2 touch = GetTouchPosition(i);
                if (pointInside(touch.x, touch.y, buttonX - 30.0f,
                                buttonY - 25.0f, 60.0f, 50.0f)) {
                    toggleInventory = true;
                    break;
                }
            }
        }

        if (toggleInventory) character->inventoryOpen = !character->inventoryOpen;
    }

    if (!character->inventoryOpen) return;

    for (i = 0; i < GetTouchPointCount(); ++i) {
        const Vector2 p = GetTouchPosition(i);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) ||
            IsGestureDetected(GESTURE_TAP)) {
            if (pointInside(p.x, p.y, (float)left, (float)top,
                            (float)panelWidth, (float)panelHeight)) {
                clicked = true;
            }
        }
    }

    if (!clicked) return;

    for (i = 0; i < CHARACTER_INVENTORY_SIZE; ++i) {
        const int col = i % 4;
        const int row = i / 4;
        const float x = (float)(left + 18 + col * (slotSize + gap));
        const float y = (float)(top + 92 + row * (slotSize + gap));
        Vector2 p = GetMousePosition();
        int t;

        for (t = 0; t < GetTouchPointCount(); ++t) {
            const Vector2 touch = GetTouchPosition(t);
            if (pointInside(touch.x, touch.y, x, y,
                            (float)slotSize, (float)slotSize)) {
                p = touch;
                break;
            }
        }

        if (pointInside(p.x, p.y, x, y, (float)slotSize, (float)slotSize)) {
            CharacterItem *item = &character->inventory[i];
            character->selectedSlot = i;

            if (item->name != NULL && item->equippable) {
                const int slot = (int)item->slot;
                if (slot >= 0 && slot < CHARACTER_EQUIPMENT_SLOTS) {
                    if (character->equipped[slot] == i) {
                        character->equipped[slot] = -1;
                    } else {
                        character->equipped[slot] = i;
                    }
                }
            } else if (item->name != NULL && item->healAmount > 0 &&
                       item->quantity > 0) {
                character->pendingHealing += item->healAmount;
                --item->quantity;
                if (item->quantity <= 0) item->name = NULL;
            }
            break;
        }
    }
}

void CharacterDrawUI(const Character *character)
{
    const int width = GetScreenWidth();
    const int height = GetScreenHeight();
    const int panelWidth = 340;
    const int panelHeight = 310;
    const int left = width / 2 - panelWidth / 2;
    const int top = height / 2 - panelHeight / 2;
    const int slotSize = 58;
    const int gap = 9;
    int i;
    int hoveredSlot = -1;
    Vector2 pointer;

    if (character == NULL) return;

    pointer = GetMousePosition();
    for (i = 0; i < GetTouchPointCount(); ++i) {
        pointer = GetTouchPosition(i);
    }

    for (i = 0; i < CHARACTER_INVENTORY_SIZE; ++i) {
        const int col = i % 4;
        const int row = i / 4;
        const float x = (float)(left + 18 + col * (slotSize + gap));
        const float y = (float)(top + 92 + row * (slotSize + gap));
        if (pointInside(pointer.x, pointer.y, x, y,
                        (float)slotSize, (float)slotSize)) {
            hoveredSlot = i;
            break;
        }
    }

    DrawRectangle(width - 76, 14, 62, 54, UI_PANEL);
    DrawRectangleLines(width - 76, 14, 62, 54, UI_LINE);
    DrawText("BAG", width - 61, 33, 15, UI_TEXT);

    if (!character->inventoryOpen) return;

    DrawRectangle(0, 0, width, height, (Color){0, 0, 0, 135});
    DrawRectangle(left, top, panelWidth, panelHeight, UI_PANEL);
    DrawRectangleLines(left, top, panelWidth, panelHeight, UI_LINE);
    DrawText("INVENTORY", left + 18, top + 14, 20, UI_TEXT);

    DrawText(TextFormat("STR %d", CharacterStrength(character)),
             left + 18, top + 44, 13, UI_TEXT);
    DrawText(TextFormat("AGI %d", CharacterAgility(character)),
             left + 110, top + 44, 13, UI_TEXT);
    DrawText(TextFormat("INT %d", CharacterIntellect(character)),
             left + 202, top + 44, 13, UI_TEXT);
    DrawText(TextFormat("DEF %.0f", CharacterDefense(character)),
             left + 270, top + 44, 13, UI_TEXT);

    for (i = 0; i < CHARACTER_INVENTORY_SIZE; ++i) {
        const int col = i % 4;
        const int row = i / 4;
        const int x = left + 18 + col * (slotSize + gap);
        const int y = top + 92 + row * (slotSize + gap);
        const CharacterItem *item = &character->inventory[i];
        const bool selected = character->selectedSlot == i;
        Color border = selected ? UI_SELECTED : UI_LINE;

        DrawRectangle(x, y, slotSize, slotSize, UI_SLOT);
        DrawRectangleLines(x, y, slotSize, slotSize, border);

        if (item->name != NULL) {
            const int fontSize = 18;
            const int textWidth = MeasureText(item->name, fontSize);
            const int marker = (int)item->slot;
            DrawRectangle(x + 17, y + 13, 24, 24,
                          marker == EQUIPMENT_WEAPON ? (Color){125, 79, 58, 255} :
                          marker == EQUIPMENT_ARMOR ? (Color){83, 106, 112, 255} :
                          marker == EQUIPMENT_RING ? (Color){139, 119, 68, 255} :
                                                    (Color){89, 106, 72, 255});
            if (marker == EQUIPMENT_WEAPON) {
                const char *weaponMark =
                    item->weaponType == CHARACTER_WEAPON_BOW ? "B" :
                    item->weaponType == CHARACTER_WEAPON_STAFF ? "M" :
                    item->weaponType == CHARACTER_WEAPON_AXE ? "A" : "S";
                DrawText(weaponMark, x + 24, y + 18, 14, UI_TEXT);
            } else {
                const char *itemMark = marker == EQUIPMENT_ARMOR ? "A" :
                                       marker == EQUIPMENT_RING ? "R" : "+";
                DrawText(itemMark, x + 24, y + 18, 14, UI_TEXT);
            }
            DrawText(TextFormat("%d", i + 1), x + 4, y + 4, 10, UI_TEXT);
            DrawText(TextFormat("x%d", item->quantity), x + 36, y + 44, 10, UI_TEXT);
            (void)textWidth;
        }
    }

    {
        const int detailSlot = hoveredSlot >= 0 ? hoveredSlot : character->selectedSlot;
        if (detailSlot >= 0 && detailSlot < CHARACTER_INVENTORY_SIZE &&
            character->inventory[detailSlot].name != NULL) {
        const CharacterItem *selected = &character->inventory[detailSlot];
        DrawText(TextFormat("%s  %s  +STR %d  +AGI %d  +INT %d  DEF %d  HEAL %d",
                            selected->name,
                            selected->slot == EQUIPMENT_WEAPON ?
                                CharacterWeaponName(selected->weaponType) : "",
                            selected->strength, selected->agility,
                            selected->intellect, selected->defense,
                            selected->healAmount),
                 left + 18, top + panelHeight - 42, 10, UI_TEXT);
        }
    }
    DrawText("Tap item to equip/use. I / TAB: close",
             left + 18, top + panelHeight - 24, 10, UI_TEXT);
}
