#ifndef NBAPP_DUNGEON_PUZZLE_H
#define NBAPP_DUNGEON_PUZZLE_H

#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

#define DUNGEON_PUZZLE_MIRRORS 2

typedef struct DungeonPuzzle {
    uint8_t mirrorState[DUNGEON_PUZZLE_MIRRORS];
    bool solved;
} DungeonPuzzle;

void DungeonPuzzleInit(DungeonPuzzle *puzzle);
void DungeonPuzzleSetState(DungeonPuzzle *puzzle, uint8_t first, uint8_t second);
int DungeonPuzzleMirrorAt(const DungeonPuzzle *puzzle, Vector2 worldPosition,
                          float tileSize, float interactionRadius);
bool DungeonPuzzleRotateAt(DungeonPuzzle *puzzle, Vector2 worldPosition,
                           float tileSize, float interactionRadius);
bool DungeonPuzzleTrace(const DungeonPuzzle *puzzle, float tileSize,
                        Vector2 *segmentStarts, Vector2 *segmentEnds,
                        int segmentCapacity, int *segmentCount);
void DungeonPuzzleDraw(const DungeonPuzzle *puzzle, float tileSize);

#endif
